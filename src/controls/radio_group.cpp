// radio_group.cpp —— 玻璃单选组：一枚玻璃帽在选项之间滑动（cap_glass.h 的清透帽）。
#include "lg/RadioGroup.h"
#include "cap_glass.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkSpace = 0x20, kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27,
                   kVkDown = 0x28;
constexpr float kCap = 1.2f;               // 帽 = 盒子 × 1.2（Checkbox CAP）
constexpr float kLabelGap = 12.0f;         // 盒子到标签
constexpr float kRowGap = 12.0f, kColGap = 20.0f;
constexpr float kDot = 0.38f;              // 白点直径 / 盒子
constexpr kit::SpringParam kSlide{14.0f, 0.72f};
constexpr kit::SpringParam kFill{18.0f, 1.0f};
constexpr float kStretchPerSpeed = 0.0016f;   // 每 DIP/s 拉长的比例
constexpr float kStretchMax = 0.55f;

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

RadioGroup::RadioGroup(std::initializer_list<std::wstring_view> labels, int selected) {
    for (std::wstring_view l : labels) Item(l);
    selected_ = std::clamp(selected, 0, std::max(0, static_cast<int>(items_.size()) - 1));
    for (size_t i = 0; i < items_.size(); ++i) items_[i].fill.Snap(static_cast<int>(i) == selected_ ? 1.0f : 0.0f);
}

RadioGroup& RadioGroup::Item(std::wstring_view label, std::wstring_view description) {
    Entry e;
    e.label = std::wstring(label);
    e.description = std::wstring(description);
    e.fill.Snap(static_cast<int>(items_.size()) == selected_ ? 1.0f : 0.0f);
    items_.push_back(std::move(e));
    cap_placed_ = false;
    RelayoutParent();
    return *this;
}

RadioGroup& RadioGroup::Selected(int index) {
    if (items_.empty()) return *this;
    Pick(std::clamp(index, 0, static_cast<int>(items_.size()) - 1), false);
    if (!cap_placed_) {   // 还没画过：直接落位，不播放
        for (size_t i = 0; i < items_.size(); ++i) items_[i].fill.Snap(static_cast<int>(i) == selected_ ? 1.0f : 0.0f);
    }
    return *this;
}

void RadioGroup::SingleChecked(bool on) {
    if (single_checked_ == on) return;
    single_checked_ = on;
    if (!cap_placed_ && !items_.empty()) items_[0].fill.Snap(on ? 1.f : 0.f);
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Toggle);
}

RadioGroup& RadioGroup::SizeClass(CheckboxSize size) {
    size_ = size;
    cap_placed_ = false;
    RelayoutParent();
    return *this;
}

RadioGroup& RadioGroup::Horizontal(bool horizontal) {
    horizontal_ = horizontal;
    cap_placed_ = false;
    RelayoutParent();
    return *this;
}

RadioGroup& RadioGroup::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

std::wstring RadioGroup::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return selected_ >= 0 && selected_ < static_cast<int>(items_.size()) ? items_[static_cast<size_t>(selected_)].label
                                                                          : std::wstring();
}

float RadioGroup::Box() const noexcept {
    return size_ == CheckboxSize::Small ? 18.0f : (size_ == CheckboxSize::Large ? 28.0f : 22.0f);
}

lg::Size RadioGroup::Measure(lg::Size, const lg::Theme&) {
    const float box = Box();
    // 帽比盒子大 0.1 × 2，加上按住膨胀：四周留出余量，玻璃不被裁。
    const float m = std::ceil(box * (kCap * 1.18f - 1.0f) * 0.5f);
    float x = m, y = m, w = 0.0f, h = 0.0f;
    for (Entry& e : items_) {
        e.text.Set(e.label, e.description, 20.0f);
        const lg::Size ts = e.text.Size();
        const float rw = box + (e.text.Empty() ? 0.0f : kLabelGap + ts.w);
        const float rh = std::max(box, ts.h);
        e.row = {x, y, rw, rh};
        if (horizontal_) {
            x += rw + kColGap;
            w = x - kColGap;
            h = std::max(h, rh);
        } else {
            y += rh + kRowGap;
            h = y - kRowGap;
            w = std::max(w, rw);
        }
    }
    if (horizontal_) h += m;
    else w += m;
    return {w + m, h + m};
}

