#pragma once
#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <string>
#include <string_view>
#include <vector>
#include "switcher/session.h"

namespace ferry {
struct Window {
    HWND root{}, target{};
    DWORD pid{}, thread{};
    std::wstring title, app, appKey;
    HICON icon{}; // borrowed class or shared system icon
    bool closeRequested{};
    Id id() const { return reinterpret_cast<Id>(root); }
    DWORD appProcessId() const;
};
class Catalog {
public:
    bool initialize();
    void refresh();
    void foreground(HWND hwnd);
    void destroyed(HWND hwnd);
    const std::vector<Window>& windows() const { return windows_; }
    Id identity(HWND hwnd) const;
    std::wstring_view switchableApp(Id foreground) const;
    bool eligible(HWND hwnd) const;
    bool resolve(const Window& saved, Window& live) const;
    bool onDesktop(HWND hwnd) const;
    bool activate(const Window& window) const;
private:
    Microsoft::WRL::ComPtr<IVirtualDesktopManager> desktop_;
    std::vector<HWND> history_;
    std::vector<Window> windows_;
};
}
