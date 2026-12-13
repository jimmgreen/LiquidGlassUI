// teaching_tip.cpp —— 引导气泡：目标边上的强调色小珠 + 从珠子里流出来的磨砂面板，两者之间常留一道液体细颈。
#include <windows.h>
#include "lg/Type.h"
#include "lg/TeachingTip.h"
#include "lg/Core.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr float kBead = 12.0f;        // 珠子直径
constexpr float kBeadGap = 7.0f;      // 珠子离目标的距离（珠心 = 目标边 + 间距 + 半径）
constexpr float kSideOffset = 6.0f;   // 珠子与面板之间的缝（细颈跨过它）
constexpr float kEdge = 12.0f;
constexpr float kPad = 16.0f;
constexpr float kPanelR = 20.0f;
constexpr float kHeadH = 22.0f, kIcon = 20.0f, kCloseD = 24.0f;
constexpr float kBtnH = 32.0f, kBtnPad = 14.0f, kBtnGap = 8.0f;
constexpr float kNeck = 24.0f;        // 流出时的融合半径
constexpr float kKeep = 0.9f;         // 展开后细颈保留的比例
constexpr kit::SpringParam kLeadOpen{12.5f, 0.72f};
constexpr kit::SpringParam kFollowOpen{9.5f, 0.92f};
constexpr kit::SpringParam kLeadClose{15.0f, 1.0f};
constexpr kit::SpringParam kFollowClose{21.0f, 1.0f};
constexpr kit::SpringParam kBeadIn{18.0f, 0.55f};
constexpr kit::SpringParam kBeadOut{22.0f, 1.0f};
constexpr kit::SpringParam kTravel{14.0f, 0.78f};
constexpr kit::SpringParam kHeight{16.0f, 0.8f};
constexpr kit::SpringParam kBtnPress{22.0f, 0.7f};
constexpr uint32_t kVkReturn = 0x0d, kVkEscape = 0x1b;

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
bool In(const lg::Rect& r, lg::Point p) noexcept { return p.x >= r.x && p.y >= r.y && p.x <= r.Right() && p.y <= r.Bottom(); }
lg::Rect Offset(const lg::Rect& r, const lg::Rect& panel, float dy = 0.0f) noexcept {
    return {panel.x + r.x, panel.y + r.y + dy, r.w, r.h};
}
bool Vertical(TipSide s) noexcept { return s == TipSide::Bottom || s == TipSide::Top; }
}  // namespace

TeachingTip::~TeachingTip() { Detach(); }

