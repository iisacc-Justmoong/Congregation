#include "Scene3DArchive.h"
#include "Scene3DArchiveState.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>

namespace congregation::native {
namespace {
constexpr std::array<std::uint8_t,8> magic_v1{'C','G','3','D',1,0,0,0};
constexpr std::array<std::uint8_t,8> magic_v2{'C','G','3','D',2,0,0,0};
constexpr std::array<std::uint8_t,8> magic_v3{'C','G','3','D',3,0,0,0};
struct Writer final {
    std::vector<std::uint8_t> bytes;
    void u32(std::uint32_t value) {for (int i=0;i<4;++i) bytes.push_back(std::uint8_t(value>>(8*i)));}
    void u64(std::uint64_t value) {for (int i=0;i<8;++i) bytes.push_back(std::uint8_t(value>>(8*i)));}
    void real(double value) {u64(std::bit_cast<std::uint64_t>(value));}
    void vector(ii::render3d::Vec3 value) {real(value.x);real(value.y);real(value.z);}
};
struct Reader final {
    std::span<const std::uint8_t> bytes;
    std::uint8_t byte() {if (bytes.empty()) throw std::invalid_argument("Truncated 3D scene archive");const auto v=bytes.front();bytes=bytes.subspan(1);return v;}
    std::uint32_t u32() {std::uint32_t v=0;for(int i=0;i<4;++i)v|=std::uint32_t(byte())<<(8*i);return v;}
    std::uint64_t u64() {std::uint64_t v=0;for(int i=0;i<8;++i)v|=std::uint64_t(byte())<<(8*i);return v;}
    double real() {const auto v=std::bit_cast<double>(u64());if(!std::isfinite(v))throw std::invalid_argument("Nonfinite 3D scene view value");return v;}
    ii::render3d::Vec3 vector() {return {real(),real(),real()};}
};
bool finite(ii::render3d::Vec3 p) {return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
bool valid_view(const Scene3DView& value,std::size_t maximum_lights) {
    const auto& c=value.camera;const auto& b=value.background;
    if (value.lights.size()>maximum_lights || !finite(c.position) || !finite(c.target) || !finite(c.up) ||
        !std::isfinite(c.vertical_fov_degrees) || c.vertical_fov_degrees<=0 || c.vertical_fov_degrees>=179 ||
        !std::isfinite(c.near_plane) || !std::isfinite(c.far_plane) || c.near_plane<=0 || c.far_plane<=c.near_plane ||
        !std::isfinite(value.ambient) || value.ambient<0) return false;
    const auto unit=[](double x) {return std::isfinite(x) && x>=0 && x<=1;};
    if (!unit(b.r)||!unit(b.g)||!unit(b.b)||!unit(b.a)) return false;
    for (const auto& light:value.lights)
        if (!finite(light.direction) || !std::isfinite(light.intensity) || light.intensity<0 ||
            std::hypot(light.direction.x,light.direction.y,light.direction.z)<=0) return false;
    const auto fx=c.target.x-c.position.x,fy=c.target.y-c.position.y,fz=c.target.z-c.position.z;
    const auto cx=fy*c.up.z-fz*c.up.y,cy=fz*c.up.x-fx*c.up.z,cz=fx*c.up.y-fy*c.up.x;
    return std::isfinite(std::hypot(fx,fy,fz)) && std::hypot(fx,fy,fz)>0 &&
        std::isfinite(std::hypot(cx,cy,cz)) && std::hypot(cx,cy,cz)>0;
}
} // namespace

std::expected<std::vector<std::uint8_t>,std::string> encode_scene_archive(
    const Scene3DArchive& archive,const Scene3DWorkLimits& limits,std::size_t maximum_bytes,std::size_t maximum_lights) {
    try {
        if (!maximum_bytes || !valid_view(archive.view,maximum_lights) ||
            archive.view.lights.size()>std::numeric_limits<std::uint32_t>::max())
            return std::unexpected("Invalid 3D archive view or budget");
        constexpr std::size_t fixed=8+17*8+4+8;
        if (archive.view.lights.size()>(maximum_bytes>=fixed ? (maximum_bytes-fixed)/32 : 0) ||
            maximum_bytes<fixed)
            return std::unexpected("3D archive exceeds its byte budget");
        const auto available=maximum_bytes-fixed-archive.view.lights.size()*32;
        auto payload=encode_scene_archive_state(archive.state,limits,available);
        if (!payload) return std::unexpected(payload.error());
        Writer writer;writer.bytes.reserve(fixed+archive.view.lights.size()*32+payload->size());
        writer.bytes.insert(writer.bytes.end(),magic_v3.begin(),magic_v3.end());
        const auto& view=archive.view;const auto& c=view.camera;
        writer.vector(c.position);writer.vector(c.target);writer.vector(c.up);
        writer.real(c.vertical_fov_degrees);writer.real(c.near_plane);writer.real(c.far_plane);
        writer.real(view.ambient);writer.real(view.background.r);writer.real(view.background.g);
        writer.real(view.background.b);writer.real(view.background.a);
        writer.u32(static_cast<std::uint32_t>(view.lights.size()));
        for(const auto& light:view.lights){writer.vector(light.direction);writer.real(light.intensity);}
        writer.u64(payload->size());writer.bytes.insert(writer.bytes.end(),payload->begin(),payload->end());
        return std::move(writer.bytes);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to encode the 3D archive");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DArchive,std::string> decode_scene_archive(
    std::span<const std::uint8_t> bytes,const Scene3DWorkLimits& limits,std::size_t maximum_bytes,std::size_t maximum_lights) {
    try {
        if (!maximum_bytes || bytes.size()>maximum_bytes || bytes.size()<magic_v1.size())
            return std::unexpected("Invalid 3D scene archive header or budget");
        const bool legacy=std::equal(magic_v1.begin(),magic_v1.end(),bytes.begin());
        const bool version2=std::equal(magic_v2.begin(),magic_v2.end(),bytes.begin());
        const bool current=std::equal(magic_v3.begin(),magic_v3.end(),bytes.begin());
        if (!legacy && !version2 && !current) return std::unexpected("Unsupported 3D scene archive version");
        Reader reader{bytes.subspan(magic_v1.size())};Scene3DView view;
        view.camera.position=reader.vector();view.camera.target=reader.vector();view.camera.up=reader.vector();
        view.camera.vertical_fov_degrees=reader.real();view.camera.near_plane=reader.real();view.camera.far_plane=reader.real();
        view.ambient=reader.real();view.background={reader.real(),reader.real(),reader.real(),reader.real()};
        const auto count=reader.u32();
        if (count>maximum_lights || std::uint64_t(count)*32>reader.bytes.size())
            return std::unexpected("3D archive exceeds its lighting budget");
        view.lights.reserve(count);
        for(std::uint32_t i=0;i<count;++i)view.lights.push_back({reader.vector(),reader.real()});
        const auto size=reader.u64();
        if (!size || size!=reader.bytes.size() || !valid_view(view,maximum_lights) ||
            (legacy && size>limits.geometry.input_bytes))
            return std::unexpected("Invalid 3D archive payload or view");
        auto state=legacy ? import_scene_3d(reader.bytes,"glb",{},limits) :
            decode_scene_archive_state(reader.bytes,limits,maximum_bytes,version2 ? 2 : 3);
        if (!state) return std::unexpected(state.error());
        return Scene3DArchive{std::move(*state),std::move(view)};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to decode the 3D archive");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native
