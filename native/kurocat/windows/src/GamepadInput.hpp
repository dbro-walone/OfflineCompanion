#pragma once

#include "../../shared/Gamepad.hpp"
#include <windows.h>
#include <xinput.h>
#include <hidsdi.h>
#include <cstdio>
#include <cwctype>
#include <vector>

class WindowsGamepadInput {
    struct Activity {
        kuropad::Input reference;
        std::uint32_t keys = 0;
        std::uint64_t order = 0;

        void record(const kuropad::Input& input, std::uint64_t& clock) {
            const bool pressed = (input.keys & ~keys) != 0;
            keys = input.keys;
            // Ignore centered stick drift and small trigger noise. Compare with the
            // last meaningful position so gradual motion is still detected.
            const float x = kuropad::stick(input.x), y = kuropad::stick(input.y);
            const bool moved = (x != 0 || y != 0) && std::hypot(x-reference.x,y-reference.y) > 0.09f;
            const bool triggered = (input.lt >= 0.20f && std::abs(input.lt-reference.lt) > 0.10f) ||
                                   (input.rt >= 0.20f && std::abs(input.rt-reference.rt) > 0.10f);
            if (pressed || moved || triggered) {
                order = ++clock;
                reference = {0,x,y,input.lt,input.rt};
            }
            if (x == 0 && y == 0) reference.x = reference.y = 0;
            if (input.lt < 0.12f) reference.lt = 0;
            if (input.rt < 0.12f) reference.rt = 0;
        }
    };

    struct HidDevice {
        Activity activity;
        kuropad::Device device;
        unsigned vendor = 0;
        std::vector<BYTE> preparsed;
        std::vector<HIDP_BUTTON_CAPS> buttons;
        std::vector<HIDP_VALUE_CAPS> values;
        std::vector<USAGE> usageBuffer;
        USHORT reportBytes = 0;
        float axes[6]{};
        bool present[6]{};
        std::uint32_t hat = 0;
        std::array<std::uint32_t,256> reportKeys{};
        bool reportIDs = false;

        PHIDP_PREPARSED_DATA data() {
            return reinterpret_cast<PHIDP_PREPARSED_DATA>(preparsed.data());
        }
    };
    std::unordered_map<HANDLE,HidDevice> hid;
    HANDLE activeHid = nullptr;
    DWORD activeSlot = XUSER_MAX_COUNT;
    std::array<Activity,XUSER_MAX_COUNT> slotActivity{};
    std::uint64_t activityClock = 0;
    double nextScan = 0;
    std::vector<kuropad::Device> xinputHints;

    static DWORD (WINAPI* xinput())(DWORD,XINPUT_STATE*) {
        using GetState = DWORD (WINAPI*)(DWORD,XINPUT_STATE*);
        static const auto get = []() -> GetState {
            for (const auto* name : {L"xinput1_4.dll",L"xinput9_1_0.dll",L"xinput1_3.dll"}) {
                HMODULE module = LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
                if (!module) {
                    wchar_t system[MAX_PATH]{};
                    const auto chars = GetSystemDirectoryW(system,MAX_PATH);
                    if (chars > 0 && chars < MAX_PATH) module = LoadLibraryW((std::wstring(system)+L"\\"+name).c_str());
                }
                if (!module) continue;
                const auto proc = GetProcAddress(module,"XInputGetState");
                if (proc) return reinterpret_cast<GetState>(proc);
                FreeLibrary(module);
            }
            return nullptr;
        }();
        return get;
    }

