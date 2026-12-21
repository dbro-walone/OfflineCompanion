#pragma once

#include "../../shared/Gamepad.hpp"
#include <array>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <linux/input.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <vector>

class LinuxGamepadInput {
    int fd = -1;
    bool joy = false;
    bool xboxCodes = false;
    double nextScan = 0;
    kuropad::Device device;
    std::array<unsigned char, ABS_CNT> axisMap{};
    std::array<unsigned short, KEY_MAX-BTN_MISC+1> buttonMap{};
    std::array<input_absinfo, ABS_CNT> axes{};
    std::array<bool, ABS_CNT> axisPresent{};
    std::array<bool, KEY_CNT> buttons{};

    int key(unsigned code) const {
        using namespace kuropad;
        switch (code) {
            case BTN_SOUTH: return South;
            case BTN_EAST: return East;
            case BTN_WEST: return xboxCodes ? North : West;
            case BTN_NORTH: return xboxCodes ? West : North;
            case BTN_TL: return LB;
            case BTN_TR: return RB;
            case BTN_TL2: return LT;
            case BTN_TR2: return RT;
            case BTN_THUMBL: return LS;
            case BTN_THUMBR: return RS;
            case BTN_SELECT: return View;
            case BTN_START: return Menu;
            case BTN_DPAD_UP: return Up;
            case BTN_DPAD_DOWN: return Down;
            case BTN_DPAD_LEFT: return Left;
            case BTN_DPAD_RIGHT: return Right;
            default: return -1;
        }
    }

    void clear() {
        if (fd >= 0) close(fd);
        fd = -1;
        device = {};
        axisPresent.fill(false);
        buttons.fill(false);
    }

