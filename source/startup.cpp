#include "startup.hpp"
#include "graphics.hpp"
#include "home_menu.hpp"
#include "sound.hpp"
#include "stb_image.h"
#include <cstdio>
#include <cstring>
#include <memory>

bool playStartup(Framebuffer& framebuffer, PadState& pad, Sound& sound, HomeMenu& home) {
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen("romfs:/startup.mjpg", "rb"), fclose);
    u32 count = 0;
    if (!file || fread(&count, sizeof(count), 1, file.get()) != 1 || count == 0 || count > 600) return true;

    std::vector<unsigned char> encoded;
    gfx::Picture picture;
    const auto rate = armGetSystemTickFreq();
    const auto start = armGetSystemTick();
    sound.play(Cue::Startup);
    bool running = true;
    bool finished = false;
    for (u32 index = 0; index < count;) {
        bool redraw = false;
        running = home.update(redraw);
        if (!running || home.gameInForeground()) break;
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_Plus)) break;

        const u64 current = (armGetSystemTick() - start) * 30 / rate;
        if (current < index) {
            svcSleepThread(2000000);
            continue;
        }

        u32 size;
        if (fread(&size, sizeof(size), 1, file.get()) != 1 || size == 0 || size > 256 * 1024) break;
        if (current > index && index + 1 < count) {
            if (fseek(file.get(), size, SEEK_CUR) != 0) break;
            ++index;
            continue;
        }
        encoded.resize(size);
        if (fread(encoded.data(), 1, size, file.get()) != size) break;
        int channels;
        auto* pixels = stbi_load_from_memory(encoded.data(), size, &picture.width, &picture.height, &channels, 4);
        if (!pixels) break;
        picture.pixels.resize(size_t(picture.width) * picture.height);
        memcpy(picture.pixels.data(), pixels, picture.pixels.size() * sizeof(gfx::Color));
        stbi_image_free(pixels);

        u32 stride;
        auto* destination = static_cast<u32*>(framebufferBegin(&framebuffer, &stride));
        if (!destination) break;
        gfx::begin(destination, stride);
        gfx::picture(0, 0, gfx::Width, gfx::Height, picture);
        framebufferEnd(&framebuffer);
        finished = ++index == count;
    }
    if (!finished) sound.stop(Cue::Startup);
    return running;
}
