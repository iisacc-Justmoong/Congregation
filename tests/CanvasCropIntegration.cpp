#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/SelectionCropBounds.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace congregation::native;using namespace iiSharedCanvas;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void send(CanvasView& view,ii::gui::WidgetInputKind kind,double x,double y){ii::gui::WidgetInput e;e.kind=kind;e.x=x;e.y=y;e.buttons=1;check(view.input(e).has_value(),"crop input failed");}
void key(CanvasView& view,ii::gui::WidgetKey k){ii::gui::WidgetInput e;e.kind=ii::gui::WidgetInputKind::key_down;e.key=k;check(view.input(e).has_value(),"crop key failed");}
int main() try {
 iiFileProvider::native::TemporaryDirectory dir(std::filesystem::temp_directory_path());check(dir.isValid(),"temp unavailable");Artwork art(dir.path());if(!art.create(16,16))throw std::runtime_error("fixture create failed: "+art.error());
 auto pixels=makeRasterLayer(16,16,0);for(int y=0;y<16;++y)for(int x=0;x<16;++x)pixels.pixels[std::size_t(y)*16+x]=0xff000000U|(x*13<<16)|(y*13<<8);check(art.import_pixels(std::move(pixels),"pattern",0,0),"fixture import failed");
 check(art.set_selection(SelectionGeometry::Rectangle,{4,4},{12,12}),"selection fixture failed");auto originalMask=art.selection_mask()->alpha;auto before=renderFrameRegion(art.document(),0,{{2,3},{10,9}},{10,9});check(before.ok(),"fixture render failed");auto initialRevision=art.revision();
 check(art.reframe_canvas({{2,3},{10,9}}),"crop apply failed");auto after=renderFrame(art.document(),0);check(after.ok()&&after.pixels.pixels==before.pixels.pixels,"crop changed visible pixels");check(art.selection_mask()&&art.selection_mask()->extent==CanvasExtent{10,9}&&art.selection_mask()->alpha[1*10+2]==255,"selection not moved with crop");
 check(art.undo()&&art.document().extent==CanvasExtent{16,16}&&art.selection_mask()->alpha==originalMask,"crop undo failed to restore document and selection");
 check(art.redo()&&art.document().extent==CanvasExtent{10,9}&&art.selection_mask()->extent==CanvasExtent{10,9},"crop redo failed");
 check(art.undo()&&art.can_redo(),"crop undo setup failed");const auto undoneRevision=art.revision();check(!art.reframe_canvas({{-1,0},{4,4}})&&art.can_redo()&&art.revision()==undoneRevision,"invalid crop changed history");
 CanvasView view(art);view.tool="crop";std::string successfulCropError;view.error=[&](std::string value){successfulCropError=std::move(value);};using K=ii::gui::WidgetInputKind;send(view,K::pointer_down,2,3);send(view,K::pointer_move,12,12);send(view,K::pointer_up,12,12);check(view.crop_active()&&art.revision()==undoneRevision&&art.can_redo(),"crop preview changed document");
 key(view,ii::gui::WidgetKey::escape);check(!view.crop_active()&&art.revision()==undoneRevision&&art.can_redo(),"crop preview cancel changed document");
 send(view,K::pointer_down,2,3);send(view,K::pointer_move,12,12);send(view,K::pointer_up,12,12);key(view,ii::gui::WidgetKey::enter);check(art.document().extent==CanvasExtent{10,9}&&!view.crop_active()&&successfulCropError.empty(),"crop confirmation failed or reported an error");

 Artwork destructive(dir.path());check(destructive.create(16,16),"destructive fixture create failed");auto destructivePixels=makeRasterLayer(16,16,0xff112233U);destructivePixels.pixels[0]=0xffaabbccU;check(destructive.import_pixels(std::move(destructivePixels),"destructive",0,0),"destructive fixture import failed");check(destructive.set_selection(SelectionGeometry::Rectangle,{4,4},{12,12}),"destructive selection failed");std::vector<std::string> originalAssets;for(const auto& asset:destructive.document().assets)if(!assetReferences(destructive.document(),assetId(asset)).empty())originalAssets.push_back(assetId(asset));
 CanvasView dv(destructive);dv.tool="crop";dv.crop_destructive=true;send(dv,K::pointer_down,2,3);send(dv,K::pointer_move,12,12);send(dv,K::pointer_up,12,12);key(dv,ii::gui::WidgetKey::enter);check(destructive.document().extent==CanvasExtent{10,9}&&destructive.selection_mask()->extent==CanvasExtent{10,9},"destructive crop failed");for(const auto& id:originalAssets)check(!findAsset(destructive.document(),id),"destructive crop retained replaced asset");auto saved=dir.path()/"destructive.iisc";check(destructive.save(saved),"destructive save failed");Artwork loaded(dir.path());check(loaded.open(saved),"destructive reopen failed");for(const auto& id:originalAssets)check(!findAsset(loaded.document(),id),"saved crop retained original asset");check(destructive.undo()&&destructive.document().extent==CanvasExtent{16,16}&&destructive.selection_mask()->extent==CanvasExtent{16,16},"destructive undo failed");for(const auto& id:originalAssets)check(findAsset(destructive.document(),id)!=nullptr,"destructive undo lost original asset");check(destructive.redo()&&destructive.document().extent==CanvasExtent{10,9},"destructive redo failed");
 Artwork handles(dir.path());check(handles.create(32,32),"handle fixture failed");CanvasView hv(handles);hv.tool="crop";
 send(hv,K::pointer_down,4,4);send(hv,K::pointer_move,24,20);send(hv,K::pointer_up,24,20);
 send(hv,K::pointer_down,24,20);send(hv,K::pointer_move,28,24);send(hv,K::pointer_up,28,24);key(hv,ii::gui::WidgetKey::enter);check(handles.document().extent==CanvasExtent{24,20},"crop corner adjustment failed");
 Artwork moved(dir.path());check(moved.create(32,32),"move fixture failed");CanvasView mv(moved);mv.tool="crop";
 send(mv,K::pointer_down,4,4);send(mv,K::pointer_move,24,20);send(mv,K::pointer_up,24,20);
 send(mv,K::pointer_down,14,12);send(mv,K::pointer_move,16,14);send(mv,K::pointer_up,16,14);key(mv,ii::gui::WidgetKey::enter);
 check(moved.document().extent==CanvasExtent{20,16} && layerProperties(moved.document().layers[0]).transform.translationX==-6 && layerProperties(moved.document().layers[0]).transform.translationY==-6,"crop move failed");
 Artwork aspect(dir.path());check(aspect.create(32,32),"aspect fixture failed");CanvasView av(aspect);av.tool="crop";av.crop_aspect=1;
 send(av,K::pointer_down,4,4);send(av,K::pointer_move,20,12);send(av,K::pointer_up,20,12);ii::gui::WidgetInput focus;focus.kind=K::focus_lost;check(av.input(focus).has_value()&&av.crop_active(),"crop lost on panel focus change");key(av,ii::gui::WidgetKey::enter);check(aspect.document().extent==CanvasExtent{16,16},"crop aspect constraint failed");
 Artwork stale(dir.path());check(stale.create(32,32),"stale fixture failed");CanvasView sv(stale);sv.tool="crop";std::string status,notification;sv.status=[&](std::string value){status=std::move(value);};sv.error=[&](std::string value){notification=std::move(value);};send(sv,K::pointer_down,4,4);send(sv,K::pointer_move,20,20);send(sv,K::pointer_up,20,20);check(stale.add_layer(),"stale layer update failed");key(sv,ii::gui::WidgetKey::enter);check(!sv.crop_active()&&stale.document().extent==CanvasExtent{32,32}&&status.find("changed")!=std::string::npos&&notification==status,"stale crop was not reported as an error");
 Artwork silent(dir.path());check(silent.create(32,32),"silent fixture failed");CanvasView silentView(silent);silentView.tool="crop";std::string silentError;silentView.error=[&](std::string value){silentError=std::move(value);};send(silentView,K::pointer_down,4,4);send(silentView,K::pointer_move,20,20);send(silentView,K::pointer_up,20,20);check(silent.add_layer(),"silent layer update failed");key(silentView,ii::gui::WidgetKey::enter);check(silentError.find("changed")!=std::string::npos,"crop error depended on status listener");
 Document hugeDoc;hugeDoc.extent={12000,12000};hugeDoc.assets.emplace_back(RasterAsset{"crop-mask-asset",makeRasterLayer(256,256,0xff55aa11U)});hugeDoc.layers.emplace_back(StaticBitmapLayer{{"crop-mask-layer","Crop target"},StaticSource{"crop-mask-asset"}});Artwork huge(dir.path());check(huge.replace(std::move(hugeDoc))&&huge.set_selection(SelectionGeometry::Rectangle,{100,120},{180,200}),"large selected crop fixture failed");const auto hugeRevision=huge.revision();check(huge.reframe_canvas({{50,60},{9000,9000}}),"large selected crop failed");check(huge.document().extent==CanvasExtent{9000,9000}&&huge.tiled_selection_handle()&&huge.tiled_selection_handle()->coverage(60,70)==255&&huge.tiled_selection_handle()->coverage(20,20)==0&&huge.revision()!=hugeRevision,"large selected crop coordinates failed");check(huge.undo()&&huge.document().extent==CanvasExtent{12000,12000}&&huge.tiled_selection_handle()->coverage(110,130)==255&&huge.redo(),"large selected crop history failed");check(huge.reframe_canvas({{40,50},{200,180}})&&huge.document().extent==CanvasExtent{200,180}&&huge.selection_mask()&&huge.selection_mask()->alpha[20*200+20]==255&&huge.selection_mask()->alpha[0]==0,"tiled to dense selected crop failed");const auto croppedRevision=huge.revision();BitmapBrush cropBrush;cropBrush.size=2;cropBrush.argb=0xffff0000U;check(huge.begin({1,1},1,cropBrush)&&huge.end({1,1},1)&&huge.revision()==croppedRevision,"cropped mask allowed outside paint");check(huge.begin({20,20},1,cropBrush)&&huge.end({20,20},1)&&huge.revision()!=croppedRevision&&huge.undo()&&huge.redo()&&huge.undo(),"cropped mask paint history failed");check(huge.undo()&&huge.tiled_selection_handle()&&huge.document().extent==CanvasExtent{9000,9000}&&huge.redo()&&huge.selection_mask(),"selected crop representation history failed");const auto hugePath=dir.path()/"cropped-selection.iisc";check(huge.save(hugePath),"selected crop save failed");Artwork reopenedHuge(dir.path());check(reopenedHuge.open(hugePath)&&reopenedHuge.document().extent==CanvasExtent{200,180}&&!reopenedHuge.has_selection(),"selected crop reopen failed");
 Document inverseDoc;inverseDoc.extent={12000,12000};inverseDoc.assets.emplace_back(RasterAsset{"inverse-crop-asset",makeRasterLayer(8,8,0)});inverseDoc.layers.emplace_back(StaticBitmapLayer{{"inverse-crop-layer","Inverse"},StaticSource{"inverse-crop-asset"}});Artwork inverse(dir.path());check(inverse.replace(std::move(inverseDoc))&&inverse.set_selection(SelectionGeometry::Rectangle,{100,120},{180,200})&&inverse.invert_selection(),"inverse crop fixture failed");check(inverse.reframe_canvas({{50,60},{9000,9000}})&&inverse.tiled_selection_handle()&&inverse.tiled_selection_handle()->coverage(60,70)==0&&inverse.tiled_selection_handle()->coverage(200,200)==255&&inverse.undo()&&inverse.redo(),"inverse sparse crop failed");
 Document destructiveLargeDoc;destructiveLargeDoc.extent={9000,9000};destructiveLargeDoc.assets.emplace_back(RasterAsset{"destructive-large",makeRasterLayer(64,64,0xff557799U)});LayerProperties destructiveLargeLayer{"destructive-large-layer","Artwork"};destructiveLargeLayer.transform.translationX=100;destructiveLargeLayer.transform.translationY=200;destructiveLargeDoc.layers.emplace_back(StaticBitmapLayer{destructiveLargeLayer,StaticSource{"destructive-large"}});Artwork destructiveLarge(dir.path());check(destructiveLarge.replace(std::move(destructiveLargeDoc))&&destructiveLarge.set_selection(SelectionGeometry::Rectangle,{108,208},{152,252}),"large destructive crop fixture failed");CanvasView destructiveView(destructiveLarge);destructiveView.tool="crop";destructiveView.crop_destructive=true;send(destructiveView,K::pointer_down,100,200);send(destructiveView,K::pointer_move,164,264);send(destructiveView,K::pointer_up,164,264);check(destructiveView.apply_crop()&&destructiveLarge.document().extent==CanvasExtent{64,64}&&destructiveLarge.selection_mask()&&destructiveLarge.selection_mask()->alpha[32*64+32]==255&&destructiveLarge.selection_mask()->alpha[0]==0,"large destructive crop failed");check(destructiveLarge.undo()&&destructiveLarge.document().extent==CanvasExtent{9000,9000}&&destructiveLarge.tiled_selection_handle()&&destructiveLarge.redo()&&destructiveLarge.selection_mask(),"large destructive crop history failed");
 // Exact bounds retain soft coverage and do not round outward to tile edges.
 RasterMask soft{{7,5},std::vector<std::uint8_t>(35,0)};soft.alpha[1*7+2]=1;soft.alpha[3*7+4]=128;
 const auto denseBounds=selection_crop_bounds({{{0,0},{7,5}},&soft,nullptr});
 check(denseBounds && *denseBounds==CanvasRegion{{2,1},{3,3}},"soft selection bounds are not exact");
 const CanvasRegion crop_sparse_domain{{0,0},{9000,9000}};
 const auto sparse=TiledMask::rectangle(crop_sparse_domain,{103,151},{123,170},false);
 check(sparse.ok(),"cannot create sparse crop selection");
 const auto sparseBounds=selection_crop_bounds({crop_sparse_domain,nullptr,&sparse.mask});
 check(sparseBounds && *sparseBounds==CanvasRegion{{103,151},{20,19}},"sparse crop used conservative tile bounds");
 const auto ellipse=TiledMask::ellipse(crop_sparse_domain,{103,151},{123,170},false);
 check(ellipse.ok()&&!selection_crop_bounds({crop_sparse_domain,nullptr,&ellipse.mask,1}),"crop ignored its sample budget");
 Artwork menuCrop(dir.path());check(menuCrop.create(32,32)&&menuCrop.apply_selection_mask({{32,32},[] {std::vector<std::uint8_t> a(32*32,0);a[4*32+3]=64;a[7*32+9]=255;return a;}()}),"menu crop fixture failed");
 const auto beforeCrop=menuCrop.snapshot();const auto dense=menuCrop.selection_mask_handle();
 const auto menuBounds=selection_crop_bounds({{{0,0},menuCrop.document().extent},dense.get(),nullptr});
 check(menuBounds&&*menuBounds==CanvasRegion{{3,4},{7,4}}&&menuCrop.reframe_canvas(*menuBounds)&&menuCrop.document().extent==CanvasExtent{7,4},"selection crop changed the wrong rectangle");
 const auto afterCrop=menuCrop.snapshot();check(menuCrop.undo()&&menuCrop.snapshot()==beforeCrop&&menuCrop.redo()&&menuCrop.snapshot()==afterCrop,"selection crop was not a single reversible edit");
 // Image orientation must transform actual pixels and soft selection coverage
 // together, with one history entry for all five immediate operations.
 for (const auto operation : {CanvasOrientation::rotate_180, CanvasOrientation::rotate_clockwise,
                              CanvasOrientation::rotate_counterclockwise, CanvasOrientation::flip_horizontal,
                              CanvasOrientation::flip_vertical}) {
  Artwork oriented(dir.path());check(oriented.create(3,2),"orientation fixture create failed");
  auto pattern=makeRasterLayer(3,2,0);for (int i=0;i<6;++i)pattern.pixels[std::size_t(i)]=0xff000000U|std::uint32_t(i+1);
  check(oriented.import_pixels(std::move(pattern),"orientation",0,0),"orientation pixels failed");
  check(oriented.apply_selection_mask({{3,2},{1,2,3,4,5,6}}),"orientation selection failed");
  const auto beforeImage=renderFrame(oriented.document(),0);check(beforeImage.ok(),"orientation source render failed");
  const auto initial=oriented.snapshot();const auto initialMask=oriented.selection_mask()->alpha;
  check(oriented.orient_canvas(operation),"orientation operation failed");
  const bool quarter=operation==CanvasOrientation::rotate_clockwise||operation==CanvasOrientation::rotate_counterclockwise;
  const int width=quarter?2:3,height=quarter?3:2;
  check(oriented.document().extent==CanvasExtent{width,height}&&oriented.selection_mask(),"orientation extent or selection failed");
  const auto rendered=renderFrame(oriented.document(),0);check(rendered.ok(),"orientation render failed");
  for(int y=0;y<2;++y)for(int x=0;x<3;++x){int dx=x,dy=y;
   if(operation==CanvasOrientation::rotate_180){dx=2-x;dy=1-y;}
   else if(operation==CanvasOrientation::rotate_clockwise){dx=1-y;dy=x;}
   else if(operation==CanvasOrientation::rotate_counterclockwise){dx=y;dy=2-x;}
   else if(operation==CanvasOrientation::flip_horizontal)dx=2-x;
   else dy=1-y;
   check(rendered.pixels.pixels[std::size_t(dy)*width+dx]==beforeImage.pixels.pixels[std::size_t(y)*3+x],"orientation pixel location incorrect");
   check(oriented.selection_mask()->alpha[std::size_t(dy)*width+dx]==initialMask[std::size_t(y)*3+x],"orientation selection location incorrect");
  }
  const auto final=oriented.snapshot();const auto finalMask=oriented.selection_mask()->alpha;
  check(oriented.undo()&&oriented.snapshot()==initial&&oriented.selection_mask()->alpha==initialMask,"orientation undo failed");
  check(oriented.redo()&&oriented.snapshot()==final&&oriented.selection_mask()->alpha==finalMask,"orientation redo failed");
 }
 Artwork unselected(dir.path());check(unselected.create(3,2)&&unselected.orient_canvas(CanvasOrientation::rotate_clockwise)&&
    unselected.document().extent==CanvasExtent{2,3}&&!unselected.has_selection()&&unselected.undo(),"unselected canvas orientation failed");
 Document lockedDocument;lockedDocument.extent={3,2};lockedDocument.assets.emplace_back(RasterAsset{"locked-orientation",makeRasterLayer(3,2,0xff123456U)});
 lockedDocument.layers.emplace_back(StaticBitmapLayer{{"locked-orientation-layer","Locked"},StaticSource{"locked-orientation"}});
 lockedDocument.relations.locks.setLayer("locked-orientation-layer",LayerLock::Transform);
 Artwork lockedOrientation(dir.path());check(lockedOrientation.replace(std::move(lockedDocument)),"locked orientation fixture failed");
 const auto lockedBefore=lockedOrientation.snapshot();const auto lockedRevision=lockedOrientation.revision();
 check(!lockedOrientation.orient_canvas(CanvasOrientation::rotate_180)&&lockedOrientation.snapshot()==lockedBefore&&
       lockedOrientation.revision()==lockedRevision,"locked orientation changed the document");
 const auto largeBefore=inverse.snapshot();const auto largeRevision=inverse.revision();const auto largeMask=inverse.tiled_selection_handle();
 check(!inverse.orient_canvas(CanvasOrientation::rotate_clockwise)&&inverse.snapshot()==largeBefore&&
       inverse.revision()==largeRevision&&inverse.tiled_selection_handle()==largeMask,
       "over-budget selection orientation did not preserve the document and selection");
 // Arbitrary image rotation and its pixel selection form one reversible edit.
 { Artwork arbitrary(dir.path());check(arbitrary.create(3,2),"arbitrary fixture create failed");
   auto picture=makeRasterLayer(3,2,0xff336699U);check(arbitrary.import_pixels(std::move(picture),"rotation",0,0),"arbitrary fixture import failed");
   check(arbitrary.apply_selection_mask({{3,2},{1,2,3,4,5,6}}),"arbitrary selection failed");
   const auto before=arbitrary.snapshot();const auto mask=arbitrary.selection_mask()->alpha;const auto revision=arbitrary.revision();
   check(arbitrary.rotate_canvas(0)&&arbitrary.rotate_canvas(360)&&arbitrary.snapshot()==before&&arbitrary.revision()==revision&&arbitrary.selection_mask()->alpha==mask,
         "identity rotation changed the document, selection or history");
   check(!arbitrary.rotate_canvas(std::numeric_limits<double>::quiet_NaN())&&!arbitrary.rotate_canvas(std::numeric_limits<double>::infinity())&&
         arbitrary.snapshot()==before&&arbitrary.revision()==revision,"nonfinite rotation changed the document");
   check(arbitrary.rotate_canvas(30)&&arbitrary.document().extent==CanvasExtent{4,4}&&arbitrary.selection_mask()&&
         arbitrary.selection_mask()->extent==CanvasExtent{4,4},"arbitrary angle did not expand canvas and transform selection");
   const auto rotated=arbitrary.snapshot();const auto rotatedMask=arbitrary.selection_mask()->alpha;
   check(arbitrary.undo()&&arbitrary.snapshot()==before&&arbitrary.selection_mask()->alpha==mask&&
         arbitrary.redo()&&arbitrary.snapshot()==rotated&&arbitrary.selection_mask()->alpha==rotatedMask,
         "arbitrary rotation did not undo and redo the document and selection atomically");
 }
 Artwork neverSaved(dir.path());check(neverSaved.create(8,6),"unsaved revert fixture failed");
 const auto unsavedSnapshot=neverSaved.snapshot();const auto unsavedRevision=neverSaved.revision();
 check(!neverSaved.revert_to_saved()&&neverSaved.snapshot()==unsavedSnapshot&&neverSaved.revision()==unsavedRevision,
       "revert changed an unsaved document");
 Artwork reverting(dir.path());check(reverting.create(8,6),"revert fixture failed");const auto revertPath=dir.path()/"revert-source.iisc";
 check(reverting.save(revertPath)&&reverting.set_selection(SelectionGeometry::Rectangle,{2,1},{7,5})&&
       reverting.reframe_canvas({{1,1},{6,4}}),"revert edit fixture failed");
 const auto croppedSnapshot=reverting.snapshot();const auto croppedMask=reverting.selection_mask()->alpha;
 check(reverting.revert_to_saved()&&reverting.document().extent==CanvasExtent{8,6}&&!reverting.has_selection(),
       "revert did not restore saved canvas and clear mismatched selection");
 const auto revertedSnapshot=reverting.snapshot();const auto noOpRevision=reverting.revision();
 check(reverting.revert_to_saved()&&reverting.snapshot()==revertedSnapshot&&reverting.revision()==noOpRevision,
       "no-op revert created a document change");
 check(reverting.undo()&&reverting.snapshot()==croppedSnapshot&&reverting.selection_mask()&&
       reverting.selection_mask()->alpha==croppedMask,"revert undo failed to restore selection and canvas");
 check(reverting.redo()&&reverting.snapshot()==revertedSnapshot&&!reverting.has_selection(),"revert redo failed");
 check(reverting.undo(),"revert error fixture undo failed");const auto beforeBadSource=reverting.snapshot();
 iiFileProvider::native::File::write(revertPath,"invalid saved document");
 check(!reverting.revert_to_saved()&&reverting.snapshot()==beforeBadSource&&reverting.selection_mask()&&
       reverting.selection_mask()->alpha==croppedMask,"invalid saved source changed the working document");
 check(initialRevision<art.revision(),"crop did not update document revision");std::cout<<"CANVAS_CROP_INTEGRATION_OK\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
