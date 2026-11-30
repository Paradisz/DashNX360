#pragma once
#include <switch.h>
#include <memory>

struct HomebrewTarget;
class HomebrewCode;

class HomeMenu {
public:
    HomeMenu();
    ~HomeMenu();
    [[nodiscard]] static bool enabled();
    [[nodiscard]] bool active();
    [[nodiscard]] bool gameInForeground() const { return foreground || childOpen; }
    [[nodiscard]] bool hasRunningTitle() const { return titleId != 0 || childOpen; }
    bool update(bool& redraw);
    Result start(u64 title, const AccountUid& user, const HomebrewTarget* target = nullptr);
    Result startAppletHomebrew(const HomebrewTarget& target);
    Result resume();
    Result closeGame();

private:
    AppletApplication game{};
    std::unique_ptr<HomebrewCode> launchCode;
    AppletHolder child{};
    bool childOpen = false;
    u64 titleId = 0;
    bool foreground = false;
    bool closePending = false;
    u64 armedOverrideTitle = 0;
    bool overrideCleanupAttempted = false;
    Result clearLaunchOverride();
    void showHome();
};
