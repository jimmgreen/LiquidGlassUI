// status_bar.cpp —— lg::StatusBar：面玻璃胶囊 + 刻痕分隔 + 可点项下滑动的清透玻璃珠 + 液线进度。
#include "lg/StatusBar.h"
#include "lg/Type.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

constexpr float kHeight = 32.0f;        // 胶囊高
constexpr float kMargin = 3.0f;         // 胶囊外留白（投影）
constexpr float kPadX = 18.0f;          // 胶囊两端内边距（玻璃珠离端头 ≥ 10 DIP）
constexpr float kGap = 10.0f;           // 项与分隔之间
constexpr float kIcon = 14.0f, kIconGap = 6.0f;
constexpr float kText = type::kCaption;
constexpr float kBeadPadX = 8.0f;       // 玻璃珠比内容宽出
constexpr float kBeadH = 24.0f;
constexpr kit::SpringParam kBeadSlide{18.0f, 0.55f};
constexpr kit::SpringParam kProg{12.0f, 0.9f};
constexpr kit::SpringParam kMsg{15.0f, 0.62f};

}  // namespace

int StatusBar::Add(std::wstring_view text, Side side, lg::Icon icon, std::function<void()> fn) {
    Item it;
    it.text = std::wstring(text);
    it.side = side;
    it.icon = icon;
    it.fn = std::move(fn);
    items_.push_back(std::move(it));
    RelayoutParent();
    Invalidate();
    return static_cast<int>(items_.size()) - 1;
}

StatusBar& StatusBar::Text(int index, std::wstring_view text) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return *this;
    Item& it = items_[static_cast<size_t>(index)];
    if (it.text == text) return *this;
    it.text = std::wstring(text);
    it.laid = false;
    Invalidate();
    return *this;
}

StatusBar& StatusBar::Icon(int index, lg::Icon icon) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return *this;
    items_[static_cast<size_t>(index)].icon = icon;
    Invalidate();
    return *this;
}

StatusBar& StatusBar::Progress(float value) {
    const bool was = progress_ >= 0.0f;
    progress_ = value < 0.0f ? -1.0f : std::min(1.0f, value);
    if (!was && progress_ >= 0.0f) prog_.Snap(0.0f);
    if (MotionScale() <= 0.0f || !WindowOf()) {
        if (progress_ >= 0.0f) prog_.Snap(progress_);
        prog_a_.Snap(progress_ >= 0.0f ? 1.0f : 0.0f);
    }
    Animate();
    Invalidate();
    return *this;
}

StatusBar& StatusBar::ProgressColor(lg::Color color) {
    prog_color_ = color;
    Invalidate();
    return *this;
}

StatusBar& StatusBar::Message(std::wstring_view text, float seconds, lg::Icon icon) {
    msg_ = std::wstring(text);
    msg_icon_ = icon;
    msg_run_.Set(msg_, kText, 500);
    msg_left_ = std::max(0.1f, seconds);
    if (MotionScale() <= 0.0f || !WindowOf()) msg_t_.Snap(1.0f);
    Animate();
    Invalidate();
    return *this;
}

std::wstring StatusBar::AutomationName() const {
    std::wstring s;
    for (const Item& it : items_) {
        if (!s.empty()) s += L" \u00B7 ";
        s += it.text;
    }
    return s;
}

lg::Size StatusBar::Measure(lg::Size available, const lg::Theme&) {
    return {available.w < 1e5f ? available.w : 640.0f, kHeight + kMargin * 2.0f};
}

lg::Rect StatusBar::Capsule() const {
    const lg::Rect a = AbsoluteBounds();
    return {a.x + kMargin, a.y + kMargin, std::max(0.0f, a.w - kMargin * 2.0f), kHeight};
}

void StatusBar::Lay() {
    const lg::Rect c = Capsule();
    const float cy = c.y + c.h * 0.5f;
    auto width = [&](Item& it) {
        if (!it.laid) {
            it.run.Set(it.text, kText, 500);
            it.laid = true;
        }
        return (it.icon != lg::Icon::None ? kIcon + (it.text.empty() ? 0.0f : kIconGap) : 0.0f) + (it.text.empty() ? 0.0f : std::ceil(it.run.Size().w));
    };
    float x = c.x + kPadX;
    for (Item& it : items_) {
        if (it.side != Side::Left) continue;
        const float w = width(it);
        it.box = {x, cy - kBeadH * 0.5f, w, kBeadH};
        x += w + kGap * 2.0f + 2.0f;
    }
    x = c.Right() - kPadX;
    for (auto i = items_.rbegin(); i != items_.rend(); ++i) {
        if (i->side != Side::Right) continue;
        const float w = width(*i);
        x -= w;
        i->box = {x, cy - kBeadH * 0.5f, w, kBeadH};
        x -= kGap * 2.0f + 2.0f;
    }
}

