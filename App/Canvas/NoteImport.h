#pragma once

#include <Document/Document.h>
#include <iiGeneralDocument/Pdf/Objects.h>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {

// A detached placement has no access to the document or source file. The
// document owner supplies identities and publishes all placements atomically.
struct ImportedDocumentNote final {
    std::string text, author;
    double x{}, y{};
    std::optional<std::uint32_t> icon_argb;
};

// A detached projection can safely cross to a worker without copying pixels,
// holding document references, or granting it mutation authority.
struct NoteImportCanvas final {
    iiSharedCanvas::CanvasMode mode{};
    iiSharedCanvas::CanvasExtent extent{};
    iiSharedCanvas::CanvasOrigin origin{};
    iiSharedCanvas::DocumentPixelAspectRatio pixel_aspect{};
    std::optional<double> pixels_per_inch;
    std::size_t existing_notes{};
    bool operator==(const NoteImportCanvas &) const = default;
};
[[nodiscard]] NoteImportCanvas note_import_canvas(const iiSharedCanvas::Document &) noexcept;

// Convert page coordinates to a finite canvas without mutating either input.
// PDF page crop, rotation, user units and the document's physical pixel aspect
// are honored. When PDF resolution is unknown, compatible page/canvas sizes
// determine a common scale. FDF has no page geometry and therefore requires
// authored document DPI. Notes on other pages are rejected rather than mixed
// onto one canvas. The caller supplies the maximum published note count.
[[nodiscard]] std::expected<std::vector<ImportedDocumentNote>,std::string>
plan_imported_document_notes(const ii::document::pdf::TextNotes &source,
                             const NoteImportCanvas &canvas,
                             std::size_t maximum_notes);

} // namespace congregation::native
