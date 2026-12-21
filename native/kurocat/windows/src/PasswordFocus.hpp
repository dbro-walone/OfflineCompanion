#pragma once

#include <windows.h>
#include <uiautomationclient.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

// UI Automation providers can block. Ask on a COM worker and publish only the IsPassword flag.
class PasswordFocus {
public:
    void start() {
        worker_ = std::thread([this] { poll(); });
    }

    ~PasswordFocus() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_one();
        if (worker_.joinable()) worker_.join();
    }

    void notifyForegroundChanged() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            immediatePoll_ = true;
        }
        wake_.notify_one();
    }

    bool isPassword() const {
        GUITHREADINFO info{};
        info.cbSize = sizeof(info);
        if (GetGUIThreadInfo(0, &info) && info.hwndFocus) {
            wchar_t className[32]{};
            if (GetClassNameW(info.hwndFocus, className, 32) && lstrcmpiW(className, L"Edit") == 0) {
                return (GetWindowLongPtrW(info.hwndFocus, GWL_STYLE) & ES_PASSWORD) != 0;
            }
        }
        const HWND passwordWindow = passwordWindow_.load();
        return passwordWindow && passwordWindow == GetForegroundWindow();
    }

private:
    std::atomic<HWND> passwordWindow_{nullptr};
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    bool immediatePoll_ = false;
    std::thread worker_;

    void poll() {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        // CLSIDs from UIAutomationClient.idl. CoCreateInstance needs only the existing ole32 link.
        constexpr CLSID modern = {0xe22ad333, 0xb25f, 0x460c, {0x83, 0xd0, 0x05, 0x81, 0x10, 0x73, 0x95, 0xc9}};
        constexpr CLSID legacy = {0xff48dba4, 0x60ef, 0x4201, {0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e}};
        IUIAutomation* automation = nullptr;
        if (FAILED(CoCreateInstance(modern, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)))) {
            CoCreateInstance(legacy, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
        }
        if (automation) {
            IUIAutomation2* timed = nullptr;
            if (SUCCEEDED(automation->QueryInterface(IID_PPV_ARGS(&timed)))) {
                timed->put_ConnectionTimeout(200);
                timed->put_TransactionTimeout(200);
                timed->Release();
            }
            while (true) {
                const HWND foreground = GetForegroundWindow();
                IUIAutomationElement* focused = nullptr;
                BOOL isPassword = FALSE;
                if (foreground && SUCCEEDED(automation->GetFocusedElement(&focused)) && focused) {
                    focused->get_CurrentIsPassword(&isPassword);
                    focused->Release();
                }
                passwordWindow_.store(isPassword && foreground == GetForegroundWindow() ? foreground : nullptr);
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait_for(lock, std::chrono::milliseconds(140), [this] { return stop_ || immediatePoll_; });
                immediatePoll_ = false;
                if (stop_) break;
            }
            automation->Release();
        }
        CoUninitialize();
    }
};
