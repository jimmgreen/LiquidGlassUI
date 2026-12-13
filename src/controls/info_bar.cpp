// info_bar.cpp —— 信息条：磨砂面板 + 类型色实色玻璃珠 + 清透操作钮 + 安静的关闭液滴；开关时高度与透明度走同一根弹簧。
#include "lg/InfoBar.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "cap_glass.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnter = 0x0D, kVkEscape = 0x1B;
constexpr float kRadius = 18.0f;
constexpr float kPad = 12.0f;
constexpr float kBead = 28.0f;
constexpr float kAction = 30.0f;
constexpr float kClose = 28.0f;
constexpr kit::SpringParam kOpen{14.0f, 0.82f};
constexpr kit::SpringParam kShut{18.0f, 1.0f};
constexpr kit::SpringParam kBeadIn{15.0f, 0.55f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color SeverityColor(InfoSeverity s) noexcept {
    switch (s) {
    case InfoSeverity::Success: return lg::Color::Hex(0x17C964);
    case InfoSeverity::Warning: return lg::Color::Hex(0xF5A524);
    case InfoSeverity::Error: return lg::Color::Hex(0xF31260);
    default: return tokens::kAccent;
    }
}
}  // namespace

InfoBar::InfoBar(std::wstring_view title, std::wstring_view message, InfoSeverity severity)
    : title_(title), message_(message), severity_(severity) {}

InfoBar& InfoBar::Title(std::wstring_view title) {
    title_ = std::wstring(title);
    Invalidate();
    return *this;
}
InfoBar& InfoBar::Message(std::wstring_view message) {
    message_ = std::wstring(message);
    Invalidate();
    return *this;
}
InfoBar& InfoBar::Severity(InfoSeverity severity) {
    if (severity_ != severity && MotionScale() > 0.0f) bead_.Snap(0.55f);   // 换类型：珠子重新凝一次
    severity_ = severity;
    Animate();
    Invalidate();
    return *this;
}
InfoBar& InfoBar::Action(std::wstring_view text, std::function<void()> fn) {
    action_ = std::wstring(text);
    action_fn_ = std::move(fn);
    Invalidate();
    return *this;
}
InfoBar& InfoBar::Closable(bool closable) {
    closable_ = closable;
    Invalidate();
    return *this;
}
InfoBar& InfoBar::Compact(bool compact) {
    compact_ = compact;
    RelayoutParent();
    return *this;
}
InfoBar& InfoBar::Open(bool open) {
    if (open_ == open) return *this;
    open_ = open;
    if (open && MotionScale() > 0.0f) bead_.Snap(0.55f);
    if (MotionScale() <= 0.0f) show_.Snap(open ? 1.0f : 0.0f);
    hot_ = down_ = 0;
    Animate();
    RelayoutParent();
    NotifyAutomation(rt::AutomationChange::Structure);
    return *this;
}

std::wstring InfoBar::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return message_.empty() ? title_ : title_ + L": " + message_;
}

float InfoBar::Shown() const noexcept { return std::clamp(show_.x, 0.0f, 1.0f); }

lg::Size InfoBar::Measure(lg::Size available, const lg::Theme&) {
    const float w = rt::Bounded(available.w) && available.w > 0.0f ? available.w : 560.0f;
    return {w, std::round(FullHeight() * Shown() * 2.0f) * 0.5f};
}

lg::Rect InfoBar::Body() const { return absolute_; }

lg::Rect InfoBar::CloseRect() const {
    if (!closable_) return {};
    const lg::Rect b = Body();
    return {b.Right() - kPad + 2.0f - kClose, b.y + b.h * 0.5f - kClose * 0.5f, kClose, kClose};
}

lg::Rect InfoBar::ActionRect() const {
    if (action_.empty()) return {};
    const lg::Rect b = Body();
    const float w = std::ceil(action_run_.Size().w) + 24.0f;
    const float right = closable_ ? CloseRect().x - 6.0f : b.Right() - kPad;
    return {right - w, b.y + b.h * 0.5f - kAction * 0.5f, w, kAction};
}

