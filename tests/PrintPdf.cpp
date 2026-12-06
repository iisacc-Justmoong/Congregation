#include <Print/PrintPdf.h>
#include <zlib.h>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace congregation::native;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
}
int main(int argc,char** argv) try {
    check(argc==3, "Explicit ICC v2 and v4 profile fixtures are required");
    std::ifstream profile_file(argv[1],std::ios::binary);
    const std::vector<std::uint8_t> profile((std::istreambuf_iterator<char>(profile_file)),{});
    check(profile_file.is_open() && !profile_file.bad() && profile.size()>128, "Cannot read the sRGB profile fixture");
    std::ifstream v4_file(argv[2],std::ios::binary);
    const std::vector<std::uint8_t> profile_v4((std::istreambuf_iterator<char>(v4_file)),{});
    check(v4_file.is_open() && !v4_file.bad() && profile_v4.size()>128 && profile[8]==2 && profile_v4[8]==4,
          "The ICC version fixtures are inconsistent");
    ii::print::Ticket ticket;
    ticket.paper = {210,297}; ticket.margins = {10,10,10,10}; ticket.pages = {{40,20}}; ticket.copies = 1;
    PreparedPrintFrame frame{ii::print::layout(ticket), {2,1}, {255,0,0,255, 0,0,255,255}};
    PrintPdfRequest request{frame, profile, 1024*1024};
    const auto encoded = PrintPdfEncoding{}.execute(request);
    check(bool(encoded), "Cannot encode a valid one-page print PDF");
    const std::string data(encoded->begin(), encoded->end());
    check(data.starts_with("%PDF-1.4\n") && data.ends_with("%%EOF\n") &&
              data.find("/ICCBased 6 0 R") != std::string::npos && data.find("/MediaBox") != std::string::npos &&
              data.find("/FlateDecode") != std::string::npos,
          "The PDF is missing its physical page or RGB image contract");
    check(data.find(std::string(reinterpret_cast<const char*>(profile.data()),profile.size()))!=std::string::npos,
          "The explicit sRGB profile was not embedded in the PDF");
    const auto version4=encode_print_pdf({frame,profile_v4,1024*1024});
    check(version4 && std::string(version4->begin(),version4->end()).starts_with("%PDF-1.7\n"),
          "An ICC v4 profile did not select a compatible PDF version");
    const auto start = data.rfind("startxref\n");
    check(start != std::string::npos, "The PDF has no cross-reference pointer");
    const auto offset = std::stoull(data.substr(start + 10));
    check(offset < data.size() && data.compare(offset, 5, "xref\n") == 0, "The PDF cross-reference pointer is invalid");
    const auto image = data.find("/Subtype /Image");
    const auto length = data.find("/Length ", image);
    const auto stream = data.find("stream\n", length);
    check(image != std::string::npos && length != std::string::npos && stream != std::string::npos,
          "The PDF image stream is absent");
    const auto compressed_size = std::stoull(data.substr(length + 8));
    check(compressed_size <= data.size() - stream - 7, "The PDF image stream length is invalid");
    std::array<std::uint8_t,6> rgb{}; uLongf rgb_size = rgb.size();
    const auto status = uncompress(rgb.data(), &rgb_size,
        reinterpret_cast<const Bytef*>(data.data() + stream + 7), static_cast<uLong>(compressed_size));
    check(status == Z_OK && rgb_size == rgb.size() && rgb == std::array<std::uint8_t,6>{255,0,0,0,0,255},
          "The PDF image stream changed source RGB values");
    frame.rgba.pop_back();
    check(!encode_print_pdf(request), "An incomplete RGBA buffer was accepted");
    frame.rgba.push_back(1);
    check(!encode_print_pdf(request), "A nonopaque print buffer was accepted");
    frame.rgba.back() = 255;
    PrintPdfRequest limited{frame, profile, 20};
    check(!encode_print_pdf(limited), "A PDF exceeding its explicit budget was accepted");
    auto malformed=profile;malformed[36]='x';
    PrintPdfRequest bad_profile{frame, malformed, 1024*1024};
    check(!encode_print_pdf(bad_profile), "A malformed color profile was accepted");
    std::cout << "PRINT_PDF_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
