#pragma once

#include "GenerationChoiceBackend.h"
#include "GenerationChoiceView.generated.h"
#include "Shared/NativeViewBackend.h"
#include "Shared/Style.h"
#include <LVUI>
#include <iiGUI>
#include <memory>

namespace congregation::ui {

// A source is shared by panel mounts; each activation builds and retires its
// own popup and anchor. Neither the source nor callbacks own the window.
[[nodiscard]] inline std::shared_ptr<ii::gui::NativeViewSource> generation_choice_source(
    std::shared_ptr<GenerationPanelState> state, bool model) {
    return std::make_shared<native::NativeSurfaceSource>(
        [state = std::move(state), model](ii::gui::WidgetBuilder& widgets) -> ii::core::Result<void> {
            auto host = widgets.content_host({}, "generation-choice-host",
                {native::Metric::size200 + native::Metric::space6, native::Metric::size20});
            if (!host) return std::unexpected(host.error());
            return host->set_content([host = *host, state, model](ii::gui::WidgetBuilder& builder) {
                using View = lvui_generated::GenerationChoiceView;
                std::shared_ptr<View::Scope> scope;
                auto factories = lvui::native::BackendFactories{}.with<GenerationChoiceBackend>(
                    [state, model] { return GenerationChoiceBackend(state, model); });
                if (auto built = View::build(builder, {}, {}, &scope, factories); !built) return built;
                return builder.on_publish([host, weak = std::weak_ptr(scope)] {
                    auto owner = weak.lock();
                    if (!owner) return;
                    auto menu = host.content_item("generation-choice-menu");
                    auto anchor = host.content_item("generation-choice-button");
                    if (menu && anchor) owner->backend_0.attach_menu(*menu, *anchor);
                });
            });
        });
}
} // namespace congregation::ui
