#include <Canvas/Artwork.h>
#include <Document/VideoExtensions.h>
#include <iiFileProvider>
#include <cstdio>
#include <stdexcept>
using namespace congregation::native;
namespace { void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); } }
// A codec-disabled kit rejects before opening any caller-supplied file and
// must leave the owner's document and history intact.
int main(int argc,char** argv) try {
    check(argc==2,"A resource directory is required");
    iiFileProvider::native::TemporaryDirectory temp(argv[1]);check(temp.isValid(),"Cannot prepare resources");
    Artwork art(temp.path());check(art.create(4,4),"Cannot create document");
    check(!video_import_supported(),"The disabled decoder backend was misreported");
    const auto before=art.snapshot();const auto revision=art.revision();std::string warning="stale";
    check(!art.import_video(temp.path()/"unavailable.mp4",0,0,0,&warning) &&
          art.error().find("unavailable")!=std::string::npos && warning.empty() &&
          art.snapshot()==before && art.revision()==revision,"Disabled video import was not rejected atomically");
    return 0;
} catch(const std::exception& error) {std::fprintf(stderr,"%s\n",error.what());return 1;}
