#include <Application/AppMenu.h>
#include <Application/MeasurementDataPointMenu.h>
#include <Application/MeasurementDataPoints.h>
#include <Application/MeasurementScaleMenu.h>
#include <Application/DocumentMenu.h>
#include <Application/PixelRatioMenu.h>
#include <Application/PixelRatioBuiltins.h>
#include <iiFileProvider>

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

using namespace congregation::native;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

ii::gui::AppMenuItem* find(std::vector<ii::gui::AppMenuItem>& items, std::string_view id) {
    for (auto& item:items) {
        if (item.id==id) return &item;
        if (auto* found=find(item.children,id)) return found;
    }
    return nullptr;
}

// Exercise real settings writes in a test-owned resource directory. A stale
// writer must neither replace another owner's bytes nor advance its snapshot.
void persistence(const std::filesystem::path& root) {
    MeasurementDataPointSession session{root/"measurement-data-points.json"};
    require(execute_measurement_data_points(session,{}).has_value() && session.loaded &&
            !session.selected_points && !session.selected_preset && session.entries.empty(),
            "A missing settings file did not use the all-points default");
    MeasurementDataPointRequest request;
    request.operation=MeasurementDataPointOperation::define;
    request.expected_generation=session.generation;
    request.preset={"shape","Shape",{"selection.area","selection.perimeter"}};
    require(execute_measurement_data_points(session,request).has_value(),"Cannot define a data point preset");
    const auto generation=session.generation;
    const auto original=iiFileProvider::native::File::read(session.path);
    request.expected_generation=generation; request.preset={"shape","Duplicate",{"selection.area"}};
    require(!execute_measurement_data_points(session,request) && session.generation==generation &&
            iiFileProvider::native::File::read(session.path)==original,
            "A duplicate preset changed the settings");
    request.preset={"invalid","Invalid",{"selection.area","selection.area"}};
    require(!execute_measurement_data_points(session,request) && session.generation==generation,
            "Duplicate data points were accepted");
    request.preset={"empty","Empty",{}};
    require(execute_measurement_data_points(session,request).has_value(),"Cannot save an empty data point set");
    request={};request.operation=MeasurementDataPointOperation::select;
    request.expected_generation=generation; request.preset.id="shape";
    require(!execute_measurement_data_points(session,request),"A stale selection was accepted");
    request.expected_generation=session.generation;
    require(execute_measurement_data_points(session,request).has_value() &&
            session.selected_preset=="shape" && session.selected_points && session.selected_points->size()==2,
            "Selecting a preset did not publish its points");
    MeasurementDataPointSession reopened{session.path};
    require(execute_measurement_data_points(reopened,{}).has_value() &&
            reopened.entries==session.entries && reopened.selected_points==session.selected_points &&
            reopened.selected_preset==session.selected_preset,"The selected preset was not persisted");
    request.expected_generation=reopened.generation;request.preset.id="empty";
    require(execute_measurement_data_points(reopened,request).has_value() && reopened.selected_points &&
            reopened.selected_points->empty(),"An explicit empty set became the all-points default");
    request.expected_generation=session.generation;request.preset.id="shape";
    const auto before_conflict=session.original;
    require(!execute_measurement_data_points(session,request) && session.selected_preset=="shape",
            "A repeated selection accepted a stale settings snapshot");
    request.preset.id="empty";
    require(!execute_measurement_data_points(session,request) && session.original==before_conflict,
            "A conflicting external write was overwritten");
    request={};request.operation=MeasurementDataPointOperation::erase;
    request.expected_generation=reopened.generation;request.preset.id="empty";
    require(execute_measurement_data_points(reopened,request).has_value() && !reopened.selected_preset &&
            reopened.selected_points && reopened.selected_points->empty(),
            "Deleting a selected preset discarded its active data points");
    request={};request.operation=MeasurementDataPointOperation::select_all;
    request.expected_generation=reopened.generation;
    require(execute_measurement_data_points(reopened,request).has_value() && !reopened.selected_points,
            "All-points selection did not restore the default");
    const auto stable=reopened.entries;const auto stable_generation=reopened.generation;
    { std::ofstream out(reopened.path,std::ios::binary|std::ios::trunc); out << "{\"version\":true}"; }
    require(!execute_measurement_data_points(reopened,{}) && reopened.entries==stable &&
            reopened.generation==stable_generation,"Invalid settings altered a live session");
}

// The menu tests inspect detached trees and callbacks for all desktop hosts;
// no native window or application process is started.
void menus() {
    MeasurementDataPointSession session; session.loaded=true; session.generation=7;
    for (int i=0;i<6;++i) session.entries.push_back({"id-"+std::to_string(i),
        "Preset "+std::to_string(i),{"selection.area"}});
    session.selected_preset="id-1";session.selected_points=session.entries[1].points;
    for (auto platform:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                  ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        auto menu=application_menu([](auto){},platform);
        auto* data=find(menu,"image-analysis-data-points");
        require(data && data->children.size()==1 && !data->children.front().enabled,
                "The deferred custom editor was exposed");
        std::string selected;std::size_t page=99;
        require(project_measurement_data_point_menu(menu,session,true,0,
            [&](std::string id){selected=std::move(id);},[&](std::size_t value){page=value;}),
            "Cannot project saved presets");
        data=find(menu,"image-analysis-data-points");
        require(data && data->children.size()==7 && data->children[2].checked &&
                measurement_data_point_reserved_capacity(menu)==0,
                "The first preset page or its capacity was incorrect");
        data->children[2].triggered();data->children.back().triggered();
        require(selected=="id-1" && page==1,"Preset or page callback lost its identity");
        require(project_measurement_data_point_menu(menu,session,true,1,
            [&](std::string id){selected=std::move(id);},[&](std::size_t value){page=value;}),
            "Cannot project the second preset page");
        data=find(menu,"image-analysis-data-points");
        require(data && data->children.size()==5 && data->children[1].title=="Preset 4" &&
                measurement_data_point_reserved_capacity(menu)==2,"The second preset page was incorrect");
        PixelRatioMenuState ratios{default_pixel_ratio_catalog(),1,1,true,true};
        ratios.page_size=pixel_ratio_menu_page_size;
        const auto doc=document_menu_reserved_capacity(menu);
        const auto scale=measurement_scale_reserved_capacity(menu);
        const auto points=measurement_data_point_reserved_capacity(menu);
        require(doc && scale && points,"Cannot reserve independent dynamic menus");
        ratios.reserved_menu_items=*doc+*scale+*points;
        require(update_pixel_ratio_menu(menu,ratios,[](std::string){},[](std::size_t){}),
                "Data point presets exceeded the native menu budget");
    }
}
} // namespace

int main(int argc,char** argv) try {
    require(argc==2,"A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory{std::filesystem::path{argv[1]}};
    require(directory.isValid(),"Cannot create a data point test directory");
    persistence(directory.path());menus();
    std::cout<<"MEASUREMENT_DATA_POINTS_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