int InfoBar::PartAt(lg::Point local) const {
    const lg::Point p{local.x + absolute_.x, local.y + absolute_.y};
    auto in = [&](const lg::Rect& r) { return r.w > 0.0f && p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom(); };
    if (in(ActionRect())) return 1;
    if (in(CloseRect())) return 2;
    return 0;
}

lg::CursorShape InfoBar::CursorAt(lg::Point local) const {
    return PartAt(local) != 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void InfoBar::Close(bool notify) {
    if (!open_) return;
    Open(false);
    if (notify && close_fn_) close_fn_();
}

void InfoBar::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const float s = Shown();
    if (s < 0.01f) return;
    const bool dark = IsDarkTheme(theme);
    const float alpha = (Enabled() ? 1.0f : 0.4f) * kit::Smooth(0.45f, 1.0f, s);
    const lg::Color ink = GlassInk(theme);
    const lg::Color back = dark ? lg::Color{0.12f, 0.12f, 0.14f, 1.0f} : lg::Color{0.97f, 0.97f, 0.98f, 1.0f};
    const lg::Rect b = Body();
    const float cy = b.y + b.h * 0.5f;
    action_run_.Set(action_, 13.0f, type::kSemibold);
    const lg::Rect act = ActionRect(), cls = CloseRect();
    const float x0 = b.x + kPad + kBead + 12.0f;
    const float x1 = (act.w > 0.0f ? act.x : (cls.w > 0.0f ? cls.x : b.Right() - kPad)) - 12.0f;
    title_run_.Set(title_, type::kBody, type::kSemibold);
    // 说明放不下：截到操作钮前，末尾“…”，整段放进 ToolTip。
    const float room = std::max(0.0f, x1 - x0 - (title_.empty() ? 0.0f : title_run_.Size().w + 8.0f));
    message_run_.Set(message_, type::kBody, type::kRegular);
    if (!message_.empty() && message_run_.Size().w > room) {
        size_t lo = 0, hi = message_.size();
        while (lo < hi) {
            const size_t mid = (lo + hi + 1) / 2;
            message_run_.Set(message_.substr(0, mid) + L"\u2026", type::kBody, type::kRegular);
            if (message_run_.Size().w <= room) lo = mid;
            else hi = mid - 1;
        }
        message_run_.Set(lo > 0 ? message_.substr(0, lo) + L"\u2026" : std::wstring(), type::kBody, type::kRegular);
        if (prepare && ToolTip() != message_) ToolTip(message_);
    } else if (prepare && !ToolTip().empty()) {
        ToolTip(L"");
    }
    float x = x0;
    if (!title_.empty()) {
        const lg::Point at{x, cy - title_run_.Size().h * 0.5f};
        if (prepare) title_run_.Prepare(painter, at, Fade(ink, alpha), back);
        else title_run_.Draw(painter, at, Fade(ink, alpha), back);
        x += title_run_.Size().w + 8.0f;
    }
    if (!message_run_.Empty()) {
        const lg::Point at{x, cy - message_run_.Size().h * 0.5f};
        if (prepare) message_run_.Prepare(painter, at, Fade(ink, alpha * 0.7f), back);
        else message_run_.Draw(painter, at, Fade(ink, alpha * 0.7f), back);
    }
    if (act.w > 0.0f) {
        const lg::Point at = action_run_.CenterIn(act);
        if (prepare) action_run_.Prepare(painter, at, Fade(ink, alpha), back);
        else action_run_.Draw(painter, at, Fade(ink, alpha), back);
    }
}

void InfoBar::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintText(painter, theme, true); }

