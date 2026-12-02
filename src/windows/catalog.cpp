#include "windows/catalog.h"
#include <appmodel.h>
#include <dwmapi.h>
#include <propkey.h>
#include <shellapi.h>
#include <algorithm>
#include <cwchar>
namespace ferry {
namespace {
bool flag(HWND h, LONG_PTR flag) { return (GetWindowLongPtrW(h, GWL_EXSTYLE) & flag) != 0; }
HWND group(HWND h) {
    if (!h) return nullptr;
    h = GetAncestor(h,GA_ROOT);
    while (h && !flag(h,WS_EX_APPWINDOW)) {
        HWND owner = GetWindow(h,GW_OWNER);
        if (!owner || !IsWindowVisible(owner)) break;
        h = owner;
    }
    return h;
}
HWND modal(HWND root) {
    HWND active = root;
    while (!IsWindowEnabled(active)) {
        HWND next = GetLastActivePopup(active);
        if (!next || next == active || !IsWindowVisible(next)) next = GetWindow(active,GW_ENABLEDPOPUP);
        if (!next || next == active || !IsWindowVisible(next)) break;
        active = next;
    }
    return active;
}
std::wstring caption(HWND h) {
    wchar_t buf[2048]{};
    GetWindowTextW(h,buf,static_cast<int>(std::size(buf)));
    return buf;
}
void resolveTarget(Window& w) {
    w.target=modal(w.root);
    w.title=caption(w.root);
    if(w.target!=w.root) {
        auto dialog=caption(w.target);
        if(!dialog.empty()) w.title=w.title.empty()?dialog:w.title+L" · "+dialog;
    }
    if(w.title.empty()) w.title=L"无标题窗口";
}
void identifyApp(Window& w) {
    std::wstring appId;
    Microsoft::WRL::ComPtr<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(w.root,IID_PPV_ARGS(&store)))) {
        PROPVARIANT value{};
        if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID,&value)) && value.vt==VT_LPWSTR && value.pwszVal)
            appId=value.pwszVal;
        PropVariantClear(&value);
    }
    wchar_t path[32768];
    DWORD len=static_cast<DWORD>(std::size(path));
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,w.pid);
    const bool hasPath=process && QueryFullProcessImageNameW(process,0,path,&len);
    if (process) {
        if (appId.empty()) {
            wchar_t id[130]; UINT32 size=static_cast<UINT32>(std::size(id));
            if (GetApplicationUserModelId(process,&size,id)==ERROR_SUCCESS) appId=id;
        }
        CloseHandle(process);
    }
    if (hasPath) {
        const wchar_t* start=wcsrchr(path,L'\\');
        w.app=start ? start+1 : path;
        if (w.app.size()>=4 && _wcsicmp(w.app.c_str()+w.app.size()-4,L".exe")==0) w.app.resize(w.app.size()-4);
        if (_wcsicmp(w.app.c_str(),L"ApplicationFrameHost")==0) {
            if (!appId.empty()) w.app=appId.substr(0,appId.find(L'!'));
        } else if (appId.empty()) w.appKey=L"exe:"+std::wstring(path,len);
    } else {
        wchar_t cls[256]{};
        GetClassNameW(w.root,cls,static_cast<int>(std::size(cls)));
        w.app=cls;
    }
    if (!appId.empty()) w.appKey=L"app:"+appId;
    if (!w.appKey.empty()) CharUpperBuffW(w.appKey.data(),static_cast<DWORD>(w.appKey.size()));
}
}
DWORD Window::appProcessId() const {
    DWORD livePid{};
    if(!root || GetWindowThreadProcessId(root,&livePid)!=thread || livePid!=pid) return 0;
    wchar_t cls[64]{};
    if(!GetClassNameW(root,cls,64)) return 0;
    if(wcscmp(cls,L"ApplicationFrameWindow")!=0) return pid;
    // The frame belongs to a shared Windows host. Only its app's CoreWindow is a termination target.
    struct Frame { DWORD host,content; } result{pid,0};
    EnumChildWindows(root,[](HWND child,LPARAM data)->BOOL {
        auto& frame=*reinterpret_cast<Frame*>(data);
        wchar_t name[64]{};
        if(GetClassNameW(child,name,64) && wcscmp(name,L"Windows.UI.Core.CoreWindow")==0) {
            DWORD childPid{}; GetWindowThreadProcessId(child,&childPid);
            if(childPid && childPid!=frame.host) {
                if(frame.content && frame.content!=childPid) { frame.content=0; return FALSE; }
                frame.content=childPid;
            }
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&result));
    return result.content;
}
bool Catalog::initialize() {
    return SUCCEEDED(CoCreateInstance(CLSID_VirtualDesktopManager,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop_)));
}
bool Catalog::onDesktop(HWND h) const {
    BOOL current = FALSE;
    return desktop_ && SUCCEEDED(desktop_->IsWindowOnCurrentVirtualDesktop(h,&current)) && current;
}
bool Catalog::eligible(HWND h) const {
    if (!h || !IsWindowVisible(h) || h == GetShellWindow() || group(h) != h) return false;
    auto ex = GetWindowLongPtrW(h,GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    wchar_t cls[128]{};
    GetClassNameW(h,cls,128);
    for (const auto* name : {L"Progman",L"WorkerW",L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"#32768",L"tooltips_class32",L"PaneFerry.Panel"})
        if (wcscmp(cls,name)==0) return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) && cloaked) return false;
    return onDesktop(h);
}
Id Catalog::identity(HWND h) const { return reinterpret_cast<Id>(group(h)); }
std::wstring_view Catalog::switchableApp(Id foreground) const {
    auto origin=std::find_if(windows_.begin(),windows_.end(),[&](const Window& w){return w.id()==foreground;});
    if(origin==windows_.end() || origin->appKey.empty()) return {};
    for(const auto& w:windows_)
        if(w.id()!=foreground && w.appKey==origin->appKey) return origin->appKey;
    return {};
}
bool Catalog::resolve(const Window& saved, Window& live) const {
    DWORD pid{};
    if (!eligible(saved.root) || GetWindowThreadProcessId(saved.root,&pid)!=saved.thread || pid!=saved.pid) return false;
    live = saved;
    resolveTarget(live);
    return true;
}
void Catalog::refresh() {
    std::vector<HWND> order;
    EnumWindows([](HWND h, LPARAM p)->BOOL {
        reinterpret_cast<std::vector<HWND>*>(p)->push_back(h); return TRUE;
    },reinterpret_cast<LPARAM>(&order));
    std::erase_if(order,[this](HWND h){return !eligible(h);});
    std::erase_if(history_,[&](HWND h){return std::find(order.begin(),order.end(),h)==order.end();});
    for (HWND h : order)
        if (std::find(history_.begin(),history_.end(),h)==history_.end()) history_.push_back(h);
    std::vector<Window> fresh;
    for (HWND h : history_) {
        Window w{}; w.root = h;
        w.thread = GetWindowThreadProcessId(h,&w.pid);
        resolveTarget(w);
        auto old = std::find_if(windows_.begin(),windows_.end(),[&](const auto& item){return item.root==h && item.pid==w.pid && item.thread==w.thread;});
        if(old!=windows_.end()) {
            w.app=old->app; w.appKey=old->appKey; w.icon=old->icon;
        } else {
            identifyApp(w);
            DWORD_PTR result{};
            if(SendMessageTimeoutW(h,WM_GETICON,ICON_SMALL2,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,15,&result))
                w.icon=reinterpret_cast<HICON>(result);
        }
        if(!w.icon) w.icon = reinterpret_cast<HICON>(GetClassLongPtrW(h,GCLP_HICONSM));
        if (!w.icon) w.icon = reinterpret_cast<HICON>(GetClassLongPtrW(h,GCLP_HICON));
        if (!w.icon) w.icon = LoadIconW(nullptr,IDI_APPLICATION);
        fresh.push_back(std::move(w));
    }
    windows_ = std::move(fresh);
}
void Catalog::foreground(HWND h) {
    h = group(h);
    if (!h) return;
    auto it=std::find_if(windows_.begin(),windows_.end(),[&](const auto& w){return w.root==h;});
    if(it!=windows_.end()) std::rotate(windows_.begin(),it,std::next(it));
    else if(!eligible(h)) return;
    std::erase(history_,h); history_.insert(history_.begin(),h);
}
void Catalog::destroyed(HWND h) { std::erase(history_,h); }
bool Catalog::activate(const Window& saved) const {
    Window live;
    if (!resolve(saved,live)) return false;
    if (IsIconic(live.root)) ShowWindowAsync(live.root,SW_RESTORE);
    return SetForegroundWindow(live.target)!=FALSE;
}
}
