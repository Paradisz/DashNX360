#pragma once
#include <array>
#include <span>

enum class Action {
    None, Games, Apps, Profiles, Recent, Pins, Search, Settings, System, SystemInfo, Brightness, Volume, WiFi, ToggleWiFi, SavedWiFi, ConnectWiFi, AddWiFi, NetworkSettings, EditDns, AutoDns, EditIp, AutoIp, WirelessControllers, BluetoothAudio, ScanAudio, ConnectAudio, Controllers, Mode, Themes, OverrideHost, AddUser, SignOut, ResumeGame, CloseGame, Exit
};
enum Section { Bing, Home, Social, Video, Games, Music, Apps, Settings, SectionCount };

struct Panel {
    int x, y, width, height;
    const char* label;
    Action action = Action::None;
    const char* artwork = nullptr;
    bool isIcon = false;
    int fontSize = 17;
    int iconSize = 58;
    unsigned background = 0x028d02;
    unsigned labelColor = 0xffffff;
    const char* subtitle = nullptr;
};

inline constexpr const char* Sections[] = {"bing", "home", "social", "video", "games", "music", "apps", "settings"};
inline constexpr Panel HomePanels[] = {
    {224, 177, 185, 131, "Open Tray", Action::Games, "disc-tray.png", true, 18, 74},
    {224, 310, 185, 131, "My Pins", Action::Pins, "pin.png", true, 17, 38},
    {224, 443, 185, 131, "Recent", Action::Recent, "icons/recent.png", true, 17, 36},
    {411, 177, 466, 263, "Halo 4", Action::None, "halo4home.jpg"},
    {411, 442, 231, 133, "Dexter", Action::None, "dexterhome.jpg"},
    {644, 442, 233, 133, "Maroon 5", Action::None, "maroon5home.jpg"},
    {879, 177, 179, 131, "Kinect Central", Action::None, "dancecentralhome.jpg"},
    {879, 310, 179, 131, "Sports", Action::None, "espn.jpg"},
    {879, 443, 179, 131, "YouTube", Action::None, "youtubehome.jpg"}
};
inline constexpr Panel GamesPanels[] = {
    {258, 220, 155, 153, "My Games", Action::Games, "icons/my-games.png", true, 22, 72},
    {258, 375, 155, 149, "Game\nMarketplace", Action::None, "icons/game-marketplace.png", true, 22},
    {415, 220, 400, 303, "Forza Horizon", Action::None, "forzahorizongames.jpg", false, 24, 58, 0x028d02, 0xffffff, "December IGN Pack"},
    {817, 220, 200, 151, "Minecraft", Action::None, "minecraftgames.jpg"},
    {817, 373, 200, 150, "Black Ops II", Action::None, "blackops2games.jpg"}
};
inline constexpr Panel AppsPanels[] = {
    {236, 222, 148, 148, "My Apps", Action::Apps, "myapps.png", true, 22, 72},
    {236, 372, 148, 148, "Browse Apps", Action::Search, "browse-apps.png", true, 22},
    {386, 222, 306, 298, "HBO GO", Action::None, "hbogoapps.jpg"},
    {694, 222, 158, 148, "Netflix", Action::None, "netflixapps.jpg"},
    {854, 222, 188, 148, "YouTube", Action::None, "youtubeapps.jpg"},
    {694, 372, 158, 148, "Hulu Plus", Action::None, nullptr, false, 26, 58, 0xffffff, 0x58b22e},
    {854, 372, 188, 148, "ESPN", Action::None, "espn.jpg"}
};
inline constexpr Panel BingPanels[] = {
    {377, 280, 585, 92, "Search games and apps", Action::Search, "icons/search.png", true, 22, 50, 0x181818}
};
inline constexpr Panel SocialPanels[] = {
    {224, 177, 177, 122, "Friends", Action::Profiles, "social/friends.png", true, 13},
    {224, 300, 177, 122, "Themes", Action::Themes, "settings/preferences.png", true, 13},
    {224, 423, 177, 122, "Sign In or Out", Action::Profiles, "social/sign_in_or_out.png", true, 13}
};
inline constexpr Panel VideoPanels[] = {
    {236, 222, 146, 148, "My Video\nApps", Action::Apps, "icons/my-video-apps.png", true, 22, 102},
    {236, 372, 146, 148, "Video\nMarketplace", Action::None, "icons/video-marketplace.png", true, 22},
    {384, 219, 308, 301, "The Dark Knight", Action::None, "thedarkkightvideo.jpg", false, 19},
    {694, 219, 148, 150, "Cloudy with a\nChance of Meatballs", Action::None, "cloudywithachanceofmeatballsvideo.jpg", false, 16},
    {844, 219, 198, 150, "Recent", Action::Recent, "icons/recent-dark.png", true, 30, 46, 0xffffff, 0x2b2b2b},
    {694, 371, 148, 149, "Kung Fu Panda 2", Action::None, "kungfupanda2video.jpg", false, 21},
    {844, 371, 198, 149, "HBO GO", Action::None, "hbogovideo.jpg"}
};
inline constexpr Panel MusicPanels[] = {
    {236, 222, 148, 148, "Music Player", Action::Apps, "music.png", true, 22},
    {236, 372, 148, 148, "Music\nMarketplace", Action::None, "icons/music-marketplace.png", true, 22},
    {386, 222, 306, 298, "Overexposed", Action::None, "overexposedmusic.jpg", false, 23, 58, 0x028d02, 0xffffff, "Maroon 5 - Overexposed"},
    {694, 222, 158, 148, "Recent Music", Action::None, "evanescencerecent.jpg", false, 22},
    {854, 222, 188, 148, "search", Action::Search, "icons/search.png", true, 23, 52, 0x191919},
    {694, 372, 348, 148, "Panchiko", Action::None, "panchikomusic.jpg", false, 24, 58, 0xe8e8e8, 0x303030}
};
inline constexpr Panel SettingsPanels[] = {
    {224, 177, 202, 192, "System", Action::System, "settings/system.png", true, 21},
    {428, 177, 202, 192, "Preferences", Action::Settings, "settings/preferences.png", true, 19},
    {632, 177, 202, 192, "Profile", Action::Profiles, "settings/account.png", true, 21},
    {835, 177, 202, 192, "Kinect", Action::None, "settings/kinect.png", true, 21},
    {224, 371, 202, 192, "Account", Action::Profiles, "settings/account.png", true, 21},
    {428, 371, 202, 192, "Privacy", Action::None, "settings/privacy.png", true, 21},
    {632, 371, 202, 192, "Family", Action::None, "settings/family.png", true, 21},
    {835, 371, 202, 192, "Turn Off", Action::Exit, "settings/turnoff.png", true, 21},
    {1039, 177, 202, 192, "Title Override", Action::OverrideHost, "icons/my-games.png", true, 20}
};
struct Theme {
    const char* name;
    const char* directory;
};
inline constexpr Theme Themes[] = {
    {"Default", nullptr},
    {"Batman Arkham Asylum", "Batman_Arkham_Asylum"},
    {"Halo 4", "Halo_4"},
    {"Resident Evil 6", "Resident_Evil_6"},
    {"Stockholm Underground", "Stockholm_Underground"}
};
inline constexpr std::array<std::span<const Panel>, SectionCount> MetroPages{
    BingPanels, HomePanels, SocialPanels, VideoPanels, GamesPanels, MusicPanels, AppsPanels, SettingsPanels
};

