// lg/runtime/Control.h —— 独立底层（第 3 阶段）：控件基类与宿主接口。
// 状态与动画归控件所有；宿主（Host：窗口或离屏的 Tree）负责输入路由、布局与重绘调度。
// 接口与名字层现在指向的控件基类逐项对齐（虚函数签名、受保护成员名、默认行为），
// 控件代码在名字层切换后不用改。坐标：bounds_ 相对父级，absolute_ 为宿主客户区绝对 DIP。
// 鼠标按钮位与 Win32 MK_* 一致：1 左键、2 右键、4 Shift、8 Ctrl、0x10 中键。
#pragma once
#include "Geometry.h"
#include "Signal.h"
#include "Theme.h"
#include "Utf8.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lg::rt {

class Painter;
class Panel;
class Control;
class Window;

// 指针形态（宿主映射为系统光标）。
enum class CursorShape { Arrow, IBeam, Hand, SizeWE, SizeNS, SizeNWSE, SizeNESW, SizeAll, Cross };

// 无障碍控件类型（映射到 UIA Control Type）。
enum class AutomationControlType : uint8_t {
    Pane, Group, Button, CheckBox, RadioButton, Edit, Slider, ProgressBar, List, DataGrid, ComboBox, Tab, Tree, Text,
    Hyperlink, Image, Header, StatusBar, ToolTip, Separator, SplitButton, MenuBar, Window, ListItem, Menu, MenuItem,
    ScrollBar, Document, Custom
};

// 无障碍变化通知（控件 → 宿主 → UIA 事件）。没有读屏 / 自动化客户端在听时宿主直接丢弃。
enum class AutomationChange : uint8_t { Value, Name, Toggle, Range, Expand, Selection, LiveRegion, Structure };
inline constexpr uint32_t kPatternInvoke = 1u << 0;
inline constexpr uint32_t kPatternToggle = 1u << 1;
inline constexpr uint32_t kPatternValue = 1u << 2;
inline constexpr uint32_t kPatternRange = 1u << 3;
inline constexpr uint32_t kPatternExpand = 1u << 4;
inline constexpr uint32_t kPatternSelection = 1u << 5;
inline constexpr uint32_t kPatternSelectionItem = 1u << 6;
inline constexpr uint32_t kPatternGrid = 1u << 7;

inline constexpr uint32_t kMouseLeft = 0x0001;
inline constexpr uint32_t kMouseRight = 0x0002;
inline constexpr uint32_t kMouseShift = 0x0004;
inline constexpr uint32_t kMouseControl = 0x0008;
inline constexpr uint32_t kMouseMiddle = 0x0010;

// 宿主接口：控件经它请求重绘、动画、重排与焦点。窗口与离屏 Tree 都实现它。
class Host {
public:
    virtual ~Host() = default;
    virtual void HostInvalidate(const Rect& dirty) = 0;   // 空矩形 = 整窗
    virtual void HostAnimate(Control* control) = 0;       // 登记到动画时钟（OnAnimate 返回 false 后摘除）
    virtual void HostRelayout() = 0;
    virtual void HostSetFocus(Control* control) = 0;      // nullptr = 清除
    virtual Control* HostFocused() const noexcept = 0;
    virtual bool HostKeyboardFocus() const noexcept = 0;  // 最近一次输入是否来自键盘（:focus-visible）
    virtual const Theme& HostTheme() const noexcept = 0;
    virtual void HostForget(Control* subtree) = 0;        // 子树即将销毁：清掉悬停 / 捕获 / 焦点 / 动画登记
    virtual bool HostTouchInput() const noexcept { return false; }
    virtual void* HostNativeHandle() const noexcept { return nullptr; }
    virtual Window* HostWindow() noexcept { return nullptr; }
    // ---- 文本编辑（窗口实现；离屏 Tree 用默认）----
    virtual void HostAutomationChanged(Control* control, AutomationChange what) { (void)control; (void)what; }
    virtual void HostImeCaretChanged() {}                            // 焦点控件的 ImeCaret 变了：同步候选窗 / 开关输入法
    virtual uint32_t HostDragText(std::wstring_view text) { (void)text; return 0; }   // OLE 拖出文本，返回 DROPEFFECT_*
    // 弹出菜单（同步）：返回选中项 id，取消返回 0。分隔线 = label 为空。
    // tone：0 跟随窗口主题；1 亮场、2 暗场（玻璃宿主的页面明暗与窗口主题不一致时由控件指定）。
    virtual int HostPopupMenu(std::span<const struct PopupMenuItem> items, Point window_dip, int tone = 0) {
        (void)items; (void)window_dip; (void)tone; return 0;
    }
};

