// timeline.cpp —— 时间线：竖凹槽里的强调色液体（前头先到、主体后跟、中间拉成细流）+ 节点玻璃珠 + 流动的选中药丸。
#include "lg/Timeline.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnd = 0x23, kVkHome = 0x24, kVkUp = 0x26, kVkDown = 0x28;
constexpr float kRail = 18.0f;      // 凹槽中心 x（相对控件）
constexpr float kText = 40.0f;      // 文字起点 x
constexpr float kGroove = 4.0f;
constexpr float kDot = 6.0f, kBig = 9.0f;   // 走过 / 当前节点半径
constexpr float kPadY = 10.0f, kTitleH = 22.0f, kDescH = 18.0f;
constexpr float kPillR = 12.0f;
constexpr kit::SpringParam kHead{19.0f, 0.62f};
constexpr kit::SpringParam kBody{8.5f, 0.92f};
constexpr kit::SpringParam kCondense{16.0f, 0.55f};
constexpr kit::SpringParam kGrow{15.0f, 0.68f};
constexpr kit::SpringParam kHalo{5.0f, 1.0f};
constexpr kit::SpringParam kGlide{20.0f, 0.74f};
constexpr kit::SpringParam kFade{18.0f, 1.0f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

// ---- 条目 / 设置 ----
int Timeline::Add(std::wstring_view title, std::wstring_view time, std::wstring_view description, lg::Color color) {
    Item it;
    it.title = std::wstring(title);
    it.time = std::wstring(time);
    it.description = std::wstring(description);
    it.color = color;
    items_.push_back(std::move(it));
    RelayoutParent();
    Animate();
    return Count() - 1;
}

void Timeline::Clear() {
    items_.clear();
    current_ = 0;
    selected_ = hot_ = down_ = -1;
    placed_ = false;
    RelayoutParent();
}

Timeline& Timeline::Current(int index) {
    index = std::clamp(index, 0, Count());
    if (index == current_) return *this;
    current_ = index;
    if (MotionScale() > 0.0f && current_ < Count()) halo_.Snap(1.0f);
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Value);
    return *this;
}
Timeline& Timeline::Advance() { return Current(current_ + 1); }
Timeline& Timeline::Retreat() { return Current(current_ - 1); }

Timeline& Timeline::Selectable(bool selectable) {
    selectable_ = selectable;
    if (!selectable_) selected_ = hot_ = -1;
    Animate();
    Invalidate();
    return *this;
}

Timeline& Timeline::Select(int index) {
    Pick(index, false);
    return *this;
}

Timeline& Timeline::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

Timeline& Timeline::Width(float width) {
    width_ = std::max(0.0f, width);
    RelayoutParent();
    return *this;
}

void Timeline::Pick(int index, bool notify) {
    if (index < -1 || index >= Count()) return;
    if (index == selected_) return;
    selected_ = index;
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Selection);
    if (notify && select_ && index >= 0) select_(index);
}

std::wstring Timeline::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return L"Timeline";
}
std::wstring Timeline::AutomationItemName(int i) const {
    if (i < 0 || i >= Count()) return {};
    const Item& it = items_[static_cast<size_t>(i)];
    return it.time.empty() ? it.title : it.title + L", " + it.time;
}
bool Timeline::AutomationSelectIndex(int i) {
    if (!selectable_ || i < 0 || i >= Count()) return false;
    Pick(i, true);
    return true;
}

// ---- 几何 ----
float Timeline::RowHeight(int i) const noexcept {
    if (i < 0 || i >= Count()) return 0.0f;
    return kPadY * 2.0f + kTitleH + (items_[static_cast<size_t>(i)].description.empty() ? 0.0f : kDescH);
}

float Timeline::RowTop(int i) const noexcept {
    float y = 0.0f;
    for (int k = 0; k < i && k < Count(); ++k) y += RowHeight(k);
    return y;
}

