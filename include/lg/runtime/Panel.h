// lg/runtime/Panel.h —— 独立底层（第 3 阶段）：容器。
// Panel（手动定位）、StackPanel / Row / Column（堆叠，Grow 分剩余、横向按比例收缩）、
// WrapPanel（折行）、Grid（等分 / fr 轨道）、ZStack（层叠）、Spacer（主轴空隙）。
// 布局算法与名字层现在指向的容器逐行一致（同一套测量 / 排布规则），切换后版面不变。
#pragma once
#include "Control.h"
#include <algorithm>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace lg::rt {

class Panel : public ControlOf<Panel> {
public:
    Panel() = default;
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;
    Panel(Panel&& other) noexcept;
    Panel& operator=(Panel&& other) noexcept;
    ~Panel() override;

    Panel* AsPanel() noexcept override { return this; }
    const Panel* AsPanel() const noexcept override { return this; }

    // 子控件由父容器持有；返回引用供设置属性与事件。
    template <typename T, typename... Args>
    T& Add(Args&&... args) {
        static_assert(std::is_base_of_v<Control, T>, "Control 派生类型才能加入容器");
        auto owned = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *owned;
        Adopt(std::move(owned));
        return ref;
    }
    Panel& Add(std::unique_ptr<Control> child);
    void Remove(Control& child);
    void Clear();
    size_t ChildCount() const noexcept { return children_.size(); }
    Control* ChildAt(size_t index) const noexcept { return index < children_.size() ? children_[index].get() : nullptr; }
    Control& Child(size_t index) const;
    // 布局容器内部使用：直接设置子级相对矩形，不触发重排。
    void SetChildBounds(Control& child, const Rect& r);

    Panel& Background(Color color);
    Color Background() const noexcept { return background_; }
    // 圆角填充 + 细描边（alpha 0 不画）。
    Panel& Card(Color fill, Color stroke, float radius);
    // 空区点击（子控件优先命中）。
    Panel& OnClick(std::function<void()> handler) {
        click_.Subscribe(std::move(handler));
        return *this;
    }
    Connection BindClick(std::function<void()> handler) { return click_.Connect(std::move(handler)); }
    // 子级绘制与命中裁到 ChildrenClipBounds。
    Panel& Clip(bool value);
    virtual bool ClipChildren() const noexcept { return clip_children_; }
    virtual Rect ChildrenClipBounds() const noexcept { return AbsoluteBounds(); }
    // 子级绘完后的覆盖层（滚动条）。
    virtual void DrawOverlay(Painter& painter, const Theme& theme) { (void)painter; (void)theme; }
    // 子级坐标映射（缩放视图）；命中与 ToLocal 走同一映射。默认恒等。
    virtual Point MapToChildren(Point window_dip) const { return window_dip; }
    virtual Rect MapClipToChildren(const Rect& clip) const { return clip; }
    virtual void PushChildDraw(Painter& painter) const { (void)painter; }
    virtual void PopChildDraw(Painter& painter) const { (void)painter; }
    // 逐子级绘制包装（页面切换入场 / 退场）；必须成对。
    virtual void PushChildDrawAt(size_t index, Painter& painter) const { (void)index; (void)painter; }
    virtual void PopChildDrawAt(size_t index, Painter& painter) const { (void)index; (void)painter; }

protected:
    friend class Tree;
    friend class Window;
    Size Measure(Size available, const Theme& theme) override;
    void Arrange(const Rect& absolute) override;
    void Draw(Painter& painter, const Theme& theme) override;
    void OnMouseUp(Point local, uint32_t buttons) override;
    void Relayout();   // 结构或内容变化后请求重新布局

    bool ChildVisible(size_t index) const;
    const Size& ChildDesired(size_t index) const;
    void SetChildVisibility(size_t index, bool visible);
    Size MeasureChildAt(size_t index, Size available, const Theme& theme);
    void ArrangeChildAt(size_t index);     // 按子级相对 bounds_ 排到父级绝对坐标
    void SyncChildAbsolute(size_t index);  // 只写绝对矩形，不递归 Arrange

    std::vector<std::unique_ptr<Control>> children_;
    Color background_{0.0f, 0.0f, 0.0f, 0.0f};
    Color card_fill_{0.0f, 0.0f, 0.0f, 0.0f};
    Color card_stroke_{0.0f, 0.0f, 0.0f, 0.0f};
    float card_radius_ = 0.0f;
    bool clip_children_ = false;
    Signal<> click_;

private:
    void Adopt(std::unique_ptr<Control> owned);
};

template <class D>
class PanelOf : public Panel {
public:
    PanelOf() = default;
    PanelOf(const PanelOf&) = delete;
    PanelOf& operator=(const PanelOf&) = delete;
    PanelOf(PanelOf&&) noexcept = default;
    PanelOf& operator=(PanelOf&&) noexcept = default;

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
    D& Background(Color color) { Panel::Background(color); return Self(); }
    D& Card(Color fill, Color stroke, float radius) { Panel::Card(fill, stroke, radius); return Self(); }
    D& OnClick(std::function<void()> handler) { Panel::OnClick(std::move(handler)); return Self(); }
    D& Clip(bool value) { Panel::Clip(value); return Self(); }
    using Panel::Add;
    D& Add(std::unique_ptr<Control> child) { Panel::Add(std::move(child)); return Self(); }

protected:
    D& Self() noexcept { return static_cast<D&>(*this); }
    const D& Self() const noexcept { return static_cast<const D&>(*this); }
};

