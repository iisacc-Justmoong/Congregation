#include "PrintPdf.h"
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <limits>
#include <locale>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace congregation::native {
namespace {
// PDF numbers cannot use exponent notation. Fixed precision is well below a
// physical printer's resolution; dimensions rounded to zero are rejected
// instead of silently creating a zero-size page or placement.
std::string pdf_number(double value, bool dimension = false) {
    if (!std::isfinite(value)) throw std::invalid_argument("Nonfinite PDF coordinate");
    // A private classic locale keeps the PDF decimal separator independent of
    // the user's locale and works with the macOS 12 C++ runtime, where the
    // floating-point to_chars overload is unavailable.
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed << std::setprecision(9) << value;
    if (!stream) throw std::invalid_argument("PDF coordinate exceeds numeric range");
    std::string text = stream.str();
    if (const auto dot = text.find('.'); dot != std::string::npos) {
        while (text.back() == '0') text.pop_back();
        if (text.back() == '.') text.pop_back();
    }
    if (text == "-0") text = "0";
    if (dimension && text == "0") throw std::invalid_argument("PDF dimension is below supported precision");
    return text;
}
double points(double millimeters) {
    const auto result = millimeters * (72.0 / 25.4);
    if (!std::isfinite(result)) throw std::invalid_argument("Paper coordinate exceeds numeric range");
    return result;
}
// The owner is responsible for selecting an actual sRGB profile. Check its
// complete ICC container structure here so truncated or inconsistent bytes
// never enter a PDF, without retaining the borrowed profile or opening a CMS.
bool valid_rgb_profile(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size()<132 || bytes.size()>std::numeric_limits<std::uint32_t>::max()) return false;
    const auto number=[&](std::size_t at) {
        return (std::uint32_t(bytes[at])<<24) | (std::uint32_t(bytes[at+1])<<16) |
               (std::uint32_t(bytes[at+2])<<8) | std::uint32_t(bytes[at+3]);
    };
    const auto signature=[&](std::size_t at,const char* expected) {
        return std::equal(bytes.begin()+static_cast<std::ptrdiff_t>(at),
                          bytes.begin()+static_cast<std::ptrdiff_t>(at+4),expected);
    };
    if (number(0)!=bytes.size() || (bytes[8]!=2 && bytes[8]!=4) || !signature(16,"RGB ") || !signature(36,"acsp") ||
        (!signature(20,"XYZ ") && !signature(20,"Lab "))) return false;
    const auto count=number(128);
    if (!count || count>(bytes.size()-132)/12) return false;
    const auto table_end=std::size_t{132}+std::size_t(count)*12;
    for (std::size_t i=0;i<count;++i) {
        const auto offset=number(132+i*12+4), length=number(132+i*12+8);
        if (offset<table_end || offset>bytes.size() || length>bytes.size()-offset || length<8) return false;
    }
    return true;
}
} // namespace

