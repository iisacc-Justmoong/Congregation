#pragma once
#include <iiGUI/Desktop.h>
#include <iiGUI/Host.h>
#include <iiSDKCore/Core/Property/Observable.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace congregation::ui {
// Linux cannot rely on a desktop shell consuming the exported X11 menu, and
// Wayland has no standard global-menu protocol. The window owns its LVUI menu
// on those hosts. Cocoa retains the operating system's application menu.
[[nodiscard]] constexpr bool windowed_global_application_menu(ii::gui::HostBackend backend) noexcept {
    using ii::gui::HostBackend;
    switch (backend) {
    case HostBackend::win32:
    case HostBackend::x11:
    case HostBackend::wayland:
    case HostBackend::uikit:
    case HostBackend::android: return true;
    case HostBackend::cocoa:
    case HostBackend::web:
    case HostBackend::none: return false;
    }
    return false;
}
// Owns only the currently displayed generation of a declarative menu's items.
class MenuContentLifetime final {
public:
    ii::core::Observable<bool> active{false};
    // Create the content generation after its popup has opened.
    void opened() { active.set(true); }
    // Retire the content generation when its popup closes.
    void closed() { active.set(false); }
};
// A presentation row keeps the application's existing command and submenu state.
class GlobalApplicationMenuEntry final {
public:
    std::string id, label, shortcut, check_icon;
    bool separator=false, enabled=true, has_children=false, has_shortcut=false, keep_open=false;
    bool checked=false, checked_children=false;
    std::vector<std::shared_ptr<GlobalApplicationMenuEntry>> children;
    ii::core::Observable<std::vector<std::shared_ptr<GlobalApplicationMenuEntry>>> active_children{
        std::vector<std::shared_ptr<GlobalApplicationMenuEntry>>{}};
    MenuContentLifetime submenu_content;
    std::function<void()> command;
    // Only enabled leaf commands can perform an application action.
    void activate() const { if (enabled && !separator && !has_children) {auto action=command;if (action) action();} }
    // Top-level controls ask the owning presentation to select their category.
    void open() const { if (enabled && request_open) request_open(id); }
    // Mount a fresh child generation only while this submenu is open.
    void open_children() { submenu_content.opened(); active_children.set(children); }
    // Retire all mounted child rows and their observers when this submenu closes.
    void close_children() { submenu_content.closed(); active_children.set({}); }
    std::function<void(const std::string&)> request_open;
};

