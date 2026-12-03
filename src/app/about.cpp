#include "app/about.h"
#include "app/version.h"
#include "../../resources/about.h"
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace ferry {
namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t projectUrl[]=L"https://github.com/AnyAnq/PaneFerry";
constexpr wchar_t releaseUrl[]=L"https://github.com/AnyAnq/PaneFerry/releases/latest";
struct Check { std::atomic_bool done{}; std::wstring status; bool newer{}; };
struct State { std::array<unsigned,3> version{}; HBITMAP images[2]{}; std::shared_ptr<Check> check; };

bool currentVersion(std::array<unsigned,3>& version) {
    wchar_t path[32768]{}; DWORD ignored{};
    DWORD length=GetModuleFileNameW(nullptr,path,static_cast<DWORD>(std::size(path)));
    if(!length || length>=std::size(path)) return false;
    DWORD size=GetFileVersionInfoSizeW(path,&ignored); if(!size) return false;
    std::vector<BYTE> data(size); VS_FIXEDFILEINFO* info{}; UINT bytes{};
    if(!GetFileVersionInfoW(path,0,size,data.data()) || !VerQueryValueW(data.data(),L"\\",reinterpret_cast<void**>(&info),&bytes) ||
       bytes<sizeof(*info) || info->dwSignature!=0xFEEF04BD) return false;
    version={HIWORD(info->dwProductVersionMS),LOWORD(info->dwProductVersionMS),HIWORD(info->dwProductVersionLS)};
    return true;
}
std::wstring versionText(const std::array<unsigned,3>& v) {
    return std::to_wstring(v[0])+L"."+std::to_wstring(v[1])+L"."+std::to_wstring(v[2]);
}
void checkLatest(std::shared_ptr<Check> result,std::array<unsigned,3> current) {
    HINTERNET session=WinHttpOpen(L"PaneFerry update check",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    HINTERNET connection=nullptr,request=nullptr;
    if(session) { WinHttpSetTimeouts(session,5000,5000,5000,5000); connection=WinHttpConnect(session,L"github.com",INTERNET_DEFAULT_HTTPS_PORT,0); }
    if(connection) request=WinHttpOpenRequest(connection,L"GET",L"/AnyAnq/PaneFerry/releases/latest",nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD status=0, bytes=sizeof(status); wchar_t location[2048]{}; DWORD locationBytes=sizeof(location);
    bool ok=request && WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy)) &&
        WinHttpSendRequest(request,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0) && WinHttpReceiveResponse(request,nullptr) &&
        WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&bytes,nullptr);
    if(ok && status==404) result->status=L"未找到发布信息，请查看项目页面。";
    else if(ok && (status==302 || status==301) && WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,nullptr,location,&locationBytes,nullptr)) {
        std::wstring_view url(location); auto slash=url.find_last_of(L'/'); std::array<unsigned,3> latest{};
        if(slash!=url.npos && parseVersion(url.substr(slash+1),latest)) {
            result->newer=latest>current;
            result->status=result->newer?L"发现新版本 v"+versionText(latest):
                latest==current?L"当前已是最新版本。":L"当前版本高于最新发布版 v"+versionText(latest)+L"。";
        } else result->status=L"无法识别最新版本，请查看发布页面。";
    } else result->status=L"检查失败，请检查网络后重试。";
    if(request) WinHttpCloseHandle(request); if(connection) WinHttpCloseHandle(connection); if(session) WinHttpCloseHandle(session);
    result->done.store(true,std::memory_order_release);
}
HBITMAP image(int id,int width,int height) {
    HMODULE module=GetModuleHandleW(nullptr); HRSRC resource=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
    HGLOBAL loaded=resource?LoadResource(module,resource):nullptr;
    auto data=loaded?static_cast<BYTE*>(LockResource(loaded)):nullptr; DWORD size=resource?SizeofResource(module,resource):0;
    if(!data || !size || width<=0 || height<=0) return nullptr;
    ComPtr<IWICImagingFactory> factory; ComPtr<IWICStream> stream; ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame; ComPtr<IWICBitmapClipper> clipper; ComPtr<IWICBitmapScaler> scaler; ComPtr<IWICFormatConverter> converter;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
       FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(data,size)) ||
       FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder)) ||
       FAILED(decoder->GetFrame(0,&frame))) return nullptr;
    const WICRect crop=id==IDR_ALIPAY?WICRect{169,562,726,726}:WICRect{330,416,644,644};
    UINT sourceW{},sourceH{};
    if(FAILED(frame->GetSize(&sourceW,&sourceH)) || sourceW<static_cast<UINT>(crop.X+crop.Width) ||
       sourceH<static_cast<UINT>(crop.Y+crop.Height) || FAILED(factory->CreateBitmapClipper(&clipper)) ||
       FAILED(clipper->Initialize(frame.Get(),&crop))) return nullptr;
    UINT w=static_cast<UINT>(std::min(width,height)*0.9),h=w;
    if(FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(clipper.Get(),w,h,WICBitmapInterpolationModeFant)) ||
       FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return nullptr;
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=static_cast<LONG>(w);
    info.bmiHeader.biHeight=-static_cast<LONG>(h); info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    void* pixels{}; HBITMAP bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(bitmap && FAILED(converter->CopyPixels(nullptr,w*4,w*h*4,static_cast<BYTE*>(pixels)))) { DeleteObject(bitmap); return nullptr; }
    return bitmap;
}
void openLink(HWND dialog,const wchar_t* url) {
    if(reinterpret_cast<INT_PTR>(ShellExecuteW(dialog,L"open",url,nullptr,nullptr,SW_SHOWNORMAL))<=32)
        MessageBoxW(dialog,L"无法打开浏览器，请检查默认浏览器设置。",L"PaneFerry",MB_OK|MB_ICONWARNING);
}
INT_PTR CALLBACK dialogProc(HWND dialog,UINT message,WPARAM w,LPARAM l) {
    auto state=reinterpret_cast<State*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(message==WM_INITDIALOG) {
        state=reinterpret_cast<State*>(l); SetWindowLongPtrW(dialog,DWLP_USER,l);
        bool valid=currentVersion(state->version);
        SetDlgItemTextW(dialog,IDC_VERSION,valid?(L"版本 v"+versionText(state->version)).c_str():L"版本信息不可用");
        EnableWindow(GetDlgItem(dialog,IDC_CHECK),valid);
        for(int i=0;i<2;++i) { RECT r{}; GetClientRect(GetDlgItem(dialog,i?IDC_WECHAT:IDC_ALIPAY),&r); state->images[i]=image(i?IDR_WECHAT:IDR_ALIPAY,r.right,r.bottom); }
        return TRUE;
    }
    if(!state) return FALSE;
    if(message==WM_DRAWITEM && (w==IDC_ALIPAY || w==IDC_WECHAT)) {
        auto draw=reinterpret_cast<DRAWITEMSTRUCT*>(l); HBITMAP bitmap=state->images[w==IDC_WECHAT];
        FillRect(draw->hDC,&draw->rcItem,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        if(bitmap) { BITMAP b{}; GetObjectW(bitmap,sizeof(b),&b); HDC dc=CreateCompatibleDC(draw->hDC); auto old=SelectObject(dc,bitmap);
            BitBlt(draw->hDC,(draw->rcItem.right-b.bmWidth)/2,(draw->rcItem.bottom-b.bmHeight)/2,b.bmWidth,b.bmHeight,dc,0,0,SRCCOPY); SelectObject(dc,old); DeleteDC(dc); }
        else DrawTextW(draw->hDC,L"二维码加载失败",-1,&draw->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        return TRUE;
    }
    if(message==WM_TIMER && state->check && state->check->done.load(std::memory_order_acquire)) {
        KillTimer(dialog,1); SetDlgItemTextW(dialog,IDC_STATUS,state->check->status.c_str());
        EnableWindow(GetDlgItem(dialog,IDC_CHECK),TRUE); EnableWindow(GetDlgItem(dialog,IDC_RELEASE),TRUE); state->check.reset(); return TRUE;
    }
    if(message==WM_COMMAND) {
        switch(LOWORD(w)) {
        case IDC_CHECK:
            state->check=std::make_shared<Check>(); SetDlgItemTextW(dialog,IDC_STATUS,L"正在检查更新…");
            EnableWindow(GetDlgItem(dialog,IDC_CHECK),FALSE); SetTimer(dialog,1,150,nullptr);
            std::thread(checkLatest,state->check,state->version).detach(); return TRUE;
        case IDC_PROJECT: openLink(dialog,projectUrl); return TRUE;
        case IDC_RELEASE: openLink(dialog,releaseUrl); return TRUE;
        case IDCANCEL: EndDialog(dialog,0); return TRUE;
        }
    }
    if(message==WM_CLOSE) { EndDialog(dialog,0); return TRUE; }
    if(message==WM_DESTROY) { KillTimer(dialog,1); for(auto bitmap:state->images) if(bitmap) DeleteObject(bitmap); }
    return FALSE;
}
}
void showAbout(HWND owner) { State state; DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_ABOUT),owner,dialogProc,reinterpret_cast<LPARAM>(&state)); }
}
