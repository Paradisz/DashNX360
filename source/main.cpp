#include "dash.hpp"
#include "graphics.hpp"
#include "home_menu.hpp"
#include "homebrew_loader.hpp"
#include "platform.hpp"
#include "sound.hpp"
#include "startup.hpp"
#include "touch_input.hpp"
#include "theme_package.hpp"
#include "stb_image.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <fstream>
#include <optional>
#include <sstream>
#include <unistd.h>
#include <sys/stat.h>

namespace {
using namespace gfx;
constexpr auto White = rgb(0xffffff), Black = rgb(0x101010), Green = rgb(0x028d02);
constexpr auto Gray = rgb(0xdce2e3), Dark = rgb(0x353a3c);
constexpr auto State = "sdmc:/switch/dashx360switch/state.txt";
constexpr auto Temp = "sdmc:/switch/dashx360switch/state.tmp";
constexpr auto Backup = "sdmc:/switch/dashx360switch/state.bak";
constexpr std::string_view OverrideKey = "override_title=";
constexpr std::string_view UserKey = "selected_user=";
constexpr int visibleRows = 7;
constexpr int gameStride = 147;
constexpr int gamesPerPage = 6;
constexpr int gameLeft = 56, gameTop = 116, gameWidth = 141, gameHeight = 245;
constexpr int playerLeft = 108, playerStride = 252;
constexpr int listLeft = 148, listTop = 116, listColumn = 332, listStride = 43;
constexpr int metroTabs[] = {180, 274, 388, 512, 634, 776, 896, 994};
constexpr int guideEdges[] = {0, 48, 106, 596, 649, 694};

constexpr int scale(int units) { return units * 3 / 4; }

std::string titleIdText(u64 id) {
    char text[17];
    snprintf(text, sizeof(text), "%016llX", static_cast<unsigned long long>(id));
    return text;
}

u64 parseTitleId(std::string_view value) {
    if (value.size() != 16) return 0;
    u64 id = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), id, 16);
    return error == std::errc{} && end == value.data() + value.size() ? id : 0;
}

std::string key(const Entry& entry) {
    return entry.titleId ? std::to_string(entry.titleId) : entry.path;
}

std::string lowercase(std::string value) {
    for (char& character : value) character = char(std::tolower(static_cast<unsigned char>(character)));
    return value;
}

struct Row {
    std::string label, value;
    const Entry* entry = nullptr;
    Action action = Action::None;
    int theme = -1;
    size_t deviceIndex = 0;
};

struct Dashboard {
    std::vector<Entry> games, apps, profiles;
    std::vector<std::string> recent, pins;
    std::vector<Row> rows;
    std::string gameStatus, profileStatus, title, message, self;
    ConsoleInfo info;
    std::array<int, SectionCount> focus{};
    int metro = Home, row = 0, guidePage = 2, guideRow = 0;
    int playerScroll = 0;
    int slide = 0, guideSlide = 0, theme = 0;
    std::vector<ThemePackage> themePackages;
    std::string themePackage;
    Picture importedWallpaper;
    unsigned wallpaperIndex = 4;
    void selectTheme(int index);
    void refreshWallpaper();
    bool showStartupAnimation = false;
    bool guide = false, list = false, running = true;
    bool gameLibrary = false, gamesClosing = false, pinnedOnly = false;
    bool systemSubmenu = false;
    int gameTransition = 0, gameScroll = 0;
    u64 overrideTitleId = 0;
    bool choosingOverride = false;
    bool confirmCloseGame = false;
    AccountUid selectedUser{};
    HomeMenu home;
    std::optional<Entry> runningTitle;
    WiFiNetworks wifiNetworks;
    std::vector<SavedWiFiProfile> savedNetworks;
    std::vector<BtmAudioDevice> audioDevices;
    std::vector<bool> connectedAudio;
    bool audioServiceOpen = false;
    bool scanningAudio = false;
    u64 audioScanStarted = 0;

    ~Dashboard() { closeAudioSettings(); }
    void closeAudioSettings();
    void showAudioDevices();
    void editNetwork(Action action);
    void selectConnectionRow(const Row& item);

    const Entry* selectedProfile() const;
    void selectProfile(const Entry& profile);
    void setUser(AccountUid user, const std::string& notice);

    std::string overrideTitleName() const;
    void selectOverride(u64 id);
    void enterOverrideTitleId();
    bool canChainHomebrew();

    void showGames();
    void moveGame(int delta);
    bool animateGames();
    void renderGames() const;

    void restore();
    bool save(std::string* error = nullptr) const;
    void open(Action action);
    void launch(const Entry& entry);
    void launchHomebrew(const Entry& entry, bool titleMode);
    const Entry* homebrewChoice = nullptr;
    int homebrewMode = 0;
    void pin(const Entry& entry);
    void switchSection(int direction);
    void step(u64 direction);
    bool adjustSystemControl(u64 direction);
    void render() const;
    void renderMetro() const;
    void renderGuide() const;
    u64 tap(int x, int y);
    u64 swipe(int dx, int dy);
    void renderList() const;
    void renderPlayerPicker() const;

    std::vector<Row> guideActions() const {
        switch (guidePage) {
        case 0: return {{"My Games", {}, nullptr, Action::Games}, {"My Apps", {}, nullptr, Action::Apps},
                        {"My Pins", {}, nullptr, Action::Pins}, {"Search", {}, nullptr, Action::Search}};
        case 1: return {{"Sign In or Out", {}, nullptr, Action::Profiles}, {"Recent", {}, nullptr, Action::Recent}};
        case 3: return {{"My Video Apps", {}, nullptr, Action::Apps}, {"Music Player", {}, nullptr, Action::Apps}};
        case 4:
            if (HomeMenu::enabled()) {
                return {{"System Settings", {}, nullptr, Action::System}, {"Console Settings", {}, nullptr, Action::Settings},
                        {"Controllers", {}, nullptr, Action::Controllers}, {"Resume Game", {}, nullptr, Action::ResumeGame},
                        {"Close Game", {}, nullptr, Action::CloseGame}};
            }
            return {{"Console Settings", {}, nullptr, Action::Settings}, {"System Information", {}, nullptr, Action::SystemInfo},
                    {"Controllers", {}, nullptr, Action::Controllers}, {"Exit to Loader", {}, nullptr, Action::Exit}};
        default:
            std::vector<Row> items{{"Xbox Home", {}, nullptr, Action::XboxHome}, {"My Games", {}, nullptr, Action::Games},
                                   {"My Apps", {}, nullptr, Action::Apps}, {"Recent", {}, nullptr, Action::Recent},
                                   {"Console Settings", {}, nullptr, Action::Settings}};
            if (HomeMenu::enabled()) {
                if (runningTitle && home.hasRunningTitle()) items.push_back({runningTitle->name, {}, nullptr, Action::ResumeGame});
                items.push_back({"Close Game", {}, nullptr, Action::CloseGame});
            }
            return items;
        }
    }
};

void Dashboard::restore() {
    std::ifstream input(State);
    if (!input) input.open(Backup);
    std::string line;
    while (std::getline(input, line)) {
        if (line == "startup_animation=on") showStartupAnimation = true;
        if (line == "startup_animation=off") showStartupAnimation = false;
        if (line.starts_with(UserKey) && line.size() == UserKey.size() + 32) {
            const auto value = std::string_view(line).substr(UserKey.size());
            selectedUser = {{parseTitleId(value.substr(0, 16)), parseTitleId(value.substr(16))}};
        }
        if (line.starts_with(OverrideKey)) {
            overrideTitleId = parseTitleId(std::string_view(line).substr(OverrideKey.size()));
        }
        if (line.starts_with("theme_package=")) {
            const auto filename = line.substr(sizeof("theme_package=") - 1);
            const auto match = std::ranges::find(themePackages, filename, &ThemePackage::filename);
            if (match != themePackages.end()) themePackage = match->filename;
        }
        for (int i = 0; i < int(std::size(Themes)); ++i) {
            if (line == std::string("theme=") + Themes[i].name) theme = i;
        }
        if (line.size() <= 2 || line.size() >= FS_MAX_PATH + 2) continue;
        if (line.starts_with("r:") && recent.size() < 30) recent.push_back(line.substr(2));
        if (line.starts_with("p:") && pins.size() < 100) pins.push_back(line.substr(2));
    }
}

bool Dashboard::save(std::string* error) const {
    const auto fail = [&](const char* operation, int code) {
        if (error) *error = std::string(operation) + " (SD error " + std::to_string(code) + ").";
        return false;
    };
    if (mkdir(DataDirectory, 0755) != 0 && errno != EEXIST) return fail("Open settings folder", errno);

    std::ostringstream output;
    output << "startup_animation=" << (showStartupAnimation ? "on" : "off") << '\n';
    output << "theme=" << Themes[theme].name << '\n';
    if (!themePackage.empty()) output << "theme_package=" << themePackage << '\n';
    if (accountUidIsValid(&selectedUser)) {
        output << UserKey << titleIdText(selectedUser.uid[0]) << titleIdText(selectedUser.uid[1]) << '\n';
    }
    if (overrideTitleId) output << OverrideKey << titleIdText(overrideTitleId) << '\n';
    for (const auto& value : recent) output << "r:" << value << '\n';
    for (const auto& value : pins) output << "p:" << value << '\n';

    const auto settings = output.str();
    FILE* file = fopen(Temp, "wb");
    if (!file) return fail("Open temporary settings", errno);
    if (fwrite(settings.data(), 1, settings.size(), file) != settings.size() ||
        fflush(file) != 0 || fsync(fileno(file)) != 0) {
        const int code = errno;
        fclose(file);
        return fail("Write settings", code);
    }
    if (fclose(file) != 0) return fail("Close temporary settings", errno);

    // Horizon renames require an unused destination. Keep the previous state recoverable.
    struct stat current{};
    if (stat(State, &current) == 0) {
        if (!S_ISREG(current.st_mode)) return fail("Check existing settings", EINVAL);
        if (unlink(Backup) != 0 && errno != ENOENT) return fail("Rotate settings backup", errno);
        if (rename(State, Backup) != 0) return fail("Back up existing settings", errno);
    } else if (errno != ENOENT) {
        return fail("Check existing settings", errno);
    }
    if (rename(Temp, State) != 0) return fail("Replace settings", errno);
    return true;
}

