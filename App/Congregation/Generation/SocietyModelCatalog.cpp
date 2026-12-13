#include "SocietyModelCatalog.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace congregation::native {
namespace {
namespace fs = std::filesystem;

bool direct_directory(const fs::path& path) {
    std::error_code error;
    if (!path.is_absolute() || path.lexically_normal() != path) return false;
    const auto status = fs::symlink_status(path, error);
    if (error || !fs::is_directory(status) || fs::is_symlink(status)) return false;
    return fs::canonical(path, error) == path && !error;
}

bool safe_relative(const fs::path& path) {
    if (path.empty() || path.is_absolute() || path.lexically_normal() != path) return false;
    for (const auto& part : path) if (part == "." || part == "..") return false;
    return true;
}

std::string lowercase(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return value;
}

bool candidate(const fs::path& path) {
    const auto name = lowercase(path.filename().string());
    return name.ends_with(".safetensors") || name.ends_with(".safetensor") || name.ends_with(".gguf") ||
           name.ends_with(".ckpt") || name.ends_with(".pt") || name.ends_with(".pth") ||
           name.ends_with(".bin") || name.ends_with(".iildmodel") ||
           name.ends_with(".safetensors.index.json") || name.ends_with(".bin.index.json");
}

std::expected<GenerationModelMember, std::string> stamp(const fs::path& root, const fs::path& relative) {
    if (!safe_relative(relative)) return std::unexpected("Invalid model member path");
    const auto path = root / relative;
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (error || fs::is_symlink(status) || (!fs::is_regular_file(status) && !fs::is_directory(status)) ||
        fs::canonical(path, error) != path || error)
        return std::unexpected("A model member is missing or redirected");
    GenerationModelMember result;
    result.relative = relative;
    result.directory = fs::is_directory(status);
    result.modified = fs::last_write_time(path, error);
    if (error) return std::unexpected("Cannot inspect a model member");
#ifdef _WIN32
    const auto flags = FILE_FLAG_OPEN_REPARSE_POINT | (result.directory ? FILE_FLAG_BACKUP_SEMANTICS : 0);
    HANDLE handle = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, flags, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return std::unexpected("Cannot inspect a model member");
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    const bool valid = GetFileInformationByHandle(handle, &info) &&
        GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic)) &&
        !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
    CloseHandle(handle);
    if (!valid) return std::unexpected("A model member is missing or redirected");
    result.device = info.dwVolumeSerialNumber;
    result.object = (std::uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    result.size = result.directory ? 0 : (std::uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    result.changed_seconds = basic.ChangeTime.QuadPart;
#else
    struct stat info{};
    if (lstat(path.c_str(), &info) != 0 || (result.directory ? !S_ISDIR(info.st_mode) : !S_ISREG(info.st_mode)))
        return std::unexpected("A model member is missing or redirected");
    result.device = std::uint64_t(info.st_dev);
    result.object = std::uint64_t(info.st_ino);
    result.size = result.directory ? 0 : std::uint64_t(info.st_size);
#if defined(__APPLE__)
    result.changed_seconds = info.st_ctimespec.tv_sec;
    result.changed_nanoseconds = info.st_ctimespec.tv_nsec;
#else
    result.changed_seconds = info.st_ctim.tv_sec;
    result.changed_nanoseconds = info.st_ctim.tv_nsec;
#endif
#endif
    return result;
}

std::expected<std::vector<GenerationModelMember>, std::string> capture(
    const fs::path& root, const fs::path& relative, const std::vector<fs::path>& dependencies,
    std::size_t maximum_entries) {
    auto first = stamp(root, relative);
    if (!first) return std::unexpected(first.error());
    std::set<fs::path> members{relative};
    std::error_code error;
    if (first->directory) {
        fs::recursive_directory_iterator cursor(root / relative, error), end;
        if (error) return std::unexpected("Cannot inspect the model package");
        for (; cursor != end; cursor.increment(error)) {
            if (error || cursor.depth() >= 64) return std::unexpected("The model package is unavailable or too deep");
            const auto member = cursor->path().lexically_relative(root);
            if (!safe_relative(member) || !members.insert(member).second || members.size() > maximum_entries)
                return std::unexpected("The model package exceeds its inspection limit");
        }
        if (error) return std::unexpected("Cannot inspect the model package");
    } else {
        auto stem_model = relative; stem_model.replace_extension(".model.json");
        auto full_model = relative; full_model += ".model.json";
        auto stem_civitai = relative; stem_civitai.replace_extension(".civitai.info");
        auto full_civitai = relative; full_civitai += ".civitai.info";
        for (const auto& sidecar : {stem_model, full_model, stem_civitai, full_civitai}) {
            const auto status = fs::symlink_status(root / sidecar, error);
            if (error == std::errc::no_such_file_or_directory) { error.clear(); continue; }
            if (error) return std::unexpected("Cannot inspect model metadata");
            if (fs::exists(status)) members.insert(sidecar);
        }
    }
    for (const auto& dependency : dependencies) {
        if (!safe_relative(dependency)) return std::unexpected("A model dependency escapes Society Models");
        members.insert(dependency);
    }
    if (members.size() > maximum_entries) return std::unexpected("The model package exceeds its inspection limit");
    std::vector<GenerationModelMember> result;
    result.reserve(members.size());
    for (const auto& member : members) {
        auto value = stamp(root, member);
        if (!value) return std::unexpected(value.error());
        result.push_back(std::move(*value));
    }
    return result;
}
} // namespace

