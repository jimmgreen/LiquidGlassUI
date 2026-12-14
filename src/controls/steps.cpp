// steps.cpp —— 步骤条：凹槽里的强调色液体（前头先到、尾巴后跟、中间拉成细流）+ 走过的珠位凝成实色玻璃珠。
#include "lg/Steps.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include "crest.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkRight = 0x27;
constexpr float kNode = 28.0f, kGroove = 4.0f, kTop = 6.0f;   // kTop：给柔光 / 鼓起留的上边距
constexpr float kTitleH = 18.0f, kDescH = 16.0f, kLabelGap = 10.0f;
constexpr kit::SpringParam kHead{19.0f, 0.62f};
constexpr kit::SpringParam kTail{8.5f, 0.92f};
constexpr kit::SpringParam kCondense{16.0f, 0.55f};
constexpr kit::SpringParam kHalo{5.0f, 1.0f};
constexpr float kCrestTime = 1.1f;    // 达成波一遍（s）
constexpr float kPop = 5.0f;          // 波前经过时给珠的凝出弹簧一脚
float CrestLen(int count) noexcept { return std::max(1.6f, static_cast<float>(count) * 0.45f); }   // 色带长（步）
float CrestFront(float t, int count) noexcept {
    return -0.6f + (static_cast<float>(count - 1) + 0.6f + CrestLen(count)) * crest::EaseInOut(t);
}

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
}  // namespace

int Steps::Add(std::wstring_view title, std::wstring_view description) {
    Step s;
    s.title = std::wstring(title);
    s.description = std::wstring(description);
    steps_.push_back(std::move(s));
    RelayoutParent();
    return Count() - 1;
}

Steps& Steps::Current(int index) {
    Go(index, false);
    return *this;
}
Steps& Steps::Next() {
    Go(current_ + 1, true);
    return *this;
}
Steps& Steps::Prev() {
    Go(current_ - 1, true);
    return *this;
}
Steps& Steps::Finish() {
    if (steps_.empty() || finished_) return *this;
    current_ = Count() - 1;
    reached_ = current_;
    finished_ = true;
    popped_ = 0;
    crest_ = MotionScale() > 0.0f ? 0.0f : -1.0f;
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Selection);
    return *this;
}

Steps& Steps::Clickable(bool clickable) {
    clickable_ = clickable;
    Invalidate();
    return *this;
}
Steps& Steps::Width(float width) {
    width_ = std::max(0.0f, width);
    RelayoutParent();
    return *this;
}
Steps& Steps::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

std::wstring Steps::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return L"Steps";
}
std::wstring Steps::AutomationItemName(int i) const {
    if (i < 0 || i >= Count()) return {};
    return steps_[static_cast<size_t>(i)].title;
}
bool Steps::AutomationSelectIndex(int i) {
    if (!CanClick(i)) return false;
    Go(i, true);
    return true;
}

void Steps::Go(int index, bool notify) {
    if (steps_.empty()) return;
    index = std::clamp(index, 0, Count() - 1);
    if (index == current_ && !finished_) return;
    finished_ = false;
    crest_ = -1.0f;
    current_ = index;
    reached_ = std::max(reached_, current_);
    if (MotionScale() > 0.0f) halo_.Snap(1.0f);
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Selection);
    if (notify && change_) change_(current_);
}

bool Steps::HasDescriptions() const noexcept {
    for (const Step& s : steps_) {
        if (!s.description.empty()) return true;
    }
    return false;
}

// ---- 几何 ----
lg::Size Steps::Measure(lg::Size available, const lg::Theme&) {
    float w = width_ > 0.0f ? width_ : (rt::Bounded(available.w) && available.w > 0.0f ? available.w : 560.0f);
    if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, available.w);
    const float h = kTop + kNode + kLabelGap + kTitleH + (HasDescriptions() ? kDescH + 2.0f : 0.0f) + 4.0f;
    return {w, h};
}

float Steps::NodeX(int i) const {
    // 每步一列，珠在列中：标题在列里居中，不会伸出控件。
    const float col = absolute_.w / std::max(1, Count());
    return col * (static_cast<float>(i) + 0.5f);
}

