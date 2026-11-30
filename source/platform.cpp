#include "platform.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <memory>
#include <sys/stat.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 2048
#include "stb_image.h"

namespace {
constexpr size_t IconSide = 64;
constexpr size_t MaxIconBytes = 0x20000;
constexpr char Unavailable[] = "Unavailable";
constexpr auto AtmosphereVersion = static_cast<SplConfigItem>(65000);
constexpr auto EmummcStatus = static_cast<SplConfigItem>(65007);
constexpr auto BlankProdInfo = static_cast<SplConfigItem>(65005);

std::vector<u32> decodeIcon(const u8* data, size_t size) {
    int width, height, channels;
    auto destroy = [](u8* pixels) { stbi_image_free(pixels); };
    std::unique_ptr<u8, decltype(destroy)> image(
        stbi_load_from_memory(data, static_cast<int>(size), &width, &height, &channels, 4), destroy);
    if (!image) return {};
    std::vector<u32> pixels(IconSide * IconSide);
    for (size_t y = 0; y < IconSide; ++y) {
        for (size_t x = 0; x < IconSide; ++x) {
            const auto* pixel = image.get() + 4 * ((y * height / IconSide) * width + x * width / IconSide);
            pixels[y * IconSide + x] = RGBA8(pixel[0], pixel[1], pixel[2], 255);
        }
    }
    return pixels;
}

void applyMetadata(Entry& entry, NacpStruct& nacp, bool installed) {
    NacpLanguageEntry* language = nullptr;
    Result result = installed ? nsGetApplicationDesiredLanguage(&nacp, &language)
                              : nacpGetLanguageEntry(&nacp, &language);
    if (R_FAILED(result) || !language || !language->name[0]) {
        const auto fallback = std::ranges::find_if(nacp.lang, [](const auto& candidate) {
            return candidate.name[0] != '\0';
        });
        if (fallback == std::end(nacp.lang)) return;
        language = fallback;
    }
    if (language->name[0]) entry.name.assign(language->name, strnlen(language->name, sizeof(language->name)));
    entry.author.assign(language->author, strnlen(language->author, sizeof(language->author)));
}

bool readAt(FILE* file, u64 offset, u64 length, void* output, size_t size) {
    return offset <= length && size <= length - offset &&
           fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0 &&
           fread(output, 1, size, file) == size;
}

bool readNro(Entry& entry, u64 length) {
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(entry.path.c_str(), "rb"), fclose);
    NroHeader header{};
    if (!file || !readAt(file.get(), sizeof(NroStart), length, &header, sizeof(header)) ||
        header.magic != NROHEADER_MAGIC || header.size < sizeof(NroStart) + sizeof(NroHeader) ||
        header.size > length) return false;
    NroAssetHeader assets{};
    if (!readAt(file.get(), header.size, length, &assets, sizeof(assets)) ||
        assets.magic != NROASSETHEADER_MAGIC || assets.version != NROASSETHEADER_VERSION) return true;

    const auto isAssetValid = [&](NroAssetSection asset) {
        return asset.offset >= sizeof(assets) && asset.offset <= length - header.size &&
               asset.size <= length - header.size - asset.offset;
    };
    NacpStruct nacp{};
    if (assets.nacp.size >= sizeof(nacp) && isAssetValid(assets.nacp) &&
        readAt(file.get(), header.size + assets.nacp.offset, length, &nacp, sizeof(nacp))) {
        applyMetadata(entry, nacp, false);
    }
    if (assets.icon.size > 0 && assets.icon.size <= MaxIconBytes && isAssetValid(assets.icon)) {
        std::vector<u8> image(assets.icon.size);
        if (readAt(file.get(), header.size + assets.icon.offset, length, image.data(), image.size())) {
            entry.icon = decodeIcon(image.data(), image.size());
        }
    }
    return true;
}

