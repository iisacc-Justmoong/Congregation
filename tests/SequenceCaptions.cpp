#include <Application/AppMenu.h>
#include <Application/SequenceCaptionPolicy.h>
#include <Canvas/Artwork.h>
#include <Timeline/SequenceCommands.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <array>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
using congregation::ui::Action;

namespace {
void require(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}

TimelineSubtitleClip caption(std::string id,std::int64_t start,std::int64_t duration,
                             TimelineTimeBase time_base={1,24}) {
    TimelineSubtitleClip clip;
    clip.properties.id=std::move(id);
    clip.properties.source=TimelineGeneratedReference{"text",TimelineStreamKind::Subtitle,time_base,{}};
    clip.properties.timelineRange={start,duration};
    clip.properties.sourceRange={0,duration};
    clip.text=clip.properties.id;
    return clip;
}

TimelineProject project() {
    TimelineProject value;value.id="project";value.activeSequenceId="sequence";
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase={1,24};
    sequence.editingFrameRate={24,1};sequence.durationTicks=100;sequence.canvasExtent={2,2};
    TimelineSubtitleTrack track;track.properties.id="captions";
    track.clips={caption("first",10,10),caption("second",30,10),caption("third",60,10)};
    TimelineSubtitleTrack hidden;hidden.properties.id="hidden";hidden.properties.enabled=false;
    hidden.clips={caption("disabled",45,5)};
    sequence.tracks.emplace_back(std::move(track));sequence.tracks.emplace_back(std::move(hidden));
    value.sequences.push_back(std::move(sequence));return value;
}

Document document() {
    Document doc;doc.extent={2,2};
    doc.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xff123456U)});
    doc.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"pixels"}});
    doc.sequenceProject=project();return doc;
}

ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items,std::string_view id) {
    for (auto& item:items) {
        if (item.id==id) return &item;
        if (auto* child=find(item.children,id)) return child;
    }
    return nullptr;
}