void InfoBar::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const float s = Shown();
    if (s < 0.01f || absolute_.h < 1.0f) return;
    const bool dark = IsDarkTheme(theme);
    const float alpha = (Enabled() ? 1.0f : 0.4f);
    const float content = kit::Smooth(0.45f, 1.0f, s);
    const lg::Color tone = SeverityColor(severity_);
    const lg::Rect b = Body();
    const float cy = b.y + b.h * 0.5f;

    // 面板：磨砂玻璃；左缘一抹类型色的淡光（30% 处渐隐为 0）。
    pane::Paint(painter, *this, b, std::min(kRadius, b.h * 0.5f), alpha * kit::Smooth(0.0f, 0.5f, s), dark, Surface(theme),
                ResolveMaterial(), FullHeight());
    const lg::Color wash[4] = {Fade(tone, (dark ? 0.2f : 0.13f) * alpha * content), Fade(tone, 0.0f), Fade(tone, 0.0f),
                               Fade(tone, 0.0f)};
    FillGradient(painter, b, std::min(kRadius, b.h * 0.5f), wash, 4, false);

    // 类型珠：实色玻璃，凝出时回弹。
    {
        const float k = std::max(0.0f, bead_.x) * content;
        if (k > 0.02f) {
            const float r = kBead * 0.5f * k;
            const lg::Rect bead = CenterRect(b.x + kPad + kBead * 0.5f, cy, r, r);
            painter.FillRoundedRect(bead, r, Fade(tone, alpha * content));
            GlassPaint g;
            g.shape = {bead, r};
            g.material = ResolveMaterial();
            g.material.tinted = true;
            g.material.color = tone;
            g.rest_height = kBead;
            g.dark = dark;
            g.surface = Surface(theme);
            g.alpha = alpha * content;
            PaintGlass(painter, *this, g);
            // 白色图标（24 视口）。
            const float u = kBead * k / 24.0f, sw = 2.2f * u;
            auto P = [&](float x, float y) { return lg::Point{bead.x + x * u, bead.y + y * u}; };
            const lg::Color white = Fade({1, 1, 1, 1}, alpha * content);
            auto dot = [&](float x, float y) {
                const lg::Point c = P(x, y);
                painter.FillRoundedRect({c.x - sw * 0.55f, c.y - sw * 0.55f, sw * 1.1f, sw * 1.1f}, sw * 0.55f, white);
            };
            switch (severity_) {
            case InfoSeverity::Success: {
                const lg::Point pts[3] = {P(7.5f, 12.5f), P(10.5f, 15.5f), P(16.5f, 9.0f)};
                StrokeRoundPolyline(painter, pts, 3, white, sw);
                break;
            }
            case InfoSeverity::Warning: {
                const lg::Point pts[2] = {P(12, 7.0f), P(12, 13.0f)};
                StrokeRoundPolyline(painter, pts, 2, white, sw);
                dot(12, 16.8f);
                break;
            }
            case InfoSeverity::Error: {
                const lg::Point a[2] = {P(8.5f, 8.5f), P(15.5f, 15.5f)};
                const lg::Point c[2] = {P(15.5f, 8.5f), P(8.5f, 15.5f)};
                StrokeRoundPolyline(painter, a, 2, white, sw);
                StrokeRoundPolyline(painter, c, 2, white, sw);
                break;
            }
            default: {
                const lg::Point pts[2] = {P(12, 11.0f), P(12, 17.0f)};
                StrokeRoundPolyline(painter, pts, 2, white, sw);
                dot(12, 7.4f);
                break;
            }
            }
        }
    }

    // 操作钮：清透玻璃药丸（悬停膨胀、按下进光）。
    action_run_.Set(action_, 13.0f, type::kSemibold);
    const lg::Rect act = ActionRect();
    if (act.w > 0.0f) {
        const float hv = std::max(0.0f, act_hover_.x), pr = std::clamp(act_press_.x, 0.0f, 1.2f);
        const lg::Rect r = ScaleRect(act, 1.0f + 0.04f * hv + 0.05f * pr, 1.0f + 0.06f * hv + 0.05f * pr);
        GlassPaint g;
        g.shape = {r, r.h * 0.5f};
        g.material = ResolveMaterial();
        g.material.tinted = false;
        g.rest_height = kAction;
        g.press = pr;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = alpha * content;
        if (down_ == 1 || hot_ == 1) FillLight(g, r, dark);
        if (!PaintGlass(painter, *this, g)) {
            painter.FillRoundedRect(r, r.h * 0.5f, dark ? lg::Color{1, 1, 1, 0.1f} : lg::Color{0, 0, 0, 0.06f});
        }
    }

    // 关闭：安静的 ×，指针靠近时一滴清透玻璃凝出。
    const lg::Rect cls = CloseRect();
    if (cls.w > 0.0f) {
        const float hv = std::clamp(close_hover_.x, 0.0f, 1.2f), pr = std::clamp(close_press_.x, 0.0f, 1.2f);
        if (hv > 0.01f) {
            cap::Spec spec;
            spec.center = {cls.x + cls.w * 0.5f, cls.y + cls.h * 0.5f};
            spec.w = spec.h = kClose * (0.72f + 0.28f * hv);
            spec.press = pr;
            spec.swell = 1.12f;
            spec.alpha = alpha * content * std::min(1.0f, hv);
            spec.dark = dark;
            spec.surface = Surface(theme);
            spec.material = ResolveMaterial();
            cap::Paint(painter, *this, spec);
        }
        const float is = 14.0f;
        DrawIcon(painter, lg::Icon::KitClose,
                 {cls.x + (cls.w - is) * 0.5f, cls.y + (cls.h - is) * 0.5f, is, is},
                 Fade(GlassInk(theme), alpha * content * (0.55f + 0.45f * std::min(1.0f, hv))));
    }

    PaintText(painter, theme, false);
    if (FocusVisible()) {
        const lg::Rect f = act.w > 0.0f ? act : cls;
        if (f.w > 0.0f) DrawFocusRing(painter, f, f.h * 0.5f, 2.0f);
    }
}

