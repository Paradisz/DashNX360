#include "graphics.hpp"
#include <switch.h>
#include <algorithm>
#include <unordered_map>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace gfx {
namespace {
struct Glyph {
    std::vector<uint8_t> alpha;
    int width, height, left, top, advance;
};
stbtt_fontinfo font{};
std::unordered_map<uint64_t, Glyph> glyphs;
uint32_t* canvas;
unsigned pitch;

const Glyph& getGlyph(int size, uint32_t codepoint) {
    const uint64_t key = (uint64_t(size) << 32) | codepoint;
    if (const auto found = glyphs.find(key); found != glyphs.end()) return found->second;
    const float scale = stbtt_ScaleForPixelHeight(&font, size);
    int index = stbtt_FindGlyphIndex(&font, codepoint);
    if (!index) index = stbtt_FindGlyphIndex(&font, '?');
    Glyph glyph{};
    int advance, bearing;
    stbtt_GetGlyphHMetrics(&font, index, &advance, &bearing);
    glyph.advance = int(advance * scale + 0.5f);
    auto* bitmap = stbtt_GetGlyphBitmap(&font, scale, scale, index,
                                       &glyph.width, &glyph.height, &glyph.left, &glyph.top);
    if (bitmap) {
        glyph.alpha.assign(bitmap, bitmap + glyph.width * glyph.height);
        stbtt_FreeBitmap(bitmap, nullptr);
    }
    if (glyphs.size() >= 2048) glyphs.clear();
    return glyphs.emplace(key, std::move(glyph)).first->second;
}

int drawGlyph(int x, int baseline, const Glyph& glyph, Color color) {
    const int left = x + glyph.left;
    const int top = baseline + glyph.top;
    if (glyph.alpha.empty()) return x + glyph.advance;
    for (int y = std::max(0, -top); y < std::min(glyph.height, Height - top); ++y) {
        for (int column = std::max(0, -left); column < std::min(glyph.width, Width - left); ++column) {
            const unsigned a = glyph.alpha[y * glyph.width + column];
            if (!a) continue;
            auto& dest = canvas[(top + y) * pitch + left + column];
            const unsigned inverse = 255 - a;
            const unsigned rb = (((color & 0xff00ff) * a + (dest & 0xff00ff) * inverse) >> 8) & 0xff00ff;
            const unsigned g = (((color & 0xff00) * a + (dest & 0xff00) * inverse) >> 8) & 0xff00;
            dest = a == 255 ? color : 0xff000000 | rb | g;
        }
    }
    return x + glyph.advance;
}
}

bool initialize() {
    if (R_FAILED(plInitialize(PlServiceType_User))) return false;
    PlFontData data{};
    if (R_SUCCEEDED(plGetSharedFontByType(&data, PlSharedFontType_Standard)) &&
        stbtt_InitFont(&font, static_cast<const unsigned char*>(data.address), 0)) return true;
    plExit();
    return false;
}

void begin(uint32_t* pixels, unsigned strideBytes) {
    canvas = pixels;
    pitch = strideBytes / sizeof(*pixels);
}

void rect(int x, int y, int width, int height, Color color) {
    const int left = std::max(x, 0);
    const int right = std::min(x + width, Width);
    if (left >= right) return;
    for (int line = std::max(y, 0); line < std::min(y + height, Height); ++line) {
        std::fill(canvas + line * pitch + left, canvas + line * pitch + right, color);
    }
}

void outline(int x, int y, int width, int height, Color color, int thickness) {
    rect(x, y, width, thickness, color);
    rect(x, y + height - thickness, width, thickness, color);
    rect(x, y, thickness, height, color);
    rect(x + width - thickness, y, thickness, height, color);
}

void text(int x, int baseline, int size, std::string_view label, Color color, int width) {
    const int right = x + width;
    const int ellipsisWidth = getGlyph(size, '.').advance * 3;
    while (!label.empty()) {
        unsigned char bytes[5]{};
        std::copy_n(label.data(), std::min<size_t>(4, label.size()), bytes);
        uint32_t codepoint = '?';
        const auto length = decode_utf8(&codepoint, bytes);
        label.remove_prefix(length > 0 && size_t(length) <= label.size() ? length : 1);
        if (length < 0 || codepoint < 32) codepoint = '?';
        const auto& glyph = getGlyph(size, codepoint);
        if (x + glyph.advance + (label.empty() ? 0 : ellipsisWidth) > right) {
            if (x + ellipsisWidth <= right) {
                const auto& dot = getGlyph(size, '.');
                for (int i = 0; i < 3; ++i) x = drawGlyph(x, baseline, dot, color);
            }
            break;
        }
        x = drawGlyph(x, baseline, glyph, color);
    }
}

