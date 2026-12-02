#pragma once
#include "windows/catalog.h"
#include <d2d1_3.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <dxgi1_3.h>
#include <wincodec.h>
#include <chrono>
#include <map>
#include <commctrl.h>
namespace ferry {
inline constexpr UINT PanelClick=WM_APP+2, PanelLayout=WM_APP+3;
inline constexpr UINT PanelBack=WM_APP+5, PanelContext=WM_APP+6, PanelHoverGroup=WM_APP+7;
inline constexpr UINT PanelPin=WM_APP+8, PanelCloseWindow=WM_APP+9;
class Panel {
public:
    bool create(HWND owner);
    bool probe();
    void close();
    ~Panel();
    void theme(bool slate);
    bool setPinnedHint(bool pinned) {
        if(pinnedHint_==pinned) return false;
        pinnedHint_=pinned; return true;
    }
    bool open(HMONITOR monitor,const std::vector<Window>& windows,const Session& session,GroupDisplay display=GroupDisplay::page);
    void showPrepared();
    void hide();
    bool visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    bool sameMonitor() const;
    std::span<const CardPosition> positions() const {
        const auto count=static_cast<size_t>(mainCount_);
        if(count>positions_.size()) return {};
        return std::span<const CardPosition>(positions_).first(count);
    }
    LONGLONG nextFrameInterval() const;
    void reveal(int slot);
    bool draw(const Session& session,UINT presentFlags=DXGI_PRESENT_DO_NOT_WAIT);
    bool updateItems(const std::vector<Window>& windows,const Session& session,bool moveInline=false);
    HRESULT showInlineGroup(int slot,const std::vector<Window>& windows,const Session& session);
    bool selectionShownBy(Id id,DWORD releaseTime);
    bool tick(const Session& session, bool alreadyDrawn=false);
    bool relayout();
    int slotAt(POINT point) const;
    Id slotId(int slot) const;
    POINT menuAnchor(int slot) const;
    void dispatchPendingClick(DWORD start,DWORD release);
    HWND handle() const { return hwnd_; }
private:
    friend class AccessibleGrid;
    LRESULT accessible(WPARAM);
    std::vector<Id> valid_;
    std::uint64_t generation_{};
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM);
    bool graphics();
    bool surface();
    void dropGraphics();
    void clearPreviews();
    void previews(ULONGLONG now);
    bool layout(bool placeWindow=true);
    D2D1_RECT_F layoutCard(int i) const;
    D2D1_RECT_F card(int i) const;
    D2D1_RECT_F inlineBounds() const;
    float frameHeight() const;
    float frameBottom() const { return frameHeight()-51.f; }
    float slotBottom(int slot) const;
    void text(const std::wstring&,D2D1_RECT_F,IDWriteTextFormat*,D2D1_COLOR_F);
    ID2D1Bitmap* icon(HICON h);
    HWND hwnd_{},owner_{},tooltip_{};
    std::wstring tipText_;
    void hover(int slot);
    void mouseMoved(POINT point);
    enum class CloseState { hidden, normal, hot, pressed };
    void updateCloseButton();
    bool paintCloseButton(const RECT& bounds,CloseState state) const;
    int closeSlotAt(POINT client) const;
    HWND closeButton_{};
    RECT closeBounds_{};
    CloseState closeState_=CloseState::hidden;
    Id closeTarget_{},pressedClose_{};
    int pressedCloseSlot_=-1;
    bool closeGroup_{},pressedCloseGroup_{};
    void cancelGroupHover();
    void finishGroupHover();
    POINT lastPointer_{};
    bool trackingPointer_{};
    int pendingGroup_=-1;
    ULONGLONG groupHoverSince_{};
    HMONITOR monitor_{};
    std::wstring monitorName_;
    UINT dpi_=96,refreshHz_=60,surfaceDpi_{};
    LONG surfaceW_{},surfaceH_{};
    int hover_=-1,lastSelected_=-1,oldSelected_=-1;
    float width_=0,height_=0,gap_=13,pad_=24,cardH_=0,top_=65,bottom_=0,scroll_=0,maxScroll_=0;
    bool slate_{},dark_{},contrast_{},mica_{},motion_{},animationPending_{},pinnedHint_{};
    ULONGLONG opened_{},changed_{},previewChecked_{};
    bool previewDirty_{true},previewAnimating_{};
    DWORD paintTime_{};
    Id paintId_{};
    UINT paintFrame_{};
    bool frameTracked_{};
    Ptr<ID3D11Device> device_;
    Ptr<IDCompositionDevice> comp_;
    Ptr<IDCompositionTarget> target_;
    Ptr<IDCompositionVisual> visual_;
    Ptr<IDCompositionEffectGroup> fade_;
    Ptr<IDXGISwapChain1> chain_;
    Ptr<ID2D1DeviceContext> dc_;
    Ptr<ID2D1DeviceContext5> svgContext_;
    Ptr<ID2D1SvgDocument> wordmark_;
    Ptr<ID2D1SvgElement> wordmarkRoot_;
    Ptr<ID2D1SolidColorBrush> brush_;
    Ptr<IDWriteFactory> write_;
    Ptr<IDWriteTextFormat> heading_,title_,small_,body_;
    Ptr<IWICImagingFactory> wic_;
    std::map<HICON,Ptr<ID2D1Bitmap>> icons_;
    std::vector<Window> items_;
    std::vector<float> aspects_;
    std::vector<CardPosition> positions_;
    std::vector<int> groupSizes_;
    std::wstring groupName_;
    int mainCount_{},inlineParent_=-1;
    float overviewScroll_{};
    bool showingGroup_{}, hoverGroups_{};
    RECT layoutBounds_{};
    struct GroupMotion {
        RECT fromBounds{};
        std::vector<D2D1_RECT_F> fromCards;
        std::chrono::steady_clock::time_point started;
        float progress=1.f,revealedBottom{};
        bool active() const { return !fromCards.empty(); }
    } groupMotion_;
    std::vector<int> availability_; // 0 pending, 1 registered, 2 unavailable
    bool placeholderDirty_{};
    struct Preview { HTHUMBNAIL handle{}; HWND source{}; SIZE size{}; ULONGLONG born{}; RECT dest{}, crop{}; BYTE opacity{}; };
    std::map<int,Preview> thumbs_;
};
}
