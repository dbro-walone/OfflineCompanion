#pragma once
#include <algorithm>
#include <cmath>

namespace companion {
enum class Action { None, Dodge, Nuzzle, Wave, Stretch };

struct Input {
    double now = 0, idle = 0;
    float x = 0, y = 0; // pointer relative to head in unrotated logical pixels
    bool blocked = false, stroked = false;
};

struct Pose {
    float shift = 0, tilt = 0, lift = 0, wave = 0, fold = 0, gaze = 0;
};

// Additive targets only. The native rig owns all velocities and settling.
class Motion {
    Action current = Action::None;
    double started = 0, previous = -1, dodgeAfter = 0, nuzzleAfter = 0, waveAfter = 0;
    float lastX = 0, distance = 0, direction = 1;
    bool waved = false, stretched = false, wasStroked = false;
    void start(Action a, double now) { current = a; started = now; }
public:
    Action action() const { return current; }
    bool active() const { return current != Action::None; }
    Pose update(const Input& in) {
        const double now = in.now, dt = now - previous;
        const float radius = std::hypot(in.x, in.y);
        const bool approaching = previous >= 0 && dt > 0 && dt < 0.12 &&
            distance > 82 && radius <= 82 && distance - radius > 580 * dt;
        const float away = lastX < 0 ? 1.f : -1.f;
        const bool touch = in.stroked && !wasStroked;
        wasStroked = in.stroked;
        lastX = in.x;
        distance = radius;
        previous = now;
        if (in.idle < 1) waved = stretched = false;
        if (in.blocked || dt < 0) {
            previous = -1;
            current = Action::None;
            return {};
        }
        if (in.idle < 1 && (current == Action::Wave || current == Action::Stretch))
            current = Action::None;
        if (touch && now >= nuzzleAfter && current != Action::Dodge) {
            start(Action::Nuzzle, now);
            direction = in.x < 0 ? -1.f : 1.f;
            nuzzleAfter = now + 3;
        } else if (approaching && now >= dodgeAfter && !in.stroked && !active()) {
            start(Action::Dodge, now);
            direction = away;
            dodgeAfter = now + 2.5;
        } else if (!active() && in.idle >= 12 && in.idle < 14 && !waved && now >= waveAfter) {
            start(Action::Wave, now);
            waved = true;
            waveAfter = now + 45;
        } else if (!active() && in.idle >= 26 && in.idle < 28 && !stretched) {
            start(Action::Stretch, now);
            stretched = true;
        }

        Pose p;
        if (!active()) return p;
        const float length = current == Action::Dodge ? 0.52f :
                             current == Action::Nuzzle ? 1.35f :
                             current == Action::Wave ? 1.75f : 2.2f;
        const float t = float(now - started) / length;
        if (t >= 1) { current = Action::None; return p; }
        constexpr float pi = 3.14159265f;
        const float u = std::sin(pi * t);
        switch (current) {
        case Action::Dodge:
            p.shift = direction * 22 * u;
            p.tilt = direction * 0.21f * u;
            p.lift = 7 * u;
            p.fold = 0.8f * u;
            break;
        case Action::Nuzzle:
            p.shift = direction * 11 * u;
            p.tilt = direction * u * (0.14f + 0.14f * std::sin(4*pi*t));
            p.lift = u * (7 + 3 * std::cos(4*pi*t));
            p.fold = 0.36f * u;
            break;
        case Action::Wave:
            p.wave = std::min(1.f, 2.2f*u*u) * (0.79f - 0.21f*std::cos(8*pi*t));
            p.tilt = -0.15f * u;
            p.lift = 5 * u;
            p.gaze = u;
            break;
        case Action::Stretch:
            p.shift = -6 * u*u;
            p.lift = 12 * u*u;
            p.tilt = 0.17f * u*u;
            p.fold = 0.48f * u;
            break;
        default: break;
        }
        return p;
    }
};
} // namespace companion
