#pragma once

#include <switch.h>
#include <atomic>

#include <vector>

// HomemadeNX uLoader TargetInput, passed as applet data or UserChannel storage.
struct HomebrewTarget {
    u32 magic = 0x49444c55;
    char path[512]{};
    char arguments[2048]{};
    char caption[1024]{};
    bool once = true;
};
static_assert(sizeof(HomebrewTarget) == 3592);

bool makeHomebrewTarget(HomebrewTarget& target, const char* path);

// The only external code files exported to Atmosphère are the two loader files.
class HomebrewCode {
public:
    ~HomebrewCode();
    Result start(u64 programId, bool applet);
    void logStage(const char* phase, Result result) const;
    void flushTrace();
    [[nodiscard]] bool codeSessionClosed() const { return sessionClosed.load(); }
    HomebrewCode() = default;
    HomebrewCode(const HomebrewCode&) = delete;
    HomebrewCode& operator=(const HomebrewCode&) = delete;

private:
    void serve();
    void trace(const char* phase, Result result);
    struct TraceEntry {
        const char* phase;
        Result result;
    };
    TraceEntry traceEntries[48]{};
    std::atomic<size_t> traceCount{0};
    size_t traceWritten = 0;
    std::vector<u8> executable;
    std::vector<u8> metadata;
    Thread thread{};
    Handle session = INVALID_HANDLE;
    u64 program = 0;
    bool threadStarted = false;
    bool ldrInitialized = false;
    std::atomic<bool> stopped{false};
    std::atomic<bool> sessionClosed{false};
};
