#pragma once
#include <switch.h>

class Sound;
class HomeMenu;

bool playStartup(Framebuffer& framebuffer, PadState& pad, Sound& sound, HomeMenu& home);