void scanDirectory(std::vector<Entry>& entries, const std::string& directory,
                   const std::string& self, int depth) {
    std::unique_ptr<DIR, decltype(&closedir)> handle(opendir(directory.c_str()), closedir);
    if (!handle) return;
    while (const auto* item = readdir(handle.get())) {
        const std::string name = item->d_name;
        if (name.empty() || name.front() == '.') continue;
        const auto path = directory + "/" + name;
        if (path == self || path.size() >= FS_MAX_PATH) continue;
        struct stat info{};
        if (stat(path.c_str(), &info) != 0) continue;
        if (S_ISDIR(info.st_mode) && depth < 4) scanDirectory(entries, path, self, depth + 1);
        if (S_ISREG(info.st_mode) && name.ends_with(".nro")) {
            Entry entry{.name = name.substr(0, name.size() - 4), .author = {}, .path = path, .icon = {}};
            if (readNro(entry, info.st_size)) entries.push_back(std::move(entry));
        }
    }
}

void sortEntries(std::vector<Entry>& entries) {
    std::ranges::sort(entries, {}, &Entry::name);
}

std::string formatStorage(FsFileSystem* fs) {
    s64 freeBytes, totalBytes;
    if (!fs || R_FAILED(fsFsGetFreeSpace(fs, "/", &freeBytes)) ||
        R_FAILED(fsFsGetTotalSpace(fs, "/", &totalBytes))) return Unavailable;
    constexpr double GiB = 1073741824.0;
    char value[64];
    snprintf(value, sizeof(value), "%.1f / %.1f GiB free", freeBytes / GiB, totalBytes / GiB);
    return value;
}
}

std::vector<Entry> scanHomebrew(const std::string& self) {
    std::vector<Entry> entries;
    scanDirectory(entries, "sdmc:/switch", self, 0);
    sortEntries(entries);
    return entries;
}

std::vector<Entry> scanGames(std::string& status) {
    std::vector<Entry> entries;
    if (R_FAILED(nsInitialize())) {
        status = "Application records are unavailable in this session.";
        return entries;
    }
    NsApplicationRecord records[32]{};
    auto data = std::make_unique<NsApplicationControlData>();
    for (s32 offset = 0;;) {
        s32 count = 0;
        Result result = nsListApplicationRecord(records, 32, offset, &count);
        if (R_FAILED(result) || count < 0 || count > 32) {
            status = entries.empty() ? "Application records are unavailable in this session."
                                     : "Some application records could not be read.";
            break;
        }
        for (s32 index = 0; index < count; ++index) {
            const u64 id = records[index].application_id;
            if (!id) continue;
            char title[24];
            snprintf(title, sizeof(title), "%016llX", static_cast<unsigned long long>(id));
            Entry entry{.name = title, .author = {}, .path = {}, .titleId = id, .icon = {}};
            u64 size = 0;
            if (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage,
                                                       id, data.get(), sizeof(*data), &size)) &&
                size >= sizeof(data->nacp) && size <= sizeof(*data)) {
                applyMetadata(entry, data->nacp, true);
                if (size > sizeof(data->nacp)) {
                    entry.icon = decodeIcon(data->icon, size - sizeof(data->nacp));
                }
            }
            entries.push_back(std::move(entry));
        }
        if (count < 32) break;
        offset += count;
    }
    nsExit();
    sortEntries(entries);
    if (entries.empty() && status.empty()) status = "No installed applications were reported.";
    return entries;
}

