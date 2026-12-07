#include <Timeline/TimelineView.h>
#include <Shared/Style.h>
#include <Workspace/EditorBackend.h>
#include <iiGUI/WidgetState.h>
#include <iiSharedCanvas>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace ii::gui;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
template<class T>T take(ii::core::Result<T> value) {
    if (!value) {if (value.error().cause) std::rethrow_exception(value.error().cause);throw std::runtime_error(value.error().message);}
    return std::move(*value);
}
void good(ii::core::Result<void> value) {if (!value) throw std::runtime_error(value.error().message);}
Widget find(const std::shared_ptr<detail::WidgetState>& tree,std::string_view suffix) {
    const auto snapshots=take(tree->snapshots());
    const auto found=std::ranges::find_if(snapshots,[&](const auto& value){return value.id.ends_with(suffix);});
    if (found==snapshots.end()) throw std::runtime_error("timeline widget is unavailable");
    return take(tree->find(found->id));
}
iiSharedCanvas::Document document() {
    using namespace iiSharedCanvas;
    Document value;value.extent={2,2};
    TimelineProject project;project.id="project";project.activeSequenceId="sequence";
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase={1,24};sequence.editingFrameRate={24,1};
    sequence.durationTicks=100;sequence.canvasExtent={2,2};
    TimelineVideoTrack track;track.properties.id="video";
    TimelineVideoClip clip;clip.properties.id="a";clip.properties.name="Clip A";
    clip.properties.timelineRange={10,10};clip.properties.sourceRange={0,10};
    clip.properties.source=TimelineGeneratedReference{"generated",TimelineStreamKind::Video,{1,24},{}};
    track.clips.push_back(std::move(clip));sequence.tracks.emplace_back(std::move(track));
    TimelineVideoTrack second;second.properties.id="other";sequence.tracks.emplace_back(std::move(second));
    project.sequences.push_back(std::move(sequence));value.sequenceProject=std::move(project);return value;
}
}
int main(int argc,char** argv) try {
    require(argc==2,"the Figma resource directory is required");
    auto tree=std::make_shared<detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"host",{1400,400}));
    auto model=std::make_shared<congregation::ui::EditorBackend>();
    auto view=std::make_shared<TimelineView>(model,argv[1]);
    good(host.set_content([&](auto& builder)->ii::core::Result<void>{view->build(builder,{});return builder.retain(view);}));
    model->timeline->state.set({0,24,100./24,false});
    auto state=model->timeline->sequence.get();state.active=true;state.sequence_id="sequence";
    state.first_track_is_bottom=false;state.maximum_items=4096;state.target_track_ids={"video"};
    state.selected_clip_ids={"a"};model->timeline->sequence.set(state);
    auto input=document();view->refresh_document(input,"");
    (void)take(tree->drawing_snapshot({1400,400}));
    const auto ruler=take(find(tree,"/timeline-ruler").snapshot()).bounds;
    const auto first=take(find(tree,"/retained-row-0").snapshot()).bounds;
    const auto second=take(find(tree,"/retained-row-1").snapshot()).bounds;
    const auto pitch=(ruler.width-Metric::timelineColumnsWidth)/100.;
    require(pitch>1,"test timeline has no visible frame geometry");
    const auto x=ruler.x+Metric::timelineColumnsWidth+15*pitch;
    const auto y=first.y+first.height/2;
    int selections=0,begins=0,previews=0,commits=0,cancels=0;
    double committed=0;
    model->sequence_clip_selection_requested=[&](std::string track,std::string clip,bool additive) {
        require(track=="video" && clip=="a" && !additive,"incorrect clip selection intent");++selections;
    };
    model->sequence_move_begin=[&]{++begins;return true;};
    model->sequence_move_preview=[&](double delta,double scale,double tolerance)->std::optional<SequenceMovePreview> {
        require(std::abs(scale-pitch)<.01 && tolerance>0,"drag geometry differs from the timeline view");
        ++previews;return SequenceMovePreview{std::round(delta),30};
    };
    model->sequence_move_commit=[&](double delta,double,double){++commits;committed=delta;};
    model->sequence_move_cancel=[&]{++cancels;};
    const auto down=[&]{good(tree->input({.kind=WidgetInputKind::pointer_down,.x=x,.y=y,.buttons=1}));};
    const auto move=[&](double px,double py){good(tree->input({.kind=WidgetInputKind::pointer_move,.x=px,.y=py,.buttons=1}));};
    const auto up=[&](double px,double py){good(tree->input({.kind=WidgetInputKind::pointer_up,.x=px,.y=py}));};
    down();up(x,y);
    require(selections==1 && begins==0 && commits==0,"a click unexpectedly began a clip move");
    down();move(x+10*pitch,y);
    require(begins==1 && previews==1 && commits==0,"drag did not request an owner-approved preview");
    up(x+10*pitch,y);
    require(commits==1 && std::abs(committed-10)<.01 && cancels==0,"drag did not publish its final geometry");
    down();move(x+6*pitch,y);
    good(tree->input({.kind=WidgetInputKind::key_down,.key=WidgetKey::escape}));
    if (cancels!=1 || commits!=1)
        std::cerr<<"cancel diagnostics: begins="<<begins<<" previews="<<previews<<" commits="<<commits<<" cancels="<<cancels<<'\n';
    require(cancels==1 && commits==1,"Escape did not cancel the pending move");
    down();move(x+6*pitch,y);
    good(tree->input({.kind=WidgetInputKind::pointer_cancel,.x=x+6*pitch,.y=y}));
    require(cancels==2 && commits==1,"pointer cancellation did not discard the pending move");
    down();move(x+6*pitch,y);up(x+6*pitch,second.y+second.height/2);
    require(cancels==3 && commits==1,"a cross-track drop silently moved the clip on its original track");
    int track_previews=0,track_commits=0;
    model->sequence_track_move_preview=[&](double delta,double scale,double tolerance,std::string source,std::string target)
        ->std::optional<SequenceMovePreview> {
        require(source=="video" && target=="other" && std::abs(delta)<.01 && std::abs(scale-pitch)<.01 && tolerance>0,
                "a vertical drag did not pass its track identities or geometry");
        ++track_previews;return SequenceMovePreview{0,10,{{source,target}}};
    };
    model->sequence_track_move_commit=[&](double delta,double,double,std::string source,std::string target) {
        require(source=="video" && target=="other" && std::abs(delta)<.01,
                "a vertical drop committed the wrong destination");
        ++track_commits;
    };
    down();move(x,second.y+second.height/2);
    require(track_previews==1 && track_commits==0,"a vertical drag did not request a track-aware preview");
    const auto drawing=take(tree->drawing_snapshot({1400,400}));
    std::vector<double> label_positions;
    const auto collect=[&](const auto& texts) {
        for (const auto& run:texts) if (run.text=="Clip A") label_positions.push_back(run.bounds.y);
    };
    collect(drawing.texts);
    for (const auto& layer:drawing.overlays) collect(layer.texts);
    for (const auto& scene:drawing.scenes) for (const auto& layer:scene.layers) collect(layer.texts);
    require(!label_positions.empty() && std::ranges::all_of(label_positions,[&](double position) {
        return position>=second.y && position<second.y+second.height;
    }),"the cross-track preview was not painted on the destination row");
    up(x,second.y+second.height/2);
    require(track_commits==1 && cancels==3 && commits==1,"a vertical drag did not commit exactly once");
    good(host.clear_content());tree->close();
    std::cout<<"SEQUENCE_MOVE_VIEW_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
