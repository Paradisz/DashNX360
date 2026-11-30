#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

inline constexpr char ThemeDirectory[] = "sdmc:/switch/dashx360switch/themes";

struct ThemePackage {
    std::string filename;
    std::string name;
};

std::vector<ThemePackage> scanThemePackages();
std::vector<uint8_t> readThemeWallpaper(const std::string& filename, unsigned wallpaper);
