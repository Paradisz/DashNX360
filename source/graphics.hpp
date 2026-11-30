#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace gfx {
constexpr int Width = 960;
constexpr int Height = 540;
using Color = uint32_t;
constexpr Color rgb(unsigned hex) {
    return 0xff000000u | ((hex & 255) << 16) | (hex & 0xff00) | ((hex >> 16) & 255);
}
bool initialize();
void begin(uint32_t* pixels, unsigned strideBytes);
void rect(int x, int y, int width, int height, Color color);
void outline(int x, int y, int width, int height, Color color, int thickness);
void text(int x, int baseline, int size, std::string_view label, Color color, int width = Width);
void verticalText(int x, int center, int size, std::string_view label, Color color);
void icon(int x, int y, const std::vector<uint32_t>& image, int size = 64);
}

namespace gfx {
struct Picture {
    int width = 0, height = 0;
    std::vector<Color> pixels;
};
const Picture& loadPicture(const char* name);
void picture(int x, int y, int width, int height, const Picture& source, bool fill = true);
void shade(int x, int y, int width, int height, Color color, unsigned alpha);
}