class StackPanel : public PanelOf<StackPanel> {
public:
    enum class Orientation { Vertical, Horizontal };
    using Orient = Orientation;
    using CrossAlign = rt::CrossAlign;
    using MainAlign = rt::MainAlign;

    StackPanel() = default;
    explicit StackPanel(Orientation orientation) : orientation_(orientation) {}
    StackPanel& Orientation(Orient value) { orientation_ = value; Relayout(); return *this; }
    Orient Orientation() const noexcept { return orientation_; }
    StackPanel& Spacing(float value) { spacing_ = value; Relayout(); return *this; }
    StackPanel& Padding(float uniform) { return Padding(uniform, uniform); }
    StackPanel& Padding(float horizontal, float vertical) {
        padding_h_ = horizontal;
        padding_v_ = vertical;
        Relayout();
        return *this;
    }
    StackPanel& AlignCross(CrossAlign value) { cross_align_ = value; Relayout(); return *this; }
    StackPanel& AlignMain(MainAlign value) { main_align_ = value; Relayout(); return *this; }
    StackPanel& Comfortable();
    StackPanel& Dense();

protected:
    Size Measure(Size available, const Theme& theme) override;
    void Arrange(const Rect& absolute) override;

    Orient orientation_ = Orientation::Vertical;
    CrossAlign cross_align_ = CrossAlign::Stretch;
    MainAlign main_align_ = MainAlign::Start;
    float spacing_ = 0.0f;
    float padding_h_ = 0.0f;
    float padding_v_ = 0.0f;
};

class Row : public StackPanel {
public:
    Row() : StackPanel(Orientation::Horizontal) {}
};
class Column : public StackPanel {
public:
    Column() : StackPanel(Orientation::Vertical) {}
};
using HStack = Row;
using VStack = Column;

class WrapPanel : public PanelOf<WrapPanel> {
public:
    enum class Orientation { Horizontal, Vertical };
    using Orient = Orientation;
    WrapPanel() = default;
    explicit WrapPanel(Orientation orientation) : orientation_(orientation) {}
    WrapPanel& Orientation(Orient value) { orientation_ = value; Relayout(); return *this; }
    WrapPanel& Gap(float value) { return Gap(value, value); }
    WrapPanel& Gap(float column, float row) {
        gap_x_ = (std::max)(0.0f, column);
        gap_y_ = (std::max)(0.0f, row);
        Relayout();
        return *this;
    }
    WrapPanel& Padding(float uniform) { return Padding(uniform, uniform); }
    WrapPanel& Padding(float horizontal, float vertical) {
        padding_h_ = horizontal;
        padding_v_ = vertical;
        Relayout();
        return *this;
    }

protected:
    Size Measure(Size available, const Theme& theme) override;
    void Arrange(const Rect& absolute) override;
    Orient orientation_ = Orientation::Horizontal;
    float gap_x_ = 0.0f;
    float gap_y_ = 0.0f;
    float padding_h_ = 0.0f;
    float padding_v_ = 0.0f;
};

// 主轴空隙。默认 Grow(1) 吃剩余空间；Spacer(12) 为固定缝。
class Spacer : public ControlOf<Spacer> {
public:
    Spacer();
    explicit Spacer(float gap);

protected:
    Size Measure(Size available, const Theme& theme) override;
    void Draw(Painter& painter, const Theme& theme) override;
    bool HitTransparent() const noexcept override { return true; }
    float gap_ = 0.0f;
};

// 等分列：Grid(2)。加权轨道：Grid(1, 0, 1) = 1fr / auto / 1fr。子级按行主序填入。
class Grid : public PanelOf<Grid> {
public:
    explicit Grid(int equal_columns = 2);
    template <typename... Rest>
    Grid(double first, Rest... rest) : tracks_{static_cast<float>(first), static_cast<float>(rest)...} {}

    Grid& Columns(int equal_columns);
    Grid& MinColumnWidth(float width, int maximum_columns = 0) {
        min_column_width_ = (std::max)(0.0f, width);
        max_columns_ = (std::max)(0, maximum_columns);
        Relayout();
        return *this;
    }
    Grid& Gap(float value) { return Gap(value, value); }
    Grid& Gap(float column, float row);
    Grid& Padding(float uniform) { return Padding(uniform, uniform); }
    Grid& Padding(float horizontal, float vertical);

protected:
    Size Measure(Size available, const Theme& theme) override;
    void Arrange(const Rect& absolute) override;
    std::vector<float> tracks_;
    float min_column_width_ = 0.0f;
    int max_columns_ = 0;
    float gap_x_ = 0.0f;
    float gap_y_ = 0.0f;
    float padding_h_ = 0.0f;
    float padding_v_ = 0.0f;
};

// 层叠：子级叠在同一矩形。默认居中；FillCross 拉满两轴。
class ZStack : public PanelOf<ZStack> {
public:
    using Align = rt::CrossAlign;
    ZStack& Padding(float uniform) { return Padding(uniform, uniform); }
    ZStack& Padding(float horizontal, float vertical) {
        padding_h_ = horizontal;
        padding_v_ = vertical;
        Relayout();
        return *this;
    }
    ZStack& AlignH(Align value) { align_h_ = value; Relayout(); return *this; }
    ZStack& AlignV(Align value) { align_v_ = value; Relayout(); return *this; }

protected:
    Size Measure(Size available, const Theme& theme) override;
    void Arrange(const Rect& absolute) override;
    Align align_h_ = Align::Center;
    Align align_v_ = Align::Center;
    float padding_h_ = 0.0f;
    float padding_v_ = 0.0f;
};

}  // namespace lg::rt
