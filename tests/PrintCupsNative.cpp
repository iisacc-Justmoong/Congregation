#include <Print/PrintCupsNative.h>
#include <Print/PrintCupsPrinter.h>
#include <Print/PrintCupsServer.h>
#include <stdexcept>

// This test deliberately supplies no connection or printer. It validates the
// production binding can be linked while proving bad input is rejected before
// any CUPS function is called; device behavior is covered by the fake port.
int main() {
    using namespace congregation::native;
    const CupsSubmitRequest invalid{nullptr,nullptr,nullptr,"",{},{},0};
    if (submit_cups_pdf(invalid).status != CupsSubmissionStatus::invalid)
        throw std::runtime_error("A missing printer was not rejected before submission");
    if (open_cups_printer({nullptr,"","",true,5000}) ||
        connect_cups_server({"",631,CupsServerEncryption::required,5000}))
        throw std::runtime_error("Invalid device input accessed a CUPS resource");
}
