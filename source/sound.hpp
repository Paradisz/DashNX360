#pragma once
#include <switch.h>
#include <array>
#include <atomic>
#include <cstdio>
#include <vector>

enum class Cue { Move, Left, Right, Guide, Back, Select, Blade, BladeGuide, Startup, GamesOpen, GamesClose, Count };

class Sound {
public:
    Sound();
    ~Sound();
    Sound(const Sound&) = delete;
    Sound& operator=(const Sound&) = delete;

    void play(Cue cue);
    void stop(Cue cue);
    void drain();
private:
    struct Voice { Cue cue; size_t offset; };
    std::array<std::vector<s16>, static_cast<size_t>(Cue::Count)> clips;
    std::vector<Voice> voices;
    alignas(0x1000) std::array<std::array<s16, 2048>, 3> samples{};
    std::array<AudioOutBuffer, 3> buffers{};
    std::array<bool, 3> queued{};
    Mutex lock{};
    Thread worker{};
    std::atomic<bool> running{false};
    bool started = false;
    FILE* logFile = nullptr;
    void update();
    void log(const char* operation, Result result = 0);
};