void menu_contract() {
    for (auto backend:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                 ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        std::vector<Action> calls;
        auto dispatch=[&](Action action){calls.push_back(action);};
        auto menu=application_menu(dispatch,backend);
        SequenceMenuState state{};state.available=true;state.active=true;state.idle=true;
        state.has_captions=true;state.has_caption_tracks=true;state.has_targeted_caption_tracks=true;
        state.has_caption_merge_selection=true;
        state.has_editable_caption_target=true;
        state.has_caption_split_target=true;
        configure_sequence_commands(menu,dispatch,state);
        auto* add=find(menu,"sequence-caption-add-track");
        auto* insert=find(menu,"sequence-caption-add");
        auto* split=find(menu,"sequence-caption-split");
        auto* next=find(menu,"sequence-caption-next");
        auto* previous=find(menu,"sequence-caption-previous");
        auto* hide=find(menu,"sequence-caption-hide");
        auto* active=find(menu,"sequence-caption-show-active");
        auto* merge=find(menu,"sequence-caption-merge");
        auto* deferred=find(menu,"sequence-caption-edit");
        require(add && !add->enabled && !add->triggered && insert && insert->enabled && insert->triggered &&
                split && split->enabled && split->triggered &&
                next && next->enabled && next->triggered &&
                previous && previous->enabled && previous->triggered && hide && hide->enabled && hide->triggered &&
                merge && merge->enabled && merge->triggered && active && active->enabled &&
                deferred && !deferred->enabled &&
                !deferred->triggered,"caption menu state is incorrect");
        insert->triggered();split->triggered();next->triggered();previous->triggered();hide->triggered();merge->triggered();
        require(calls==std::vector<Action>{Action::sequence_add_caption,
                Action::sequence_split_caption,Action::sequence_next_caption,
                Action::sequence_previous_caption,Action::sequence_hide_caption_tracks,Action::sequence_merge_captions},
                "caption menu dispatch is incorrect");
        state.caption_visibility=CaptionTrackVisibility::hidden;state.has_captions=false;
        state.has_editable_caption_target=false;state.has_caption_split_target=false;
        configure_sequence_commands(menu,dispatch,state);
        require(hide->checked && !next->enabled && !next->triggered && !insert->enabled && !insert->triggered &&
                !split->enabled && !split->triggered,
                "caption state did not revoke unavailable operations");
        state.caption_visibility=CaptionTrackVisibility::targeted;state.has_targeted_caption_tracks=false;
        configure_sequence_commands(menu,dispatch,state);
        require(active->checked && !active->enabled && !active->triggered,"active caption target was not revoked");
    }
    require(caption_track_visible(CaptionTrackVisibility::all,false) &&
            !caption_track_visible(CaptionTrackVisibility::hidden,true) &&
            caption_track_visible(CaptionTrackVisibility::targeted,true) &&
            !caption_track_visible(CaptionTrackVisibility::targeted,false),"caption row visibility is incorrect");
}
}

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(document()) && artwork.save(std::filesystem::path{argv[3]}),"cannot save caption fixture");
        return 0;
    }
    require(argc==3,"an isolated resources directory and caption policy are required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(),"cannot create a caption fixture directory");
    const auto input=project();require(validateTimelineProject(input).ok(),"invalid caption fixture");
    const auto policy=parse_sequence_caption_policy(iiFileProvider::native::File::read(argv[2]));
    require(policy && policy->default_duration_milliseconds==3000 && policy->initial_text=="New Caption" &&
            policy->font_family=="Pretendard" && policy->font_size_permyriad==400 &&
            policy->side_margin_permyriad==500 && policy->bottom_margin_permyriad==700 &&
            policy->maximum_height_permyriad==3500 &&
            !parse_sequence_caption_policy("{\"version\":1,\"default_duration_milliseconds\":0,\"initial_text\":\"x\"}"),
            "caption policy was not read or validated");
    const auto insertion=plan_sequence_caption_insert({input,"sequence","captions","inserted","New Caption",20,3000,1024});
    const auto* insertion_track=insertion ? std::get_if<TimelineSubtitleTrack>(findTimelineTrack(insertion->project.sequences[0],"captions")) : nullptr;
    require(insertion && insertion->start_ticks==20 && insertion->duration_ticks==10 && insertion_track &&
            insertion_track->clips.size()==4 && insertion_track->clips.back().text=="New Caption" &&
            std::get<TimelineSubtitleTrack>(input.sequences[0].tracks[0]).clips.size()==3,
            "caption insertion did not preserve the input and the next caption");
    const auto projected=project_sequence({insertion->project,"sequence",{},false,1024});
    require(projected && projected->tracks[0].clips.back().display_label=="New Caption" &&
            projected->tracks[0].clips.back().name.empty(),"caption text was not projected without changing its authored name");
    require(!plan_sequence_caption_insert({input,"sequence","captions","overlap","Text",35,3000,1024}) &&
            !plan_sequence_caption_insert({input,"sequence","captions","first","Text",20,3000,1024}) &&
            !plan_sequence_caption_insert({input,"sequence","captions","empty","",20,3000,1024}) &&
            !plan_sequence_caption_insert({input,"sequence","captions","zero","Text",20,0,1024}),
            "caption insertion accepted overlap, duplicate identity, empty text or zero duration");
    auto locked=input;std::get<TimelineSubtitleTrack>(locked.sequences[0].tracks[0]).properties.locked=true;
    require(!plan_sequence_caption_insert({locked,"sequence","captions","locked","Text",20,3000,1024}),
            "caption insertion changed a locked track");
    const auto split=plan_sequence_caption_split({input,"sequence","captions","split",15,1024});
    const auto* split_track=split ? std::get_if<TimelineSubtitleTrack>(findTimelineTrack(split->project.sequences[0],"captions")) : nullptr;
    require(split && split->left_clip_id=="first" && split->right_clip_id=="split-clip-1" && split_track &&
            split_track->clips.size()==4 && split_track->clips[0].text=="first" && split_track->clips[1].text=="first" &&
            split_track->clips[0].properties.timelineRange==TimelineTickRange{10,5} &&
            split_track->clips[1].properties.timelineRange==TimelineTickRange{15,5},
            "caption split lost text or used the wrong playhead range");
    require(!plan_sequence_caption_split({input,"sequence","captions","split",10,1024}) &&
            !plan_sequence_caption_split({locked,"sequence","captions","split",15,1024}),
            "caption split accepted a boundary or locked track");
    const std::vector<std::string> split_ids{"first","split-clip-1"};
    const auto rejoined=plan_sequence_caption_merge({split->project,"sequence",split_ids,1024,1024});
    const auto* rejoined_track=rejoined ? std::get_if<TimelineSubtitleTrack>(findTimelineTrack(rejoined->project.sequences[0],"captions")) : nullptr;
    require(rejoined && rejoined_track && rejoined_track->clips[0].text=="first first" &&
            rejoined_track->clips[0].properties.timelineRange==TimelineTickRange{10,10} &&
            rejoined_track->clips[0].properties.sourceRange==TimelineTickRange{0,10},
            "split captions could not be merged without losing timing or text");
    const std::vector<std::string> selected{"first","second"};
    const auto merged=plan_sequence_caption_merge({input,"sequence",selected,1024,1024});
    const auto* merged_track=merged ? std::get_if<TimelineSubtitleTrack>(findTimelineTrack(merged->project.sequences[0],"captions")) : nullptr;
    require(merged && merged->clip_id=="first" && merged_track && merged_track->clips.size()==2 &&
            merged_track->clips[0].text=="first second" && merged_track->clips[0].properties.timelineRange==TimelineTickRange{10,30} &&
            std::get<TimelineSubtitleTrack>(input.sequences[0].tracks[0]).clips.size()==3,
            "caption merge lost content, timing or detached ownership");
    const std::vector<std::string> separated{"first","third"};
    require(!plan_sequence_caption_merge({input,"sequence",separated,1024,1024}) &&
            !plan_sequence_caption_merge({input,"sequence",selected,1024,3}),"caption merge ignored selection or text budget");
    auto incompatible=input;
    std::get<TimelineSubtitleTrack>(incompatible.sequences[0].tracks[0]).clips[1].style.fontSize=42;
    require(!plan_sequence_caption_merge({incompatible,"sequence",selected,1024,1024}),"caption merge discarded a different style");
    const auto next=navigate_sequence_caption({input,"sequence",15,false,1024});
    const auto previous=navigate_sequence_caption({input,"sequence",35,true,1024});
    const auto end=navigate_sequence_caption({input,"sequence",60,false,1024});
    require(next && *next && **next==30 && previous && *previous && **previous==10 && end && !*end,
            "caption navigation did not follow neighboring enabled segments");
    require(!navigate_sequence_caption({input,"sequence",0,false,4}) &&
            !navigate_sequence_caption({input,"missing",0,false,1024}),"caption navigation ignored bounds or identity");
    auto coarse=input;auto& seq=coarse.sequences[0];seq.timeBase={1,1};seq.editingFrameRate={120,1};seq.durationTicks=5;
    TimelineSubtitleTrack coarse_track;coarse_track.properties.id="coarse";
    coarse_track.clips.push_back(caption("coarse-clip",2,1,{1,1}));seq.tracks.clear();seq.tracks.emplace_back(coarse_track);
    const auto rounded=navigate_sequence_caption({coarse,"sequence",0,false,1024});
    require(rounded && *rounded && **rounded==180,"coarse tick navigation rounded outside the first displayable frame");

    Artwork artwork(directory.path());require(artwork.replace(document()),"cannot open caption document");
    const auto before=artwork.snapshot();const auto revision=artwork.revision();
    require(artwork.publish_sequence_project(insertion->project,revision),"cannot publish caption insertion");
    const auto first_insertion=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==before && artwork.redo() && artwork.snapshot()==first_insertion &&
            artwork.undo() && artwork.snapshot()==before,"caption insertion was not one undoable edit");
    const auto merge_plan=plan_sequence_caption_merge({*artwork.document().sequenceProject,"sequence",selected,1024,1024});
    require(merge_plan && artwork.publish_sequence_project(merge_plan->project,artwork.revision()),"cannot publish caption merge");
    const auto after_merge=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==before && artwork.redo() && artwork.snapshot()==after_merge,
            "caption merge was not one undoable edit");
    const auto insert_plan=plan_sequence_caption_insert({*artwork.document().sequenceProject,"sequence","captions",
        "new-caption","New Caption",45,3000,1024});
    require(insert_plan && artwork.publish_sequence_project(insert_plan->project,artwork.revision()),"cannot publish caption insertion");
    const auto after_insert=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==after_merge && artwork.redo() && artwork.snapshot()==after_insert,
            "caption insertion was not one undoable edit");
    const auto split_plan=plan_sequence_caption_split({*artwork.document().sequenceProject,"sequence","captions",
                                                        "edit-split",50,1024});
    require(split_plan && artwork.publish_sequence_project(split_plan->project,artwork.revision()),"cannot publish caption split");
    const auto after_split=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==after_insert && artwork.redo() && artwork.snapshot()==after_split,
            "caption split was not one undoable edit");
    menu_contract();return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());return 1;
}
