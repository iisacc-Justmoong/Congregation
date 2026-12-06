#include "PatternPresetSession.h"
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<PatternPresetSessionResult, std::string>
execute_pattern_preset_session(PatternPresetSessionState& state, const PatternPresetSessionRequest& request) {
    try {
        if (state.generation == std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The pattern catalog generation is exhausted");
        if (request.operation == PatternPresetSessionOperation::load) {
            PatternPresetStoreRequest read; read.store = state.store;
            auto stored = execute_pattern_preset_store(read);
            if (!stored) return std::unexpected(stored.error());
            PatternPresetSessionResult response{state.generation + 1, {}};
            state.entries = std::move(stored->entries);
            state.original = std::move(stored->original);
            state.generation = response.generation;
            state.loaded = true;
            return response;
        }
        if (request.operation != PatternPresetSessionOperation::define)
            return std::unexpected("The pattern catalog operation is unsupported");
        if (!state.loaded) return std::unexpected("The pattern catalog has not been loaded");
        if (request.expected_generation != state.generation)
            return std::unexpected("The pattern catalog changed; request the operation again");
        if (request.entry.tile.pixels.size() > pattern_catalog_maximum_pixels)
            return std::unexpected("The pattern tile exceeds the catalog limit");
        // Prepare the complete proposal and return value before publishing.
        // Failed validation, stale storage or allocation leaves state intact.
        PatternPresetStoreRequest write;
        write.operation = PatternPresetStoreOperation::write;
        write.store = state.store;
        write.entries = state.entries;
        write.entries.push_back(request.entry);
        write.original = state.original;
        PatternPresetSessionResult response{state.generation + 1, request.entry.id};
        auto saved = execute_pattern_preset_store(write);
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
