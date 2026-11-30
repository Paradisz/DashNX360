#include "graphics.hpp"
#include <switch.h>
#include <algorithm>
#include <array>
#include <unordered_map>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace gfx {
namespace {
struct Glyph {
    std::vector<uint8_t> alpha;
    int width, height, left, top, advance;
};
std::array<stbtt_fontinfo, PlSharedFontType_Total> fonts{};
size_t fontCount = 0;
std::unordered_map<uint64_t, Glyph> glyphs;
uint32_t* canvas;
unsigned pitch;

const Glyph& getGlyph(int size, uint32_t codepoint) {
    const uint64_t key = (uint64_t(size) << 32) | codepoint;
    if (const auto found = glyphs.find(key); found != glyphs.end()) return found->second;
    const auto* font = &fonts.front();
    int index = 0;
    for (size_t i = 0; i < fontCount; ++i) {
        index = stbtt_FindGlyphIndex(&fonts[i], codepoint);
        if (index) {
            font = &fonts[i];
            break;
        }
    }
    if (!index) index = stbtt_FindGlyphIndex(font, '?');
    const float scale = stbtt_ScaleForPixelHeight(font, size);
    Glyph glyph{};
    int advance, bearing;
    stbtt_GetGlyphHMetrics(font, index, &advance, &bearing);
    glyph.advance = int(advance * scale + 0.5f);
    auto* bitmap = stbtt_GetGlyphBitmap(font, scale, scale, index,
                                       &glyph.width, &glyph.height, &glyph.left, &glyph.top);
    if (bitmap) {
        glyph.alpha.assign(bitmap, bitmap + glyph.width * glyph.height);
        stbtt_FreeBitmap(bitmap, nullptr);
    }
    if (glyphs.size() >= 2048) glyphs.clear();
    return glyphs.emplace(key, std::move(glyph)).first->second;
}

void blendGlyphPixel(Color& dest, Color color, unsigned a) {
    const unsigned inverse = 255 - a;
    const unsigned rb = (((color & 0xff00ff) * a + (dest & 0xff00ff) * inverse) >> 8) & 0xff00ff;
    const unsigned g = (((color & 0xff00) * a + (dest & 0xff00) * inverse) >> 8) & 0xff00;
    dest = a == 255 ? color : 0xff000000 | rb | g;
}

int drawGlyph(int x, int baseline, const Glyph& glyph, Color color, int right) {
    const int left = x + glyph.left;
    const int top = baseline + glyph.top;
    if (glyph.alpha.empty()) return x + glyph.advance;
    for (int y = std::max(0, -top); y < std::min(glyph.height, Height - top); ++y) {
        for (int column = std::max(0, -left); column < std::min(glyph.width, std::min(right, Width) - left); ++column) {
            const unsigned a = glyph.alpha[y * glyph.width + column];
            if (!a) continue;
            auto& dest = canvas[(top + y) * pitch + left + column];
            blendGlyphPixel(dest, color, a);
        }
    }
    return x + glyph.advance;
}
}

