// control.cpp —— lg::rt 控件基类、Panel 基础行为与子树绘制。
#include "lg/runtime/Control.h"
#include "lg/runtime/Painter.h"
#include "lg/runtime/Panel.h"
#include "lg/runtime/Text.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>

namespace lg::rt {

// ---- Control ----

Control::Control() = default;

void Control::StealFrom(Control& o) noexcept {
    hovered_ = std::exchange(o.hovered_, false);
    pressed_ = std::exchange(o.pressed_, false);
    focused_ = std::exchange(o.focused_, false);
    mouse_local_ = o.mouse_local_;
    style_ = std::move(o.style_);
    spotlight_enabled_ = std::exchange(o.spotlight_enabled_, false);
    spotlight_deferred_ = std::exchange(o.spotlight_deferred_, false);
    bounds_ = o.bounds_;
    absolute_ = o.absolute_;
    desired_ = o.desired_;
    grow_weight_ = std::exchange(o.grow_weight_, 0.0f);
    fill_cross_ = std::exchange(o.fill_cross_, false);
    min_size_ = o.min_size_;
    max_size_ = o.max_size_;
    margin_ = o.margin_;
    visible_ = o.visible_;
    enabled_ = o.enabled_;
    accessible_name_ = std::move(o.accessible_name_);
    accessible_help_ = std::move(o.accessible_help_);
    tooltip_ = std::move(o.tooltip_);
    tooltip_delay_ = std::exchange(o.tooltip_delay_, -1.0f);
    parent_ = std::exchange(o.parent_, nullptr);
    host_ = std::exchange(o.host_, nullptr);
    focused_signal_ = std::move(o.focused_signal_);
    anim_listed_ = std::exchange(o.anim_listed_, false);
    // 弱引用挂在对象地址上：移动后把既有观察重挂到新地址；move-assign 时并入目标原有观察。
    WeakLink* own = weak_head_;
    WeakLink* adopted = std::exchange(o.weak_head_, nullptr);
    if (adopted) {
        weak_head_ = adopted;
        WeakLink* last = nullptr;
        for (WeakLink* link = weak_head_; link; link = link->next) {
            link->host = this;
            if (link->rebind) link->rebind(link->slot, this);
            last = link;
        }
        if (own) {
            last->next = own;
            own->prev = last;
        }
    }
}

Control::Control(Control&& o) noexcept { StealFrom(o); }

Control& Control::operator=(Control&& o) noexcept {
    if (this != &o) StealFrom(o);
    return *this;
}

Control::~Control() {
    while (weak_head_) {
        WeakLink* link = weak_head_;
        weak_head_ = link->next;
        if (link->clear && link->slot) link->clear(link->slot);
        link->host = nullptr;
        link->next = nullptr;
        link->prev = nullptr;
        link->slot = nullptr;
        link->clear = nullptr;
    }
}

void Control::AttachWeak(WeakLink* link) noexcept {
    if (!link) return;
    link->host = this;
    link->prev = nullptr;
    link->next = weak_head_;
    if (weak_head_) weak_head_->prev = link;
    weak_head_ = link;
}

void Control::DetachWeak(WeakLink* link) noexcept {
    if (!link || link->host != this) return;
    if (link->prev) link->prev->next = link->next;
    else weak_head_ = link->next;
    if (link->next) link->next->prev = link->prev;
    link->host = nullptr;
    link->next = nullptr;
    link->prev = nullptr;
}

void Control::BindHostRecursive(Control* control, Host* host) {
    if (!control) return;
    control->host_ = host;
    if (Panel* panel = control->AsPanel()) {
        for (size_t i = 0; i < panel->ChildCount(); ++i) BindHostRecursive(&panel->Child(i), host);
    }
}

Control& Control::Visible(bool value) {
    if (visible_ == value) return *this;
    visible_ = value;
    RelayoutParent();
    return *this;
}

Control& Control::Enabled(bool value) {
    if (enabled_ == value) return *this;
    enabled_ = value;
    if (!value) {
        pressed_ = false;
        hovered_ = false;
    }
    Invalidate();
    return *this;
}

Control& Control::SetBounds(const Rect& r) {
    if (bounds_.x == r.x && bounds_.y == r.y && bounds_.w == r.w && bounds_.h == r.h) return *this;
    bounds_ = r;
    RelayoutParent();
    return *this;
}

Control& Control::Style(const ThemeOverride& o) {
    style_ = std::make_unique<ThemeOverride>(o);
    RelayoutParent();
    Invalidate();
    return *this;
}

void Control::DeferSpotlight(bool defer) {
    if (spotlight_deferred_ == defer) return;
    spotlight_deferred_ = defer;
    if (!defer && spotlight_enabled_) {
        Invalidate();
        Animate();
    }
}

Control& Control::Spotlight(bool enabled) {
    spotlight_enabled_ = enabled;
    if (!enabled) spotlight_inside_ = false;
    Invalidate();
    return *this;
}

Control& Control::AccessibleName(std::wstring_view name) {
    if (accessible_name_ == name) return *this;
    accessible_name_ = std::wstring(name);
    NotifyAutomation(AutomationChange::Name);
    return *this;
}

std::wstring Control::AutomationName() const { return accessible_name_; }

void Control::NotifyAutomation(AutomationChange what) {
    if (host_) host_->HostAutomationChanged(this, what);
}

Control& Control::Grow(float weight) {
    weight = std::max(0.0f, weight);
    if (grow_weight_ == weight) return *this;
    grow_weight_ = weight;
    RelayoutParent();
    return *this;
}

Control& Control::FillCross(bool value) {
    if (fill_cross_ == value) return *this;
    fill_cross_ = value;
    RelayoutParent();
    return *this;
}

Control& Control::MinSize(Size size) {
    size.w = std::max(0.0f, size.w);
    size.h = std::max(0.0f, size.h);
    if (min_size_.w == size.w && min_size_.h == size.h) return *this;
    min_size_ = size;
    RelayoutParent();
    return *this;
}

Control& Control::MaxSize(Size size) {
    size.w = std::max(0.0f, size.w);
    size.h = std::max(0.0f, size.h);
    if (max_size_.w == size.w && max_size_.h == size.h) return *this;
    max_size_ = size;
    RelayoutParent();
    return *this;
}

Control& Control::Margin(float uniform) { return Margin(Thickness::Uniform(uniform)); }
Control& Control::Margin(float horizontal, float vertical) { return Margin(Thickness::HV(horizontal, vertical)); }

Control& Control::Margin(Thickness t) {
    t.left = std::max(0.0f, t.left);
    t.top = std::max(0.0f, t.top);
    t.right = std::max(0.0f, t.right);
    t.bottom = std::max(0.0f, t.bottom);
    if (margin_.left == t.left && margin_.top == t.top && margin_.right == t.right && margin_.bottom == t.bottom) return *this;
    margin_ = t;
    RelayoutParent();
    return *this;
}

bool Control::CanInteract() const noexcept {
    for (const Control* node = this; node; node = node->parent_) {
        if (!node->visible_ || !node->enabled_) return false;
    }
    return true;
}

bool Control::FocusVisible() const noexcept {
    if (!focused_ || !CanInteract()) return false;
    if (!host_) return true;
    return host_->HostKeyboardFocus();
}

Size Control::Measure(Size, const Theme&) {
    return {bounds_.w, bounds_.h};   // 默认：手动定位的控件使用设定尺寸
}

Size Control::MeasureText(std::wstring_view text, TextRole role, float max_width) const {
    return MeasureUiText(text, role, max_width);
}

float Control::MeasureWrapped(std::wstring_view text, TextRole role, float width) const {
    return MeasureWrappedHeight(text, role, width);
}

void Control::Arrange(const Rect& absolute) { absolute_ = absolute; }

void Control::OnMouseEnter() {
    hovered_ = true;
    Invalidate();
}

void Control::OnMouseLeave() {
    hovered_ = false;
    pressed_ = false;
    Invalidate();
}

void Control::OnFocusChanged(bool focused) {
    focused_ = focused;
    Invalidate();
}

Connection Control::BindFocused(std::function<void(bool focused)> handler) {
    if (!handler) return {};
    if (!focused_signal_) focused_signal_ = std::make_shared<Signal<bool>>();
    return focused_signal_->Connect(std::move(handler));
}

bool Control::OnAnimate(float) { return false; }

float Control::MotionScale() const noexcept {
    if (!host_) return 1.0f;
    return host_->HostTheme().motion_scale;
}

bool Control::EaseTo(float& value, float target, float dt, float speed, float epsilon) {
    const float m = MotionScale();
    if (m <= 0.001f) {
        value = target;
        return false;
    }
    return ::lg::rt::EaseTo(value, target, dt / m, speed, epsilon);
}

bool Control::AdvanceAnimation(Tween& tween, float dt) const noexcept {
    if (MotionScale() <= 0.001f) {
        tween.Snap(tween.to);
        return false;
    }
    return tween.Tick(dt);
}

void Control::Invalidate() {
    if (!host_) return;
    // 自己或祖先隐藏：画不出来，不请求重画（隐藏页上的动画不再拖着整窗出帧）。
    // 重新显示时 Visible(true) → HostRelayout 整窗重排重画，不会漏。
    for (const Control* c = this; c; c = c->parent_)
        if (!c->visible_) return;
    host_->HostInvalidate(DirtyBounds());
}

Rect Control::DirtyBounds() const noexcept {
    if (absolute_.IsEmpty()) return {};
    return absolute_.Inset(-kDirtyPadDip, -kDirtyPadDip);
}

void Control::Animate() {
    if (host_) host_->HostAnimate(this);
}

void Control::RelayoutParent() {
    if (host_) host_->HostRelayout();
}

Control& Control::Focus() {
    if (host_) host_->HostSetFocus(this);
    return *this;
}

Control& Control::Blur() {
    if (host_ && focused_) host_->HostSetFocus(nullptr);
    return *this;
}

Control& Control::ToolTip(std::wstring_view text) {
    tooltip_ = std::wstring(text);
    return *this;
}

// ---- Panel ----

Panel::Panel(Panel&& o) noexcept
    : ControlOf<Panel>(std::move(o)),
      children_(std::move(o.children_)),
      background_(o.background_),
      card_fill_(o.card_fill_),
      card_stroke_(o.card_stroke_),
      card_radius_(o.card_radius_),
      clip_children_(o.clip_children_),
      click_(std::move(o.click_)) {
    for (auto& c : children_)
        if (c) c->parent_ = this;
}

Panel& Panel::operator=(Panel&& o) noexcept {
    if (this == &o) return *this;
    ControlOf<Panel>::operator=(std::move(o));
    children_ = std::move(o.children_);
    background_ = o.background_;
    card_fill_ = o.card_fill_;
    card_stroke_ = o.card_stroke_;
    card_radius_ = o.card_radius_;
    clip_children_ = o.clip_children_;
    click_ = std::move(o.click_);
    for (auto& c : children_)
        if (c) c->parent_ = this;
    return *this;
}

Panel::~Panel() = default;

void Panel::Adopt(std::unique_ptr<Control> owned) {
    Control& ref = *owned;
    children_.push_back(std::move(owned));
    ref.parent_ = this;
    BindHostRecursive(&ref, host_);   // 本面板已入宿主时，新子树整体补绑定
    Relayout();
}

Panel& Panel::Add(std::unique_ptr<Control> child) {
    if (!child || child->parent_) return *this;   // 已有父级的控件不能再加
    Adopt(std::move(child));
    return *this;
}

Control& Panel::Child(size_t index) const {
    if (index >= children_.size()) std::terminate();   // 越界是编程错误
    return *children_[index];
}

void Panel::Remove(Control& child) {
    for (auto it = children_.begin(); it != children_.end(); ++it) {
        if (it->get() == &child) {
            if (host_) host_->HostForget(&child);   // 宿主不得留存指向已销毁控件的指针
            children_.erase(it);
            RelayoutParent();
            return;
        }
    }
}

void Panel::Clear() {
    if (children_.empty()) return;
    if (host_)
        for (const auto& child : children_) host_->HostForget(child.get());
    children_.clear();
    RelayoutParent();
}

Panel& Panel::Background(Color color) {
    background_ = color;
    Invalidate();
    return *this;
}

Panel& Panel::Clip(bool value) {
    if (clip_children_ == value) return *this;
    clip_children_ = value;
    Invalidate();
    return *this;
}

Panel& Panel::Card(Color fill, Color stroke, float radius) {
    card_fill_ = fill;
    card_stroke_ = stroke;
    card_radius_ = radius;
    Invalidate();
    return *this;
}

void Panel::SetChildBounds(Control& child, const Rect& r) { child.bounds_ = r; }

bool Panel::ChildVisible(size_t index) const { return index < children_.size() && children_[index]->visible_; }

const Size& Panel::ChildDesired(size_t index) const { return children_[index]->desired_; }

void Panel::SetChildVisibility(size_t index, bool visible) {
    if (index < children_.size()) children_[index]->visible_ = visible;
}

Size Panel::MeasureChildAt(size_t index, Size available, const Theme& theme) {
    if (index >= children_.size()) return {};
    Control& child = *children_[index];
    const Thickness m = child.margin_;
    Size inner = available;
    if (inner.w < 1.0e4f) inner.w = std::max(0.0f, inner.w - m.Horizontal());
    if (inner.h < 1.0e4f) inner.h = std::max(0.0f, inner.h - m.Vertical());
    Size d = child.style_ ? child.Measure(inner, child.EffectiveTheme(theme)) : child.Measure(inner, theme);
    if (child.min_size_.w > 0.0f) d.w = std::max(d.w, child.min_size_.w);
    if (child.min_size_.h > 0.0f) d.h = std::max(d.h, child.min_size_.h);
    if (child.max_size_.w > 0.0f) d.w = std::min(d.w, child.max_size_.w);
    if (child.max_size_.h > 0.0f) d.h = std::min(d.h, child.max_size_.h);
    d.w += m.Horizontal();
    d.h += m.Vertical();
    child.desired_ = d;
    return child.desired_;
}

void Panel::SyncChildAbsolute(size_t index) {
    if (index >= children_.size()) return;
    Control& child = *children_[index];
    const Rect& b = child.bounds_;
    const Size& d = child.desired_;
    const Thickness m = child.margin_;
    const float w = std::max(0.0f, (b.w > 0.5f ? b.w : d.w) - m.Horizontal());
    const float h = std::max(0.0f, (b.h > 0.5f ? b.h : d.h) - m.Vertical());
    child.absolute_ = {absolute_.x + b.x + m.left, absolute_.y + b.y + m.top, w, h};
}

void Panel::ArrangeChildAt(size_t index) {
    if (index >= children_.size()) return;
    Control& child = *children_[index];
    const Rect& b = child.bounds_;
    const Size& d = child.desired_;
    const Thickness m = child.margin_;
    // 宽 / 高为 0 表示该轴随内容。
    const float w = std::max(0.0f, (b.w > 0.5f ? b.w : d.w) - m.Horizontal());
    const float h = std::max(0.0f, (b.h > 0.5f ? b.h : d.h) - m.Vertical());
    child.Arrange({absolute_.x + b.x + m.left, absolute_.y + b.y + m.top, w, h});
}

Size Panel::Measure(Size available, const Theme& theme) {
    float max_right = 0.0f, max_bottom = 0.0f;
    for (size_t i = 0; i < children_.size(); ++i) {
        if (!ChildVisible(i)) continue;
        Control& child = Child(i);
        const Rect& b = child.bounds_;
        // 手动定位面板也先测子树，否则嵌套堆叠的 desired_ 为 0、内容叠在一处。
        const Size child_available{b.w > 0.0f ? b.w : available.w, b.h > 0.0f ? b.h : available.h};
        const Size desired = MeasureChildAt(i, child_available, theme);
        max_right = std::max(max_right, b.x + std::max(b.w, desired.w));
        max_bottom = std::max(max_bottom, b.y + std::max(b.h, desired.h));
    }
    return {std::max(max_right, bounds_.w), std::max(max_bottom, bounds_.h)};
}

void Panel::Arrange(const Rect& absolute) {
    absolute_ = absolute;
    for (size_t i = 0; i < children_.size(); ++i) {
        if (ChildVisible(i)) ArrangeChildAt(i);
    }
}

void Panel::Draw(Painter& painter, const Theme&) {
    if (card_fill_.a > 0.0f || card_stroke_.a > 0.0f) {
        painter.FillRoundedRect(absolute_, card_radius_, card_fill_);
        painter.StrokeRoundedRect(absolute_, card_radius_, card_stroke_);
        return;
    }
    if (background_.a > 0.0f) painter.FillRect(absolute_, background_);
}

void Panel::OnMouseUp(Point local, uint32_t) {
    if (!enabled_ || click_.Empty()) return;
    if (local.x >= 0.0f && local.y >= 0.0f && local.x <= absolute_.w && local.y <= absolute_.h) click_.Emit();
}

void Panel::Relayout() { RelayoutParent(); }

// ---- 子树绘制 ----

void DrawControlTree(Painter& painter, const Theme& theme, Control* root) {
    DrawControlTree(painter, theme, root, {-1.0e6f, -1.0e6f, 2.0e6f, 2.0e6f});
}

void DrawControlTree(Painter& painter, const Theme& base, Control* root, const Rect& clip) {
    if (!root || !root->Visible()) return;
    // 子树覆盖：只有设了 Style 的节点才合成一份新主题（其余直接沿用引用，零拷贝）。
    std::unique_ptr<Theme> styled = root->style_ ? std::make_unique<Theme>(root->EffectiveTheme(base)) : nullptr;
    const Theme& theme = styled ? *styled : base;
    if (!root->absolute_.IsEmpty()) {
        if (root->absolute_.Inset(-kDirtyPadDip, -kDirtyPadDip).Intersect(clip).IsEmpty()) return;
    }
    WeakRef<Control> live(root);
    root->Prepare(painter, theme);
    if (!live) return;
    root->Draw(painter, theme);
    if (Panel* panel = root->AsPanel()) {
        const bool clip_children = panel->ClipChildren();
        if (clip_children) painter.PushClip(panel->ChildrenClipBounds());
        panel->PushChildDraw(painter);
        const Rect child_clip = panel->MapClipToChildren(clip_children ? clip.Intersect(panel->ChildrenClipBounds()) : clip);
        for (size_t i = 0; i < panel->ChildCount(); ++i) {
            panel->PushChildDrawAt(i, painter);
            DrawControlTree(painter, theme, &panel->Child(i), child_clip);
            panel->PopChildDrawAt(i, painter);
        }
        panel->PopChildDraw(painter);
        if (clip_children) painter.PopClip();
        panel->DrawOverlay(painter, theme);
    }
}

}  // namespace lg::rt