std::vector<Entry> scanProfiles(std::string& status) {
    std::vector<Entry> entries;
    if (R_FAILED(accountInitialize(AccountServiceType_System)) &&
        R_FAILED(accountInitialize(AccountServiceType_Application))) {
        status = "Local profiles are unavailable in this session.";
        return entries;
    }
    AccountUid users[ACC_USER_LIST_SIZE]{};
    s32 count = 0;
    if (R_SUCCEEDED(accountListAllUsers(users, ACC_USER_LIST_SIZE, &count))) {
        for (s32 index = 0; index < std::min(count, ACC_USER_LIST_SIZE); ++index) {
            AccountProfile profile{};
            if (R_FAILED(accountGetProfile(&profile, users[index]))) continue;
            AccountProfileBase base{};
            if (R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base))) {
                Entry entry{.name = std::string(base.nickname, strnlen(base.nickname, sizeof(base.nickname))),
                            .author = "Local profile", .path = {}, .icon = {}};
                entry.user = users[index];
                if (entry.name.empty()) entry.name = "Local user";
                u32 size = 0, actual = 0;
                if (R_SUCCEEDED(accountProfileGetImageSize(&profile, &size)) && size && size <= MaxIconBytes) {
                    std::vector<u8> image(size);
                    if (R_SUCCEEDED(accountProfileLoadImage(&profile, image.data(), size, &actual)) &&
                        actual && actual <= size) entry.icon = decodeIcon(image.data(), actual);
                }
                entries.push_back(std::move(entry));
            }
            accountProfileClose(&profile);
        }
        if (entries.empty()) status = "No readable local profiles.";
    } else {
        status = "Local profiles could not be listed.";
    }
    accountExit();
    return entries;
}

std::string readBattery() {
    if (R_FAILED(psmInitialize())) return Unavailable;
    u32 level;
    PsmChargerType charger;
    const Result result = psmGetBatteryChargePercentage(&level);
    const bool connected = R_SUCCEEDED(psmGetChargerType(&charger)) &&
                           charger != PsmChargerType_Unconnected;
    psmExit();
    if (R_FAILED(result)) return Unavailable;
    return std::to_string(level) + (connected ? "% / power connected" : "%");
}

ConsoleInfo readConsoleInfo() {
    ConsoleInfo info{Unavailable, Unavailable, Unavailable, Unavailable,
                     Unavailable, Unavailable, Unavailable, Unavailable};
    char value[64];
    SetSysFirmwareVersion version{};
    if (R_SUCCEEDED(setsysInitialize())) {
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&version))) {
            info.firmware.assign(version.display_version,
                                 strnlen(version.display_version, sizeof(version.display_version)));
        }
        setsysExit();
    }
    if (R_SUCCEEDED(splInitialize())) {
        u64 raw;
        if (R_SUCCEEDED(splGetConfig(SplConfigItem_HardwareType, &raw))) {
            constexpr const char* models[] = {"Switch V1 (Icosa)", "Copper", "Switch Lite (Hoag)",
                                              "Switch V2 (Iowa)", "Calcio", "Switch OLED (Aula)"};
            info.hardware = raw < std::size(models) ? models[raw] : "Unknown hardware type";
        }
        if (R_SUCCEEDED(splGetConfig(AtmosphereVersion, &raw)) && raw >> 40) {
            snprintf(value, sizeof(value), "%u.%u.%u", unsigned((raw >> 56) & 255),
                     unsigned((raw >> 48) & 255), unsigned((raw >> 40) & 255));
            info.atmosphere = value;
        }
        if (R_SUCCEEDED(splGetConfig(EmummcStatus, &raw))) info.nand = raw ? "EmuMMC" : "SysNAND";
        splExit();
    }
    info.battery = readBattery();
    info.storage = formatStorage(fsdevGetDeviceFileSystem("sdmc"));
    FsFileSystem internal{};
    if (R_SUCCEEDED(fsOpenBisFileSystem(&internal, FsBisPartitionId_User, ""))) {
        info.internal = formatStorage(&internal);
        fsFsClose(&internal);
    }
    if (R_SUCCEEDED(tsInitialize())) {
        s32 temperature;
        if (R_SUCCEEDED(tsGetTemperature(TsLocation_External, &temperature))) {
            snprintf(value, sizeof(value), "%ld °C", static_cast<long>(temperature));
            info.temperature = value;
        }
        tsExit();
    }
    return info;
}