lg::Point RadioGroup::BoxCenter(int i) const {
    const float box = Box();
    const lg::Rect& r = items_[static_cast<size_t>(i)].row;
    // items-start：盒子在第一行（标签行高 20）里居中。
    const float top = r.y + std::max(0.0f, (std::min(r.h, 20.0f) - box) * 0.5f);
    return {absolute_.x + r.x + box * 0.5f, absolute_.y + top + box * 0.5f};
}

int RadioGroup::RowAt(lg::Point local) const {
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const lg::Rect& r = items_[static_cast<size_t>(i)].row;
        const float pad = (horizontal_ ? kColGap : kRowGap) * 0.5f;
        if (local.x >= r.x - pad && local.x <= r.Right() + pad && local.y >= r.y - pad && local.y <= r.Bottom() + pad) {
            return i;
        }
    }
    return -1;
}

void RadioGroup::Pick(int i, bool notify) {
    if (i < 0 || i >= static_cast<int>(items_.size())) return;
    const bool changed = i != selected_;
    selected_ = i;
    Animate();
    Invalidate();
    if ((changed || !single_checked_) && notify && change_) change_(i);
}

void RadioGroup::PaintLabels(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const float box = Box();
    lg::Color ink = IsDarkTheme(theme) ? lg::Color{1, 1, 1, 1} : neutral::k900;
    lg::Color muted = neutral::k500;
    if (!CanInteract()) {
        ink.a *= 0.54f;
        muted.a *= 0.4f;
    }
    for (Entry& e : items_) {
        if (e.text.Empty()) continue;
        const float block = std::max(box, e.text.Size().h);
        const float top = absolute_.y + e.row.y + (block - e.text.Size().h) * 0.5f;
        e.text.Paint(painter, absolute_.x + e.row.x + box + kLabelGap, top, ink, muted, Surface(theme), prepare);
    }
}

void RadioGroup::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintLabels(painter, theme, true); }

void RadioGroup::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (items_.empty()) return;
    const bool dark = IsDarkTheme(theme);
    const float box = Box();
    const auto accent = !CanInteract() ? Page(theme).muted_fg : (accent_.a > 0.0f ? accent_ : tokens::kAccent);
    const lg::Color well = dark ? lg::Color{1, 1, 1, 0.06f} : lg::Color{0, 0, 0, 0.055f};
    const float alpha = CanInteract() ? 1.0f : 0.4f;

    if (!cap_placed_) {
        const lg::Point sc = BoxCenter(selected_);
        cap_.Snap(horizontal_ ? sc.x - absolute_.x : sc.y - absolute_.y);
        cap_placed_ = true;
    }
    {
        // 布局变了（行高、换选未起钟）而帽不在选中项上：起钟让它滑过去。
        const lg::Point sc = BoxCenter(selected_);
        const float target = horizontal_ ? sc.x - absolute_.x : sc.y - absolute_.y;
        if (std::fabs(cap_.x - target) > 0.5f) Animate();
    }
    const float cap_at = cap_.x;
    // 凹陷、填充与白点：先平画一遍（帽外面看到的就是它），再作为覆盖层交给帽去弯折。
    std::vector<GlassOverlay> layers;
    layers.reserve(items_.size() * 3);
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const lg::Point c = BoxCenter(i);
        const lg::Rect b{c.x - box * 0.5f, c.y - box * 0.5f, box, box};
        const float f = std::clamp(items_[static_cast<size_t>(i)].fill.x, 0.0f, 1.0f);
        // 只有帽附近的项需要交给玻璃弯折（覆盖层最多 24 个）。
        const float at = horizontal_ ? c.x - absolute_.x : c.y - absolute_.y;
        const bool bend = std::fabs(at - cap_at) < box * 2.2f && layers.size() + 3 <= kMaxGlassOverlays;
        painter.FillRoundedRect(b, box * 0.5f, WithAlpha(well, alpha));
        if (bend) layers.push_back({OverlayKind::Rect, b, box * 0.5f, well});
        if (f > 0.002f) {
            painter.FillRoundedRect(b, box * 0.5f, WithAlpha(accent, f * alpha));
            if (bend) layers.push_back({OverlayKind::Rect, b, box * 0.5f, WithAlpha(accent, f)});
            const float d = box * kDot * (0.4f + 0.6f * f);
            const lg::Rect dot{c.x - d * 0.5f, c.y - d * 0.5f, d, d};
            painter.FillRoundedRect(dot, d * 0.5f, {1.0f, 1.0f, 1.0f, f * alpha});
            if (bend) layers.push_back({OverlayKind::Rect, dot, d * 0.5f, {1.0f, 1.0f, 1.0f, f}});
        }
    }

    // 帽：沿排列方向的位置 cap_.x；速度把它拉长（体积不变）。
    const lg::Point home = BoxCenter(0);
    const float along = cap_.x;
    const lg::Point center = horizontal_ ? lg::Point{absolute_.x + along, home.y}
                                            : lg::Point{home.x, absolute_.y + along};
    const float st = std::min(kStretchMax, std::fabs(cap_.v) * kStretchPerSpeed);
    const float d = box * kCap;
    const float lng = d * (1.0f + st), shr = d / std::sqrt(1.0f + st);
    cap::Spec s;
    s.center = center;
    s.w = horizontal_ ? lng : shr;
    s.h = horizontal_ ? shr : lng;
    s.press = press_.x;
    s.alpha = alpha * (items_.size() == 1 ? kit::Saturate(items_[0].fill.x) : 1.f);
    s.dark = dark;
    s.surface = Surface(theme);
    s.material = ResolveMaterial();
    s.overlays = layers.data();
    s.overlay_count = static_cast<int>(layers.size());
    GlassLight light;
    {
        GlassPaint tmp;
        const lg::Rect gr{center.x - s.w * 0.5f, center.y - s.h * 0.5f, s.w, s.h};
        FillLight(tmp, gr, dark);
        light = tmp.light;
    }
    s.light = &light;
    cap::Paint(painter, *this, s);

    PaintLabels(painter, theme, false);
    if (FocusVisible() && selected_ >= 0) {
        const lg::Point c = BoxCenter(selected_);
        DrawFocusRing(painter, {c.x - box * 0.5f, c.y - box * 0.5f, box, box}, box * 0.5f, 2.0f);
    }
}

