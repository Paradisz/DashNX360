#include "title_override.hpp"

#include <array>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr auto ConfigPath = "sdmc:/atmosphere/config/override_config.ini";
constexpr auto ConfigDir = "sdmc:/atmosphere/config";
constexpr std::string_view Marker = "; DashX360 HOME reserved override slot ";
constexpr std::string_view DisabledId = "0000000000000000";
constexpr Result ConfigIoError = MAKERESULT(Module_Libnx, LibnxError_IoError);
constexpr Result ConfigUnavailable = MAKERESULT(Module_Libnx, LibnxError_BadInput);
constexpr long MaxConfigSize = 128 * 1024;

using ConfigFile = std::unique_ptr<FILE, decltype(&std::fclose)>;

std::string managedSection(char slot) {
    return std::string(Marker) + slot + "\n[hbl_config]\noverride_key_" + slot +
           "=!\noverride_address_space_" + slot + "=39_bit\nprogram_id_" + slot + "=";
}

Result readConfig(FILE* file, std::string& contents) {
    if (std::fseek(file, 0, SEEK_END) != 0) return ConfigIoError;
    const long size = std::ftell(file);
    if (size < 0 || size > MaxConfigSize || std::fseek(file, 0, SEEK_SET) != 0) return ConfigIoError;
    contents.resize(size);
    return std::fread(contents.data(), 1, contents.size(), file) == contents.size() ? 0 : ConfigIoError;
}

size_t managedIdOffset(std::string_view contents) {
    const size_t marker = contents.find(Marker);
    if (marker == contents.npos || marker + Marker.size() >= contents.size()) return contents.npos;

    const char slot = contents[marker + Marker.size()];
    if (slot < '1' || slot > '7' || (marker && contents[marker - 1] != '\n')) return contents.npos;
    const auto section = managedSection(slot);
    if (!contents.substr(marker).starts_with(section)) return contents.npos;

    const size_t offset = marker + section.size();
    const size_t end = offset + DisabledId.size();
    if (end >= contents.size() || contents[end] != '\n') return contents.npos;
    return offset;
}

char findUnusedSlot(const std::string& contents) {
    std::array<bool, 8> used{};
    size_t start = 0;
    while (start < contents.size()) {
        const size_t end = contents.find('\n', start);
        const auto line = std::string_view(contents).substr(start, end - start);
        const size_t keyStart = line.find_first_not_of(" \t\r");
        if (keyStart != line.npos) {
            const auto key = line.substr(keyStart);
            for (const std::string_view prefix : {"program_id_", "override_key_", "override_address_space_"}) {
                if (key.size() <= prefix.size() || strncasecmp(key.data(), prefix.data(), prefix.size()) != 0) continue;
                const char slot = key[prefix.size()];
                if (slot >= '1' && slot <= '7') used[slot - '0'] = true;
            }
        }
        if (end == contents.npos) break;
        start = end + 1;
    }
    for (int slot = 7; slot > 0; --slot) if (!used[slot]) return static_cast<char>('0' + slot);
    return '\0';
}

Result writeConfig(FILE* file, size_t offset, std::string_view text) {
    if (std::fseek(file, static_cast<long>(offset), SEEK_SET) != 0 ||
        std::fwrite(text.data(), 1, text.size(), file) != text.size() ||
        std::fflush(file) != 0 || fsync(fileno(file)) != 0) {
        return ConfigIoError;
    }
    return 0;
}
}

Result clearTitleOverride(u64* pendingTitle) {
    if (pendingTitle) *pendingTitle = 0;
    ConfigFile file(std::fopen(ConfigPath, "rb"), std::fclose);
    if (!file) return errno == ENOENT ? 0 : ConfigIoError;

    std::string contents;
    const Result result = readConfig(file.get(), contents);
    if (R_FAILED(result)) return result;
    const size_t offset = managedIdOffset(contents);
    if (offset == contents.npos) return contents.find(Marker) != contents.npos ? ConfigUnavailable : 0;
    const auto id = std::string_view(contents).substr(offset, DisabledId.size());
    if (id == DisabledId) return 0;

    if (pendingTitle) {
        const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), *pendingTitle, 16);
        if (error != std::errc{} || end != id.data() + id.size()) *pendingTitle = 0;
    }
    // Horizon may reject a write-open while the same file is still open for reading.
    file.reset();
    file.reset(std::fopen(ConfigPath, "r+b"));
    if (!file) return ConfigIoError;
    const Result cleared = writeConfig(file.get(), offset, DisabledId);
    if (R_SUCCEEDED(cleared) && pendingTitle) *pendingTitle = 0;
    return cleared;
}

Result armTitleOverride(u64 programId) {
    if (!programId) return ConfigUnavailable;
    if (mkdir(ConfigDir, 0755) != 0 && errno != EEXIST) return ConfigIoError;

    ConfigFile file(std::fopen(ConfigPath, "a+b"), std::fclose);
    if (!file) return ConfigIoError;
    std::string contents;
    Result result = readConfig(file.get(), contents);
    if (R_FAILED(result)) return result;
    size_t offset = managedIdOffset(contents);
    if (offset == contents.npos) {
        if (contents.find(Marker) != contents.npos) return ConfigUnavailable;
        const char slot = findUnusedSlot(contents);
        if (!slot) return ConfigUnavailable;
        const auto section = "\n\n" + managedSection(slot);
        result = writeConfig(file.get(), contents.size(), section + std::string(DisabledId) + "\n");
        if (R_FAILED(result)) return result;
        offset = contents.size() + section.size();
    }

    // Reopen without append mode so only our fixed-width program ID changes.
    file.reset();
    file.reset(std::fopen(ConfigPath, "r+b"));
    if (!file) return ConfigIoError;
    char title[17]{};
    std::snprintf(title, sizeof(title), "%016llX", static_cast<unsigned long long>(programId));
    return writeConfig(file.get(), offset, title);
}