void InfoBar::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || !open_) return;
    pointer_ = local;
    down_ = PartAt(local);
    if (down_ == 1) BeginPress(local, ActionRect(), true);
    else if (down_ == 2) BeginPress(local, CloseRect(), false);
    Animate();
}

void InfoBar::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = 0;
    if (pressed_) EndPress();
    Animate();
    if (was == 0 || PartAt(local) != was) return;
    if (was == 1) {
        if (action_fn_) action_fn_();
    } else {
        Close(true);
    }
}

void InfoBar::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = open_ ? PartAt(local) : 0;
    if (h != hot_) {
        hot_ = h;
        Animate();
        Invalidate();
    }
}

void InfoBar::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = down_ = 0;
    if (pressed_) EndPress();
    Animate();
}

bool InfoBar::OnKey(uint32_t vk) {
    if (!Enabled() || !open_) return false;
    if (vk == kVkEnter && !action_.empty()) {
        if (action_fn_) action_fn_();
        return true;
    }
    if (vk == kVkEscape && closable_) {
        Close(true);
        return true;
    }
    return false;
}

bool InfoBar::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float open = open_ ? 1.0f : 0.0f;
    const float ah = hot_ == 1 ? 1.0f : 0.0f, ap = pressed_ && down_ == 1 ? 1.0f : 0.0f;
    const float ch = hot_ == 2 || (pressed_ && down_ == 2) ? 1.0f : 0.0f, cp = pressed_ && down_ == 2 ? 1.0f : 0.0f;
    if (MotionScale() <= 0.0f) {
        show_.Snap(open);
        bead_.Snap(1.0f);
        act_hover_.Snap(ah);
        act_press_.Snap(ap);
        close_hover_.Snap(ch);
        close_press_.Snap(cp);
    } else {
        moving = show_.Step(open, open_ ? kOpen : kShut, dt) || moving;
        if (Shown() > 0.35f || !open_) moving = bead_.Step(1.0f, kBeadIn, dt) || moving;   // 面板先开，珠子后凝
        else moving = true;
        moving = act_hover_.Step(ah, kit::kHoverX, dt) || moving;
        moving = act_press_.Step(ap, kit::kPress, dt) || moving;
        moving = close_hover_.Step(ch, {15.0f, 0.62f}, dt) || moving;
        moving = close_press_.Step(cp, kit::kPress, dt) || moving;
    }
    const float h = std::round(FullHeight() * Shown() * 2.0f) * 0.5f;
    if (h != last_h_) {
        last_h_ = h;
        RelayoutParent();
    }
    return moving;
}

}  // namespace lg