    bool addHid(HANDLE handle, bool collectHints = false) {
        if (hid.find(handle) != hid.end()) return true;
        RID_DEVICE_INFO info{};
        info.cbSize = sizeof(info);
        UINT len = sizeof(info);
        if (GetRawInputDeviceInfoW(handle,RIDI_DEVICEINFO,&info,&len) == UINT(-1) || info.dwType != RIM_TYPEHID ||
            info.hid.usUsagePage != 1 || (info.hid.usUsage != 4 && info.hid.usUsage != 5)) return false;
        len = 0;
        if (GetRawInputDeviceInfoW(handle,RIDI_DEVICENAME,nullptr,&len) == UINT(-1) || !len) return false;
        std::wstring path(len,L'\0');
        if (GetRawInputDeviceInfoW(handle,RIDI_DEVICENAME,path.data(),&len) == UINT(-1)) return false;
        for (auto& c : path) c = static_cast<wchar_t>(std::towupper(c));
        HidDevice state;
        state.vendor = info.hid.dwVendorId;
        char id[96];
        std::snprintf(id,sizeof(id),"%04x-%04x-%zx",static_cast<unsigned>(info.hid.dwVendorId),
                      static_cast<unsigned>(info.hid.dwProductId),std::hash<std::wstring>{}(path));
        state.device.id = id;
        state.device.recommendation = kuropad::recommend(state.vendor);
        if (path.find(L"IG_") != std::wstring::npos && xinput()) {
            if (collectHints) xinputHints.push_back(state.device);
            return false;
        }
        len = 0;
        if (GetRawInputDeviceInfoW(handle,RIDI_PREPARSEDDATA,nullptr,&len) == UINT(-1) || !len) return false;
        state.preparsed.resize(len);
        if (GetRawInputDeviceInfoW(handle,RIDI_PREPARSEDDATA,state.preparsed.data(),&len) == UINT(-1)) return false;
        HIDP_CAPS caps{};
        if (HidP_GetCaps(state.data(),&caps) != HIDP_STATUS_SUCCESS) return false;
        state.reportBytes = caps.InputReportByteLength;
        USHORT n = caps.NumberInputButtonCaps;
        state.buttons.resize(n);
        if (n && HidP_GetButtonCaps(HidP_Input,state.buttons.data(),&n,state.data()) != HIDP_STATUS_SUCCESS) n = 0;
        state.buttons.resize(n);
        n = caps.NumberInputValueCaps;
        state.values.resize(n);
        if (n && HidP_GetValueCaps(HidP_Input,state.values.data(),&n,state.data()) != HIDP_STATUS_SUCCESS) n = 0;
        state.values.resize(n);
        state.usageBuffer.resize(HidP_MaxUsageListLength(HidP_Input,0x09,state.data()));
        for (const auto& cap : state.buttons) state.reportIDs |= cap.ReportID != 0;
        for (const auto& cap : state.values) state.reportIDs |= cap.ReportID != 0;
        hid.emplace(handle,std::move(state));
        return true;
    }

    static std::uint32_t button(USAGE number,unsigned vendor) {
        using namespace kuropad;
        if (vendor == 0x054c) {
            constexpr Key physical[] = {West,South,East,North,LB,RB,LT,RT,View,Menu,LS,RS};
            return number >= 1 && number <= 12 ? bit(physical[number-1]) : 0;
        }
        constexpr Key physical[] = {South,East,West,North,LB,RB,LT,RT,View,Menu,LS,RS};
        return number >= 1 && number <= 12 ? bit(physical[number-1]) : 0;
    }

