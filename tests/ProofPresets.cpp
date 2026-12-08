#include <Application/AppMenu.h>
#include <Application/ProofPreviewResources.h>
#include <Canvas/ProofPreview.h>
#include <array>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> menu,std::string_view id) {
    for(auto& item:menu){if(item.id==id)return &item;if(auto* found=find(item.children,id))return found;}
    return nullptr;
}
}
int main(int argc,char** argv) try {
    require(argc==2,"Proof resource directory is required");
    auto resources=load_proof_preview_resources(std::filesystem::path{argv[1]});
    require(bool(resources),"Cannot initialize proof resources");
    auto& s=resources->settings;
    const std::array<std::uint32_t,3> pixels{0xff808080,0x40102030,0x00000000};
    const auto render=[&](ProofMode mode,const iiColorManager::ProfileData* monitor=nullptr) {
        return ProofPreview{}.execute({3,1,pixels,s.source_profile,s.display_profile,s.proof_profile,true,false,
            s.warning_argb,s.warning_opacity,s.maximum_pixels,s.maximum_profile_bytes,s.display_intent,s.proof_intent,
            s.black_point_compensation,mode,{},s.legacy_mac_gamma,monitor});
    };
    const auto c=render(ProofMode::cyan_plate),m=render(ProofMode::magenta_plate),
        y=render(ProofMode::yellow_plate),k=render(ProofMode::black_plate),cmy=render(ProofMode::cmy_plates);
    require(c && m && y && k && cmy,"An ink-plate proof failed");
    require((*c)[0]!=(*m)[0] && (*m)[0]!=(*y)[0] && (*cmy)[0]!=(*k)[0],"Distinct plates produced identical proofs");
    require(((*c)[1]>>24)==0x40 && (*c)[2]==0 && pixels[0]==0xff808080,"Proof changed alpha or source pixels");
    const auto legacy=render(ProofMode::legacy_mac_rgb),internet=render(ProofMode::internet_srgb);
    require(legacy && internet && (((*legacy)[0]>>16)&255)>128 && (*internet)[0]==pixels[0],
            "RGB proof presets did not apply their transfer conditions");
    require(!render(ProofMode::monitor_rgb),"Monitor proof accepted a missing profile");
    const auto monitor=render(ProofMode::monitor_rgb,&s.source_profile);
    require(monitor && (*monitor)[0]==pixels[0],"An sRGB monitor proof changed the gray sample");
    require(!render(ProofMode::monitor_rgb,&s.proof_profile),"Monitor proof accepted a CMYK profile");

    using congregation::ui::Action;
    for(const auto host:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                   ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        Action selected=Action::quit;auto dispatch=[&](Action value){selected=value;};
        auto menu=application_menu(dispatch,host);
        configure_proof_preview_menu(menu,dispatch,{true,false,false,ProofMode::working_cmyk,true,false,true});
        require(find(menu,"view-proof-cyan-plate")->enabled && !find(menu,"view-proof-legacy-mac-rgb")->enabled &&
                !find(menu,"view-proof-monitor-rgb")->enabled,"CMYK/Lab document accepted an RGB proof");
        configure_proof_preview_menu(menu,dispatch,{true,false,false,ProofMode::working_cmyk,true,true,false});
        require(find(menu,"view-proof-internet-srgb")->enabled && !find(menu,"view-proof-monitor-rgb")->enabled,
                "Monitor proof ignored profile availability");
        configure_proof_preview_menu(menu,dispatch,{true,false,false,ProofMode::working_cmyk,true,true,true});
        auto* item=find(menu,"view-proof-monitor-rgb");require(item->enabled && item->triggered,"Monitor proof was not enabled");
        item->triggered();require(selected==Action::proof_monitor_rgb,"Monitor proof dispatched another action");
    }
    return 0;
} catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
