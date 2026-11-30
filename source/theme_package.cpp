#include "theme_package.hpp"

#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <memory>
#include <string_view>
#include <sys/stat.h>

namespace {
constexpr unsigned BlockSize = 0x1000;
constexpr unsigned HashEntries = 0xaa;
constexpr unsigned EndBlock = 0xffffff;
constexpr unsigned MaxPackageSize = 32 * 1024 * 1024;
constexpr unsigned MaxWallpaperSize = 8 * 1024 * 1024;

unsigned bigEndian(const uint8_t* bytes, unsigned count) {
    unsigned value = 0;
    for (unsigned i = 0; i < count; ++i) value = (value << 8) | bytes[i];
    return value;
}

unsigned blockNumber(const uint8_t* bytes) {
    return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16);
}

struct Wallpaper {
    unsigned block = 0;
    unsigned size = 0;
    bool consecutive = false;
};

class PackageReader {
public:
    explicit PackageReader(const std::string& filename)
        : file(std::fopen((std::string(ThemeDirectory) + "/" + filename).c_str(), "rb"), std::fclose) {}

    bool readHeader() {
        if (!file || std::fseek(file.get(), 0, SEEK_END) != 0) return false;
        const long size = std::ftell(file.get());
        if (size < BlockSize || size > MaxPackageSize) return false;
        fileSize = size;

        std::array<uint8_t, 0x511> header{};
        if (!read(0, header.data(), header.size())) return false;
        const std::string_view magic(reinterpret_cast<const char*>(header.data()), 4);
        if ((magic != "LIVE" && magic != "PIRS" && magic != "CON ") ||
            bigEndian(header.data() + 0x344, 4) != 0x30000 || header[0x379] != 0x24) return false;

        const unsigned headerSize = bigEndian(header.data() + 0x340, 4);
        if (headerSize < header.size() || headerSize > fileSize) return false;
        firstHash = (headerSize + BlockSize - 1) & ~(BlockSize - 1);
        separation = header[0x37b];
        hashCopies = (separation & 1) ? 1 : 2;
        allocated = bigEndian(header.data() + 0x395, 4);
        if (!allocated || allocated > fileSize / BlockSize) return false;

        unsigned block = blockNumber(header.data() + 0x37e);
        const unsigned tableBlocks = header[0x37c] | (header[0x37d] << 8);
        if (!tableBlocks || tableBlocks > allocated) return false;
        for (unsigned page = 0; page < tableBlocks; ++page) {
            std::array<uint8_t, BlockSize> table{};
            if (block >= allocated || !read(dataOffset(block), table.data(), table.size())) return false;
            for (unsigned offset = 0; offset < table.size(); offset += 64) {
                const auto* entry = table.data() + offset;
                const unsigned length = entry[0x28] & 0x3f;
                if (!length) return wallpapers[0].size != 0 && readName(header.data() + 0x411);
                if ((entry[0x28] & 0x80) || length != 10 || entry[0x32] != 0xff || entry[0x33] != 0xff)
                    continue;
                const std::string_view label(reinterpret_cast<const char*>(entry), length);
                if (!label.starts_with("Wallpaper") || label.back() < '1' || label.back() > '4') continue;
                const auto bytes = bigEndian(entry + 0x34, 4);
                const unsigned first = blockNumber(entry + 0x2f);
                if (bytes > 0 && bytes <= MaxWallpaperSize && first < allocated &&
                    (bytes + BlockSize - 1) / BlockSize <= blockNumber(entry + 0x29)) {
                    wallpapers[label.back() - '1'] = {first, bytes, (entry[0x28] & 0x40) != 0};
                }
            }
            block = nextBlock(block);
        }
        return wallpapers[0].size != 0 && readName(header.data() + 0x411);
    }

