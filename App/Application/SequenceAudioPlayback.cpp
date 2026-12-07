#include "SequenceAudioPlayback.h"
#include <iiDeviceMultimedia/IO/Hardware.h>
#include <algorithm>
#include <chrono>
#include <limits>
#include <span>
#include <thread>
#if defined(_WIN32)
#include <objbase.h>
#endif

namespace congregation::native {
std::expected<void,std::string> play_sequence_audio(const SequenceAudioPlaybackRequest& request) {
    using namespace ii::device;
    const auto& audio=request.audio;
    if ((audio.channels!=1 && audio.channels!=2) || audio.sample_rate<8000 || audio.sample_rate>192000 ||
        audio.samples.empty() || audio.samples.size()%audio.channels || !request.buffer_frames ||
        request.queued_frames<request.buffer_frames || request.first_frame>=audio.samples.size()/audio.channels ||
        !request.started)
        return std::unexpected("Invalid sequence audio playback request");
    try {
#if defined(_WIN32)
        // iiDeviceMultimedia deliberately requires an existing MTA rather
        // than initializing COM ambiently. This worker owns its apartment.
        struct Apartment final {
            HRESULT status=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            ~Apartment() {if (SUCCEEDED(status)) CoUninitialize();}
        } apartment;
        if (FAILED(apartment.status)) return std::unexpected("Cannot initialize the audio worker apartment");
#endif
        if (request.cancelled && request.cancelled()) return std::unexpected("Sequence audio playback was cancelled");
        Hardware device([](HardwareEvent) {});
        AudioConfig config;config.sample_rate=audio.sample_rate;config.channels=audio.channels;
        config.frames_per_buffer=request.buffer_frames;config.queued_frames=request.queued_frames;
        auto endpoint=device.open_audio(DeviceKind::audio_output,request.device_id,config);
        if (!endpoint) return std::unexpected("Cannot open the sequence audio output device");
        std::size_t offset=request.first_frame*audio.channels;bool announced=false;
        while (offset<audio.samples.size()) {
            if (request.cancelled && request.cancelled()) return std::unexpected("Sequence audio playback was cancelled");
            const auto count=std::min(std::size_t(request.buffer_frames)*audio.channels,audio.samples.size()-offset);
            const auto written=device.audio_write(*endpoint,std::span<const float>(audio.samples).subspan(offset,count));
            if (!written) {
                if (written.error().code==ErrorCode::would_block) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));continue;
                }
                return std::unexpected("The sequence audio output device failed");
            }
            if (*written>count || *written%audio.channels) return std::unexpected("The audio device returned an invalid write count");
            if (!*written) {std::this_thread::sleep_for(std::chrono::milliseconds(2));continue;}
            offset+=*written;
            if (!announced) {
                if (!request.started()) return std::unexpected("Cannot synchronize sequence audio with the timeline");
                announced=true;
            }
        }
        // Backends do not yet expose a common consumed-frame clock. Allow the
        // bounded queue to drain before closing, while still honoring Stop.
        const auto drain=std::chrono::duration<double>(double(request.queued_frames)/audio.sample_rate);
        const auto until=std::chrono::steady_clock::now()+std::chrono::duration_cast<std::chrono::steady_clock::duration>(drain);
        while (std::chrono::steady_clock::now()<until) {
            if (request.cancelled && request.cancelled()) return std::unexpected("Sequence audio playback was cancelled");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        const auto closed=device.close(*endpoint);
        if (!closed) return std::unexpected("Cannot close the sequence audio output device");
        return {};
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot play sequence audio: ")+error.what());
    } catch (...) {return std::unexpected("Cannot play sequence audio");}
}
} // namespace congregation::native
