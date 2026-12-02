#pragma once
#include <windows.h>
#include "app/preferences.h"
#include <atomic>
#include <thread>
namespace ferry {
inline constexpr UINT InputMessage = WM_APP+1;
enum class Key : unsigned { next, previous, left, right, up, down, cancel, release, pin, confirm, openGroup, back, groupMenu, closeWindow, endProcess };
struct Keyboard {
    bool start(HWND sink);
    void stop();
    ~Keyboard() { stop(); }
    std::atomic_bool ready{false};
    std::atomic<unsigned> count{0};
    std::atomic<HWND> single{nullptr}, singlePopup{nullptr};
    std::atomic<unsigned> released{0};
    std::atomic<SwitchMode> mode{SwitchMode::onRelease};
    std::atomic<unsigned> shortcuts{altTab|sameApp};
    std::atomic<HWND> sameAppOrigin{nullptr};
    std::atomic<unsigned> requestedPin{0};
    std::atomic_bool panelOpen{false}, menuOpen{false};
    std::atomic<HWND> closingOrigin{nullptr}, pinnedOrigin{nullptr};
    std::atomic<HWND> confirmation{nullptr};
    void dismiss(unsigned serial) { activeSerial_.compare_exchange_strong(serial,0u); }
    HWND origin(unsigned serial,Shortcut& shortcut) const;
private:
    struct Start { std::atomic<unsigned> serial{0}; std::atomic<HWND> window{nullptr}; std::atomic<Shortcut> shortcut{noShortcut}; };
    Start starts_[16];
    static LRESULT CALLBACK callback(int,WPARAM,LPARAM);
    static thread_local Keyboard* instance_;
    HWND sink_{};
    DWORD threadId_{};
    std::thread worker_;
    Shortcut captured_{noShortcut}, bypass_{noShortcut};
    bool leftAlt_{}, rightAlt_{}, leftWin_{}, rightWin_{}, leftShift_{}, rightShift_{}, swallowUp_[256]{};
    unsigned serial_{};
    std::atomic<unsigned> activeSerial_{0};
    SwitchMode gestureMode_{SwitchMode::onRelease};
    DWORD gestureStarted_{};
    bool pinned_{};
};
}
