#include "PixelRatioSession.h"
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<PixelRatioSessionResult, std::string>
execute_pixel_ratio_session(PixelRatioSessionState& state, const PixelRatioSessionRequest& request)
{
    try {
        if (request.operation == PixelRatioSessionOperation::load) {
            if (state.generation == std::numeric_limits<std::uint64_t>::max())
                return std::unexpected("The pixel ratio generation is exhausted");
            PixelRatioStoreRequest read;
            read.store = state.store;
            read.defaults = state.defaults;
            auto stored = execute_pixel_ratio_store(read);
            if (!stored) return std::unexpected(stored.error());
            PixelRatioSessionResult response{stored->entries, state.generation + 1};
            state.entries = std::move(stored->entries);
            state.original = std::move(stored->original);
            state.generation = response.generation;
            state.loaded = true;
            return std::move(response);
        }
        if (!state.loaded) return std::unexpected("The pixel ratio settings have not been loaded");
        if (request.expected_generation != state.generation)
            return std::unexpected("The pixel ratio list changed; request the operation again");
        PixelRatioRequest operation;
        switch (request.operation) {
        case PixelRatioSessionOperation::define: operation.operation = PixelRatioOperation::define; break;
        case PixelRatioSessionOperation::erase: operation.operation = PixelRatioOperation::erase; break;
        case PixelRatioSessionOperation::reset_append: operation.operation = PixelRatioOperation::reset_append; break;
        case PixelRatioSessionOperation::reset_replace: operation.operation = PixelRatioOperation::reset_replace; break;
        case PixelRatioSessionOperation::load: return std::unexpected("Unsupported pixel ratio session operation");
        default: return std::unexpected("Unsupported pixel ratio session operation");
        }
        operation.id = request.id;
        operation.name = request.name;
        operation.factor = request.factor;
        auto next = execute_pixel_ratio_catalog(state.entries, state.defaults, operation);
        if (!next) return std::unexpected(next.error());
        if (*next == state.entries) return PixelRatioSessionResult{state.entries, state.generation};
        if (state.generation == std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The pixel ratio generation is exhausted");
        // Allocate the caller's response and complete request before writing.
        // The committed state then takes ownership through non-allocating moves.
        PixelRatioSessionResult response{*next, state.generation + 1};
        PixelRatioStoreRequest write;
        write.operation = PixelRatioStoreOperation::write;
        write.store = state.store;
        write.defaults = state.defaults;
        write.entries = std::move(*next);
        write.original = state.original;
        auto saved = execute_pixel_ratio_store(write);
        if (!saved) return std::unexpected(saved.error());
        state.entries = std::move(saved->entries);
        state.original = std::move(saved->original);
        state.generation = response.generation;
        return std::move(response);
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native
