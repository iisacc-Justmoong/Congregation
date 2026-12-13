#include "SequenceRenderJob.h"
#include <iiGUI/Image.h>

namespace congregation::native {
std::expected<RasterLayer,std::string> render_sequence_frame(const SequenceRenderRequest& request) {
    const auto& p=request.policy;
    if (request.cancelled && request.cancelled()) return std::unexpected("Sequence frame rendering was cancelled");
    auto plan=plan_sequence_frame({request.document,request.sequence_id,request.frame,p.maximum_items,
                                   p.maximum_matches,p.maximum_media_bytes});
    if (!plan) return std::unexpected(plan.error());
    if (plan->extent.width<=0 || plan->extent.height<=0 ||
        std::uint32_t(plan->extent.width)>ii::gui::maximum_image_dimension ||
        std::uint32_t(plan->extent.height)>ii::gui::maximum_image_dimension)
        return std::unexpected("The sequence preview exceeds the native image dimensions");
    if (request.cancelled && request.cancelled()) return std::unexpected("Sequence frame rendering was cancelled");
    auto decoded=decode_sequence_frames({*plan,p.maximum_input_bytes,p.maximum_frame_pixels,p.maximum_total_pixels,
        p.maximum_video_frames,p.maximum_video_decoded_bytes,p.maximum_video_packets,request.cancelled});
    if (!decoded) return std::unexpected(decoded.error());
    return composite_sequence_frame({*plan,*decoded,p.track_order,p.crop_units,p.skew_units,
        p.maximum_output_pixels,p.maximum_total_pixels,p.maximum_items,request.cancelled,request.caption_bitmaps,
        p.optical_flow});
}
} // namespace congregation::native
