#pragma once

#include "graphics.hpp"
#include <switch.h>
#include <algorithm>
#include <cstdlib>
#include <optional>

struct TouchGesture {
    int startX, startY, x, y;
    bool swipe;
};

class TouchInput {
public:
    void cancel() {
        tracking = false;
        waitForRelease = true;
    }

    std::optional<TouchGesture> poll() {
        HidTouchScreenState state{};
        if (!hidGetTouchScreenStates(&state, 1)) return {};
        if (state.count > 1) {
            cancel();
            return {};
        }
        if (state.count == 0) {
            waitForRelease = false;
            if (!tracking) return {};
            tracking = false;
            const int distance = std::max(std::abs(gesture.x - gesture.startX), std::abs(gesture.y - gesture.startY));
            if (distance < 18) {
                if (moved) return {};
                gesture.x = gesture.startX;
                gesture.y = gesture.startY;
            } else {
                if (distance < 36) return {};
                gesture.swipe = true;
            }
            return gesture;
        }
        if (waitForRelease) return {};
        const auto& finger = state.touches[0];
        const int x = int(std::min(finger.x, 1279u) * gfx::Width / 1280);
        const int y = int(std::min(finger.y, 719u) * gfx::Height / 720);
        if (!tracking) {
            tracking = true;
            moved = false;
            id = finger.finger_id;
            gesture = {x, y, x, y, false};
        } else if (id == finger.finger_id) {
            gesture.x = x;
            gesture.y = y;
            moved |= std::abs(x - gesture.startX) >= 18 || std::abs(y - gesture.startY) >= 18;
        } else {
            cancel();
        }
        return {};
    }

private:
    TouchGesture gesture{};
    u32 id = 0;
    bool tracking = false;
    bool moved = false;
    bool waitForRelease = true;
};
