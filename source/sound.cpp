#include "sound.hpp"
#include "platform.hpp"
#include <algorithm>
#include <sys/stat.h>

namespace {
constexpr const char* Names[] = {"move", "left", "right", "guide", "back", "select", "blade",
                                 "blade-guide", "startup", "games-open", "games-close"};
static_assert(std::size(Names) == static_cast<size_t>(Cue::Count));
}

void Sound::log(const char* operation, Result result) {
    if (logFile) {
        fprintf(logFile, "%s (0x%08x)\n", operation, static_cast<unsigned>(result));
        fflush(logFile);
    }
}

Sound::Sound() {
    mkdir(DataDirectory, 0755);
    logFile = fopen("sdmc:/switch/dashx360switch/audio.log", "w");
    mutexInit(&lock);
    Result result = audoutInitialize();
    log("audoutInitialize", result);
    if (R_FAILED(result)) return;
    started = true;
    if (audoutGetSampleRate() != 48000 || audoutGetChannelCount() != 2 ||
        audoutGetPcmFormat() != PcmFormat_Int16) {
        log("Unsupported output format");
        return;
    }
    for (size_t i = 0; i < clips.size(); ++i) {
        char path[80];
        snprintf(path, sizeof(path), "romfs:/audio/%s.pcm", Names[i]);
        FILE* file = fopen(path, "rb");
        if (file) {
            const long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
            if (size > 0 && size <= 2200000 && size % 4 == 0 && fseek(file, 0, SEEK_SET) == 0) {
                clips[i].resize(size / sizeof(s16));
                if (fread(clips[i].data(), 1, size, file) != size_t(size)) clips[i].clear();
            }
            fclose(file);
        }
        if (clips[i].empty()) log(path);
    }

    result = audoutStartAudioOut();
    log("audoutStartAudioOut", result);
    if (R_FAILED(result)) return;
    const Result volume = audoutSetAudioOutVolume(0.65f);
    if (R_FAILED(volume)) log("audoutSetAudioOutVolume", volume);
    for (size_t i = 0; i < buffers.size(); ++i) {
        buffers[i] = {nullptr, samples[i].data(), sizeof(samples[i]), sizeof(samples[i]), 0};
    }
    auto run = [](void* context) {
        auto& sound = *static_cast<Sound*>(context);
        while (sound.running) {
            sound.update();
            svcSleepThread(4000000);
        }
    };
    result = threadCreate(&worker, run, this, nullptr, 0x8000, 0x30, -2);
    log("audio threadCreate", result);
    if (R_FAILED(result)) return;
    running = true;
    result = threadStart(&worker);
    log("audio threadStart", result);
    if (R_FAILED(result)) {
        running = false;
        threadClose(&worker);
    }
}

Sound::~Sound() {
    if (running.exchange(false)) {
        threadWaitForExit(&worker);
        threadClose(&worker);
    }
    if (started) {
        const Result result = audoutStopAudioOut();
        if (R_FAILED(result)) log("audoutStopAudioOut", result);
        audoutExit();
    }
    if (logFile) fclose(logFile);
}

void Sound::play(Cue cue) {
    if (!running || clips[static_cast<size_t>(cue)].empty()) return;
    mutexLock(&lock);
    voices.push_back({cue, 0});
    mutexUnlock(&lock);
}

void Sound::stop(Cue cue) {
    mutexLock(&lock);
    std::erase_if(voices, [cue](const Voice& voice) { return voice.cue == cue; });
    mutexUnlock(&lock);
}

void Sound::drain() {
    for (int i = 0; running && i < 30; ++i) {
        mutexLock(&lock);
        const bool idle = voices.empty() && std::ranges::none_of(queued, [](bool busy) { return busy; });
        mutexUnlock(&lock);
        if (idle) break;
        svcSleepThread(5000000);
    }
}

void Sound::update() {
    mutexLock(&lock);
    if (voices.empty() && std::ranges::none_of(queued, [](bool busy) { return busy; })) {
        mutexUnlock(&lock);
        return;
    }
    for (size_t i = 0; i < buffers.size(); ++i) {
        AudioOutBuffer* released = nullptr;
        u32 count = 0;
        const auto result = audoutGetReleasedAudioOutBuffer(&released, &count);
        if (R_FAILED(result)) {
            log("audoutGetReleasedAudioOutBuffer", result);
            break;
        }
        if (!count) break;
        for (size_t n = 0; n < buffers.size(); ++n) {
            if (released == &buffers[n]) queued[n] = false;
        }
    }
    for (size_t i = 0; i < buffers.size() && !voices.empty(); ++i) {
        if (queued[i]) continue;
        std::array<int, 2048> mixed{};
        for (const auto& voice : voices) {
            const auto& clip = clips[static_cast<size_t>(voice.cue)];
            const auto length = std::min(mixed.size(), clip.size() - voice.offset);
            for (size_t n = 0; n < length; ++n) mixed[n] += clip[voice.offset + n];
        }
        for (size_t n = 0; n < mixed.size(); ++n) samples[i][n] = s16(std::clamp(mixed[n], -32768, 32767));
        const auto result = audoutAppendAudioOutBuffer(&buffers[i]);
        if (R_FAILED(result)) {
            log("audoutAppendAudioOutBuffer", result);
            break;
        }
        queued[i] = true;
        for (auto& voice : voices) voice.offset += mixed.size();
        std::erase_if(voices, [&](const Voice& voice) {
            return voice.offset >= clips[static_cast<size_t>(voice.cue)].size();
        });
    }
    mutexUnlock(&lock);
}
