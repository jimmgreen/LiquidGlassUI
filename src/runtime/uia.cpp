// lg::rt UI Automation 服务端：让讲述人 / NVDA / 自动化测试看到控件树。
//
// 结构（移植自旧框架 uia.cpp，去掉表格单元格，补上变化事件）：
//   · 根节点 = 窗口（FragmentRoot），宿主身份来自 UiaHostProviderFromHwnd；
//   · 每个可见控件一个 UiaNode（按 Control* 缓存，runtime id = 指针）；Panel 的可见子控件即 UIA 子节点；
//   · 列表 / 菜单类控件的条目没有独立 Control：用"幽灵"节点（item_index ≥ 0）表示，支持 SelectionItem；
//   · 模式由 Control::AutomationPatterns() 声明，接口直接转发到 Automation* 虚函数；
//   · 控件销毁（HostForget）/ 窗口销毁时断开 provider：link 置空后外部再调用一律 UIA_E_ELEMENTNOTAVAILABLE；
//   · 焦点、值、名称、开关、范围、展开、选中、实时区域变化 → UiaRaise*（UiaClientsAreListening 为假时不建节点、不发事件）。
#include "lg/runtime/Window.h"
#include "hosted.h"
#include "lg/runtime/Panel.h"

#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <oleauto.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <vector>

