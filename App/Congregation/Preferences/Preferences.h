#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
namespace congregation
{
std::filesystem::path application_data();
std::filesystem::path application_cache();

// Detached quick-export values loaded from the host's explicitly selected
// preference store. An empty directory requests a folder at invocation time;
// quality -1 delegates to the image SDK. The matte is always opaque.
struct QuickExportPreferences final
{
    int quality = -1;
    std::uint32_t matte_argb = 0xffffffffU;
    std::filesystem::path directory;
};

class Preferences final
{
  public:
    Preferences(std::filesystem::path settings = {}, std::filesystem::path storage = {});
    bool start_recent = false, discover_nearby = true, invitations_allowed = false;
    std::string profile_name="Guest";
    QuickExportPreferences quick_export;
    void set_start_recent(bool);
    void set_discover_nearby(bool);
    void set_profile_name(std::string);
    void set_invitations_allowed(bool);
    bool record_recovery(const std::filesystem::path&);
    [[nodiscard]] std::filesystem::path storage_path() const;
    [[nodiscard]] std::filesystem::path existing_canvas() const;
    bool record_canvas(const std::filesystem::path&) const;
    bool clear_canvas();

  private:
    void save();
    std::filesystem::path settings_, storage_;
    std::map<std::string, std::string> values_;
};
} // namespace congregation