float Timeline::NodeY(float u) const noexcept {
    if (items_.empty()) return 0.0f;
    const float n1 = static_cast<float>(Count() - 1);
    u = std::clamp(u, 0.0f, n1);
    const int i = std::min(static_cast<int>(u), Count() - 1);
    const float a = RowTop(i) + kPadY + kTitleH * 0.5f;
    if (i >= Count() - 1) return a;
    const float b = RowTop(i + 1) + kPadY + kTitleH * 0.5f;
    return a + (b - a) * (u - static_cast<float>(i));
}

lg::Rect Timeline::RowRect(float u) const noexcept {
    const float n1 = static_cast<float>(std::max(0, Count() - 1));
    u = std::clamp(u, 0.0f, n1);
    const int i = std::min(static_cast<int>(u), std::max(0, Count() - 1));
    const float t = u - static_cast<float>(i);
    float top = RowTop(i), h = RowHeight(i);
    if (t > 0.0f && i + 1 < Count()) {
        top += (RowTop(i + 1) - top) * t;
        h += (RowHeight(i + 1) - h) * t;
    }
    return {absolute_.x + kText - 10.0f, absolute_.y + top + 2.0f, absolute_.w - kText + 10.0f, h - 4.0f};
}

int Timeline::RowAt(lg::Point local) const noexcept {
    if (local.x < 0.0f || local.x > absolute_.w) return -1;
    float y = 0.0f;
    for (int i = 0; i < Count(); ++i) {
        const float h = RowHeight(i);
        if (local.y >= y && local.y < y + h) return i;
        y += h;
    }
    return -1;
}

lg::Size Timeline::Measure(lg::Size available, const lg::Theme&) {
    float w = width_ > 0.0f ? width_ : (rt::Bounded(available.w) && available.w > 0.0f ? available.w : 420.0f);
    if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, available.w);
    return {w, RowTop(Count())};
}

// ---- 指针 / 键盘 ----
lg::CursorShape Timeline::CursorAt(lg::Point local) const {
    return selectable_ && Enabled() && RowAt(local) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void Timeline::OnMouseDown(lg::Point local, uint32_t) {
    pointer_ = local;
    by_key_ = false;
    down_ = selectable_ && Enabled() ? RowAt(local) : -1;
    if (down_ < 0) return;
    const float y = absolute_.y + NodeY(static_cast<float>(down_));
    BeginPress(local, CenterRect(absolute_.x + kRail, y, kBig, kBig), false);
    Animate();
}

void Timeline::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    Animate();
    if (was >= 0 && RowAt(local) == was) Pick(was, true);
}

void Timeline::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = selectable_ && Enabled() ? RowAt(local) : -1;
    if (h != hot_) {
        hot_ = h;
        Animate();
    }
}

void Timeline::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = down_ = -1;
    if (pressed_) EndPress();
    Animate();
}

bool Timeline::OnKey(uint32_t vk) {
    if (!selectable_ || !Enabled() || items_.empty()) return false;
    const int n = Count();
    int to = selected_;
    switch (vk) {
    case kVkDown: to = selected_ < 0 ? 0 : std::min(selected_ + 1, n - 1); break;
    case kVkUp: to = selected_ < 0 ? 0 : std::max(selected_ - 1, 0); break;
    case kVkHome: to = 0; break;
    case kVkEnd: to = n - 1; break;
    default: return false;
    }
    by_key_ = true;
    Pick(to, true);
    Invalidate();
    return true;
}