// Projects the native application menu into LVUI without duplicating commands.
class GlobalApplicationMenu final {
public:
    using Entry = std::shared_ptr<GlobalApplicationMenuEntry>;
    ii::core::Observable<std::vector<Entry>> heads{std::vector<Entry>{}};
    ii::core::Observable<std::vector<Entry>> rows{std::vector<Entry>{}};
    ii::core::Observable<std::vector<Entry>> active_rows{std::vector<Entry>{}};
    // The currently displayed page reserves an icon column only when a
    // direct command has a checkmark; nested menus own their columns.
    ii::core::Observable<bool> checked_rows{false};
    std::function<void(const std::string&)> on_open;
    // Rebuild the presentation from the app's authoritative menu tree.
    void replace(const std::vector<ii::gui::AppMenuItem>& source) {
        std::vector<Entry> next;
        next.reserve(source.size());
        for (std::size_t i=0;i<source.size();++i) {
            auto head=make_entry(source[i],"menu-"+std::to_string(i));
            head->request_open=[this](const std::string& id) {
                if (select(id) && on_open) on_open(id);
            };
            next.push_back(std::move(head));
        }
        heads.set(std::move(next));
        current_.clear();offset_=0;
        set_rows({});
    }
    // Select a category without changing the menu when the identifier is unknown.
    bool select(const std::string& id) {
        const auto& values=heads.get();
        const auto found=std::ranges::find_if(values,[&](const Entry& entry){return entry->id==id;});
        if (found==values.end()) return false;
        current_=(*found)->children;offset_=0;publish();
        return true;
    }
    // Compact categories drill into the same list without replacing the popup.
    void show_all() {
        current_.clear();offset_=0;
        for (const auto& head:heads.get()) {
            auto choice=std::make_shared<GlobalApplicationMenuEntry>();
            choice->id=head->id;choice->label=head->label;choice->enabled=head->enabled;choice->keep_open=true;
            choice->command=[this,id=head->id] { (void)select(id); };
            current_.push_back(std::move(choice));
        }
        publish();
    }
    // Bound menu length to the available height while preserving every row.
    void set_capacity(std::size_t value) {
        const auto next=std::max<std::size_t>(4,value);
        if (capacity_==next) return;
        capacity_=next;offset_=0;
        if (!current_.empty()) publish();
    }
    // Reset submenu activations before their owning item generations disappear.
    void retire_active_submenus() { retire_submenus(rows.get()); }
    // Publish menu rows only for the duration of the visible popup generation.
    void opened() { active_=true; active_rows.set(rows.get()); }
    // Retire nested generations before releasing the top-level rows.
    void closed() { active_=false; retire_active_submenus(); active_rows.set({}); }
private:
    std::vector<Entry> current_;
    std::size_t capacity_=std::numeric_limits<std::size_t>::max(),offset_=0;
    bool active_=false;
    // Work from a snapshot because retiring one submenu may notify observers.
    static void retire_submenus(std::vector<Entry> entries) {
        for (const auto& entry:entries) if (entry) {
            retire_submenus(entry->children);
            if (entry->submenu_content.active.get() || !entry->active_children.get().empty()) entry->close_children();
        }
    }
    // Preserve state for an unchanged page; otherwise retire its old submenus first.
    void set_rows(std::vector<Entry> next) {
        if (rows.get()!=next) {
            retire_active_submenus();
            if (active_) active_rows.set({});
        }
        checked_rows.set(std::ranges::any_of(next, [](const Entry& entry) { return entry && entry->checked; }));
        rows.set(next);
        if (active_) active_rows.set(std::move(next));
    }
    // Publish a contiguous page with explicit navigation for clipped menus.
    void publish() {
        if (current_.size()<=capacity_) {set_rows(current_);return;}
        const auto count=capacity_-2;
        std::vector<Entry> page;
        const auto navigation=[this](std::string id,std::string label,std::function<void()> action) {
            auto entry=std::make_shared<GlobalApplicationMenuEntry>();
            entry->id=std::move(id);entry->label=std::move(label);entry->keep_open=true;entry->command=std::move(action);
            return entry;
        };
        if (offset_>0) page.push_back(navigation("@previous","Previous…",[this,count] {
            offset_=offset_>=count?offset_-count:0;publish();
        }));
        const auto end=std::min(current_.size(),offset_+count);
        page.insert(page.end(),current_.begin()+offset_,current_.begin()+end);
        if (end<current_.size()) page.push_back(navigation("@next","More…",[this,end] {offset_=end;publish();}));
        set_rows(std::move(page));
    }
    // Convert the shortcut to a readable hint for the current platform.
    static std::string shortcut_label(const std::optional<ii::gui::AppShortcut>& value) {
        if (!value) return {};
        std::string result;
#if defined(__APPLE__)
        if (value->control) result+="Control+";
        if (value->alt) result+="Option+";
        if (value->shift) result+="Shift+";
        if (value->meta) result+="Command+";
#else
        if (value->control || value->meta) result+="Ctrl+";
        if (value->alt) result+="Alt+";
        if (value->shift) result+="Shift+";
#endif
        if (value->key=="\uF70F") return result+"F12";
        if (value->key=="\uF708") return result+"F5";
        return result+value->key;
    }
    // Create stable keys even for separators, which have no native identifier.
    static Entry make_entry(const ii::gui::AppMenuItem& source,const std::string& path) {
        auto result=std::make_shared<GlobalApplicationMenuEntry>();
        result->id=source.id.empty()?path:source.id;
        result->label=source.title;
        result->separator=source.separator;
        result->enabled=source.enabled;
        result->checked=source.checked;
        if (source.checked) result->check_icon="checkmark";
        result->has_children=!source.children.empty();
        result->shortcut=shortcut_label(source.shortcut);
        result->has_shortcut=!result->shortcut.empty();
        result->command=source.triggered;
        for (std::size_t i=0;i<source.children.size();++i)
            result->children.push_back(make_entry(source.children[i],path+"-"+std::to_string(i)));
        result->checked_children=std::ranges::any_of(result->children, [](const Entry& child) { return child->checked; });
        return result;
    }
};
}