    bool openDevice(const std::string& node, bool isJoy) {
        fd = open(("/dev/input/"+node).c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
        if (fd < 0) return false;
        joy = isJoy;
        unsigned vendor = 0, product = 0;
        if (joy) {
            if (ioctl(fd,JSIOCGAXMAP,axisMap.data()) < 0 || ioctl(fd,JSIOCGBTNMAP,buttonMap.data()) < 0) {
                clear();
                return false;
            }
            const std::string identity = "/sys/class/input/"+node+"/device/id/";
            std::ifstream(identity+"vendor") >> std::hex >> vendor;
            std::ifstream(identity+"product") >> std::hex >> product;
        } else {
            input_id id{};
            if (ioctl(fd,EVIOCGID,&id) < 0) { clear(); return false; }
            vendor = id.vendor;
            product = id.product;
            snapshot();
        }
        char model[128]{};
        if (joy) ioctl(fd,JSIOCGNAME(sizeof(model)-1),model);
        else ioctl(fd,EVIOCGNAME(sizeof(model)-1),model);
        const std::string name(model);
        xboxCodes = vendor == 0x045e || name.find("Xbox") != std::string::npos ||
                    name.find("X-Box") != std::string::npos;
        char identity[96];
        std::snprintf(identity,sizeof(identity),"%04x-%04x-%zx",vendor,product,
                      std::hash<std::string>{}(model));
        device.id = identity;
        device.recommendation = kuropad::recommend(vendor);
        return true;
    }

    void snapshot() {
        for (int code=0;code<ABS_CNT;++code) axisPresent[code] = ioctl(fd,EVIOCGABS(code),&axes[code]) >= 0;
        std::array<unsigned char,(KEY_CNT+7)/8> state{};
        if (ioctl(fd,EVIOCGKEY(state.size()),state.data()) >= 0) {
            for (unsigned code=0;code<KEY_CNT;++code) buttons[code] = (state[code/8]&(1u<<(code%8))) != 0;
        }
    }

    void scan() {
        DIR* dir = opendir("/sys/class/input");
        if (!dir) return;
        std::vector<std::string> evdev, joydev;
        while (const auto* entry = readdir(dir)) {
            std::string node = entry->d_name;
            if (node.rfind("js",0) == 0 && node.size() > 2) joydev.push_back(node);
            if (node.rfind("event",0) != 0) continue;
            std::string devnum;
            if (!(std::ifstream("/sys/class/input/"+node+"/dev") >> devnum)) continue;
            std::ifstream properties("/run/udev/data/c"+devnum);
            std::string property;
            while (std::getline(properties,property)) {
                if (property == "E:ID_INPUT_JOYSTICK=1") { evdev.push_back(node); break; }
            }
        }
        closedir(dir);
        std::sort(evdev.begin(),evdev.end());
        std::sort(joydev.begin(),joydev.end());
        for (const auto& node : evdev) if (openDevice(node,false)) return;
        for (const auto& node : joydev) if (openDevice(node,true)) return;
    }

    float normalized(int code, bool trigger = false) const {
        if (!axisPresent[code]) return 0;
        const auto& a = axes[code];
        if (a.maximum <= a.minimum) return 0;
        const auto t = (static_cast<float>(a.value)-a.minimum)/(static_cast<float>(a.maximum)-a.minimum);
        return trigger ? std::clamp(t,0.0f,1.0f) : std::clamp(t*2-1,-1.0f,1.0f);
    }

public:
    ~LinuxGamepadInput() { clear(); }
    LinuxGamepadInput() = default;
    LinuxGamepadInput(const LinuxGamepadInput&) = delete;
    LinuxGamepadInput& operator=(const LinuxGamepadInput&) = delete;

    const kuropad::Device& poll(double now, bool enabled) {
        if (!enabled) { clear(); nextScan = 0; return device; }
        if (fd < 0 && now >= nextScan) { nextScan=now+0.6; scan(); }
        if (fd < 0) return device;
        ssize_t readSize = 0;
        if (joy) {
            js_event event{};
            while ((readSize=read(fd,&event,sizeof(event))) == sizeof(event)) {
                const auto type = event.type & ~JS_EVENT_INIT;
                if (type == JS_EVENT_BUTTON && event.number < buttonMap.size() && buttonMap[event.number] < KEY_CNT)
                    buttons[buttonMap[event.number]] = event.value != 0;
                if (type == JS_EVENT_AXIS && event.number < axisMap.size() && axisMap[event.number] < ABS_CNT) {
                    const auto code = axisMap[event.number];
                    axisPresent[code] = true;
                    axes[code].minimum = -32767;
                    axes[code].maximum = 32767;
                    axes[code].value = event.value;
                }
            }
        } else {
            input_event event{};
            while ((readSize=read(fd,&event,sizeof(event))) == sizeof(event)) {
                if (event.type == EV_KEY && event.code < KEY_CNT) buttons[event.code] = event.value != 0;
                if (event.type == EV_ABS && event.code < ABS_CNT) axes[event.code].value = event.value;
                if (event.type == EV_SYN && event.code == SYN_DROPPED) snapshot();
            }
        }
        if (readSize >= 0 || (errno != EAGAIN && errno != EINTR)) { clear(); return device; }
        using namespace kuropad;
        Input input;
        for (unsigned code=BTN_MISC;code<KEY_CNT;++code) {
            if (!buttons[code]) continue;
            const int k = key(code);
            if (k >= 0) input.keys |= bit(static_cast<Key>(k));
        }
        if (buttons[KEY_RECORD]) input.keys |= bit(View);
        const float hatX = normalized(ABS_HAT0X), hatY = normalized(ABS_HAT0Y);
        if (hatX < -0.5f) input.keys |= bit(Left);
        if (hatX > 0.5f) input.keys |= bit(Right);
        if (hatY < -0.5f) input.keys |= bit(Up);
        if (hatY > 0.5f) input.keys |= bit(Down);
        input.x = normalized(ABS_X); input.y = normalized(ABS_Y);
        const auto rx = normalized(ABS_RX), ry = normalized(ABS_RY);
        if (rx*rx+ry*ry > input.x*input.x+input.y*input.y) { input.x = rx; input.y = ry; }
        const int lt = axisPresent[ABS_BRAKE] ? ABS_BRAKE : ABS_Z;
        const int rt = axisPresent[ABS_GAS] ? ABS_GAS : ABS_RZ;
        if (axisPresent[lt]) { input.lt = normalized(lt,true); input.keys &= ~bit(LT); }
        if (axisPresent[rt]) { input.rt = normalized(rt,true); input.keys &= ~bit(RT); }
        device.input = input;
        return device;
    }
};
