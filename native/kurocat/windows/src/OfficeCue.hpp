#pragma once
#include <algorithm>
#include <cmath>

// One optional visual beat. Click / key tails are allowed to settle before
// starting it. New input always interrupts an active beat on that same tick.
struct OfficeCue {
    enum Action : unsigned { None, Wave, Drink, Smile, Think, Rest, Focus };
    Action action = None;
    double requested = 0, started = -1;
    float smile = 0, focus = 0;

    void request(unsigned code, double now) {
        if (code < Wave || code > Focus) return;
        action = code == Rest ? None : static_cast<Action>(code);
        started = -1;
        if (action != None) requested = now;
    }

    // Source events also cover a quick tap released between two frames.
    // Keep pose weights so the existing rig can blend out continuously.
    void interrupt() { action = None; started = -1; }
    bool active() const { return action != None && started >= 0; }
    bool animating() const { return action != None || smile > 0 || focus > 0; }

    void step(double now, float dt, bool busy) {
        if (action != None) {
            if (started < 0) {
                if (now - requested > 1.25) action = None;
                else if (!busy) started = now;
            } else {
                const double duration = action == Wave ? 1.75 : action == Drink ? 4. : 1.6;
                if (busy || now - started >= duration) action = None;
            }
        }
        auto blend=[&](float& amount, Action which) {
            const float goal = active() && action == which ? 1.f : 0.f;
            amount += std::clamp(goal - amount, -dt * 7, dt * 5);
        };
        blend(smile, Smile);
        blend(focus, Focus);
    }
};
