// breadcrumb.cpp —— 玻璃面包屑：静止只是一行字；指针 / 键盘焦点在链接上时，一枚清透玻璃胶囊长出来、在链接间滑动。
#include "lg/Breadcrumb.h"
#include "lg/Type.h"
#include "cap_glass.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkReturn = 0x0D, kVkSpace = 0x20, kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkRight = 0x27;
constexpr float kFont = type::kBody;
constexpr float kPadX = 10.0f;       // 字到胶囊边
constexpr float kPillH = 30.0f;
constexpr float kSep = 14.0f;        // 两个胶囊之间（中间画 ›）
constexpr float kIcon = 16.0f, kIconGap = 6.0f;
constexpr float kMargin = 6.0f;      // 胶囊膨胀 / 拉长的余量
constexpr kit::SpringParam kMove{16.0f, 0.78f};
constexpr kit::SpringParam kWidth{18.0f, 0.86f};
constexpr kit::SpringParam kGrowIn{15.0f, 0.75f};
constexpr kit::SpringParam kGrowOut{20.0f, 1.0f};
constexpr float kStretchPerSpeed = 0.0012f;
constexpr float kStretchMax = 0.45f;

}  // namespace

Breadcrumb& Breadcrumb::Item(std::wstring_view label, std::function<void()> fn) {
    items_.push_back({std::wstring(label), std::move(fn)});
    Rebuild();
    RelayoutParent();
    return *this;
}

Breadcrumb& Breadcrumb::Icon(lg::Icon icon) {
    icon_ = icon;
    Rebuild();
    RelayoutParent();
    return *this;
}

Breadcrumb& Breadcrumb::MaxItems(int n) {
    max_items_ = n <= 0 ? 0 : std::max(3, n);
    Rebuild();
    RelayoutParent();
    return *this;
}

Breadcrumb& Breadcrumb::Expand(bool expanded) {
    if (expanded == expanded_) return *this;
    expanded_ = expanded;
    hot_ = down_ = -1;
    Rebuild();
    RelayoutParent();
    return *this;
}

void Breadcrumb::Rebuild() {
    const int n = static_cast<int>(items_.size());
    std::vector<int> show;
    if (max_items_ > 0 && n > max_items_ && !expanded_) {
        show.push_back(0);
        show.push_back(-1);
        for (int i = n - (max_items_ - 2); i < n; ++i) show.push_back(i);
    } else {
        for (int i = 0; i < n; ++i) show.push_back(i);
    }
    pieces_.resize(show.size());
    float x = kMargin;
    const float top = kMargin;
    for (size_t k = 0; k < show.size(); ++k) {
        Piece& p = pieces_[k];
        p.item = show[k];
        const bool last = p.item == n - 1;
        p.link = !last;
        p.run.Set(p.item < 0 ? std::wstring_view(L"\u2026") : std::wstring_view(items_[static_cast<size_t>(p.item)].label),
                  kFont, last ? 500 : 400);
        const float lead = (k == 0 && icon_ != lg::Icon::None) ? kIcon + (p.run.Empty() ? 0.0f : kIconGap) : 0.0f;
        const lg::Size ts = p.run.Size();
        p.pill = {x, top, kPadX * 2.0f + lead + ts.w, kPillH};
        p.text = {x + kPadX + lead, top + (kPillH - ts.h) * 0.5f, ts.w, ts.h};
        x = p.pill.Right() + kSep;
    }
    if (hot_ >= static_cast<int>(pieces_.size())) hot_ = -1;
    if (focus_ >= static_cast<int>(pieces_.size())) focus_ = -1;
    laid_ = false;
}

lg::Size Breadcrumb::Measure(lg::Size, const lg::Theme&) {
    Rebuild();
    if (pieces_.empty()) return {0.0f, kPillH + kMargin * 2.0f};
    return {pieces_.back().pill.Right() + kMargin, kPillH + kMargin * 2.0f};
}

int Breadcrumb::PieceAt(lg::Point local) const {
    for (int i = 0; i < static_cast<int>(pieces_.size()); ++i) {
        const lg::Rect& r = pieces_[static_cast<size_t>(i)].pill;
        if (local.x >= r.x && local.x <= r.Right() && local.y >= r.y - 2.0f && local.y <= r.Bottom() + 2.0f) return i;
    }
    return -1;
}

void Breadcrumb::Target(int piece, bool from_pointer) {
    // 胶囊不在场时：从指针处（键盘：从那一项中心）长出来，先是一颗水珠。
    if (piece >= 0 && grow_.x < 0.05f) {
        const lg::Rect& r = pieces_[static_cast<size_t>(piece)].pill;
        lx_.Snap(from_pointer ? std::clamp(pointer_.x, r.x, r.Right()) : r.x + r.w * 0.5f);
        lw_.Snap(kPillH);
        grow_.Snap(0.0f);
    }
    Animate();
    Invalidate();
}