// ---- 动画 ----
bool Timeline::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    if (items_.empty()) {
        placed_ = true;
        return moving;
    }
    const bool still = MotionScale() <= 0.0f || !placed_;
    const float n1 = static_cast<float>(Count() - 1);
    const float to = std::min(static_cast<float>(current_), n1);
    const float sel = selected_ >= 0 ? 1.0f : 0.0f;
    const bool hover = hot_ >= 0 && hot_ != selected_;
    if (still) {
        head_.Snap(to);
        body_.Snap(to);
        halo_.Snap(0.0f);
        sa_.Snap(sel);
        ha_.Snap(hover ? 1.0f : 0.0f);
        if (selected_ >= 0) sy_.Snap(static_cast<float>(selected_));
        if (hot_ >= 0) hy_.Snap(static_cast<float>(hot_));
    } else {
        moving = head_.Step(to, kHead, dt) || moving;
        moving = body_.Step(to, kBody, dt) || moving;
        moving = halo_.Step(0.0f, kHalo, dt) || moving;
        // 药丸刚出现：直接在那一行凝出来，不从上一次的位置滑过来
        if (selected_ >= 0 && sa_.x < 0.02f) sy_.Snap(static_cast<float>(selected_));
        if (selected_ >= 0) moving = sy_.Step(static_cast<float>(selected_), kGlide, dt) || moving;
        moving = sa_.Step(sel, kFade, dt) || moving;
        if (hot_ >= 0 && ha_.x < 0.02f) hy_.Snap(static_cast<float>(hot_));
        if (hot_ >= 0) moving = hy_.Step(static_cast<float>(hot_), kGlide, dt) || moving;
        moving = ha_.Step(hover ? 1.0f : 0.0f, kFade, dt) || moving;
    }
    // 节点跟着前头：前进时前头到哪颗凝到哪颗；退回时前头退过就化回凹坑
    const float reach = head_.x;
    for (int i = 0; i < Count(); ++i) {
        Item& it = items_[static_cast<size_t>(i)];
        // 凝过的不因前头回弹（ζ0.62 冲过头再退回）而化掉
        const float target = i <= current_ && (reach >= static_cast<float>(i) - 0.05f || it.fill.x > 0.5f) ? 1.0f : 0.0f;
        const float big = i == current_ ? 1.0f : 0.0f;
        if (still) {
            it.fill.Snap(i <= current_ ? 1.0f : 0.0f);
            it.big.Snap(big);
        } else {
            moving = it.fill.Step(target, kCondense, dt) || moving;
            moving = it.big.Step(big, kGrow, dt) || moving;
        }
    }
    placed_ = true;
    return moving;
}

// ---- 绘制 ----
void Timeline::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.92f} : neutral::k900;
    const lg::Color body = dark ? lg::Color{1, 1, 1, 0.62f} : neutral::k500;
    const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.42f} : neutral::k400;
    const lg::Color back = Surface(theme);
    for (int i = 0; i < Count(); ++i) {
        Item& it = items_[static_cast<size_t>(i)];
        const bool reached = i <= current_;
        const float top = absolute_.y + RowTop(i) + kPadY;
        const float x = absolute_.x + kText;
        const float right = absolute_.x + absolute_.w - 12.0f;
        it.title_run.Set(it.title, 14.0f, i == current_ ? type::kSemibold : type::kMedium);
        const lg::Point tp{x, top + (kTitleH - it.title_run.Size().h) * 0.5f};
        const lg::Color tc = Fade(reached ? ink : body, alpha);
        if (prepare) it.title_run.Prepare(painter, tp, tc, back);
        else it.title_run.Draw(painter, tp, tc, back);
        if (!it.time.empty()) {
            it.time_run.Set(it.time, 12.0f, type::kMedium);
            // 与标题共用基线
            const lg::Point mp{right - it.time_run.Size().w, tp.y + it.title_run.Baseline() - it.time_run.Baseline()};
            if (prepare) it.time_run.Prepare(painter, mp, Fade(muted, alpha), back);
            else it.time_run.Draw(painter, mp, Fade(muted, alpha), back);
        }
        if (!it.description.empty()) {
            it.desc_run.Set(it.description, 12.5f, type::kRegular);
            const lg::Point dp{x, top + kTitleH + (kDescH - it.desc_run.Size().h) * 0.5f};
            const lg::Color dc = Fade(reached ? body : muted, alpha);
            if (prepare) it.desc_run.Prepare(painter, dp, dc, back);
            else it.desc_run.Draw(painter, dp, dc, back);
        }
    }
}

void Timeline::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (!placed_) TickMotion(0.0f);
    PaintText(painter, theme, true);
}