int Steps::HitNode(lg::Point local) const {
    if (Count() == 0) return -1;
    const float col = absolute_.w / std::max(1, Count());
    const int i = static_cast<int>(std::floor(local.x / std::max(1.0f, col)));
    if (i < 0 || i >= Count()) return -1;
    // 珠子本身或它下面的标题都算
    const float cy = kTop + kNode * 0.5f;
    const bool on_node = std::hypot(local.x - NodeX(i), local.y - cy) <= kNode * 0.5f + 6.0f;
    const bool on_label = local.y > kTop + kNode && local.y < absolute_.h && std::fabs(local.x - NodeX(i)) < col * 0.5f;
    return on_node || on_label ? i : -1;
}

bool Steps::CanClick(int i) const noexcept {
    return clickable_ && Enabled() && i >= 0 && i < Count() && i <= reached_ && i != current_;
}

lg::CursorShape Steps::CursorAt(lg::Point local) const {
    return CanClick(HitNode(local)) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 指针 / 键盘 ----
void Steps::OnMouseDown(lg::Point local, uint32_t) {
    pointer_ = local;
    down_ = HitNode(local);
    if (!CanClick(down_)) {
        down_ = -1;
        return;
    }
    const float x = absolute_.x + NodeX(down_), y = absolute_.y + kTop + kNode * 0.5f;
    BeginPress(local, CenterRect(x, y, kNode * 0.5f, kNode * 0.5f), false);
    Animate();
}

void Steps::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    Animate();
    if (was >= 0 && HitNode(local) == was && CanClick(was)) Go(was, true);
}

void Steps::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = CanClick(HitNode(local)) ? HitNode(local) : -1;
    if (h != hot_) {
        hot_ = h;
        Animate();
    }
}

void Steps::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = down_ = -1;
    if (pressed_) EndPress();
    Animate();
}

bool Steps::OnKey(uint32_t vk) {
    if (!clickable_ || !Enabled() || Count() < 2) return false;
    switch (vk) {
    case kVkLeft: Go(current_ - 1, true); return true;
    case kVkRight: Go(std::min(current_ + 1, reached_), true); return true;
    case kVkHome: Go(0, true); return true;
    case kVkEnd: Go(reached_, true); return true;
    default: return false;
    }
}

bool Steps::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const float to = static_cast<float>(current_);
    if (still || !placed_) {
        head_.Snap(to);
        tail_.Snap(to);
        halo_.Snap(0.0f);
    } else {
        moving = head_.Step(to, kHead, dt) || moving;
        moving = tail_.Step(to, kTail, dt) || moving;
        moving = halo_.Step(0.0f, kHalo, dt) || moving;
    }
    if (crest_ >= 0.0f) {
        if (still) crest_ = -1.0f;
        else {
            crest_ += dt / kCrestTime;
            const float front = crest_ >= 1.0f ? 1e9f : CrestFront(crest_, Count());
            while (popped_ < Count() && front >= static_cast<float>(popped_)) {
                steps_[static_cast<size_t>(popped_)].fill.v += kPop;   // 被波前经过：再鼓一下
                ++popped_;
            }
            if (crest_ >= 1.0f) {
                crest_ = -1.0f;
                halo_.Snap(1.0f);   // 波到头：最后一颗泛一圈柔光
            }
            Invalidate();
            moving = true;
        }
    }
    // 珠子跟着前头：前进时前头到哪颗凝到哪颗；退回时前头退过就化回凹坑（凹槽里的细流仍由尾巴慢慢收回），
    // 不会出现几颗实色珠同时写着步号、像都是“当前步”的一瞬。
    const float reach = head_.x;
    for (int i = 0; i < Count(); ++i) {
        Step& s = steps_[static_cast<size_t>(i)];
        // 当前步及之前的珠永远是满的：前头回弹冲过头（ζ0.62）时不能把它们化掉
        const float target = i <= current_ || reach >= static_cast<float>(i) - 0.05f ? 1.0f : 0.0f;
        if (still || !placed_) s.fill.Snap(target);
        else moving = s.fill.Step(target, kCondense, dt) || moving;
    }
    placed_ = true;
    return moving;
}

