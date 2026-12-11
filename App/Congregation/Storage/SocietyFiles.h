#pragma once
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace congregation::native {
// Explicit policy for standard native saves versus user-chosen copy formats.
enum class SocietyDestination { document, copy };
// A validated, pinned Society Files section. Never creates a private fallback.
class SocietyFiles final {
public:
    static std::expected<SocietyFiles,std::string> discover();
    // A caller-owned record is considered only after the current Society
    // selection fails and never replaces a conflicting explicit selection.
    static std::expected<SocietyFiles,std::string> discover(const std::filesystem::path& local_record);
    static std::expected<SocietyFiles,std::string> from_registry(const std::filesystem::path& registry);
    static std::expected<SocietyFiles,std::string> from_local_records(const std::filesystem::path& registry,
                                                                      const std::filesystem::path& local_record);
    // Persist only this validated identity to an application-owned record. An
    // unknown existing file or concurrently modified record is preserved.
    [[nodiscard]] bool remember(const std::filesystem::path& local_record) const;
    static std::expected<SocietyFiles,std::string> from_group(const std::filesystem::path& group);
    // A system group is used only when it contains a valid Society selection.
    // Otherwise mobile applications have separate sandbox-owned packages.
    static std::expected<SocietyFiles,std::string> from_mobile(
        const std::filesystem::path& application_storage,
        const std::optional<std::filesystem::path>& system_group = {}, bool migrate = false);
    [[nodiscard]] const std::filesystem::path& root() const noexcept { return files_; }
    [[nodiscard]] const std::filesystem::path& container_path() const noexcept { return container_; }
    [[nodiscard]] const std::string& container_id() const noexcept { return id_; }
    // Validate a caller-selected path in the pinned Files tree. Ordinary
    // document saves remain .iisc-only; copy saves accept supported formats.
    // No file is created or modified and no borrowed path outlives the call.
    [[nodiscard]] std::expected<std::filesystem::path,std::string>
        destination(const std::filesystem::path& path, SocietyDestination purpose = SocietyDestination::document) const;
    [[nodiscard]] bool available() const;
private:
    SocietyFiles(std::filesystem::path container,std::filesystem::path files,std::string id,
                 std::filesystem::path registry = {})
        : container_(std::move(container)),files_(std::move(files)),registry_(std::move(registry)),id_(std::move(id)) {}
    std::filesystem::path container_,files_,registry_,group_,guard_registry_;
    std::string id_,storage_id_,storage_kind_,owner_;
};
}