struct PopupMenuItem {
    int id = 0;
    std::wstring label;      // 空 = 分隔线
    std::wstring shortcut;   // 右对齐提示（如 Ctrl+C）
    bool enabled = true;
    bool checked = false;    // 右侧画一枚强调色勾（开关 / 单选的当前项），不占快捷键位
};

// 弱引用挂链（控件销毁时清空观察者）。
struct WeakLink {
    void (*clear)(void*) = nullptr;
    void (*rebind)(void* slot, Control* host) = nullptr;
    void* slot = nullptr;
    WeakLink* next = nullptr;
    WeakLink* prev = nullptr;
    Control* host = nullptr;
};

class Control {
public:
    Control();
    virtual ~Control();
    Control(const Control&) = delete;
    Control& operator=(const Control&) = delete;
    Control(Control&& other) noexcept;
    Control& operator=(Control&& other) noexcept;

    bool Visible() const noexcept { return visible_; }
    Control& Visible(bool value);
    bool Enabled() const noexcept { return enabled_; }
    Control& Enabled(bool value);
    // 控件和祖先都可见、可用。复合控件的子编辑器与键盘路由共用此判定。
    bool CanInteract() const noexcept;
    bool HasFocus() const noexcept { return focused_; }
    Control& Focus();   // 未入宿主时空操作
    Control& Blur();
    Panel* Parent() const noexcept { return parent_; }
    const Rect& Bounds() const noexcept { return bounds_; }
    Control& SetBounds(const Rect& r);

    // 悬停提示文本（宿主负责显示）。空串 = 无提示。
    Control& ToolTip(std::wstring_view text);
    const std::wstring& ToolTip() const noexcept { return tooltip_; }
    float ToolTipDelay() const noexcept { return tooltip_delay_; }
    Control& ToolTipDelay(float seconds) {
        tooltip_delay_ = seconds;
        return *this;
    }
    bool HasToolTip() const noexcept { return !tooltip_.empty(); }
    // 右键菜单：宿主在右键抬起时沿祖先链调用，返回 true 即停止。默认不处理。
    virtual bool ShowContextMenu(Point window_dip) {
        (void)window_dip;
        return false;
    }
    Host* HostOf() const noexcept { return host_; }
    Window* WindowOf() const noexcept { return host_ ? host_->HostWindow() : nullptr; }

    Control& AccessibleName(std::wstring_view name);
    // 指针聚光：开启后指针在本控件范围内（含落在子控件上）时，宿主持续把位置写进 mouse_local_、
    // 置 spotlight_inside_ 并重绘本控件；离开时清掉。玻璃宿主用它让背景跟随指针。
    bool Spotlight() const noexcept { return spotlight_enabled_; }
    Control& Spotlight(bool enabled);
    bool SpotlightInside() const noexcept { return spotlight_inside_; }
    // Keep tracking the pointer, but coalesce decorative repaints during input bursts.
    void DeferSpotlight(bool defer);
    Point MouseLocal() const noexcept { return mouse_local_; }   // 最近一次指针位置（本控件局部 DIP）
    const std::wstring& AccessibleName() const noexcept { return accessible_name_; }
    Control& AccessibleHelp(std::wstring_view text) {
        accessible_help_ = text;
        return *this;
    }
    const std::wstring& AccessibleHelp() const noexcept { return accessible_help_; }
    Control& AccessibleId(std::wstring_view id) {   // UIA AutomationId：自动化测试按它定位
        accessible_id_ = id;
        return *this;
    }
    const std::wstring& AccessibleId() const noexcept { return accessible_id_; }
    virtual Rect AutomationItemBounds(int index) const { (void)index; return {}; }   // 条目（幽灵节点）窗口 DIP 区域；空 = 用控件自身
    virtual AutomationControlType AutomationType() const noexcept { return AutomationControlType::Pane; }
    virtual uint32_t AutomationPatterns() const noexcept { return 0; }
    virtual std::wstring AutomationName() const;
    virtual bool AutomationInvoke() { return false; }
    virtual int AutomationToggleState() const noexcept { return -1; }   // -1 无，0 关，1 开，2 中间态
    virtual bool AutomationToggle() { return false; }
    virtual std::wstring AutomationValue() const { return {}; }
    virtual bool AutomationSetValue(std::wstring_view) { return false; }
    virtual bool AutomationIsReadOnly() const noexcept { return true; }
    virtual bool AutomationIsPassword() const noexcept { return false; }
    virtual double AutomationRangeValue() const { return 0.0; }
    virtual double AutomationRangeMin() const noexcept { return 0.0; }
    virtual double AutomationRangeMax() const noexcept { return 0.0; }
    virtual double AutomationRangeSmall() const noexcept { return 1.0; }
    virtual double AutomationRangeLarge() const noexcept { return 10.0; }
    virtual bool AutomationSetRange(double) { return false; }
    virtual bool AutomationCanSelectMultiple() const noexcept { return false; }
    virtual int AutomationExpandState() const noexcept { return -1; }   // -1 无，0 折叠，1 展开
    virtual bool AutomationExpand() { return false; }
    virtual bool AutomationCollapse() { return false; }
    virtual int AutomationSelectedIndex() const noexcept { return -1; }
    virtual int AutomationItemCount() const noexcept { return 0; }
    virtual bool AutomationSelectIndex(int) { return false; }
    virtual std::wstring AutomationItemName(int) const { return {}; }
    virtual int AutomationLiveSetting() const noexcept { return 0; }   // 0 Off，1 Polite，2 Assertive

