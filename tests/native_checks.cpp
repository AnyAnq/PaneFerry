#include "ui/panel.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <oleacc.h>
#include <propkey.h>
#include <shellapi.h>
#include <shellscalingapi.h>
using namespace ferry;
namespace {
int clickedSlot=-1;
int contextSlot=-1;
int requestedGroup=-2;
Id closedWindow{};
int closedSlot=-1;
bool closePinned{};
bool wentBack=false;
LRESULT CALLBACK fixture(HWND h,UINT m,WPARAM w,LPARAM l) {
    if(m==PanelClick) { clickedSlot=static_cast<int>(w); return 0; }
    if(m==PanelContext) { contextSlot=static_cast<int>(w); return 0; }
    if(m==PanelBack) { wentBack=true; return 0; }
    if(m==PanelPin) { closePinned=true; return 0; }
    if(m==PanelCloseWindow) { closedWindow=static_cast<Id>(l); closedSlot=static_cast<int>(w); return 0; }
    if(m==PanelHoverGroup) { requestedGroup=static_cast<int>(w); return 0; }
    if(m==WM_PAINT) { PAINTSTRUCT ps; auto dc=BeginPaint(h,&ps); RECT r; GetClientRect(h,&r);
        SetDCBrushColor(dc,RGB(185,38,163)); FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH))); EndPaint(h,&ps); return 0; }
    return DefWindowProcW(h,m,w,l);
}
void pump(int ms) {
    ULONGLONG stop=GetTickCount64()+ms;
    do { MSG m; while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } while(GetTickCount64()<stop);
}
HWND closeButtonFor(HWND panel,const wchar_t* label) {
    HWND button{};
    while((button=FindWindowExW(nullptr,button,L"Button",label)) && GetWindow(button,GW_OWNER)!=panel) {}
    return button;
}
bool hoverClose(HWND panel,IAccessible* grid,long child,LPARAM& point) {
    VARIANT item{}; item.vt=VT_I4; item.lVal=child;
    long x{},y{},w{},h{};
    if(!grid || grid->accLocation(&x,&y,&w,&h,item)!=S_OK || !h) return false;
    const LONG offset=std::lround(22*GetDpiForWindow(panel)/96.f);
    POINT cursor{x+w-offset,y+offset};
    if(!SetCursorPos(cursor.x,cursor.y)) return false;
    ScreenToClient(panel,&cursor); point=MAKELPARAM(cursor.x,cursor.y);
    SendMessageW(panel,WM_MOUSEMOVE,0,point); return true;
}
}
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 1;
    int failures=0;
    auto check=[&](bool condition,const char* label){std::printf("%s %s\n",condition?"PASS":"FAIL",label); if(!condition) ++failures;};
    {
        WNDCLASSW c{}; c.lpfnWndProc=fixture; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"PaneFerry.Test.Window"; RegisterClassW(&c);
        auto make=[&](const wchar_t* title,HWND owner=nullptr,int width=400,int height=260,DWORD exStyle=0) {
            HWND h=CreateWindowExW(exStyle,c.lpszClassName,title,WS_OVERLAPPEDWINDOW,20,20,width,height,owner,nullptr,c.hInstance,nullptr);
            ShowWindow(h,SW_SHOWNOACTIVATE); UpdateWindow(h); return h;
        };
        HWND a=make(L"PaneFerry test A",nullptr,780,300), b=make(L"PaneFerry test B",nullptr,200,520);
        HWND modal=make(L"Fixture dialog",a); EnableWindow(a,FALSE);
        HWND other=make(L"PaneFerry test distinct app");
        HWND untitled=make(L""), tool=make(L"",nullptr,200,100,WS_EX_TOOLWINDOW);
        Microsoft::WRL::ComPtr<IPropertyStore> properties;
        PROPVARIANT appId{}; appId.vt=VT_LPWSTR; wchar_t id[]=L"PaneFerry.Test.Distinct"; appId.pwszVal=id;
        bool appIdSet=SUCCEEDED(SHGetPropertyStoreForWindow(other,IID_PPV_ARGS(&properties))) &&
            SUCCEEDED(properties->SetValue(PKEY_AppUserModel_ID,appId));
        Catalog catalog; bool vd=catalog.initialize(); check(vd,"virtual desktop service"); catalog.refresh();
        auto find=[&](HWND h){return std::find_if(catalog.windows().begin(),catalog.windows().end(),[&](auto& item){return item.root==h;});};
        auto ai=find(a),bi=find(b);
        check(ai!=catalog.windows().end() && bi!=catalog.windows().end(),"two independent real windows");
        const auto unnamed=find(untitled);
        Window live;
        check(untitled && unnamed!=catalog.windows().end() && unnamed->title==L"无标题窗口" &&
              catalog.resolve(*unnamed,live) && live.target==untitled && live.title==unnamed->title,
              "untitled independent window is selectable by its fallback title");
        check(tool && find(tool)==catalog.windows().end() && std::count_if(catalog.windows().begin(),catalog.windows().end(),
              [](const Window& w){return w.appProcessId()==GetCurrentProcessId();})==4,
              "process window count includes untitled roots and excludes tool windows and owned dialogs");
        SetWindowTextW(untitled,L"Restored title");
        check(unnamed!=catalog.windows().end() && catalog.resolve(*unnamed,live) && live.title==L"Restored title",
              "resolving an untitled window picks up its new title");
        auto distinct=find(other);
        check(appIdSet && ai!=catalog.windows().end() && bi!=catalog.windows().end() && distinct!=catalog.windows().end() &&
              !ai->appKey.empty() && ai->appKey==bi->appKey && distinct->appKey==L"APP:PANEFERRY.TEST.DISTINCT",
              "same executable groups and a window AppUserModelID takes precedence");
        check(ai!=catalog.windows().end() && !ai->appKey.empty() && catalog.switchableApp(catalog.identity(modal))==ai->appKey &&
              catalog.switchableApp(catalog.identity(other)).empty() && catalog.switchableApp(0).empty(),
              "same-app shortcut resolves owned dialogs and passes through distinct singletons");
        if(appIdSet) { PROPVARIANT empty{}; properties->SetValue(PKEY_AppUserModel_ID,empty); }
        DestroyWindow(other); DestroyWindow(tool); DestroyWindow(untitled);
        check(find(modal)==catalog.windows().end(),"owned dialog excluded as separate card");
        if(ai!=catalog.windows().end()) check(ai->target==modal,"blocked owner resolves dialog");
        SetWindowTextW(a,L"");
        check(ai!=catalog.windows().end() && catalog.resolve(*ai,live) && live.title==L"Fixture dialog",
              "an untitled owner uses its modal title");
        SetWindowTextW(a,L"PaneFerry test A"); SetWindowTextW(modal,L"");
        check(ai!=catalog.windows().end() && catalog.resolve(*ai,live) && live.title==L"PaneFerry test A",
              "an untitled modal keeps its owner's title");
        DestroyWindow(modal); EnableWindow(a,TRUE); catalog.foreground(a); catalog.foreground(b); catalog.refresh();
        ai=find(a); bi=find(b); check(ai!=catalog.windows().end() && bi==catalog.windows().begin() && bi<ai,"foreground MRU");
        Panel p; bool graphics=p.create(a); check(graphics,"D3D11 DComp D2D swap chain and hidden draw");
        if(graphics && ai!=catalog.windows().end() && bi!=catalog.windows().end()) {
            std::vector<Window> list{*ai,*bi}; Session s; s.begin({ai->id(),bi->id()},ai->id(),false);
            HMONITOR monitor=MonitorFromWindow(a,MONITOR_DEFAULTTOPRIMARY);
            check(!p.open(nullptr,list,s) && !p.relayout() && !p.visible(),"invalid monitor fails layout synchronously");
            p.hide();
            p.theme(false); bool shown=p.open(monitor,list,s); if(shown)p.showPrepared(); check(shown,"open grid");
            if(shown) {
                Microsoft::WRL::ComPtr<IAccessible> grid;
                bool accessible=SUCCEEDED(AccessibleObjectFromWindow(p.handle(),static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&grid)));
                wchar_t caption[64]{};
                VARIANT self{}; self.vt=VT_I4; self.lVal=CHILDID_SELF; BSTR gridName{};
                check(GetWindowTextW(p.handle(),caption,64)>0 && wcscmp(caption,L"PaneFerry")==0 &&
                    accessible && SUCCEEDED(grid->get_accName(self,&gridName)) && gridName &&
                    wcscmp(gridName,L"PaneFerry，窗口切换")==0,"window and accessible grid share the PaneFerry name");
                SysFreeString(gridName);
                long children{}; VARIANT item{}; item.vt=VT_I4; item.lVal=2; BSTR name{};
                check(accessible && SUCCEEDED(grid->get_accChildCount(&children)) && children==2 &&
                    SUCCEEDED(grid->get_accName(item,&name)) && name && wcsstr(name,L"PaneFerry test B"),"accessible card count and full title");
                SysFreeString(name);
                DwmFlush(); pump(180); check(p.tick(s),"live preview update"); DwmFlush(); pump(150); check(p.tick(s),"preview fade completed"); DwmFlush(); pump(40);
                const float k=GetDpiForWindow(p.handle())/96.f;
                long wideX{},wideY{},wideW{},wideH{},portraitX{},portraitY{},portraitW{},portraitH{};
                const bool measured=accessible && grid->accLocation(&portraitX,&portraitY,&portraitW,&portraitH,item)==S_OK;
                item.lVal=1;
                check(measured && grid->accLocation(&wideX,&wideY,&wideW,&wideH,item)==S_OK &&
                      wideW>portraitW*3/2 && wideH>0 && wideH==portraitH,"landscape and portrait windows have equal card heights and distinct widths");
                RECT panel{};
                check(GetWindowRect(p.handle(),&panel) && panel.right-std::max(wideX+wideW,portraitX+portraitW)<=LONG(26*k),
                      "panel width follows its widest row without leaving a large right margin");
                POINT pt{wideX+wideW/2,wideY+(wideH-LONG(49*k))/2}; ScreenToClient(p.handle(),&pt);
                int hit=p.slotAt(pt); check(hit==0,"DPI-scaled mouse hit");
                MSG click{};
                bool queued=PostMessageW(p.handle(),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(pt.x,pt.y)) &&
                    PeekMessageW(&click,p.handle(),WM_LBUTTONDOWN,WM_LBUTTONDOWN,PM_NOREMOVE);
                check(queued,"queued mouse selection");
                if(queued) {
                    p.dispatchPendingClick(click.time-2,click.time-1);
                    p.dispatchPendingClick(click.time+1,click.time+2);
                    check(clickedSlot==-1,"release ignores later clicks and clicks from earlier sessions");
                    p.dispatchPendingClick(click.time,click.time);
                    check(clickedSlot==hit && !PeekMessageW(&click,p.handle(),WM_LBUTTONDOWN,WM_LBUTTONDOWN,PM_NOREMOVE),
                          "earlier click reaches its card once before queued release");
                }
                if(PostMessageW(p.handle(),WM_RBUTTONUP,0,MAKELPARAM(pt.x,pt.y)) &&
                   PeekMessageW(&click,p.handle(),WM_RBUTTONUP,WM_RBUTTONUP,PM_NOREMOVE))
                    p.dispatchPendingClick(click.time,click.time);
                check(contextSlot==hit,"an earlier right click reaches its card before queued release");
                ClientToScreen(p.handle(),&pt); HDC screen=GetDC(nullptr); COLORREF pixel=GetPixel(screen,pt.x,pt.y); ReleaseDC(nullptr,screen);
                std::printf("screen sample %lu,%lu,%lu\n",DWORD(GetRValue(pixel)),DWORD(GetGValue(pixel)),DWORD(GetBValue(pixel)));
                check(pixel!=CLR_INVALID && GetRValue(pixel)>145 && GetGValue(pixel)<85 && GetBValue(pixel)>115,"composited thumbnail contains fixture pixels");
                POINT pointer{}; GetCursorPos(&pointer);
                POINT closeAt{wideX+wideW-LONG(22*k),wideY+LONG(22*k)};
                SetCursorPos(closeAt.x,closeAt.y);
                ScreenToClient(p.handle(),&closeAt);
                const auto atButton=MAKELPARAM(closeAt.x,closeAt.y),outside=MAKELPARAM(1,1);
                SendMessageW(p.handle(),WM_MOUSEMOVE,0,atButton);
                DwmFlush(); pump(35);
                HWND button=closeButtonFor(p.handle(),L"关闭此窗口");
                RECT face{};
                check(button && IsWindowVisible(button) && GetWindowRect(button,&face) &&
                      std::abs((face.right-face.left)-LONG(32*k))<=1,"close button is composited over the pointed card");
                screen=GetDC(nullptr);
                const auto fill=GetPixel(screen,face.left+LONG(8*k),face.top+LONG(16*k));
                ReleaseDC(nullptr,screen);
                HIGHCONTRASTW hc{sizeof(hc)}; SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0);
                check(fill!=CLR_INVALID && (hc.dwFlags&HCF_HIGHCONTRASTON?fill==GetSysColor(COLOR_HIGHLIGHT):
                      GetRValue(fill)>GetGValue(fill)+70 && GetBValue(fill)<100),"hover face is visible over the live magenta thumbnail");
                clickedSlot=-1;
                SendMessageW(p.handle(),WM_LBUTTONDOWN,MK_LBUTTON,atButton);
                SendMessageW(p.handle(),WM_LBUTTONUP,0,outside);
                check(closePinned && !closedWindow && clickedSlot==-1,"press pins the panel and dragging out cancels close");
                SendMessageW(p.handle(),WM_LBUTTONDOWN,MK_LBUTTON,atButton);
                SendMessageW(p.handle(),WM_LBUTTONUP,0,atButton);
                check(closedWindow==ai->id() && clickedSlot==-1 && s.target()==bi->id(),"release closes the pointed window without activating the keyboard selection");
                SetCursorPos(pointer.x,pointer.y);
                p.theme(true); check(p.draw(s),"repaint slate");
                s.closed(bi->id()); check(s.target()==ai->id() && p.draw(s),"repaint automatic replacement");
                bool presented=false;
                for(int attempt=0;attempt<16 && !presented;++attempt) {
                    DwmFlush(); pump(12); p.tick(s); presented=p.selectionShownBy(ai->id(),GetTickCount());
                }
                check(presented,"compositor evidence for replacement selection");
                p.hide(); check(!p.visible(),"panel hidden");
            }
            ShowWindow(b,SW_SHOWMINNOACTIVE);
            s.begin({ai->id(),bi->id()},ai->id(),false);
            const bool minimizedShown=p.open(monitor,list,s);
            check(minimizedShown && IsIconic(b) && p.positions().size()==2 && p.positions()[1].width<p.positions()[0].width*2/3,
                  "minimized portrait card uses its restore dimensions");
            if(minimizedShown) {
                check(!p.visible(),"reused panel stays hidden until shown");
                p.showPrepared();
                bool firstFrame=false;
                for(int attempt=0;attempt<16 && !firstFrame;++attempt) {
                    DwmFlush(); pump(12); firstFrame=p.selectionShownBy(bi->id(),GetTickCount());
                }
                check(firstFrame,"new selection was submitted before show without a follow-up draw");
            }
            p.hide(); ShowWindow(b,SW_RESTORE);
            s.begin({ai->id(),bi->id()},ai->id(),false);
            const Id order[]{ai->id(),bi->id()};
            const std::wstring_view keys[]{ai->appKey,bi->appKey}; s.groupBy(order,keys);
            bool groupShown=p.open(monitor,list,s); if(groupShown)p.showPrepared();
            Microsoft::WRL::ComPtr<IAccessible> overview,detail;
            bool overviewReady=groupShown && SUCCEEDED(AccessibleObjectFromWindow(p.handle(),static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&overview)));
            VARIANT item{}; item.vt=VT_I4; item.lVal=1; long children{}; BSTR action{};
            check(overviewReady && overview->get_accChildCount(&children)==S_OK && children==1 &&
                  overview->get_accDefaultAction(item,&action)==S_OK && wcscmp(action,L"查看组内窗口")==0,
                  "group card is a single item with an expand action");
            POINT beforeClose{}; const bool restoreClose=GetCursorPos(&beforeClose)!=FALSE;
            LPARAM closePoint{};
            if(overviewReady && hoverClose(p.handle(),overview.Get(),1,closePoint)) {
                HWND button=closeButtonFor(p.handle(),L"关闭组内全部窗口");
                closedSlot=-1;
                SendMessageW(p.handle(),WM_LBUTTONDOWN,MK_LBUTTON,closePoint);
                SendMessageW(p.handle(),WM_LBUTTONUP,0,closePoint);
                check(button && IsWindowVisible(button) &&
                      closedSlot==0 && closedWindow==bi->id(),"group cover exposes a named close-all button and dispatches the cover slot");
            } else check(false,"hover the group cover close button");
            if(restoreClose) SetCursorPos(beforeClose.x,beforeClose.y);
            SysFreeString(action);
            if(groupShown && s.enterGroup(0)) {
                check(p.updateItems(list,s) && p.draw(s) && overviewReady && overview->get_accChildCount(&children)==S_OK && children==0 &&
                      SUCCEEDED(AccessibleObjectFromWindow(p.handle(),static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&detail))) &&
                      detail->get_accChildCount(&children)==S_OK && children==2,"group detail exposes both windows and refreshes accessibility");
                check(p.slotId(0)==ai->id() && p.slotId(1)==bi->id(),"both group detail cards have their own close target");
                item.lVal=CHILDID_SELF;
                check(detail && detail->accDoDefaultAction(item)==S_OK && wentBack,"accessible return action reaches the panel host");
            } else check(false,"open grouped view");
            p.hide();
            s.leaveGroup();
            bool hoverShown=p.open(monitor,list,s,GroupDisplay::hover);
            if(hoverShown) {
                p.showPrepared();
                const auto scale=GetDpiForWindow(p.handle())/96.f;
                const LONG x=LONG(70*scale),y=LONG(88*scale);
                POINT saved{}; const bool restorePointer=GetCursorPos(&saved)!=FALSE;
                auto move=[&](LONG px,LONG py) {
                    POINT screen{px,py}; ClientToScreen(p.handle(),&screen);
                    if(!SetCursorPos(screen.x,screen.y)) return false;
                    SendMessageW(p.handle(),WM_MOUSEMOVE,0,MAKELPARAM(px,py)); return true;
                };
                requestedGroup=-2;
                Microsoft::WRL::ComPtr<IAccessible> collapsed;
                const bool onClose=SUCCEEDED(AccessibleObjectFromWindow(p.handle(),static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&collapsed))) &&
                    hoverClose(p.handle(),collapsed.Get(),1,closePoint);
                pump(340);
                check(onClose && requestedGroup==-2,"holding on the group close button leaves the cover still");
                check(move(x,y) && requestedGroup==-2,"entering the group does not expand immediately");
                pump(240);
                check(requestedGroup==-2,"240 ms hover stays collapsed");
                const bool slippedPast=move(x,LONG(25*scale)); pump(350);
                check(slippedPast && requestedGroup==-2,"passing over a group cancels pending hover");
                const bool heldHover=move(x,y); pump(360);
                const auto panelHeight=[&] {
                    RECT bounds{}; GetWindowRect(p.handle(),&bounds); return bounds.bottom-bounds.top;
                };
                const auto finishMotion=[&](std::vector<LONG>& heights) {
                    const auto deadline=GetTickCount64()+270;
                    do {
                        DwmFlush();
                        if(!p.tick(s)) return false;
                        heights.push_back(panelHeight());
                        pump(4);
                    } while(GetTickCount64()<deadline);
                    return p.tick(s);
                };
                const auto compactHeight=panelHeight();
                check(heldHover && requestedGroup==0 && p.showInlineGroup(requestedGroup,list,s)==S_OK && p.draw(s),
                      "sustained hover expands a row in the overview");
                check(p.showInlineGroup(requestedGroup,list,s)==S_FALSE,"repeated hover needs no redraw and is not a layout failure");
                std::vector<LONG> openingHeights, closingHeights;
                check(finishMotion(openingHeights),"group opening frames present");
                const auto expandedHeight=panelHeight();
                BOOL motion=TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0);
                HIGHCONTRASTW contrast{sizeof(contrast)}; SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0);
                const auto between=[&](LONG height) { return height>compactHeight && height<expandedHeight; };
                const bool animates=motion && !(contrast.dwFlags&HCF_HIGHCONTRASTON) && expandedHeight>compactHeight+1;
                check(std::any_of(openingHeights.begin(),openingHeights.end(),between)==animates,
                      "group expansion interpolates panel height when motion is enabled");
                Microsoft::WRL::ComPtr<IAccessible> inlineGrid;
                VARIANT child{}; child.vt=VT_I4; child.lVal=2;
                long cx{},cy{},cw{},ch{};
                check(SUCCEEDED(AccessibleObjectFromWindow(p.handle(),static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&inlineGrid))) &&
                      inlineGrid->get_accChildCount(&children)==S_OK && children==3 &&
                      inlineGrid->accLocation(&cx,&cy,&cw,&ch,child)==S_OK && ch>0,"in-place members are accessible cards");
                POINT hit{cx+cw/2,cy+ch/2}; ScreenToClient(p.handle(),&hit);
                requestedGroup=-2;
                SendMessageW(p.handle(),WM_MOUSEMOVE,0,MAKELPARAM(hit.x,hit.y));
                SendMessageW(p.handle(),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(hit.x,hit.y));
                check(requestedGroup==-2 && p.slotId(clickedSlot)==ai->id() && s.target()==bi->id(),
                      "moving into a member keeps the row open and clicking targets that member");
                closedSlot=-1;
                const bool parentHot=hoverClose(p.handle(),inlineGrid.Get(),1,closePoint);
                if(parentHot) SendMessageW(p.handle(),WM_LBUTTONDOWN,MK_LBUTTON,closePoint);
                const bool childHot=hoverClose(p.handle(),inlineGrid.Get(),3,closePoint);
                if(childHot) SendMessageW(p.handle(),WM_LBUTTONUP,0,closePoint);
                check(parentHot && childHot && p.slotId(0)==p.slotId(2) && closedSlot==-1,
                      "dragging from a group close button to the same window's child cancels");
                SendMessageW(p.handle(),WM_LBUTTONDOWN,MK_LBUTTON,closePoint);
                SendMessageW(p.handle(),WM_LBUTTONUP,0,closePoint);
                check(closedSlot==2 && closedWindow==bi->id(),"inline child close uses the child slot even when it shares the cover window");
                SendMessageW(p.handle(),WM_MOUSELEAVE,0,0);
                check(requestedGroup==-1 && p.showInlineGroup(requestedGroup,list,s)==S_OK && p.slotId(1)==0,
                      "leaving the panel removes its inline members");
                check(p.draw(s) && finishMotion(closingHeights) && panelHeight()==compactHeight &&
                      std::any_of(closingHeights.begin(),closingHeights.end(),between)==animates,
                      "group collapse restores the original height with the same motion preference");
                if(restorePointer) SetCursorPos(saved.x,saved.y);
            } else check(false,"open hover grouping mode");
            p.hide();
        }
        p.close(); DestroyWindow(a); DestroyWindow(b);
    }
    CoUninitialize(); return failures?1:0;
}
