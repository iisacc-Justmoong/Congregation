#include <Application/VideoImportGuard.h>
#include <stdexcept>
using namespace congregation::native;
namespace { void check(bool value,const char* text) { if(!value) throw std::runtime_error(text); } }
int main() {
    VideoImportTicket original{"document",7,9,3,{{0,0},{10,10}},"layer"};auto current=original;
    check(video_import_ticket_is_current(original,current,false),"An unchanged import ticket was rejected");
    ++current.revision;check(!video_import_ticket_is_current(original,current,false),"Changed document accepted");
    current=original;++current.generation;check(!video_import_ticket_is_current(original,current,false),"Changed history accepted");
    current=original;++current.frame;check(!video_import_ticket_is_current(original,current,false),"Changed frame accepted");
    current=original;current.canvas.origin.x++;check(!video_import_ticket_is_current(original,current,false),"Changed canvas accepted");
    current=original;current.layer="other";check(!video_import_ticket_is_current(original,current,false),"Changed layer accepted");
    current=original;current.document="other";check(!video_import_ticket_is_current(original,current,false),"Changed session accepted");
    check(!video_import_ticket_is_current(original,original,true),"Active interaction accepted");
}
