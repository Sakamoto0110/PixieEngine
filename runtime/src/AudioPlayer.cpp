#include "pixie/runtime/AudioPlayer.hpp"

#include "pixie/core/Log.hpp"
#include "pixie/runtime/World.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <string>
#include <utility>

namespace pixie {
namespace {

float Gain(float gain) {
    return std::isfinite(gain) ? std::clamp(gain, 0.0f, 1.0f) : 0.0f;
}

struct Clip {
    ma_sound sound{};
    bool ready = false;

    ~Clip() { if (ready) ma_sound_uninit(&sound); }
};

} // namespace

struct AudioPlayer::Impl {
    ma_engine engine{};
    bool ready = false;
    std::map<std::string, std::unique_ptr<Clip>, std::less<>> clips;

    explicit Impl(float volume) {
        auto config = ma_engine_config_init();
        ready = ma_engine_init(&config, &engine) == MA_SUCCESS;
        if (ready) {
            ma_engine_set_volume(&engine, volume);
            LogInfo("Audio playback device ready");
        } else {
            LogWarning("Audio playback device could not be opened");
        }
    }

    ~Impl() {
        clips.clear();
        if (ready) ma_engine_uninit(&engine);
    }

    Clip* Find(std::string_view file) {
        const auto found = clips.find(file);
        return found == clips.end() ? nullptr : found->second.get();
    }
};

AudioPlayer::AudioPlayer() = default;
AudioPlayer::~AudioPlayer() = default;

void AudioPlayer::SetFolder(std::filesystem::path folder) {
    Reset();
    folder_ = std::move(folder);
}

void AudioPlayer::Reset() { impl_.reset(); }

bool AudioPlayer::Preload(std::string_view file) {
    if (file.empty()) return false;
    if (impl_) {
        if (const auto* found = impl_->Find(file)) return found->ready;
        if (!impl_->ready) return false;
    }

    const std::filesystem::path relative{std::u8string(file.begin(), file.end())};
    if (relative.has_root_path() || std::ranges::any_of(relative, [](const auto& part) { return part == ".."; })) {
        return false;
    }
    if (!impl_) impl_ = std::make_unique<Impl>(volume_);
    if (!impl_->ready) return false;

    auto clip = std::make_unique<Clip>();
    const auto path = folder_ / relative;
    constexpr auto flags = MA_SOUND_FLAG_DECODE | MA_SOUND_FLAG_NO_SPATIALIZATION;
#ifdef _WIN32
    clip->ready = ma_sound_init_from_file_w(&impl_->engine, path.c_str(), flags, nullptr, nullptr, &clip->sound) == MA_SUCCESS;
#else
    clip->ready = ma_sound_init_from_file(&impl_->engine, path.c_str(), flags, nullptr, nullptr, &clip->sound) == MA_SUCCESS;
#endif
    const bool ready = clip->ready;
    impl_->clips.emplace(std::string(file), std::move(clip));
    if (!ready) LogWarning(std::format("Could not decode audio clip {}", file));
    return ready;
}

bool AudioPlayer::Play(std::string_view file, float gain) {
    if (!Preload(file)) return false;
    auto& sound = impl_->Find(file)->sound;
    ma_sound_stop(&sound);
    ma_sound_set_looping(&sound, MA_FALSE);
    ma_sound_set_volume(&sound, Gain(gain));
    return ma_sound_seek_to_pcm_frame(&sound, 0) == MA_SUCCESS && ma_sound_start(&sound) == MA_SUCCESS;
}

bool AudioPlayer::Loop(std::string_view file, float gain) {
    if (!Preload(file)) return false;
    auto& sound = impl_->Find(file)->sound;
    ma_sound_set_looping(&sound, MA_TRUE);
    ma_sound_set_volume(&sound, Gain(gain));
    return ma_sound_is_playing(&sound) || ma_sound_start(&sound) == MA_SUCCESS;
}

void AudioPlayer::SetVolume(float volume) {
    volume_ = Gain(volume);
    if (impl_ && impl_->ready) ma_engine_set_volume(&impl_->engine, volume_);
}

AudioPlayer* SceneAudio(World& world) {
    const auto* audio = world.Registry().ctx().find<AudioPlayer*>();
    return audio ? *audio : nullptr;
}

} // namespace pixie