std::vector<std::string> readCfwSettings() {
    std::vector<std::string> lines;
    if (R_SUCCEEDED(splInitialize())) {
        u64 value;
        if (R_SUCCEEDED(splGetConfig(BlankProdInfo, &value))) {
            lines.emplace_back(value ? "Active PRODINFO blanking: on" : "Active PRODINFO blanking: off");
        }
        splExit();
    }
    constexpr std::array paths{"sdmc:/exosphere.ini", "sdmc:/atmosphere/config/system_settings.ini",
                               "sdmc:/atmosphere/config/override_config.ini"};
    for (const char* path : paths) {
        std::ifstream config(path);
        if (config) {
            lines.emplace_back(std::string(path) + " is present");
        } else {
            lines.emplace_back(std::string(path) + " is unavailable");
        }
    }
    return lines;
}

namespace {
Result brightness(float& value, int direction) {
    Result result = lblInitialize();
    if (R_FAILED(result)) return result;

    result = lblGetCurrentBrightnessSetting(&value);
    if (R_SUCCEEDED(result) && direction) {
        value = std::clamp(value + direction * 0.05f, 0.05f, 1.0f);
        result = lblSetCurrentBrightnessSetting(value);
        if (R_SUCCEEDED(result)) result = lblApplyCurrentBrightnessSettingToBacklight();
        if (R_SUCCEEDED(result)) result = lblSaveCurrentSetting();
    }
    lblExit();
    return result;
}

Result volume(int& percent, int direction) {
    Result result = audctlInitialize();
    if (R_FAILED(result)) return result;

    AudioTarget target = AudioTarget_Invalid;
    result = audctlGetActiveOutputTarget(&target);
    if (R_FAILED(result)) result = audctlGetDefaultTarget(&target);
    s32 minimum = 0, maximum = 0, value = 0;
    if (R_SUCCEEDED(result)) result = audctlGetTargetVolumeMin(&minimum);
    if (R_SUCCEEDED(result)) result = audctlGetTargetVolumeMax(&maximum);
    if (R_SUCCEEDED(result)) result = audctlGetTargetVolume(&value, target);
    if (R_SUCCEEDED(result) && direction) {
        value = std::clamp(value + direction, minimum, maximum);
        result = audctlSetTargetVolume(target, value);
    }
    if (R_SUCCEEDED(result) && maximum > minimum) {
        percent = 100 * (std::clamp(value, minimum, maximum) - minimum) / (maximum - minimum);
    }
    audctlExit();
    return result;
}

Result wifi(bool& enabled, int toggle) {
    Result result = nifmInitialize(NifmServiceType_System);
    if (R_FAILED(result)) return result;

    result = nifmIsWirelessCommunicationEnabled(&enabled);
    if (R_SUCCEEDED(result) && toggle) result = nifmSetWirelessCommunicationEnabled(!enabled);
    nifmExit();
    return result;
}
}

std::string readSystemSetting(SystemSetting setting) {
    switch (setting) {
    case SystemSetting::Brightness: {
        float value = 0;
        if (R_SUCCEEDED(brightness(value, 0))) return std::to_string(int(value * 100 + 0.5f)) + "%";
        break;
    }
    case SystemSetting::Volume: {
        int percent = 0;
        if (R_SUCCEEDED(volume(percent, 0))) return std::to_string(percent) + "%";
        break;
    }
    case SystemSetting::WiFi: {
        bool enabled = false;
        if (R_SUCCEEDED(wifi(enabled, 0))) return enabled ? "On" : "Off";
        break;
    }
    }
    return Unavailable;
}

Result adjustSystemSetting(SystemSetting setting, int direction) {
    switch (setting) {
    case SystemSetting::Brightness: {
        float value = 0;
        return brightness(value, direction);
    }
    case SystemSetting::Volume: {
        int percent = 0;
        return volume(percent, direction);
    }
    case SystemSetting::WiFi: {
        bool enabled = false;
        return wifi(enabled, direction);
    }
    }
    return MAKERESULT(Module_Libnx, LibnxError_BadInput);
}