const Entry* Dashboard::selectedProfile() const {
    if (!accountUidIsValid(&selectedUser)) return nullptr;
    const auto profile = std::ranges::find_if(profiles, [&](const Entry& entry) {
        return entry.user.uid[0] == selectedUser.uid[0] && entry.user.uid[1] == selectedUser.uid[1];
    });
    return profile == profiles.end() ? nullptr : &*profile;
}

void Dashboard::selectProfile(const Entry& profile) {
    if (HomeMenu::enabled() && home.active() && &profile != selectedProfile()) {
        message = "Close the running game before changing users.";
        return;
    }
    list = false;
    setUser(profile.user, {});
}

void Dashboard::setUser(AccountUid user, const std::string& notice) {
    selectedUser = user;
    std::string error;
    if (!save(&error)) {
        message = (notice.empty() ? "Player selected for this session." : notice + " (this session only).") + "\n" + error;
        return;
    }
    message = notice;
}

std::string Dashboard::overrideTitleName() const {
    if (!overrideTitleId) return "Not set";
    const auto game = std::ranges::find(games, overrideTitleId, &Entry::titleId);
    return game == games.end() ? "Game unavailable" : game->name;
}

void Dashboard::selectOverride(u64 id) {
    overrideTitleId = id;
    std::string error;
    if (!save(&error)) message = "Title Override is set for this session.\n" + error;
    gamesClosing = true;
}

void Dashboard::enterOverrideTitleId() {
    SwkbdConfig keyboard{};
    if (R_FAILED(swkbdCreate(&keyboard, 0))) {
        message = "Could not open the title ID keyboard.";
        return;
    }
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetGuideText(&keyboard, "Enter the 16-digit hexadecimal title ID.");
    swkbdConfigSetStringLenMin(&keyboard, 16);
    swkbdConfigSetStringLenMax(&keyboard, 16);
    if (overrideTitleId) swkbdConfigSetInitialText(&keyboard, titleIdText(overrideTitleId).c_str());
    char input[17]{};
    const Result result = swkbdShow(&keyboard, input, sizeof(input));
    swkbdClose(&keyboard);
    if (R_FAILED(result)) return;
    if (const u64 id = parseTitleId(input)) selectOverride(id);
    else message = "Enter a valid 16-digit hexadecimal title ID.";
}

bool Dashboard::canChainHomebrew() {
    const auto mode = appletGetAppletType();
    if (!overrideTitleId || (mode != AppletType_Application && mode != AppletType_SystemApplication)) {
        return true;
    }

    // hbloader chains NROs inside the process that Atmosphere already selected.
    u64 hostId = 0;
    if (R_SUCCEEDED(svcGetInfo(&hostId, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) &&
        hostId == overrideTitleId) {
        return true;
    }
    message = "Hold R on this game in HOME, then reopen DashX360.\n" +
              overrideTitleName() + "  /  " + titleIdText(overrideTitleId);
    return false;
}

void Dashboard::pin(const Entry& entry) {
    const auto value = key(entry);
    if (value.empty() || value.find_first_of("\n\r") != std::string::npos) return;
    if (!std::erase(pins, value) && pins.size() < 100) pins.insert(pins.begin(), value);
    save();
}

void Dashboard::launch(const Entry& entry) {
    if (accountUidIsValid(&entry.user)) {
        selectProfile(entry);
        return;
    }
    if (!entry.titleId && entry.path.empty()) {
        message = entry.name + " is a local profile.";
        return;
    }
    if (entry.titleId && HomeMenu::enabled()) {
        const auto* profile = selectedProfile();
        if (!profile) {
            open(Action::Profiles);
            message = "Select a user, then choose the game again.";
            return;
        }
        const bool hadRunningTitle = home.active();
        const Result result = home.start(entry.titleId, profile->user);
        if (!hadRunningTitle && home.hasRunningTitle()) runningTitle = entry;
        if (R_FAILED(result)) {
            if (R_MODULE(result) == Module_Libnx && R_DESCRIPTION(result) == LibnxError_AlreadyInitialized) {
                message = "Close the running game from the Guide first.";
            } else {
                char code[32];
                snprintf(code, sizeof(code), "%04u-%04u", 2000 + R_MODULE(result), R_DESCRIPTION(result));
                message = std::string("Could not start game (") + code + ").";
            }
            return;
        }
        const auto value = key(entry);
        std::erase(recent, value);
        recent.insert(recent.begin(), value);
        if (recent.size() > 30) recent.resize(30);
        save();
        return;
    }
    if (entry.titleId) {
        mkdir(DataDirectory, 0755);
        if (FILE* log = fopen("sdmc:/switch/dashx360switch/launch.log", "a")) {
            fprintf(log, "title=%016llX applet_type=%d handoff=manual-home\n",
                    static_cast<unsigned long long>(entry.titleId), int(appletGetAppletType()));
            fclose(log);
        }
        message = "Press HOME to launch this retail game.";
        return;
    }

    homebrewChoice = &entry;
    homebrewMode = 0;
}

void Dashboard::launchHomebrew(const Entry& entry, bool titleMode) {
    if (HomeMenu::enabled()) {
        homebrewChoice = nullptr;
        if (home.active()) {
            message = "Close the running game from the Guide first.";
            return;
        }
        HomebrewTarget target;
        if (!makeHomebrewTarget(target, entry.path.c_str())) {
            message = "This NRO path cannot be passed to the loader.";
            return;
        }
        Result result;
        if (titleMode) {
            if (!selectedProfile() || !overrideTitleId) {
                message = "Select a user and an installed Title Override host.";
                return;
            }
            result = home.start(overrideTitleId, selectedUser, &target);
        } else {
            result = home.startAppletHomebrew(target);
        }
        if (home.hasRunningTitle()) runningTitle = entry;
        if (R_FAILED(result)) {
            char code[32];
            snprintf(code, sizeof(code), "%04u-%04u", 2000 + R_MODULE(result), R_DESCRIPTION(result));
            message = std::string("Could not launch homebrew (") + code + ").";
        }
        return;
    }

    homebrewChoice = nullptr;
    const auto mode = appletGetAppletType();
    const bool currentlyTitleMode = mode == AppletType_Application || mode == AppletType_SystemApplication;
    if (titleMode != currentlyTitleMode) {
        message = titleMode ? "Open DashX360 from a game while holding R."
                            : "Open DashX360 from the Album Homebrew Menu.";
        return;
    }
    if (!envHasNextLoad() || entry.path.find('\"') != std::string::npos ||
        entry.path.size() > FS_MAX_PATH - 4) {
        message = "The current loader cannot start this NRO.";
        return;
    }
    if (!canChainHomebrew()) return;

    const auto arguments = "\"" + entry.path + "\"";
    const Result result = envSetNextLoad(entry.path.c_str(), arguments.c_str());
    if (R_FAILED(result)) {
        char code[32];
        snprintf(code, sizeof(code), "%04u-%04u", 2000 + R_MODULE(result), R_DESCRIPTION(result));
        message = std::string("Launch failed. System result ") + code;
        return;
    }
    const auto value = key(entry);
    if (value.find_first_of("\n\r") == std::string::npos) {
        std::erase(recent, value);
        recent.insert(recent.begin(), value);
        if (recent.size() > 30) recent.resize(30);
        save();
    }
    running = false;
}

bool keyboardText(const char* label, char* value, size_t capacity, bool password = false) {
    SwkbdConfig keyboard{};
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return false;
    if (password) swkbdConfigMakePresetPassword(&keyboard);
    else swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, label);
    swkbdConfigSetStringLenMax(&keyboard, capacity - 1);
    const Result result = swkbdShow(&keyboard, value, capacity);
    swkbdClose(&keyboard);
    return R_SUCCEEDED(result);
}

void Dashboard::editNetwork(Action action) {
    NifmNetworkProfileData profile{};
    if (action == Action::AddWiFi) {
        auto& wireless = profile.wireless_setting_data;
        if (!keyboardText("Wi-Fi network name", wireless.ssid, sizeof(wireless.ssid))) return;
        wireless.ssid_len = std::strlen(wireless.ssid);
        if (!wireless.ssid_len) return;
        char password[64]{};
        if (!keyboardText("WPA2 password (empty for an open network)", password, sizeof(password), true)) return;
        const size_t length = std::strlen(password);
        if (length && length < 8) {
            message = "A WPA2 password must have at least 8 characters.";
            return;
        }
        std::memcpy(wireless.passphrase, password, length);
        constexpr u32 open = 1, wpa2Psk = 6, noEncryption = 1, aes = 4;
        wireless.unk_x24 = length ? wpa2Psk : open;
        wireless.unk_x28 = length ? aes : noEncryption;
        profile.unk_x50 = BIT(0); // User profile
        profile.unk_x54 = NifmInternetConnectionType_WiFi;
        profile.unk_x58 = 1; // Auto-connect
        std::memcpy(profile.network_name, wireless.ssid, wireless.ssid_len);
        profile.ip_setting_data.ip_address_setting.is_automatic = 1;
        profile.ip_setting_data.dns_setting.is_automatic = 1;
    } else {
        if (R_FAILED(wifiNetworks.current(profile))) {
            message = "Connect to a Wi-Fi network first.";
            return;
        }
        auto& ip = profile.ip_setting_data.ip_address_setting;
        auto& dns = profile.ip_setting_data.dns_setting;
        if (action == Action::AutoIp) {
            ip.is_automatic = 1;
        } else if (action == Action::EditIp) {
            char address[16]{}, subnet[16]{}, gateway[16]{};
            if (!keyboardText("IPv4 address", address, sizeof(address)) ||
                !keyboardText("Subnet mask", subnet, sizeof(subnet)) ||
                !keyboardText("Default gateway", gateway, sizeof(gateway))) return;
            if (inet_pton(AF_INET, address, ip.current_addr.addr) != 1 ||
                inet_pton(AF_INET, subnet, ip.subnet_mask.addr) != 1 ||
                inet_pton(AF_INET, gateway, ip.gateway.addr) != 1) {
                message = "Enter a valid IPv4 address, subnet mask and gateway.";
                return;
            }
            ip.is_automatic = 0;
        } else if (action == Action::AutoDns) {
            dns.is_automatic = 1;
        } else {
            char primary[16]{}, secondary[16]{};
            if (!keyboardText("Primary DNS address", primary, sizeof(primary)) ||
                !keyboardText("Secondary DNS address (optional)", secondary, sizeof(secondary))) return;
            dns.secondary_dns_server = {};
            if (inet_pton(AF_INET, primary, dns.primary_dns_server.addr) != 1 ||
                (*secondary && inet_pton(AF_INET, secondary, dns.secondary_dns_server.addr) != 1)) {
                message = "Enter valid IPv4 DNS addresses.";
                return;
            }
            dns.is_automatic = 0;
        }
    }
    Uuid id{};
    const Result saved = wifiNetworks.save(profile, id);
    if (R_FAILED(saved)) message = "Could not save Wi-Fi settings.";
    else if (R_FAILED(wifiNetworks.connect(id))) message = "Network saved. Could not start the connection.";
    else open(Action::WiFi);
}

