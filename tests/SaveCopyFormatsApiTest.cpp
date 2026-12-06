#include <Canvas/Artwork.h>
#include <Storage/SocietyFiles.h>
#include <concepts>
#include <filesystem>

// A caller must opt into a non-native format; the pre-existing one-argument
// API retains its native-only behavior and protection of the source file.
template<class T> concept ExplicitCopyFormat = requires(T& art, const std::filesystem::path& path) {
    { art.save_copy(path, congregation::native::SaveCopyFormat::png) } -> std::same_as<bool>;
    { art.save_copy(path, congregation::native::SaveCopyFormat::psd) } -> std::same_as<bool>;
};
template<class T> concept CopyDestination = requires(const T& files, const std::filesystem::path& path) {
    files.destination(path, congregation::native::SocietyDestination::copy);
};
static_assert(ExplicitCopyFormat<congregation::native::Artwork>);
static_assert(CopyDestination<congregation::native::SocietyFiles>);
int main() {}
