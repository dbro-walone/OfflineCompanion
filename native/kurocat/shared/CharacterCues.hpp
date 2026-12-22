#pragma once
#include <algorithm>
#include <cmath>

namespace biped {
// Runtime-only state. All assets are optional; the pack contains no commands.
struct CharacterCues {
    float drink = 0;
    bool curious = false;
    int gaze = 0;
    double capUntil = 0, nextCap = 0;
    bool nearby = false;

    void update(double now, double idle, float radius, float eyeX, bool blocked) {
        // Hysteresis keeps eye textures stable at the center and near the head.
        if (std::abs(eyeX) < .16f) gaze = 0;
        if (std::abs(eyeX) > .31f) gaze = eyeX > 0 ? 1 : -1;
        const bool entering = !nearby && radius < 86;
        if (radius > 120) nearby = false;
        else if (entering) nearby = true;
        if (blocked) {
            capUntil = 0;
            curious = false;
            drink = 0;
            return;
        }
        if (entering && now >= nextCap) {
            capUntil = now + 1.8;
            nextCap = now + 6;
        }
        curious = now < capUntil || (idle >= 6 && idle < 8);
        // Reach, hold, lower. Re-entering the native input loop cancels immediately.
        drink = !curious && idle > 18 && idle < 22
            ? float(std::min({1., (idle-18)*1.6, (22-idle)*1.6})) : 0;
    }
};
}