void Dashboard::closeAudioSettings() {
    if (!audioServiceOpen) return;
    if (scanningAudio) btmsysStopAudioDeviceDiscovery();
    btmsysExit();
    audioServiceOpen = scanningAudio = false;
}

void Dashboard::showAudioDevices() {
    if (!audioServiceOpen) audioServiceOpen = R_SUCCEEDED(btmsysInitialize());
    BtdrvAddress selectedAddress{};
    const bool selectedDevice = row < static_cast<int>(rows.size()) &&
                                rows[row].action == Action::ConnectAudio;
    if (selectedDevice) {
        selectedAddress = audioDevices[rows[row].deviceIndex].addr;
        row = 0;
    }
    rows.clear();
    audioDevices.clear();
    connectedAudio.clear();
    if (!audioServiceOpen || hosversionBefore(13, 0, 0)) {
        rows.push_back({"Bluetooth audio unavailable", "Requires system support"});
        row = 0;
        return;
    }
    rows.push_back({"Search for devices", scanningAudio ? "Searching…" : "Put your device in pairing mode",
                    nullptr, Action::ScanAudio});
    bool connecting = false;
    if (R_SUCCEEDED(btmsysIsConnectingAudioDevice(&connecting)) && connecting)
        rows.push_back({"Connection", "Connecting…"});
    const auto append = [&](auto read, s32 capacity, std::string_view status, bool connected) {
        std::array<BtmAudioDevice, 15> devices{};
        s32 count = 0;
        if (R_FAILED(read(devices.data(), capacity, &count))) return;
        for (s32 index = 0; index < std::clamp(count, 0, capacity); ++index) {
            const auto& device = devices[index];
            if (std::ranges::any_of(audioDevices, [&](const auto& known) {
                return std::memcmp(&known.addr, &device.addr, sizeof(device.addr)) == 0;
            })) continue;
            const std::string label(device.name, strnlen(device.name, sizeof(device.name)));
            rows.push_back({label.empty() ? "Bluetooth audio device" : label, std::string(status), nullptr,
                            Action::ConnectAudio, -1, audioDevices.size()});
            if (selectedDevice && std::memcmp(&selectedAddress, &device.addr, sizeof(device.addr)) == 0)
                row = static_cast<int>(rows.size()) - 1;
            audioDevices.push_back(device);
            connectedAudio.push_back(connected);
        }
    };
    append(btmsysGetConnectedAudioDevices, 8, "Connected · A to disconnect", true);
    append(btmsysGetPairedAudioDevices, 10, "Paired · A to connect", false);
    append(btmsysGetDiscoveredAudioDevice, 15, "Nearby · A to pair", false);
    row = std::min(row, static_cast<int>(rows.size()) - 1);
}

void Dashboard::selectConnectionRow(const Row& item) {
    if (item.action == Action::ConnectWiFi) {
        if (R_FAILED(wifiNetworks.connect(savedNetworks[item.deviceIndex].uuid)))
            message = "Could not start the Wi-Fi connection.";
        else open(Action::WiFi);
    } else if (item.action == Action::ConnectAudio) {
        const auto address = audioDevices[item.deviceIndex].addr;
        if (scanningAudio && R_SUCCEEDED(btmsysStopAudioDeviceDiscovery())) scanningAudio = false;
        const Result result = connectedAudio[item.deviceIndex] ? btmsysDisconnectAudioDevice(address)
                                                               : btmsysConnectAudioDevice(address);
        if (R_FAILED(result)) message = "Could not change the Bluetooth audio connection.";
        showAudioDevices();
    }
}