    // 布局属性。Grow > 0：主轴按权重分剩余空间；FillCross：交叉轴拉满；max 的 0 = 不限。
    Control& Grow(float weight = 1.0f);
    float GrowWeight() const noexcept { return grow_weight_; }
    Control& FillCross(bool value = true);
    bool FillsCross() const noexcept { return fill_cross_; }
    Control& MinSize(Size size);
    Control& MaxSize(Size size);
    Control& Margin(float uniform);
    Control& Margin(float horizontal, float vertical);
    Control& Margin(Thickness thickness);
    Size MinSize() const noexcept { return min_size_; }
    Size MaxSize() const noexcept { return max_size_; }
    Thickness Margin() const noexcept { return margin_; }

    // 仅键盘导航时为真（:focus-visible）。无宿主时等同 HasFocus。
    bool FocusVisible() const noexcept;
    virtual Panel* AsPanel() noexcept { return nullptr; }
    virtual const Panel* AsPanel() const noexcept { return nullptr; }
    const Rect& AbsoluteBounds() const noexcept { return absolute_; }
    virtual Rect ToolTipAnchor() const { return absolute_; }
    Size DesiredSize() const noexcept { return desired_; }

    Connection BindFocused(std::function<void(bool focused)> handler);
    // 子树主题覆盖（密度 / 控件高度 / 圆角 / 间距）：本控件及其后代测量、绘制时用覆盖后的主题。
    Control& Style(const ThemeOverride& o);
    bool HasStyle() const noexcept { return static_cast<bool>(style_); }
    Theme EffectiveTheme(const Theme& base) const { return style_ ? ApplyThemeOverride(base, *style_) : base; }

    void AttachWeak(WeakLink* link) noexcept;
    void DetachWeak(WeakLink* link) noexcept;

    // 子树挂到宿主（窗口 / Tree 设根时调用）；nullptr = 摘下。
    static void BindHostRecursive(Control* control, Host* host);

protected:
    friend class Panel;
    friend class Tree;
    friend class Window;
    friend struct UiaNode;
    friend void DrawControlTree(Painter& painter, const Theme& theme, Control* root);
    friend void DrawControlTree(Painter& painter, const Theme& theme, Control* root, const Rect& clip);

    void NotifyFocusEvent(bool focused) {
        if (focused_signal_) focused_signal_->Emit(focused);
    }