std::expected<GenerationModel, std::string> inspect_generation_model(
    const fs::path& root, const fs::path& chosen, const GenerationModelInspector& inspect,
    std::size_t maximum_entries) {
    if (!inspect || !maximum_entries || !direct_directory(root) || !chosen.is_absolute() ||
        chosen.lexically_normal() != chosen)
        return std::unexpected("Society Models or the selected path is unavailable");
    const auto relative = chosen.lexically_relative(root);
    if (!safe_relative(relative)) return std::unexpected("Choose a model stored in Society Models");
    for (const auto& part : relative)
        if (part.string().starts_with('.')) return std::unexpected("Hidden model paths are unavailable");
    try {
        std::error_code error;
        const auto status = fs::symlink_status(chosen, error);
        if (error || fs::is_symlink(status) ||
            (!fs::is_directory(status) && (!fs::is_regular_file(status) || !candidate(chosen))))
            return std::unexpected("Choose a supported Society model");
        if (fs::is_directory(status)) {
            const auto marker = fs::symlink_status(chosen / "model_index.json", error);
            if (error || !fs::is_regular_file(marker) || fs::is_symlink(marker))
                return std::unexpected("The selected directory is not a model package");
        }
        auto before = capture(root, relative, {}, maximum_entries);
        if (!before) return std::unexpected(before.error());
        auto traits = inspect(chosen);
        if (!traits) return std::unexpected(traits.error());
        auto after = capture(root, relative, {}, maximum_entries);
        if (!after || *before != *after) return std::unexpected("The Society model changed during inspection");
        if (!traits->image && !traits->video) {
            if (fs::is_directory(status))
                return std::unexpected("The selected model directory is not supported; choose a checkpoint or shard index");
            return std::unexpected("The selected model has no supported generation capability");
        }
        std::vector<fs::path> dependencies;
        for (const auto& input : traits->dependencies) {
            const auto dependency = input.is_absolute() ? input.lexically_relative(root) : input;
            if (!safe_relative(dependency)) return std::unexpected("A model dependency escapes Society Models");
            dependencies.push_back(dependency);
        }
        auto members = capture(root, relative, dependencies, maximum_entries);
        if (!members) return std::unexpected(members.error());
        return GenerationModel{root, relative, traits->image, traits->video, std::move(dependencies), std::move(*members)};
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot inspect the Society model: ") + error.what());
    }
}