void Breadcrumb::Activate(int piece) {
    if (piece < 0 || piece >= static_cast<int>(pieces_.size())) return;
    const Piece& p = pieces_[static_cast<size_t>(piece)];
    if (!p.link) return;
    if (p.item < 0) {
        Expand(true);
        return;
    }
    if (const auto& fn = items_[static_cast<size_t>(p.item)].fn) fn();
}

lg::Color Breadcrumb::InkOf(const Piece& p, const lg::Theme& theme) const {
    const bool dark = IsDarkTheme(theme);
    const lg::Color fg = dark ? lg::Color{1, 1, 1, 1} : neutral::k900;
    const lg::Color muted = dark ? neutral::k400 : neutral::k500;
    const int i = static_cast<int>(&p - pieces_.data());
    const bool lit = !p.link || i == hot_ || (i == focus_ && FocusVisible());
    lg::Color c = lit ? fg : muted;
    if (!Enabled()) c.a *= 0.4f;
    return c;
}

void Breadcrumb::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const lg::Color back = Surface(theme);
    for (size_t k = 0; k < pieces_.size(); ++k) {
        Piece& p = pieces_[k];
        const lg::Color ink = InkOf(p, theme);
        const lg::Point at{absolute_.x + p.text.x, absolute_.y + p.text.y};
        if (prepare) {
            p.run.Prepare(painter, at, ink, back);
            continue;
        }
        if (k == 0 && icon_ != lg::Icon::None) {
            const float iy = absolute_.y + p.pill.y + (kPillH - kIcon) * 0.5f;
            DrawIcon(painter, icon_, {absolute_.x + p.pill.x + kPadX, iy, kIcon, kIcon}, ink);
        }
        p.run.Draw(painter, at, ink, back);
        if (k + 1 < pieces_.size()) {
            // ›：两个胶囊之间的正中。
            const float cx = absolute_.x + p.pill.Right() + kSep * 0.5f;
            const float cy = absolute_.y + p.pill.y + kPillH * 0.5f;
            const lg::Point pts[3] = {{cx - 2.0f, cy - 4.5f}, {cx + 2.0f, cy}, {cx - 2.0f, cy + 4.5f}};
            lg::Color sep = dark ? neutral::k500 : neutral::k400;
            if (!Enabled()) sep.a *= 0.4f;
            StrokeRoundPolyline(painter, pts, 3, sep, 1.5f);
        }
    }
}

void Breadcrumb::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintText(painter, theme, true); }

void Breadcrumb::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (pieces_.empty()) return;
    laid_ = true;
    PaintText(painter, theme, false);
    const float g = std::clamp(grow_.x, 0.0f, 1.0f);
    if (g <= 0.01f) return;

    // 胶囊：水珠（宽 = 高）→ 横向展开到字宽；滑动时按速度拉长、竖向收窄。
    const bool dark = IsDarkTheme(theme);
    const float st = std::min(kStretchMax, std::fabs(lx_.v) * kStretchPerSpeed);
    const float k = 0.55f + 0.45f * g;
    const float h = kPillH * k / std::sqrt(1.0f + st);
    const float w = std::max(h, lw_.x * k * (1.0f + st));
    const lg::Point c{absolute_.x + lx_.x, absolute_.y + kMargin + kPillH * 0.5f};

    std::vector<GlassOverlay> layers;
    layers.reserve(6);
    for (const Piece& p : pieces_) {
        if (layers.size() >= 6) break;
        const float l = absolute_.x + p.pill.x, r = absolute_.x + p.pill.Right();
        if (r < c.x - w * 0.8f || l > c.x + w * 0.8f) continue;
        GlassOverlay t;
        t.kind = OverlayKind::Text;
        t.rect = {absolute_.x + p.text.x - 2.0f, absolute_.y + p.pill.y, p.text.w + 4.0f, kPillH};
        t.color = InkOf(p, theme);
        t.text = p.run.Text();
        t.font_size = kFont;
        t.font_weight = p.link ? 400 : 500;
        layers.push_back(t);
    }
    cap::Spec s;
    s.center = c;
    s.w = w;
    s.h = h;
    s.press = press_.x;
    s.alpha = (Enabled() ? 1.0f : 0.4f) * g;
    s.dark = dark;
    s.surface = Surface(theme);
    s.material = ResolveMaterial();
    s.overlays = layers.data();
    s.overlay_count = static_cast<int>(layers.size());
    GlassPaint tmp;
    FillLight(tmp, {c.x - w * 0.5f, c.y - h * 0.5f, w, h}, dark);
    s.light = &tmp.light;
    cap::Paint(painter, *this, s);
    if (FocusVisible() && focus_ >= 0 && focus_ < static_cast<int>(pieces_.size())) {
        const lg::Rect& r = pieces_[static_cast<size_t>(focus_)].pill;
        DrawFocusRing(painter, {absolute_.x + r.x, absolute_.y + r.y, r.w, r.h}, r.h * 0.5f, 2.0f);
    }
}

