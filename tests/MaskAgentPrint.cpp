#include <Agent/MaskAgent.h>
#include <Canvas/Artwork.h>
#include <Print/PrintInvocation.h>
#include <iiFileProvider>
#include <iiJson>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using Value=ii::json::Value;
using Object=Value::Object;
namespace {
int submissions=0;
bool uncertain=false;
void check(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
const Value& member(const Value& value,const char* key) {
    const auto item=value.find(key);if (!item) throw std::runtime_error(std::string("Missing ")+key);return item->get();
}
Value call(MaskAgentSession& agent,const char* method,Object params={}) {
    return agent.invoke(Value(Object{{"method",Value(method)},{"params",Value(std::move(params))}}));
}
bool ok(const Value& value) { return member(value,"ok").get<bool>()->get(); }
}
namespace congregation::native {
DesktopPrintResult execute_desktop_print(const DesktopPrintRequest& request) {
    ++submissions;
    check(request.allow_system_defaults && request.authorize_submission && request.printer_name=="Office",
          "Agent did not pass explicit printer authority");
    check(request.frame==0 && request.region.extent==iiSharedCanvas::CanvasExtent{8,8} &&
          !request.profile_bytes.empty(),"Agent print input is incomplete");
    return {uncertain ? DesktopPrintStatus::uncertain : DesktopPrintStatus::accepted,73,
            uncertain ? "Outcome unknown" : "Spooler accepted"};
}
}
int main(int argc,char** argv) try {
    check(argc==3,"Expected temporary root and explicit print resources");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(),"Cannot create an isolated agent workspace");
    MaskAgentSession agent(directory.path());
    check(ok(call(agent,"create_document",{{"width",Value(8)},{"height",Value(8)}})),"Cannot create agent document");
    const auto before=member(call(agent,"state"),"result");
    const auto revision=member(before,"revision").get<std::uint64_t>()->get();
    Object params{{"allow_print",Value(true)},{"allow_system_defaults",Value(true)},
        {"printer",Value("Office")},{"resource_directory",Value(path_text(std::filesystem::path(argv[2])))},
        {"frame",Value(std::uint64_t(0))},{"expected_revision",Value(revision)}};
    { auto denied=params;denied["allow_print"]=Value(false);check(!ok(call(agent,"print_one_copy",denied)),"Unauthorized printing was accepted"); }
    { auto denied=params;denied["allow_system_defaults"]=Value(false);check(!ok(call(agent,"print_one_copy",denied)),"Unauthorized system query was accepted"); }
    { auto stale=params;stale["expected_revision"]=Value(revision+1);check(!ok(call(agent,"print_one_copy",stale)),"Stale document request was accepted"); }
    { auto bad=params;bad["frame"]=Value(std::uint64_t(1));check(!ok(call(agent,"print_one_copy",bad)),"Invalid frame was accepted"); }
    check(submissions==0,"Rejected agent request reached the device");
    auto result=call(agent,"print_one_copy",params);check(ok(result),"One-copy agent request failed");
    const auto& accepted=member(result,"result");
    check(member(accepted,"status").get<std::string>()->get()=="accepted" &&
          member(accepted,"job_id").get<std::uint64_t>()->get()==73 && submissions==1,
          "Agent lost acceptance or submitted more than once");
    uncertain=true;result=call(agent,"print_one_copy",params);check(ok(result),"Uncertain result was hidden");
    check(member(member(result,"result"),"status").get<std::string>()->get()=="uncertain" && submissions==2,
          "Agent retried or hid an uncertain job");
    const auto after=member(call(agent,"state"),"result");
    check(member(after,"revision").get<std::uint64_t>()->get()==revision,
          "Printing changed the agent document");
    std::cout<<"MASK_AGENT_PRINT_OK\n";return 0;
} catch (const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
