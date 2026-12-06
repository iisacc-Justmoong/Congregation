#include <Application/ObjectInstanceResources.h>
#include <iiFileProvider>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace congregation::native;
namespace {
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
void replace_once(std::string& text,const std::string& from,const std::string& to) {
    const auto at=text.find(from);check(at!=std::string::npos,"expected manifest fixture field");
    text.replace(at,from.size(),to);
}
}
int main(int argc,char** argv) try {
    check(argc==3,"provide the model and an isolated temporary directory");
    const auto package=std::filesystem::absolute(argv[1]);
    const auto temporary=std::filesystem::absolute(argv[2])/"object-instance-resources";
    check(!std::filesystem::exists(temporary) && !std::filesystem::is_symlink(temporary),
          "the isolated test directory is occupied");
    auto manifest=iiFileProvider::native::File::read(package/"model.json",65536);
    const auto parsed=parse_object_instance_manifest(manifest,package);
    check(parsed && parsed->model.decoder.input_width==550 && parsed->model.decoder.input_height==550 &&
          parsed->model.decoder.levels.size()==5 && parsed->model.input_blob=="in0" &&
          parsed->model.prototype_blob=="149" && parsed->model.parameters==package/"model.param",
          "parse the explicitly supplied model descriptor");
    check(!parse_object_instance_manifest("{}",package),"reject an incomplete manifest");
    auto traversal=manifest;replace_once(traversal,"model.param","../escape");
    check(!parse_object_instance_manifest(traversal,package),"reject model paths outside their directory");
    auto bad_threads=manifest;replace_once(bad_threads,"\"threads\": 1","\"threads\": 0");
    check(!parse_object_instance_manifest(bad_threads,package),"reject invalid worker limits");
    check(!parse_object_instance_manifest(manifest,"relative"),"reject a relative model directory");
    check(!load_object_instance_resources(package,1),"enforce the aggregate model byte limit");
    const auto actual=load_object_instance_resources(package,128U*1024U*1024U);
    check(actual && actual->model.decoder.levels.size()==5,"verify the real pinned model resources");
    const auto graph_hash=iiFileProvider::native::sha256("abc");
    const auto weights_hash=iiFileProvider::native::sha256("def");
    auto fake=manifest;
    replace_once(fake,parsed->parameter_sha256,graph_hash);
    replace_once(fake,parsed->weights_sha256,weights_hash);
    std::filesystem::create_directories(temporary);
    {std::ofstream f(temporary/"model.param",std::ios::binary);f<<"abc";}
    {std::ofstream f(temporary/"model.bin",std::ios::binary);f<<"def";}
    {std::ofstream f(temporary/"model.json",std::ios::binary);f<<fake;}
    check(load_object_instance_resources(temporary,6).has_value(),"accept verified bounded model files");
    {std::ofstream f(temporary/"model.bin",std::ios::binary);f<<"bad";}
    check(!load_object_instance_resources(temporary,6),"reject changed model weights");
    std::filesystem::remove(temporary/"model.json");std::filesystem::remove(temporary/"model.param");
    std::filesystem::remove(temporary/"model.bin");
    std::filesystem::remove(temporary);
    std::cout<<"OBJECT_INSTANCE_RESOURCES_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
