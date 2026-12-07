#include <Canvas/Artwork.h>
#include <Timeline/SequenceCommands.h>
#include <Timeline/SequenceMove.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

template<class Clip>
Clip generated(const char* id,TimelineStreamKind kind,std::int64_t start,std::int64_t duration,
               TimelineTimeBase base={1,24}) {
    Clip clip;clip.properties.id=id;clip.properties.timelineRange={start,duration};
    clip.properties.sourceRange={0,duration};
    clip.properties.source=TimelineGeneratedReference{"generated",kind,base,{}};
    return clip;
}
TimelineMarker marker(const char* id,std::int64_t position) {
    TimelineMarker result;result.id=id;result.range={position,0};return result;
}
TimelineProject project() {
    TimelineProject result;result.id="project";result.activeSequenceId="sequence";
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase={1,24};
    sequence.editingFrameRate={24,1};sequence.durationTicks=100;sequence.canvasExtent={2,2};
    sequence.audioSampleRate=48000;sequence.audioChannelLayout="stereo";
    sequence.markers.push_back(marker("sequence-marker",25));
    TimelineVideoTrack video;video.properties.id="video";video.properties.markers.push_back(marker("track-marker",45));
    auto a=generated<TimelineVideoClip>("a",TimelineStreamKind::Video,10,10);
    auto b=generated<TimelineVideoClip>("b",TimelineStreamKind::Video,30,10);
    a.properties.linkGroupId="linked";b.properties.markers.push_back(marker("clip-marker",6));
    video.clips.push_back(a);video.clips.push_back(b);
    TimelineAudioTrack audio;audio.properties.id="audio";
    auto c=generated<TimelineAudioClip>("c",TimelineStreamKind::Audio,10,10);
    c.properties.linkGroupId="linked";audio.clips.push_back(c);
    sequence.tracks.emplace_back(std::move(video));sequence.tracks.emplace_back(std::move(audio));
    TimelineVideoTrack second_video;second_video.properties.id="video2";
    sequence.tracks.emplace_back(std::move(second_video));
    sequence.linkGroups.push_back({"linked",{"a","c"},false});
    result.sequences.push_back(std::move(sequence));return result;
}
Document document() {
    Document result;result.extent={2,2};
    result.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xff123456U)});
    result.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"pixels"}});
    result.sequenceProject=project();return result;
}
const TimelineClipProperties& clip(const TimelineProject& input,const char* id) {
    const auto found=findTimelineClip(input.sequences.front(),id);
    if (!found) throw std::runtime_error("fixture clip is missing");
    return timelineClipProperties(found);
}
}

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(document()) && artwork.save(std::filesystem::path{argv[3]}),"cannot save sequence fixture");
        return 0;
    }
    require(argc==2,"an isolated resource directory is required");
    const auto input=project(),before=input;
    const auto validated=validateTimelineProject(input);
    if (!validated.ok()) throw std::runtime_error(validated.issues.front().message);
    const auto targets=project_sequence_snap_targets({input,"sequence",{},std::nullopt,4096});
    require(targets && *targets==std::vector<double>{0,10,20,25,30,36,40,45,100},
            "sequence, track, clip and sequence-boundary snap targets differ");
    const std::vector<std::string> linked{"a","c"};
    const auto excluded=project_sequence_snap_targets({input,"sequence",linked,60,4096});
    require(excluded && *excluded==std::vector<double>{0,25,30,36,40,45,60,100},
            "moving clip boundaries were not excluded or the playhead was omitted");
    require(!project_sequence_snap_targets({input,"sequence",{},std::nullopt,2}),
            "target collection ignored its work budget");
    const auto gap=[&](std::uint64_t frame,bool all,bool previous,std::vector<std::string> tracks={}) {
        return navigate_sequence_gap({input,"sequence",std::move(tracks),frame,all,previous,4096});
    };
    const auto next=gap(0,true,false),previous=gap(50,true,true),track=gap(10,false,false,{"video"});
    require(next && *next && **next==20 && previous && *previous && **previous==40 &&
            track && *track && **track==20,"sequence and track gap navigation differs");
    require(!gap(0,false,false,{"missing"}) && !gap(0,false,false,{"video","video"}) &&
            !gap(101,true,false),"invalid gap targets or an out-of-range playhead were accepted");
    auto coarse=input;auto& coarse_sequence=coarse.sequences.front();
    coarse_sequence.timeBase={1,1};coarse_sequence.editingFrameRate={120,1};coarse_sequence.durationTicks=5;
    coarse_sequence.markers.clear();coarse_sequence.linkGroups.clear();coarse_sequence.tracks.clear();
    TimelineVideoTrack coarse_track;coarse_track.properties.id="coarse";
    coarse_track.clips.push_back(generated<TimelineVideoClip>("left",TimelineStreamKind::Video,0,2,{1,1}));
    coarse_track.clips.push_back(generated<TimelineVideoClip>("right",TimelineStreamKind::Video,3,2,{1,1}));
    coarse_sequence.tracks.emplace_back(std::move(coarse_track));
    const auto rounded=navigate_sequence_gap({coarse,"sequence",{},0,true,false,4096});
    require(rounded && *rounded && **rounded==180,"coarse tick navigation missed the first displayable frame");
    auto short_gap=coarse;auto& short_sequence=short_gap.sequences.front();
    short_sequence.timeBase={1,1000};short_sequence.editingFrameRate={24,1};short_sequence.durationTicks=200;
    auto& short_track=std::get<TimelineVideoTrack>(short_sequence.tracks.front());short_track.clips.clear();
    short_track.clips.push_back(generated<TimelineVideoClip>("left",TimelineStreamKind::Video,0,50,{1,1000}));
    short_track.clips.push_back(generated<TimelineVideoClip>("right",TimelineStreamKind::Video,90,20,{1,1000}));
    const auto skipped=navigate_sequence_gap({short_gap,"sequence",{},0,true,false,4096});
    require(skipped && *skipped && **skipped==3,"a sub-frame gap was selected");

    const SequenceClipMoveRequest move{input,"sequence",linked,9.8,10,3,60,true,4096};
    const auto plan=plan_sequence_clip_move(move);
    require(plan && plan->delta_ticks==10 && plan->snapped_frame && *plan->snapped_frame==30,
            "both clip edges were not snapped to the nearest target");
    const auto moved=move_sequence_clips(move);
    require(moved && clip(moved->project,"a").timelineRange==TimelineTickRange{20,10} &&
            clip(moved->project,"c").timelineRange==TimelineTickRange{20,10} &&
            clip(moved->project,"b").timelineRange==TimelineTickRange{30,10} && input==before,
            "linked clip movement failed or changed the borrowed source");
    const auto unsnapped=plan_sequence_clip_move({input,"sequence",linked,5.1,10,3,60,false,4096});
    require(unsnapped && unsnapped->delta_ticks==5 && !unsnapped->snapped_frame,
            "disabled snapping did not preserve frame-grid movement");
    require(!plan_sequence_clip_move({input,"sequence",linked,15,10,3,60,false,4096}) &&
            !plan_sequence_clip_move({input,"sequence",linked,5,0,3,60,false,4096}),
            "an overlapping destination or invalid view scale was accepted");
    auto locked=input;std::get<TimelineAudioTrack>(locked.sequences.front().tracks[1]).properties.locked=true;
    require(!plan_sequence_clip_move({locked,"sequence",linked,5,10,3,60,false,4096}),
            "a selected locked track was moved");
    auto transition=input;auto& video=std::get<TimelineVideoTrack>(transition.sequences.front().tracks[0]);
    video.clips[1].properties.timelineRange.start=20;
    TimelineTransition dissolve;dissolve.id="dissolve";dissolve.typeId="builtin.cross-dissolve";
    dissolve.fromClipId="a";dissolve.toClipId="b";dissolve.timelineRange={19,2};
    video.transitions.push_back(dissolve);
    require(validateTimelineProject(transition).ok(),"transition fixture is invalid");
    const std::vector<std::string> both{"a","b"},one{"a"};
    const auto moved_transition=move_sequence_clips({transition,"sequence",both,5,10,3,60,false,4096});
    require(moved_transition && std::get<TimelineVideoTrack>(moved_transition->project.sequences.front().tracks[0])
                .transitions.front().timelineRange.start==24 &&
            !plan_sequence_clip_move({transition,"sequence",one,5,10,3,60,false,4096}),
            "transition endpoints were separated or the transition did not move with them");

    const auto cross=move_sequence_clips({input,"sequence",linked,.2,10,3,60,true,4096,"video","video2"});
    require(cross && cross->plan.delta_ticks==0 && cross->plan.snapped_frame==10 &&
            cross->plan.track_destinations==std::vector<std::pair<std::string,std::string>>{{"video","video2"}},
            "a vertical move did not snap to the original time or report its track destination");
    const auto& crossed=cross->project.sequences.front();
    require(std::get<TimelineVideoTrack>(crossed.tracks[0]).clips.size()==1 &&
            std::get<TimelineVideoTrack>(crossed.tracks[2]).clips.front().properties.id=="a" &&
            std::get<TimelineAudioTrack>(crossed.tracks[1]).clips.front().properties.timelineRange.start==10 &&
            input==before,"cross-track movement lost selection, linked audio, or source data");
    auto occupied=input;
    std::get<TimelineVideoTrack>(occupied.sequences.front().tracks[2]).clips.push_back(
        generated<TimelineVideoClip>("occupant",TimelineStreamKind::Video,10,10));
    auto locked_target=input;
    std::get<TimelineVideoTrack>(locked_target.sequences.front().tracks[2]).properties.locked=true;
    require(!move_sequence_clips({occupied,"sequence",linked,0,10,3,60,true,4096,"video","video2"}) &&
            !move_sequence_clips({locked_target,"sequence",linked,0,10,3,60,true,4096,"video","video2"}) &&
            !move_sequence_clips({input,"sequence",linked,0,10,3,60,true,4096,"video","audio"}) &&
            !move_sequence_clips({input,"sequence",linked,0,10,3,60,true,4096,"missing","video2"}) &&
            !move_sequence_clips({input,"sequence",linked,0,10,3,60,true,4096,"video",""}),
            "a collision, locked, incompatible, or missing destination was accepted");
    // Overwrite is explicit for API callers. The untouched portions of an
    // occupied clip keep the original content time domain and metadata.
    const std::vector<std::string> only_a{"a"};
    const auto trim=move_sequence_clips({input,"sequence",only_a,15,10,3,60,false,4096,"","",true});
    require(trim && clip(trim->project,"a").timelineRange==TimelineTickRange{25,10} &&
            clip(trim->project,"b").timelineRange==TimelineTickRange{35,5} &&
            clip(trim->project,"b").contentWindow==TimelineClipContentWindow{5,10} &&
            clip(trim->project,"b").markers==clip(input,"b").markers && input==before,
            "overwrite did not preserve the occupied clip's surviving content domain");
    auto split_source=input;
    auto& split_track=std::get<TimelineVideoTrack>(split_source.sequences.front().tracks[2]);
    auto occupant=generated<TimelineVideoClip>("occupant",TimelineStreamKind::Video,5,30);
    occupant.properties.markers.push_back(marker("occupant-marker",17));
    split_track.clips.push_back(occupant);
    const auto split=move_sequence_clips({split_source,"sequence",only_a,0,10,3,60,false,4096,
                                          "video","video2",true});
    require(split && clip(split->project,"occupant").timelineRange==TimelineTickRange{5,5} &&
            clip(split->project,"occupant").contentWindow==TimelineClipContentWindow{0,30} &&
            clip(split->project,"occupant-overwrite-1").timelineRange==TimelineTickRange{20,15} &&
            clip(split->project,"occupant-overwrite-1").contentWindow==TimelineClipContentWindow{15,30} &&
            clip(split->project,"occupant-overwrite-1").markers==occupant.properties.markers &&
            validateTimelineProject(split->project).ok(),
            "overwrite did not split the underlying clip losslessly");
    auto linked_target=occupied;
    auto& target=std::get<TimelineVideoTrack>(linked_target.sequences.front().tracks[2]).clips.front();
    target.properties.linkGroupId="target-link";
    auto companion=generated<TimelineAudioClip>("target-audio",TimelineStreamKind::Audio,10,10);
    companion.properties.linkGroupId="target-link";
    std::get<TimelineAudioTrack>(linked_target.sequences.front().tracks[1]).clips.push_back(companion);
    linked_target.sequences.front().linkGroups.push_back({"target-link",{"occupant","target-audio"},false});
    const auto replace=move_sequence_clips({linked_target,"sequence",only_a,0,10,3,60,false,4096,
                                            "video","video2",true});
    require(replace && !findTimelineClip(replace->project.sequences.front(),"occupant") &&
            clip(replace->project,"target-audio").linkGroupId.empty() &&
            validateTimelineProject(replace->project).ok(),
            "overwrite left a removed clip in a link group");
    const auto cross_transition=move_sequence_clips({transition,"sequence",both,0,10,3,60,true,4096,"video","video2"});
    require(cross_transition && std::get<TimelineVideoTrack>(cross_transition->project.sequences.front().tracks[0]).transitions.empty() &&
            std::get<TimelineVideoTrack>(cross_transition->project.sequences.front().tracks[2]).transitions.size()==1 &&
            !move_sequence_clips({transition,"sequence",one,0,10,3,60,true,4096,"video","video2"}),
            "cross-track movement detached or failed to move a selected transition");
    auto multiple=input;
    auto& multi_sequence=multiple.sequences.front();
    std::get<TimelineVideoTrack>(multi_sequence.tracks[2]).clips.push_back(
        generated<TimelineVideoClip>("d",TimelineStreamKind::Video,60,10));
    TimelineVideoTrack third_video;third_video.properties.id="video3";multi_sequence.tracks.emplace_back(std::move(third_video));
    const std::vector<std::string> multi_ids{"a","d"};
    const auto shifted=move_sequence_clips({multiple,"sequence",multi_ids,0,10,3,80,true,4096,"video","video2"});
    require(shifted && std::get<TimelineVideoTrack>(shifted->project.sequences.front().tracks[2]).clips.front().properties.id=="a" &&
            std::get<TimelineVideoTrack>(shifted->project.sequences.front().tracks[3]).clips.front().properties.id=="d" &&
            !move_sequence_clips({multiple,"sequence",multi_ids,0,10,3,80,true,4096,"video","video3"}),
            "a multi-track selection did not preserve its relative track offsets");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);require(directory.isValid(),"cannot create test directory");
    Artwork artwork(directory.path());require(artwork.replace(document()),"cannot open sequence document");
    const auto original=artwork.snapshot();const auto revision=artwork.revision();
    require(artwork.publish_sequence_project(moved->project,revision),"cannot publish sequence move");
    const auto after=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==original && artwork.redo() && artwork.snapshot()==after,
            "sequence move was not one undoable history entry");
    require(artwork.undo() && artwork.publish_sequence_project(cross->project,artwork.revision()),
            "cannot publish a vertical sequence move");
    const auto cross_snapshot=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==original && artwork.redo() && artwork.snapshot()==cross_snapshot,
            "cross-track sequence move was not one undoable history entry");
    require(artwork.undo() && artwork.publish_sequence_project(split->project,artwork.revision()),
            "cannot publish an overwrite sequence move");
    const auto overwrite_snapshot=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==original && artwork.redo() && artwork.snapshot()==overwrite_snapshot,
            "overwriting sequence clips was not one undoable history entry");
    std::cout<<"SEQUENCE_MOVE_NAVIGATION_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