int StatusBar::HitItem(lg::Point local) const {
    const lg::Rect a = AbsoluteBounds();
    const lg::Point p{a.x + local.x, a.y + local.y};
    const bool msg = msg_t_.x > 0.5f;
    for (size_t i = 0; i < items_.size(); ++i) {
        const Item& it = items_[i];
        if (!it.fn || (msg && it.side == Side::Left)) continue;
        if (it.box.Inset(-kBeadPadX, -2.0f).Contains(p)) return static_cast<int>(i);
    }
    return -1;
}

lg::CursorShape StatusBar::CursorAt(lg::Point local) const {
    return HitItem(local) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void StatusBar::OnMouseDown(lg::Point local, uint32_t) {
    down_ = HitItem(local);
    if (down_ < 0) return;
    const lg::Rect bead = items_[static_cast<size_t>(down_)].box.Inset(-kBeadPadX, 0.0f);
    BeginPress(local, bead, true);
}

void StatusBar::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    if (was >= 0 && HitItem(local) == was && items_[static_cast<size_t>(was)].fn) items_[static_cast<size_t>(was)].fn();
}

void StatusBar::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    Animate();
}

bool StatusBar::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    // 玻璃珠：跟着指针下的可点项滑动。
    hot_ = hovered_ ? HitItem(pointer_) : -1;
    if (down_ >= 0) hot_ = down_;
    if (hot_ >= 0) {
        const lg::Rect b = items_[static_cast<size_t>(hot_)].box;
        const float cx = b.x + b.w * 0.5f, w = b.w + kBeadPadX * 2.0f;
        if (ba_.x < 0.02f || still) {
            bx_.Snap(cx);
            bw_.Snap(w);
        } else {
            moving = bx_.Step(cx, kBeadSlide, dt) || moving;
            moving = bw_.Step(w, kBeadSlide, dt) || moving;
        }
    }
    if (still) ba_.Snap(hot_ >= 0 ? 1.0f : 0.0f);
    else moving = ba_.Step(hot_ >= 0 ? 1.0f : 0.0f, kit::kPress, dt) || moving;
    // 进度
    const float pa = progress_ >= 0.0f ? 1.0f : 0.0f;
    if (still) {
        if (progress_ >= 0.0f) prog_.Snap(progress_);
        prog_a_.Snap(pa);
    } else {
        if (progress_ >= 0.0f) moving = prog_.Step(progress_, kProg, dt) || moving;
        moving = prog_a_.Step(pa, {14.0f, 1.0f}, dt) || moving;
    }
    // 消息
    if (msg_left_ > 0.0f) {
        msg_left_ -= dt;
        moving = true;
    }
    const float mt = msg_left_ > 0.0f ? 1.0f : 0.0f;
    if (still) msg_t_.Snap(mt);
    else moving = msg_t_.Step(mt, mt > 0.5f ? kMsg : kit::kPress, dt) || moving;
    return moving;
}