    virtual Size Measure(Size available, const Theme& theme);
    virtual void Arrange(const Rect& absolute);
    virtual void Prepare(Painter& painter) { (void)painter; }
    virtual void Prepare(Painter& painter, const Theme&) { Prepare(painter); }
    virtual void Draw(Painter& painter, const Theme& theme) = 0;
    virtual void OnMouseEnter();
    virtual void OnMouseLeave();
    virtual void OnMouseMove(Point local, uint32_t buttons) { (void)local; (void)buttons; }
    virtual void OnMouseDown(Point local, uint32_t buttons) { (void)local; (void)buttons; }
    virtual void OnMouseUp(Point local, uint32_t buttons) { (void)local; (void)buttons; }
    virtual void OnMouseDoubleClick(Point local) { (void)local; }
    virtual bool OnWheel(float delta) { (void)delta; return false; }     // delta：+1 = 向上一格
    // 顶层弹出内容不能依赖上次移动坐标，触控板滚动时指针可能从未移动过。
    virtual bool OnWheelAt(Point window_dip, float delta) { (void)window_dip; return OnWheel(delta); }
    virtual bool OnHWheel(float delta) { (void)delta; return false; }
    virtual bool CanPan() const noexcept { return false; }
    virtual void PanBy(float dx, float dy) { (void)dx; (void)dy; }
    virtual void PanFling(float vx, float vy) { (void)vx; (void)vy; }
    virtual bool PrefersDragOverPan() const noexcept { return false; }
    bool TouchInput() const noexcept { return host_ && host_->HostTouchInput(); }
    // 子级之上的覆盖层（滚动条）在 p 处是否截获输入。
    virtual bool CapturesOverlay(Point p) const { (void)p; return false; }
    virtual bool OnKey(uint32_t vk) { (void)vk; return false; }
    // 弹层或就地编辑器可优先处理 Esc，避免同时触发窗口的关闭快捷键。
    virtual bool HandlesEscape() const noexcept { return false; }
    virtual bool OnChar(wchar_t ch) { (void)ch; return false; }
    virtual void OnFocusChanged(bool focused);
    virtual bool Focusable() const noexcept { return false; }
    virtual bool ImeCaret(Point& window_dip, float& height_dip) const { (void)window_dip; (void)height_dip; return false; }
    virtual bool ImeEnabled() const noexcept { return true; }
    virtual bool ImeInline() const noexcept { return false; }
    virtual bool ImeComposing() const noexcept { return false; }
    virtual void OnImeCompose(std::wstring_view text, size_t cursor, std::string_view attributes) {
        (void)text; (void)cursor; (void)attributes;
    }
    virtual void OnImeCommit(std::wstring_view text) { (void)text; }
    virtual void OnImeEnd() {}
    virtual bool HitTransparent() const noexcept { return false; }
    virtual bool AcceptsFileDrop() const noexcept { return false; }
    virtual std::vector<std::wstring> FilterFileDrop(std::vector<std::wstring> paths) const { (void)paths; return {}; }
    virtual void OnFileDrag(bool over) { (void)over; }
    virtual void OnFileDrop(std::vector<std::wstring> paths) { (void)paths; }
    virtual bool AcceptsTextDrop() const noexcept { return false; }
    virtual void OnTextDrop(std::wstring_view text, Point window_dip) { (void)text; (void)window_dip; }
    virtual CursorShape CursorAt(Point local) const { (void)local; return CursorShape::Arrow; }
    virtual float ChromeRadius(const Theme& theme) const noexcept { return theme.radius_control; }
    // 动画帧：返回 true = 下一帧继续。
    virtual bool OnAnimate(float dt_seconds);

    void Invalidate();          // 按 absolute_ 外扩 kDirtyPadDip 请求重绘；无宿主空操作
    Rect DirtyBounds() const noexcept;
    void Animate();             // 登记动画时钟
    void NotifyAutomation(AutomationChange what);   // 值 / 名称 / 状态变了：通知读屏（无客户端时零开销）
    void RelayoutParent();      // 影响布局的属性变化后调用
    Size MeasureText(std::wstring_view text, TextRole role, float max_width = 0.0f) const;
    float MeasureWrapped(std::wstring_view text, TextRole role, float width) const;
    void* NativeWindow() const { return host_ ? host_->HostNativeHandle() : nullptr; }
    bool EaseTo(float& value, float target, float dt, float speed = 12.0f, float epsilon = 0.002f);
    float MotionScale() const noexcept;
    bool AnimationListed() const noexcept { return anim_listed_; }
    bool AdvanceAnimation(Tween& tween, float dt) const noexcept;

    bool hovered_ = false;
    bool pressed_ = false;
    bool focused_ = false;
    Point mouse_local_{0.0f, 0.0f};
    bool spotlight_enabled_ = false;
    std::unique_ptr<ThemeOverride> style_;
    bool spotlight_inside_ = false;
    bool spotlight_deferred_ = false;   // 指针此刻在本控件范围内（仅 Spotlight 开启时维护）
    Rect bounds_;     // 相对父级
    Rect absolute_;   // Arrange 算出
    Size desired_;
    float grow_weight_ = 0.0f;
    bool fill_cross_ = false;
    Size min_size_{};
    Size max_size_{};
    Thickness margin_{};
    bool visible_ = true;
    bool enabled_ = true;
    std::wstring accessible_name_;
    std::wstring accessible_help_;
    std::wstring accessible_id_;
    std::wstring tooltip_;
    float tooltip_delay_ = -1.0f;
    Panel* parent_ = nullptr;
    Host* host_ = nullptr;
    std::shared_ptr<Signal<bool>> focused_signal_;

private:
    template <class T>
    friend class WeakRef;
    mutable bool anim_listed_ = false;
    WeakLink* weak_head_ = nullptr;
    void StealFrom(Control& other) noexcept;
};

