#include "BrushPresetSession.h"
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<BrushPresetSessionResult, std::string>
execute_brush_preset_session(BrushPresetSessionState& state, const BrushPresetSessionRequest& request) {
    try {
        if (state.generation == std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The brush catalog generation is exhausted");
        if (request.operation == BrushPresetSessionOperation::load) {
            BrushPresetStoreRequest read; read.store = state.store;
            auto stored = execute_brush_preset_store(read);
            if (!stored) return std::unexpected(stored.error());
            BrushPresetSessionResult response{state.generation + 1, {}};
            state.entries = std::move(stored->entries);
            state.original = std::move(stored->original);
            state.generation = response.generation;
            state.loaded = true;
            return response;
        }
        if (request.operation != BrushPresetSessionOperation::define)
            return std::unexpected("The brush catalog operation is unsupported");
        if (!state.loaded) return std::unexpected("The brush catalog has not been loaded");
        if (request.expected_generation != state.generation)
            return std::unexpected("The brush catalog changed; request the operation again");
        // Build the complete write and owned response before accessing storage.
        // A failed validation, stale file or allocation leaves state untouched.
        BrushPresetStoreRequest write;
        write.operation = BrushPresetStoreOperation::write;
        write.store = state.store;
        write.entries = state.entries;
        write.entries.push_back(request.entry);
        write.original = state.original;
        BrushPresetSessionResult response{state.generation + 1, request.entry.id};
        auto saved = execute_brush_preset_store(write);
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
