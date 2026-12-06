#include "CustomShapePresetSession.h"
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
namespace {
// Reject excess caller-supplied geometry before the session copies its proposal.
[[nodiscard]] bool within_budget(const StoredCustomShapePreset& entry) noexcept {
    const auto& asset = entry.shape.asset;
    if (entry.id.size() > 1024 || entry.name.size() > 1024 || asset.id.size() > 4096 ||
        asset.paths.empty() || asset.paths.size() > CustomShapePresetLimits::paths) return false;
    std::size_t commands = 0;
    for (const auto& path : asset.paths) {
        if (path.commands.size() > CustomShapePresetLimits::commands - commands) return false;
        commands += path.commands.size();
    }
    return !asset.shape || asset.shape->nodes.size() <= CustomShapePresetLimits::commands - commands;
}
} // namespace

std::expected<CustomShapePresetSessionResult, std::string>
execute_custom_shape_preset_session(CustomShapePresetSessionState& state,
                                    const CustomShapePresetSessionRequest& request) {
    try {
        if (state.generation == std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The shape catalog generation is exhausted");
        if (request.operation == CustomShapePresetSessionOperation::load) {
            CustomShapePresetStoreRequest read; read.store = state.store;
            auto stored = execute_custom_shape_preset_store(read);
            if (!stored) return std::unexpected(stored.error());
            CustomShapePresetSessionResult response{state.generation + 1, {}};
            state.entries = std::move(stored->entries);
            state.original = std::move(stored->original);
            state.generation = response.generation;
            state.loaded = true;
            return response;
        }
        if (request.operation != CustomShapePresetSessionOperation::define)
            return std::unexpected("The shape catalog operation is unsupported");
        if (!state.loaded) return std::unexpected("The shape catalog has not been loaded");
        if (request.expected_generation != state.generation)
            return std::unexpected("The shape catalog changed; request the operation again");
        if (state.entries.size() >= CustomShapePresetLimits::entries || !within_budget(request.entry))
            return std::unexpected("The shape catalog or geometry exceeds its budget");
        CustomShapePresetStoreRequest write;
        write.operation = CustomShapePresetStoreOperation::write;
        write.store = state.store;
        write.entries = state.entries;
        write.entries.push_back(request.entry);
        write.original = state.original;
        CustomShapePresetSessionResult response{state.generation + 1, request.entry.id};
        auto saved = execute_custom_shape_preset_store(write);
        if (!saved) return std::unexpected(saved.error());
        state.entries = std::move(saved->entries);
        state.original = std::move(saved->original);
        state.generation = response.generation;
        return response;
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native