std::string readNetworkStatus() {
    if (R_FAILED(nifmInitialize(NifmServiceType_User))) return Unavailable;

    NifmInternetConnectionType type{};
    NifmInternetConnectionStatus status{};
    u32 signal = 0;
    const Result result = nifmGetInternetConnectionStatus(&type, &signal, &status);
    std::string description = "Disconnected";
    if (R_SUCCEEDED(result)) {
        if (status != NifmInternetConnectionStatus_Connected) {
            description = "Connecting";
        } else if (type == NifmInternetConnectionType_Ethernet) {
            description = "Ethernet";
        } else if (type == NifmInternetConnectionType_WiFi) {
            NifmNetworkProfileData profile{};
            description = "Wi-Fi connected";
            if (R_SUCCEEDED(nifmGetCurrentNetworkProfile(&profile))) {
                const auto& network = profile.wireless_setting_data;
                if (network.ssid_len) {
                    description.assign(network.ssid, std::min<size_t>(network.ssid_len, sizeof(network.ssid) - 1));
                }
            }
            description += " / " + std::to_string(signal) + " of 3 bars";
        }
    }
    nifmExit();
    return description;
}

WiFiNetworks::~WiFiNetworks() {
    disconnectRequest();
    if (initialized) nifmExit();
}

Result WiFiNetworks::initialize() {
    if (initialized) return 0;
    Result result = nifmInitialize(NifmServiceType_Admin);
    initialized = R_SUCCEEDED(result);
    return result;
}

Result WiFiNetworks::list(std::vector<SavedWiFiProfile>& networks) {
    Result result = initialize();
    if (R_FAILED(result)) return result;
    networks.resize(64);
    s32 total = 0;
    const u8 userProfiles = BIT(0);
    auto* service = nifmGetServiceSession_GeneralService();
    serviceAssumeDomain(service);
    result = serviceDispatchInOut(service, 7, userProfiles, total,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
        .buffers = {{networks.data(), networks.size() * sizeof(SavedWiFiProfile)}},
    );
    networks.resize(R_SUCCEEDED(result) ? std::clamp<s32>(total, 0, networks.size()) : 0);
    std::erase_if(networks, [](const auto& network) {
        return network.connection_type != NifmInternetConnectionType_WiFi;
    });
    return result;
}

Result WiFiNetworks::connect(Uuid id) {
    Result result = initialize();
    if (R_FAILED(result)) return result;
    disconnectRequest();
    result = nifmCreateRequest(&request, true);
    if (R_SUCCEEDED(result)) {
        serviceAssumeDomain(&request.s);
        result = serviceDispatchIn(&request.s, 9, id);
    }
    if (R_SUCCEEDED(result)) result = nifmRequestSubmit(&request);
    if (R_FAILED(result)) disconnectRequest();
    return result;
}

void WiFiNetworks::disconnectRequest() {
    if (serviceIsActive(&request.s)) nifmRequestClose(&request);
    request = {};
}

std::string WiFiNetworks::requestStatus() {
    if (!serviceIsActive(&request.s)) return {};
    NifmRequestState state{};
    if (R_SUCCEEDED(nifmGetRequestState(&request, &state))) {
        if (state == NifmRequestState_OnHold) return "Connecting";
        if (state == NifmRequestState_Available) return "Connected";
    }
    return "Connection failed";
}

Result WiFiNetworks::current(NifmNetworkProfileData& profile) {
    Result result = initialize();
    if (R_FAILED(result)) return result;
    NifmInternetConnectionType type{};
    NifmInternetConnectionStatus status{};
    u32 signal{};
    result = nifmGetInternetConnectionStatus(&type, &signal, &status);
    if (R_FAILED(result)) return result;
    if (type != NifmInternetConnectionType_WiFi || status != NifmInternetConnectionStatus_Connected)
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);
    return nifmGetCurrentNetworkProfile(&profile);
}

Result WiFiNetworks::save(const NifmNetworkProfileData& profile, Uuid& id) {
    const Result result = initialize();
    return R_FAILED(result) ? result : nifmSetNetworkProfile(&profile, &id);
}