void Dashboard::open(Action action) {
    if (action == Action::XboxHome) {
        guide = list = gameLibrary = gamesClosing = choosingOverride = false;
        metro = Home;
        closeAudioSettings();
        return;
    }
    if (action == Action::Tray) {
        if (runningTitle && home.active()) {
            open(Action::ResumeGame);
            return;
        }
        action = Action::Games;
    }
    if (action == Action::None) {
        message = "This dashboard tile has no matching Switch service.";
        return;
    }
    if (action == Action::StartupAnimation) {
        showStartupAnimation = !showStartupAnimation;
        std::string error;
        if (!save(&error)) {
            showStartupAnimation = !showStartupAnimation;
            message = error;
        } else {
            rows[row].value = showStartupAnimation ? "On" : "Off";
        }
        return;
    }
    if (action == Action::AddUser) {
        Result result = accountInitialize(AccountServiceType_System);
        if (R_SUCCEEDED(result)) {
            result = pselShowUserCreator();
            accountExit();
        }
        profileStatus.clear();
        profiles = scanProfiles(profileStatus);
        open(Action::Profiles);
        if (R_FAILED(result)) {
            char code[32];
            snprintf(code, sizeof(code), "%04u-%04u", 2000 + R_MODULE(result), R_DESCRIPTION(result));
            message = std::string("Add User did not complete (") + code + ").";
        }
        return;
    }
    if (action == Action::SkipSignIn) {
        list = guide = false;
        return;
    }
    if (action == Action::SignOut) {
        if (HomeMenu::enabled() && home.active()) {
            message = "Close the running game before signing out.";
            return;
        }
        setUser({}, "Signed out");
        open(Action::Profiles);
        return;
    }
    if (action == Action::ResumeGame) {
        if (R_FAILED(home.resume())) message = "No game to resume.";
        else guide = false;
        return;
    }
    if (action == Action::CloseGame) {
        if (!home.active()) message = "No running game.";
        else {
            confirmCloseGame = true;
            message = "Close the running game? Save your progress first.";
        }
        return;
    }
    if (action == Action::Exit) {
        if (HomeMenu::enabled()) message = "Short-press POWER to put the console to sleep.";
        else running = false;
        return;
    }
    if (action != Action::BluetoothAudio && action != Action::ScanAudio) closeAudioSettings();
    if (action == Action::AddWiFi || action == Action::EditDns || action == Action::AutoDns ||
        action == Action::EditIp || action == Action::AutoIp) {
        editNetwork(action);
        return;
    }
    if (action == Action::ScanAudio) {
        if (!scanningAudio) {
            if (R_FAILED(btmsysStartAudioDeviceDiscovery())) message = "Could not start Bluetooth discovery.";
            else {
                scanningAudio = true;
                audioScanStarted = armGetSystemTick();
            }
        }
        showAudioDevices();
        return;
    }
    if (action == Action::Controllers) {
        HidLaControllerSupportArg config{};
        hidLaCreateControllerSupportArg(&config);
        config.hdr.player_count_min = 1;
        if (!HomeMenu::enabled()) config.hdr.player_count_max = 1;
        const Result result = HomeMenu::enabled()
            ? hidLaShowControllerSupportForSystem(nullptr, &config, false)
            : hidLaShowControllerSupport(nullptr, &config);
        if (R_FAILED(result)) {
            message = "Controller setup is available from the Switch HOME Menu.";
        }
        return;
    }
    if (action == Action::ToggleWiFi) {
        wifiNetworks.disconnectRequest();
        if (R_FAILED(adjustSystemSetting(SystemSetting::WiFi, 1))) {
            message = "Could not change Wi-Fi.";
        } else {
            open(Action::WiFi);
        }
        return;
    }
    std::string query;
    if (action == Action::Search) {
        SwkbdConfig keyboard{};
        if (R_FAILED(swkbdCreate(&keyboard, 0))) {
            message = "The system keyboard is unavailable.";
            return;
        }
        swkbdConfigMakePresetDefault(&keyboard);
        swkbdConfigSetHeaderText(&keyboard, "Search games and apps");
        swkbdConfigSetOkButtonText(&keyboard, "Search");
        char input[256]{};
        Result result = swkbdShow(&keyboard, input, sizeof(input));
        swkbdClose(&keyboard);
        if (R_FAILED(result)) return;
        query = lowercase(input);
    }

    systemSubmenu = list && !guide && title == "System" &&
                    (action == Action::WiFi || action == Action::SystemInfo);
    guide = false;
    list = true;
    rows.clear();
    row = 0;
    gameLibrary = gamesClosing = false;
    choosingOverride = false;
    gameTransition = 0;
    const auto add = [&](const Entry& entry) { rows.push_back({entry.name, entry.author, &entry}); };
    const auto append = [&](const std::vector<Entry>& entries) {
        for (const auto& entry : entries) add(entry);
    };
    const auto emptyRow = [&](const std::string& status) {
        if (rows.empty()) rows.push_back({status, {}});
    };
    switch (action) {
    case Action::Games:
    case Action::OverrideHost:
        choosingOverride = action == Action::OverrideHost;
        if (choosingOverride && games.empty()) {
            gameStatus.clear();
            games = scanGames(gameStatus);
        }
        title = choosingOverride ? "Title Override" : "My Games";
        gameLibrary = true;
        pinnedOnly = false;
        gameTransition = 240;
        gameScroll = 0;
        showGames();
        if (choosingOverride && overrideTitleId) {
            const auto selected = std::ranges::find(games, overrideTitleId, &Entry::titleId);
            if (selected != games.end()) {
                row = static_cast<int>(selected - games.begin());
                gameScroll = std::clamp(row - gamesPerPage / 2, 0,
                                        std::max(0, int(rows.size()) - gamesPerPage)) * gameStride;
            }
        }
        break;
    case Action::Apps:
        title = "My Apps";
        append(apps);
        emptyRow("No NROs found under /switch");
        break;
    case Action::Profiles:
        title = "sign in or out";
        {
            const auto* current = selectedProfile();
            for (const auto& profile : profiles) {
                const bool selected = &profile == current;
                rows.push_back({profile.name, selected ? "Signed In" : "", &profile});
                if (selected) row = int(rows.size()) - 1;
            }
        }
        emptyRow(profileStatus.empty() ? "No local profiles available" : profileStatus);
        if (HomeMenu::enabled()) {
            rows.push_back({"Create Profile", "Create a Switch user", nullptr, Action::AddUser});
            if (selectedProfile()) rows.push_back({"Sign Out", {}, nullptr, Action::SignOut});
            else rows.push_back({"Skip Sign-In", {}, nullptr, Action::SkipSignIn});
        }
        playerScroll = row * playerStride;
        break;
    case Action::Recent:
    case Action::Pins:
        title = action == Action::Recent ? "Recent" : "My Pins";
        for (const auto& value : action == Action::Recent ? recent : pins) {
            auto game = std::ranges::find(games, value, key);
            auto app = std::ranges::find(apps, value, key);
            if (game != games.end()) add(*game);
            else if (app != apps.end()) add(*app);
        }
        emptyRow(action == Action::Recent ? "No recent launches" : "Press X on a game or app to pin it");
        break;
    case Action::Search:
        title = "Search results";
        for (const auto& entry : games) if (lowercase(entry.name).find(query) != std::string::npos) add(entry);
        for (const auto& entry : apps) if (lowercase(entry.name).find(query) != std::string::npos) add(entry);
        emptyRow("No matching games or apps");
        break;
    case Action::System:
        title = "System";
        rows = {{"Brightness", readSystemSetting(SystemSetting::Brightness), nullptr, Action::Brightness},
                {"Volume", readSystemSetting(SystemSetting::Volume), nullptr, Action::Volume},
                {"Wi-Fi Settings", readSystemSetting(SystemSetting::WiFi), nullptr, Action::WiFi},
                {"Wireless Controllers", {}, nullptr, Action::WirelessControllers},
                {"Bluetooth Audio", {}, nullptr, Action::BluetoothAudio},
                {"System Information", {}, nullptr, Action::SystemInfo}};
        break;
    case Action::WiFi:
        title = "Wi-Fi Settings";
        rows = {{"Wi-Fi", readSystemSetting(SystemSetting::WiFi), nullptr, Action::ToggleWiFi},
                {"Connection", readNetworkStatus()},
                {"Saved Networks", {}, nullptr, Action::SavedWiFi},
                {"Add Network Manually", "Open or WPA2", nullptr, Action::AddWiFi},
                {"Current Network Settings", {}, nullptr, Action::NetworkSettings}};
        break;
    case Action::SavedWiFi:
        title = "Saved Networks";
        if (R_FAILED(wifiNetworks.list(savedNetworks))) {
            rows.push_back({"Could not read saved networks", {}});
            break;
        }
        for (size_t index = 0; index < savedNetworks.size(); ++index) {
            const auto& network = savedNetworks[index];
            const std::string ssid(network.ssid, std::min<size_t>(network.ssid_len, sizeof(network.ssid)));
            rows.push_back({ssid, "Connect", nullptr, Action::ConnectWiFi, -1, index});
        }
        emptyRow("No saved Wi-Fi networks");
        break;
    case Action::NetworkSettings: {
        title = "Current Network Settings";
        NifmNetworkProfileData profile{};
        if (R_FAILED(wifiNetworks.current(profile))) {
            rows.push_back({"Connect to a Wi-Fi network first", {}});
            break;
        }
        const auto& dns = profile.ip_setting_data.dns_setting;
        const auto& ip = profile.ip_setting_data.ip_address_setting;
        char primary[16]{}, address[16]{};
        inet_ntop(AF_INET, dns.primary_dns_server.addr, primary, sizeof(primary));
        inet_ntop(AF_INET, ip.current_addr.addr, address, sizeof(address));
        rows = {{"Network", readNetworkStatus()},
                {"DNS", dns.is_automatic ? "Automatic" : primary},
                {"Set DNS Addresses", {}, nullptr, Action::EditDns},
                {"Use Automatic DNS", {}, nullptr, Action::AutoDns},
                {"IP Address", ip.is_automatic ? "Automatic" : address},
                {"Set Static IPv4", {}, nullptr, Action::EditIp},
                {"Use Automatic IP", {}, nullptr, Action::AutoIp}};
        break;
    }
    case Action::WirelessControllers:
        title = "Wireless Controllers";
        rows = {{"Pair or Change Grip/Order", {}, nullptr, Action::Controllers}};
        break;
    case Action::BluetoothAudio:
        title = "Bluetooth Audio";
        showAudioDevices();
        break;
    case Action::SystemInfo:
        title = "System Information";
        info = readConsoleInfo();
        rows = {{"Hardware", info.hardware}, {"Firmware", info.firmware}, {"Atmosphere", info.atmosphere},
                {"Active NAND", info.nand}, {"Battery", info.battery}, {"microSD", info.storage},
                {"Internal Storage", info.internal}, {"SoC Temperature", info.temperature}};
        break;
    case Action::Themes:
        title = "Themes";
        themePackages = scanThemePackages();
        for (int i = 0; i < int(std::size(Themes)); ++i) {
            rows.push_back({Themes[i].name, themePackage.empty() && i == theme ? "Applied" : "", nullptr, Action::None, i});
        }
        row = theme;
        for (const auto& package : themePackages) {
            const int index = static_cast<int>(rows.size());
            const bool selected = package.filename == themePackage;
            rows.push_back({package.name, selected ? "Applied" : "Xbox 360 theme", nullptr, Action::None, index});
            if (selected) row = index;
        }
        break;
    case Action::Settings:
        title = "Console Settings";
        rows = {{"Startup Animation", showStartupAnimation ? "On" : "Off", nullptr, Action::StartupAnimation},
                {"Title Override", overrideTitleId ? overrideTitleName() + " / " + titleIdText(overrideTitleId)
                                                    : "Not set", nullptr, Action::OverrideHost},
                {"Controllers", "Open the system controller applet", nullptr, Action::Controllers},
                {"Themes", themePackage.empty() ? Themes[theme].name : "Xbox 360 theme", nullptr, Action::Themes},
                {"System Information", {}, nullptr, Action::SystemInfo}};
        for (auto& setting : readCfwSettings()) rows.push_back({std::move(setting), {}});
        break;
    default: break;
    }
}

void Dashboard::switchSection(int direction) {
    if (guide) {
        const int page = std::clamp(guidePage + direction, 0, 4);
        if (page == guidePage) return;
        guidePage = page;
        guideRow = 0;
        guideSlide = 30 * direction;
        return;
    }
    if (list) return;
    metro = (metro + direction + SectionCount) % SectionCount;
    slide = direction * 76;
}

bool Dashboard::adjustSystemControl(u64 direction) {
    if (!list || guide || gameLibrary || rows.empty()) return false;
    const auto action = rows[row].action;
    if (action != Action::Brightness && action != Action::Volume) return false;
    const auto setting = action == Action::Brightness ? SystemSetting::Brightness : SystemSetting::Volume;
    const int change = direction & HidNpadButton_AnyLeft ? -1 : 1;
    if (R_FAILED(adjustSystemSetting(setting, change))) {
        message = action == Action::Brightness ? "Could not change screen brightness." : "Could not change output volume.";
    }
    const auto updated = readSystemSetting(setting);
    const bool changed = rows[row].value != updated;
    rows[row].value = updated;
    return changed;
}

void Dashboard::step(u64 direction) {
    const bool up = direction & HidNpadButton_AnyUp;
    const bool down = direction & HidNpadButton_AnyDown;
    const bool left = direction & HidNpadButton_AnyLeft;
    const bool right = direction & HidNpadButton_AnyRight;
    if (gameLibrary && !guide) {
        if (left || right) moveGame(left ? -1 : 1);
        return;
    }
    if (list && !guide && title == "sign in or out") {
        if (left || right) row = std::clamp(row + (left ? -1 : 1), 0, int(rows.size()) - 1);
        return;
    }
    if (guide || list) {
        if (!list && (left || right)) switchSection(left ? -1 : 1);
        if (!up && !down) return;
        if (!guide && list && rows.empty()) return;
        const int delta = up ? -1 : 1;
        if (guide) guideRow = std::clamp(guideRow + delta, 0, int(guideActions().size()) - 1);
        else row = std::clamp(row + delta, 0, int(rows.size()) - 1);
        return;
    }

    const auto panels = MetroPages[metro];
    const auto& current = panels[focus[metro]];
    int next = -1, nearest = 100000000;
    for (int i = 0; i < int(panels.size()); ++i) {
        const auto& candidate = panels[i];
        const int dx = (2 * candidate.x + candidate.width) - (2 * current.x + current.width);
        const int dy = (2 * candidate.y + candidate.height) - (2 * current.y + current.height);
        const int forward = up ? -dy : down ? dy : left ? -dx : dx;
        const int cross = (up || down) ? dx : dy;
        if (forward <= 0) continue;
        const bool horizontal = left || right;
        const int a = horizontal ? current.y : current.x;
        const int b = horizontal ? candidate.y : candidate.x;
        const int aSize = horizontal ? current.height : current.width;
        const int bSize = horizontal ? candidate.height : candidate.width;
        const bool overlap = a < b + bSize && b < a + aSize;
        const int score = forward + std::abs(cross) * 2 + (overlap ? 0 : 5000);
        if (score < nearest) {
            next = i;
            nearest = score;
        }
    }
    if (next >= 0) focus[metro] = next;
    else if (left || right) switchSection(left ? -1 : 1);
}