    static void report(HidDevice& hid, char* data, ULONG length) {
        using namespace kuropad;
        // HidP requires the descriptor length, including its Report ID byte.
        // Accept trailing padding while rejecting truncated reports.
        if (!hid.reportBytes || length < hid.reportBytes) return;
        length = hid.reportBytes;
        const auto reportID = hid.reportIDs ? static_cast<unsigned char>(data[0]) : 0;
        std::uint32_t keys = 0;
        for (const auto& cap : hid.buttons) {
            if (cap.ReportID != reportID || cap.UsagePage != 0x09 || hid.usageBuffer.empty()) continue;
            ULONG count = static_cast<ULONG>(hid.usageBuffer.size());
            if (HidP_GetUsages(HidP_Input,cap.UsagePage,cap.LinkCollection,hid.usageBuffer.data(),
                              &count,hid.data(),data,length) != HIDP_STATUS_SUCCESS) continue;
            for (ULONG i=0;i<count;++i) keys |= button(hid.usageBuffer[i],hid.vendor);
        }
        hid.reportKeys[reportID] = keys;
        for (const auto& cap : hid.values) {
            if (cap.ReportID != reportID || cap.UsagePage != 1) continue;
            const USAGE lo = cap.IsRange ? cap.Range.UsageMin : cap.NotRange.Usage;
            const USAGE hi = cap.IsRange ? cap.Range.UsageMax : cap.NotRange.Usage;
            for (USAGE usage=std::max<USAGE>(0x30,lo);usage<=std::min<USAGE>(0x39,hi);++usage) {
                ULONG value = 0;
                if (HidP_GetUsageValue(HidP_Input,cap.UsagePage,cap.LinkCollection,usage,&value,hid.data(),
                                       data,length) != HIDP_STATUS_SUCCESS) continue;
                LONG raw = static_cast<LONG>(value);
                if (cap.LogicalMin < 0 && cap.BitSize > 0 && cap.BitSize < 32 && (value & (1u<<(cap.BitSize-1)))) {
                    raw = static_cast<LONG>(value | (~0u<<cap.BitSize));
                }
                if (usage == 0x39) {
                    const int direction = raw-cap.LogicalMin;
                    static constexpr std::uint32_t hat[] = {bit(Up),bit(Up)|bit(Right),bit(Right),
                        bit(Right)|bit(Down),bit(Down),bit(Down)|bit(Left),bit(Left),bit(Left)|bit(Up)};
                    hid.hat = direction >= 0 && direction < 8 && raw <= cap.LogicalMax ? hat[direction] : 0;
                } else if (usage <= 0x35 && cap.LogicalMax > cap.LogicalMin) {
                    auto idx = usage-0x30;
                    hid.axes[idx] = std::clamp((static_cast<float>(raw)-cap.LogicalMin)/
                                         (static_cast<float>(cap.LogicalMax)-cap.LogicalMin),0.0f,1.0f);
                    hid.present[idx] = true;
                }
            }
        }
        Input input;
        input.keys = hid.hat;
        for (const auto value : hid.reportKeys) input.keys |= value;
        auto axis = [&](int idx) { return hid.present[idx] ? hid.axes[idx]*2-1 : 0.0f; };
        const bool sony = hid.vendor == 0x054c;
        input.x = axis(0); input.y = axis(1);
        const bool alternateStick = sony || (hid.vendor == 0x057e && (!hid.present[3] || !hid.present[4]));
        const float rx = axis(alternateStick ? 2 : 3), ry = axis(alternateStick ? 5 : 4);
        if (rx*rx+ry*ry > input.x*input.x+input.y*input.y) { input.x = rx; input.y = ry; }
        if (sony) {
            if (hid.present[3]) { input.lt = hid.axes[3]; input.keys &= ~bit(LT); }
            if (hid.present[4]) { input.rt = hid.axes[4]; input.keys &= ~bit(RT); }
        }
        else if (hid.vendor != 0x057e && hid.present[2]) {
            input.keys &= ~(bit(LT)|bit(RT));
            if (hid.present[5]) { input.lt = hid.axes[2]; input.rt = hid.axes[5]; }
            else { input.lt = std::max(0.0f,axis(2)); input.rt = std::max(0.0f,-axis(2)); }
        }
        hid.device.input = input;
    }

    void enumerate() {
        UINT count = 0;
        if (GetRawInputDeviceList(nullptr,&count,sizeof(RAWINPUTDEVICELIST)) == UINT(-1)) return;
        xinputHints.clear();
        if (!count) { hid.clear(); return; }
        std::vector<RAWINPUTDEVICELIST> devices(count);
        const auto read = GetRawInputDeviceList(devices.data(),&count,sizeof(RAWINPUTDEVICELIST));
        if (read == UINT(-1)) return;
        for (UINT i=0;i<read;++i) if (devices[i].dwType == RIM_TYPEHID) addHid(devices[i].hDevice,true);
        for (auto it=hid.begin();it!=hid.end();) {
            const bool found = std::any_of(devices.begin(),devices.begin()+read,
                [&](const auto& d) { return d.hDevice == it->first; });
            if (found) ++it;
            else it=hid.erase(it);
        }
    }

    static kuropad::Input xinputControls(const XINPUT_GAMEPAD& p) {
        using namespace kuropad;
        constexpr WORD buttons[] = {XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_Y,
            XINPUT_GAMEPAD_LEFT_SHOULDER,XINPUT_GAMEPAD_RIGHT_SHOULDER,0,0,XINPUT_GAMEPAD_LEFT_THUMB,
            XINPUT_GAMEPAD_RIGHT_THUMB,XINPUT_GAMEPAD_BACK,XINPUT_GAMEPAD_START,XINPUT_GAMEPAD_DPAD_UP,
            XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_DPAD_RIGHT};
        Input input;
        for (int i=0;i<Count;++i) if (p.wButtons & buttons[i]) input.keys |= 1u<<i;
        input.x = p.sThumbLX/32768.0f; input.y = -p.sThumbLY/32768.0f;
        const auto rx=p.sThumbRX/32768.0f,ry=-p.sThumbRY/32768.0f;
        if (rx*rx+ry*ry > input.x*input.x+input.y*input.y) { input.x=rx; input.y=ry; }
        input.lt=p.bLeftTrigger/255.0f; input.rt=p.bRightTrigger/255.0f;
        return input;
    }

public:
    void start(HWND window) {
        RAWINPUTDEVICE devices[] = {{1,4,RIDEV_INPUTSINK|RIDEV_DEVNOTIFY,window},
                                    {1,5,RIDEV_INPUTSINK|RIDEV_DEVNOTIFY,window}};
        RegisterRawInputDevices(devices,2,sizeof(RAWINPUTDEVICE));
    }

