#include "SequenceCaptionPolicy.h"

#include <iiJson/Json.h>
#include <iiSDKCore/Core/Text/Utf8.h>
#include <iiSharedCanvas>
#include <limits>
#include <new>
#include <variant>

namespace congregation::native {
std::expected<SequenceCaptionPolicy,std::string_view>
parse_sequence_caption_policy(std::string_view bytes) {
    constexpr std::size_t max_input=64U*1024U;
    if (bytes.empty() || bytes.size()>max_input) return std::unexpected("Invalid caption policy size");
    try {
        auto parsed=ii::json::parse(bytes,{.input_bytes=max_input,.output_bytes=max_input});
        if (!parsed) return std::unexpected("Invalid caption policy JSON");
        const auto object=parsed->get<ii::json::Value::Object>();
        if (!object || object->get().size()!=8) return std::unexpected("Unsupported caption policy schema");
        const auto version=parsed->find("version"),duration=parsed->find("default_duration_milliseconds"),text=parsed->find("initial_text"),
            family=parsed->find("font_family"),font=parsed->find("font_size_permyriad"),
            side=parsed->find("side_margin_permyriad"),bottom=parsed->find("bottom_margin_permyriad"),
            height=parsed->find("maximum_height_permyriad");
        const auto whole=[](const ii::json::Value& value) -> std::uint64_t {
            if (const auto* n=std::get_if<std::uint64_t>(&value.storage())) return *n;
            if (const auto* n=std::get_if<std::int64_t>(&value.storage());n && *n>=0) return std::uint64_t(*n);
            return 0;
        };
        if (!version || !duration || !text || !family || !font || !side || !bottom || !height || whole(version->get())!=1) return std::unexpected("Incomplete caption policy");
        const auto value=whole(duration->get());
        const auto label=text->get().get<std::string>(),font_family=family->get().get<std::string>();
        const auto font_size=whole(font->get()),side_margin=whole(side->get()),bottom_margin=whole(bottom->get()),
            maximum_height=whole(height->get());
        if (!value || value>std::numeric_limits<std::uint32_t>::max() || !label || label->get().empty() || !font_family || font_family->get().empty() ||
            font_family->get().size()>1024 || font_family->get().find('\0')!=std::string::npos ||
            !ii::core::valid_utf8(font_family->get()) || !font_size || font_size>10000 ||
            !side_margin || side_margin>=5000 || !bottom_margin || bottom_margin>=10000 || !maximum_height ||
            maximum_height>10000-bottom_margin ||
            label->get().size()>iiSharedCanvas::SerializationLimits{}.maximumStringBytes ||
            label->get().find('\0')!=std::string::npos || !ii::core::valid_utf8(label->get()))
            return std::unexpected("Invalid caption duration or initial text");
        return SequenceCaptionPolicy{std::uint32_t(value),label->get(),font_family->get(),
            std::uint16_t(font_size),std::uint16_t(side_margin),std::uint16_t(bottom_margin),std::uint16_t(maximum_height)};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to parse caption policy");
    } catch (...) {
        return std::unexpected("Cannot parse caption policy");
    }
}
} // namespace congregation::native