    std::vector<uint8_t> wallpaper(unsigned index) {
        if (index >= wallpapers.size()) return {};
        const auto& image = wallpapers[index].size ? wallpapers[index] : wallpapers[0];
        std::vector<uint8_t> bytes(image.size);
        std::vector<bool> visited(allocated);
        unsigned block = image.block;
        for (unsigned offset = 0; offset < image.size; offset += BlockSize) {
            if (block >= allocated || visited[block] ||
                !read(dataOffset(block), bytes.data() + offset, std::min(BlockSize, image.size - offset))) return {};
            visited[block] = true;
            if (image.size - offset > BlockSize) block = image.consecutive ? block + 1 : nextBlock(block);
        }
        return bytes;
    }

    std::string name;

private:
    bool read(unsigned offset, void* output, size_t size) {
        return offset <= fileSize && size <= fileSize - offset && std::fseek(file.get(), offset, SEEK_SET) == 0 &&
               std::fread(output, 1, size, file.get()) == size;
    }

    unsigned dataOffset(unsigned block) const {
        const unsigned group = block / HashEntries;
        const unsigned hashBlocks = (group + 1 + (group != 0)) * hashCopies;
        return firstHash + (block + hashBlocks) * BlockSize;
    }

    unsigned nextBlock(unsigned block) {
        const unsigned group = block / HashEntries;
        unsigned table = group ? group * (HashEntries + hashCopies) + hashCopies : 0;
        if (hashCopies == 2) {
            unsigned copy = (separation >> 1) & 1;
            if (allocated > HashEntries) {
                const unsigned parent = HashEntries + hashCopies + copy;
                uint8_t status = 0;
                if (!read(firstHash + parent * BlockSize + group * 0x18 + 0x14, &status, 1)) return EndBlock;
                copy = (status >> 6) & 1;
            }
            table += copy;
        }
        uint8_t next[3]{};
        const unsigned offset = firstHash + table * BlockSize + (block % HashEntries) * 0x18 + 0x15;
        return read(offset, next, sizeof(next)) ? bigEndian(next, sizeof(next)) : EndBlock;
    }

    bool readName(const uint8_t* bytes) {
        for (unsigned offset = 0; offset < 0x100; offset += 2) {
            unsigned code = bigEndian(bytes + offset, 2);
            if (!code) break;
            if (code < 0x20 || (code >= 0xd800 && code <= 0xdfff)) code = '?';
            if (code < 0x80) name += static_cast<char>(code);
            else if (code < 0x800) {
                name += static_cast<char>(0xc0 | (code >> 6));
                name += static_cast<char>(0x80 | (code & 0x3f));
            } else {
                name += static_cast<char>(0xe0 | (code >> 12));
                name += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
                name += static_cast<char>(0x80 | (code & 0x3f));
            }
        }
        return true;
    }

    std::unique_ptr<FILE, decltype(&std::fclose)> file;
    std::array<Wallpaper, 4> wallpapers{};
    unsigned fileSize = 0, firstHash = 0, separation = 0, hashCopies = 0, allocated = 0;
};
}

std::vector<ThemePackage> scanThemePackages() {
    mkdir(ThemeDirectory, 0755);
    std::unique_ptr<DIR, decltype(&closedir)> directory(opendir(ThemeDirectory), closedir);
    std::vector<ThemePackage> packages;
    if (!directory) return packages;

    while (const auto* item = readdir(directory.get())) {
        const std::string filename = item->d_name;
        if (filename.empty() || filename.front() == '.' || filename.find_first_of("/\\\r\n") != filename.npos) continue;
        struct stat info{};
        if (stat((std::string(ThemeDirectory) + "/" + filename).c_str(), &info) != 0 || !S_ISREG(info.st_mode)) continue;
        PackageReader package(filename);
        if (package.readHeader()) packages.push_back({filename, package.name.empty() ? filename : package.name});
    }
    std::ranges::sort(packages, {}, &ThemePackage::filename);
    return packages;
}

std::vector<uint8_t> readThemeWallpaper(const std::string& filename, unsigned wallpaper) {
    PackageReader package(filename);
    return package.readHeader() ? package.wallpaper(wallpaper) : std::vector<uint8_t>{};
}
