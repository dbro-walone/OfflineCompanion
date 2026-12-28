#pragma once
#include <windows.h>
#include <chrono>
#include <future>
#include <string>

// Only small numeric commands cross the process boundary. Never share raw
// input, credentials, files or text with the native input/render loop.
class OfficeBridge {
    static constexpr UINT ToHost = WM_APP + 0x350;
    std::wstring exe;
    std::future<HANDLE> launching;
    HANDLE process = nullptr;
    HWND window = nullptr, candidate = nullptr;
    WPARAM queued = 0;
    ULONGLONG since = 0;

    bool live() const {
        return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    }

    bool owns(HWND handle) const {
        DWORD pid = 0;
        return handle && live() && GetWindowThreadProcessId(handle, &pid) &&
               pid == GetProcessId(process);
    }

    bool send(WPARAM cmd) const {
        if (!owns(window)) return false;
        if (cmd != Quit) AllowSetForegroundWindow(GetProcessId(process));
        return PostMessageW(window, ToHost, cmd, 0) != FALSE;
    }

    void collect() {
        try { process = launching.get(); }
        catch (...) { process = nullptr; }
    }

public:
    enum : WPARAM { Toggle = 1, Address = 2, Quit = 3, Show = 4 };
    static constexpr UINT FromHost = WM_APP + 0x351;
    static constexpr UINT_PTR StartupTimer = 0x351;

    // Numeric desk status for the Office host. The low seven bits describe
    // visibility, input, fullscreen, capture, motion and validity only.
    static constexpr WPARAM Status = 0x80;
    static constexpr unsigned StatusMask = 0x7F;
    static_assert((Status & StatusMask) == 0 && (StatusMask & 0x40) != 0,
                  "The invalid-state flag must survive the Office status round trip");

    bool report(WPARAM bits) const {
        if (!owns(window)) return false;
        return PostMessageW(window, ToHost, Status | (bits & StatusMask), 0) != FALSE;
    }

    bool installed() const { return !exe.empty(); }

    bool accepts(HWND sender) const { return window == sender && owns(sender); }

    void initialize(HWND parent, const std::wstring& pet) {
        const auto slash = pet.find_last_of(L"\\/");
        if (slash == std::wstring::npos) return;
        const auto folder = pet.substr(0, slash + 1) + L"Office";
        const auto path = folder + L"\\Wangzai.Office.exe";
        const DWORD dir = GetFileAttributesW(folder.c_str());
        const DWORD file = GetFileAttributesW(path.c_str());
        if (dir == INVALID_FILE_ATTRIBUTES || (dir & FILE_ATTRIBUTE_REPARSE_POINT) ||
            file == INVALID_FILE_ATTRIBUTES || (file & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return;
        exe = path;
        request(parent, 0); // Start hidden so scheduled reminders can resume.
    }

    bool request(HWND parent, WPARAM command) {
        if (!installed()) return false;
        if (command && send(command)) return true;
        queued = command;
        if (launching.valid() || live()) {
            // Don't spawn a second host while the first one is registering.
            return GetTickCount64() - since < 30000;
        }
        if (process) CloseHandle(process);
        process = nullptr;
        candidate = window = nullptr;
        since = GetTickCount64();
        try {
            launching = std::async(std::launch::async, [path=exe,parent]() -> HANDLE {
                std::wstring cmd = L"\"" + path + L"\" --parent " +
                    std::to_wstring(reinterpret_cast<UINT_PTR>(parent));
                STARTUPINFOW si{};
                si.cb = sizeof(si);
                PROCESS_INFORMATION pi{};
                const auto cwd = path.substr(0, path.find_last_of(L'\\'));
                if (!CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                                    0, nullptr, cwd.c_str(), &si, &pi)) return nullptr;
                CloseHandle(pi.hThread);
                return pi.hProcess;
            });
        } catch (...) { return false; }
        SetTimer(parent, StartupTimer, 100, nullptr);
        return true;
    }

    // Startup polling stops after registration. Registration can race
    // CreateProcessW returning its handle, so retain the candidate until then.
    bool poll(HWND parent, HWND ready = nullptr) {
        if (ready) candidate = ready;
        if (launching.valid()) {
            if (launching.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return true;
            collect();
        }
        if (owns(candidate)) {
            KillTimer(parent, StartupTimer);
            window = candidate;
            const auto command = queued;
            queued = 0;
            return !command || send(command);
        }
        if (live() && GetTickCount64() - since < 30000) return true;
        KillTimer(parent, StartupTimer);
        return false;
    }

    void shutdown() {
        // Called after leaving the frame loop, never in the input callback.
        if (launching.valid()) collect();
        if (!window && owns(candidate)) window = candidate;
        send(Quit); // The host also observes the parent window disappearing.
        if (process) CloseHandle(process);
        process = nullptr;
    }
};