    void changed(WPARAM change,HANDLE handle) {
        if (change == GIDC_REMOVAL) hid.erase(handle);
        nextScan = 0;
    }

    void raw(HRAWINPUT handle) {
        RAWINPUTHEADER header{};
        UINT bytes = sizeof(header);
        if (GetRawInputData(handle,RID_HEADER,&header,&bytes,sizeof(header)) == UINT(-1) ||
            header.dwType != RIM_TYPEHID || !addHid(header.hDevice)) return;
        bytes = 0;
        if (GetRawInputData(handle,RID_INPUT,nullptr,&bytes,sizeof(header)) == UINT(-1) ||
            bytes < sizeof(RAWINPUT) || bytes > 65536) return;
        std::vector<BYTE> buffer(bytes);
        if (GetRawInputData(handle,RID_INPUT,buffer.data(),&bytes,sizeof(header)) == UINT(-1)) return;
        const auto& raw = reinterpret_cast<const RAWINPUT*>(buffer.data())->data.hid;
        const auto offset = reinterpret_cast<const BYTE*>(raw.bRawData)-buffer.data();
        if (!raw.dwSizeHid || offset > bytes || raw.dwCount > (bytes-offset)/raw.dwSizeHid) return;
        for (DWORD i=0;i<raw.dwCount;++i) {
            auto* data = reinterpret_cast<char*>(buffer.data()+offset+i*raw.dwSizeHid);
            auto& device = hid.at(header.hDevice);
            report(device,data,raw.dwSizeHid);
            device.activity.record(device.device.input,activityClock);
        }
    }

    kuropad::Device poll(double now,bool enabled) {
        using namespace kuropad;
        if (!enabled) return {};
        if (now >= nextScan) { nextScan=now+0.6; enumerate(); }

        std::array<Input,XUSER_MAX_COUNT> inputs{};
        std::array<bool,XUSER_MAX_COUNT> online{};
        int onlineSlots = 0;
        if (const auto state = xinput()) {
            for (DWORD slot=0;slot<XUSER_MAX_COUNT;++slot) {
                XINPUT_STATE raw{};
                if (state(slot,&raw) != ERROR_SUCCESS) {
                    slotActivity[slot] = {};
                    continue;
                }
                online[slot] = true;
                ++onlineSlots;
                inputs[slot] = xinputControls(raw.Gamepad);
                slotActivity[slot].record(inputs[slot],activityClock);
            }
        }

        // Keep the selection through idle reports. Only newer intentional input
        // (or losing the selected device) can move it to a different controller.
        DWORD slot = activeSlot < XUSER_MAX_COUNT && online[activeSlot] ? activeSlot : XUSER_MAX_COUNT;
        auto selectedHid = hid.find(activeHid);
        auto latest = slot < XUSER_MAX_COUNT ? slotActivity[slot].order :
                      selectedHid != hid.end() ? selectedHid->second.activity.order : 0;
        for (DWORD candidate=0;candidate<XUSER_MAX_COUNT;++candidate) {
            if (!online[candidate]) continue;
            const auto order = slotActivity[candidate].order;
            if (order > latest || (slot == XUSER_MAX_COUNT && selectedHid == hid.end())) {
                latest = order;
                slot = candidate;
                selectedHid = hid.end();
            }
        }
        for (auto it=hid.begin();it!=hid.end();++it) {
            const auto order = it->second.activity.order;
            if (order > latest || (slot == XUSER_MAX_COUNT && selectedHid == hid.end())) {
                latest = order;
                slot = XUSER_MAX_COUNT;
                selectedHid = it;
            }
        }
        activeSlot = slot;
        activeHid = selectedHid != hid.end() ? selectedHid->first : nullptr;
        if (selectedHid != hid.end()) return selectedHid->second.device;
        if (slot == XUSER_MAX_COUNT) return {};
        if (onlineSlots == 1 && xinputHints.size() == 1) {
            auto device = xinputHints.front();
            device.input = inputs[slot];
            return device;
        }
        return {"xinput-"+std::to_string(slot),1,inputs[slot]};
    }
};