lg::CursorShape RadioGroup::CursorAt(lg::Point local) const {
    return RowAt(local) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void RadioGroup::OnMouseDown(lg::Point local, uint32_t) {
    if (!CanInteract()) return;
    down_ = RowAt(local);
    if (down_ < 0) return;
    pointer_ = local;
    const float box = Box();
    // 按住的是帽所在的那一项才膨胀；别的项只记下，松开时帽滑过去。
    if (down_ == selected_) {
        const lg::Point c = BoxCenter(down_);
        BeginPress(local, {c.x - box * 0.6f, c.y - box * 0.6f, box * 1.2f, box * 1.2f}, false);
    }
    Animate();
}

void RadioGroup::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    if (was >= 0 && RowAt(local) == was) Pick(was, true);
}

void RadioGroup::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    down_ = -1;
    if (pressed_) EndPress();
}

bool RadioGroup::OnKey(uint32_t vk) {
    if (!CanInteract() || items_.empty()) return false;
    const int n = static_cast<int>(items_.size());
    switch (vk) {
    case kVkUp:
    case kVkLeft:
        Pick((selected_ + n - 1) % n, true);
        return true;
    case kVkDown:
    case kVkRight:
        Pick((selected_ + 1) % n, true);
        return true;
    case kVkHome:
        Pick(0, true);
        return true;
    case kVkEnd:
        Pick(n - 1, true);
        return true;
    case kVkSpace:
        Pick(selected_, true);
        return true;
    default:
        return false;
    }
}

bool RadioGroup::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    if (items_.empty()) return moving;
    const bool still = MotionScale() <= 0.0f;
    const lg::Point c = BoxCenter(selected_);
    const float target = horizontal_ ? c.x - absolute_.x : c.y - absolute_.y;
    if (!cap_placed_) {
        // 还没布局 / 画过：位置留给 Draw 落定（这时的行矩形可能还是 0）。
    } else if (still) {
        cap_.Snap(target);
    } else {
        moving = cap_.Step(target, kSlide, dt) || moving;
    }
    // 新的一项等帽走过一半才涌上蓝色；旧的随帽离开褪掉。
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        Entry& e = items_[static_cast<size_t>(i)];
        float t = 0.0f;
        if (i == selected_ && single_checked_) {
            const lg::Point bc = BoxCenter(i);
            const float at = horizontal_ ? bc.x - absolute_.x : bc.y - absolute_.y;
            const float dist = std::fabs(cap_.x - at);
            t = dist < Box() * 1.5f || still ? 1.0f : 0.0f;
        }
        if (still) e.fill.Snap(t);
        else moving = e.fill.Step(t, kFill, dt) || moving;
    }
    return moving;
}

}  // namespace lg