std::expected<std::vector<std::uint8_t>, std::string> encode_print_pdf(const PrintPdfRequest& request) {
    const auto& frame = request.frame;
    const auto& layout = frame.layout;
    if (!valid_rgb_profile(request.srgb_profile) || request.srgb_profile.size()>request.maximum_bytes)
        return std::unexpected("A valid explicit RGB print profile is required");
    if (layout.error != ii::print::Error::none || layout.sheets.size() != 1 ||
        layout.sheets.front().copy != 0 || layout.sheets.front().original_sheet != 0 || layout.sheets.front().placements.size() != 1 ||
        layout.sheets.front().placements.front().page != 0 || frame.extent.width <= 0 || frame.extent.height <= 0)
        return std::unexpected("A single prepared print sheet is required");
    const auto count = std::uint64_t(frame.extent.width) * std::uint64_t(frame.extent.height);
    if (count > std::numeric_limits<std::size_t>::max() / 4 || frame.rgba.size() != count * 4 ||
        count > std::numeric_limits<uLong>::max() / 3)
        return std::unexpected("Invalid or excessive print image dimensions");
    const auto& placement = layout.sheets.front().placements.front();
    const auto positive = [](double n) { return std::isfinite(n) && n > 0; };
    if (!positive(layout.paper.width) || !positive(layout.paper.height) ||
        !positive(placement.width) || !positive(placement.height) ||
        !positive(placement.clip_width) || !positive(placement.clip_height) ||
        !std::isfinite(placement.x) || !std::isfinite(placement.y) ||
        !std::isfinite(placement.clip_x) || !std::isfinite(placement.clip_y) ||
        placement.clip_x < 0 || placement.clip_y < 0 ||
        placement.clip_x + placement.clip_width > std::nextafter(layout.paper.width, std::numeric_limits<double>::infinity()) ||
        placement.clip_y + placement.clip_height > std::nextafter(layout.paper.height, std::numeric_limits<double>::infinity()))
        return std::unexpected("Invalid physical print placement");
    try {
        const auto rgb_size = static_cast<uLong>(count * 3);
        const auto compression_bound = compressBound(rgb_size);
        if (compression_bound < rgb_size || compression_bound > request.maximum_bytes ||
            compression_bound > std::numeric_limits<std::size_t>::max())
            return std::unexpected("The print PDF exceeds its encoding budget");
        std::vector<std::uint8_t> rgb(static_cast<std::size_t>(rgb_size));
        for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i) {
            if (frame.rgba[i*4+3] != 255) return std::unexpected("The print image must be opaque");
            rgb[i*3] = frame.rgba[i*4]; rgb[i*3+1] = frame.rgba[i*4+1]; rgb[i*3+2] = frame.rgba[i*4+2];
        }
        std::vector<std::uint8_t> compressed(static_cast<std::size_t>(compression_bound));
        uLongf compressed_size = compression_bound;
        if (compress2(compressed.data(), &compressed_size, rgb.data(), rgb_size, Z_DEFAULT_COMPRESSION) != Z_OK)
            return std::unexpected("Cannot compress the print image");
        compressed.resize(static_cast<std::size_t>(compressed_size));
        const auto paper_width = points(layout.paper.width), paper_height = points(layout.paper.height);
        const auto px = points(placement.x), py = points(layout.paper.height - placement.y - placement.height);
        const auto width = points(placement.width), height = points(placement.height);
        const auto cx = points(placement.clip_x), cy = points(layout.paper.height - placement.clip_y - placement.clip_height);
        const auto cw = points(placement.clip_width), ch = points(placement.clip_height);
        const auto content = std::string("q\n") + pdf_number(cx) + " " + pdf_number(cy) + " " +
            pdf_number(cw, true) + " " + pdf_number(ch, true) + " re W n\n" + pdf_number(width, true) + " 0 0 " +
            pdf_number(height, true) + " " + pdf_number(px) + " " + pdf_number(py) + " cm\n/Im0 Do\nQ\n";
        std::string output;
        const auto append = [&](std::string_view text) {
            if (output.size() > request.maximum_bytes || text.size() > request.maximum_bytes - output.size())
                throw std::length_error("The print PDF exceeds its output budget");
            output.append(text);
        };
        std::array<std::size_t, 7> offsets{};
        const auto begin = [&](std::size_t id) {
            offsets[id] = output.size();
            append(std::to_string(id) + " 0 obj\n");
        };
        // PDF 1.4 supports ICC v2.2; newer v2 profiles and v4 require PDF 1.7.
        const bool legacy_profile=request.srgb_profile[8]==2 && request.srgb_profile[9]<=0x20;
        append(legacy_profile ? "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n" : "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n");
        begin(1); append("<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
        begin(2); append("<< /Type /Pages /Count 1 /Kids [3 0 R] >>\nendobj\n");
        begin(3); append("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + pdf_number(paper_width, true) + " " +
                         pdf_number(paper_height, true) + "] /Resources << /XObject << /Im0 4 0 R >> >> /Contents 5 0 R >>\nendobj\n");
        begin(4); append("<< /Type /XObject /Subtype /Image /Width " + std::to_string(frame.extent.width) +
                         " /Height " + std::to_string(frame.extent.height) +
                         " /ColorSpace [/ICCBased 6 0 R] /BitsPerComponent 8 /Interpolate true /Filter /FlateDecode /Length " +
                         std::to_string(compressed.size()) + " >>\nstream\n");
        append(std::string_view(reinterpret_cast<const char*>(compressed.data()), compressed.size()));
        append("\nendstream\nendobj\n");
        begin(5); append("<< /Length " + std::to_string(content.size()) + " >>\nstream\n" + content + "endstream\nendobj\n");
        begin(6); append("<< /N 3 /Alternate /DeviceRGB /Length " + std::to_string(request.srgb_profile.size()) + " >>\nstream\n");
        append(std::string_view(reinterpret_cast<const char*>(request.srgb_profile.data()),request.srgb_profile.size()));
        append("\nendstream\nendobj\n");
        const auto xref = output.size();
        append("xref\n0 7\n0000000000 65535 f \n");
        for (std::size_t id = 1; id < offsets.size(); ++id) {
            if (offsets[id] > 9999999999ULL) return std::unexpected("The print PDF exceeds its cross-reference range");
            std::array<char, 32> entry{};
            const int size = std::snprintf(entry.data(), entry.size(), "%010llu 00000 n \n",
                                           static_cast<unsigned long long>(offsets[id]));
            if (size != 20) return std::unexpected("Cannot encode a PDF cross-reference");
            append(std::string_view(entry.data(), static_cast<std::size_t>(size)));
        }
        append("trailer\n<< /Size 7 /Root 1 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n");
        return std::vector<std::uint8_t>(output.begin(), output.end());
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to encode the print PDF");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot encode the print PDF: ") + error.what());
    }
}
std::expected<std::vector<std::uint8_t>, std::string>
PrintPdfEncoding::execute(const PrintPdfRequest& request) const { return encode_print_pdf(request); }
} // namespace congregation::native