void gradient(int x, int y, int width, int height, unsigned top, unsigned bottom) {
    for (int i = 0; i < height; ++i) {
        const auto channel = [&](unsigned shift) {
            const int a = (top >> shift) & 255;
            const int b = (bottom >> shift) & 255;
            return unsigned(a + (b - a) * i / height) << shift;
        };
        rect(x, y + i, width, 1, rgb(channel(16) | channel(8) | channel(0)));
    }
}

void Dashboard::refreshWallpaper() {
    if (themePackage.empty()) return;
    const unsigned index = metro == Games ? 1 : metro == Apps ? 2 : metro == Settings ? 3 : 0;
    if (wallpaperIndex == index) return;
    wallpaperIndex = index;
    importedWallpaper = {};
    auto bytes = readThemeWallpaper(themePackage, index);
    if (bytes.empty()) return;
    int width = 0, height = 0, channels = 0;
    if (!stbi_info_from_memory(bytes.data(), bytes.size(), &width, &height, &channels) ||
        width <= 0 || height <= 0 || width > 2048 || height > 2048 ||
        width * height > 1920 * 1080) return;
    auto* pixels = stbi_load_from_memory(bytes.data(), bytes.size(), &width, &height, &channels, 4);
    if (!pixels) return;
    importedWallpaper.width = width;
    importedWallpaper.height = height;
    importedWallpaper.pixels.resize(size_t(width) * height);
    std::memcpy(importedWallpaper.pixels.data(), pixels, importedWallpaper.pixels.size() * sizeof(Color));
    stbi_image_free(pixels);
}

void Dashboard::selectTheme(int index) {
    const int previousTheme = theme;
    const auto previousPackage = themePackage;
    if (index < int(std::size(Themes))) {
        theme = index;
        themePackage.clear();
    } else {
        themePackage = themePackages[index - std::size(Themes)].filename;
    }
    wallpaperIndex = 4;
    importedWallpaper = {};
    refreshWallpaper();
    if (!themePackage.empty() && importedWallpaper.pixels.empty()) {
        message = "Could not read the Xbox 360 theme wallpaper.";
    } else if (save(&message)) {
        list = false;
        return;
    }
    theme = previousTheme;
    themePackage = previousPackage;
    wallpaperIndex = 4;
    importedWallpaper = {};
}

void Dashboard::renderMetro() const {
    constexpr int middle = Height * 42 / 100;
    gradient(0, 0, Width, middle, 0x3c4143, 0x666b6d);
    gradient(0, middle, Width, Height - middle, 0x666b6d, 0xc7c9c8);
    if (!themePackage.empty() && !importedWallpaper.pixels.empty()) {
        picture(0, 0, Width, Height, importedWallpaper);
        shade(0, 0, Width, Height, Black, 51);
    } else if (metro == Bing) {
        picture(0, 0, Width, Height, loadPicture("bing.jpg"));
        shade(0, 0, Width, Height, Black, 24);
    } else if (theme != 0) {
        const char* page = metro == Games ? "games" : metro == Apps ? "apps" :
                           metro == Settings ? "settings" : "home";
        const auto file = std::string("themes/") + Themes[theme].directory + "/" + page + ".jpg";
        picture(0, 0, Width, Height, loadPicture(file.c_str()));
        shade(0, 0, Width, Height, Black, 51);
    }
    for (int i = 0; i < SectionCount; ++i) {
        text(scale(metroTabs[i]), 105, i == metro ? 25 : 22, Sections[i], i == metro ? White : rgb(0xc9d1c9));
    }
    if (const auto* user = selectedProfile()) {
        text(730, 47, 17, user->name, White, 145);
        if (!user->icon.empty()) icon(886, 23, user->icon, 35);
    }
    if (metro == Social) {
        picture(scale(443) + slide, scale(264), scale(300), scale(256),
                loadPicture("social/transparent_avatars.png"), false);
        picture(scale(759) + slide, scale(255), scale(230), scale(168),
                loadPicture("social/join_the_fun_text.png"), false);
    }
    const auto panels = MetroPages[metro];
    for (int index = 0; index < int(panels.size()); ++index) {
        const auto& panel = panels[index];
        const int x = scale(panel.x) + slide;
        const int y = scale(panel.y);
        const int width = scale(panel.width);
        const int height = scale(panel.height);
        rect(x, y, width, height, rgb(panel.background));
        const int labelSize = std::max(12, scale(panel.fontSize));
        const auto* openTitle = panel.action == Action::Tray && runningTitle && home.hasRunningTitle()
            ? &*runningTitle : nullptr;
        const std::string_view label = openTitle ? std::string_view(openTitle->name) : std::string_view(panel.label);
        const auto lineBreak = label.find('\n');
        const bool overrideTile = panel.action == Action::OverrideHost;
        const bool twoLines = lineBreak != std::string_view::npos || panel.subtitle;
        const int bottom = y + height - 8;
        const int firstBaseline = bottom - (overrideTile ? 32 : twoLines ? labelSize : 0);
        if (openTitle && !openTitle->icon.empty()) {
            icon(x + (width - 64) / 2, y + (height - 64) / 2 - 8, openTitle->icon);
        } else if (panel.artwork) {
            const auto& art = loadPicture(panel.artwork);
            if (panel.isIcon) {
                const int box = scale(panel.iconSize);
                const int iconX = metro == Bing ? x + width - box - 22 : x + (width - box) / 2;
                const int iconY = metro == Bing ? y + (height - box) / 2 :
                                  y + std::max(6, (firstBaseline - labelSize - y - box) / 2);
                picture(iconX, iconY, box, box, art, false);
            } else {
                picture(x, y, width, height, art);
                const int barHeight = (twoLines ? 2 : 1) * labelSize + 11;
                const bool darkText = panel.labelColor != 0xffffff;
                shade(x, y + height - barHeight, width, barHeight, darkText ? White : Black, 178);
            }
        }
        if (metro == Bing) {
            text(x + 15, y - 14, 16, "Search Xbox for games, movies, music and apps", White, width);
            text(x + 19, y + height / 2 + 7, labelSize, label, White, width - scale(panel.iconSize) - 54);
        } else {
            text(x + 8, firstBaseline, labelSize, label.substr(0, lineBreak),
                 rgb(panel.labelColor), width - 16);
            if (overrideTile) {
                text(x + 8, overrideTitleId ? bottom - 15 : bottom, 15, overrideTitleName(), White, width - 16);
                if (overrideTitleId) {
                    text(x + 8, bottom, 15, titleIdText(overrideTitleId), White, width - 16);
                }
            } else if (twoLines) {
                const auto second = panel.subtitle ? std::string_view(panel.subtitle) : label.substr(lineBreak + 1);
                text(x + 8, bottom, panel.subtitle ? 13 : labelSize, second,
                     rgb(panel.labelColor), width - 16);
            }
        }
        if (index == focus[metro]) outline(x - 2, y - 2, width + 4, height + 4, White, 3);
    }
    picture(86, 504, 17, 17, loadPicture("icons/button-a.png"), false);
    text(109, 519, 16, "Select", White);
    picture(166, 504, 17, 17, loadPicture("icons/button-x.png"), false);
    text(189, 519, 16, "Guide     L / R  Category", White);
}

void Dashboard::showGames() {
    rows.clear();
    row = gameScroll = 0;
    for (const auto& game : games) {
        if (!pinnedOnly || std::ranges::find(pins, key(game)) != pins.end()) {
            rows.push_back({game.name, game.author, &game});
        }
    }
}

void Dashboard::moveGame(int delta) {
    if (gamesClosing || rows.empty()) return;
    row = std::clamp(row + delta, 0, int(rows.size()) - 1);
}

bool Dashboard::animateGames() {
    if (!gameLibrary) return false;
    const int maxScroll = std::max(0, int(rows.size()) - gamesPerPage) * gameStride;
    const int target = std::clamp((row - gamesPerPage / 2) * gameStride, 0, maxScroll);
    const int distance = target - gameScroll;
    if (distance) gameScroll += std::abs(distance) < 4 ? distance : distance / 4;
    if (gamesClosing) {
        gameTransition += (Width + 80 - gameTransition) / 5 + 12;
        if (gameTransition >= Width) {
            list = gameLibrary = gamesClosing = false;
            choosingOverride = false;
            gameTransition = 0;
        }
        return true;
    }
    const bool animating = gameTransition != 0 || distance != 0;
    gameTransition = gameTransition * 3 / 4;
    return animating;
}