// 控件弱引用：目标销毁后自动变空（回调里删控件的保护）。
template <class T>
class WeakRef {
public:
    WeakRef() noexcept = default;
    WeakRef(T* p) { Reset(p); }
    ~WeakRef() { Reset(nullptr); }
    WeakRef(const WeakRef&) = delete;
    WeakRef& operator=(const WeakRef&) = delete;
    WeakRef& operator=(T* p) {
        Reset(p);
        return *this;
    }
    void Reset(T* p = nullptr) {
        if (link_.host) {
            link_.host->DetachWeak(&link_);
            link_.host = nullptr;
        }
        ptr_ = p;
        if (!p) return;
        link_.clear = [](void* s) { *static_cast<T**>(s) = nullptr; };
        link_.rebind = [](void* s, Control* host) { *static_cast<T**>(s) = static_cast<T*>(host); };
        link_.slot = &ptr_;
        p->AttachWeak(&link_);
    }
    T* Get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    T& operator*() const { return *ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
    WeakLink link_{};
};

// 链式设置器（返回派生类型）。
template <class D>
class ControlOf : public Control {
public:
    ControlOf() = default;
    ControlOf(const ControlOf&) = delete;
    ControlOf& operator=(const ControlOf&) = delete;
    ControlOf(ControlOf&&) noexcept = default;
    ControlOf& operator=(ControlOf&&) noexcept = default;

    bool Visible() const noexcept { return Control::Visible(); }
    bool Enabled() const noexcept { return Control::Enabled(); }
    const std::wstring& ToolTip() const noexcept { return Control::ToolTip(); }
    const std::wstring& AccessibleName() const noexcept { return Control::AccessibleName(); }
    D& OnFocused(std::function<void(bool focused)> fn) {
        Control::BindFocused(std::move(fn)).Release();
        return Self();
    }
    D& Visible(bool v) { Control::Visible(v); return Self(); }
    D& Enabled(bool v) { Control::Enabled(v); return Self(); }
    D& ToolTip(std::wstring_view text) { Control::ToolTip(text); return Self(); }
    D& ToolTip(std::string_view utf8) { return ToolTip(U8(utf8)); }
    float ToolTipDelay() const noexcept { return Control::ToolTipDelay(); }
    D& ToolTipDelay(float seconds) { Control::ToolTipDelay(seconds); return Self(); }
    D& Grow(float weight = 1.0f) { Control::Grow(weight); return Self(); }
    D& FillCross(bool value = true) { Control::FillCross(value); return Self(); }
    D& Margin(float uniform) { Control::Margin(uniform); return Self(); }
    D& Margin(float horizontal, float vertical) { Control::Margin(horizontal, vertical); return Self(); }
    D& Margin(Thickness thickness) { Control::Margin(thickness); return Self(); }
    D& MinSize(Size size) { Control::MinSize(size); return Self(); }
    D& MaxSize(Size size) { Control::MaxSize(size); return Self(); }
    D& AccessibleName(std::wstring_view name) { Control::AccessibleName(name); return Self(); }
    D& AccessibleName(std::string_view utf8) { return AccessibleName(U8(utf8)); }
    D& SetBounds(const Rect& r) { Control::SetBounds(r); return Self(); }
    D& Focus() { Control::Focus(); return Self(); }
    D& Blur() { Control::Blur(); return Self(); }

protected:
    D& Self() noexcept { return static_cast<D&>(*this); }
    const D& Self() const noexcept { return static_cast<const D&>(*this); }
};

// 控件子树绘制（宿主与离屏测试共用）：先 Prepare 再 Draw，面板按需裁剪、逐子级包装、最后覆盖层。
void DrawControlTree(Painter& painter, const Theme& theme, Control* root);
void DrawControlTree(Painter& painter, const Theme& theme, Control* root, const Rect& clip);

}  // namespace lg::rt
