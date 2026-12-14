// kbd.cpp —— 键帽：一排立起来的小玻璃键，Tap 时按先后顺序依次沉下去，再一起弹起。
#include "lg/Kbd.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>
#include <memory>

namespace lg {

namespace {
constexpr float kStep = 0.07f;      // 每键错开
constexpr float kGap = 4.0f;        // 键与分隔之间
constexpr float kSkirt = 2.5f;      // 裙边露出的高度（按到底时几乎被盖住）
constexpr float kDepth = 2.1f;      // 按下沉多少
constexpr kit::SpringParam kDown{34.0f, 0.75f};
constexpr kit::SpringParam kUp{16.0f, 0.50f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
std::wstring Trim(std::wstring_view s) {
    size_t a = 0, b = s.size();
    while (a < b && s[a] == L' ') ++a;
    while (b > a && s[b - 1] == L' ') --b;
    return std::wstring(s.substr(a, b - a));
}
std::wstring Glyph(const std::wstring& key) {
    if (key == L"Up") return L"\u2191";
    if (key == L"Down") return L"\u2193";
    if (key == L"Left") return L"\u2190";
    if (key == L"Right") return L"\u2192";
    return key;
}
// 圆角矩形下半圈的轮廓（左中 → 左下角 → 底边 → 右下角 → 右中），dy 整体下移。
int LowerOutline(const lg::Rect& r, float radius, float dy, lg::Point* out, bool reverse) {
    constexpr int kArc = 7;
    lg::Point pts[2 * kArc + 4];
    int n = 0;
    const float cy = r.y + r.h * 0.5f + dy, by = r.Bottom() - radius + dy;
    pts[n++] = {r.x, cy};
    for (int i = 0; i <= kArc; ++i) {
        const float a = 3.14159265f * (1.0f - 0.5f * i / kArc);   // 180° → 90°
        pts[n++] = {r.x + radius + radius * std::cos(a), by + radius * std::sin(a)};
    }
    for (int i = 0; i <= kArc; ++i) {
        const float a = 3.14159265f * (0.5f - 0.5f * i / kArc);   // 90° → 0°
        pts[n++] = {r.Right() - radius + radius * std::cos(a), by + radius * std::sin(a)};
    }
    pts[n++] = {r.Right(), cy};
    for (int i = 0; i < n; ++i) out[i] = pts[reverse ? n - 1 - i : i];
    return n;
}
}  // namespace

Kbd& Kbd::Keys(std::wstring_view chord) {
    chord_ = std::wstring(chord);
    caps_.clear();
    // 空格分隔步骤，“+”分隔同一步里的键；单独一个“+”键写成 “Ctrl++”
    size_t i = 0;
    int next_sep = 0;
    while (i < chord.size()) {
        while (i < chord.size() && chord[i] == L' ') ++i;
        if (i >= chord.size()) break;
        size_t end = chord.find(L' ', i);
        if (end == std::wstring_view::npos) end = chord.size();
        const std::wstring_view step = chord.substr(i, end - i);
        bool first = true;
        std::wstring cur;
        auto push = [&]() {
            const std::wstring key = Trim(cur);
            cur.clear();
            if (key.empty()) return;
            Cap c;
            c.text = Glyph(key);
            c.sep = caps_.empty() ? 0 : (first ? next_sep : 1);
            caps_.push_back(std::move(c));
            first = false;
        };
        for (wchar_t ch : step) {
            if (ch == L'+' && !Trim(cur).empty()) push();
            else cur.push_back(ch);   // 开头的“+”就是“+”键本身
        }
        push();
        next_sep = 2;
        i = end;
    }
    RelayoutParent();
    Invalidate();
    return *this;
}

Kbd& Kbd::Small(bool on) {
    small_ = on;
    RelayoutParent();
    return *this;
}

Kbd& Kbd::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

Kbd& Kbd::Tap() {
    if (caps_.empty()) return *this;
    if (MotionScale() <= 0.0f) return *this;   // 关闭动效：不演
    flash_t_ = 0.0f;
    Animate();
    return *this;
}

Kbd& Kbd::Bind(lg::Window& window, std::function<void()> fn) {
    if (chord_.find(L' ') != std::wstring::npos || caps_.empty()) return *this;   // 多步组合窗口不支持
    auto live = std::make_shared<lg::WeakRef<Kbd>>(this);
    window.BindShortcut(chord_, [live, fn = std::move(fn)]() {
        if (*live) (*live)->Tap();
        if (fn) fn();
    });
    return *this;
}

std::wstring Kbd::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return chord_;
}

void Kbd::LayoutCaps() {
    const float h = H();
    const float size = small_ ? 11.0f : 12.0f;
    float x = 0.0f;
    for (Cap& c : caps_) {
        if (c.sep) {
            c.sep_run.Set(c.sep == 1 ? L"+" : L"then", small_ ? 11.0f : 11.5f, c.sep == 1 ? type::kMedium : type::kRegular);
            x += kGap;
            c.sep_x = x;
            x += c.sep_run.Size().w + kGap;
        }
        c.run.Set(c.text, size, type::kMedium);
        c.x = x;
        c.w = std::max(h, c.run.Size().w + (small_ ? 11.0f : 14.0f));
        x += c.w;
    }
    width_ = x;
}

lg::Size Kbd::Measure(lg::Size, const lg::Theme&) {
    LayoutCaps();
    return {width_, H() + 4.0f};   // 上留 1（回弹），下留裙边
}

bool Kbd::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float hold = kHold();
    if (MotionScale() <= 0.0f) {
        flash_t_ = 1e3f;
        for (Cap& c : caps_) c.press.Snap(0.0f);
        return moving;
    }
    if (flash_t_ < hold + 0.5f) {
        flash_t_ += dt;
        moving = true;
    }
    for (size_t i = 0; i < caps_.size(); ++i) {
        Cap& c = caps_[i];
        const bool down = flash_t_ >= static_cast<float>(i) * kStep && flash_t_ < hold;
        moving = c.press.Step(down ? 1.0f : 0.0f, down ? kDown : kUp, dt) || moving;
    }
    return moving;
}