namespace lg::rt {

namespace {

LONG ControlTypeId(AutomationControlType type) noexcept {
    switch (type) {
    case AutomationControlType::Pane: return UIA_PaneControlTypeId;
    case AutomationControlType::Group: return UIA_GroupControlTypeId;
    case AutomationControlType::Button: return UIA_ButtonControlTypeId;
    case AutomationControlType::CheckBox: return UIA_CheckBoxControlTypeId;
    case AutomationControlType::RadioButton: return UIA_RadioButtonControlTypeId;
    case AutomationControlType::Edit: return UIA_EditControlTypeId;
    case AutomationControlType::Slider: return UIA_SliderControlTypeId;
    case AutomationControlType::ProgressBar: return UIA_ProgressBarControlTypeId;
    case AutomationControlType::List: return UIA_ListControlTypeId;
    case AutomationControlType::DataGrid: return UIA_DataGridControlTypeId;
    case AutomationControlType::ComboBox: return UIA_ComboBoxControlTypeId;
    case AutomationControlType::Tab: return UIA_TabControlTypeId;
    case AutomationControlType::Tree: return UIA_TreeControlTypeId;
    case AutomationControlType::Text: return UIA_TextControlTypeId;
    case AutomationControlType::Hyperlink: return UIA_HyperlinkControlTypeId;
    case AutomationControlType::Image: return UIA_ImageControlTypeId;
    case AutomationControlType::Header: return UIA_HeaderControlTypeId;
    case AutomationControlType::StatusBar: return UIA_StatusBarControlTypeId;
    case AutomationControlType::ToolTip: return UIA_ToolTipControlTypeId;
    case AutomationControlType::Separator: return UIA_SeparatorControlTypeId;
    case AutomationControlType::SplitButton: return UIA_SplitButtonControlTypeId;
    case AutomationControlType::MenuBar: return UIA_MenuBarControlTypeId;
    case AutomationControlType::Window: return UIA_WindowControlTypeId;
    case AutomationControlType::ListItem: return UIA_ListItemControlTypeId;
    case AutomationControlType::Menu: return UIA_MenuControlTypeId;
    case AutomationControlType::MenuItem: return UIA_MenuItemControlTypeId;
    case AutomationControlType::ScrollBar: return UIA_ScrollBarControlTypeId;
    case AutomationControlType::Document: return UIA_DocumentControlTypeId;
    default: return UIA_CustomControlTypeId;
    }
}

void SetBstr(VARIANT* v, const std::wstring& text) {
    v->vt = VT_BSTR;
    v->bstrVal = SysAllocStringLen(text.c_str(), static_cast<UINT>(text.size()));
}
void SetBool(VARIANT* v, bool value) {
    v->vt = VT_BOOL;
    v->boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
}
void SetI4(VARIANT* v, LONG value) {
    v->vt = VT_I4;
    v->lVal = value;
}

SAFEARRAY* RuntimeId(uintptr_t key, int item) {
    const ULONG n = item >= 0 ? 4u : 3u;
    SAFEARRAY* sa = SafeArrayCreateVector(VT_I4, 0, n);
    if (!sa) return nullptr;
    LONG* data = nullptr;
    if (FAILED(SafeArrayAccessData(sa, reinterpret_cast<void**>(&data))) || !data) {
        SafeArrayDestroy(sa);
        return nullptr;
    }
    data[0] = UiaAppendRuntimeId;
    data[1] = static_cast<LONG>(static_cast<uint64_t>(key) >> 32);
    data[2] = static_cast<LONG>(key);
    if (item >= 0) data[3] = item + 1;
    SafeArrayUnaccessData(sa);
    return sa;
}

std::atomic<unsigned> g_live_providers{0};

}  // namespace

struct UiaNode;
struct UiaLink {
    Window* window = nullptr;
    Control* control = nullptr;
    UiaNode* head = nullptr;   // 非拥有链：断开时连同幽灵节点一起断
    IRawElementProviderFragmentRoot* root_provider = nullptr;
    UiaLink(Window* w, Control* c, IRawElementProviderFragmentRoot* root = nullptr) : window(w), control(c), root_provider(root) {
        if (root_provider) root_provider->AddRef();
    }
    ~UiaLink() {
        if (root_provider) root_provider->Release();
    }
    UiaLink(const UiaLink&) = delete;
    UiaLink& operator=(const UiaLink&) = delete;
};

struct UiaState {
    UiaNode* root = nullptr;
    std::unordered_map<const Control*, UiaNode*> nodes;
};

struct UiaNode final : IRawElementProviderSimple,
                       IRawElementProviderFragment,
                       IRawElementProviderFragmentRoot,
                       IInvokeProvider,
                       IToggleProvider,
                       IValueProvider,
                       IRangeValueProvider,
                       IExpandCollapseProvider,
                       ISelectionProvider,
                       ISelectionItemProvider {
    std::shared_ptr<UiaLink> link;
    UiaNode* link_next = nullptr;
    UiaNode* link_prev = nullptr;
    bool root = false;
    int item = -1;   // ≥0：宿主控件的第 item 个条目（幽灵节点）
    IRawElementProviderSimple* host_provider = nullptr;
    HRESULT host_status = S_OK;
    std::atomic<ULONG> refs{1};

    UiaNode(std::shared_ptr<UiaLink> l, bool is_root, int index = -1) : link(std::move(l)), root(is_root), item(index) {
        link_next = link->head;
        if (link_next) link_next->link_prev = this;
        link->head = this;
        g_live_providers.fetch_add(1);
    }
    ~UiaNode() {
        if (host_provider) host_provider->Release();
        if (link_prev) link_prev->link_next = link_next;
        else link->head = link_next;
        if (link_next) link_next->link_prev = link_prev;
        g_live_providers.fetch_sub(1);
    }

    Window* W() const noexcept { return link->window; }
    Control* T() const noexcept { return link->control; }
    bool Ghost() const noexcept { return item >= 0; }
    uint32_t Patterns() const noexcept { return T() && !Ghost() ? T()->AutomationPatterns() : 0; }
    bool Available() const noexcept { return W() && (root || T()) && (!Ghost() || item < T()->AutomationItemCount()); }

    // ---- IUnknown ----
    ULONG STDMETHODCALLTYPE AddRef() override { return refs.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
        detail::NativeCallback callback;
        const ULONG n = refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        const uint32_t pat = Patterns();
        if (riid == IID_IUnknown || riid == IID_IRawElementProviderSimple) *ppv = static_cast<IRawElementProviderSimple*>(this);
        else if (riid == IID_IRawElementProviderFragment) *ppv = static_cast<IRawElementProviderFragment*>(this);
        else if (riid == IID_IRawElementProviderFragmentRoot && root) *ppv = static_cast<IRawElementProviderFragmentRoot*>(this);
        else if (riid == IID_IInvokeProvider && (pat & kPatternInvoke)) *ppv = static_cast<IInvokeProvider*>(this);
        else if (riid == IID_IToggleProvider && (pat & kPatternToggle)) *ppv = static_cast<IToggleProvider*>(this);
        else if (riid == IID_IValueProvider && (pat & kPatternValue)) *ppv = static_cast<IValueProvider*>(this);
        else if (riid == IID_IRangeValueProvider && (pat & kPatternRange)) *ppv = static_cast<IRangeValueProvider*>(this);
        else if (riid == IID_IExpandCollapseProvider && (pat & kPatternExpand)) *ppv = static_cast<IExpandCollapseProvider*>(this);
        else if (riid == IID_ISelectionProvider && (pat & kPatternSelection)) *ppv = static_cast<ISelectionProvider*>(this);
        else if (riid == IID_ISelectionItemProvider && (Ghost() || (pat & kPatternSelectionItem)))
            *ppv = static_cast<ISelectionItemProvider*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    // ---- IRawElementProviderSimple ----
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* ret) override {
        if (!ret) return E_POINTER;
        *ret = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown** ret) override {
        if (!ret) return E_POINTER;
        *ret = nullptr;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        IUnknown* p = nullptr;
        const uint32_t pat = Patterns();
        if (Ghost()) {
            if (id == UIA_SelectionItemPatternId) p = static_cast<ISelectionItemProvider*>(this);
        } else if (id == UIA_InvokePatternId && (pat & kPatternInvoke)) p = static_cast<IInvokeProvider*>(this);
        else if (id == UIA_TogglePatternId && (pat & kPatternToggle)) p = static_cast<IToggleProvider*>(this);
        else if (id == UIA_ValuePatternId && (pat & kPatternValue)) p = static_cast<IValueProvider*>(this);
        else if (id == UIA_RangeValuePatternId && (pat & kPatternRange)) p = static_cast<IRangeValueProvider*>(this);
        else if (id == UIA_ExpandCollapsePatternId && (pat & kPatternExpand)) p = static_cast<IExpandCollapseProvider*>(this);
        else if (id == UIA_SelectionPatternId && (pat & kPatternSelection)) p = static_cast<ISelectionProvider*>(this);
        else if (id == UIA_SelectionItemPatternId && (pat & kPatternSelectionItem)) p = static_cast<ISelectionItemProvider*>(this);
        if (p) {
            p->AddRef();
            *ret = p;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* ret) override;
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** ret) override {
        if (!ret) return E_POINTER;
        *ret = host_provider;
        if (*ret) (*ret)->AddRef();
        return host_status;
    }

    // ---- IRawElementProviderFragment ----
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection dir, IRawElementProviderFragment** ret) override;
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** ret) override {
        if (!ret) return E_POINTER;
        *ret = nullptr;
        if (root) return S_OK;   // 根由宿主 HWND 提供 runtime id
        *ret = RuntimeId(reinterpret_cast<uintptr_t>(T()), item);
        return *ret ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* ret) override;
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** ret) override {
        if (!ret) return E_POINTER;
        *ret = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        detail::NativeCallback callback;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (Ghost() || root) return S_OK;
        if (T()->Focusable() && T()->CanInteract()) W()->HostSetFocus(T());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** ret) override {
        if (!ret) return E_POINTER;
        *ret = root ? static_cast<IRawElementProviderFragmentRoot*>(this) : link->root_provider;
        if (*ret) (*ret)->AddRef();
        return S_OK;
    }

    // ---- IRawElementProviderFragmentRoot ----
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** ret) override;
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** ret) override;

    // ---- 模式 ----
    HRESULT Guard(bool need_enabled = true) const {
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!T() || Ghost()) return UIA_E_INVALIDOPERATION;
        if (need_enabled && !T()->Enabled()) return UIA_E_ELEMENTNOTENABLED;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke() override {
        detail::NativeCallback callback;
        if (HRESULT hr = Guard(); FAILED(hr)) return hr;
        return T()->AutomationInvoke() ? S_OK : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE Toggle() override {
        detail::NativeCallback callback;
        if (HRESULT hr = Guard(); FAILED(hr)) return hr;
        return T()->AutomationToggle() ? S_OK : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* ret) override {
        if (!ret) return E_POINTER;
        *ret = ToggleState_Off;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        const int s = T() ? T()->AutomationToggleState() : -1;
        *ret = s == 1 ? ToggleState_On : (s == 2 ? ToggleState_Indeterminate : ToggleState_Off);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override {
        detail::NativeCallback callback;
        if (HRESULT hr = Guard(); FAILED(hr)) return hr;
        if (T()->AutomationIsReadOnly()) return UIA_E_ELEMENTNOTENABLED;
        return T()->AutomationSetValue(value ? value : L"") ? S_OK : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* ret) override {
        if (!ret) return E_POINTER;
        *ret = nullptr;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        const std::wstring text = T() ? T()->AutomationValue() : std::wstring{};
        *ret = SysAllocStringLen(text.c_str(), static_cast<UINT>(text.size()));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* ret) override {
        if (!ret) return E_POINTER;
        *ret = TRUE;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        *ret = (!T() || T()->AutomationIsReadOnly()) ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        detail::NativeCallback callback;
        if (HRESULT hr = Guard(); FAILED(hr)) return hr;
        if (T()->AutomationIsReadOnly()) return UIA_E_ELEMENTNOTENABLED;
        if (value < T()->AutomationRangeMin() || value > T()->AutomationRangeMax()) return E_INVALIDARG;
        return T()->AutomationSetRange(value) ? S_OK : E_INVALIDARG;
    }
    HRESULT Range(double* ret, double (Control::*fn)() const) {
        if (!ret) return E_POINTER;
        *ret = 0.0;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (T()) *ret = (T()->*fn)();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(double* ret) override { return Range(ret, &Control::AutomationRangeValue); }
    HRESULT STDMETHODCALLTYPE get_Maximum(double* ret) override {
        if (!ret) return E_POINTER;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        *ret = T() ? T()->AutomationRangeMax() : 0.0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Minimum(double* ret) override {
        if (!ret) return E_POINTER;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        *ret = T() ? T()->AutomationRangeMin() : 0.0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* ret) override {
        if (!ret) return E_POINTER;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        *ret = T() ? T()->AutomationRangeLarge() : 10.0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* ret) override {
        if (!ret) return E_POINTER;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        *ret = T() ? T()->AutomationRangeSmall() : 1.0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Expand() override {
        detail::NativeCallback callback;
        if (HRESULT hr = Guard(); FAILED(hr)) return hr;
        return T()->AutomationExpand() ? S_OK : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE Collapse() override {
        detail::NativeCallback callback;
        if (HRESULT hr = Guard(); FAILED(hr)) return hr;
        return T()->AutomationCollapse() ? S_OK : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* ret) override {
        if (!ret) return E_POINTER;
        *ret = ExpandCollapseState_LeafNode;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        const int s = T() ? T()->AutomationExpandState() : -1;
        *ret = s == 1 ? ExpandCollapseState_Expanded : (s == 0 ? ExpandCollapseState_Collapsed : ExpandCollapseState_LeafNode);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** ret) override;
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* ret) override {
        if (!ret) return E_POINTER;
        *ret = FALSE;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        *ret = T() && T()->AutomationCanSelectMultiple() ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* ret) override {
        if (!ret) return E_POINTER;
        *ret = FALSE;
        return Available() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE Select() override {
        detail::NativeCallback callback;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!T()) return UIA_E_INVALIDOPERATION;
        if (!T()->Enabled()) return UIA_E_ELEMENTNOTENABLED;
        if (Ghost()) return T()->AutomationSelectIndex(item) ? S_OK : E_INVALIDARG;
        if (T()->AutomationToggleState() == 1) return S_OK;
        return T()->AutomationToggle() ? S_OK : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return Select(); }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override {
        return Available() ? UIA_E_INVALIDOPERATION : UIA_E_ELEMENTNOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* ret) override {
        if (!ret) return E_POINTER;
        *ret = FALSE;
        if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!T()) return S_OK;
        *ret = (Ghost() ? T()->AutomationSelectedIndex() == item : T()->AutomationToggleState() == 1) ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** ret) override;

    static UiaState* StateOf(Window* w);
    static UiaNode* RootOf(Window* w);
    static UiaNode* NodeFor(Window* w, Control* c);
    static UiaNode* GhostOf(Window* w, Control* host, int index) { return new UiaNode(NodeFor(w, host)->link, false, index); }
    static void Children(Window* w, Control* c, std::vector<Control*>& out) {
        if (!c) {
            if (Control* r = w->Root(); r && r->Visible()) out.push_back(r);
            return;
        }
        if (const Panel* panel = c->AsPanel()) {
            for (size_t i = 0; i < panel->ChildCount(); ++i) {
                Control& child = panel->Child(i);
                if (child.Visible()) out.push_back(&child);
            }
        }
    }
};

UiaState* UiaNode::StateOf(Window* w) {
    if (!w->uia_state_) w->uia_state_ = new UiaState;
    return static_cast<UiaState*>(w->uia_state_);
}

UiaNode* UiaNode::RootOf(Window* w) {
    UiaState* state = StateOf(w);
    if (state->root) return state->root;
    auto* node = new UiaNode(std::make_shared<UiaLink>(w, nullptr), true);
    node->host_status = E_PENDING;
    state->root = node;   // 先发布：取系统 provider 时可能 COM 重入
    node->host_status = UiaHostProviderFromHwnd(static_cast<HWND>(w->NativeHandle()), &node->host_provider);
    return node;
}

UiaNode* UiaNode::NodeFor(Window* w, Control* c) {
    if (!c) return RootOf(w);
    auto& nodes = StateOf(w)->nodes;
    if (auto it = nodes.find(c); it != nodes.end()) return it->second;
    auto* node = new UiaNode(std::make_shared<UiaLink>(w, c, RootOf(w)), false);
    nodes.emplace(c, node);
    return node;
}

HRESULT UiaNode::GetPropertyValue(PROPERTYID id, VARIANT* ret) {
    detail::NativeCallback callback;
    if (!ret) return E_POINTER;
    VariantInit(ret);
    if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
    Control* t = T();
    switch (id) {
    case UIA_NamePropertyId:
        if (Ghost()) SetBstr(ret, t->AutomationItemName(item));
        else if (t) SetBstr(ret, t->AutomationName());
        else SetBstr(ret, W()->TitleText());
        return S_OK;
    case UIA_ControlTypePropertyId: {
        AutomationControlType type = AutomationControlType::Window;
        if (Ghost()) type = t->AutomationType() == AutomationControlType::Menu ? AutomationControlType::MenuItem : AutomationControlType::ListItem;
        else if (t) type = t->AutomationType();
        SetI4(ret, ControlTypeId(type));
        return S_OK;
    }
    case UIA_ValueValuePropertyId:
        if (t && !Ghost() && (Patterns() & kPatternValue)) SetBstr(ret, t->AutomationValue());
        return S_OK;
    case UIA_ValueIsReadOnlyPropertyId:
        if (t && !Ghost() && (Patterns() & kPatternValue)) SetBool(ret, t->AutomationIsReadOnly());
        return S_OK;
    case UIA_HelpTextPropertyId:
        if (t && !Ghost() && !t->AccessibleHelp().empty()) SetBstr(ret, t->AccessibleHelp());
        return S_OK;
    case UIA_IsEnabledPropertyId:
        SetBool(ret, !t || t->CanInteract());
        return S_OK;
    case UIA_IsOffscreenPropertyId:
        if (t && !Ghost()) {
            const Rect b = t->AbsoluteBounds();
            SetBool(ret, b.w <= 0.0f || b.h <= 0.0f || !t->CanInteract());
        }
        return S_OK;
    case UIA_IsKeyboardFocusablePropertyId:
        SetBool(ret, t && !Ghost() && t->Focusable() && t->CanInteract());
        return S_OK;
    case UIA_HasKeyboardFocusPropertyId:
        SetBool(ret, root ? W()->Focused() == nullptr : (t && !Ghost() && W()->Focused() == t));
        return S_OK;
    case UIA_IsControlElementPropertyId:
    case UIA_IsContentElementPropertyId:
        // 纯布局容器（无名 Pane）不进内容视图，读屏跳过它直接读子项。
        SetBool(ret, root || Ghost() || !t ||
                         !(t->AsPanel() && t->AutomationType() == AutomationControlType::Pane && t->AutomationName().empty()));
        return S_OK;
    case UIA_IsPasswordPropertyId:
        SetBool(ret, t && !Ghost() && t->AutomationIsPassword());
        return S_OK;
    case UIA_LiveSettingPropertyId:
        SetI4(ret, t && !Ghost() ? t->AutomationLiveSetting() : 0);
        return S_OK;
    case UIA_FrameworkIdPropertyId:
        SetBstr(ret, L"LiquidGlass");
        return S_OK;
    case UIA_AutomationIdPropertyId:
        if (t && !Ghost() && !t->AccessibleId().empty()) SetBstr(ret, t->AccessibleId());
        return S_OK;
    case UIA_SelectionItemIsSelectedPropertyId:
        if (Ghost()) SetBool(ret, t->AutomationSelectedIndex() == item);
        return S_OK;
    default:
        return S_OK;
    }
}

HRESULT UiaNode::get_BoundingRectangle(UiaRect* ret) {
    if (!ret) return E_POINTER;
    *ret = {};
    if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
    HWND hwnd = static_cast<HWND>(W()->NativeHandle());
    if (!hwnd) return S_OK;
    const float s = W()->Scale() > 0.0f ? W()->Scale() : 1.0f;
    Rect r{};
    if (root || !T()) {
        RECT c{};
        GetClientRect(hwnd, &c);
        r = {0, 0, c.right / s, c.bottom / s};
    } else if (Ghost()) {
        r = T()->AutomationItemBounds(item);
        if (r.w <= 0 || r.h <= 0) r = T()->AbsoluteBounds();
    } else {
        r = T()->AbsoluteBounds();
    }
    POINT tl{static_cast<LONG>(std::lround(r.x * s)), static_cast<LONG>(std::lround(r.y * s))};
    ClientToScreen(hwnd, &tl);
    ret->left = tl.x;
    ret->top = tl.y;
    ret->width = r.w * s;
    ret->height = r.h * s;
    return S_OK;
}

HRESULT UiaNode::Navigate(NavigateDirection dir, IRawElementProviderFragment** ret) {
    if (!ret) return E_POINTER;
    *ret = nullptr;
    if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
    Window* w = W();
    auto give = [&](UiaNode* n, bool fresh) {
        if (!fresh) n->AddRef();
        *ret = n;
    };
    if (Ghost()) {
        const int n = T()->AutomationItemCount();
        if (dir == NavigateDirection_Parent) give(NodeFor(w, T()), false);
        else if (dir == NavigateDirection_NextSibling && item + 1 < n) give(GhostOf(w, T(), item + 1), true);
        else if (dir == NavigateDirection_PreviousSibling && item > 0) give(GhostOf(w, T(), item - 1), true);
        return S_OK;
    }
    // 条目型控件（列表 / 菜单）：子节点是幽灵条目
    if (T() && T()->AutomationItemCount() > 0 && !T()->AsPanel() &&
        (dir == NavigateDirection_FirstChild || dir == NavigateDirection_LastChild)) {
        const int n = T()->AutomationItemCount();
        give(GhostOf(w, T(), dir == NavigateDirection_FirstChild ? 0 : n - 1), true);
        return S_OK;
    }
    if (dir == NavigateDirection_Parent) {
        if (root) return S_OK;   // 根的父节点由宿主 HWND 提供
        Control* parent = T()->Parent();
        give(parent ? NodeFor(w, parent) : RootOf(w), false);
        return S_OK;
    }
    if (dir == NavigateDirection_FirstChild || dir == NavigateDirection_LastChild) {
        std::vector<Control*> kids;
        Children(w, T(), kids);
        if (!kids.empty()) give(NodeFor(w, dir == NavigateDirection_FirstChild ? kids.front() : kids.back()), false);
        return S_OK;
    }
    if (root) return S_OK;
    std::vector<Control*> siblings;
    Children(w, T()->Parent(), siblings);
    const auto it = std::find(siblings.begin(), siblings.end(), T());
    if (it == siblings.end()) return S_OK;
    if (dir == NavigateDirection_NextSibling && it + 1 != siblings.end()) give(NodeFor(w, *(it + 1)), false);
    else if (dir == NavigateDirection_PreviousSibling && it != siblings.begin()) give(NodeFor(w, *(it - 1)), false);
    return S_OK;
}

HRESULT UiaNode::ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** ret) {
    if (!ret) return E_POINTER;
    *ret = nullptr;
    if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
    HWND hwnd = static_cast<HWND>(W()->NativeHandle());
    POINT p{static_cast<LONG>(x), static_cast<LONG>(y)};
    ScreenToClient(hwnd, &p);
    const float s = W()->Scale() > 0.0f ? W()->Scale() : 1.0f;
    Control* hit = W()->HitTest({p.x / s, p.y / s});
    UiaNode* node = hit ? NodeFor(W(), hit) : RootOf(W());
    node->AddRef();
    *ret = node;
    return S_OK;
}

HRESULT UiaNode::GetFocus(IRawElementProviderFragment** ret) {
    if (!ret) return E_POINTER;
    *ret = nullptr;
    if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
    if (Control* f = W()->Focused()) {
        UiaNode* node = NodeFor(W(), f);
        node->AddRef();
        *ret = node;
    }
    return S_OK;
}

HRESULT UiaNode::GetSelection(SAFEARRAY** ret) {
    if (!ret) return E_POINTER;
    *ret = nullptr;
    if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
    const int index = T() && !Ghost() ? T()->AutomationSelectedIndex() : -1;
    *ret = SafeArrayCreateVector(VT_UNKNOWN, 0, index >= 0 ? 1 : 0);
    if (!*ret) return E_OUTOFMEMORY;
    if (index < 0) return S_OK;
    UiaNode* it = GhostOf(W(), T(), index);
    LONG i = 0;
    const HRESULT hr = SafeArrayPutElement(*ret, &i, static_cast<IUnknown*>(static_cast<IRawElementProviderSimple*>(it)));
    it->Release();
    if (FAILED(hr)) {
        SafeArrayDestroy(*ret);
        *ret = nullptr;
    }
    return hr;
}

HRESULT UiaNode::get_SelectionContainer(IRawElementProviderSimple** ret) {
    if (!ret) return E_POINTER;
    *ret = nullptr;
    if (!Available()) return UIA_E_ELEMENTNOTAVAILABLE;
    if (!T()) return S_OK;
    Control* host = Ghost() ? T() : T()->Parent();
    UiaNode* node = host ? NodeFor(W(), host) : RootOf(W());
    node->AddRef();
    *ret = node;
    return S_OK;
}

// ---- Window 侧 ----

namespace {
void Disconnect(const std::shared_ptr<UiaLink>& link) {
    // 先给整条链临时引用：断开回调里可能释放后续节点。
    std::vector<UiaNode*> held;
    for (UiaNode* n = link->head; n; n = n->link_next) {
        n->AddRef();
        held.push_back(n);
    }
    for (UiaNode* n : held) {
        UiaDisconnectProvider(static_cast<IRawElementProviderSimple*>(n));
        n->Release();
    }
}
}  // namespace

std::intptr_t Window::UiaGetObject(std::uintptr_t wparam, std::intptr_t lparam) {
    HWND hwnd = static_cast<HWND>(hwnd_);
    if (uia_shutting_down_ || !hwnd || static_cast<LONG>(lparam) != static_cast<LONG>(UiaRootObjectId)) {
        return DefWindowProcW(hwnd, WM_GETOBJECT, wparam, lparam);
    }
    return UiaReturnRawElementProvider(hwnd, wparam, lparam, static_cast<IRawElementProviderSimple*>(UiaNode::RootOf(this)));
}

void* Window::AutomationRoot() {
    if (!hwnd_) return nullptr;
    UiaNode* r = UiaNode::RootOf(this);
    r->AddRef();
    return static_cast<IRawElementProviderSimple*>(r);
}

unsigned Window::AutomationLiveProviders() noexcept { return g_live_providers.load(); }

void Window::UiaShutdown() {
    uia_shutting_down_ = true;
    auto* state = static_cast<UiaState*>(uia_state_);
    uia_state_ = nullptr;
    if (!state) return;
    for (auto& [c, n] : state->nodes) {
        n->link->window = nullptr;
        n->link->control = nullptr;
    }
    if (state->root) state->root->link->window = nullptr;
    for (auto& [c, n] : state->nodes) {
        Disconnect(n->link);
        n->Release();
    }
    if (state->root) {
        Disconnect(state->root->link);
        state->root->Release();
    }
    delete state;
    if (hwnd_) UiaReturnRawElementProvider(static_cast<HWND>(hwnd_), 0, 0, nullptr);   // 释放 UIA 核心对窗口的引用
}

void Window::UiaForget(const Control* control) {
    auto* state = static_cast<UiaState*>(uia_state_);
    if (!state || !control) return;
    const auto it = state->nodes.find(control);
    if (it == state->nodes.end()) return;
    UiaNode* node = it->second;
    state->nodes.erase(it);
    node->link->window = nullptr;
    node->link->control = nullptr;
    Disconnect(node->link);
    node->Release();
}

void Window::UiaOnFocus() {
    if (!uia_state_ || !hwnd_ || !UiaClientsAreListening()) return;
    Control* f = Focused();
    if (!f) return;
    UiaRaiseAutomationEvent(static_cast<IRawElementProviderSimple*>(UiaNode::NodeFor(this, f)), UIA_AutomationFocusChangedEventId);
}

void Window::HostAutomationChanged(Control* control, AutomationChange what) {
    // 没有客户端连过（uia_state_ 空）或没人在听：零开销返回。
    if (!control || !uia_state_ || !hwnd_ || uia_shutting_down_ || !UiaClientsAreListening()) return;
    auto* p = static_cast<IRawElementProviderSimple*>(UiaNode::NodeFor(this, control));
    VARIANT old_v, new_v;
    VariantInit(&old_v);
    VariantInit(&new_v);
    switch (what) {
    case AutomationChange::Value:
        SetBstr(&new_v, control->AutomationValue());
        UiaRaiseAutomationPropertyChangedEvent(p, UIA_ValueValuePropertyId, old_v, new_v);
        break;
    case AutomationChange::Name:
        SetBstr(&new_v, control->AutomationName());
        UiaRaiseAutomationPropertyChangedEvent(p, UIA_NamePropertyId, old_v, new_v);
        break;
    case AutomationChange::Toggle: {
        const int s = control->AutomationToggleState();
        SetI4(&new_v, s == 1 ? ToggleState_On : (s == 2 ? ToggleState_Indeterminate : ToggleState_Off));
        UiaRaiseAutomationPropertyChangedEvent(p, UIA_ToggleToggleStatePropertyId, old_v, new_v);
        break;
    }
    case AutomationChange::Range:
        new_v.vt = VT_R8;
        new_v.dblVal = control->AutomationRangeValue();
        UiaRaiseAutomationPropertyChangedEvent(p, UIA_RangeValueValuePropertyId, old_v, new_v);
        break;
    case AutomationChange::Expand: {
        const int s = control->AutomationExpandState();
        SetI4(&new_v, s == 1 ? ExpandCollapseState_Expanded : (s == 0 ? ExpandCollapseState_Collapsed : ExpandCollapseState_LeafNode));
        UiaRaiseAutomationPropertyChangedEvent(p, UIA_ExpandCollapseExpandCollapseStatePropertyId, old_v, new_v);
        break;
    }
    case AutomationChange::Selection: {
        const int index = control->AutomationSelectedIndex();
        if (index >= 0 && index < control->AutomationItemCount()) {
            UiaNode* item = UiaNode::GhostOf(this, control, index);
            UiaRaiseAutomationEvent(static_cast<IRawElementProviderSimple*>(item), UIA_SelectionItem_ElementSelectedEventId);
            item->Release();
        }
        break;
    }
    case AutomationChange::LiveRegion:
        UiaRaiseAutomationEvent(p, UIA_LiveRegionChangedEventId);
        break;
    case AutomationChange::Structure:
        UiaRaiseStructureChangedEvent(p, StructureChangeType_ChildrenInvalidated, nullptr, 0);
        break;
    }
    VariantClear(&new_v);
}

}  // namespace lg::rt