// ---- 设置 ----
TeachingTip& TeachingTip::Target(lg::Control& target) {
    target_ = &target;
    if (open_) Retarget(false);
    return *this;
}
TeachingTip& TeachingTip::Title(std::wstring_view text) {
    title_ = std::wstring(text);
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::Text(std::wstring_view text) {
    text_ = std::wstring(text);
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::Icon(lg::Icon icon) {
    icon_ = icon;
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::Action(std::wstring_view label, std::function<void()> fn) {
    primary_ = std::wstring(label);
    primary_fn_ = std::move(fn);
    primary_run_.Set(primary_, 13.0f, type::kSemibold);
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::Secondary(std::wstring_view label, std::function<void()> fn) {
    secondary_ = std::wstring(label);
    secondary_fn_ = std::move(fn);
    secondary_run_.Set(secondary_, 13.0f, type::kMedium);
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::ShowClose(bool show) {
    show_close_ = show;
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::Step(int index, int count) {
    steps_ = std::max(0, count);
    step_ = std::clamp(index, 0, std::max(0, steps_ - 1));
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::Side(TipSide side) {
    side_ = side;
    if (open_) Retarget(false);
    return *this;
}
TeachingTip& TeachingTip::Width(float width) {
    width_ = std::max(200.0f, width);
    Repaint();
    return *this;
}
TeachingTip& TeachingTip::LightDismiss(bool on) {
    light_dismiss_ = on;
    return *this;
}
TeachingTip& TeachingTip::AccentColor(lg::Color color) {
    accent_ = color;
    Repaint();
    return *this;
}

// ---- 位置 ----
bool TeachingTip::TargetRect(lg::Rect& out) const {
    lg::Control* t = target_.Get();
    if (!t || !t->Visible() || t->HostOf() != HostOf()) return false;
    out = t->AbsoluteBounds();
    return true;
}

TipSide TeachingTip::ResolveSide(const lg::Rect& t, float h) const {
    if (side_ != TipSide::Auto) return side_;
    const lg::Rect b = host_ ? host_->AbsoluteBounds() : lg::Rect{t.x - 1e4f, t.y - 1e4f, 2e4f, 2e4f};
    const float reach = kBeadGap + kBead + kSideOffset;
    if (t.Bottom() + reach + h <= b.Bottom() - kEdge) return TipSide::Bottom;
    if (t.y - reach - h >= b.y + kEdge) return TipSide::Top;
    if (t.Right() + reach + width_ <= b.Right() - kEdge) return TipSide::Right;
    if (t.x - reach - width_ >= b.x + kEdge) return TipSide::Left;
    return TipSide::Bottom;
}

lg::Point TeachingTip::AnchorFor(const lg::Rect& t, TipSide side) const {
    const float o = kBeadGap + kBead * 0.5f;
    switch (side) {
    case TipSide::Top: return {t.x + t.w * 0.5f, t.y - o};
    case TipSide::Right: return {t.Right() + o, t.y + t.h * 0.5f};
    case TipSide::Left: return {t.x - o, t.y + t.h * 0.5f};
    default: return {t.x + t.w * 0.5f, t.Bottom() + o};
    }
}

void TeachingTip::Retarget(bool snap) {
    lg::Rect t;
    if (!TargetRect(t)) return;
    placed_side_ = ResolveSide(t, MakeLayout().h);
    const lg::Point a = AnchorFor(t, placed_side_);
    if (snap || MotionScale() <= 0.0f) {
        ax_.Snap(a.x);
        ay_.Snap(a.y);
    }
    Animate();
    Repaint();
}

TeachingTip::Layout TeachingTip::MakeLayout() const {
    Layout l;
    const float w = width_;
    float y = kPad;
    float tx = kPad;
    if (icon_ != lg::Icon::None) {
        l.icon = {kPad, y + (kHeadH - kIcon) * 0.5f, kIcon, kIcon};
        tx += kIcon + 10.0f;
    }
    const float right = show_close_ ? w - kPad - kCloseD - 6.0f : w - kPad;
    l.title = {tx, y, std::max(0.0f, right - tx), kHeadH};
    if (show_close_) l.close = {w - kPad - kCloseD + 6.0f, y + (kHeadH - kCloseD) * 0.5f, kCloseD, kCloseD};
    y += kHeadH;
    if (!text_.empty()) {
        y += 6.0f;
        l.body = {kPad, y, w - kPad * 2.0f, body_h_};
        y += body_h_;
    }
    const bool footer = !primary_.empty() || !secondary_.empty() || steps_ > 1;
    if (footer) {
        y += 14.0f;
        float x = w - kPad;
        auto pill = [&](const TextRun& run) {
            const float bw = std::max(64.0f, run.Size().w + kBtnPad * 2.0f);
            x -= bw;
            const lg::Rect r{x, y, bw, kBtnH};
            x -= kBtnGap;
            return r;
        };
        if (!primary_.empty()) l.primary = pill(primary_run_);
        if (!secondary_.empty()) l.secondary = pill(secondary_run_);
        l.dots_y = y + kBtnH * 0.5f;
        y += kBtnH;
    }
    l.h = y + kPad;
    return l;
}

TeachingTip::Frame TeachingTip::Geometry() const {
    Frame f;
    f.side = placed_side_;
    const float s = std::clamp(bead_.x, 0.0f, 1.2f);
    const float d = kBead * (0.2f + 0.8f * s);
    const lg::Point c{ax_.x, ay_.x};
    f.bead = CenterRect(c.x, c.y, d * 0.5f, d * 0.5f);
    const bool vert = Vertical(f.side);
    const float dir = (f.side == TipSide::Bottom || f.side == TipSide::Right) ? 1.0f : -1.0f;
    const float w = width_, h = std::max(ph_.x, 40.0f);
    const lg::Rect b = host_ ? host_->AbsoluteBounds() : lg::Rect{c.x - 1e4f, c.y - 1e4f, 2e4f, 2e4f};
    // 面板最终位置：沿主轴贴着珠子，另一轴以珠心居中、夹在宿主里。
    lg::Rect P{};
    if (vert) {
        P.x = std::clamp(c.x - w * 0.5f, b.x + kEdge, std::max(b.x + kEdge, b.Right() - kEdge - w));
        P.y = dir > 0.0f ? c.y + kBead * 0.5f + kSideOffset : c.y - kBead * 0.5f - kSideOffset - h;
    } else {
        P.y = std::clamp(c.y - h * 0.5f, b.y + kEdge, std::max(b.y + kEdge, b.Bottom() - kEdge - h));
        P.x = dir > 0.0f ? c.x + kBead * 0.5f + kSideOffset : c.x - kBead * 0.5f - kSideOffset - w;
    }
    P.w = w;
    P.h = h;
    f.panel = P;
    // 流出：远边领先、近边跟着（主轴），另一轴从珠子宽度张到面板宽度。
    const float lead = lead_.x, follow = follow_.x;
    const float settle = kit::Smooth(0.2f, 0.85f, follow);
    const float bridge = kit::Lerp(1.0f, kKeep, settle);           // 展开后细颈保留大半
    const float main_c = vert ? c.y : c.x;
    const float edge = main_c + dir * kBead * 0.5f;
    const float pnear = vert ? (dir > 0.0f ? P.y : P.Bottom()) : (dir > 0.0f ? P.x : P.Right());
    const float pfar = vert ? (dir > 0.0f ? P.Bottom() : P.y) : (dir > 0.0f ? P.Right() : P.x);
    float near_m = kit::Lerp(edge - dir * kBead * 0.35f, pnear, std::clamp(follow, -0.05f, 1.05f));
    float far_m = kit::Lerp(edge - dir * kBead * 0.2f, pfar, lead);
    if (dir * (far_m - near_m) < 1.0f) far_m = near_m + dir;
    const float reach = dir * (far_m - edge);
    f.out = kit::Smooth(0.0f, 48.0f, reach);
    const float cross_c = vert ? kit::Lerp(c.x, P.x + P.w * 0.5f, kit::Saturate(follow))
                               : kit::Lerp(c.y, P.y + P.h * 0.5f, kit::Saturate(follow));
    const float cross_h = std::max(kit::Lerp(kBead * 0.4f, (vert ? P.w : P.h) * 0.5f, lead), 0.5f);
    const float main_h = std::max(std::fabs(far_m - near_m) * 0.5f, 0.5f);
    const float main_mid = (near_m + far_m) * 0.5f;
    f.blob = vert ? CenterRect(cross_c, main_mid, cross_h, main_h) : CenterRect(main_mid, cross_c, main_h, cross_h);
    f.blob_r = std::min({kit::Lerp(kPanelR * 1.5f, kPanelR, settle), cross_h, main_h});
    f.k = std::max(kNeck * bridge * kit::Smooth(-4.0f, 14.0f, reach) * kit::Smooth(0.15f, 0.6f, s), 0.05f);
    // 细颈只在珠子附近（竖直方向时按 x 收窄；水平方向没有 y 版的颈，融合半径处处相同，面板离珠子远的角不受影响）。
    f.neck_x = c.x;
    f.neck_w = vert ? kBead * kit::Lerp(1.4f, 2.2f, bridge) : 0.0f;
    f.content = kit::Smooth(0.55f, 1.0f, std::min(lead, follow));
    return f;
}

TeachingTip::Part TeachingTip::PartAt(lg::Point p) const {
    if (!open_) return Part::None;
    const Frame f = Geometry();
    if (!In(f.panel, p)) return Part::None;
    const Layout l = MakeLayout();
    auto hit = [&](const lg::Rect& r, float slop) { return r.w > 0.0f && In(Offset(r, f.panel).Inset(-slop, -slop), p); };
    if (show_close_ && hit(l.close, 4.0f)) return Part::Close;
    if (!primary_.empty() && hit(l.primary, 0.0f)) return Part::Primary;
    if (!secondary_.empty() && hit(l.secondary, 0.0f)) return Part::Secondary;
    return Part::Panel;
}

// ---- 打开 / 关上 ----
void TeachingTip::Attach() {
    if (attached_) return;
    host_ = FindGlassHost(*this);
    if (!host_) return;
    host_->AttachTop(*this);
    attached_ = true;
}

void TeachingTip::Detach() {
    if (!attached_) return;
    attached_ = false;
    if (host_) host_->DetachTop(*this);
}

void TeachingTip::Repaint() {
    if (attached_ && host_) {
        host_->RepaintTop();
        Animate();
    }
}

void TeachingTip::Open() {
    lg::Rect t;
    if (open_ || !Enabled() || !TargetRect(t)) return;
    const bool was_attached = attached_;
    Attach();
    if (!attached_) return;
    open_ = true;
    if (!was_attached) {
        // 从头开始：珠子在目标边上凝出，面板高度先按估计值，Prepare 后更正。
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        bead_.Snap(0.0f);
        ph_.Snap(MakeLayout().h);
        Retarget(true);
    } else {
        Retarget(false);
    }
    if (MotionScale() <= 0.0f) {
        lead_.Snap(1.0f);
        follow_.Snap(1.0f);
        bead_.Snap(1.0f);
    }
    if (!HasFocus()) Focus();
    Animate();
    Repaint();
}

void TeachingTip::Close() {
    if (!open_) return;
    open_ = false;
    hot_ = down_ = Part::None;
    if (MotionScale() <= 0.0f) {
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        bead_.Snap(0.0f);
        Detach();
    }
    Animate();
    Repaint();
    if (close_) close_();
}

void TeachingTip::Press(Part part) {
    if (part == Part::Close) {
        Close();
    } else if (part == Part::Primary) {
        // 先拷一份：回调里常会重设 Action（分步引导的“下一步”），不能在执行中销毁自己。
        if (auto fn = primary_fn_) fn();
        else Close();
    } else if (part == Part::Secondary) {
        if (auto fn = secondary_fn_) fn();
        else Close();
    }
}

// ---- 输入 ----
bool TeachingTip::OnKey(uint32_t vk) {
    if (!open_) return false;
    if (vk == kVkEscape) {
        Close();
        return true;
    }
    if (vk == kVkReturn && !primary_.empty()) {
        Press(Part::Primary);
        return true;
    }
    return false;
}

bool TeachingTip::CapturesTop(lg::Point p) const {
    if (!attached_ || !open_) return false;
    return light_dismiss_ || In(Geometry().panel.Inset(-2.0f, -2.0f), p);
}

void TeachingTip::TopMouseDown(lg::Point p, uint32_t) {
    const Part part = PartAt(p);
    if (part == Part::None) {
        if (light_dismiss_) Close();
        return;
    }
    // 按在气泡上：焦点留在气泡（Enter / Esc 仍归它；“下一步”换目标时不会 Open 第二次）。
    if (!HasFocus()) Focus();
    down_ = part == Part::Panel ? Part::None : part;
    Animate();
    Repaint();
}

void TeachingTip::TopMouseMove(lg::Point p, uint32_t) {
    const Part part = PartAt(p);
    const Part h = part == Part::Panel ? Part::None : part;
    if (h != hot_) {
        hot_ = h;
        Repaint();
    }
}

void TeachingTip::TopMouseUp(lg::Point p, uint32_t) {
    const Part was = down_;
    down_ = Part::None;
    Animate();
    Repaint();
    if (was != Part::None && PartAt(p) == was) Press(was);
}

void TeachingTip::TopMouseLeave() {
    hot_ = down_ = Part::None;
    Repaint();
}

lg::CursorShape TeachingTip::TopCursor(lg::Point p) const {
    const Part part = PartAt(p);
    return part == Part::Close || part == Part::Primary || part == Part::Secondary ? lg::CursorShape::Hand
                                                                                   : lg::CursorShape::Arrow;
}

// ---- 动画 ----
bool TeachingTip::TickMotion(float dt) {
    bool moving = GlassOf<TeachingTip>::TickMotion(dt);
    if (!attached_) return moving;
    const bool still = MotionScale() <= 0.0f;
    const float open_t = open_ ? 1.0f : 0.0f;
    // 珠子先凝出、最后化掉：关上时等面板差不多回到珠子里再走。
    const float bead_t = open_ || lead_.x > 0.12f ? 1.0f : 0.0f;
    lg::Rect t;
    const bool has_target = TargetRect(t);
    const lg::Point a = has_target ? AnchorFor(t, placed_side_) : lg::Point{ax_.x, ay_.x};
    const float h = MakeLayout().h;
    if (still) {
        lead_.Snap(open_t);
        follow_.Snap(open_t);
        bead_.Snap(bead_t);
        ax_.Snap(a.x);
        ay_.Snap(a.y);
        ph_.Snap(h);
        press_primary_.Snap(down_ == Part::Primary ? 1.0f : 0.0f);
        press_secondary_.Snap(down_ == Part::Secondary ? 1.0f : 0.0f);
    } else {
        moving = lead_.Step(open_t, open_ ? kLeadOpen : kLeadClose, dt) || moving;
        moving = follow_.Step(open_t, open_ ? kFollowOpen : kFollowClose, dt) || moving;
        moving = bead_.Step(bead_t, bead_t > 0.5f ? kBeadIn : kBeadOut, dt) || moving;
        moving = ax_.Step(a.x, kTravel, dt) || moving;
        moving = ay_.Step(a.y, kTravel, dt) || moving;
        moving = ph_.Step(h, kHeight, dt) || moving;
        moving = press_primary_.Step(down_ == Part::Primary ? 1.0f : 0.0f, kBtnPress, dt) || moving;
        moving = press_secondary_.Step(down_ == Part::Secondary ? 1.0f : 0.0f, kBtnPress, dt) || moving;
    }
    if (!open_ && lead_.x < 0.003f && follow_.x < 0.003f && bead_.x < 0.01f && std::fabs(lead_.v) < 0.05f) {
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        bead_.Snap(0.0f);
        if (host_) host_->RepaintTop();
        Detach();
        return false;
    }
    if (host_) host_->RepaintTop();
    return moving;
}

// ---- 绘制 ----
// 强调色实色玻璃（珠子 / 主按钮）：同 ColorPicker 的色珠，可与一个邻居融合。
void TeachingTip::PaintTinted(lg::Painter& painter, const lg::Theme& theme, const lg::Rect& r, lg::Color color,
                              float rest_h, float press, float alpha, const GlassShape* neighbor, float k,
                              float neck_x, float neck_w) {
    const bool dark = IsDarkTheme(theme);
    const float rad = std::min(r.w, r.h) * 0.5f;
    GlassPaint g;
    g.shape = {r, rad};
    g.material = ResolveMaterial();
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = true;
    g.material.color = color;
    g.rest_height = rest_h;
    g.press = press;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = alpha;
    painter.FillRoundedRect(r, rad, Fade(color, alpha));   // 实色底：玻璃只加光，不洗白
    FillLight(g, r, dark);
    {
        kit::LayerLook look;
        const lg::Material& m = g.material;
        look.tint = m.tint;
        look.refraction = m.refraction;
        look.dispersion = m.dispersion;
        look.magnify = m.magnify;
        look.light = m.light;
        look.shadow = m.shadow;
        look.clear_blur = m.clear_blur;
        look.clear_blur_edge = m.clear_blur_edge;
        g.has_lens = true;
        g.lens = kit::LayerLens(g.rest_height, g.press, look);
    }
    if (neighbor) {
        g.neighbors = neighbor;
        g.neighbor_count = 1;
        g.smooth_k = k;
        g.neck_x = neck_x;
        g.neck_w = neck_w;
    }
    PaintGlass(painter, *this, g);
}

void TeachingTip::PaintContent(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare) {
    const float ca = f.content;
    if (ca <= 0.003f) return;
    const bool dark = IsDarkTheme(theme);
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.95f} : neutral::k900;
    const lg::Color body = dark ? lg::Color{1, 1, 1, 0.72f} : neutral::k700;
    const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.45f} : neutral::k500;
    const lg::Color back = dark ? lg::Color{0.10f, 0.10f, 0.12f, 1} : lg::Color{0.97f, 0.97f, 0.98f, 1};
    const lg::Color white{1, 1, 1, 1};
    const Layout l = MakeLayout();
    const float dir = (f.side == TipSide::Bottom || f.side == TipSide::Right) ? 1.0f : -1.0f;
    const float dy = Vertical(f.side) ? -dir * 8.0f * (1.0f - ca) : 0.0f;
    const lg::Rect& P = f.panel;
    if (prepare) painter.PrepareRoundedClip(f.blob, f.blob_r);
    else painter.PushRoundedClip(f.blob, f.blob_r);
    // 标题
    title_run_.Set(title_, 15.0f, type::kSemibold);
    {
        const lg::Rect r = Offset(l.title, P, dy);
        const lg::Point at{r.x, r.y + (r.h - title_run_.Size().h) * 0.5f};
        if (prepare) {
            title_run_.Prepare(painter, at, Fade(ink, ca), back);
        } else {
            painter.PushClip(r);
            title_run_.Draw(painter, at, Fade(ink, ca), back);
            painter.PopClip();
        }
    }
    // 按钮文字
    auto button_text = [&](TextRun& run, const lg::Rect& local, float press, lg::Color tc, lg::Color bg) {
        if (local.w <= 0.0f) return;
        const lg::Rect r = Offset(local, P, dy);
        const lg::Point c{r.x + r.w * 0.5f, r.y + r.h * 0.5f};
        const float k = 1.0f - 0.04f * kit::Saturate(press);
        painter.PushScale(c, k, k);
        const lg::Point at = run.CenterIn(r);
        if (prepare) run.Prepare(painter, at, tc, bg);
        else run.Draw(painter, at, tc, bg);
        painter.PopTransform();
    };
    if (!prepare) {
        if (icon_ != lg::Icon::None) DrawIcon(painter, icon_, Offset(l.icon, P, dy), Fade(accent, ca));
        if (show_close_) {
            const lg::Rect r = Offset(l.close, P, dy);
            if (hot_ == Part::Close || down_ == Part::Close) {
                const lg::Color hover = dark ? lg::Color{1, 1, 1, 0.10f} : lg::Color{0.10f, 0.14f, 0.24f, 0.07f};
                painter.FillRoundedRect(r, r.h * 0.5f, Fade(hover, ca * (down_ == Part::Close ? 1.6f : 1.0f)));
            }
            DrawIcon(painter, lg::Icon::KitClose, r.Inset(6.0f, 6.0f), Fade(muted, ca), 2.0f);
        }
        if (!text_.empty())
            painter.DrawTextWrapped(text_, Offset(l.body, P, dy), lg::TextRole::Body, Fade(body, ca));
        // 步点：当前步是强调色小胶囊
        if (steps_ > 1) {
            float x = P.x + kPad;
            const float y = P.y + l.dots_y + dy;
            for (int i = 0; i < steps_; ++i) {
                const float w = i == step_ ? 16.0f : 6.0f;
                const lg::Color c = i == step_ ? accent : (dark ? lg::Color{1, 1, 1, 0.22f} : lg::Color{0.10f, 0.14f, 0.24f, 0.18f});
                painter.FillRoundedRect({x, y - 3.0f, w, 6.0f}, 3.0f, Fade(c, ca));
                x += w + 5.0f;
            }
        }
        // 次要按钮：淡墨底 + 内高光（亮页白底上白色看不见）
        if (!secondary_.empty()) {
            const lg::Rect r0 = Offset(l.secondary, P, dy);
            const float k = 1.0f - 0.04f * kit::Saturate(press_secondary_.x);
            const lg::Rect r = ScaleRect(r0, k, k);
            const float hot = hot_ == Part::Secondary ? 1.0f : 0.0f;
            const lg::Color fill = dark ? lg::Color{1, 1, 1, 0.08f + 0.05f * hot} : lg::Color{0.10f, 0.14f, 0.24f, 0.06f + 0.04f * hot};
            painter.FillRoundedRect(r, r.h * 0.5f, Fade(fill, ca));
            painter.DrawInnerLight(r, r.h * 0.5f, Fade(dark ? lg::Color{1, 1, 1, 0.10f} : lg::Color{1, 1, 1, 0.9f}, ca),
                                   Fade(dark ? lg::Color{0, 0, 0, 0.3f} : lg::Color{0.10f, 0.14f, 0.24f, 0.06f}, ca));
        }
        // 主按钮：强调色实色玻璃
        if (!primary_.empty()) {
            const lg::Rect r0 = Offset(l.primary, P, dy);
            const float k = 1.0f - 0.04f * kit::Saturate(press_primary_.x) + (hot_ == Part::Primary ? 0.02f : 0.0f);
            const lg::Rect r = ScaleRect(r0, k, k);
            PaintTinted(painter, theme, r, accent, kBtnH, press_primary_.x, ca);
        }
    }
    primary_run_.Set(primary_, 13.0f, type::kSemibold);
    secondary_run_.Set(secondary_, 13.0f, type::kMedium);
    button_text(secondary_run_, l.secondary, press_secondary_.x, Fade(ink, ca), back);
    button_text(primary_run_, l.primary, press_primary_.x, Fade(white, ca), accent);
    if (!prepare) painter.PopRoundedClip();
}

void TeachingTip::PrepareTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!attached_) return;
    // 正文换行高度只有拿到 painter 才能量；变了就让面板高度弹过去。
    primary_run_.Set(primary_, 13.0f, type::kSemibold);
    secondary_run_.Set(secondary_, 13.0f, type::kMedium);
    const float bh = text_.empty() ? 0.0f : painter.MeasureTextWrapped(text_, lg::TextRole::Body, width_ - kPad * 2.0f);
    if (std::fabs(bh - body_h_) > 0.5f) {
        body_h_ = bh;
        if (lead_.x < 0.02f) ph_.Snap(MakeLayout().h);
        Animate();
    }
    PaintContent(painter, theme, Geometry(), true);
}

void TeachingTip::DrawTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!attached_) return;
    // 目标在静止时被重新布局（窗口缩放、滚动）：让珠子弹过去。
    if (open_) {
        lg::Rect t;
        if (TargetRect(t)) {
            const lg::Point a = AnchorFor(t, placed_side_);
            if (std::fabs(a.x - ax_.x) > 0.5f || std::fabs(a.y - ay_.x) > 0.5f) Animate();
        }
    }
    const Frame f = Geometry();
    const bool dark = IsDarkTheme(theme);
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const bool blob = f.out > 0.0f && (lead_.x > 0.004f || open_);
    const bool fused = blob && f.k > 0.06f;
    if (blob) {
        if (dark) {
            DrawBoxShadow(painter, f.blob, f.blob_r, 22.0f, 55.0f, {0, 0, 0, 0.34f * f.out});
        } else {
            DrawBoxShadow(painter, f.blob, f.blob_r, 18.0f, 44.0f, {0, 0, 0, 0.10f * f.out});
            DrawBoxShadow(painter, f.blob, f.blob_r, 3.0f, 10.0f, {0, 0, 0, 0.04f * f.out});
        }
    }
    // 三遍：① 珠子与面板互为邻居各画一遍融合体（smooth-min，两块须给同样的 k / 颈部）——融合的玻璃会盖住邻居，
    // 所以先画珠子、再画磨砂面板，细颈与面板都是磨砂；③ 最后把强调色珠子单独补在颈的尽头。
    const float bead_a = kit::Smooth(0.0f, 0.35f, bead_.x);
    const GlassShape blob_shape{f.blob, f.blob_r};
    const GlassShape bead_shape{f.bead, std::min(f.bead.w, f.bead.h) * 0.5f};
    if (bead_.x > 0.01f && fused)
        PaintTinted(painter, theme, f.bead, accent, kBead * 2.0f, 0.0f, bead_a, &blob_shape, f.k, f.neck_x, f.neck_w);
    if (blob)
        pane::Paint(painter, *this, f.blob, f.blob_r, 1.0f, dark, Surface(theme), ResolveMaterial(), 48.0f, nullptr, 0,
                    nullptr, fused ? &bead_shape : nullptr, fused ? f.k : 0.0f, f.neck_x, f.neck_w);
    if (bead_.x > 0.01f) PaintTinted(painter, theme, f.bead, accent, kBead * 2.0f, 0.0f, bead_a);
    PaintContent(painter, theme, f, false);
}

}  // namespace lg