void Dashboard::renderGames() const {
    const int shift = gameTransition;
    gradient(0, 0, Width, Height, 0x33393a, 0xa5acab);
    text(60 - shift / 2, 53, 17, "show me", White);
    text(60 - shift / 2, 75, 18, pinnedOnly ? "pinned games" : "all games", White);
    text(213 - shift / 2, 53, 17, "sort", White);
    text(213 - shift / 2, 75, 18, "titles", White);
    text(752 + shift, 66, 28, title, White);
    const std::string count = std::to_string(rows.size()) + (rows.size() == 1 ? " title" : " titles");
    text(752 + shift, 87, 18, count, White);
    if (rows.empty()) {
        const auto status = pinnedOnly ? "No pinned games" :
                            gameStatus.empty() ? "No games available" : gameStatus.c_str();
        text(56 + shift, 152, 21, status, White, 825);
    } else {
        text(752 + shift, 108, 16, rows[row].label, White, 186);
    }
    for (int index = std::max(0, (gameScroll - shift) / gameStride - 1);
         index < int(rows.size()); ++index) {
        const int x = gameLeft + index * gameStride - gameScroll + shift;
        if (x >= Width) break;
        if (x + gameWidth <= 0) continue;
        constexpr int y = gameTop, width = gameWidth, height = gameHeight;
        const auto& item = rows[index];
        rect(x, y, width, height, rgb(0xf4f4f4));
        gradient(x + 4, y + 4, 132, 179, 0x354441, 0x53695a);
        if (!item.entry->icon.empty()) {
            icon(x + (width - 64) / 2, y + 58, item.entry->icon);
        } else {
            picture(x + 37, y + 60, 67, 67, loadPicture("icons/my-games.png"), false);
        }
        text(x + 10, y + 207, 17, item.label, rgb(0x555555), width - 20);
        text(x + 10, y + 231, 14, choosingOverride ? titleIdText(item.entry->titleId) : item.value,
             rgb(0x777777), width - 20);
        if (index == row) outline(x - 2, y - 2, width + 4, height + 4, White, 3);
    }
    picture(56 - shift / 2, 495, 17, 17, loadPicture("icons/button-a.png"), false);
    text(78 - shift / 2, 509, 16, choosingOverride ? "Use game" : "Select", White);
    text(158 - shift / 2, 509, 16, choosingOverride ?
         "B  Back     X  Clear     Y  Enter Title ID" :
         "B  Back     X  Pin / Unpin     Y  Filter", White);
}

const char* menuIcon(Action action);

void Dashboard::renderPlayerPicker() const {
    gradient(0, 0, Width, 282, 0x0d0e0f, 0x414447);
    gradient(0, 282, Width, 110, 0x414447, 0x89898b);
    gradient(0, 392, Width, Height - 392, 0x89898b, 0x202124);
    text(702, 105, 32, "sign in or out", White, 225);
    text(744, 130, 17, "Choose your profile", White, 183);

    constexpr int anchor = playerLeft, stride = playerStride;
    for (int index = 0; index < int(rows.size()); ++index) {
        const int x = anchor + index * stride - playerScroll;
        if (x + stride <= 0 || x >= Width) continue;
        const auto& item = rows[index];
        const bool focused = index == row;
        if (item.action == Action::SkipSignIn || item.action == Action::SignOut) {
            const int tile = x + 50;
            rect(tile, 234, 116, 116, focused ? rgb(0x609e17) : Green);
            if (focused) outline(tile, 234, 116, 116, White, 2);
            picture(tile + 32, 254, 52, 52, loadPicture("social/sign_in_or_out.png"), false);
            text(tile + 8, 340, 17, item.label, White, 103);
            continue;
        }
        const int height = focused ? 189 : 170;
        if (item.entry || item.action == Action::AddUser) {
            picture(x, 389 - height, 73, height, loadPicture("social/signin-avatar.png"), false);
        }
        if (item.entry && !item.entry->icon.empty()) icon(x + 80, 235, item.entry->icon, 24);
        if (item.action == Action::AddUser)
            picture(x + 80, 232, 26, 26, loadPicture("social/friends.png"), false);
        text(x + 80, 283, item.entry ? 19 : 23, item.label, focused ? White : Gray, 164);
        text(x + 80, 332, 15, item.value, White, 164);
    }
    picture(106, 477, 18, 18, loadPicture("icons/button-a.png"), false);
    text(130, 492, 17, "Select", White);
    rect(182, 478, 17, 17, rgb(0xa63535));
    text(186, 491, 13, "B", White);
    text(205, 492, 17, "Back", White);
}

void Dashboard::renderList() const {
    shade(0, 0, Width, Height, Black, 155);
    constexpr int left = listLeft, top = listTop, column = listColumn, height = 304, stride = listStride;
    constexpr auto rowBackground = rgb(0xf3f5f5);
    text(left, 93, 28, title, White, column * 2);
    rect(left, top, column, height, rowBackground);
    shade(left + column, top, column, height, rgb(0x5f6668), 232);

    const int first = (row / visibleRows) * visibleRows;
    const int end = std::min(first + visibleRows, static_cast<int>(rows.size()));
    for (int index = first; index < end; ++index) {
        const auto& item = rows[index];
        const int y = top + (index - first) * stride;
        const bool selected = index == row;
        if (selected) {
            rect(left, y, column, stride, Green);
            outline(left, y, column, stride, White, 2);
        } else {
            rect(left, y + stride - 1, column, 1, rgb(0xd0d4d4));
        }
        text(left + 19, y + 28, 19, item.label, selected ? White : Dark, column - 38);
    }
    if (rows.empty()) return;

    const auto& selected = rows[row];
    const int detail = left + column + 24;
    constexpr int detailWidth = column - 48;
    const char* artwork = menuIcon(selected.action);
    int baseline = top + 50;
    if (selected.entry && !selected.entry->icon.empty()) {
        icon(detail, top + 24, selected.entry->icon);
        baseline = top + 121;
    } else if (artwork) {
        rect(detail, top + 24, 64, 64, rgb(0x798381));
        picture(detail + 8, top + 32, 48, 48, loadPicture(artwork), false);
        baseline = top + 121;
    }
    text(detail, baseline, 23, selected.label, White, detailWidth);
    text(detail, baseline + 32, 17, selected.value, White, detailWidth);
    if (selected.entry && std::ranges::find(pins, key(*selected.entry)) != pins.end())
        text(detail, baseline + 58, 16, "Pinned", White, detailWidth);
    if (end < static_cast<int>(rows.size()) || first > 0) {
        text(left, top + height + 25, 15, std::to_string(row + 1) + " / " + std::to_string(rows.size()), White);
    }
    const bool adjustsLevel = selected.action == Action::Brightness || selected.action == Action::Volume;
    const bool canPin = selected.entry && !accountUidIsValid(&selected.entry->user);
    if (adjustsLevel) {
        text(left, 476, 17, "Left / Right  Adjust", White);
        rect(listLeft + listColumn + 20, listTop + 255, 130, 36, Green);
        rect(listLeft + listColumn + 170, listTop + 255, 130, 36, Green);
        text(listLeft + listColumn + 35, listTop + 279, 16, "−  Lower", White);
        text(listLeft + listColumn + 185, listTop + 279, 16, "+  Raise", White);
    } else if (selected.entry || selected.action != Action::None || selected.theme >= 0) {
        picture(left, 461, 17, 17, loadPicture("icons/button-a.png"), false);
        text(left + 22, 476, 17, "Select", White);
        if (canPin) text(left + 263, 476, 17, "X  Pin / Unpin", White);
    }
    text(left + 185, 476, 17, "B  Back", White);
}

const char* menuIcon(Action action) {
    switch (action) {
    case Action::Tray:
    case Action::Games: return "icons/my-games.png";
    case Action::Apps: return "icons/blade-media.png";
    case Action::Profiles: return "icons/blade-friends.png";
    case Action::Recent: return "icons/recent-dark.png";
    case Action::Pins: return "pin.png";
    case Action::Search: return "icons/search.png";
    case Action::Settings: return "icons/blade-settings.png";
    case Action::System:
        return "settings/system.png";
    case Action::SystemInfo: return "icons/blade-memory.png";
    case Action::Brightness: return "settings/preferences.png";
    case Action::Volume: return "music.png";
    case Action::WiFi:
    case Action::ToggleWiFi:
    case Action::SavedWiFi:
    case Action::AddWiFi:
    case Action::NetworkSettings: return "icons/search.png";
    case Action::Controllers:
    case Action::WirelessControllers: return "icons/my-games.png";
    case Action::BluetoothAudio:
    case Action::ConnectAudio:
    case Action::ScanAudio: return "music.png";
    case Action::OverrideHost: return "icons/my-games.png";
    case Action::Themes:
    case Action::StartupAnimation: return "settings/preferences.png";
    case Action::ResumeGame: return "icons/blade-library.png";
    case Action::CloseGame:
    case Action::Exit: return "settings/turnoff.png";
    default: return nullptr;
    }
}

void Dashboard::renderGuide() const {
    shade(0, 0, Width, Height, Black, 230);
    constexpr auto chrome = rgb(0xe8eaeb);
    constexpr const char* tabs[] = {"Games & Apps", "Profile", "Xbox Home", "Media", "Settings"};
    constexpr unsigned backgrounds[] = {0xbbc6cc, 0xe8eeee, 0xe5eaeb, 0x47545d, 0xbbc6cc};
    const int x = scale(314) + guideSlide;
    const int y = scale(204);
    const int height = scale(315);
    text(scale(354), scale(187), scale(23), "Xbox Guide", chrome);
    const auto* profile = selectedProfile();
    if (profile && !profile->icon.empty()) icon(scale(607), scale(146), profile->icon, scale(48));

    const int batteryX = scale(802), batteryY = scale(158);
    outline(batteryX, batteryY, 19, 9, chrome, 1);
    rect(batteryX + 20, batteryY + 2, 3, 5, chrome);
    int charge = 0;
    const auto [end, error] = std::from_chars(info.battery.data(), info.battery.data() + info.battery.size(), charge);
    if (error == std::errc{} && end != info.battery.data()) {
        rect(batteryX + 2, batteryY + 2, 15 * std::clamp(charge, 0, 100) / 100, 5, chrome);
    }
    const auto now = std::time(nullptr);
    char clock[16]{};
    if (const auto* local = std::localtime(&now)) std::strftime(clock, sizeof(clock), "%I:%M %p", local);
    text(scale(798), scale(200), scale(21), clock[0] == '0' ? clock + 1 : clock, chrome);

    for (int i = 0; i < 5; ++i) {
        const int left = x + scale(guideEdges[i]);
        const int width = scale(guideEdges[i + 1]) - scale(guideEdges[i]);
        rect(left, y, width, height, rgb(backgrounds[i]));
        if (i == 2) continue;
        rect(i < 2 ? left + width - 1 : left, y, 1, height, rgb(i == 3 ? 0x3e4a52 : 0x9ba5aa));
        const int page = guidePage + i - 2;
        if (page < 0 || page >= int(std::size(tabs))) continue;
        const std::string_view label = page == 1 && profile ? std::string_view(profile->name) : tabs[page];
        verticalText(left + width / 2 - 5, y + height / 2, scale(20), label,
                     rgb(i == 3 ? 0xdde2e4 : 0x4a555d));
    }

    const auto options = guideActions();
    const int content = x + scale(106);
    const int width = scale(596) - scale(106);
    for (int i = 0; i < int(options.size()); ++i) {
        const int top = y + scale(i * 42);
        const int bottom = y + scale((i + 1) * 42);
        const bool selected = i == guideRow;
        if (selected) rect(content, top, width, bottom - top, Green);
        rect(content, bottom - 1, width, 1, rgb(0xc0c8ca));
        text(content + scale(18), top + scale(28), scale(20), options[i].label,
             selected ? White : rgb(0x333638), width - scale(63));
        if (const char* artwork = menuIcon(options[i].action)) {
            const int iconX = content + width - scale(37);
            picture(iconX, top + scale(9), scale(23), scale(23), loadPicture(artwork), false);
        }
    }
    const int footer = y + height + scale(18);
    const int hint = x + scale(22);
    picture(hint, footer, 15, 15, loadPicture("icons/button-a.png"), false);
    text(hint + 21, footer + 12, scale(18), "Select", chrome);
    rect(hint + 72, footer, 15, 15, rgb(0xd63d3d));
    text(hint + 76, footer + 12, 11, "B", White);
    text(hint + 93, footer + 12, scale(18), "Back", chrome);
}