void icon(int x, int y, const std::vector<uint32_t>& image) {
    constexpr int side = 64;
    if (image.size() != side * side) return;
    const int start = std::max(x, 0);
    const int end = std::min(x + side, Width);
    if (start >= end) return;
    for (int line = std::max(y, 0); line < std::min(y + side, Height); ++line) {
        std::copy_n(image.data() + (line - y) * side + start - x, end - start,
                    canvas + line * pitch + start);
    }
}
}

#include <cstdio>
#include <cstring>
#include <string>
#include "stb_image.h"

namespace gfx {
namespace {
Color blend(Color foreground, Color background, unsigned alpha) {
    if (alpha == 255) return foreground | 0xff000000;
    if (alpha == 0) return background;
    const unsigned inverse = 256 - alpha;
    const unsigned rb = (((foreground & 0xff00ff) * alpha +
                          (background & 0xff00ff) * inverse) >> 8) & 0xff00ff;
    const unsigned g = (((foreground & 0xff00) * alpha +
                         (background & 0xff00) * inverse) >> 8) & 0xff00;
    return 0xff000000 | rb | g;
}
}

const Picture& loadPicture(const char* name) {
    static std::unordered_map<std::string, Picture> cache;
    if (auto found = cache.find(name); found != cache.end()) return found->second;
    Picture asset;
    const std::string path = std::string("romfs:/") + name;
    if (FILE* file = fopen(path.c_str(), "rb")) {
        if (fseek(file, 0, SEEK_END) == 0) {
            const long size = ftell(file);
            if (size > 0 && size <= 2 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0) {
                std::vector<unsigned char> encoded(size);
                if (fread(encoded.data(), 1, encoded.size(), file) == encoded.size()) {
                    int channels;
                    auto* pixels = stbi_load_from_memory(encoded.data(), encoded.size(), &asset.width,
                                                         &asset.height, &channels, 4);
                    if (pixels) {
                        asset.pixels.resize(size_t(asset.width) * asset.height);
                        std::memcpy(asset.pixels.data(), pixels, asset.pixels.size() * sizeof(Color));
                        stbi_image_free(pixels);
                    }
                }
            }
        }
        fclose(file);
    }
    return cache.emplace(name, std::move(asset)).first->second;
}

void picture(int x, int y, int width, int height, const Picture& source, bool fill) {
    if (source.pixels.empty() || width <= 0 || height <= 0) return;
    int sampleWidth = source.width, sampleHeight = source.height;
    if (fill) {
        sampleWidth = std::min(source.width, std::max(1, source.height * width / height));
        sampleHeight = std::min(source.height, std::max(1, source.width * height / width));
    } else {
        const int fitWidth = std::min(width, std::max(1, height * source.width / source.height));
        const int fitHeight = std::min(height, std::max(1, width * source.height / source.width));
        x += (width - fitWidth) / 2;
        y += (height - fitHeight) / 2;
        width = fitWidth;
        height = fitHeight;
    }
    for (int row = std::max(y, 0); row < std::min(y + height, Height); ++row) {
        const int gy = (source.height - sampleHeight) / 2 + (row - y) * sampleHeight / height;
        for (int column = std::max(x, 0); column < std::min(x + width, Width); ++column) {
            const int gx = (source.width - sampleWidth) / 2 + (column - x) * sampleWidth / width;
            const Color color = source.pixels[gy * source.width + gx];
            auto& destination = canvas[row * pitch + column];
            destination = blend(color, destination, color >> 24);
        }
    }
}

void shade(int x, int y, int width, int height, Color color, unsigned alpha) {
    for (int row = std::max(y, 0); row < std::min(y + height, Height); ++row) {
        for (int col = std::max(x, 0); col < std::min(x + width, Width); ++col) {
            auto& destination = canvas[row * pitch + col];
            destination = blend(color, destination, alpha);
        }
    }
}
}
