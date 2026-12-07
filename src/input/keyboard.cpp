#include "input/keyboard.h"
namespace ferry {
namespace {
constexpr ULONG_PTR MenuMaskTag=0x50464d4b;
// The shell saw the modifier down but not the captured shortcut. Mask a lone
// release so it doesn't open Start or the foreground application's menu.
bool releaseWithoutMenu(const KBDLLHOOKSTRUCT& physical) {
    INPUT events[3]{};
    for(auto& e:events) { e.type=INPUT_KEYBOARD; e.ki.dwExtraInfo=MenuMaskTag; }
    events[0].ki.wVk=events[1].ki.wVk=0xE8;
    events[1].ki.dwFlags=KEYEVENTF_KEYUP;
    events[2].ki.wVk=static_cast<WORD>(physical.vkCode);
    events[2].ki.wScan=static_cast<WORD>(physical.scanCode);
    events[2].ki.dwFlags=KEYEVENTF_KEYUP|((physical.flags&LLKHF_EXTENDED)?KEYEVENTF_EXTENDEDKEY:0);
    return SendInput(3,events,sizeof(INPUT))==3;
}
}
thread_local Keyboard* Keyboard::instance_{};
HWND Keyboard::origin(unsigned serial,Shortcut& shortcut) const {
    const auto& start=starts_[serial%16];
    if(start.serial.load(std::memory_order_acquire)!=serial) return nullptr;
    shortcut=start.shortcut; return start.window.load();
}
bool Keyboard::start(HWND sink) {
    stop();
    captured_=bypass_=noShortcut;
    activeSerial_=0;
    pinned_=false;
    for(auto& start:starts_) start.serial=0;
    for(auto& pending:swallowUp_) pending=false;
    sink_ = sink;
    HANDLE started = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (!started) return false;
    bool installed = false;
    worker_ = std::thread([this,started,&installed]{
        instance_ = this; threadId_ = GetCurrentThreadId();
        auto down=[](int vk) { return (GetAsyncKeyState(vk)&0x8000)!=0; };
        leftAlt_=down(VK_LMENU); rightAlt_=down(VK_RMENU);
        leftShift_=down(VK_LSHIFT); rightShift_=down(VK_RSHIFT);
        leftWin_=down(VK_LWIN); rightWin_=down(VK_RWIN);
        MSG msg{}; PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL,callback,GetModuleHandleW(nullptr),0);
        installed = hook != nullptr;
        SetEvent(started);
        if (hook) {
            while (GetMessageW(&msg,nullptr,0,0)>0) DispatchMessageW(&msg);
            UnhookWindowsHookEx(hook);
        }
    });
    WaitForSingleObject(started,INFINITE); CloseHandle(started); return installed;
}
void Keyboard::stop() {
    ready = false;
    if (worker_.joinable()) { PostThreadMessageW(threadId_,WM_QUIT,0,0); worker_.join(); }
}
LRESULT CALLBACK Keyboard::callback(int code,WPARAM msg,LPARAM data) {
    auto& k = *instance_;
    auto pass = [&]{return CallNextHookEx(nullptr,code,msg,data);};
    if (code != HC_ACTION) return pass();
    const auto& e = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
    if((e.flags & LLKHF_INJECTED) && e.dwExtraInfo==MenuMaskTag) return pass();
    const bool up = (e.flags & LLKHF_UP)!=0;
    const DWORD vk = e.vkCode;
    auto send = [&](Key key) {
        // Serial and physical event time survive a delayed UI message loop.
        return PostMessageW(k.sink_,InputMessage,MAKEWPARAM(static_cast<WORD>(key),static_cast<WORD>(k.serial_)),e.time) != FALSE;
    };
    if(k.serial_ && k.requestedPin==k.serial_ && k.activeSerial_==k.serial_) k.pinned_=true;
    if(vk==VK_LSHIFT || vk==VK_RSHIFT || vk==VK_SHIFT) {
        (vk==VK_RSHIFT?k.rightShift_:k.leftShift_)=!up;
        return pass();
    }
    const bool winKey=vk==VK_LWIN || vk==VK_RWIN;
    if (winKey || vk==VK_LMENU || vk==VK_RMENU || vk==VK_MENU) {
        bool& side = winKey ? (vk==VK_RWIN?k.rightWin_:k.leftWin_) : (vk==VK_RMENU?k.rightAlt_:k.leftAlt_);
        side = !up;
        if(winKey && !up && k.pinned_ && k.captured_!=winTab) {
            k.pinned_=false; send(Key::cancel);
        }
        if (up && !(winKey?(k.leftWin_ || k.rightWin_):(k.leftAlt_ || k.rightAlt_))) {
            if((k.bypass_==winTab)==winKey) k.bypass_=noShortcut;
            if (k.captured_!=noShortcut && (k.captured_==winTab)==winKey) {
                k.captured_=noShortcut;
                k.pinned_ = k.activeSerial_==k.serial_ && (k.pinned_ || keepPanelOpen(k.gestureMode_,e.time-k.gestureStarted_));
                if(!k.pinned_) k.released.store(k.serial_);
                if(!send(k.pinned_?Key::pin:Key::release)) k.pinned_=false;
                if(releaseWithoutMenu(e)) return 1;
            }
        }
        return pass();
    }
    if (vk>=256) return pass();
    auto relayDialogKey=[&] {
        HWND dialog=k.confirmation.load();
        if(!dialog || !k.panelOpen || GetForegroundWindow()!=k.pinnedOrigin) return false;
        switch(vk) {
            case VK_RETURN: case VK_ESCAPE: case VK_TAB: case VK_SPACE:
            case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: break;
            default: return false;
        }
        // Windows can leave focus on the original app when a no-activate panel opens a dialog.
        GUITHREADINFO info{sizeof(info)};
        if(!GetGUIThreadInfo(GetWindowThreadProcessId(dialog,nullptr),&info)) return false;
        HWND target=IsChild(dialog,info.hwndFocus)?info.hwndFocus:dialog;
        const LPARAM flags=1 | (e.scanCode<<16) | ((e.flags&LLKHF_EXTENDED)?1u<<24:0) | (up?0xc0000000u:0);
        return PostMessageW(target,up?WM_KEYUP:WM_KEYDOWN,vk,flags)!=FALSE;
    };
    if (up) {
        if (k.swallowUp_[vk]) { k.swallowUp_[vk] = false; relayDialogKey(); return 1; }
        return pass();
    }
    if(k.swallowUp_[vk] && (vk==VK_RETURN || vk==VK_ESCAPE || vk==VK_F10 || vk==VK_APPS || vk==VK_DELETE)) return 1;
    if(k.menuOpen) {
        if(!relayDialogKey()) return pass();
        k.swallowUp_[vk]=true; return 1;
    }
    const bool alt = k.leftAlt_ || k.rightAlt_ || (e.flags & LLKHF_ALTDOWN);
    const bool win=k.leftWin_ || k.rightWin_;
    Shortcut shortcut=noShortcut;
    if(vk==VK_TAB && alt!=win) shortcut=win?winTab:altTab;
    if(vk==VK_OEM_3 && alt && !win) shortcut=sameApp;
    auto passShortcut=[&] {
        if(k.pinned_ || k.captured_!=noShortcut) { k.pinned_=false; k.dismiss(k.serial_); send(Key::cancel); }
        return pass();
    };
    if((win && (shortcut!=winTab || k.leftShift_ || k.rightShift_)) ||
       (shortcut!=noShortcut && (!(k.shortcuts.load()&shortcut) || (GetAsyncKeyState(VK_CONTROL)&0x8000))))
        return passShortcut();
    if(k.pinned_) {
        HWND front=GetForegroundWindow(), closing=k.closingOrigin.load();
        const bool changed=front!=k.pinnedOrigin && !(closing && (!front || !IsWindowVisible(closing)));
        if(k.activeSerial_!=k.serial_ || !k.ready) k.pinned_=false;
        else if(changed ||
                vk==VK_CONTROL || vk==VK_LCONTROL || vk==VK_RCONTROL) {
            k.pinned_=false; send(Key::cancel);
            return pass();
        }
    }
    const bool newShortcut=shortcut!=noShortcut && shortcut!=k.starts_[k.serial_%16].shortcut.load();
    if ((!k.captured_ && !k.pinned_) || newShortcut) {
        if (shortcut==noShortcut || k.bypass_==shortcut) return pass();
        HWND front = GetForegroundWindow();
        auto n = k.count.load(std::memory_order_acquire);
        if (!k.ready || !n || (n==1 && (front==k.single || front==k.singlePopup)) ||
            (shortcut==sameApp && (!front || front!=k.sameAppOrigin))) {
            k.bypass_=shortcut; return passShortcut();
        }
        k.serial_ = k.serial_%65535+1;
        auto& start=k.starts_[k.serial_%16]; start.window=front; start.shortcut=shortcut;
        start.serial.store(k.serial_,std::memory_order_release);
        if(k.released==k.serial_) k.released=0; // Wrapped serial from an earlier gesture.
        k.activeSerial_=k.serial_;
        k.pinnedOrigin=front;
        k.gestureMode_=shortcut==winTab?SwitchMode::alwaysPin:k.mode.load(); k.gestureStarted_=e.time;
        k.pinned_=false;
    }
    if(shortcut!=noShortcut) k.captured_=shortcut;
    Key key;
    switch (vk) {
        case VK_OEM_3:
            if(shortcut!=sameApp) return pass();
            [[fallthrough]];
        case VK_TAB: key=(k.leftShift_ || k.rightShift_)?Key::previous:Key::next; break;
        case VK_LEFT: key=Key::left; break;
        case VK_RIGHT: key=Key::right; break;
        case VK_UP: key=Key::up; break;
        case VK_DOWN: key=Key::down; break;
        case VK_ESCAPE: key=Key::cancel; break;
        case VK_SPACE:
            if(!k.panelOpen) return pass();
            key=Key::openGroup; break;
        case VK_BACK:
            if(!k.panelOpen) return pass();
            key=Key::back; break;
        case VK_DELETE:
            if(!k.panelOpen || (GetAsyncKeyState(VK_CONTROL)&0x8000)) return pass();
            k.pinned_=true;
            k.requestedPin=k.serial_;
            key=(k.leftShift_ || k.rightShift_)?Key::endProcess:Key::closeWindow; break;
        case VK_F10: case VK_APPS:
            if(!k.panelOpen || (vk==VK_F10 && !k.leftShift_ && !k.rightShift_)) return pass();
            key=Key::groupMenu; break;
        case VK_RETURN:
            if(!k.pinned_ && !keepPanelOpen(k.gestureMode_,e.time-k.gestureStarted_)) return pass();
            key=Key::confirm; break;
        default:
            if(k.pinned_) { k.pinned_=false; send(Key::cancel); }
            return pass();
    }
    if (!send(key)) { k.pinned_=false; k.bypass_=k.captured_; k.captured_=noShortcut; return pass(); }
    if(key==Key::cancel || key==Key::confirm) { k.pinned_=false; k.dismiss(k.serial_); }
    k.swallowUp_[vk] = true; return 1;
}
}