u64 Dashboard::tap(int x, int y) {
    const auto hit = [&](int left, int top, int width, int height) {
        return x >= left && x < left + width && y >= top && y < top + height;
    };
    if (!message.empty()) {
        if (!hit(195, 202, 570, 136)) return 0;
        if (!confirmCloseGame) return HidNpadButton_B;
        if (hit(215, 284, 122, 42)) return HidNpadButton_A;
        if (hit(337, 284, 104, 42)) return HidNpadButton_B;
        return 0;
    }
    if (homebrewChoice) {
        for (int i = 0; i < 3; ++i) {
            if (!hit(239, 216 + i * 36, 482, 34)) continue;
            homebrewMode = i;
            return HidNpadButton_A;
        }
        return hit(241, 365, 200, 37) ? HidNpadButton_B : 0;
    }
    if (guide) {
        const int left = scale(314) + guideSlide, top = scale(204);
        for (int i : {0, 1, 3, 4}) {
            const int page = guidePage + i - 2;
            if (page < 0 || page > 4) continue;
            if (hit(left + scale(guideEdges[i]), top,
                    scale(guideEdges[i + 1]) - scale(guideEdges[i]), scale(315))) {
                switchSection(page - guidePage);
                return 0;
            }
        }
        const int count = int(guideActions().size());
        for (int i = 0; i < count; ++i) {
            if (hit(left + scale(106), top + scale(i * 42), scale(596) - scale(106),
                    scale((i + 1) * 42) - scale(i * 42))) {
                guideRow = i;
                return HidNpadButton_A;
            }
        }
        return hit(left + scale(22) + 68, top + scale(315) + 6, 80, 32) ? HidNpadButton_B : 0;
    }
    if (gameLibrary) {
        if (gamesClosing) return 0;
        const int offset = x - gameLeft + gameScroll - gameTransition;
        if (offset >= 0 && y >= gameTop && y < gameTop + gameHeight &&
            offset % gameStride < gameWidth && offset / gameStride < int(rows.size())) {
            row = offset / gameStride;
            return HidNpadButton_A;
        }
        if (hit(148 - gameTransition / 2, 486, 64, 39)) return HidNpadButton_B;
        return 0;
    }
    if (list) {
        if (title == "sign in or out") {
            const int offset = x - playerLeft + playerScroll;
            if (offset >= 0 && y >= 186 && y < 397 && offset / playerStride < int(rows.size())) {
                row = offset / playerStride;
                return HidNpadButton_A;
            }
            return hit(175, 467, 94, 36) ? HidNpadButton_B : 0;
        }
        const int first = row / visibleRows * visibleRows;
        for (int index = first; index < std::min(first + visibleRows, int(rows.size())); ++index) {
            if (hit(listLeft, listTop + (index - first) * listStride, listColumn, listStride)) {
                row = index;
                return HidNpadButton_A;
            }
        }
        if (!rows.empty() && (rows[row].action == Action::Brightness || rows[row].action == Action::Volume)) {
            if (hit(listLeft + listColumn + 20, listTop + 255, 130, 36)) adjustSystemControl(HidNpadButton_AnyLeft);
            if (hit(listLeft + listColumn + 170, listTop + 255, 130, 36)) adjustSystemControl(HidNpadButton_AnyRight);
        }
        if (hit(listLeft + 175, 448, 75, 46)) return HidNpadButton_B;
        if (!rows.empty() && rows[row].entry && !accountUidIsValid(&rows[row].entry->user) &&
            hit(listLeft + 253, 448, 116, 46)) return HidNpadButton_X;
        return 0;
    }
    if (hit(156, 493, 88, 37)) return HidNpadButton_Minus;
    for (int tab = 0; tab < SectionCount; ++tab) {
        const int left = scale(metroTabs[tab]) - 5;
        const int right = tab + 1 < SectionCount ? scale(metroTabs[tab + 1]) - 5 : scale(1100);
        if (hit(left, 78, right - left, 35)) {
            if (tab != metro) {
                slide = tab > metro ? 76 : -76;
                metro = tab;
            }
            return 0;
        }
    }
    const auto panels = MetroPages[metro];
    for (int index = 0; index < int(panels.size()); ++index) {
        const auto& panel = panels[index];
        if (hit(scale(panel.x) + slide, scale(panel.y), scale(panel.width), scale(panel.height))) {
            focus[metro] = index;
            return HidNpadButton_A;
        }
    }
    return 0;
}

u64 Dashboard::swipe(int dx, int dy) {
    if (!message.empty() || homebrewChoice || gamesClosing) return 0;
    const bool horizontal = std::abs(dx) >= std::abs(dy);
    if (horizontal && (guide || !list)) return dx < 0 ? HidNpadButton_R : HidNpadButton_L;
    if (horizontal && gameLibrary) {
        moveGame((dx < 0 ? 1 : -1) * std::max(1, std::abs(dx) / gameStride));
    } else if (horizontal && title == "sign in or out") {
        step(dx < 0 ? HidNpadButton_AnyRight : HidNpadButton_AnyLeft);
    } else if (!horizontal && list && !guide && !gameLibrary && title != "sign in or out" && !rows.empty()) {
        const int distance = std::max(1, std::abs(dy) / listStride);
        row = std::clamp(row + (dy < 0 ? distance : -distance), 0, int(rows.size()) - 1);
    }
    return 0;
}

void Dashboard::render() const {
    if (gameLibrary) renderGames();
    else {
        renderMetro();
        if (list && title == "sign in or out") renderPlayerPicker();
        else if (list) renderList();
    }
    if (guide) renderGuide();
    if (homebrewChoice) {
        shade(0, 0, Width, Height, Black, 174);
        gradient(216, 137, 528, 265, 0xf1f5f4, 0xc3cccc);
        outline(216, 137, 528, 265, rgb(0xeef4f2), 2);
        text(241, 173, 26, "Launch Homebrew", Dark);
        text(241, 199, 17, homebrewChoice->name, Dark, 477);
        constexpr const char* options[] = {"Applet Mode", "Title Override", "Cancel"};
        for (int i = 0; i < 3; ++i) {
            const int y = 216 + i * 36;
            rect(239, y, 482, 34, i == homebrewMode ? Green : Gray);
            text(253, y + 23, 19, options[i], i == homebrewMode ? White : Dark);
        }
        if (HomeMenu::enabled() && homebrewMode < 2) {
            text(241, 350, 16, homebrewMode == 1 ? "Uses the host game from Console Settings."
                                                : "Runs the selected app in Applet Mode.", Dark, 477);
        }
        text(241, 390, 16, "A  Select     B  Back", Dark);
    }
    if (!message.empty()) {
        shade(0, 0, Width, Height, Black, 170);
        gradient(195, 202, 570, 136, 0xf1f5f4, 0xc3cccc);
        outline(195, 202, 570, 136, White, 2);
        const auto lineBreak = message.find('\n');
        const std::string_view lines(message);
        text(215, 245, 22, lines.substr(0, lineBreak), Dark, 525);
        if (lineBreak != std::string::npos) text(215, 275, 19, lines.substr(lineBreak + 1), Dark, 525);
        text(215, 310, 18, confirmCloseGame ? "A  Close game     B  Cancel" : "A / B  Close", Dark);
    }
}
}