lg::CursorShape Breadcrumb::CursorAt(lg::Point local) const {
    const int i = PieceAt(local);
    return i >= 0 && pieces_[static_cast<size_t>(i)].link && Enabled() ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void Breadcrumb::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    int h = Enabled() ? PieceAt(local) : -1;
    if (h >= 0 && !pieces_[static_cast<size_t>(h)].link) h = -1;
    if (h != hot_) {
        hot_ = h;
        if (h >= 0) Target(h, true);
        Animate();
        Invalidate();
    }
}

void Breadcrumb::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = -1;
    down_ = -1;
    if (pressed_) EndPress();
    Animate();
    Invalidate();
}

void Breadcrumb::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_ = PieceAt(local);
    if (down_ < 0 || !pieces_[static_cast<size_t>(down_)].link) {
        down_ = -1;
        return;
    }
    if (hot_ != down_) {
        hot_ = down_;
        Target(down_, true);
    }
    const lg::Rect& r = pieces_[static_cast<size_t>(down_)].pill;
    BeginPress(local, {absolute_.x + r.x, absolute_.y + r.y, r.w, r.h}, false);
}

void Breadcrumb::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    if (was >= 0 && PieceAt(local) == was) Activate(was);
}

void Breadcrumb::OnFocusChanged(bool focused) {
    GlassOf::OnFocusChanged(focused);
    if (focused) {
        if (focus_ < 0) {
            for (int i = static_cast<int>(pieces_.size()) - 1; i >= 0; --i) {
                if (pieces_[static_cast<size_t>(i)].link) {
                    focus_ = i;
                    break;
                }
            }
        }
        if (focus_ >= 0 && FocusVisible()) Target(focus_, false);
    } else {
        focus_ = -1;
    }
    Animate();
    Invalidate();
}

bool Breadcrumb::OnKey(uint32_t vk) {
    if (!Enabled() || pieces_.empty()) return false;
    const int n = static_cast<int>(pieces_.size());
    auto step = [&](int from, int dir) {
        for (int i = from + dir; i >= 0 && i < n; i += dir) {
            if (pieces_[static_cast<size_t>(i)].link) return i;
        }
        return from;
    };
    int next = focus_;
    switch (vk) {
    case kVkLeft: next = step(focus_ < 0 ? n : focus_, -1); break;
    case kVkRight: next = step(focus_ < 0 ? -1 : focus_, 1); break;
    case kVkHome: next = step(-1, 1); break;
    case kVkEnd: next = step(n, -1); break;
    case kVkReturn:
    case kVkSpace:
        if (focus_ >= 0) {
            const lg::Rect& r = pieces_[static_cast<size_t>(focus_)].pill;
            Flash({0.0f, 0.0f}, {absolute_.x + r.x, absolute_.y + r.y, r.w, r.h}, false);
            Activate(focus_);
        }
        return true;
    default: return false;
    }
    if (next != focus_ && next >= 0) {
        focus_ = next;
        Target(focus_, false);
    }
    return true;
}

bool Breadcrumb::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    int active = hot_;
    if (active < 0 && FocusVisible() && focus_ >= 0) active = focus_;
    const bool still = MotionScale() <= 0.0f;
    if (active >= 0 && active < static_cast<int>(pieces_.size())) {
        const lg::Rect& r = pieces_[static_cast<size_t>(active)].pill;
        const float tx = r.x + r.w * 0.5f, tw = r.w;
        if (still) {
            lx_.Snap(tx);
            lw_.Snap(tw);
            grow_.Snap(1.0f);
        } else {
            moving = lx_.Step(tx, kMove, dt) || moving;
            moving = lw_.Step(tw, kWidth, dt) || moving;
            moving = grow_.Step(1.0f, kGrowIn, dt) || moving;
        }
    } else if (still) {
        grow_.Snap(0.0f);
    } else {
        moving = grow_.Step(0.0f, kGrowOut, dt) || moving;
        if (grow_.x < 0.0f) grow_.Snap(0.0f);
    }
    return moving;
}

}  // namespace lg