struct Blade {
    const char* label;
    const char* artwork;
    unsigned color;
    std::array<const char*, 3> rows;
    std::array<Action, 3> actions;
    std::array<const char*, 3> icons;
};
inline constexpr Blade Blades[] = {
    {"Marketplace", "marketplace-blades.png", 0xb99d24, {"Games Marketplace", "Search Library", "My Pins"}, {Action::None, Action::Search, Action::Pins}, {"icons/blade-store.png", "icons/search.png", "pin.png"}},
    {"Xbox Live", "xbox-live-blades.png", 0xdd9b15, {"Local Profiles", "Recent", "My Pins"}, {Action::Profiles, Action::Recent, Action::Pins}, {"icons/blade-friends.png", "icons/recent.png", "pin.png"}},
    {"Games", "games-blades.png", 0x4cba1d, {"Games Library", "Played Games", "My Pins"}, {Action::Games, Action::Recent, Action::Pins}, {"icons/blade-library.png", "icons/blade-played.png", "pin.png"}},
    {"Media", "media-blades.png", 0x5276b8, {"Homebrew Library", "Search Library", "Recent"}, {Action::Apps, Action::Search, Action::Recent}, {"icons/blade-media.png", "icons/search.png", "icons/recent.png"}},
    {"System", "system-blades.png", 0xa34f99, {"System", "Console Settings", "Dashboard Style"}, {Action::System, Action::Settings, Action::Mode}, {"icons/blade-memory.png", "icons/blade-settings.png", "settings/preferences.png"}}
};
