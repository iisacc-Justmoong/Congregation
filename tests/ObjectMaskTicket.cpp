#include <Application/ObjectMaskTicket.h>
#include <stdexcept>

using namespace congregation::native;
namespace { void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);} }
int main() {
    ObjectMaskTicket a{{"doc",7,9,3,{},{{0,0},{10,10}}},"layer"};
    auto b=a;
    check(object_mask_ticket_is_current(a,b,false),"matching object-mask tickets must be current");
    b.layer_id="other";check(!object_mask_ticket_is_current(a,b,false),"changing the layer invalidates inference");
    b=a;++b.selection.revision;check(!object_mask_ticket_is_current(a,b,false),"editing the document invalidates inference");
    b=a;++b.selection.history_generation;check(!object_mask_ticket_is_current(a,b,false),"undo state invalidates inference");
    b=a;++b.selection.frame;check(!object_mask_ticket_is_current(a,b,false),"frame changes invalidate inference");
    b=a;check(!object_mask_ticket_is_current(a,b,true),"an active interaction prevents publication");
    b=a;b.layer_id.clear();check(!object_mask_ticket_is_current(a,b,false),"an absent layer cannot receive masks");
}