bool initialize() {
    if (R_FAILED(plInitialize(PlServiceType_User))) return false;
    u64 language = 0;
    if (R_SUCCEEDED(setInitialize())) {
        setGetSystemLanguage(&language);
        setExit();
    }
    std::array<PlFontData, PlSharedFontType_Total> ordered{};
    s32 count = 0;
    std::array<bool, PlSharedFontType_Total> loaded{};
    fontCount = 0;
    const auto addFont = [&](const PlFontData& data) {
        if (data.type < loaded.size() && !loaded[data.type] && data.address &&
            stbtt_InitFont(&fonts[fontCount], static_cast<const unsigned char*>(data.address), 0)) {
            loaded[data.type] = true;
            ++fontCount;
        }
    };
    if (language && R_SUCCEEDED(plGetSharedFont(language, ordered.data(), ordered.size(), &count))) {
        for (s32 i = 0; i < std::clamp(count, 0, s32(ordered.size())); ++i) addFont(ordered[i]);
    }
    for (unsigned type = 0; type < loaded.size(); ++type) {
        PlFontData data{};
        if (!loaded[type] && R_SUCCEEDED(plGetSharedFontByType(&data, static_cast<PlSharedFontType>(type)))) addFont(data);
    }
    glyphs.clear();
    if (fontCount) return true;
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

namespace {
uint32_t nextCodepoint(std::string_view& label) {
    unsigned char bytes[5]{};
    std::copy_n(label.data(), std::min<size_t>(4, label.size()), bytes);
    uint32_t codepoint = 0;
    const auto length = decode_utf8(&codepoint, bytes);
    const bool valid = length > 0 && size_t(length) <= label.size();
    label.remove_prefix(valid ? size_t(length) : 1);
    if (!valid || (codepoint >= 0xd800 && codepoint <= 0xdfff)) return 0xfffd;
    if (codepoint < 32 || (codepoint >= 0x7f && codepoint <= 0x9f)) return ' ';
    if (codepoint == 0xfeff || codepoint == 0x200b || codepoint == 0x200d ||
        codepoint == 0xfe0e || codepoint == 0xfe0f) return 0;
    return codepoint;
}
}

void text(int x, int baseline, int size, std::string_view label, Color color, int width) {
    if (width <= 0) return;
    const int right = x + width;
    const int dotWidth = getGlyph(size, '.').advance;
    int measured = 0;
    for (auto remaining = label; !remaining.empty() && measured <= width;) {
        if (const auto codepoint = nextCodepoint(remaining)) measured += getGlyph(size, codepoint).advance;
    }
    const bool truncated = measured > width;
    const int textRight = truncated ? right - dotWidth * 3 : right;
    while (!label.empty()) {
        const auto codepoint = nextCodepoint(label);
        if (!codepoint) continue;
        const auto& glyph = getGlyph(size, codepoint);
        if (x + glyph.advance > textRight) break;
        x = drawGlyph(x, baseline, glyph, color, textRight);
    }
    if (truncated && x <= textRight) {
        const auto& dot = getGlyph(size, '.');
        for (int i = 0; i < 3; ++i) x = drawGlyph(x, baseline, dot, color, right);
    }
}

void verticalText(int x, int center, int size, std::string_view label, Color color) {
    int advance = 0;
    for (auto remaining = label; !remaining.empty();) {
        if (const auto codepoint = nextCodepoint(remaining)) advance += getGlyph(size, codepoint).advance;
    }
    int pen = center - advance / 2;
    while (!label.empty()) {
        const auto codepoint = nextCodepoint(label);
        if (!codepoint) continue;
        const auto& glyph = getGlyph(size, codepoint);
        for (int row = 0; row < glyph.height; ++row) {
            const int px = x - glyph.top - row;
            if (px < 0 || px >= Width) continue;
            for (int column = 0; column < glyph.width; ++column) {
                const int py = pen + glyph.left + column;
                if (py < 0 || py >= Height) continue;
                const unsigned alpha = glyph.alpha[row * glyph.width + column];
                if (alpha) blendGlyphPixel(canvas[py * pitch + px], color, alpha);
            }
        }
        pen += glyph.advance;
    }
}

void icon(int x, int y, const std::vector<uint32_t>& image, int size) {
    constexpr int sourceSide = 64;
    if (image.size() != sourceSide * sourceSide || size <= 0) return;
    const int start = std::max(x, 0);
    const int end = std::min(x + size, Width);
    if (start >= end) return;
    for (int line = std::max(y, 0); line < std::min(y + size, Height); ++line) {
        const auto* source = image.data() + ((line - y) * sourceSide / size) * sourceSide;
        auto* dest = canvas + line * pitch;
        if (size == sourceSide) std::copy_n(source + start - x, end - start, dest + start);
        else for (int column = start; column < end; ++column) dest[column] = source[(column - x) * sourceSide / size];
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
