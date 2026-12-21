#pragma once

#include "Rig.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace kuropad {
enum Key { South, East, West, North, LB, RB, LT, RT, LS, RS, View, Menu, Up, Down, Left, Right, Count };
constexpr std::uint32_t bit(Key key) { return 1u << key; }
constexpr bool left(Key k) {
    return k == LB || k == LT || k == LS || k == View || k >= Up;
}
constexpr const wchar_t* Labels[3][Count] = {
    {L"A",L"B",L"X",L"Y",L"LB",L"RB",L"LT",L"RT",L"LS",L"RS",L"View",L"Menu",L"▲",L"▼",L"◄",L"►"},
    {L"✕",L"○",L"□",L"△",L"L1",L"R1",L"L2",L"R2",L"L3",L"R3",L"Create",L"Options",L"▲",L"▼",L"◄",L"►"},
    {L"B",L"A",L"Y",L"X",L"L",L"R",L"ZL",L"ZR",L"LS",L"RS",L"-",L"+",L"▲",L"▼",L"◄",L"►"}
};
constexpr const char* Utf8Labels[3][Count] = {
    {"A","B","X","Y","LB","RB","LT","RT","LS","RS","View","Menu","▲","▼","◄","►"},
    {"✕","○","□","△","L1","R1","L2","R2","L3","R3","Create","Options","▲","▼","◄","►"},
    {"B","A","Y","X","L","R","ZL","ZR","LS","RS","-","+","▲","▼","◄","►"}
};
constexpr unsigned BadgeColors[3][4] = {
    {0x28724E,0xAA3F4B,0x3F68A2,0x9A6B17},
    {0x4E70AE,0xAD5269,0x8B5D91,0x428679},
    {0x4C4965,0x4C4965,0x4C4965,0x4C4965}
};
struct Input {
    std::uint32_t keys = 0;
    float x = 0, y = 0, lt = 0, rt = 0;
};
struct Device {
    std::string id;
    int recommendation = 1;
    Input input;
};
struct Preferences {
    int mode = 0; // Ask, Xbox, PlayStation, Switch Pro, off.
    int fallback = 0;
    std::unordered_map<std::string, int> devices;
    int choice(const Device& device) const {
        if (mode != 0) return mode == 4 ? 0 : mode;
        if (auto saved = devices.find(device.id); saved != devices.end()) return saved->second;
        return device.id.empty() ? fallback : 0;
    }
    void confirm(const std::string& id, int layout) {
        if (layout >= 1 && layout <= 3) { fallback = layout; devices[id] = layout; }
    }
    std::string serialized() const {
        std::string out;
        for (const auto& entry : devices) out += entry.first + ":" + char('0'+entry.second) + ",";
        return out;
    }
    void load(const std::string& value) {
        for (std::size_t start = 0, end; (end = value.find(',',start)) != std::string::npos; start = end+1) {
            const auto colon = value.rfind(':',end);
            if (colon == std::string::npos || colon < start || colon+2 != end) continue;
            const int layout = value[colon+1]-'0';
            if (layout >= 1 && layout <= 3) devices[value.substr(start,colon-start)] = layout;
        }
    }
};

inline int recommend(unsigned vendor) {
    return vendor == 0x054c ? 2 : vendor == 0x057e ? 3 : 1;
}
inline float stick(float value) {
    constexpr float deadzone = 0.16f;
    return std::copysign(std::clamp((std::abs(value)-deadzone)/(1-deadzone), 0.0f, 1.0f),value);
}