int main(int argc, char** argv) {
    const Result mounted = HomeMenu::enabled()
        ? romfsMountFromFsdev("sdmc:/switch/dashx360switch/home.romfs", 0, "romfs")
        : romfsInit();
    if (R_FAILED(mounted)) return 1;
    Framebuffer video{};
    if (R_FAILED(framebufferCreate(&video, nwindowGetDefault(), Width, Height, PIXEL_FORMAT_RGBA_8888, 2))) {
        romfsExit();
        return 1;
    }
    if (R_FAILED(framebufferMakeLinear(&video)) || !gfx::initialize()) {
        framebufferClose(&video);
        romfsExit();
        return 1;
    }
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad{};
    padInitializeDefault(&pad);
    PadRepeater repeater{};
    padRepeaterInitialize(&repeater, 17, 5);

    hidInitializeTouchScreen();
    TouchInput touch;
    Sound sound;
    Dashboard dashboard{};
    if (argc > 0 && argv[0]) dashboard.self = argv[0];
    dashboard.themePackages = scanThemePackages();
    dashboard.restore();
    if (HomeMenu::enabled()) appletRequestToGetForeground();
    if (dashboard.showStartupAnimation) dashboard.running = playStartup(video, pad, sound, dashboard.home);
    dashboard.info = readConsoleInfo();
    dashboard.games = scanGames(dashboard.gameStatus);
    dashboard.apps = scanHomebrew(dashboard.self);
    dashboard.profiles = scanProfiles(dashboard.profileStatus);
    if (HomeMenu::enabled() && !dashboard.selectedProfile()) {
        dashboard.open(Action::Profiles);
    }
    u64 updated = armGetSystemTick();
    bool redraw = true;
    u64 settingsRefresh = 0;
    constexpr u64 directionMask = HidNpadButton_AnyUp | HidNpadButton_AnyDown |
                                  HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
    while (dashboard.running && dashboard.home.update(redraw)) {
        if (dashboard.runningTitle && !dashboard.home.hasRunningTitle()) {
            dashboard.runningTitle.reset();
            if (dashboard.guide) dashboard.guideRow = std::min(dashboard.guideRow, int(dashboard.guideActions().size()) - 1);
            redraw = true;
        }
        if (dashboard.home.gameInForeground()) {
            touch.cancel();
            svcSleepThread(16000000);
            continue;
        }
        padUpdate(&pad);
        u64 pressed = padGetButtonsDown(&pad);
        padRepeaterUpdate(&repeater, padGetButtons(&pad) & directionMask);
        const u64 direction = (pressed & directionMask) | padRepeaterGetButtons(&repeater);
        const u64 now = armGetSystemTick();
        if (dashboard.list && !dashboard.guide && now - settingsRefresh >= armGetSystemTickFreq()) {
            settingsRefresh = now;
            if (dashboard.title == "Wi-Fi Settings") {
                const auto status = dashboard.wifiNetworks.requestStatus();
                dashboard.rows[1].value = status == "Connecting" || status == "Connection failed"
                    ? status : readNetworkStatus();
                redraw = true;
            } else if (dashboard.title == "Bluetooth Audio") {
                if (dashboard.scanningAudio && now - dashboard.audioScanStarted >= 20ULL * armGetSystemTickFreq()) {
                    if (R_SUCCEEDED(btmsysStopAudioDeviceDiscovery())) dashboard.scanningAudio = false;
                }
                dashboard.showAudioDevices();
                redraw = true;
            }
        }
        if (now - updated >= 30ULL * armGetSystemTickFreq()) {
            dashboard.info.battery = readBattery();
            updated = now;
            redraw = true;
        }

        if (pressed || direction || appletGetFocusState() == AppletFocusState_OutOfFocus) touch.cancel();
        const auto gesture = touch.poll();
        if (gesture) {
            pressed |= gesture->swipe
                ? dashboard.swipe(gesture->x - gesture->startX, gesture->y - gesture->startY)
                : dashboard.tap(gesture->x, gesture->y);
            redraw = true;
        }

        if (!HomeMenu::enabled() && (pressed & HidNpadButton_Plus)) break;
        if (!dashboard.message.empty()) {
            if (pressed & (HidNpadButton_A | HidNpadButton_B)) {
                dashboard.message.clear();
                if (dashboard.confirmCloseGame && (pressed & HidNpadButton_A)) {
                    if (R_FAILED(dashboard.home.closeGame())) dashboard.message = "Could not close the running game.";
                }
                dashboard.confirmCloseGame = false;
            }
        } else if (dashboard.homebrewChoice) {
            if ((pressed & HidNpadButton_B) ||
                ((pressed & HidNpadButton_A) && dashboard.homebrewMode == 2)) {
                dashboard.homebrewChoice = nullptr;
                sound.play(Cue::Back);
            } else if (pressed & HidNpadButton_A) {
                dashboard.launchHomebrew(*dashboard.homebrewChoice, dashboard.homebrewMode == 1);
                sound.play(Cue::Select);
            } else if (direction & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
                const int delta = direction & HidNpadButton_AnyUp ? -1 : 1;
                dashboard.homebrewMode = (dashboard.homebrewMode + delta + 3) % 3;
                sound.play(Cue::Move);
            }
        } else if (dashboard.choosingOverride && !dashboard.guide && (pressed & HidNpadButton_X)) {
            if (!dashboard.gamesClosing) {
                dashboard.selectOverride(0);
                sound.play(Cue::Select);
            }
        } else if (pressed & (HidNpadButton_X | HidNpadButton_Minus)) {
            if (dashboard.list && !dashboard.guide && (pressed & HidNpadButton_X) &&
                !dashboard.rows.empty() && dashboard.rows[dashboard.row].entry &&
                !accountUidIsValid(&dashboard.rows[dashboard.row].entry->user)) {
                dashboard.pin(*dashboard.rows[dashboard.row].entry);
                if (dashboard.title == "My Pins") dashboard.open(Action::Pins);
                if (dashboard.gameLibrary && dashboard.pinnedOnly) dashboard.showGames();
                sound.play(Cue::Move);
            } else {
                dashboard.guide = !dashboard.guide;
                if (dashboard.guide) {
                    dashboard.guidePage = 2;
                    dashboard.guideRow = 0;
                    dashboard.guideSlide = -80;
                }
                sound.play(dashboard.guide ? Cue::Guide : Cue::Back);
            }
        } else if (pressed & HidNpadButton_B) {
            sound.play(dashboard.gameLibrary && !dashboard.guide ? Cue::GamesClose : Cue::Back);
            if (dashboard.guide) dashboard.guide = false;
            else if (dashboard.gameLibrary) dashboard.gamesClosing = true;
            else if (dashboard.list && (dashboard.title == "Saved Networks" || dashboard.title == "Current Network Settings")) {
                dashboard.open(Action::WiFi);
            } else if (dashboard.list && (dashboard.title == "Wi-Fi Settings" || dashboard.title == "Bluetooth Audio" ||
                                          dashboard.title == "Wireless Controllers" || dashboard.systemSubmenu)) {
                dashboard.open(Action::System);
            } else if (dashboard.list) dashboard.list = false;
            else dashboard.metro = Home;
        } else if ((pressed & HidNpadButton_Y) && dashboard.choosingOverride && !dashboard.guide) {
            if (!dashboard.gamesClosing) dashboard.enterOverrideTitleId();
        } else if ((pressed & HidNpadButton_Y) && dashboard.gameLibrary && !dashboard.guide) {
            dashboard.pinnedOnly = !dashboard.pinnedOnly;
            dashboard.showGames();
            sound.play(Cue::Move);
        } else if (pressed & (HidNpadButton_L | HidNpadButton_R)) {
            const bool left = pressed & HidNpadButton_L;
            if (dashboard.gameLibrary && !dashboard.guide) {
                const int previous = dashboard.row;
                dashboard.moveGame(left ? -gamesPerPage : gamesPerPage);
                if (previous != dashboard.row) sound.play(left ? Cue::Left : Cue::Right);
            } else if (!dashboard.list || dashboard.guide) {
                sound.play(left ? Cue::Left : Cue::Right);
                dashboard.switchSection(left ? -1 : 1);
            }
        } else if ((pressed & HidNpadButton_A) && !dashboard.gamesClosing) {
            const bool wasGames = dashboard.gameLibrary;
            if (dashboard.guide) {
                const auto options = dashboard.guideActions();
                dashboard.open(options[std::min(dashboard.guideRow, int(options.size()) - 1)].action);
            }
            else if (dashboard.list) {
                if (!dashboard.rows.empty()) {
                    const auto& row = dashboard.rows[dashboard.row];
                    if (row.entry && dashboard.choosingOverride) dashboard.selectOverride(row.entry->titleId);
                    else if (row.entry) dashboard.launch(*row.entry);
                    else if (row.theme >= 0) {
                        dashboard.selectTheme(row.theme);
                    } else if (row.action == Action::ConnectWiFi || row.action == Action::ConnectAudio) {
                        dashboard.selectConnectionRow(row);
                    } else if (row.action != Action::None) dashboard.open(row.action);
                }
            } else dashboard.open(MetroPages[dashboard.metro][dashboard.focus[dashboard.metro]].action);
            sound.play(!wasGames && dashboard.gameLibrary ? Cue::GamesOpen : Cue::Select);
        } else if (direction) {
            const auto before = std::array{dashboard.metro,
                                           dashboard.row, dashboard.guidePage, dashboard.guideRow,
                                           dashboard.focus[dashboard.metro]};
            const bool adjusted = (direction & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight)) &&
                                  dashboard.adjustSystemControl(direction);
            dashboard.step(direction);
            const auto after = std::array{dashboard.metro,
                                          dashboard.row, dashboard.guidePage, dashboard.guideRow,
                                          dashboard.focus[dashboard.metro]};
            if (adjusted || before != after) sound.play(Cue::Move);
        }

        if (!dashboard.running) break;
        const bool gamesAnimating = dashboard.animateGames();
        if (dashboard.list && dashboard.title == "sign in or out") {
            const int distance = dashboard.row * playerStride - dashboard.playerScroll;
            if (distance) {
                dashboard.playerScroll += std::abs(distance) < 4 ? distance : distance / 4;
                redraw = true;
            }
        }
        if (redraw || pressed || direction || dashboard.slide || dashboard.guideSlide || gamesAnimating) {
            dashboard.refreshWallpaper();
            u32 stride;
            auto* pixels = static_cast<u32*>(framebufferBegin(&video, &stride));
            if (!pixels) break;
            gfx::begin(pixels, stride);
            dashboard.render();
            framebufferEnd(&video);
            redraw = dashboard.slide != 0 || dashboard.guideSlide != 0;
            dashboard.slide = dashboard.slide * 3 / 4;
            dashboard.guideSlide = dashboard.guideSlide * 3 / 4;
        } else {
            svcSleepThread(16000000);
        }
    }
    if (!dashboard.running) sound.drain();
    framebufferClose(&video);
    plExit();
    romfsExit();
    return 0;
}