std::expected<std::vector<GenerationModel>, std::string> discover_generation_models(
    const fs::path& root, const GenerationModelInspector& inspect, std::size_t maximum_entries) {
    if (!inspect || !maximum_entries || !direct_directory(root))
        return std::unexpected("Society Models or its metadata inspector is unavailable");
    try {
        std::vector<GenerationModel> result;
        std::error_code error;
        fs::recursive_directory_iterator cursor(root, error), end;
        if (error) return std::unexpected("Cannot read Society Models");
        std::size_t visited = 0;
        for (; cursor != end; cursor.increment(error)) {
            if (error || ++visited > maximum_entries || cursor.depth() >= 64)
                return std::unexpected("Society Models exceeds its inspection limit or is unavailable");
            const auto path = cursor->path();
            const auto name = path.filename().string();
            const auto status = cursor->symlink_status(error);
            if (error) return std::unexpected("Cannot inspect a Society model");
            if (name.empty() || name.front() == '.' || fs::is_symlink(status)) {
                if (fs::is_directory(status)) cursor.disable_recursion_pending();
                continue;
            }
            const bool directory = fs::is_directory(status);
            if (directory) {
                const auto marker = fs::symlink_status(path / "model_index.json", error);
                if (error == std::errc::no_such_file_or_directory) error.clear();
                else if (error) return std::unexpected("Cannot inspect a model package");
                if (!fs::is_regular_file(marker) || fs::is_symlink(marker)) continue;
                cursor.disable_recursion_pending();
            } else if (!fs::is_regular_file(status) || !candidate(path)) continue;
            const auto relative = path.lexically_relative(root);
            auto before = capture(root, relative, {}, maximum_entries);
            if (!before) return std::unexpected(before.error());
            auto traits = inspect(path);
            if (!traits) return std::unexpected(traits.error());
            auto after = capture(root, relative, {}, maximum_entries);
            if (!after || *before != *after) return std::unexpected("A Society model changed during inspection");
            if (!traits->image && !traits->video) continue;
            std::vector<fs::path> dependencies;
            for (const auto& input : traits->dependencies) {
                const auto dependency = input.is_absolute() ? input.lexically_relative(root) : input;
                if (!safe_relative(dependency)) return std::unexpected("A model dependency escapes Society Models");
                dependencies.push_back(dependency);
            }
            auto members = capture(root, relative, dependencies, maximum_entries);
            if (!members) return std::unexpected(members.error());
            result.push_back({root, relative, traits->image, traits->video, std::move(dependencies), std::move(*members)});
        }
        if (error) return std::unexpected("Cannot read Society Models");
        // Index members are selectable through their complete index, not as
        // unrelated individual checkpoints. Packages were pruned during walk.
        std::set<fs::path> indexed_members;
        for (const auto& model : result)
            indexed_members.insert(model.dependencies.begin(), model.dependencies.end());
        std::erase_if(result, [&](const auto& model) { return indexed_members.contains(model.relative); });
        std::ranges::sort(result, {}, &GenerationModel::relative);
        return result;
    } catch (const std::exception& error) { return std::unexpected(std::string("Cannot inspect Society Models: ") + error.what()); }
}

std::expected<fs::path, std::string> resolve_generation_model(const fs::path& root, const GenerationModel& model) {
    if (root != model.root || !direct_directory(root) || !safe_relative(model.relative) ||
        (!model.image && !model.video) || model.members.empty())
        return std::unexpected("The selected Society model is unavailable");
    try {
        auto current = capture(root, model.relative, model.dependencies, 10000);
        if (!current || *current != model.members) return std::unexpected("The selected Society model has changed");
        return root / model.relative;
    } catch (const std::exception&) { return std::unexpected("Cannot verify the selected Society model"); }
}
} // namespace congregation::native