struct Pose {
    int layout = 0;
    std::uint32_t keys = 0;
    float x = 0, y = 0, leftLift = 0, rightLift = 0, recoil = 0;
    float recoilX = 0;
    std::array<float,Count> badges{};
    std::array<std::uint64_t,Count> order{};
    std::uint64_t nextOrder = 0;
    void update(const Input& input, int selected, float dt) {
        if (selected < 1 || selected > 3) { *this = {}; return; }
        layout = selected;
        auto pressed = input.keys;
        if (input.lt >= ((keys & bit(LT)) ? 0.40f : 0.55f)) pressed |= bit(LT);
        if (input.rt >= ((keys & bit(RT)) ? 0.40f : 0.55f)) pressed |= bit(RT);
        const auto edges = pressed & ~keys;
        const auto ease = [dt](float from, float to, float rate) {
            return from+(to-from)*(1-std::exp(-rate*dt));
        };
        x = ease(x,stick(input.x),13);
        y = ease(y,stick(input.y),13);
        int count = 0, leftCount = 0;
        for (int i = 0; i < Count; ++i) {
            const auto k = static_cast<Key>(i);
            if (i < Up && (pressed & bit(k))) { ++count; if (left(k)) ++leftCount; }
            if (edges & bit(k)) {
                order[i] = ++nextOrder;
                recoil = 1;
                recoilX = left(k) ? -1.0f : 1.0f;
            }
            badges[i] = ease(badges[i],(pressed & bit(k)) ? 1 : 0,(pressed & bit(k)) ? 32 : 12);
        }
        if (pressed & (bit(Up)|bit(Down)|bit(Left)|bit(Right))) { ++count; ++leftCount; }
        keys = pressed;
        if (!edges) recoil = ease(recoil,0,13);
        leftLift = ease(leftLift, count >= 2 || leftCount ? 1 : 0, 22);
        rightLift = ease(rightLift, count >= 2 || count > leftCount ? 1 : 0, 22);
    }
    float angle(float time) const {
        return std::sin(time*2.6f)*0.016f+(rightLift-leftLift)*0.075f+x*0.034f+recoilX*recoil*0.043f;
    }
    float boardY(float time) const {
        return kurorig::GamepadCenterY+std::sin(time*3.2f)*1.8f+y*1.2f+recoil*2.1f;
    }
    float scale() const { return 1 + recoil*0.023f; }
    std::array<int,2> newest(bool onLeft) const {
        std::array<int,2> result{-1,-1};
        auto prior = [&](int k,int other) {
            if (other < 0) return true;
            const auto held = keys & (1u<<k), otherHeld = keys & (1u<<other);
            if (!!held != !!otherHeld) return held != 0;
            return order[k] > order[other];
        };
        for (int k = 0; k < Count; ++k) {
            if (left(static_cast<Key>(k)) != onLeft || badges[k] < 0.035f) continue;
            if (prior(k,result[0])) { result[1] = result[0]; result[0] = k; }
            else if (prior(k,result[1])) result[1] = k;
        }
        return result;
    }
};

struct Point { float x, y; };
struct Board {
    Point center;
    float scale, cosine, sine;
    Board(const Pose& pose, float time, float seatX)
        : center{seatX,pose.boardY(time)}, scale(pose.scale()),
          cosine(std::cos(pose.angle(time))), sine(std::sin(pose.angle(time))) {}
    Point map(float x, float y) const {
        return {center.x+(x*cosine-y*sine)*scale,center.y+(x*sine+y*cosine)*scale};
    }
};
inline Point coil(float a) {
    constexpr float pi = 3.14159265359f;
    return {kurorig::GamepadTailHalfSpan*(1-a/(3*pi))+std::sin(a)*kurorig::GamepadTailRadiusX,
            -std::cos(a)*kurorig::GamepadTailRadiusY};
}
inline Point paw(const Board& board, const Pose& pose, bool onLeft, float lift, float seatX, float seatY) {
    const float sign = onLeft ? -1.0f : 1.0f;
    const int k = pose.newest(onLeft)[0];
    float x = sign*kurorig::GamepadPawX;
    float y = kurorig::GamepadPawY;
    if (k >= 0 && (pose.keys & (1u<<k))) {
        if (k == East || k == Left) x += sign*kurorig::GamepadPawStepX;
        if (k == West || k == Right || k == View || k == Menu) x -= sign*kurorig::GamepadPawStepX;
        if (k == South || k == Down || k == LS || k == RS) y += kurorig::GamepadPawStepY;
        if (k == North || k == Up || k == LT || k == RT) y -= kurorig::GamepadPawStepY;
    }
    const auto target = board.map(x,y);
    const float restX = seatX+sign*kurorig::GamepadPawRestX;
    const float restY = seatY+kurorig::GamepadPawRestY;
    return {restX+(target.x-restX)*lift,restY+(target.y-restY)*lift};
}
}