// ---- 绘制 ----
void Steps::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color white{1, 1, 1, 1};
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.92f} : neutral::k900;
    const lg::Color body = dark ? lg::Color{1, 1, 1, 0.62f} : neutral::k500;
    const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.42f} : neutral::k400;
    const lg::Color back = Surface(theme);
    const float cy = absolute_.y + kTop + kNode * 0.5f;
    const float col = absolute_.w / std::max(1, Count());
    for (int i = 0; i < Count(); ++i) {
        Step& s = steps_[static_cast<size_t>(i)];
        const float x = absolute_.x + NodeX(i);
        const float f = std::clamp(s.fill.x, 0.0f, 1.15f);
        const float cover = kit::Smooth(0.35f, 0.75f, f);
        // 步号：走过的珠里画 ✓（在 Draw 里），这里只排当前和未到的
        if (!(Done(i) && f > 0.5f)) {
            s.num.Set(std::to_wstring(i + 1), 13.0f, type::kSemibold);
            const lg::Rect cell = CenterRect(x, cy, kNode * 0.5f, kNode * 0.5f);
            const lg::Point at = s.num.CenterIn(cell);
            const lg::Color c = Fade(Mix(i == current_ ? ink : body, white, cover), alpha);
            if (prepare) s.num.Prepare(painter, at, c, back);
            else s.num.Draw(painter, at, c, cover > 0.5f ? accent : back);
        }
        // 标题 / 说明：列内居中
        const float ty = absolute_.y + kTop + kNode + kLabelGap;
        s.title_run.Set(s.title, 13.0f, i == current_ ? type::kSemibold : type::kMedium);
        {
            const lg::Rect tr{x - col * 0.5f, ty, col, kTitleH};
            const lg::Point at = s.title_run.CenterIn(tr);
            const lg::Color c = Fade(i <= reached_ ? ink : body, alpha);
            if (prepare) s.title_run.Prepare(painter, at, c, back);
            else s.title_run.Draw(painter, at, c, back);
        }
        if (!s.description.empty()) {
            s.desc_run.Set(s.description, 12.0f, type::kRegular);
            const lg::Rect dr{x - col * 0.5f, ty + kTitleH + 2.0f, col, kDescH};
            const lg::Point at = s.desc_run.CenterIn(dr);
            if (prepare) s.desc_run.Prepare(painter, at, Fade(muted, alpha), back);
            else s.desc_run.Draw(painter, at, Fade(muted, alpha), back);
        }
    }
}

void Steps::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (!placed_) TickMotion(0.0f);
    PaintText(painter, theme, true);
}

