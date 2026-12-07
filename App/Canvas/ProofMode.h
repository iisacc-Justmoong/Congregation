#pragma once
namespace congregation::native {
// Window-local presentation choice. These values do not change the document's
// color data, profiles, ownership, or serialized representation.
enum class ProofMode { working_cmyk,protanopia,deuteranopia };
} // namespace congregation::native
