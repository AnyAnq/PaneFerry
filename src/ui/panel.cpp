#include "ui/panel.h"
#include <windowsx.h>
#include <shellscalingapi.h>
#include <d2d1_1helper.h>
#include <shlwapi.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace ferry {
namespace {
using Color=D2D1_COLOR_F;
constexpr UINT_PTR GroupHoverTimer=1;
constexpr UINT GroupHoverMs=300;
constexpr float CloseSize=32.f, CloseInset=6.f;
constexpr float DefaultAspect=16.f/9.f;
float windowAspect(HWND window) {
    RECT bounds{};
    if(IsIconic(window)) {
        WINDOWPLACEMENT placement{sizeof(placement)};
        if(GetWindowPlacement(window,&placement)) bounds=placement.rcNormalPosition;
    } else if(FAILED(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&bounds,sizeof(bounds))) ||
              bounds.right<=bounds.left || bounds.bottom<=bounds.top) {
        GetWindowRect(window,&bounds);
    }
    const LONG width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
    return width>0 && height>0?static_cast<float>(width)/height:DefaultAspect;
}
Color rgb(unsigned n,float a=1) { return D2D1::ColorF(n,a); }
Color sys(int index) { auto c=GetSysColor(index); return rgb((GetRValue(c)<<16)|(GetGValue(c)<<8)|GetBValue(c)); }
struct Colors { Color base,card,selected,hover,ink,muted,accent,line,on; };
Colors colors(bool slate,bool dark,bool hc) {
    if(hc) return {sys(COLOR_WINDOW),sys(COLOR_WINDOW),sys(COLOR_WINDOW),sys(COLOR_WINDOW),sys(COLOR_WINDOWTEXT),sys(COLOR_WINDOWTEXT),sys(COLOR_HIGHLIGHT),sys(COLOR_WINDOWTEXT),sys(COLOR_HIGHLIGHTTEXT)};
    if(slate && dark) return {rgb(0x222a36),rgb(0x303947),rgb(0x35475e),rgb(0x3a4657),rgb(0xeff3fc),rgb(0xb7c3d4),rgb(0xa2c2f1),rgb(0x536074),rgb(0x122b4d)};
    if(slate) return {rgb(0xe8ecf2),rgb(0xf8f9fc),rgb(0xe3ebf6),rgb(0xedf1f7),rgb(0x202938),rgb(0x525f72),rgb(0x406394),rgb(0xc1cad6),rgb(0xffffff)};
    if(dark) return {rgb(0x202c29),rgb(0x303a36),rgb(0x334b40),rgb(0x3b4841),rgb(0xecf2ed),rgb(0xb0c0b7),rgb(0x85ceb0),rgb(0x56655e),rgb(0x103828)};
    return {rgb(0xe8ede8),rgb(0xf9faf6),rgb(0xe3eee6),rgb(0xeff3ed),rgb(0x1a2824),rgb(0x51605a),rgb(0x286954),rgb(0xc5cec7),rgb(0xffffff)};
}
DWORD personal(const wchar_t* name,DWORD fallback) {
    DWORD v=fallback, bytes=sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",name,RRF_RT_REG_DWORD,nullptr,&v,&bytes);
    return v;
}
float ease(float x) { x=std::clamp(x,0.f,1.f); return 1-(1-x)*(1-x)*(1-x); }
float entryEase(float x) {
    if(x<=0 || x>=1)return std::clamp(x,0.f,1.f);
    float lo=0,hi=1;
    for(int i=0;i<10;++i) {
        float t=(lo+hi)*.5f, u=1-t;
        float time=3*u*u*t*.16f+3*u*t*t*.3f+t*t*t;
        if(time<x)lo=t;else hi=t;
    }
    return ease((lo+hi)*.5f);
}
Microsoft::WRL::ComPtr<ID2D1PathGeometry> groupOutline(ID2D1DeviceContext* dc,D2D1_RECT_F parent,D2D1_RECT_F band) {
    std::array<D2D1_POINT_2F,8> corners;
    int count=0;
    auto add=[&](float x,float y){ corners[count++]={x,y}; };
    add(parent.left,parent.top); add(parent.right,parent.top);
    if(parent.right<band.right) { add(parent.right,band.top); add(band.right,band.top); }
    add(band.right,band.bottom); add(band.left,band.bottom);
    if(parent.left>band.left) { add(band.left,band.top); add(parent.left,band.top); }

    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    dc->GetFactory(&factory);
    if(FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return {};
    auto tangent=[](D2D1_POINT_2F from,D2D1_POINT_2F toward) {
        const float dx=toward.x-from.x,dy=toward.y-from.y;
        const float length=std::abs(dx)+std::abs(dy);
        const float fraction=length>0?std::min(.5f,15.f/length):0.f;
        return D2D1::Point2F(from.x+dx*fraction,from.y+dy*fraction);
    };
    for(int i=0;i<count;++i) {
        const auto point=corners[i];
        const auto entry=tangent(point,corners[(i+count-1)%count]);
        const auto exit=tangent(point,corners[(i+1)%count]);
        if(i==0) sink->BeginFigure(entry,D2D1_FIGURE_BEGIN_FILLED);
        else sink->AddLine(entry);
        sink->AddQuadraticBezier({point,exit});
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if(FAILED(sink->Close())) return {};
    return path;
}
}
Panel::~Panel() { close(); }
void Panel::close() {
    hide(); dropGraphics();
    if(tooltip_) { DestroyWindow(tooltip_); tooltip_=nullptr; }
    if(closeButton_) { DestroyWindow(closeButton_); closeButton_=nullptr; }
    if(hwnd_) { DestroyWindow(hwnd_); hwnd_=nullptr; }
}
void Panel::dropGraphics() {
    surfaceW_=surfaceH_=0; surfaceDpi_=0;
    icons_.clear(); brush_.Reset(); if(dc_) dc_->SetTarget(nullptr);
    wordmarkRoot_.Reset(); wordmark_.Reset(); svgContext_.Reset();
    dc_.Reset(); target_.Reset(); visual_.Reset(); fade_.Reset(); comp_.Reset(); chain_.Reset(); device_.Reset();
    write_.Reset(); wic_.Reset(); heading_.Reset(); title_.Reset(); small_.Reset(); body_.Reset();
}
bool Panel::create(HWND owner) {
    owner_=owner;
    WNDCLASSW c{}; c.hInstance=GetModuleHandleW(nullptr); c.lpfnWndProc=proc;
    c.lpszClassName=L"PaneFerry.Panel"; c.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&c) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return false;
    hwnd_=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_NOREDIRECTIONBITMAP,c.lpszClassName,L"PaneFerry",
        WS_POPUP,0,0,320,200,nullptr,nullptr,c.hInstance,this);
    if(!hwnd_) return false;
    // DWM composites live thumbnails above the panel's own drawing surface.
    closeButton_=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED|WS_EX_TRANSPARENT,
        WC_BUTTONW,L"关闭此窗口",WS_POPUP|BS_PUSHBUTTON,0,0,0,0,hwnd_,nullptr,c.hInstance,nullptr);
    if(!closeButton_) return false;
    closeGroup_=false;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_WIN95_CLASSES}; InitCommonControlsEx(&controls);
    tooltip_=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,
        0,0,0,0,hwnd_,nullptr,c.hInstance,nullptr);
    if(tooltip_) {
        TOOLINFOW tool{sizeof(tool)}; tool.hwnd=hwnd_; tool.uFlags=TTF_SUBCLASS; tool.uId=1;
        tool.lpszText=const_cast<wchar_t*>(L""); GetClientRect(hwnd_,&tool.rect);
        SendMessageW(tooltip_,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
        SendMessageW(tooltip_,TTM_SETMAXTIPWIDTH,0,520);
    }
    return probe();
}
bool Panel::probe() {
    if(!hwnd_) return false;
    if(!device_ || FAILED(device_->GetDeviceRemovedReason())) { dropGraphics(); if(!graphics()) { dropGraphics(); return false; } }
    Session empty;
    if(!draw(empty,0)) { dropGraphics(); return false; }
    return true;
}
bool Panel::graphics() {
    UINT flags=D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,nullptr,0,D3D11_SDK_VERSION,&device_,nullptr,nullptr)) &&
       FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,flags,nullptr,0,D3D11_SDK_VERSION,&device_,nullptr,nullptr))) return false;
    Ptr<IDXGIDevice> dx; Ptr<IDXGIAdapter> adapter; Ptr<IDXGIFactory2> factory;
    if(FAILED(device_.As(&dx)) || FAILED(dx->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;
    Ptr<ID2D1Factory1> d2; Ptr<ID2D1Device> dd;
    if(FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,d2.GetAddressOf())) ||
       FAILED(d2->CreateDevice(dx.Get(),&dd)) || FAILED(dd->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&dc_))) return false;
    DXGI_SWAP_CHAIN_DESC1 desc{}; desc.Width=320; desc.Height=200; desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count=1; desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.BufferCount=2;
    desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; desc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;
    if(FAILED(factory->CreateSwapChainForComposition(device_.Get(),&desc,nullptr,&chain_)) ||
       FAILED(DCompositionCreateDevice(dx.Get(),IID_PPV_ARGS(&comp_))) || FAILED(comp_->CreateTargetForHwnd(hwnd_,TRUE,&target_)) ||
       FAILED(comp_->CreateVisual(&visual_)) || FAILED(visual_->SetContent(chain_.Get())) ||
       FAILED(comp_->CreateEffectGroup(&fade_)) || FAILED(visual_->SetEffect(fade_.Get())) || FAILED(target_->SetRoot(visual_.Get())) || FAILED(comp_->Commit())) return false;
    if(FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(write_.GetAddressOf())))) return false;
    auto format=[&](float size,DWRITE_FONT_WEIGHT weight,Ptr<IDWriteTextFormat>& f) {
        if(FAILED(write_->CreateTextFormat(L"Segoe UI Variable Text",nullptr,weight,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"zh-CN",&f))) return false;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        Ptr<IDWriteInlineObject> ellipsis; DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
        if(SUCCEEDED(write_->CreateEllipsisTrimmingSign(f.Get(),&ellipsis))) f->SetTrimming(&trim,ellipsis.Get());
        return true;
    };
    if(!format(22,DWRITE_FONT_WEIGHT_SEMI_BOLD,heading_) || !format(14,DWRITE_FONT_WEIGHT_SEMI_BOLD,title_) ||
       !format(12,DWRITE_FONT_WEIGHT_NORMAL,small_) || !format(14,DWRITE_FONT_WEIGHT_NORMAL,body_)) return false;
    heading_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    auto module=GetModuleHandleW(nullptr);
    auto resource=FindResourceW(module,L"PANEFERRY_WORDMARK",RT_RCDATA);
    if(resource && SUCCEEDED(dc_.As(&svgContext_))) {
        auto bytes=static_cast<const BYTE*>(LockResource(LoadResource(module,resource)));
        Ptr<IStream> stream;
        if(bytes) stream.Attach(SHCreateMemStream(bytes,SizeofResource(module,resource)));
        if(stream && SUCCEEDED(svgContext_->CreateSvgDocument(stream.Get(),{166,32},&wordmark_)))
            wordmark_->GetRoot(&wordmarkRoot_);
    }
    CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic_));
    return SUCCEEDED(dc_->CreateSolidColorBrush(rgb(0),&brush_)) && surface();
}
bool Panel::surface() {
    RECT r{}; GetClientRect(hwnd_,&r);
    if(groupMotion_.active()) {
        r.right=std::max(r.right,layoutBounds_.right-layoutBounds_.left);
        r.bottom=std::max(r.bottom,layoutBounds_.bottom-layoutBounds_.top);
        if(r.right==surfaceW_ && dpi_==surfaceDpi_) r.bottom=std::max(r.bottom,surfaceH_);
    }
    if(r.right==surfaceW_ && r.bottom==surfaceH_ && dpi_==surfaceDpi_) return true;
    dc_->SetTarget(nullptr);
    if(FAILED(chain_->ResizeBuffers(0,std::max(1L,r.right),std::max(1L,r.bottom),DXGI_FORMAT_UNKNOWN,0))) return false;
    Ptr<IDXGISurface> buffer; Ptr<ID2D1Bitmap1> bitmap;
    auto prop=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),float(dpi_),float(dpi_));
    if(FAILED(chain_->GetBuffer(0,IID_PPV_ARGS(&buffer))) || FAILED(dc_->CreateBitmapFromDxgiSurface(buffer.Get(),&prop,&bitmap))) return false;
    dc_->SetTarget(bitmap.Get()); dc_->SetDpi(float(dpi_),float(dpi_)); surfaceW_=r.right; surfaceH_=r.bottom; surfaceDpi_=dpi_; return true;
}
void Panel::theme(bool slate) {
    closeState_=CloseState::hidden;
    slate_=slate; dark_=personal(L"AppsUseLightTheme",1)==0;
    HIGHCONTRASTW hc{sizeof(hc)}; SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0);
    contrast_=(hc.dwFlags&HCF_HIGHCONTRASTON)!=0;
    BOOL anim=TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&anim,0); motion_=anim && !contrast_;
    BOOL dark=dark_; DwmSetWindowAttribute(hwnd_,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    bool transparent=!contrast_ && personal(L"EnableTransparency",1);
    DWM_SYSTEMBACKDROP_TYPE mat=transparent?DWMSBT_TABBEDWINDOW:DWMSBT_NONE;
    mica_=SUCCEEDED(DwmSetWindowAttribute(hwnd_,DWMWA_SYSTEMBACKDROP_TYPE,&mat,sizeof(mat))) && transparent;
    DWM_WINDOW_CORNER_PREFERENCE corner=DWMWCP_ROUND; DwmSetWindowAttribute(hwnd_,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
    MARGINS margins{-1,-1,-1,-1}; DwmExtendFrameIntoClientArea(hwnd_,&margins);
}
bool Panel::layout(bool placeWindow) {
    MONITORINFOEXW m{}; m.cbSize=sizeof(m); if(!GetMonitorInfoW(monitor_,&m)) return false;
    monitorName_=m.szDevice;
    DEVMODEW mode{}; mode.dmSize=sizeof(mode);
    refreshHz_=EnumDisplaySettingsW(m.szDevice,ENUM_CURRENT_SETTINGS,&mode) && mode.dmDisplayFrequency>1 ? mode.dmDisplayFrequency:60;
    UINT x=96,y=96; if(FAILED(GetDpiForMonitor(monitor_,MDT_EFFECTIVE_DPI,&x,&y))) x=96;
    dpi_=x; float scale=x/96.f;
    float w=(m.rcWork.right-m.rcWork.left)/scale,h=(m.rcWork.bottom-m.rcWork.top)/scale;
    const int referenceColumns=w>=1600?4:w>910?3:2;
    pad_=w<=520?12.f:24.f; gap_=w<=520?8.f:13.f;
    const float maxPanelWidth=w>=1600?std::min(1140.f,w*.78f):w>910?std::min(1024.f,w*.9f):std::min(730.f,w*.94f);
    top_=h<=680?51.f:66.f;
    const int available=std::max(1,static_cast<int>(maxPanelWidth-2*pad_));
    const float referenceWidth=(available-(referenceColumns-1)*gap_)/referenceColumns;
    const float previewHeight=std::clamp((referenceWidth-10)/1.85f,1.f,std::max(1.f,h*.91f-top_-115));
    cardH_=64+previewHeight;
    const float minWidth=std::min(120.f,static_cast<float>(available));
    const float maxWidth=std::clamp(referenceWidth*1.75f,minWidth,static_cast<float>(available));
    const int count=static_cast<int>(items_.size());
    positions_.resize(count);
    for(int i=0;i<count;++i) positions_[i].width=std::clamp(10+previewHeight*aspects_[i],minWidth,maxWidth);
    const std::span<CardPosition> cards=positions_;
    const auto main=cards.first(mainCount_);
    auto widest=[](std::span<const CardPosition> packed) {
        float right=0;
        for(const auto& card:packed) right=std::max(right,card.left+card.width);
        return right;
    };
    const int gap=static_cast<int>(gap_);
    const int mainRows=packRows(main,available,gap);
    width_=std::min(maxPanelWidth,std::max(320.f,widest(main)+2*pad_));
    int inlineRows=0;
    if(inlineParent_>=0) {
        const auto parent=positions_[inlineParent_];
        const auto members=cards.subspan(mainCount_);
        const int innerWidth=std::max(1,static_cast<int>(width_-2*pad_));
        inlineRows=packRows(members,innerWidth,gap);
        const float offset=std::min(parent.left,std::max(0.f,innerWidth-widest(members)));
        for(auto& member:members) { member.left+=offset; member.row+=parent.row+1; }
        for(auto& card:main) if(card.row>parent.row) card.row+=inlineRows;
    }
    const float mainGrid=std::max(0.f,mainRows*(cardH_+gap_)-gap_);
    const float grid=mainGrid+inlineRows*(cardH_+gap_);
    height_=std::min(h*.91f,top_+grid+57); bottom_=height_-51;
    maxScroll_=std::max(0.f,grid-(bottom_-top_)); scroll_=std::clamp(scroll_,0.f,maxScroll_);
    int pw=std::lround(width_*scale),ph=std::lround(height_*scale);
    const int workHeight=m.rcWork.bottom-m.rcWork.top;
    const int mainHeight=std::lround(std::min(h*.91f,top_+mainGrid+57)*scale);
    const int windowTop=m.rcWork.top+std::min((workHeight-mainHeight)/2,workHeight-ph);
    const int windowLeft=m.rcWork.left+(m.rcWork.right-m.rcWork.left-pw)/2;
    layoutBounds_={windowLeft,windowTop,windowLeft+pw,windowTop+ph};
    if(tooltip_) { TOOLINFOW tool{sizeof(tool)}; tool.hwnd=hwnd_; tool.uId=1; tool.rect={0,0,pw,ph}; SendMessageW(tooltip_,TTM_NEWTOOLRECTW,0,reinterpret_cast<LPARAM>(&tool)); }
    return !placeWindow || SetWindowPos(hwnd_,HWND_TOPMOST,windowLeft,windowTop,pw,ph,SWP_NOACTIVATE)!=FALSE;
}
bool Panel::sameMonitor() const {
    MONITORINFOEXW m{}; m.cbSize=sizeof(m); return GetMonitorInfoW(monitor_,&m) && monitorName_==m.szDevice;
}
bool Panel::relayout() {
    groupMotion_={}; previewDirty_=true;
    return layout() && surface();
}
D2D1_RECT_F Panel::layoutCard(int i) const {
    if(i<0 || i>=static_cast<int>(positions_.size())) return {};
    const auto& position=positions_[i];
    const float x=pad_+position.left,y=top_+position.row*(cardH_+gap_)-scroll_;
    return {x,y,x+position.width,y+cardH_};
}
D2D1_RECT_F Panel::card(int i) const {
    auto r=layoutCard(i);
    if(i<0 || !groupMotion_.active()) return r;
    const float progress=groupMotion_.progress;
    if(i<static_cast<int>(groupMotion_.fromCards.size())) {
        const auto from=groupMotion_.fromCards[i];
        return {std::lerp(from.left,r.left,progress),std::lerp(from.top,r.top,progress),
            std::lerp(from.right,r.right,progress),std::lerp(from.bottom,r.bottom,progress)};
    }
    if(inlineParent_>=0) {
        const float offset=card(inlineParent_).top-layoutCard(inlineParent_).top-6.f*(1-progress);
        r.top+=offset; r.bottom+=offset;
    }
    return r;
}
float Panel::frameHeight() const {
    if(!groupMotion_.active()) return height_;
    const auto from=groupMotion_.fromBounds;
    return std::lerp((from.bottom-from.top)*96.f/dpi_,height_,groupMotion_.progress);
}
float Panel::slotBottom(int slot) const {
    if(slot>=mainCount_ && inlineParent_>=0 && groupMotion_.active())
        return std::min(frameBottom(),groupMotion_.revealedBottom);
    return frameBottom();
}
D2D1_RECT_F Panel::inlineBounds() const {
    auto bounds=card(mainCount_);
    for(int i=mainCount_+1;i<static_cast<int>(items_.size());++i) {
        const auto member=card(i);
        bounds.left=std::min(bounds.left,member.left);
        bounds.top=std::min(bounds.top,member.top);
        bounds.right=std::max(bounds.right,member.right);
        bounds.bottom=std::max(bounds.bottom,member.bottom);
    }
    return bounds;
}
void Panel::reveal(int i) {
    if(i<0) return; auto r=layoutCard(i); float before=scroll_;
    if(r.top<top_) scroll_+=r.top-top_; else if(r.bottom>bottom_) scroll_+=r.bottom-bottom_;
    scroll_=std::clamp(scroll_,0.f,maxScroll_); if(scroll_!=before)previewDirty_=true;
}
bool Panel::open(HMONITOR monitor,const std::vector<Window>& windows,const Session& session,GroupDisplay display) {
    hoverGroups_=display==GroupDisplay::hover;
    monitor_=monitor;
    if(!updateItems(windows,session)) return false;
    placeholderDirty_=false; scroll_=0; hover_=-1;
    lastSelected_=oldSelected_=-1; opened_=GetTickCount64();
    previewDirty_=true; previewAnimating_=false;
    if(!layout()) return false;
    reveal(session.selected()); theme(slate_);
    // A reused panel must submit the new selection before its HWND becomes visible.
    return surface() && draw(session,0);
}
void Panel::showPrepared() { ShowWindow(hwnd_,SW_SHOWNOACTIVATE); }
HRESULT Panel::showInlineGroup(int slot,const std::vector<Window>& windows,const Session& s) {
    if(!hoverGroups_ || s.groupSize(slot)<2) slot=-1;
    if(inlineParent_==slot) return S_FALSE;
    GroupMotion next;
    if(motion_ && visible() && GetWindowRect(hwnd_,&next.fromBounds)) {
        next.fromCards.reserve(mainCount_);
        for(int i=0;i<mainCount_;++i) next.fromCards.push_back(card(i));
        next.progress=0;
    }
    groupMotion_=std::move(next);
    if(inlineParent_<0) overviewScroll_=scroll_;
    else if(slot<0) scroll_=overviewScroll_;
    inlineParent_=slot;
    return updateItems(windows,s,true)?S_OK:E_FAIL;
}
bool Panel::updateItems(const std::vector<Window>& windows,const Session& s,bool moveInline) {
    const int oldCount=static_cast<int>(items_.size());
    const int nextMain=static_cast<int>(s.slots().size());
    const bool viewChanged=showingGroup_!=s.inGroup() || mainCount_!=nextMain;
    showingGroup_=s.inGroup();
    mainCount_=nextMain;
    if(viewChanged) {
        cancelGroupHover();
        inlineParent_=-1; clearPreviews(); items_.clear(); availability_.clear(); aspects_.clear();
        if(tooltip_) SendMessageW(tooltip_,TTM_POP,0,0);
        scroll_=0; hover_=lastSelected_=oldSelected_=-1; frameTracked_=false;
    }
    if(inlineParent_>=0 && s.groupSize(inlineParent_)<2) { inlineParent_=-1; scroll_=overviewScroll_; }
    const auto members=s.groupMembers(inlineParent_);
    valid_=s.slots();
    valid_.insert(valid_.end(),members.begin(),members.end());
    items_.resize(valid_.size()); availability_.resize(items_.size()); groupSizes_.resize(items_.size());
    aspects_.resize(items_.size(),DefaultAspect);
    for(auto it=thumbs_.lower_bound(static_cast<int>(items_.size()));it!=thumbs_.end();) {
        if(it->second.handle) DwmUnregisterThumbnail(it->second.handle);
        it=thumbs_.erase(it);
    }
    for(int i=0;i<static_cast<int>(items_.size());++i) {
        groupSizes_[i]=i<mainCount_?s.groupSize(i):0;
        if(!valid_[i]) continue;
        auto match=std::find_if(windows.begin(),windows.end(),[&](const Window& w){return w.id()==valid_[i];});
        if(match==windows.end()) continue;
        if(items_[i].root!=match->root || (moveInline && i>=mainCount_)) aspects_[i]=windowAspect(match->target);
        if(items_[i].target!=match->target) availability_[i]=0;
        items_[i]=*match;
    }
    groupName_=showingGroup_ && s.active()?items_[s.selected()].app:L"";
    previewDirty_=true;
    if(viewChanged || moveInline || oldCount!=static_cast<int>(items_.size())) {
        ++generation_;
        if(visible()) {
            if(moveInline && groupMotion_.active()) {
                // Allocate for both heights once. The frame loop only moves the window.
                if(!layout(false) || !surface()) return false;
                groupMotion_.started=std::chrono::steady_clock::now();
            } else if(!relayout()) return false;
            if(moveInline && inlineParent_>=0 && positions_.size()>static_cast<size_t>(mainCount_)) {
                const auto first=std::min_element(positions_.begin()+mainCount_,positions_.end(),
                    [](const auto& a,const auto& b){return a.row<b.row;});
                reveal(static_cast<int>(first-positions_.begin()));
            }
            if(trackingPointer_) {
                POINT point=lastPointer_; ScreenToClient(hwnd_,&point); hover(slotAt(point));
            }
            NotifyWinEvent(EVENT_OBJECT_REORDER,hwnd_,OBJID_CLIENT,CHILDID_SELF);
        }
    } else if(hover_>=0) hover(hover_);
    return true;
}
void Panel::clearPreviews() {
    for(auto& [i,p]:thumbs_) if(p.handle) DwmUnregisterThumbnail(p.handle);
    thumbs_.clear();
}
void Panel::hide() {
    cancelGroupHover();
    trackingPointer_=false;
    if(closeButton_) ShowWindow(closeButton_,SW_HIDE);
    closeTarget_=pressedClose_=0;
    if(hwnd_ && GetCapture()==hwnd_) ReleaseCapture();
    groupMotion_={};
    inlineParent_=-1;
    if(tooltip_) SendMessageW(tooltip_,TTM_POP,0,0);
    if(hwnd_) ShowWindow(hwnd_,SW_HIDE);
    clearPreviews(); items_.clear(); valid_.clear(); availability_.clear(); icons_.clear(); frameTracked_=false; paintId_=0;
    aspects_.clear(); positions_.clear();
    groupSizes_.clear(); groupName_.clear(); showingGroup_=false; hover_=-1; mainCount_=0;
}
void Panel::text(const std::wstring& str,D2D1_RECT_F r,IDWriteTextFormat* f,Color color) {
    brush_->SetColor(color); dc_->DrawTextW(str.c_str(),static_cast<UINT32>(str.size()),f,r,brush_.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
ID2D1Bitmap* Panel::icon(HICON h) {
    if(!wic_ || !h) return nullptr;
    auto [it,first]=icons_.try_emplace(h); if(!first) return it->second.Get();
    Ptr<IWICBitmap> src; Ptr<IWICFormatConverter> conv;
    if(SUCCEEDED(wic_->CreateBitmapFromHICON(h,&src)) && SUCCEEDED(wic_->CreateFormatConverter(&conv)) &&
       SUCCEEDED(conv->Initialize(src.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))
        dc_->CreateBitmapFromWicBitmap(conv.Get(),nullptr,&it->second);
    return it->second.Get();
}
bool Panel::draw(const Session& s,UINT presentFlags) {
    if(!dc_ || positions_.size()!=items_.size()) return false;
    const auto c=colors(slate_,dark_,contrast_); const auto now=GetTickCount64();
    const bool moving=groupMotion_.active();
    const float previousProgress=groupMotion_.progress, previousBottom=groupMotion_.revealedBottom;
    if(moving) {
        const auto elapsed=std::chrono::steady_clock::now()-groupMotion_.started;
        const float duration=inlineParent_>=0?220.f:160.f;
        const float t=motion_?std::clamp(std::chrono::duration<float,std::milli>(elapsed).count()/duration,0.f,1.f):1.f;
        groupMotion_.progress=t*t*(3.f-2.f*t);
    }
    const float gridBottom=frameBottom();
    dc_->BeginDraw(); auto base=c.base; base.a=mica_?.77f:1.f; dc_->Clear(base);
    auto rounded=[&](D2D1_RECT_F r,float rad,Color fill) {
        brush_->SetColor(fill); dc_->FillRoundedRectangle(D2D1::RoundedRect(r,rad,rad),brush_.Get());
    };
    const float brandWidth=std::clamp(width_-2*(pad_+80.f),0.f,166.f);
    if(showingGroup_) {
        rounded({pad_,(top_-28)/2,pad_+65,(top_+28)/2},5,c.card);
        text(L"‹ 返回",{pad_+8,0,pad_+65,top_},small_.Get(),c.ink);
        if(brandWidth>0) text(groupName_,{pad_+80,0,width_-pad_-80,top_},heading_.Get(),c.ink);
    } else if(brandWidth>0) {
        if(wordmarkRoot_ && SUCCEEDED(wordmarkRoot_->SetAttributeValue(L"color",contrast_?c.ink:c.accent))) {
            float scale=brandWidth/166.f;
            dc_->SetTransform(D2D1::Matrix3x2F::Scale(scale,scale) *
                D2D1::Matrix3x2F::Translation((width_-brandWidth)/2,(top_-32*scale)/2));
            svgContext_->DrawSvgDocument(wordmark_.Get());
            dc_->SetTransform(D2D1::Matrix3x2F::Identity());
        } else {
            text(L"PaneFerry",{(width_-brandWidth)/2,0,(width_+brandWidth)/2,top_},heading_.Get(),c.ink);
        }
    }
    small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    text(std::to_wstring(s.windowCount())+L" 个窗口",{pad_,0,width_-pad_,top_},small_.Get(),c.muted);
    small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    std::copy(s.slots().begin(),s.slots().end(),valid_.begin());
    if(lastSelected_!=s.selected()) { oldSelected_=lastSelected_; lastSelected_=s.selected(); changed_=now;
        if(visible() && lastSelected_>=0) NotifyWinEvent(EVENT_OBJECT_SELECTION,hwnd_,OBJID_CLIENT,lastSelected_+1);
    }
    if(inlineParent_>=0) {
        const float inset=std::min(5.f,gap_/2-1.f);
        auto parent=card(inlineParent_);
        const auto members=inlineBounds();
        if(moving) groupMotion_.revealedBottom=std::lerp(parent.bottom,members.bottom,groupMotion_.progress);
        const float revealed=moving?groupMotion_.revealedBottom:members.bottom;
        const float spread=std::clamp((revealed-parent.bottom)/(members.top-parent.bottom),0.f,1.f);
        const D2D1_RECT_F band{std::lerp(parent.left,std::min(parent.left,members.left),spread)-inset,
                             std::min(members.top-inset,revealed),
                             std::lerp(parent.right,std::max(parent.right,members.right),spread)+inset,revealed+inset};
        parent={parent.left-inset,parent.top-inset,parent.right+inset,parent.bottom+inset};
        dc_->PushAxisAlignedClip({0,top_-inset-2,width_,gridBottom+inset+2},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if(auto outline=groupOutline(dc_.Get(),parent,band)) {
            brush_->SetColor(contrast_?c.base:c.selected); dc_->FillGeometry(outline.Get(),brush_.Get());
            brush_->SetColor(c.accent); dc_->DrawGeometry(outline.Get(),brush_.Get(),contrast_?3.f:2.f);
        } else {
            brush_->SetColor(c.accent); dc_->DrawRoundedRectangle(D2D1::RoundedRect(band,14,14),brush_.Get(),2);
        }
        dc_->PopAxisAlignedClip();
    }
    dc_->PushAxisAlignedClip({0,top_-1,width_,gridBottom+1},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for(int i=0;i<static_cast<int>(items_.size());++i) {
        const auto r=card(i);
        const float limit=slotBottom(i);
        if(limit<=top_ || r.bottom<=top_ || r.top>=limit) continue;
        if(limit<gridBottom) dc_->PushAxisAlignedClip({0,top_-1,width_,limit},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        bool valid=valid_[i]!=0, selected=valid && i==s.selected(), expanded=i==inlineParent_;
        rounded(r,13,selected?c.selected:hover_==i && valid?c.hover:c.card);
        auto line=selected && !expanded?c.accent:c.line;
        if(i==oldSelected_ && motion_ && now-changed_<75 && !selected && !expanded) {
            float a=.42f*(1-ease((now-changed_)/75.f));
            line={line.r+(c.accent.r-line.r)*a,line.g+(c.accent.g-line.g)*a,line.b+(c.accent.b-line.b)*a,1};
        }
        brush_->SetColor(line); dc_->DrawRoundedRectangle(D2D1::RoundedRect(r,13,13),brush_.Get(),selected && !expanded?(contrast_?3.f:2.f):1.f);
        D2D1_RECT_F preview{r.left+5,r.top+5,r.right-5,r.bottom-54};
        rounded(preview,8,c.base); float mid=(preview.top+preview.bottom)/2;
        auto bmp=valid?icon(items_[i].icon):nullptr;
        if(!valid || availability_[i]!=1) {
            if(bmp) { float x=(r.left+r.right)/2; dc_->DrawBitmap(bmp,{x-13,mid-23,x+13,mid+3}); }
            small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            auto label=!valid?L"窗口已关闭":availability_[i]==2?L"预览不可用":L"正在准备预览";
            text(label,{preview.left,mid+4,preview.right,mid+26},small_.Get(),c.muted);
            small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        float left=r.left+13;
        const bool compact=r.right-r.left<176.f;
        if(bmp) {
            if(compact) dc_->DrawBitmap(bmp,{left,r.bottom-23,left+16,r.bottom-7});
            else dc_->DrawBitmap(bmp,{left,r.bottom-40,left+24,r.bottom-16});
        }
        const float titleLeft=compact?left:left+32;
        const float titleRight=r.right-(compact && !selected?13.f:34.f);
        text(items_[i].title,{titleLeft,r.bottom-49,titleRight,r.bottom-24},title_.Get(),valid?c.ink:c.muted);
        const bool grouped=groupSizes_[i]>1;
        const float appLeft=left+(compact?21.f:32.f);
        const float appRight=r.right-(grouped?84.f:15.f);
        if(appRight>appLeft) text(items_[i].app,{appLeft,r.bottom-25,appRight,r.bottom-5},small_.Get(),c.muted);
        if(grouped) {
            small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            text(std::to_wstring(groupSizes_[i])+L" 个窗口",{r.right-82,r.bottom-25,r.right-26,r.bottom-5},small_.Get(),c.accent);
            small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            const float x=r.right-18,y=r.bottom-15;
            brush_->SetColor(c.accent);
            if(hoverGroups_) {
                const float d=expanded?-2.5f:2.5f;
                dc_->DrawLine({x-4,y-d},{x,y+d},brush_.Get(),1.4f);
                dc_->DrawLine({x,y+d},{x+4,y-d},brush_.Get(),1.4f);
            } else {
                dc_->DrawLine({x-2,y-4},{x+2,y},brush_.Get(),1.4f);
                dc_->DrawLine({x+2,y},{x-2,y+4},brush_.Get(),1.4f);
            }
        }
        if(selected) {
            float x=r.right-20,y=r.bottom-28; brush_->SetColor(c.accent); dc_->FillEllipse({{x,y},10,10},brush_.Get());
            brush_->SetColor(c.on); dc_->DrawLine({x-5,y},{x-1,y+4},brush_.Get(),1.8f); dc_->DrawLine({x-1,y+4},{x+6,y-4},brush_.Get(),1.8f);
        }
        if(limit<gridBottom) dc_->PopAxisAlignedClip();
    }
    dc_->PopAxisAlignedClip();
    body_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    const bool canOpen=s.groupSize(s.selected())>1;
    const bool shortConfirm=canOpen || width_<300;
    const float browseWidth=showingGroup_?80.f:canOpen?103.f:75.f;
    const float confirmWidth=pinnedHint_?(shortConfirm?71.f:112.f):88.f;
    float x=(width_-browseWidth-confirmWidth-80)/2, mid=gridBottom+25.5f;
    auto cap=[&](const wchar_t* key,float w) {
        D2D1_RECT_F r{x,mid-10,x+w,mid+10}; rounded(r,4,c.card);
        brush_->SetColor(c.line); dc_->DrawRoundedRectangle(D2D1::RoundedRect(r,4,4),brush_.Get(),1);
        small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); text(key,r,small_.Get(),c.ink);
        small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING); x+=w+5;
    };
    auto hint=[&](const wchar_t* label,float w) {
        text(label,{x,mid-12,x+w,mid+12},small_.Get(),c.muted); x+=w;
    };
    if(showingGroup_) { cap(L"退格",33); hint(L"返回",28); }
    else if(canOpen) { cap(L"Space",42); hint(L"查看组",42); }
    else { cap(L"Tab",28); hint(L"浏览",28); }
    hint(L"·",14);
    if(pinnedHint_) { cap(L"Enter",38); hint(shortConfirm?L"切换":L"或点击切换",shortConfirm?28.f:69.f); }
    else { hint(L"松开",29); cap(L"Alt",26); hint(L"切换",28); }
    hint(L"·",14); cap(L"Esc",29); hint(L"取消",32);
    if(FAILED(dc_->EndDraw())) return false;
    animationPending_=motion_ && (now-opened_<115 || now-changed_<75);
    float entry=motion_?entryEase((now-opened_)/115.f):1.f;
    fade_->SetOpacity(.88f+.12f*entry);
    float z=.985f+.015f*entry;
    visual_->SetTransform(D2D1::Matrix3x2F::Scale(z,z,D2D1::Point2F(width_*dpi_/192.f,frameHeight()*dpi_/192.f)));
    auto present=chain_->Present(0,presentFlags);
    if((presentFlags & DXGI_PRESENT_DO_NOT_WAIT) && present==DXGI_ERROR_WAS_STILL_DRAWING) {
        groupMotion_.progress=previousProgress;
        groupMotion_.revealedBottom=previousBottom;
        animationPending_=true;
        return true;
    }
    if(present!=S_OK || FAILED(comp_->Commit())) return false;
    if(moving) {
        const auto& from=groupMotion_.fromBounds;
        auto edge=[&](LONG start,LONG end) {
            return std::lround(std::lerp(float(start),float(end),groupMotion_.progress));
        };
        const RECT next{edge(from.left,layoutBounds_.left),edge(from.top,layoutBounds_.top),
                        edge(from.right,layoutBounds_.right),edge(from.bottom,layoutBounds_.bottom)};
        RECT current{};
        if(!GetWindowRect(hwnd_,&current)) return false;
        if(!EqualRect(&current,&next) && !SetWindowPos(hwnd_,nullptr,next.left,next.top,next.right-next.left,next.bottom-next.top,
            SWP_NOACTIVATE|SWP_NOZORDER)) return false;
        previewDirty_=true;
        if(groupMotion_.progress>=1.f) groupMotion_={};
        else animationPending_=true;
    }
    updateCloseButton();
    if(s.target()!=paintId_ || !frameTracked_) {
        paintId_=s.target(); frameTracked_=false;
        if(paintId_) {
            auto r=card(s.selected());
            if(r.top>=top_-1 && r.bottom<=gridBottom+1 && SUCCEEDED(chain_->GetLastPresentCount(&paintFrame_))) {
                paintTime_=GetTickCount(); frameTracked_=true;
            }
        }
    }
    return true;
}
bool Panel::selectionShownBy(Id id,DWORD releaseTime) {
    if(!visible() || !frameTracked_ || id!=paintId_) return false;
    DXGI_FRAME_STATISTICS st{};
    if(FAILED(chain_->GetFrameStatistics(&st)) || static_cast<INT>(st.PresentCount-paintFrame_)<0) return false;
    LARGE_INTEGER qpc{},freq{}; QueryPerformanceCounter(&qpc); QueryPerformanceFrequency(&freq);
    if(!st.SyncQPCTime.QuadPart || st.SyncQPCTime.QuadPart>qpc.QuadPart) return false;
    DWORD sample=GetTickCount()-static_cast<DWORD>((qpc.QuadPart-st.SyncQPCTime.QuadPart)*1000/freq.QuadPart);
    return static_cast<LONG>(sample-paintTime_)>=0 && static_cast<LONG>(releaseTime-sample)>0;
}

void Panel::previews(ULONGLONG now) {
    const float scale=dpi_/96.f; previewAnimating_=false;
    for(int i=0;i<static_cast<int>(items_.size());++i) {
        auto r=card(i); r.left+=6; r.right-=6; r.top+=6; r.bottom-=55;
        HWND source=items_[i].target;
        const float limit=slotBottom(i);
        bool visibleSlot=valid_[i] && limit>top_ && r.bottom>top_ && r.top<limit && IsWindow(source);
        auto state=[&](int next){if(availability_[i]!=next){availability_[i]=next;placeholderDirty_=true;}};
        DWORD affinity{};
        if(visibleSlot && GetWindowDisplayAffinity(source,&affinity) && affinity!=WDA_NONE) {
            state(2); visibleSlot=false;
        }
        auto it=thumbs_.find(i);
        if(it!=thumbs_.end() && (!visibleSlot || it->second.source!=source)) {
            if(it->second.handle) DwmUnregisterThumbnail(it->second.handle);
            thumbs_.erase(it);
        }
        if(!visibleSlot) continue;
        auto& p=thumbs_[i];
        if(!p.handle) {
            if(p.born && now-p.born<1000) continue;
            p.source=source; p.born=now; p.dest={}; p.crop={}; p.opacity=0;
            if(FAILED(DwmRegisterThumbnail(hwnd_,source,&p.handle))) { p.handle=nullptr; state(2); continue; }
        }
        if(FAILED(DwmQueryThumbnailSourceSize(p.handle,&p.size)) || p.size.cx<=0 || p.size.cy<=0) {
            DwmUnregisterThumbnail(p.handle); p.handle=nullptr; state(2); continue;
        }
        float fit=std::min((r.right-r.left)/p.size.cx,(r.bottom-r.top)/p.size.cy);
        const float w=p.size.cx*fit,h=p.size.cy*fit,x=(r.left+r.right-w)/2,y=(r.top+r.bottom-h)/2;
        const float low=std::max(top_,y),high=std::min(limit,y+h);
        float entry=motion_?entryEase((now-opened_)/115.f):1.f;
        float z=.985f+.015f*entry;
        auto px=[&](float v){return std::lround((width_*.5f+(v-width_*.5f)*z)*scale);};
        const float centerY=frameHeight()*.5f;
        auto py=[&](float v){return std::lround((centerY+(v-centerY)*z)*scale);};
        RECT dest{px(x),py(low),px(x+w),py(high)};
        RECT crop{0,std::clamp(std::lround((low-y)/fit),0L,p.size.cy),p.size.cx,std::clamp(std::lround((high-y)/fit),0L,p.size.cy)};
        BOOL show=dest.bottom>dest.top && crop.bottom>crop.top;
        if(!show) { dest={}; crop={}; }
        BYTE opacity=motion_?static_cast<BYTE>(255*(.32f+.68f*ease((now-p.born)/90.f))):255;
        if(opacity<255) previewAnimating_=true;
        if(EqualRect(&dest,&p.dest) && EqualRect(&crop,&p.crop) && p.opacity==opacity) continue;
        DWM_THUMBNAIL_PROPERTIES prop{};
        prop.dwFlags=DWM_TNP_VISIBLE|DWM_TNP_OPACITY;
        if(show) prop.dwFlags|=DWM_TNP_RECTDESTINATION|DWM_TNP_RECTSOURCE;
        prop.fVisible=show; prop.opacity=opacity; prop.rcDestination=dest; prop.rcSource=crop;
        if(FAILED(DwmUpdateThumbnailProperties(p.handle,&prop))) { DwmUnregisterThumbnail(p.handle); p.handle=nullptr; state(2); continue; }
        p.dest=dest; p.crop=crop; p.opacity=opacity; state(show?1:0);
    }
}
LONGLONG Panel::nextFrameInterval() const {
    const auto now=GetTickCount64();
    bool rapid=animationPending_ || (motion_ && std::any_of(thumbs_.begin(),thumbs_.end(),[&](const auto& entry){
        return entry.second.handle && now-entry.second.born<100;
    }));
    return rapid ? 10000000LL/std::clamp(refreshHz_,24u,360u) : 800000LL;
}
bool Panel::tick(const Session& s,bool alreadyDrawn) {
    if(!visible()) return true;
    auto now=GetTickCount64();
    if((animationPending_ || placeholderDirty_) && !alreadyDrawn && !draw(s)) return false;
    placeholderDirty_=false;
    if(previewDirty_ || previewAnimating_ || now-opened_<140 || now-previewChecked_>=200) {
        previews(now); previewChecked_=now; previewDirty_=false;
    }
    return true;
}
bool Panel::paintCloseButton(const RECT& bounds,CloseState state) const {
    SIZE size{bounds.right-bounds.left,bounds.bottom-bounds.top};
    Ptr<ID2D1Factory> factory;
    dc_->GetFactory(&factory);
    Ptr<ID2D1DCRenderTarget> paint;
    const auto properties=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),float(dpi_),float(dpi_));
    if(FAILED(factory->CreateDCRenderTarget(&properties,&paint))) return false;
    Ptr<ID2D1SolidColorBrush> ink;
    if(FAILED(paint->CreateSolidColorBrush(rgb(0),&ink))) return false;
    BITMAPINFO info{}; auto& header=info.bmiHeader;
    header.biSize=sizeof(header); header.biWidth=size.cx; header.biHeight=-size.cy;
    header.biPlanes=1; header.biBitCount=32; header.biCompression=BI_RGB;
    void* pixels{};
    HDC memory=CreateCompatibleDC(nullptr);
    if(!memory) return false;
    HBITMAP bitmap=CreateDIBSection(memory,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    HGDIOBJ prior=bitmap?SelectObject(memory,bitmap):nullptr;
    RECT local{0,0,size.cx,size.cy};
    bool drawn=false;
    if(prior && SUCCEEDED(paint->BindDC(memory,&local))) {
        const auto c=colors(slate_,dark_,contrast_);
        const bool hot=state!=CloseState::normal, down=state==CloseState::pressed;
        Color fill=c.card, glyph=c.ink;
        if(hot) {
            fill=contrast_?sys(COLOR_HIGHLIGHT):rgb(down?0x903c40:dark_?0xa6464a:0xb14648);
            glyph=contrast_?sys(COLOR_HIGHLIGHTTEXT):rgb(0xffffff);
        }
        paint->BeginDraw(); paint->Clear(rgb(0,0));
        const float inset=down?3.f:2.f;
        const auto face=D2D1::RoundedRect({inset,inset,CloseSize-inset,CloseSize-inset},8.f,8.f);
        ink->SetColor(fill); paint->FillRoundedRectangle(face,ink.Get());
        ink->SetColor(contrast_?glyph:hot?fill:c.line);
        paint->DrawRoundedRectangle(face,ink.Get(),1.f);
        paint->SetTransform(D2D1::Matrix3x2F::Rotation(45.f,{16,16}));
        ink->SetColor(glyph);
        paint->FillRoundedRectangle(D2D1::RoundedRect({9,15,23,17},1,1),ink.Get());
        paint->FillRoundedRectangle(D2D1::RoundedRect({15,9,17,23},1,1),ink.Get());
        if(SUCCEEDED(paint->EndDraw())) {
            POINT dest{bounds.left,bounds.top},src{};
            BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            drawn=UpdateLayeredWindow(closeButton_,nullptr,&dest,&size,memory,&src,0,&blend,ULW_ALPHA)!=FALSE;
        }
    }
    if(prior) SelectObject(memory,prior);
    if(bitmap) DeleteObject(bitmap);
    DeleteDC(memory);
    return drawn;
}
void Panel::updateCloseButton() {
    if(!closeButton_) return;
    const Id target=trackingPointer_?slotId(hover_):0;
    const auto r=card(hover_);
    POINT client=lastPointer_; ScreenToClient(hwnd_,&client);
    if(!target || !visible() || slotAt(client)!=hover_ || r.top+CloseInset<top_ ||
       r.top+CloseInset+CloseSize>slotBottom(hover_)) {
        if(closeTarget_) ShowWindow(closeButton_,SW_HIDE);
        closeTarget_=0;
        return;
    }
    const float scale=dpi_/96.f;
    POINT pos{std::lround((r.right-CloseInset-CloseSize)*scale),std::lround((r.top+CloseInset)*scale)};
    ClientToScreen(hwnd_,&pos);
    const LONG size=std::lround(CloseSize*scale);
    const RECT bounds{pos.x,pos.y,pos.x+size,pos.y+size};
    const bool hot=PtInRect(&bounds,lastPointer_)!=FALSE;
    const bool group=groupSizes_[hover_]>1;
    const bool pressed=pressedClose_==target && pressedCloseSlot_==hover_ && pressedCloseGroup_==group;
    const auto state=hot?(pressed?CloseState::pressed:CloseState::hot):CloseState::normal;
    const bool changed=closeTarget_!=target || closeState_!=state || closeGroup_!=group;
    if(state!=closeState_ || size!=closeBounds_.right-closeBounds_.left) {
        if(!paintCloseButton(bounds,state)) { ShowWindow(closeButton_,SW_HIDE); closeTarget_=0; return; }
    } else if(!EqualRect(&bounds,&closeBounds_)) {
        SetWindowPos(closeButton_,nullptr,pos.x,pos.y,0,0,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSIZE);
    }
    if(closeGroup_!=group) {
        SetWindowTextW(closeButton_,group?L"关闭组内全部窗口":L"关闭此窗口");
        closeGroup_=group;
    }
    if(!closeTarget_) ShowWindow(closeButton_,SW_SHOWNOACTIVATE);
    closeState_=state; closeBounds_=bounds; closeTarget_=target;
    if(changed) hover(hover_);
}
void Panel::hover(int i) {
    hover_=i;
    if(!tooltip_) return;
    tipText_=i>=0 && i<static_cast<int>(items_.size())?items_[i].title+L"  ·  "+items_[i].app:L"";
    const bool group=i>=0 && i<static_cast<int>(groupSizes_.size()) && groupSizes_[i]>1;
    if(closeTarget_ && closeTarget_==slotId(i) && PtInRect(&closeBounds_,lastPointer_))
        tipText_=group?L"关闭组内全部 "+std::to_wstring(groupSizes_[i])+L" 个窗口":L"关闭此窗口";
    else if(group)
        tipText_+=L"  ·  "+std::to_wstring(groupSizes_[i])+(hoverGroups_?L" 个窗口，悬停展开":L" 个窗口，点击查看");
    TOOLINFOW tool{sizeof(tool)}; tool.hwnd=hwnd_; tool.uId=1; tool.lpszText=tipText_.data();
    SendMessageW(tooltip_,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));
}
void Panel::cancelGroupHover() {
    if(pendingGroup_<0) return;
    KillTimer(hwnd_,GroupHoverTimer);
    pendingGroup_=-1;
}
void Panel::finishGroupHover() {
    if(pendingGroup_<0) return;
    const auto waited=GetTickCount64()-groupHoverSince_;
    if(waited<GroupHoverMs) {
        if(!SetTimer(hwnd_,GroupHoverTimer,static_cast<UINT>(GroupHoverMs-waited),nullptr)) cancelGroupHover();
        return;
    }
    const int group=pendingGroup_;
    cancelGroupHover();
    POINT point{};
    if(!visible() || !GetCursorPos(&point) || WindowFromPoint(point)!=hwnd_) return;
    ScreenToClient(hwnd_,&point);
    if(slotAt(point)==group && closeSlotAt(point)<0 && !pressedClose_) SendMessageW(owner_,PanelHoverGroup,group,0);
}
void Panel::mouseMoved(POINT point) {
    POINT screen=point; ClientToScreen(hwnd_,&screen);
    if(trackingPointer_ && screen.x==lastPointer_.x && screen.y==lastPointer_.y) return;
    lastPointer_=screen;
    if(!trackingPointer_) {
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd_,0};
        trackingPointer_=TrackMouseEvent(&track)!=FALSE;
    }
    const int slot=slotAt(point);
    const bool changed=slot!=hover_;
    if(changed) hover(slot);
    updateCloseButton();
    int group=-1;
    if(hoverGroups_ && !showingGroup_) {
        if(slot>=0 && slot<mainCount_ && groupSizes_[slot]>1 &&
           (slot==inlineParent_ || (!pressedClose_ && closeSlotAt(point)<0))) group=slot;
        else if(inlineParent_>=0) {
            const float x=point.x*96.f/dpi_,y=point.y*96.f/dpi_;
            const auto parent=card(inlineParent_);
            const auto members=inlineBounds();
            const float end=std::max(members.top,std::min(slotBottom(mainCount_),members.bottom)+5.f);
            // The gaps between the parent and its members are part of the hover target.
            if(slot>=mainCount_ || (slot<0 && x>=pad_-5 && x<=width_-pad_+5 &&
               y>=std::max(top_,parent.top) && y<=std::min(frameBottom(),end))) group=inlineParent_;
        }
    }
    if(group!=pendingGroup_) {
        cancelGroupHover();
        if(group>=0 && group!=inlineParent_ && SetTimer(hwnd_,GroupHoverTimer,GroupHoverMs,nullptr)) {
            pendingGroup_=group;
            groupHoverSince_=GetTickCount64();
        }
    }
    if(group<0 && inlineParent_>=0) SendMessageW(owner_,PanelHoverGroup,static_cast<WPARAM>(-1),0);
    else if(changed) PostMessageW(owner_,PanelLayout,0,0);
}
void Panel::dispatchPendingClick(DWORD start,DWORD release) {
    // A posted Alt-up can overtake an earlier hardware click in the UI queue.
    auto pending=[&](MSG& click,UINT message) {
        return PeekMessageW(&click,hwnd_,message,message,PM_NOREMOVE) && click.hwnd==hwnd_ && click.message==message &&
               static_cast<LONG>(click.time-start)>=0 && static_cast<LONG>(release-click.time)>=0;
    };
    MSG left{},right{};
    const bool hasLeft=pending(left,WM_LBUTTONDOWN),hasRight=pending(right,WM_RBUTTONUP);
    if(!hasLeft && !hasRight) return;
    UINT message=hasRight && (!hasLeft || static_cast<LONG>(right.time-left.time)<0)?WM_RBUTTONUP:WM_LBUTTONDOWN;
    MSG click{}; if(PeekMessageW(&click,hwnd_,message,message,PM_REMOVE)) DispatchMessageW(&click);
}
int Panel::slotAt(POINT p) const {
    float x=p.x*96.f/dpi_,y=p.y*96.f/dpi_;
    if(y<top_ || y>=frameBottom()) return -1;
    for(int i=0;i<static_cast<int>(items_.size());++i) {
        auto r=card(i); if(x>=r.left && x<=r.right && y>=r.top && y<=r.bottom && y<slotBottom(i)) return i;
    } return -1;
}
Id Panel::slotId(int slot) const {
    return slot>=0 && slot<static_cast<int>(valid_.size())?valid_[slot]:0;
}
int Panel::closeSlotAt(POINT client) const {
    const int slot=slotAt(client);
    ClientToScreen(hwnd_,&client);
    return closeTarget_ && closeTarget_==slotId(slot) && PtInRect(&closeBounds_,client)?slot:-1;
}
POINT Panel::menuAnchor(int slot) const {
    auto r=card(slot); float scale=dpi_/96.f;
    POINT pt{LONG(r.left*scale),LONG(std::max(top_,std::min(r.bottom,slotBottom(slot)))*scale)};
    ClientToScreen(hwnd_,&pt); return pt;
}
LRESULT CALLBACK Panel::proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    auto* p=reinterpret_cast<Panel*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(msg==WM_NCCREATE) {
        p=static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
    }
    if(!p) return DefWindowProcW(hwnd,msg,w,l);
    POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    switch(msg) {
        case WM_GETOBJECT: if(static_cast<LONG>(l)==OBJID_CLIENT && p->visible()) return p->accessible(w); break;
        case WM_TIMER: if(w==GroupHoverTimer) { p->finishGroupHover(); return 0; } break;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd,&ps); EndPaint(hwnd,&ps); return 0; }
        case WM_LBUTTONDOWN: {
            const int slot=p->closeSlotAt(pt);
            if(slot>=0) {
                p->pressedClose_=p->closeTarget_;
                p->pressedCloseSlot_=slot;
                p->pressedCloseGroup_=p->closeGroup_;
                p->cancelGroupHover();
                SetCapture(hwnd);
                SendMessageW(p->owner_,PanelPin,0,0);
                p->updateCloseButton();
                return 0;
            }
            float scale=96.f/p->dpi_,x=pt.x*scale,y=pt.y*scale;
            if(p->showingGroup_ && x>=p->pad_ && x<=p->pad_+65 && std::abs(y-p->top_/2)<=14)
                SendMessageW(p->owner_,PanelBack,0,0);
            else SendMessageW(p->owner_,PanelClick,p->slotAt(pt),0);
            return 0;
        }
        case WM_LBUTTONUP: {
            const Id pressed=p->pressedClose_;
            if(!pressed) break;
            const int slot=p->closeSlotAt(pt);
            p->pressedClose_=0;
            if(GetCapture()==hwnd) ReleaseCapture();
            p->updateCloseButton();
            if(slot==p->pressedCloseSlot_ && pressed==p->slotId(slot) && p->pressedCloseGroup_==p->closeGroup_)
                SendMessageW(p->owner_,PanelCloseWindow,slot,static_cast<LPARAM>(pressed));
            return 0;
        }
        case WM_CAPTURECHANGED:
            p->pressedClose_=0; p->updateCloseButton(); return 0;
        case WM_COMMAND:
            if(reinterpret_cast<HWND>(l)==p->closeButton_ && HIWORD(w)==BN_CLICKED && p->closeTarget_ &&
               p->slotId(p->hover_)==p->closeTarget_) {
                SendMessageW(p->owner_,PanelCloseWindow,p->hover_,static_cast<LPARAM>(p->closeTarget_)); return 0;
            }
            break;
        case WM_RBUTTONUP: {
            p->cancelGroupHover();
            int slot=p->slotAt(pt); ClientToScreen(hwnd,&pt);
            if(slot>=0) SendMessageW(p->owner_,PanelContext,slot,MAKELPARAM(pt.x,pt.y));
            return 0;
        }
        case WM_MOUSEMOVE: p->mouseMoved(pt); return 0;
        case WM_MOUSELEAVE:
            p->cancelGroupHover();
            if(p->pressedClose_ && GetCapture()==hwnd) ReleaseCapture();
            p->trackingPointer_=false; p->hover(-1);
            p->updateCloseButton();
            if(p->inlineParent_>=0) SendMessageW(p->owner_,PanelHoverGroup,static_cast<WPARAM>(-1),0);
            else PostMessageW(p->owner_,PanelLayout,0,0);
            return 0;
        case WM_MOUSEWHEEL:
            p->previewDirty_=true; p->scroll_=std::clamp(p->scroll_-GET_WHEEL_DELTA_WPARAM(w)*.8f,0.f,p->maxScroll_);
            PostMessageW(p->owner_,PanelLayout,0,0); return 0;
        case WM_DPICHANGED: PostMessageW(p->owner_,PanelLayout,1,0); return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
