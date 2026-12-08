#include "Scene3DJob.h"
#include <iiGraphicAdjust>
#include <iiVisualCodec/SolidExtrusion.h>
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <new>
#include <numbers>
#include <set>
#include <unordered_map>

namespace congregation::native {
namespace {
// Existing 3D assets may retain the source layer's original dimensions. The
// renderer applies the complete per-ray budget after this cheap preflight.
bool existing_preview_fits(std::uint32_t width,std::uint32_t height,const Scene3DPolicy& policy) noexcept {
    return width && height && policy.samples && policy.maximum_render_work &&
        width<=std::uint32_t(std::numeric_limits<int>::max()) && height<=std::uint32_t(std::numeric_limits<int>::max()) &&
        std::uint64_t(width)*height<=policy.maximum_render_work/policy.samples;
}
// Estimate indexed traversal for an initial preview. The renderer enforces
// the exact work limit; dense overlapping geometry may require a smaller pass.
std::expected<ii::render3d::Options,std::string> preview_options(
    const Scene3DState& state,std::uint32_t canvas_width,std::uint32_t canvas_height,const Scene3DPolicy& policy,
    bool known_opaque=false,std::optional<std::size_t> view_lights={}) {
    if (!canvas_width || !canvas_height || !policy.maximum_preview_edge || !policy.samples || !policy.maximum_render_work)
        return std::unexpected("Invalid 3D preview dimensions or budget");
    auto scene=project_scene_3d(state,policy.limits);if (!scene) return std::unexpected(scene.error());
    std::uint64_t triangles=0;
    for (const auto& node:scene->nodes) for (auto index:node.meshes) {
        const auto count=scene->meshes[index].indices.size()/3;
        if (count>policy.maximum_render_work-triangles) return std::unexpected("3D scene exceeds the render work limit");
        triangles+=count;
    }
    if (!triangles) return std::unexpected("The 3D scene has no surfaces");
    const bool auxiliary_shading=std::ranges::any_of(scene->materials,[](const auto& material) {
        return std::ranges::any_of(material.auxiliary_textures,[](const auto& texture){return texture.has_value();});
    });
    const auto lights=view_lights.value_or(policy.default_view.lights.size());
    const auto levels=std::uint64_t(std::bit_width(triangles))+1;
    if(levels>policy.maximum_render_work/2 || triangles>policy.maximum_render_work/(2*levels))
        return std::unexpected("3D scene exceeds the acceleration work limit");
    const auto build=triangles*(2*levels);
    const auto fixed=2*levels+24+(auxiliary_shading ? 64 : 0);
    if(fixed>policy.maximum_render_work-build || lights>(policy.maximum_render_work-build-fixed)/2)
        return std::unexpected("3D lights exceed the render work limit");
    auto per_ray=fixed+lights*2;
    if(!known_opaque) {
        if(per_ray>(policy.maximum_render_work-build)/2)return std::unexpected("3D scene exceeds the render work limit");
        per_ray*=2;
    }
    if(policy.maximum_render_work==build || per_ray>(policy.maximum_render_work-build-1)/policy.samples)
        return std::unexpected("3D scene exceeds the render work limit");
    const auto max_pixels=(policy.maximum_render_work-build)/(1+policy.samples*per_ray);
    if (!max_pixels) return std::unexpected("3D scene exceeds the render work limit");
    const double longest=std::max(canvas_width,canvas_height);
    const double first=std::min(1.,double(policy.maximum_preview_edge)/longest);
    std::uint32_t width=std::max<std::uint32_t>(1,std::uint32_t(std::floor(canvas_width*first)));
    std::uint32_t height=std::max<std::uint32_t>(1,std::uint32_t(std::floor(canvas_height*first)));
    if (std::uint64_t(width)*height>max_pixels) {
        const double scale=std::sqrt(double(max_pixels)/(double(width)*height));
        width=std::max<std::uint32_t>(1,std::uint32_t(std::floor(width*scale)));
        height=std::max<std::uint32_t>(1,std::uint32_t(std::floor(height*scale)));
        while (std::uint64_t(width)*height>max_pixels) {
            if (width>=height && width>1) --width;else if (height>1) --height;else break;
        }
    }
    return ii::render3d::Options{width,height,policy.samples,policy.maximum_render_work};
}

std::expected<Scene3DPrepared,std::string> finish(Scene3DArchive value,ii::render3d::Options options,const Scene3DPolicy& policy) {
    const auto target_width=options.width,target_height=options.height;
    std::expected<RasterLayer,std::string> image=std::unexpected(std::string("3D preview unavailable"));
    for(;;) {
        image=render_scene_3d({value.state,policy.limits,value.view.camera,value.view.lights,
                              value.view.ambient,value.view.background,options,false,policy.surface_maps});
        if(image)break;
        if(!image.error().starts_with("3D render work limit:") || (options.width==1 && options.height==1))
            return std::unexpected(image.error());
        options.width=std::max<std::uint32_t>(1,options.width/2);
        options.height=std::max<std::uint32_t>(1,options.height/2);
    }
    if(image->width!=int(target_width) || image->height!=int(target_height)) {
        auto input=iiGraphicAdjust::fromArgb32(image->width,image->height,image->pixels);
        if(!input)return std::unexpected(std::string(input.error().message));
        auto resized=iiGraphicAdjust::resizeBilinear(input->view(),target_width,target_height);
        if(!resized)return std::unexpected(std::string(resized.error().message));
        auto output=iiGraphicAdjust::toArgb32(resized->view());
        if(!output)return std::unexpected(std::string(output.error().message));
        *image={int(target_width),int(target_height),std::move(*output)};
    }
    auto archive=encode_scene_archive(value,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
    if (!archive) return std::unexpected(archive.error());
    return Scene3DPrepared{std::move(*image),std::move(*archive)};
}
}

std::expected<Scene3DPrepared,std::string> prepare_scene_3d_postcard(
    const ::RasterLayer& pixels,std::string_view label,const Scene3DPolicy& policy) {
    try {
        if (pixels.width<=0 || pixels.height<=0 || label.empty() ||
            std::uint64_t(pixels.width)*std::uint64_t(pixels.height)!=pixels.pixels.size() ||
            pixels.pixels.size()>policy.limits.maximum_texture_pixels ||
            policy.limits.maximum_texture_pixels>std::numeric_limits<std::size_t>::max()/4 ||
            pixels.pixels.size()>std::numeric_limits<std::size_t>::max()/4)
            return std::unexpected("The layer exceeds the 3D texture pixel budget");
        ii::image::Limits limits;
        limits.pixel_bytes=policy.limits.maximum_texture_pixels*4;
        limits.output_bytes=policy.limits.geometry.texture_bytes;
        ii::image::Image image{std::uint32_t(pixels.width),std::uint32_t(pixels.height),{}};
        image.rgba.reserve(pixels.pixels.size()*4);
        for (const auto pixel:pixels.pixels) {
            image.rgba.push_back(std::uint8_t(pixel>>16));image.rgba.push_back(std::uint8_t(pixel>>8));
            image.rgba.push_back(std::uint8_t(pixel));image.rgba.push_back(std::uint8_t(pixel>>24));
        }
        auto png=ii::image::encode_png(image.view(),limits);
        if (!png) return std::unexpected(png.error().message);
        const auto longest=double(std::max(pixels.width,pixels.height));
        const auto w=double(pixels.width)/longest,h=double(pixels.height)/longest;
        ii::visual::geometry::Scene source;
        source.textures.push_back({"postcard.png","png",std::move(*png)});
        ii::visual::geometry::Material material;material.name="Postcard";
        material.base_color={1,1,1,1};material.base_color_texture=0;
        material.double_sided=true;material.alpha_mode="BLEND";
        source.materials.push_back(std::move(material));
        ii::visual::geometry::Mesh mesh;mesh.name=std::string(label);mesh.material=0;
        mesh.positions={{-w/2,h/2,0},{-w/2,-h/2,0},{w/2,-h/2,0},{w/2,h/2,0}};
        mesh.normals={{0,0,1},{0,0,1},{0,0,1},{0,0,1}};
        mesh.texcoords={{0,0},{0,1},{1,1},{1,0}};mesh.indices={0,1,2,0,2,3};
        source.meshes.push_back(std::move(mesh));
        ii::visual::geometry::Node node;node.name=std::string(label);node.meshes={0};source.nodes.push_back(std::move(node));
        if (auto checked=ii::visual::geometry::validate(source,policy.limits.geometry);!checked)
            return std::unexpected(checked.error().message);
        ii::scene3d::Object object;object.id=1;object.geometry="mesh:0";
        object.bounds=ii::scene3d::Bounds{{-w/2,-h/2,0},{w/2,h/2,0}};
        Scene3DState state{std::make_shared<const ii::visual::geometry::Scene>(std::move(source)),{},{{1,std::string(label)}}};
        state.graph.objects.push_back(std::move(object));
        const auto fov=policy.framing.vertical_fov_degrees;
        const auto distance=h/(2*std::tan(fov*std::numbers::pi/360.));
        if (!std::isfinite(distance) || distance<=0 || policy.framing.near_fraction<=0 ||
            policy.framing.near_fraction>=1 || policy.framing.far_margin<=0)
            return std::unexpected("The 3D postcard camera policy is invalid");
        auto view=policy.default_view;
        view.camera={{0,0,distance},{0,0,0},{0,1,0},fov,distance*policy.framing.near_fraction,
                     distance*(1+policy.framing.far_margin)};
        view.ambient=1;view.lights.clear();view.background={0,0,0,0};
        auto archive=encode_scene_archive({std::move(state),std::move(view)},policy.limits,
                                           policy.maximum_archive_bytes,policy.maximum_lights);
        if (!archive) return std::unexpected(archive.error());
        return Scene3DPrepared{pixels,std::move(*archive)};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to prepare the 3D postcard");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPrepared,std::string> prepare_scene_3d_tiled_painting(
    const ::RasterLayer& pixels,std::string_view label,const Scene3DPolicy& policy) {
    try {
        auto postcard=prepare_scene_3d_postcard(pixels,label,policy);
        if(!postcard)return std::unexpected(postcard.error());
        auto archive=decode_scene_archive(postcard->archive,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if(!archive || !archive->state.source)return std::unexpected(archive ? "The tiled source is unavailable" : archive.error());
        auto source=std::make_shared<ii::visual::geometry::Scene>(*archive->state.source);
        if(source->meshes.size()!=1 || source->meshes.front().texcoords.size()!=4)
            return std::unexpected("The tiled source plane is invalid");
        for(auto& uv:source->meshes.front().texcoords) {uv[0]*=3;uv[1]*=3;}
        archive->state.source=std::move(source);
        auto encoded=encode_scene_archive(*archive,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if(!encoded)return std::unexpected(encoded.error());
        // Pixel centers use the same nearest-neighbor UV convention as the
        // reference renderer; image dimensions and layer placement stay fixed.
        for(int y=0;y<pixels.height;++y)for(int x=0;x<pixels.width;++x) {
            const auto sx=(std::uint64_t(x)*3+1)%std::uint32_t(pixels.width);
            const auto sy=(std::uint64_t(y)*3+1)%std::uint32_t(pixels.height);
            postcard->preview.pixels[std::size_t(y)*pixels.width+x]=pixels.pixels[std::size_t(sy)*pixels.width+std::size_t(sx)];
        }
        postcard->archive=std::move(*encoded);return std::move(*postcard);
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to prepare the tiled 3D painting");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPrepared,std::string> prepare_scene_3d_preset(
    const ::RasterLayer& pixels,const Scene3DMeshPreset& preset,const Scene3DPolicy& policy) {
    try {
        if (pixels.width<=0 || pixels.height<=0 || preset.id.empty() || preset.title.empty() ||
            std::uint64_t(pixels.width)*std::uint64_t(pixels.height)!=pixels.pixels.size() ||
            pixels.pixels.size()>policy.limits.maximum_texture_pixels ||
            pixels.pixels.size()>std::numeric_limits<std::size_t>::max()/4)
            return std::unexpected("The source layer exceeds the mesh texture budget");
        ii::image::Limits limits;
        limits.pixel_bytes=policy.limits.maximum_texture_pixels>std::numeric_limits<std::size_t>::max()/4 ?
            std::numeric_limits<std::size_t>::max() : policy.limits.maximum_texture_pixels*4;
        limits.output_bytes=policy.limits.geometry.texture_bytes;
        ii::image::Image texture{std::uint32_t(pixels.width),std::uint32_t(pixels.height),{}};
        texture.rgba.reserve(pixels.pixels.size()*4);
        bool opaque=true;
        for (const auto pixel:pixels.pixels) {
            texture.rgba.push_back(std::uint8_t(pixel>>16));texture.rgba.push_back(std::uint8_t(pixel>>8));
            texture.rgba.push_back(std::uint8_t(pixel));texture.rgba.push_back(std::uint8_t(pixel>>24));
            opaque=opaque && (pixel>>24)==255;
        }
        const auto source_view=texture.view();
        auto mesh=generate_scene_3d_mesh(preset,policy.limits.geometry,&source_view,limits);
        if (!mesh) return std::unexpected(mesh.error());
        auto encoded=ii::image::encode_png(texture.view(),limits);
        if (!encoded) return std::unexpected(encoded.error().message);
        ii::visual::geometry::Scene scene;
        scene.textures.push_back({"layer.png","png",std::move(*encoded)});
        ii::visual::geometry::Material material;material.name=preset.title;
        material.base_color={1,1,1,1};material.base_color_texture=0;
        material.double_sided=true;material.alpha_mode="BLEND";
        scene.materials.push_back(std::move(material));mesh->material=0;
        ii::scene3d::Bounds bounds{mesh->positions.front(),mesh->positions.front()};
        for (const auto& point:mesh->positions) for (std::size_t axis=0;axis<3;++axis) {
            bounds.minimum[axis]=std::min(bounds.minimum[axis],point[axis]);
            bounds.maximum[axis]=std::max(bounds.maximum[axis],point[axis]);
        }
        scene.meshes.push_back(std::move(*mesh));
        ii::visual::geometry::Node node;node.name=preset.title;node.meshes={0};scene.nodes.push_back(std::move(node));
        ii::scene3d::Object object;object.id=1;object.geometry="mesh:0";object.bounds=bounds;
        Scene3DState state{std::make_shared<const ii::visual::geometry::Scene>(std::move(scene)),{},{{1,preset.title}}};
        state.graph.objects.push_back(std::move(object));
        const bool panorama=preset.kind==Scene3DMeshKind::panorama;
        auto options=preview_options(state,std::uint32_t(pixels.width),std::uint32_t(pixels.height),policy,opaque,
                                     panorama ? std::optional<std::size_t>{0} : std::nullopt);
        if (!options) return std::unexpected(options.error());
        auto view=policy.default_view;
        if (panorama) {
            const auto& direction=preset.panorama_direction;const auto& up=policy.framing.up;
            const auto length=std::hypot(direction[0],direction[1],direction[2]);
            if (!std::isfinite(length) || length<=0 || !std::isfinite(up.x) || !std::isfinite(up.y) || !std::isfinite(up.z) ||
                !std::isfinite(policy.framing.vertical_fov_degrees) || policy.framing.vertical_fov_degrees<=0 ||
                policy.framing.vertical_fov_degrees>=179 || !std::isfinite(policy.framing.near_fraction) ||
                policy.framing.near_fraction<=0 || policy.framing.near_fraction>=1 ||
                !std::isfinite(policy.framing.far_margin) || policy.framing.far_margin<=1)
                return std::unexpected("The panorama camera policy is invalid");
            const ii::render3d::Vec3 forward{direction[0]/length,direction[1]/length,direction[2]/length};
            const auto cross=ii::render3d::Vec3{forward.y*up.z-forward.z*up.y,
                forward.z*up.x-forward.x*up.z,forward.x*up.y-forward.y*up.x};
            const auto cross_length=std::hypot(cross.x,cross.y,cross.z);
            const auto near_plane=preset.radius*policy.framing.near_fraction;
            const auto far_plane=preset.radius*(1+policy.framing.far_margin);
            if (!std::isfinite(cross_length) || cross_length<=0 || !std::isfinite(near_plane) || near_plane<=0 ||
                !std::isfinite(far_plane) || far_plane<=near_plane)
                return std::unexpected("The panorama camera direction or clipping range is invalid");
            // A panorama is an environment image: lighting must not darken
            // it, and the camera begins inside the inward-facing mesh.
            view.camera={{0,0,0},forward,up,policy.framing.vertical_fov_degrees,near_plane,far_plane};
            view.ambient=1;view.lights.clear();view.background={0,0,0,0};
        } else {
            auto framing=policy.framing;framing.width=options->width;framing.height=options->height;
            auto camera=frame_scene_3d(state,policy.limits,framing);if (!camera) return std::unexpected(camera.error());
            view.camera=*camera;
        }
        auto prepared=finish({std::move(state),std::move(view)},*options,policy);
        if (!prepared) return std::unexpected(prepared.error());
        if (prepared->preview.width!=pixels.width || prepared->preview.height!=pixels.height) {
            auto input=iiGraphicAdjust::fromArgb32(prepared->preview.width,prepared->preview.height,prepared->preview.pixels);
            if (!input) return std::unexpected(std::string(input.error().message));
            auto resized=iiGraphicAdjust::resizeBilinear(input->view(),pixels.width,pixels.height);
            if (!resized) return std::unexpected(std::string(resized.error().message));
            auto output=iiGraphicAdjust::toArgb32(resized->view());
            if (!output) return std::unexpected(std::string(output.error().message));
            prepared->preview={pixels.width,pixels.height,std::move(*output)};
        }
        return std::move(*prepared);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to create the textured mesh");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPrepared,std::string> prepare_scene_3d_extrusion(
    const ::RasterLayer& pixels,std::span<const std::uint8_t> silhouette,std::string_view label,const Scene3DPolicy& policy) {
    try {
        if(pixels.width<=0 || pixels.height<=0 || label.empty() || !policy.maximum_extrusion_work ||
           !policy.extrusion_minimum_alpha || !std::isfinite(policy.extrusion_depth_metres) || policy.extrusion_depth_metres<=0 ||
           std::uint64_t(pixels.width)*pixels.height!=pixels.pixels.size() || silhouette.size()!=pixels.pixels.size() ||
           pixels.pixels.size()>policy.limits.maximum_texture_pixels || pixels.pixels.size()>std::numeric_limits<std::size_t>::max()/4)
            return std::unexpected("The extrusion source or policy exceeds its limits");
        ii::visual::geometry::ReliefLimits limits;limits.geometry=policy.limits.geometry;
        limits.image.pixel_bytes=policy.limits.maximum_texture_pixels;limits.raster_work=policy.maximum_extrusion_work;
        const auto longest=double(std::max(pixels.width,pixels.height));
        const ii::visual::geometry::SolidExtrusionOptions options{pixels.width/longest,pixels.height/longest,
            policy.extrusion_depth_metres,policy.extrusion_minimum_alpha};
        auto mesh=ii::visual::geometry::SolidMaskExtrusion{}.execute({std::uint32_t(pixels.width),std::uint32_t(pixels.height),0,silhouette},options,limits);
        if(!mesh)return std::unexpected(mesh.error().message);
        ii::image::Limits image_limits;
        image_limits.pixel_bytes=policy.limits.maximum_texture_pixels>std::numeric_limits<std::size_t>::max()/4 ?
            std::numeric_limits<std::size_t>::max() : policy.limits.maximum_texture_pixels*4;
        image_limits.output_bytes=policy.limits.geometry.texture_bytes;
        ii::image::Image image{std::uint32_t(pixels.width),std::uint32_t(pixels.height),{}};
        image.rgba.reserve(pixels.pixels.size()*4);bool opaque=true;
        for(const auto pixel:pixels.pixels) {
            image.rgba.push_back(std::uint8_t(pixel>>16));image.rgba.push_back(std::uint8_t(pixel>>8));
            image.rgba.push_back(std::uint8_t(pixel));image.rgba.push_back(std::uint8_t(pixel>>24));
            opaque=opaque && (pixel>>24)==255;
        }
        auto png=ii::image::encode_png(image.view(),image_limits);if(!png)return std::unexpected(png.error().message);
        ii::visual::geometry::Scene scene;scene.textures.push_back({"extrusion-front.png","png",std::move(*png)});
        ii::visual::geometry::Material front;front.name="Extrusion Front";front.base_color={1,1,1,1};
        front.base_color_texture=0;front.double_sided=true;front.alpha_mode=opaque ? "OPAQUE" : "BLEND";
        ii::visual::geometry::Material sides;sides.name="Extrusion Sides and Back";
        sides.base_color=policy.extrusion_side_color;sides.double_sided=true;
        sides.alpha_mode=sides.base_color[3]<1 ? "BLEND" : "OPAQUE";
        scene.materials.push_back(std::move(front));scene.materials.push_back(std::move(sides));
        const auto vertex_bytes=sizeof(ii::visual::geometry::Vec3)*2+sizeof(ii::visual::geometry::Vec2);
        const auto budget=policy.limits.geometry.output_bytes;
        if(mesh->positions.size()>budget/vertex_bytes)return std::unexpected("Extrusion materials exceed the geometry budget");
        auto remaining=budget-mesh->positions.size()*vertex_bytes;
        if(mesh->indices.size()>remaining/sizeof(std::uint32_t))return std::unexpected("Extrusion materials exceed the geometry budget");
        remaining-=mesh->indices.size()*sizeof(std::uint32_t);
        if(mesh->source_faces.size()>remaining/(sizeof(std::uint32_t)+sizeof(std::optional<std::size_t>)))
            return std::unexpected("Extrusion materials exceed the geometry budget");
        mesh->face_materials.reserve(mesh->source_faces.size());
        for(const auto face:mesh->source_faces)mesh->face_materials.push_back(face==0 ? 0 : 1);
        mesh->name=std::string(label);
        ii::scene3d::Bounds bounds{mesh->positions.front(),mesh->positions.front()};
        for(const auto& point:mesh->positions)for(std::size_t axis=0;axis<3;++axis) {
            bounds.minimum[axis]=std::min(bounds.minimum[axis],point[axis]);
            bounds.maximum[axis]=std::max(bounds.maximum[axis],point[axis]);
        }
        scene.meshes.push_back(std::move(*mesh));
        ii::visual::geometry::Node node;node.name=std::string(label);node.meshes={0};scene.nodes.push_back(std::move(node));
        ii::scene3d::Object object;object.id=1;object.geometry="mesh:0";object.bounds=bounds;
        Scene3DState state{std::make_shared<const ii::visual::geometry::Scene>(std::move(scene)),{},{{1,std::string(label)}}};
        state.graph.objects.push_back(std::move(object));
        auto render=preview_options(state,std::uint32_t(pixels.width),std::uint32_t(pixels.height),policy,opaque);
        if(!render)return std::unexpected(render.error());
        auto framing=policy.framing;framing.width=render->width;framing.height=render->height;
        auto camera=frame_scene_3d(state,policy.limits,framing);if(!camera)return std::unexpected(camera.error());
        auto view=policy.default_view;view.camera=*camera;
        auto prepared=finish({std::move(state),std::move(view)},*render,policy);
        if(!prepared)return std::unexpected(prepared.error());
        if(prepared->preview.width!=pixels.width || prepared->preview.height!=pixels.height) {
            auto input=iiGraphicAdjust::fromArgb32(prepared->preview.width,prepared->preview.height,prepared->preview.pixels);
            if(!input)return std::unexpected(std::string(input.error().message));
            auto resized=iiGraphicAdjust::resizeBilinear(input->view(),pixels.width,pixels.height);
            if(!resized)return std::unexpected(std::string(resized.error().message));
            auto output=iiGraphicAdjust::toArgb32(resized->view());
            if(!output)return std::unexpected(std::string(output.error().message));
            prepared->preview={pixels.width,pixels.height,std::move(*output)};
        }
        return std::move(*prepared);
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to create the 3D extrusion");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<std::optional<Scene3DPrepared>,std::string> prepare_scene_3d_paint(
    std::span<const std::uint8_t> bytes,const ::RasterLayer& stroke,Scene3DTextureChannel channel,
    bool erase,const Scene3DPolicy& policy,std::span<const ii::scene3d::Id> paint_objects) {
    try {
        const auto slot=static_cast<std::size_t>(channel);
        const auto budget=policy.maximum_paint_bytes;
        if(slot>=policy.initial_paint_map_rgba.size() || !budget || !policy.maximum_paint_samples ||
           !policy.maximum_paint_touched_pixels || !policy.maximum_paint_work || bytes.size()>budget/4 ||
           stroke.width<=0 || stroke.height<=0 ||
           std::uint64_t(stroke.width)*stroke.height!=stroke.pixels.size() ||
           stroke.pixels.size()>budget/(8*(sizeof(ii::render3d::Color)+1)))
            return std::unexpected("The 3D paint stroke or resource policy exceeds its memory budget");
        const auto maximum_samples=std::min(policy.maximum_paint_samples,budget/(8*sizeof(ii::render3d::ProjectionSample)));
        const auto maximum_touched=std::min(policy.maximum_paint_touched_pixels,budget/(8*128));
        const auto maximum_pixels=std::min(policy.limits.maximum_texture_pixels,
            budget/(4*(2*sizeof(ii::render3d::Color)+4)));
        if(!maximum_samples || !maximum_touched || !maximum_pixels)
            return std::unexpected("The 3D paint memory budget is too small");
        auto archive=decode_scene_archive(bytes,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if(!archive)return std::unexpected(archive.error());
        const auto& original=*archive->state.source;
        ii::image::Limits image_limits;
        image_limits.input_bytes=policy.limits.geometry.texture_bytes;
        image_limits.output_bytes=policy.limits.geometry.texture_bytes;
        image_limits.pixel_bytes=maximum_pixels*4;
        const auto texture_slot=[&](const ii::visual::geometry::Material& material)->std::optional<std::size_t> {
            return slot==0 ? material.base_color_texture : material.auxiliary_textures[slot-1];
        };
        auto paint=policy.paintability;
        paint.target_texture_dimensions.reserve(original.materials.size()+1);
        for(const auto& material:original.materials) {
            auto width=paint.default_texture_width,height=paint.default_texture_height;
            if(const auto index=texture_slot(material)) {
                if(*index>=original.textures.size())return std::unexpected("A 3D paint texture is unavailable");
                auto info=ii::image::inspect(original.textures[*index].bytes,image_limits);
                if(!info)return std::unexpected(info.error().message);
                width=info->width;height=info->height;
            }
            paint.target_texture_dimensions.push_back({width,height});
        }
        paint.target_texture_dimensions.push_back({paint.default_texture_width,paint.default_texture_height});
        const ii::render3d::Options options{std::uint32_t(stroke.width),std::uint32_t(stroke.height),
                                            policy.samples,policy.maximum_render_work};
        auto snapshot=scene_3d_render_snapshot({archive->state,policy.limits,archive->view.camera,archive->view.lights,
            archive->view.ambient,archive->view.background,options,true,policy.surface_maps,paint_objects});
        if(!snapshot)return std::unexpected(snapshot.error());
        std::size_t snapshot_bytes=0;
        for(const auto& texture:snapshot->textures) {
            if(texture.pixels.size()>(budget/4-snapshot_bytes)/sizeof(ii::render3d::Color))
                return std::unexpected("The 3D render textures exceed the paint memory budget");
            snapshot_bytes+=texture.pixels.size()*sizeof(ii::render3d::Color);
        }
        if(snapshot->triangles.size()>(budget/4-snapshot_bytes)/sizeof(ii::render3d::Triangle))
            return std::unexpected("The 3D render geometry exceeds the paint memory budget");
        std::vector<std::uint8_t> mask;mask.reserve(stroke.pixels.size());
        for(auto pixel:stroke.pixels)mask.push_back(std::uint8_t(pixel>>24));
        auto samples=ii::render3d::project_paint(*snapshot,options,paint,{mask,maximum_samples});
        if(!samples)return std::unexpected(samples.error().message);
        if(samples->empty())return std::optional<Scene3DPrepared>{};
        // The render snapshot has one fallback material after the authored
        // material array. Materialize it only when a default surface is hit.
        auto source=std::make_shared<ii::visual::geometry::Scene>(original);
        const auto fallback=source->materials.size();
        const bool uses_fallback=std::ranges::any_of(*samples,[&](const auto& sample){return sample.material==fallback;});
        if(uses_fallback) {
            if(fallback>=policy.limits.geometry.materials || fallback>=std::numeric_limits<std::uint32_t>::max())
                return std::unexpected("The scene has no room for a default paint material");
            ii::visual::geometry::Material material;material.name="Default";material.double_sided=true;material.alpha_mode="BLEND";
            source->materials.push_back(std::move(material));
            for(auto& mesh:source->meshes) {
                if(mesh.face_materials.empty()) {if(!mesh.material)mesh.material=fallback;}
                else for(auto& face:mesh.face_materials)if(!face)face=fallback;
            }
            for(auto& target:archive->state.graph.paint_targets)
                if(target.material_slot==std::numeric_limits<std::uint32_t>::max())
                    target.material_slot=static_cast<std::uint32_t>(fallback);
        }
        std::set<std::size_t> materials;
        for(const auto& sample:*samples) {
            if(sample.material>=source->materials.size())return std::unexpected("The projected 3D material is unavailable");
            materials.insert(sample.material);
        }
        const bool color_map=channel==Scene3DTextureChannel::diffuse ||
            channel==Scene3DTextureChannel::specular_color || channel==Scene3DTextureChannel::self_illumination;
        const auto linear=[&](std::uint8_t byte) {
            const double value=double(byte)/255.;
            return !color_map || value<=.04045 ? (!color_map ? value : value/12.92) : std::pow((value+.055)/1.055,2.4);
        };
        const auto encoded=[&](double value) {
            value=std::clamp(value,0.,1.);
            if(color_map)value=value<=.0031308 ? 12.92*value : 1.055*std::pow(value,1./2.4)-.055;
            return std::uint8_t(std::lround(std::clamp(value,0.,1.)*255.));
        };
        std::vector<ii::render3d::Color> brush;brush.reserve(stroke.pixels.size());
        for(auto pixel:stroke.pixels)brush.push_back({linear(std::uint8_t(pixel>>16)),linear(std::uint8_t(pixel>>8)),
            linear(std::uint8_t(pixel)),double(std::uint8_t(pixel>>24))/255.});
        std::vector<std::optional<std::uint32_t>> mapping(snapshot->materials.size());
        std::vector<ii::render3d::Texture> textures;
        std::vector<ii::image::Metadata> metadata;
        std::vector<std::size_t> indices;
        std::map<std::size_t,std::uint32_t> loaded;
        std::size_t texture_pixels=0;
        for(const auto material_index:materials) {
            auto& material=source->materials[material_index];
            auto& target=slot==0 ? material.base_color_texture : material.auxiliary_textures[slot-1];
            bool created=false;
            if(!target) {
                if(source->textures.size()>=policy.limits.geometry.files)
                    return std::unexpected("The scene has no room for another paint texture");
                target=source->textures.size();source->textures.push_back({"paint-map.png","png",{}});created=true;
            }
            if(auto found=loaded.find(*target);found!=loaded.end()) {mapping[material_index]=found->second;continue;}
            ii::image::Image image;
            if(created) {
                image.width=paint.default_texture_width;image.height=paint.default_texture_height;
                const auto count=std::uint64_t(image.width)*image.height;
                if(!count || count>maximum_pixels-texture_pixels)
                    return std::unexpected("The new 3D paint texture exceeds its pixel budget");
                image.rgba.resize(std::size_t(count)*4);
                for(std::size_t i=0;i<std::size_t(count);++i)
                    std::copy(policy.initial_paint_map_rgba[slot].begin(),policy.initial_paint_map_rgba[slot].end(),image.rgba.begin()+i*4);
            } else {
                if(*target>=source->textures.size())return std::unexpected("The 3D paint texture is unavailable");
                auto decoded=ii::image::decode(source->textures[*target].bytes,image_limits);
                if(!decoded)return std::unexpected(decoded.error().message);
                if(color_map) {
                    auto converted=ii::image::to_srgb(std::move(*decoded),image_limits);
                    if(!converted)return std::unexpected(converted.error().message);
                    image=std::move(*converted);
                } else image=std::move(*decoded);
            }
            const auto count=std::uint64_t(image.width)*image.height;
            if(!count || count>maximum_pixels-texture_pixels || image.rgba.size()!=count*4 ||
               textures.size()>=std::numeric_limits<std::uint32_t>::max())
                return std::unexpected("The 3D paint textures exceed their decoded pixel budget");
            ii::render3d::Texture texture{image.width,image.height,{}};texture.pixels.reserve(std::size_t(count));
            for(std::size_t i=0;i<image.rgba.size();i+=4)
                texture.pixels.push_back({linear(image.rgba[i]),linear(image.rgba[i+1]),linear(image.rgba[i+2]),
                                          double(image.rgba[i+3])/255.});
            const auto mapped=static_cast<std::uint32_t>(textures.size());
            mapping[material_index]=mapped;loaded.emplace(*target,mapped);indices.push_back(*target);
            metadata.push_back(std::move(image.metadata));textures.push_back(std::move(texture));texture_pixels+=std::size_t(count);
        }
        auto result=ii::render3d::paint_textures({options.width,options.height,brush,textures,mapping,*samples,erase,
            maximum_touched,policy.maximum_paint_work});
        if(!result)return std::unexpected(result.error().message);
        if(!result->changed)return std::optional<Scene3DPrepared>{};
        std::vector<bool> changed_maps(result->textures.size(),false);
        for(std::size_t n=0;n<result->textures.size();++n) {
            const auto& input=textures[n];const auto& output=result->textures[n];bool changed=false;
            for(std::size_t i=0;i<input.pixels.size();++i) {
                const auto& a=input.pixels[i];const auto& b=output.pixels[i];
                if(a.r!=b.r || a.g!=b.g || a.b!=b.b || a.a!=b.a) {changed=true;break;}
            }
            changed_maps[n]=changed;
            // A newly allocated map is always encoded, even when another map
            // was the only one changed; the scene must never contain empties.
            if(!changed && !source->textures[indices[n]].bytes.empty())continue;
            ii::image::Image image{output.width,output.height,{},std::move(metadata[n])};
            image.rgba.reserve(output.pixels.size()*4);
            for(const auto& pixel:output.pixels) {
                image.rgba.push_back(encoded(pixel.r));image.rgba.push_back(encoded(pixel.g));image.rgba.push_back(encoded(pixel.b));
                image.rgba.push_back(std::uint8_t(std::lround(std::clamp(pixel.a,0.,1.)*255.)));
            }
            auto png=ii::image::encode_png(image.view(),image_limits);
            if(!png)return std::unexpected(png.error().message);
            auto& target=source->textures[indices[n]];target.bytes=std::move(*png);target.format_hint="png";
        }
        if(erase && channel==Scene3DTextureChannel::diffuse) for(const auto material_index:materials) {
            const auto index=mapping[material_index];
            if(index && changed_maps[*index] && source->materials[material_index].alpha_mode=="OPAQUE")
                source->materials[material_index].alpha_mode="BLEND";
        }
        if(archive->state.graph.revision==std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The 3D scene revision is exhausted");
        ++archive->state.graph.revision;archive->state.source=std::move(source);
        auto preview=preview_options(archive->state,options.width,options.height,policy,false,archive->view.lights.size());
        if(!preview)return std::unexpected(preview.error());
        auto prepared=finish(std::move(*archive),*preview,policy);
        if(!prepared)return std::unexpected(prepared.error());
        if(prepared->preview.width!=stroke.width || prepared->preview.height!=stroke.height) {
            auto input=iiGraphicAdjust::fromArgb32(prepared->preview.width,prepared->preview.height,prepared->preview.pixels);
            if(!input)return std::unexpected(std::string(input.error().message));
            auto resized=iiGraphicAdjust::resizeBilinear(input->view(),stroke.width,stroke.height);
            if(!resized)return std::unexpected(std::string(resized.error().message));
            auto output=iiGraphicAdjust::toArgb32(resized->view());
            if(!output)return std::unexpected(std::string(output.error().message));
            prepared->preview={stroke.width,stroke.height,std::move(*output)};
        }
        return std::optional<Scene3DPrepared>{std::move(*prepared)};
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to paint the 3D texture");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPrepared,std::string> prepare_scene_3d_import(std::span<const std::uint8_t> bytes,
    std::string_view extension,std::uint32_t width,std::uint32_t height,const Scene3DPolicy& policy) {
    try {
        auto state=import_scene_3d(bytes,extension,policy.import,policy.limits);
        if (!state) return std::unexpected(state.error());
        auto output=preview_options(*state,width,height,policy);if (!output) return std::unexpected(output.error());
        auto framing=policy.framing;framing.width=output->width;framing.height=output->height;
        auto camera=frame_scene_3d(*state,policy.limits,framing);if (!camera) return std::unexpected(camera.error());
        auto view=policy.default_view;view.camera=*camera;
        return finish({std::move(*state),std::move(view)},*output,policy);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to prepare the 3D layer");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPrepared,std::string> prepare_scene_3d_edit(std::span<const std::uint8_t> bytes,
    std::span<const ii::scene3d::Command> commands,std::string_view label,std::uint32_t width,std::uint32_t height,
    const Scene3DPolicy& policy) {
    try {
        if (!existing_preview_fits(width,height,policy))
            return std::unexpected("Invalid 3D preview size");
        auto value=decode_scene_archive(bytes,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if (!value) return std::unexpected(value.error());
        for (const auto& command:commands) {
            auto next=edit_scene_3d(value->state,command,policy.limits,label);
            if (!next) return std::unexpected(next.error());
            value->state=std::move(*next);
        }
        return finish(std::move(*value),{width,height,policy.samples,policy.maximum_render_work},policy);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to prepare the 3D edit");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<ii::scene3d::Group,std::string> group_all_scene_3d(const Scene3DState& state) {
    try {
        ii::scene3d::Group result;
        for (const auto& object:state.graph.objects) {
            result.id=std::max(result.id,object.id);
            if (!object.parent) result.members.push_back(object.id);
        }
        // Common codecs wrap the actual scene in an otherwise empty root.
        // Descend through such single-child wrappers without moving geometry.
        while (result.members.size()==1) {
            const auto parent=result.members.front();
            const auto found=std::ranges::find(state.graph.objects,parent,&ii::scene3d::Object::id);
            if (found==state.graph.objects.end() || found->kind!=ii::scene3d::Kind::group || !found->geometry.empty()) break;
            std::vector<ii::scene3d::Id> children;
            for (const auto& object:state.graph.objects) if (object.parent==parent) children.push_back(object.id);
            if (children.empty()) break;
            result.members=std::move(children);
        }
        if (result.members.size()<2) return std::unexpected("The 3D scene has fewer than two root objects");
        if (result.id==std::numeric_limits<ii::scene3d::Id>::max()) return std::unexpected("The 3D scene has no free object identity");
        ++result.id;return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to group 3D objects");}
}
std::expected<Scene3DPrepared,std::string> prepare_group_all_scene_3d(std::span<const std::uint8_t> bytes,
    std::string_view label,std::uint32_t width,std::uint32_t height,const Scene3DPolicy& policy) {
    try {
        if (!existing_preview_fits(width,height,policy))
            return std::unexpected("Invalid 3D preview size");
        auto value=decode_scene_archive(bytes,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if (!value) return std::unexpected(value.error());
        auto command=group_all_scene_3d(value->state);if (!command) return std::unexpected(command.error());
        auto edited=edit_scene_3d(value->state,*command,policy.limits,label);if (!edited) return std::unexpected(edited.error());
        value->state=std::move(*edited);
        return finish(std::move(*value),{width,height,policy.samples,policy.maximum_render_work},policy);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to group the 3D scene");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
std::expected<Scene3DPrepared,std::string> prepare_scene_3d_selection_edit(std::span<const std::uint8_t> bytes,
    Scene3DSelectionEdit operation,std::span<const ii::scene3d::Id> ids,std::string_view label,
    std::uint32_t width,std::uint32_t height,const Scene3DPolicy& policy) {
    try {
        if (ids.empty() || ids.size()>policy.limits.maximum_nodes || !existing_preview_fits(width,height,policy))
            return std::unexpected("Invalid 3D object selection or preview size");
        auto value=decode_scene_archive(bytes,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if (!value) return std::unexpected(value.error());
        std::set<ii::scene3d::Id> unique;
        std::unordered_map<ii::scene3d::Id,ii::scene3d::Id> parents;
        parents.reserve(value->state.graph.objects.size());
        for (const auto& object:value->state.graph.objects) parents.emplace(object.id,object.parent);
        for (const auto id:ids) {
            if (!id || !unique.insert(id).second || !parents.contains(id))
                return std::unexpected("Invalid or duplicate 3D object identity");
        }
        for (const auto id:ids) {
            auto parent=parents.at(id);
            while (parent) {
                if (unique.contains(parent)) return std::unexpected("Select disjoint 3D object subtrees");
                const auto found=parents.find(parent);
                if (found==parents.end()) return std::unexpected("The 3D object hierarchy changed");
                parent=found->second;
            }
        }
        if (operation==Scene3DSelectionEdit::split) {
            auto split=split_scene_3d(value->state,ids,policy.limits);
            if (!split) return std::unexpected(split.error());
            value->state=std::move(*split);
            return finish(std::move(*value),{width,height,policy.samples,policy.maximum_render_work},policy);
        }
        std::vector<ii::scene3d::Command> commands;
        if (operation==Scene3DSelectionEdit::group) {
            ii::scene3d::Id id=0;for (const auto& object:value->state.graph.objects) id=std::max(id,object.id);
            if (id==std::numeric_limits<ii::scene3d::Id>::max()) return std::unexpected("3D object identities are exhausted");
            commands.emplace_back(ii::scene3d::Group{id+1,std::vector<ii::scene3d::Id>(ids.begin(),ids.end())});
        } else if (operation==Scene3DSelectionEdit::ground) {
            for (const auto id:ids) commands.emplace_back(ii::scene3d::Ground{id,policy.ground_height});
        } else if (operation==Scene3DSelectionEdit::pack) {
            commands.emplace_back(ii::scene3d::PackOnGround{std::vector<ii::scene3d::Id>(ids.begin(),ids.end()),policy.plate,policy.ground_height,
                policy.clearance,policy.limits.maximum_nodes,policy.maximum_packing_comparisons});
        } else return std::unexpected("Unknown 3D object operation");
        for (const auto& command:commands) {
            auto next=edit_scene_3d(value->state,command,policy.limits,label);
            if (!next) return std::unexpected(next.error());
            value->state=std::move(*next);
        }
        return finish(std::move(*value),{width,height,policy.samples,policy.maximum_render_work},policy);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to edit the 3D selection");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPrepared,std::string> prepare_unify_scene_3d(std::span<const std::uint8_t> bytes,
    std::uint32_t width,std::uint32_t height,const Scene3DPolicy& policy) {
    try {
        if(!existing_preview_fits(width,height,policy))return std::unexpected("Invalid 3D preview size");
        auto value=decode_scene_archive(bytes,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if(!value)return std::unexpected(value.error());
        auto unified=unify_scene_3d(value->state,policy.limits);if(!unified)return std::unexpected(unified.error());
        value->state=std::move(*unified);
        return finish(std::move(*value),{width,height,policy.samples,policy.maximum_render_work},policy);
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to unify the 3D scene");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPrepared,std::string> prepare_scene_3d_merge(
    std::span<const std::shared_ptr<const std::vector<std::uint8_t>>> archives,std::size_t active_index,
    std::uint32_t width,std::uint32_t height,const Scene3DPolicy& policy) {
    try {
        if (archives.size()<2 || archives.size()>policy.limits.maximum_nodes || active_index>=archives.size() ||
            !existing_preview_fits(width,height,policy))
            return std::unexpected("Select compatible 3D layers before merging");
        auto combined=std::make_shared<ii::visual::geometry::Scene>();
        Scene3DState merged;std::optional<Scene3DView> view;
        std::size_t vertices=0,indices=0,texture_bytes=0;
        const auto add=[](std::size_t& total,std::size_t amount,std::size_t limit) {
            if (total>limit || amount>limit-total) return false;total+=amount;return true;
        };
        for (std::size_t i=0;i<archives.size();++i) {
            if (!archives[i]) return std::unexpected("A 3D layer has no scene archive");
            auto archive=decode_scene_archive(*archives[i],policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
            if (!archive) return std::unexpected(archive.error());
            if (i==active_index) view=archive->view;
            auto scene=project_scene_3d(archive->state,policy.limits);if (!scene) return std::unexpected(scene.error());
            if (i==0) {combined->metres_per_unit=scene->metres_per_unit;combined->up_axis=scene->up_axis;}
            else if (scene->metres_per_unit!=combined->metres_per_unit || scene->up_axis!=combined->up_axis)
                return std::unexpected("The 3D scenes use incompatible coordinate systems");
            const auto mesh_offset=combined->meshes.size(),node_offset=merged.graph.objects.size(),
                material_offset=combined->materials.size(),texture_offset=combined->textures.size();
            if (scene->meshes.size()>policy.limits.geometry.meshes-mesh_offset ||
                node_offset>policy.limits.geometry.nodes || scene->nodes.size()>policy.limits.geometry.nodes-node_offset ||
                node_offset>policy.limits.maximum_nodes || scene->nodes.size()>policy.limits.maximum_nodes-node_offset ||
                scene->materials.size()>policy.limits.geometry.materials-material_offset ||
                scene->textures.size()>policy.limits.geometry.files-texture_offset)
                return std::unexpected("Merged 3D scene exceeds its object budget");
            if (merged.graph.paint_targets.size()>policy.limits.maximum_graph_work ||
                archive->state.graph.paint_targets.size()>policy.limits.maximum_graph_work-merged.graph.paint_targets.size())
                return std::unexpected("Merged 3D scene exceeds its paint target budget");
            for (const auto& mesh:scene->meshes)
                if (!add(vertices,mesh.positions.size(),policy.limits.geometry.vertices) ||
                    !add(indices,mesh.indices.size(),policy.limits.geometry.indices))
                    return std::unexpected("Merged 3D scene exceeds its geometry budget");
            for (const auto& texture:scene->textures)
                if (!add(texture_bytes,texture.bytes.size(),policy.limits.geometry.texture_bytes))
                    return std::unexpected("Merged 3D scene exceeds its texture budget");
            for (auto& material:scene->materials) {
                if (material.base_color_texture) *material.base_color_texture+=texture_offset;
                for (auto& texture:material.auxiliary_textures) if (texture) *texture+=texture_offset;
                combined->materials.push_back(std::move(material));
            }
            for (auto& texture:scene->textures) combined->textures.push_back(std::move(texture));
            for (auto& mesh:scene->meshes) {
                if (mesh.material) *mesh.material+=material_offset;
                for (auto& material:mesh.face_materials) if (material) *material+=material_offset;
                combined->meshes.push_back(std::move(mesh));
            }
            // Each layer owns its object IDs. Allocate new IDs before copying
            // any hierarchy links so independent archives can use the same ID.
            std::unordered_map<ii::scene3d::Id,ii::scene3d::Id> remap;
            remap.reserve(archive->state.graph.objects.size());
            for (const auto& object:archive->state.graph.objects) {
                if (remap.size()>=std::numeric_limits<ii::scene3d::Id>::max()-node_offset)
                    return std::unexpected("Merged 3D object identities are exhausted");
                const auto id=static_cast<ii::scene3d::Id>(node_offset+remap.size()+1);
                if (!remap.emplace(object.id,id).second) return std::unexpected("Duplicate 3D object identity");
            }
            std::unordered_map<ii::scene3d::Id,std::string> geometry;
            for (auto object:archive->state.graph.objects) {
                const auto old=object.id;object.id=remap.at(old);
                if (object.parent) object.parent=remap.at(object.parent);
                if (!object.geometry.empty()) {
                    constexpr std::string_view prefix="mesh:";
                    if (!object.geometry.starts_with(prefix)) return std::unexpected("Invalid 3D geometry identity");
                    const auto text=std::string_view(object.geometry).substr(prefix.size());std::size_t index=0;
                    const auto parsed=std::from_chars(text.data(),text.data()+text.size(),index);
                    if (text.empty() || parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size() || index>=scene->meshes.size())
                        return std::unexpected("Invalid 3D geometry identity");
                    object.geometry="mesh:"+std::to_string(index+mesh_offset);
                    geometry.emplace(old,object.geometry);
                }
                if (const auto label=archive->state.labels.find(old);label!=archive->state.labels.end())
                    merged.labels.emplace(object.id,label->second);
                merged.graph.objects.push_back(std::move(object));
            }
            for (auto target:archive->state.graph.paint_targets) {
                const auto found=geometry.find(target.object);
                if (found==geometry.end()) return std::unexpected("A 3D paint target lost its geometry");
                if (target.material_slot!=std::numeric_limits<std::uint32_t>::max()) {
                    if (material_offset>=std::numeric_limits<std::uint32_t>::max()-target.material_slot)
                        return std::unexpected("Merged 3D paint material identities are exhausted");
                    target.material_slot+=static_cast<std::uint32_t>(material_offset);
                }
                target.object=remap.at(target.object);target.geometry=found->second;
                merged.graph.paint_targets.push_back(std::move(target));
            }
            merged.graph.revision=std::max(merged.graph.revision,archive->state.graph.revision);
        }
        if (!view) return std::unexpected("The active 3D view is unavailable");
        if (merged.graph.revision==std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The 3D scene revision is exhausted");
        ++merged.graph.revision;merged.source=std::move(combined);
        auto checked=project_scene_3d(merged,policy.limits);
        if (!checked) return std::unexpected(checked.error());
        return finish({std::move(merged),std::move(*view)},{width,height,policy.samples,policy.maximum_render_work},policy);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to merge 3D layers");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native
