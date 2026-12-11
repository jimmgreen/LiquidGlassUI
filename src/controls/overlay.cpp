// overlay.cpp —— lg::Overlay：逐子级锚点 + 滑出淡出的显隐。
#include "lg/Overlay.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

constexpr float kSlide = 22.0f;                       // 隐藏时朝边滑出的距离
constexpr kit::SpringParam kHide{16.0f, 0.82f};
constexpr kit::SpringParam kShow{15.0f, 0.7f};        // 回来时略回弹（液滴落定）

// 锚点在九宫格里的位置：-1 左/上，0 中，+1 右/下。
void Axes(Place p, int& h, int& v) {
    switch (p) {
    case Place::TopLeft: h = -1; v = -1; break;
    case Place::Top: h = 0; v = -1; break;
    case Place::TopRight: h = 1; v = -1; break;
    case Place::Left: h = -1; v = 0; break;
    case Place::Center: h = 0; v = 0; break;
    case Place::Right: h = 1; v = 0; break;
    case Place::BottomLeft: h = -1; v = 1; break;
    case Place::Bottom: h = 0; v = 1; break;
    case Place::BottomRight: h = 1; v = 1; break;
    default: h = 0; v = 0; break;
    }
}

}  // namespace

int Overlay::IndexOf(const lg::Control& child) const {
    for (size_t i = 0; i < ChildCount(); ++i) {
        if (&Child(i) == &child) return static_cast<int>(i);
    }
    return -1;
}

Overlay::Pinned* Overlay::Find(const lg::Control& child) {
    for (Pinned& p : pins_) {
        if (p.child == &child) return &p;
    }
    return nullptr;
}

const Overlay::Pinned* Overlay::Find(const lg::Control& child) const {
    for (const Pinned& p : pins_) {
        if (p.child == &child) return &p;
    }
    return nullptr;
}

Overlay& Overlay::Pin(lg::Control& child, Place place, float margin_x, float margin_y) {
    if (IndexOf(child) < 0) return *this;
    Pinned* p = Find(child);
    if (!p) {
        pins_.push_back({});
        p = &pins_.back();
        p->child = &child;
    }
    p->place = place;
    p->mx = margin_x;
    p->my = margin_y;
    Relayout();
    return *this;
}

Overlay& Overlay::Reveal(lg::Control& child, bool shown) {
    const int idx = IndexOf(child);
    if (idx < 0) return *this;
    Pinned* p = Find(child);
    if (!p) {
        Pin(child, Place::Fill, 0.0f, 0.0f);
        p = Find(child);
    }
    if (p->shown == shown) return *this;
    p->shown = shown;
    if (shown && !ChildVisible(static_cast<size_t>(idx))) SetChildVisibility(static_cast<size_t>(idx), true);
    if (MotionScale() <= 0.0f) {
        p->t.Snap(shown ? 1.0f : 0.0f);
        if (!shown) SetChildVisibility(static_cast<size_t>(idx), false);
        PlaceChildren();
        Invalidate();
        return *this;
    }
    Animate();
    return *this;
}

bool Overlay::Revealed(const lg::Control& child) const {
    const Pinned* p = Find(child);
    return !p || p->shown;
}

lg::Size Overlay::Measure(lg::Size available, const lg::Theme& theme) {
    lg::Size out{0.0f, 0.0f};
    for (size_t i = 0; i < ChildCount(); ++i) {
        const lg::Size s = MeasureChildAt(i, available, theme);
        const Pinned* p = Find(Child(i));
        const float mx = p && p->place != Place::Fill ? p->mx * 2.0f : 0.0f;
        const float my = p && p->place != Place::Fill ? p->my * 2.0f : 0.0f;
        out.w = std::max(out.w, s.w + mx);
        out.h = std::max(out.h, s.h + my);
    }
    // 横向铺满所在行（画布式容器：钉在右上的东西就该在右上）。
    if (available.w < 1e5f) out.w = std::max(out.w, available.w);
    out.h = std::max(out.h, 1.0f);
    return out;
}

void Overlay::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    PlaceChildren();
}

void Overlay::PlaceChildren() {
    const lg::Rect a = AbsoluteBounds();
    for (size_t i = 0; i < ChildCount(); ++i) {
        const Pinned* p = Find(Child(i));
        lg::Rect r{0.0f, 0.0f, a.w, a.h};
        if (p && p->place != Place::Fill) {
            const lg::Size d = ChildDesired(i);
            const float w = std::min(d.w, std::max(0.0f, a.w - p->mx * 2.0f));
            const float h = std::min(d.h, std::max(0.0f, a.h - p->my * 2.0f));
            int hx = 0, vy = 0;
            Axes(p->place, hx, vy);
            r.w = w;
            r.h = h;
            r.x = hx < 0 ? p->mx : (hx > 0 ? a.w - p->mx - w : (a.w - w) * 0.5f);
            r.y = vy < 0 ? p->my : (vy > 0 ? a.h - p->my - h : (a.h - h) * 0.5f);
            // 隐藏：朝靠的那条边滑出（上下优先；只靠左右的横着滑；居中的不动）。
            const float off = (1.0f - p->t.x) * kSlide;
            if (vy != 0) r.y += static_cast<float>(vy) * off;
            else if (hx != 0) r.x += static_cast<float>(hx) * off;
            r.x = std::round(r.x);
            r.y = std::round(r.y);
        }
        Child(i).SetBounds(r);
        ArrangeChildAt(i);
    }
}

bool Overlay::OnAnimate(float dt) {
    bool moving = lg::PanelOf<Overlay>::OnAnimate(dt);
    bool any = false;
    dt = std::min(dt, 0.05f);
    for (Pinned& p : pins_) {
        const float to = p.shown ? 1.0f : 0.0f;
        if (std::fabs(p.t.x - to) < 1e-4f && std::fabs(p.t.v) < 1e-3f) continue;
        any = true;
        if (p.t.Step(to, p.shown ? kShow : kHide, dt)) {
            moving = true;
        } else {
            p.t.Snap(to);
            if (!p.shown) {
                const int idx = IndexOf(*p.child);
                if (idx >= 0) SetChildVisibility(static_cast<size_t>(idx), false);
            }
        }
    }
    if (any) {
        PlaceChildren();
        Invalidate();
    }
    return moving;
}

void Overlay::PushChildDrawAt(size_t index, lg::Painter& painter) const {
    const Pinned* p = Find(Child(index));
    const float a = p ? std::clamp(p->t.x, 0.0f, 1.0f) : 1.0f;
    painter.PushOpacity(a);
}

void Overlay::PopChildDrawAt(size_t, lg::Painter& painter) const { painter.PopOpacity(); }

}  // namespace lg