void Timeline::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (items_.empty()) return;
    if (!placed_) TickMotion(0.0f);
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color white{1, 1, 1, 1};
    const lg::Color well = dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{0.10f, 0.14f, 0.24f, 0.07f};
    const lg::Color spec = dark ? lg::Color{1, 1, 1, 0.07f} : lg::Color{1, 1, 1, 0.85f};
    const lg::Color shade = dark ? lg::Color{0, 0, 0, 0.45f} : lg::Color{0.10f, 0.14f, 0.24f, 0.10f};
    const PageColors page = PageOf(*this, theme);

    // 悬停药丸：淡玻璃（浅色主题用墨色淡染 + 白色内光，白上加白看不见）
    if (ha_.x > 0.01f) {
        const lg::Rect r = RowRect(hy_.x);
        const float a = kit::Saturate(ha_.x) * alpha;
        painter.FillRoundedRect(r, kPillR, Fade(dark ? lg::Color{1, 1, 1, 0.06f} : lg::Color{0.10f, 0.14f, 0.24f, 0.045f}, a));
        painter.DrawInnerLight(r, kPillR, Fade(dark ? lg::Color{1, 1, 1, 0.10f} : lg::Color{1, 1, 1, 0.9f}, a),
                               Fade(dark ? lg::Color{0, 0, 0, 0.25f} : lg::Color{0.10f, 0.14f, 0.24f, 0.05f}, a));
    }
    // 选中药丸：沿行流动，走得快时沿运动方向拉长；带一层强调色微光
    if (sa_.x > 0.01f) {
        const float stretch = std::min(std::fabs(sy_.v) * 0.045f, 0.4f);
        lg::Rect r = RowRect(sy_.x);
        const float cy = r.y + r.h * 0.5f, cx = r.x + r.w * 0.5f;
        const float hh = r.h * 0.5f * (1.0f + stretch), hw = r.w * 0.5f * (1.0f - 0.03f * stretch);
        r = {cx - hw, cy - hh, hw * 2.0f, hh * 2.0f};
        // 首尾行：拉长的药丸不伸出控件（压在上下沿上，像液体撞到壁）
        const float top = std::max(r.y, absolute_.y + 1.0f), bottom = std::min(r.Bottom(), absolute_.Bottom() - 1.0f);
        r.y = top;
        r.h = std::max(kPillR * 2.0f, bottom - top);
        const float a = kit::Saturate(sa_.x) * alpha * (down_ >= 0 && down_ == selected_ ? 1.25f : 1.0f);
        const lg::Color tint{accent.r, accent.g, accent.b, dark ? 0.16f : 0.09f};
        painter.FillRoundedRect(r, kPillR, Fade(tint, a));
        painter.DrawInnerLight(r, kPillR, Fade(dark ? lg::Color{1, 1, 1, 0.16f} : lg::Color{1, 1, 1, 0.95f}, a),
                               Fade(dark ? lg::Color{0, 0, 0, 0.30f} : lg::Color{0.10f, 0.14f, 0.24f, 0.08f}, a));
        if (by_key_ && FocusVisible()) painter.StrokeRoundedRect(r, kPillR, Fade(page.ring, a * 0.6f), 1.2f);
    }

    // 凹槽：首节点 → 末节点一道竖槽
    const float x = absolute_.x + kRail;
    const float y0 = absolute_.y + NodeY(0.0f), yN = absolute_.y + NodeY(static_cast<float>(Count() - 1));
    if (yN - y0 > 1.0f) {
        const lg::Rect groove{x - kGroove * 0.5f, y0, kGroove, yN - y0};
        painter.FillRoundedRect(groove, kGroove * 0.5f, Fade(well, alpha));
        painter.DrawInnerLight(groove, kGroove * 0.5f, Fade(spec, alpha), Fade(shade, alpha));
    }
    // 液体：首节点 → 较慢一端满宽；再到较快一端是一道随距离变细的细流；前头一滴
    const float n1 = static_cast<float>(Count() - 1);
    const float lo = std::clamp(std::min(head_.x, body_.x), 0.0f, n1);
    const float hi = std::clamp(std::max(head_.x, body_.x), 0.0f, n1);
    const float yl = absolute_.y + NodeY(lo), yh = absolute_.y + NodeY(hi);
    const float hy = absolute_.y + NodeY(std::clamp(head_.x, 0.0f, n1));
    const float sep = kit::Smooth(0.0f, 70.0f, yh - yl);
    const float neck = kGroove * 0.5f * (1.0f - 0.55f * sep);
    if (yl - y0 > 0.5f) painter.FillRoundedRect({x - kGroove * 0.5f, y0, kGroove, yl - y0}, kGroove * 0.5f, Fade(accent, alpha));
    if (yh - yl > 0.5f) painter.FillRoundedRect({x - neck, yl, neck * 2.0f, yh - yl}, neck, Fade(accent, alpha));
    if (yh - yl > 1.0f) {
        const float st = std::min(0.7f, std::fabs(head_.v) * 0.10f);
        const float r = kGroove * 0.5f + 1.6f * sep;
        const float rx = r / (1.0f + st), ry = r * (1.0f + st);
        painter.FillRoundedRect(CenterRect(x, hy, rx, ry), rx, Fade(accent, alpha));
    }

    // 到达时的一圈柔光
    const float halo = kit::Saturate(halo_.x);
    if (halo > 0.01f && current_ < Count()) {
        const float p = 1.0f - halo;
        const float r = kBig + 1.0f + 6.0f * p;
        painter.DrawGlow(CenterRect(x, absolute_.y + NodeY(static_cast<float>(current_)), r, r), r,
                         Fade(accent, 0.5f * halo * alpha), 0.5f + 0.5f * p);
    }

    // 节点
    for (int i = 0; i < Count(); ++i) {
        const Item& it = items_[static_cast<size_t>(i)];
        const float cy = absolute_.y + NodeY(static_cast<float>(i));
        const float f = std::clamp(it.fill.x, 0.0f, 1.15f);
        const float big = std::clamp(it.big.x, 0.0f, 1.2f);
        const bool down = i == down_;
        const float swell = 1.0f + (i == hot_ ? 0.12f : 0.0f) + (down ? 0.08f * kit::Saturate(press_.x) : 0.0f);
        const lg::Color c = it.color.a > 0.0f && i < current_ ? it.color : accent;
        if (f < 0.98f) {
            const lg::Rect pit = CenterRect(x, cy, kDot * swell, kDot * swell);
            painter.FillRoundedRect(pit, pit.h * 0.5f, Fade(well, alpha * (1.0f - kit::Saturate(f))));
            painter.DrawInnerLight(pit, pit.h * 0.5f, Fade(spec, alpha), Fade(shade, alpha));
            // 凹坑小，只靠 7% 的底色在浅色主题里几乎看不见：加一道细圈，未到的站点也读得出来
            const lg::Color rim = dark ? lg::Color{1, 1, 1, 0.24f} : lg::Color{0.10f, 0.14f, 0.24f, 0.22f};
            painter.StrokeRoundedRect(pit, pit.h * 0.5f, Fade(rim, alpha * (1.0f - kit::Saturate(f))), 1.4f);
        }
        if (f > 0.02f) {
            const float R = kDot + (kBig - kDot) * big;
            const float r = R * (0.35f + 0.65f * f) * swell;
            const lg::Rect bead = CenterRect(x, cy, r, r);
            const float a = alpha * kit::Smooth(0.0f, 0.3f, f);
            painter.FillRoundedRect(bead, r, Fade(c, a));
            lg::Material mat = ResolveMaterial();
            mat.tinted = true;
            mat.color = c;
            GlassPaint g;
            g.shape = {bead, r};
            g.material = mat;
            g.rest_height = kBig * 2.0f;
            g.press = down ? press_.x : 0.0f;
            g.dark = dark;
            g.surface = Surface(theme);
            g.alpha = a;
            if (down || i == hot_) FillLight(g, bead, dark);
            PaintGlass(painter, *this, g);
            // 当前节点：中间一个白芯
            const float core = 3.2f * kit::Saturate(big) * kit::Smooth(0.4f, 0.9f, f);
            if (core > 0.2f) painter.FillRoundedRect(CenterRect(x, cy, core, core), core, Fade(white, alpha));
        }
    }

    PaintText(painter, theme, false);
}

}  // namespace lg