void Steps::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (steps_.empty()) return;
    if (!placed_) TickMotion(0.0f);
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color white{1, 1, 1, 1};
    const lg::Color well = dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{0.10f, 0.14f, 0.24f, 0.07f};
    const lg::Color spec = dark ? lg::Color{1, 1, 1, 0.07f} : lg::Color{1, 1, 1, 0.85f};
    const lg::Color shade = dark ? lg::Color{0, 0, 0, 0.45f} : lg::Color{0.10f, 0.14f, 0.24f, 0.10f};
    const float cy = absolute_.y + kTop + kNode * 0.5f;
    const float R = kNode * 0.5f, n1 = static_cast<float>(Count() - 1);
    auto X = [&](float i) { return absolute_.x + NodeX(0) + (NodeX(1 < Count() ? 1 : 0) - NodeX(0)) * i; };

    // 液体范围：首珠 → 主体（较慢的一端）是满的；主体 → 前头是一道随距离变细的细流；前头一滴。
    const float lo = std::clamp(std::min(head_.x, tail_.x), 0.0f, n1);
    const float hi = std::clamp(std::max(head_.x, tail_.x), 0.0f, n1);
    const float xl = X(lo), xh = X(hi), hx = X(std::clamp(head_.x, 0.0f, n1));
    const float col = absolute_.w / std::max(1, Count());
    const float sep = kit::Smooth(0.0f, col * 1.4f, xh - xl);
    const float neck = kGroove * 0.5f * (1.0f - 0.55f * sep);
    const crest::Palette pal = crest::From(accent);
    const float unit = Count() > 1 ? X(1.0f) - X(0.0f) : 1.0f;
    const float cfront = crest_ >= 0.0f ? CrestFront(crest_, Count()) : 0.0f;
    const float clen = CrestLen(Count());

    // 凹槽只画在珠与珠之间（珠位是独立的凹坑），液体按段裁进去。
    for (int i = 0; i + 1 < Count(); ++i) {
        const float a = X(static_cast<float>(i)) + R + 3.0f, b = X(static_cast<float>(i + 1)) - R - 3.0f;
        if (b - a < 2.0f) continue;
        const lg::Rect groove{a, cy - kGroove * 0.5f, b - a, kGroove};
        painter.FillRoundedRect(groove, kGroove * 0.5f, Fade(well, alpha));
        painter.DrawInnerLight(groove, kGroove * 0.5f, Fade(spec, alpha), Fade(shade, alpha));
        const float f0 = std::max(a, X(0.0f)), f1 = std::min(b, xl);
        if (f1 > f0 + 0.5f) {
            const lg::Rect liquid{f0, cy - kGroove * 0.5f, f1 - f0, kGroove};
            painter.FillRoundedRect(liquid, kGroove * 0.5f, Fade(accent, alpha));
            if (crest_ >= 0.0f) crest::Band(painter, liquid, kGroove * 0.5f, X(cfront), clen * unit, pal, alpha);
        }
        const float s0 = std::max(a, xl), s1 = std::min(b, xh);
        if (s1 > s0 + 0.5f) painter.FillRoundedRect({s0, cy - neck, s1 - s0, neck * 2.0f}, neck, Fade(accent, alpha));
    }
    if (xh - xl > 1.0f) {
        // 前头的一滴：比凹槽略胖，跑得快时沿方向拉长（面积守恒）
        const float st = std::min(0.7f, std::fabs(head_.v) * 0.10f);
        const float r = kGroove * 0.5f + 1.6f * sep;
        const float rx = r * (1.0f + st), ry = r / (1.0f + st);
        painter.FillRoundedRect(CenterRect(hx, cy, rx, ry), ry, Fade(accent, alpha));
    }

    // 到达时的一圈柔光（只在到达后一小会儿）
    const float halo = kit::Saturate(halo_.x);
    if (halo > 0.01f) {
        const float p = 1.0f - halo;
        const float r = R + 1.0f + 5.0f * p;
        painter.DrawGlow(CenterRect(X(static_cast<float>(current_)), cy, r, r), r, Fade(accent, 0.5f * halo * alpha), 0.5f + 0.5f * p);
    }

    lg::Material mat = ResolveMaterial();
    mat.tinted = true;
    mat.color = accent;
    for (int i = 0; i < Count(); ++i) {
        const Step& s = steps_[static_cast<size_t>(i)];
        const float x = X(static_cast<float>(i));
        const float f = std::clamp(s.fill.x, 0.0f, 1.15f);
        const bool down = i == down_;
        const float swell = 1.0f + (i == hot_ ? 0.06f : 0.0f) + (down ? 0.05f * kit::Saturate(press_.x) : 0.0f);
        if (f < 0.98f) {
            const lg::Rect pit = CenterRect(x, cy, R * swell, R * swell);
            painter.FillRoundedRect(pit, pit.h * 0.5f, Fade(well, alpha * (1.0f - kit::Saturate(f))));
            painter.DrawInnerLight(pit, pit.h * 0.5f, Fade(spec, alpha), Fade(shade, alpha));
        }
        if (f > 0.02f) {
            const float r = R * (0.35f + 0.65f * f) * swell;
            const lg::Rect bead = CenterRect(x, cy, r, r);
            const float a = alpha * kit::Smooth(0.0f, 0.3f, f);
            // 达成波：珠的颜色按它在色带上的位置取
            lg::Color tone = accent;
            if (crest_ >= 0.0f) {
                tone = crest::BeadTone(accent, pal, (cfront - static_cast<float>(i)) / clen);
            }
            mat.color = tone;
            painter.FillRoundedRect(bead, r, Fade(tone, a));
            GlassPaint g;
            g.shape = {bead, r};
            g.material = mat;
            g.rest_height = kNode;
            g.press = down ? press_.x : 0.0f;
            g.dark = dark;
            g.surface = Surface(theme);
            g.alpha = a;
            if (down || i == hot_) FillLight(g, bead, dark);
            PaintGlass(painter, *this, g);
        }
        if (Done(i) && f > 0.5f) {
            const float ic = 15.0f * (0.7f + 0.3f * std::min(1.0f, f));
            DrawIcon(painter, lg::Icon::Check, CenterRect(x, cy, ic * 0.5f, ic * 0.5f),
                     Fade(white, kit::Smooth(0.5f, 0.85f, f) * alpha), 2.2f);
        }
    }
    PaintText(painter, theme, false);
    if (FocusVisible()) DrawFocusRing(painter, CenterRect(X(static_cast<float>(current_)), cy, R, R), R, 3.0f);
}

}  // namespace lg
