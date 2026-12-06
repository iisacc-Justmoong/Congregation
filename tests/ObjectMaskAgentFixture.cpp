#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace iiSharedCanvas;
namespace fs = std::filesystem;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }

// The test owns its input and output paths. A public-domain RGB fixture becomes
// a deterministic native document; no running application or user file is used.
void create(const fs::path& output,const fs::path& input)
{
    std::ifstream stream(input,std::ios::binary);
    const std::vector<std::uint8_t> photo((std::istreambuf_iterator<char>(stream)),{});
    require(photo.size()==384U*288U*3U,"Incomplete object fixture");
    Document document;document.extent={384,288};
    auto pixels=makeRasterLayer(384,288,0);
    for (std::size_t i=0;i<pixels.pixels.size();++i)
        pixels.pixels[i]=0xff000000U | (std::uint32_t(photo[i*3])<<16) |
                         (std::uint32_t(photo[i*3+1])<<8) | photo[i*3+2];
    document.assets.emplace_back(RasterAsset{"photo",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"source","Source"},StaticSource{"photo"}});
    const auto encoded=encodeIisc(document);require(encoded.ok(),"Cannot encode object fixture");
    iiFileProvider::native::File::create(output,
        std::string_view(reinterpret_cast<const char*>(encoded.bytes.data()),encoded.bytes.size()));
}

// Verify persistence from a detached file, including independently owned
// masks. This function only reads its explicit path and retains no resources.
void inspect(const fs::path& input,bool masked)
{
    const auto bytes=iiFileProvider::native::File::read(input);
    const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
    require(decoded.ok(),"Cannot decode object fixture");
    const auto& groups=decoded.document.relations.groups.groups();
    if (!masked) {require(groups.empty(),"Expected an unchanged document");return;}
    require(groups.size()>=2 && groups[0].mask && groups[1].mask &&
            groups[0].emptyAboveLayerId=="source" && groups[1].emptyAboveLayerId=="source" &&
            !groups[0].mask->coverage->equivalent(*groups[1].mask->coverage),
            "Object groups or their independent masks were not persisted");
}
}
int main(int argc,char** argv) try {
    require(argc==4,"Expected --create output rgb or --inspect input masked|original");
    const std::string_view operation(argv[1]), argument(argv[3]);
    if (operation=="--create") create(argv[2],argv[3]);
    else if (operation=="--inspect" && (argument=="masked" || argument=="original"))
        inspect(argv[2],argument=="masked");
    else throw std::runtime_error("Unknown fixture operation");
    return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
