#include <Agent/MaskAgent.h>
#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiJson>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using Value=ii::json::Value;
using Object=Value::Object;
namespace fs=std::filesystem;
namespace {
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
const Value& member(const Value& value,const char* key) {
    const auto entry=value.find(key); if(!entry) throw std::runtime_error(std::string("missing ")+key); return entry->get();
}
Value call(MaskAgentSession& agent,const char* method,Object params={}) {
    return agent.invoke(Value(Object{{"method",Value(method)},{"params",Value(std::move(params))}}));
}
Value success(Value result) {
    const auto ok=member(result,"ok").get<bool>();
    if(!ok || !ok->get()) throw std::runtime_error("agent document request failed");
    return result;
}
std::string text(const Value& value,const char* key) {
    const auto item=member(value,key).get<std::string>(); if(!item) throw std::runtime_error("invalid text"); return item->get();
}
std::uint64_t integer(const Value& value,const char* key) {
    const auto item=member(value,key).get<std::uint64_t>(); if(!item) throw std::runtime_error("invalid integer"); return item->get();
}
}
int main(int argc,char** argv) try {
    check(argc==2,"test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(),"cannot create agent document resources");
    const auto first=directory.path()/"first.iisc", second=directory.path()/"second.iisc";
    { Artwork fixture(directory.path());
      check(fixture.create(8,8)&&fixture.save(first)&&fixture.create(9,9)&&fixture.save(second),"cannot save fixtures"); }
    const auto first_bytes=iiFileProvider::native::File::read(first), second_bytes=iiFileProvider::native::File::read(second);
    MaskAgentSession agent(directory.path());
    success(call(agent,"open",{{"path",Value(path_text(first))}}));
    auto session=success(call(agent,"document_state"));
    const auto first_id=text(member(session,"result"),"active");
    check(!first_id.empty(),"first document identity missing");
    success(call(agent,"rename_layer",{{"layer_id",Value("paint-layer")},{"name",Value("Edited first")}}));
    success(call(agent,"open",{{"path",Value(path_text(second))}}));
    session=success(call(agent,"document_state"));
    const auto& both=member(session,"result");
    const auto documents=member(both,"documents").get<Value::Array>();
    const auto second_id=text(both,"active");
    check(documents && documents->get().size()==2 && second_id!=first_id,"opening another document lost the first");
    success(call(agent,"activate_document",{{"document_id",Value(first_id)}}));
    auto state=success(call(agent,"state"));
    check(member(member(state,"result"),"can_undo").get<bool>()->get(),"switching lost the first undo history");
    auto closing=success(call(agent,"close_document",{{"document_id",Value(first_id)}}));
    const auto& pending=member(closing,"result");
    check(text(pending,"status")=="pending" && text(member(pending,"effect"),"kind")=="decide_close",
          "dirty close did not request a decision");
    auto token=integer(member(pending,"effect"),"token");
    success(call(agent,"decide_document_close",{{"token",Value(token)},{"decision",Value("cancel")}}));
    closing=success(call(agent,"close_document",{{"document_id",Value(first_id)}}));
    token=integer(member(member(closing,"result"),"effect"),"token");
    success(call(agent,"decide_document_close",{{"token",Value(token)},{"decision",Value("discard")}}));
    check(iiFileProvider::native::File::read(first)==first_bytes,"discard modified the source document");
    success(call(agent,"rename_layer",{{"layer_id",Value("paint-layer")},{"name",Value("Edited second")}}));
    closing=success(call(agent,"close_all_documents"));
    token=integer(member(member(closing,"result"),"effect"),"token");
    auto saving=success(call(agent,"decide_document_close",{{"token",Value(token)},{"decision",Value("save")}}));
    const auto& save_effect=member(member(saving,"result"),"effect");
    check(text(save_effect,"kind")=="save","save decision did not request an explicit save");
    token=integer(save_effect,"token");
    success(call(agent,"save",{{"document_id",Value(second_id)},{"token",Value(token)},{"path",Value(path_text(second))}}));
    session=success(call(agent,"document_state"));
    const auto final_docs=member(member(session,"result"),"documents").get<Value::Array>();
    check(final_docs && final_docs->get().empty() && iiFileProvider::native::File::read(second)!=second_bytes,
          "confirmed save did not close and save the final document");
    const auto alias=directory.path()/"alias.png";
    fs::create_hard_link(first,alias);
    success(call(agent,"open",{{"path",Value(path_text(first))}}));
    success(call(agent,"rename_layer",{{"layer_id",Value("paint-layer")},{"name",Value("Still edited")}}));
    const auto wrong=call(agent,"open_as",{{"path",Value(path_text(alias))},{"format",Value("png")}});
    check(!member(wrong,"ok").get<bool>()->get(),"agent accepted a mismatched explicit decoder");
    success(call(agent,"open_as",{{"path",Value(path_text(alias))},{"format",Value("iisc")}}));
    session=success(call(agent,"document_state"));
    const auto unique=member(member(session,"result"),"documents").get<Value::Array>();
    state=success(call(agent,"state"));
    check(unique && unique->get().size()==1 && member(member(state,"result"),"can_undo").get<bool>()->get(),
          "agent explicit alias opening duplicated a document or discarded edits");
    const auto source_id=text(member(session,"result"),"active");
    auto copied=success(call(agent,"duplicate_document",{{"document_id",Value(source_id)},
        {"name",Value("Agent copy")},{"merge_visible",Value(true)}}));
    const auto& copied_state=member(copied,"result");
    const auto copies=member(copied_state,"documents").get<Value::Array>();
    check(copies && copies->get().size()==2 && text(copies->get().back(),"name")=="Agent copy" &&
          text(copied_state,"active")!=source_id,"agent did not return its named duplicate");
    success(call(agent,"activate_document",{{"document_id",Value(source_id)}}));
    state=success(call(agent,"state"));
    check(member(member(state,"result"),"can_undo").get<bool>()->get(),"agent duplicate lost the source history");
    const auto created=success(call(agent,"create_document",{{"width",Value(8)},{"height",Value(8)}}));
    const auto third_id=text(member(created,"result"),"active");
    success(call(agent,"rename_layer",{{"layer_id",Value("paint-layer")},{"name",Value("Third edit")}}));
    closing=success(call(agent,"close_document",{{"document_id",Value(third_id)}}));
    token=integer(member(member(closing,"result"),"effect"),"token");
    const auto blocked_purge=call(agent,"purge_histories");
    check(!member(blocked_purge,"ok").get<bool>()->get(),"agent purged history during a pending close decision");
    const auto blocked_undo_purge=call(agent,"purge_undo");
    check(!member(blocked_undo_purge,"ok").get<bool>()->get(),"agent purged undo during a pending close decision");
    success(call(agent,"decide_document_close",{{"token",Value(token)},{"decision",Value("cancel")}}));
    state=success(call(agent,"purge_undo"));
    check(!member(member(state,"result"),"can_undo").get<bool>()->get(),"agent did not purge the active undo buffer");
    success(call(agent,"activate_document",{{"document_id",Value(source_id)}}));
    state=success(call(agent,"state"));
    check(!member(member(state,"result"),"can_undo").get<bool>()->get(),
          "agent purge left another open document's history intact");
    success(call(agent,"activate_document",{{"document_id",Value(third_id)}}));
    success(call(agent,"rename_layer",{{"layer_id",Value("paint-layer")},{"name",Value("After Undo purge")}}));
    state=success(call(agent,"purge_histories"));
    check(!member(member(state,"result"),"can_undo").get<bool>()->get(),
          "existing history purge stopped working after an Undo purge");
    std::cout<<"MASK_AGENT_DOCUMENT_OK\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n'; return 1;
}
