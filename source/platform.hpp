#pragma once
#include <switch.h>
#include <string>
#include <vector>

inline constexpr char DataDirectory[] = "sdmc:/switch/dashx360switch";

struct Entry {
    std::string name, author, path;
    u64 titleId = 0;
    std::vector<u32> icon;
    AccountUid user{};
};

struct ConsoleInfo {
    std::string hardware, firmware, atmosphere, nand, battery, storage, internal, temperature;
};

std::vector<Entry> scanHomebrew(const std::string& self);
std::vector<Entry> scanGames(std::string& status);
std::vector<Entry> scanProfiles(std::string& status);
ConsoleInfo readConsoleInfo();
std::string readBattery();
std::vector<std::string> readCfwSettings();

enum class SystemSetting { Brightness, Volume, WiFi };

std::string readSystemSetting(SystemSetting setting);
Result adjustSystemSetting(SystemSetting setting, int direction);
std::string readNetworkStatus();

// NIFM saved-profile wire layout, used with libnx versions that lack enumeration.
struct SavedWiFiProfile {
    Uuid uuid;
    char name[0x40];
    u8 profileType;
    u8 connection_type;
    u8 ssid_len;
    char ssid[0x20];
    u8 authentication;
    u8 encryption;
};
static_assert(sizeof(SavedWiFiProfile) == 0x75);

class WiFiNetworks {
public:
    ~WiFiNetworks();
    Result list(std::vector<SavedWiFiProfile>& networks);
    Result connect(Uuid id);
    Result current(NifmNetworkProfileData& profile);
    Result save(const NifmNetworkProfileData& profile, Uuid& id);
    void disconnectRequest();
    std::string requestStatus();

private:
    Result initialize();
    NifmRequest request{};
    bool initialized = false;
};