void Kbd::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.92f} : neutral::k900;
    const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.42f} : neutral::k400;
    const lg::Color back = Surface(theme);
    const float h = H();
    const float top = absolute_.y + 1.0f;
    for (Cap& c : caps_) {
        if (c.sep) {
            const lg::Point at{absolute_.x + c.sep_x, top + (h - c.sep_run.Size().h) * 0.5f};
            if (prepare) c.sep_run.Prepare(painter, at, Fade(muted, alpha), back);
            else c.sep_run.Draw(painter, at, Fade(muted, alpha), back);
        }
        const float p = kit::Saturate(c.press.x);
        const float dy = kDepth * std::clamp(c.press.x, -0.3f, 1.2f);
        const lg::Point at{absolute_.x + c.x + (c.w - c.run.Size().w) * 0.5f, top + dy + (h - c.run.Size().h) * 0.5f};
        const lg::Color col = Fade(Mix(ink, dark ? Mix(accent, lg::Color{1, 1, 1, 1}, 0.45f) : accent, 0.75f * p), alpha);
        if (prepare) c.run.Prepare(painter, at, col, back);
        else c.run.Draw(painter, at, col, back);
    }
}

void Kbd::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    LayoutCaps();
    PaintText(painter, theme, true);
}

void Kbd::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (caps_.empty()) return;
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    // 裙边 = 键的侧面：暗色里是玻璃厚度上的一道微光，浅色里是一道淡影；上深下浅
    const lg::Color skirt_top = dark ? lg::Color{1, 1, 1, 0.13f} : lg::Color{0.10f, 0.14f, 0.24f, 0.22f};
    const lg::Color skirt_low = dark ? lg::Color{1, 1, 1, 0.04f} : lg::Color{0.10f, 0.14f, 0.24f, 0.08f};
    const lg::Color face = dark ? lg::Color{1, 1, 1, 0.03f} : lg::Color{1, 1, 1, 0.30f};
    const lg::Color hair = dark ? lg::Color{1, 1, 1, 0.10f} : lg::Color{0.10f, 0.14f, 0.24f, 0.10f};
    const float h = H(), r = small_ ? 6.0f : 7.0f;
    const float top = absolute_.y + 1.0f;
    for (Cap& c : caps_) {
        const float p = kit::Saturate(c.press.x);
        const float dy = kDepth * std::clamp(c.press.x, -0.3f, 1.2f);
        const lg::Rect base{absolute_.x + c.x, top, c.w, h};
        const lg::Rect cap{base.x, base.y + dy, base.w, base.h};
        // 裙边只画露在键面下面的那弯月牙（不叠在玻璃底下，免得把键面压暗）；按下时被键面盖住
        const float show = base.y + kSkirt - cap.y;
        if (show > 0.15f) {
            lg::Point pts[64];
            int n = LowerOutline(cap, r, show, pts, false);
            n += LowerOutline(cap, r, 0.0f, pts + n, true);
            painter.FillPolygonLinear(pts, n, Fade(skirt_top, alpha), Fade(skirt_low, alpha), cap.Bottom() - 1.0f,
                                      cap.Bottom() + show);
        }
        if (p > 0.01f) painter.DrawGlow(cap, r, Fade(accent, 0.32f * p * alpha), 0.7f);
        painter.FillRoundedRect(cap, r, Fade(Mix(face, lg::Color{accent.r, accent.g, accent.b, face.a}, 0.12f * p), alpha));
        GlassPaint g;
        g.shape = {cap, r};
        g.material = ResolveMaterial();
        g.rest_height = h;
        g.press = p;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = alpha;
        PaintGlass(painter, *this, g);
        painter.StrokeRoundedRect(cap, r, Fade(hair, alpha), 1.0f);
    }
    PaintText(painter, theme, false);
}

}  // namespace lg
