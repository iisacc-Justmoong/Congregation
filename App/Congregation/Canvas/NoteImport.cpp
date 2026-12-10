#include "NoteImport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <new>

namespace congregation::native {
NoteImportCanvas note_import_canvas(const iiSharedCanvas::Document &document) noexcept
{
    return {document.canvasMode,document.extent,iiSharedCanvas::canvasOrigin(document),
            document.pixelAspectRatio,document.pixelsPerInch,document.notes.size()};
}
std::expected<std::vector<ImportedDocumentNote>,std::string>
plan_imported_document_notes(const ii::document::pdf::TextNotes &source,
                             const NoteImportCanvas &canvas,
                             std::size_t maximum_notes)
{
    using namespace iiSharedCanvas;
    if (canvas.mode!=CanvasMode::Finite || canvas.extent.width<=0 || canvas.extent.height<=0)
        return std::unexpected("Importing notes requires a finite canvas");
    if (source.notes.size()>maximum_notes || canvas.existing_notes>maximum_notes-source.notes.size())
        return std::unexpected("The document note count exceeds its work budget");
    if (!canvas.pixel_aspect.numerator || !canvas.pixel_aspect.denominator)
        return std::unexpected("The document pixel aspect is invalid");
    const double aspect=double(canvas.pixel_aspect.numerator)/canvas.pixel_aspect.denominator;
    if (!std::isfinite(aspect) || aspect<=0) return std::unexpected("The document pixel aspect is invalid");
    if (canvas.pixels_per_inch && (!std::isfinite(*canvas.pixels_per_inch) || *canvas.pixels_per_inch<=0))
        return std::unexpected("The document physical resolution is invalid");
    if (source.isFdf && !canvas.pixels_per_inch && !source.notes.empty())
        return std::unexpected("FDF notes require an authored document resolution");
    try {
        std::vector<ImportedDocumentNote> result;result.reserve(source.notes.size());
        for (const auto &note:source.notes) {
            if (note.pageIndex!=0) return std::unexpected("Notes from multiple source pages cannot be placed on one canvas");
            const auto &box=note.rectangle;
            if (!std::isfinite(box.x0) || !std::isfinite(box.y0) || !std::isfinite(box.x1) || !std::isfinite(box.y1) ||
                box.x1<=box.x0 || box.y1<=box.y0)
                return std::unexpected("A source note has invalid coordinates");
            double left{},top{},scale{};
            if (source.isFdf) {
                scale=*canvas.pixels_per_inch/72.;
                left=box.x0;top=double(canvas.extent.height)/scale-box.y1;
            } else {
                if (source.pages.empty()) return std::unexpected("The PDF note page is unavailable");
                const auto &page=source.pages.front();const auto &crop=page.cropBox;
                if (!std::isfinite(page.userUnit) || page.userUnit<=0 || !std::isfinite(crop.x0) ||
                    !std::isfinite(crop.y0) || !std::isfinite(crop.x1) || !std::isfinite(crop.y1) ||
                    crop.x1<=crop.x0 || crop.y1<=crop.y0 ||
                    (page.clockwiseRotation!=0 && page.clockwiseRotation!=90 &&
                     page.clockwiseRotation!=180 && page.clockwiseRotation!=270))
                    return std::unexpected("The PDF page geometry is invalid");
                const double width=(crop.x1-crop.x0)*page.userUnit;
                const double height=(crop.y1-crop.y0)*page.userUnit;
                const bool quarter=page.clockwiseRotation==90 || page.clockwiseRotation==270;
                const double displayed_width=quarter ? height : width,displayed_height=quarter ? width : height;
                if (canvas.pixels_per_inch) scale=*canvas.pixels_per_inch/72.;
                else {
                    const double horizontal=double(canvas.extent.width)*aspect/displayed_width;
                    const double vertical=double(canvas.extent.height)/displayed_height;
                    // A single source pixel of rounding is allowed when a PDF
                    // page is a physical projection of an integer canvas.
                    if (!std::isfinite(horizontal) || !std::isfinite(vertical) || horizontal<=0 || vertical<=0 ||
                        std::abs(horizontal-vertical)*std::max(displayed_width,displayed_height)>std::max(1.,aspect))
                        return std::unexpected("PDF page dimensions do not determine the document resolution");
                    scale=(horizontal+vertical)/2.;
                }
                left=std::numeric_limits<double>::infinity();top=left;
                for (double px:{box.x0,box.x1}) for (double py:{box.y0,box.y1}) {
                    const double x=(px-crop.x0)*page.userUnit,y=(crop.y1-py)*page.userUnit;
                    double rx=x,ry=y;
                    switch (page.clockwiseRotation) {
                    case 90: rx=height-y;ry=x;break;
                    case 180: rx=width-x;ry=height-y;break;
                    case 270: rx=y;ry=width-x;break;
                    default:break;
                    }
                    left=std::min(left,rx);top=std::min(top,ry);
                }
            }
            const double x=canvas.origin.x+left*scale/aspect,y=canvas.origin.y+top*scale;
            if (!std::isfinite(scale) || scale<=0 || !std::isfinite(x) || !std::isfinite(y))
                return std::unexpected("A source note exceeds the canvas coordinate range");
            result.push_back({note.text,note.author,x,y,note.iconArgb});
        }
        return result;
    } catch (const std::bad_alloc &) {return std::unexpected("Insufficient memory to place imported notes");}
}
} // namespace congregation::native
