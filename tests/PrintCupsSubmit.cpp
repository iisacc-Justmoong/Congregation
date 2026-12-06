#include <Print/PrintCupsSubmit.h>
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    int connection=1,destination=2,information=3;
    std::vector<std::uint8_t> pdf(150000,'x');std::copy_n("%PDF-1.4",8,pdf.begin());
    const std::vector<CupsOption> options{{"media","iso_a4_210x297mm"},{"copies","7"},{"sides","one-sided"}};
    CupsSubmitRequest request{&connection,&destination,&information,"Example",pdf,options,pdf.size()};
    auto result=prepare_cups_submission(request);
    check(result && result->size()==3 && (*result)[0].name=="media" && (*result)[1].name=="sides" &&
          (*result)[2].name=="copies" && (*result)[2].value=="1", "Default options or one-copy override were lost");
    check(options[1].value=="7", "Preflight mutated the caller's settings");
    const std::vector<CupsOption> legacy{{"PageSize","A4"},{"Copies","7"}};
    auto input=request;input.options=legacy;result=prepare_cups_submission(input);
    check(result && result->size()==2 && (*result)[0].name=="PageSize" &&
          (*result)[1].name=="copies" && (*result)[1].value=="1", "Mixed-case defaults were not preserved");
    const std::vector<CupsOption> duplicates{{"copies","1"},{"Copies","2"}};
    input.options=duplicates;check(!prepare_cups_submission(input),"Case-variant duplicate options were accepted");
    input=request;input.title=std::string("a\0b",3);
    check(!prepare_cups_submission(input),"A title containing NUL was accepted");
    input=request;input.maximum_bytes=pdf.size()-1;
    check(!prepare_cups_submission(input),"An oversized document was accepted");
    input=request;input.connection=nullptr;
    check(!prepare_cups_submission(input),"A missing explicit connection was accepted");
    std::cout << "PRINT_CUPS_PLAN_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
