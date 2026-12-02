#include "ui/panel.h"
#include <oleacc.h>
#include <algorithm>
#include <atomic>
#include <new>

namespace ferry {
// MSAA simple children retain their slot numbers for the lifetime of a grid.
class AccessibleGrid final : public IAccessible {
public:
    explicit AccessibleGrid(Panel& p):hwnd_(p.hwnd_),generation_(p.generation_) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if(!out) return E_POINTER; *out=nullptr;
        if(iid!=IID_IUnknown && iid!=IID_IDispatch && iid!=IID_IAccessible) return E_NOINTERFACE;
        *out=static_cast<IAccessible*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG left=--refs_; if(!left) delete this; return left; }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {if(!count)return E_POINTER;*count=0;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT,LCID,ITypeInfo**) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID,LPOLESTR*,UINT,LCID,DISPID*) override {return DISP_E_UNKNOWNNAME;}
    HRESULT STDMETHODCALLTYPE Invoke(DISPID,REFIID,LCID,WORD,DISPPARAMS*,VARIANT*,EXCEPINFO*,UINT*) override {return DISP_E_MEMBERNOTFOUND;}
    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** p) override {
        if(!p)return E_POINTER; *p=nullptr; if(!live())return S_FALSE;
        return AccessibleObjectFromWindow(hwnd_,OBJID_WINDOW,IID_IDispatch,reinterpret_cast<void**>(p));
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* count) override {
        if(!count)return E_POINTER; auto* p=live(); *count=p?static_cast<long>(p->items_.size()):0; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT,IDispatch** p) override {if(!p)return E_POINTER; *p=nullptr;return S_FALSE;}
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT v,BSTR* out) override {
        auto* p=live(); if(!valid(p,v))return E_INVALIDARG;
        if(v.lVal==0) return string(out,p->showingGroup_?p->groupName_+L"，组内窗口":L"PaneFerry，窗口切换");
        auto i=v.lVal-1; const auto& w=p->items_[i];
        auto name=w.title+L"，"+w.app;
        if(p->groupSizes_[i]>1) name+=L"，"+std::to_wstring(p->groupSizes_[i])+L" 个窗口";
        return string(out,name);
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT v,VARIANT* out) override {
        if(!valid(live(),v)) return E_INVALIDARG; return integer(out,v.lVal?ROLE_SYSTEM_LISTITEM:ROLE_SYSTEM_LIST);
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT v,VARIANT* out) override {
        auto* p=live(); if(!valid(p,v))return E_INVALIDARG;
        if(!v.lVal) return integer(out,STATE_SYSTEM_READONLY);
        auto i=v.lVal-1; auto r=p->card(i);
        long state=p->valid_[i]?STATE_SYSTEM_SELECTABLE:STATE_SYSTEM_UNAVAILABLE;
        if(p->groupSizes_[i]>1) state|=i==p->inlineParent_?STATE_SYSTEM_EXPANDED:STATE_SYSTEM_COLLAPSED;
        if(i==p->lastSelected_) state|=STATE_SYSTEM_SELECTED;
        if(std::min(r.bottom,p->slotBottom(i))<=std::max(r.top,p->top_)) state|=STATE_SYSTEM_OFFSCREEN;
        return integer(out,state);
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* out) override {
        auto* p=live(); if(!p || p->lastSelected_<0) return empty(out);
        return integer(out,p->lastSelected_+1);
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* out) override {return get_accSelection(out);}
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT v,BSTR* out) override {
        auto* p=live(); if(!valid(p,v))return E_INVALIDARG;
        if(!v.lVal) return p->showingGroup_?string(out,L"返回全部窗口"):S_FALSE;
        if(!p->valid_[v.lVal-1]) return S_FALSE;
        return string(out,!p->hoverGroups_ && p->groupSizes_[v.lVal-1]>1?L"查看组内窗口":L"切换到此窗口");
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT v) override {
        auto* p=live(); if(!valid(p,v))return E_INVALIDARG;
        if(!v.lVal) {
            if(!p->showingGroup_) return S_FALSE;
            SendMessageW(p->owner_,PanelBack,0,0); return S_OK;
        }
        if(!p->valid_[v.lVal-1])return E_INVALIDARG;
        SendMessageW(p->owner_,PanelClick,v.lVal-1,0); return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accLocation(long* x,long* y,long* w,long* h,VARIANT v) override {
        if(!x||!y||!w||!h)return E_POINTER; auto* p=live(); if(!valid(p,v))return E_INVALIDARG;
        RECT r{}; if(v.lVal) {
            const auto i=v.lVal-1;
            auto box=p->card(i); float k=p->dpi_/96.f;
            r={LONG(box.left*k),LONG(std::max(p->top_,box.top)*k),LONG(box.right*k),LONG(std::min(p->slotBottom(i),box.bottom)*k)};
            MapWindowPoints(hwnd_,nullptr,reinterpret_cast<POINT*>(&r),2);
        } else GetWindowRect(hwnd_,&r);
        *x=r.left;*y=r.top;*w=r.right-r.left;*h=std::max(0L,r.bottom-r.top);return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accHitTest(long x,long y,VARIANT* out) override {
        auto* p=live(); if(!p)return empty(out); POINT pt{x,y}; RECT r{}; GetWindowRect(hwnd_,&r);
        if(!PtInRect(&r,pt))return empty(out);
        ScreenToClient(hwnd_,&pt); return integer(out,p->slotAt(pt)+1);
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT v,BSTR* out) override {
        auto* p=live(); if(!valid(p,v))return E_INVALIDARG;
        if(v.lVal) {
            const int i=v.lVal-1;
            if(!p->slotId(i)) return S_FALSE;
            if(p->groupSizes_[i]>1) {
                std::wstring description=p->hoverGroups_?L"悬停在下方展开，空格查看组":L"空格查看组";
                return string(out,description+L"，Del 关闭组内全部窗口，Shift+Del 确认结束组内进程，Shift+F10 打开窗口菜单");
            }
            return string(out,i>=p->mainCount_?L"右键打开窗口菜单，可关闭窗口或结束进程":
                L"Del 关闭窗口，Shift+Del 确认结束进程，Shift+F10 打开窗口菜单");
        }
        if(p->showingGroup_) return string(out,L"Tab 浏览，Enter 切换，退格返回，Esc 取消");
        return string(out,p->pinnedHint_?L"Tab 浏览，Enter 切换，Esc 取消":L"Tab 浏览，松开 Alt 切换，Esc 取消");
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT,BSTR*) override{return S_FALSE;}
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT,BSTR*) override{return S_FALSE;}
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR*,VARIANT,long*) override{return S_FALSE;}
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT,BSTR*) override{return S_FALSE;}
    HRESULT STDMETHODCALLTYPE accSelect(long,VARIANT) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE accNavigate(long,VARIANT,VARIANT* out) override{return empty(out);}
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT,BSTR) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT,BSTR) override{return E_NOTIMPL;}
private:
    Panel* live() const {
        wchar_t cls[32]{};
        if(!IsWindowVisible(hwnd_) || !GetClassNameW(hwnd_,cls,32) || wcscmp(cls,L"PaneFerry.Panel")!=0) return nullptr;
        auto* p=reinterpret_cast<Panel*>(GetWindowLongPtrW(hwnd_,GWLP_USERDATA));
        return p && p->generation_==generation_?p:nullptr;
    }
    static bool valid(Panel* p,VARIANT v) {
        return p && v.vt==VT_I4 && v.lVal>=0 && v.lVal<=static_cast<long>(p->valid_.size());
    }
    static HRESULT string(BSTR* p,const std::wstring& s) {if(!p)return E_POINTER;*p=SysAllocString(s.c_str());return *p?S_OK:E_OUTOFMEMORY;}
    static HRESULT integer(VARIANT* v,long n) {if(!v)return E_POINTER;VariantInit(v);v->vt=VT_I4;v->lVal=n;return S_OK;}
    static HRESULT empty(VARIANT* v){if(!v)return E_POINTER;VariantInit(v);return S_FALSE;}
    std::atomic<ULONG> refs_{1};
    HWND hwnd_; std::uint64_t generation_;
};
LRESULT Panel::accessible(WPARAM w) {
    auto* acc=new(std::nothrow) AccessibleGrid(*this); if(!acc)return 0;
    auto result=LresultFromObject(IID_IAccessible,w,acc); acc->Release(); return result;
}
}