void StatusBar::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }
void StatusBar::Draw(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

void StatusBar::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    Lay();
    const lg::PageColors p = Page(theme);
    const bool dark = p.dark;
    const lg::Rect c = Capsule();
    const float radius = c.h * 0.5f;
    const lg::Color back = dark ? lg::Color{0.12f, 0.12f, 0.12f, 1.0f} : lg::Color{0.97f, 0.97f, 0.97f, 1.0f};
    lg::Color ink = p.foreground;
    ink.a *= dark ? 0.82f : 0.78f;
    lg::Color icon_ink = p.foreground;
    icon_ink.a *= dark ? 0.62f : 0.56f;
    const float mt = std::clamp(msg_t_.x, -0.1f, 1.1f);
    const float left_a = kit::Saturate(1.0f - mt * 1.4f);
    const float left_dy = 8.0f * kit::Saturate(mt);          // 左组下沉
    const float msg_a = kit::Saturate(mt * 1.2f);
    const float msg_dy = 10.0f * (1.0f - mt);                // 消息从下面浮上来
    auto fade = [](lg::Color k, float f) { return lg::Color{k.r, k.g, k.b, k.a * f}; };
    auto text_at = [&](const Item& it, float dy) {
        const float tx = it.box.x + (it.icon != lg::Icon::None ? kIcon + kIconGap : 0.0f);
        return lg::Point{std::round(tx), std::round(c.y + (c.h - it.run.Size().h) * 0.5f + dy)};
    };
    const lg::Point msg_at{std::round(c.x + kPadX + (msg_icon_ != lg::Icon::None ? kIcon + kIconGap : 0.0f)),
                           std::round(c.y + (c.h - msg_run_.Size().h) * 0.5f + msg_dy)};

    if (prepare) {
        if (prog_a_.x > 0.01f) painter.PrepareRoundedClip(c, radius);
        for (Item& it : items_) {
            const bool left = it.side == Side::Left;
            if (left && left_a <= 0.01f) continue;
            it.run.Prepare(painter, text_at(it, left ? left_dy : 0.0f), fade(ink, left ? left_a : 1.0f), back);
        }
        if (msg_a > 0.01f && !msg_.empty()) msg_run_.Prepare(painter, msg_at, fade(ink, msg_a), back);
        return;
    }

    // 面玻璃胶囊
    DrawBoxShadow(painter, c, radius, 3.0f, 12.0f, {0.0f, 0.0f, 0.0f, dark ? 0.34f : 0.10f});
    pane::Paint(painter, *this, c, radius, 1.0f, dark, p.stage, HostMaterial(*this), kHeight);

    // 玻璃珠（可点项下）
    const float ba = kit::Saturate(ba_.x);
    if (ba > 0.01f) {
        const float grow = kBeadH * kit::kHoverGrow;
        const float hw = bw_.x * 0.5f + grow * 0.5f * hover_x_.x;
        const float hh = (kBeadH * 0.5f + grow * 0.5f * hover_y_.x) * (0.85f + 0.15f * ba) * (1.0f + 0.06f * press_.x);
        const lg::Rect bead = CenterRect(bx_.x, c.y + c.h * 0.5f, hw * (0.9f + 0.1f * ba), hh);
        GlassPaint g;
        g.shape = {bead, bead.h * 0.5f};
        g.material = ResolveMaterial();
        if (dark) {
            // 宿主只采样近黑的页面底：暗页清透珠会消失，改 8% 白着色（与 List 空状态珠同一处理）。
            g.material.tinted = true;
            g.material.color = {1.0f, 1.0f, 1.0f, 0.08f};
        }
        g.rest_height = kBeadH;
        g.press = press_.x;
        g.dark = dark;
        g.surface = p.stage;
        g.alpha = ba;
        FillLight(g, bead, dark);
        if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(bead, bead.h * 0.5f, dark ? lg::Color{1, 1, 1, 0.1f * ba} : lg::Color{1, 1, 1, 0.6f * ba});
    }

    // 项与刻痕
    const lg::Color shade = dark ? lg::Color{0.0f, 0.0f, 0.0f, 0.5f} : lg::Color{0.0f, 0.0f, 0.0f, 0.12f};
    const lg::Color hi = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.09f} : lg::Color{1.0f, 1.0f, 1.0f, 0.9f};
    const Item* prev[2] = {nullptr, nullptr};
    for (Item& it : items_) {
        const bool left = it.side == Side::Left;
        const float a = left ? left_a : 1.0f;
        const float dy = left ? left_dy : 0.0f;
        const int side = left ? 0 : 1;
        if (prev[side] && a > 0.01f) {
            // 刻痕在两项正中（两组都按视觉从左到右排：prev 在左）
            const float x = std::round(prev[side]->box.Right() + kGap);
            const lg::Rect g1{x, c.y + 10.0f + dy, 1.0f, c.h - 20.0f};
            painter.FillRect(g1, fade(shade, a));
            painter.FillRect({x + 1.0f, g1.y, 1.0f, g1.h}, fade(hi, a));
        }
        prev[side] = &it;
        if (a <= 0.01f) continue;
        if (it.icon != lg::Icon::None) {
            DrawIcon(painter, it.icon, {it.box.x, std::round(c.y + (c.h - kIcon) * 0.5f + dy), kIcon, kIcon}, fade(icon_ink, a));
        }
        if (!it.text.empty()) it.run.Draw(painter, text_at(it, dy), fade(ink, a), back);
    }
    if (msg_a > 0.01f && !msg_.empty()) {
        painter.PushClip(c);
        if (msg_icon_ != lg::Icon::None) {
            DrawIcon(painter, msg_icon_, {c.x + kPadX, std::round(c.y + (c.h - kIcon) * 0.5f + msg_dy), kIcon, kIcon}, fade(prog_color_, msg_a));
        }
        msg_run_.Draw(painter, msg_at, fade(ink, msg_a), back);
        painter.PopClip();
    }

    // 液线进度：底边一条强调色细线，头上一颗发光小珠。
    const float pa = kit::Saturate(prog_a_.x);
    if (pa > 0.01f) {
        const float x0 = c.x + radius * 0.6f, x1 = c.Right() - radius * 0.6f;
        const float head = x0 + (x1 - x0) * std::clamp(prog_.x, 0.0f, 1.0f);
        const float y = c.Bottom() - 3.5f;
        painter.PushRoundedClip(c, radius);
        lg::Color track = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.08f * pa} : lg::Color{0.0f, 0.0f, 0.0f, 0.06f * pa};
        painter.FillRoundedRect({x0, y - 1.0f, x1 - x0, 2.0f}, 1.0f, track);
        if (head > x0 + 0.5f) {
            painter.FillRoundedRect({x0, y - 1.0f, head - x0, 2.0f}, 1.0f, fade(prog_color_, pa));
            painter.DrawGlow({head - 3.0f, y - 3.0f, 6.0f, 6.0f}, 3.0f, fade(prog_color_, 0.55f * pa));
            painter.FillRoundedRect({head - 2.5f, y - 2.5f, 5.0f, 5.0f}, 2.5f, fade({1.0f, 1.0f, 1.0f, 1.0f}, pa));
            painter.StrokeRoundedRect({head - 2.5f, y - 2.5f, 5.0f, 5.0f}, 2.5f, fade(prog_color_, pa), 1.0f);
        }
        painter.PopRoundedClip();
    }
}

}  // namespace lg
