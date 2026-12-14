// progress.cpp —— 液态进度条（静止是实色，涨的时候边沿才凝出玻璃珠）与玻璃水珠转圈。
#include "lg/Progress.h"
#include "lg/Type.h"
#include "cap_glass.h"
#include "crest.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace lg {

namespace {
constexpr float kHeader = 24.0f;     // 标题行（与 Slider 一致）
constexpr float kTrackH = 6.0f;
constexpr float kBeadW = 22.0f, kBeadH = 14.0f;
constexpr float kSweep = 1.6f;        // 不确定：一遍（s）
constexpr float kLag = 0.22f;         // 不确定：尾巴比头晚出发的那段相位（中段拉长、两端收拢）
constexpr kit::SpringParam kFill{12.0f, 1.0f};
constexpr float kStretchPerSpeed = 0.9f;   // 每（轨道宽/s）拉长的比例
constexpr float kStretchMax = 0.45f;
constexpr float kBeadShowSpeed = 0.30f;   // 速度（轨道宽/s）到这里珠子完全凝出
constexpr float kCrestTime = 1.05f;   // 达成波一遍（s）
constexpr float kGlowTime = 0.5f;     // 波过后的柔光（s）

float Smooth(float e0, float e1, float x) noexcept {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}

float EaseInOut(float t) noexcept { return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f; }

}  // namespace

// ---------------------------------------------------------------- Progress

Progress::Progress(float value) : value_(std::clamp(value, 0.0f, 1.0f)) {
    shown_.Snap(value_);
    armed_ = value_ < 1.0f;
}

Progress& Progress::Value(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    if (value == value_) return *this;
    value_ = value;
    if (value_ < 1.0f) {
        armed_ = true;
        crest_ = -1.0f;   // 波没放完就退回去：收掉
    }
    Animate();
    Invalidate();
    return *this;
}

Progress& Progress::Indeterminate(bool on) {
    if (on == indeterminate_) return *this;
    indeterminate_ = on;
    phase_ = 0.0f;
    Animate();
    Invalidate();
    return *this;
}

Progress& Progress::Label(std::wstring_view text) {
    label_ = std::wstring(text);
    RelayoutParent();
    return *this;
}

Progress& Progress::ShowValue(bool show) {
    show_value_ = show;
    Invalidate();
    return *this;
}

Progress& Progress::Width(float w) {
    width_ = std::max(40.0f, w);
    RelayoutParent();
    return *this;
}

Progress& Progress::CompleteWave(bool on) {
    wave_on_ = on;
    if (!on) crest_ = -1.0f;
    Invalidate();
    return *this;
}

Progress& Progress::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

lg::Size Progress::Measure(lg::Size available, const lg::Theme&) {
    const float head = label_.empty() && !show_value_ ? 0.0f : kHeader;
    float w = width_;
    if (available.w > 0.0f && available.w < 1e5f) w = std::min(w, available.w);
    // 珠子按住时会膨胀，竖向留出余量。
    return {w, head + kBeadH * 1.3f + 4.0f};
}

lg::Rect Progress::Track() const {
    const float head = label_.empty() && !show_value_ ? 0.0f : kHeader;
    const float bead_room = kBeadW * 0.5f;   // 珠子在两端不出界
    const float cy = absolute_.y + head + (absolute_.h - head) * 0.5f;
    return {absolute_.x + bead_room * 0.5f, cy - kTrackH * 0.5f, std::max(0.0f, absolute_.w - bead_room), kTrackH};
}

void Progress::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (label_.empty() && !show_value_) return;
    label_run_.Set(label_, type::kCaption, type::kMedium);
    const bool numeric = show_value_ && !indeterminate_;
    if (numeric) value_run_.Set(std::to_wstring(static_cast<int>(std::lround(value_ * 100.0f))) + L"%", type::kCaption, type::kMedium);
    const lg::Rect row{absolute_.x + 4.0f, absolute_.y, std::max(0.0f, absolute_.w - 8.0f), kHeader};
    lg::Color ink = IsDarkTheme(theme) ? lg::Color{1, 1, 1, 1} : neutral::k900;
    lg::Color muted = neutral::k500;
    if (!Enabled()) {
        ink.a *= 0.4f;
        muted.a *= 0.4f;
    }
    const lg::Color back = Surface(theme);
    if (!label_.empty()) {
        const lg::Point at{row.x, row.y + (row.h - label_run_.Size().h) * 0.5f};
        if (prepare) label_run_.Prepare(painter, at, ink, back);
        else label_run_.Draw(painter, at, ink, back);
    }
    if (numeric) {
        const lg::Point at{row.Right() - value_run_.Size().w, row.y + (row.h - value_run_.Size().h) * 0.5f};
        if (prepare) value_run_.Prepare(painter, at, muted, back);
        else value_run_.Draw(painter, at, muted, back);
    }
}

void Progress::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintText(painter, theme, true); }

void Progress::Draw(lg::Painter& painter, const lg::Theme& theme) {
    PaintText(painter, theme, false);
    if (indeterminate_) {
        drawn_ = true;
        Animate();
    }
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Rect track = Track();
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color well = dark ? lg::Color{1, 1, 1, 0.06f} : lg::Color{0, 0, 0, 0.055f};
    const float r = kTrackH * 0.5f;

    // 蓝色那一段：[a, b]（0..1）。
    float a = 0.0f, b = std::clamp(shown_.x, 0.0f, 1.0f);
    if (indeterminate_) {
        // 不确定：没有珠子（珠子 = 可拖的把手，不确定状态没有“位置”可言）。一段液体流过凹槽：
        // 头先走、尾巴晚 kLag 出发，同一条缓动 → 从左端涌出、中段被拉长、到右端收拢消失。
        const float head = EaseInOut(std::clamp(phase_ / (1.0f - kLag), 0.0f, 1.0f));
        const float tail = EaseInOut(std::clamp((phase_ - kLag) / (1.0f - kLag), 0.0f, 1.0f));
        a = std::clamp(-0.04f + tail * 1.08f, 0.0f, 1.0f);
        b = std::clamp(-0.04f + head * 1.08f, 0.0f, 1.0f);
    }
    const lg::Rect fill{track.x + a * track.w, track.y, std::max(0.0f, (b - a) * track.w), track.h};

    GlassOverlay layers[3];
    int n = 0;
    // 不压裁剪：两段都是同半径圆角矩形，天然落在轨道内。
    painter.FillRoundedRect(track, r, WithAlpha(well, alpha));
    // 凹槽：上壁背光、下壁受光（Divider 刻痕同一语言），读成刻进玻璃的槽而不是一条平涂的灰。
    painter.DrawInnerLight(track, r, lg::Color{0, 0, 0, (dark ? 0.24f : 0.07f) * alpha},
                           lg::Color{1, 1, 1, (dark ? 0.06f : 0.6f) * alpha});
    layers[n++] = {OverlayKind::Rect, track, r, well};
    if (fill.w > 0.1f) {
        // 液体比轨道窄的时候（刚涌出 / 快收拢）半径跟着缩，保持是一颗胶囊而不是被压扁的方块。
        const float fr = std::min(r, fill.w * 0.5f);
        // 液柱上亮下饱和，液面一道贴着圆角的月牙高光：读成凹槽里的液体，而不是一块平涂。
        // 不在液柱内另画一根直线段，否则会像一条浮着的横线。
        const float lift = dark ? 0.2f : 0.28f;
        const lg::Color top{accent.r + (1 - accent.r) * lift, accent.g + (1 - accent.g) * lift,
                            accent.b + (1 - accent.b) * lift, accent.a};
        painter.FillRoundedRectLinear(fill, fr, WithAlpha(top, alpha), WithAlpha(accent, alpha));
        if (fill.w > track.h) painter.DrawInnerLight(fill, fr, lg::Color{1, 1, 1, 0.42f * alpha}, lg::Color{0, 0, 0, 0});
        layers[n++] = {OverlayKind::Rect, fill, fr, accent};
    }
    if (indeterminate_) return;

    // 达成波：色带画在液柱上（按液柱的圆角裁），液柱的月牙高光压在色带上面重画一遍。
    const crest::Palette pal = crest::From(accent);
    const float crest_len = std::max(64.0f, track.w * 0.55f);
    const bool waving = crest_ >= 0.0f && fill.w > 0.1f;
    const float front = waving ? track.x + (track.w + crest_len) * crest::EaseInOut(crest_) : 0.0f;
    if (waving) {
        const float fr = std::min(r, fill.w * 0.5f);
        crest::Band(painter, fill, fr, front, crest_len, pal, alpha);
        if (fill.w > track.h) painter.DrawInnerLight(fill, fr, lg::Color{1, 1, 1, 0.42f * alpha}, lg::Color{0, 0, 0, 0});
        // 透镜里看到的色带：取波前后面最亮的那一截
        const float l0 = std::max(fill.x, front - crest_len * 0.32f), l1 = std::min(fill.Right(), front);
        if (l1 - l0 > 1.0f && n < 3) layers[n++] = {OverlayKind::Rect, {l0, track.y, l1 - l0, track.h}, r, pal.light};
    }
    if (glow_ > 0.0f) {
        const float p = 1.0f - glow_;
        painter.DrawGlow(track, r, WithAlpha(pal.light, 0.5f * glow_ * alpha), 0.6f + 0.8f * p);
    }

    // 确定：静止时就是实色（进度条不能拖，不该挂把手）；值在涨时，前沿才凝出一颗玻璃珠把蓝色边沿弯折，
    // 速度越快越大、越拉长，弹簧停下时珠子缩小、淡掉 —— 跟网站控件“按住才变玻璃”同一个语法。
    const float speed = std::fabs(shown_.v);
    // 达成波时珠子骑在波前（起步凝出、落定前化掉），按波速拉长一点。
    const float ride = waving ? Smooth(0.0f, 0.16f, crest_) * (1.0f - Smooth(0.72f, 0.96f, crest_)) : 0.0f;
    const bool riding = ride > Smooth(0.02f, kBeadShowSpeed, speed);
    const float show = riding ? ride : Smooth(0.02f, kBeadShowSpeed, speed);
    if (show <= 0.01f || b <= 0.0005f) return;
    const float st = riding ? 0.22f * ride : std::min(kStretchMax, speed * kStretchPerSpeed);
    const float grow = 0.55f + 0.45f * show;
    cap::Spec s;
    const float bead_x = riding ? std::clamp(front - crest_len * 0.06f, track.x, track.Right()) : track.x + b * track.w;
    s.center = {bead_x, track.y + track.h * 0.5f};
    s.w = kBeadW * grow * (1.0f + st);
    s.h = kBeadH * grow / std::sqrt(1.0f + st);
    s.press = 0.0f;
    s.alpha = alpha * show;
    s.dark = dark;
    s.surface = Surface(theme);
    s.material = ResolveMaterial();
    s.overlays = layers;
    s.overlay_count = n;
    GlassPaint tmp;
    FillLight(tmp, {s.center.x - s.w * 0.5f, s.center.y - s.h * 0.5f, s.w, s.h}, dark);
    s.light = &tmp.light;
    cap::Paint(painter, *this, s);
}

bool Progress::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    if (still) shown_.Snap(value_);
    else moving = shown_.Step(value_, kFill, dt) || moving;
    // 达成波：涨满（值到 1、液柱也到了）的那一刻放一遍；减少动态 / 关掉时不放。
    if (armed_ && value_ >= 1.0f && !indeterminate_) {
        if (still || !wave_on_) armed_ = false;
        else if (shown_.x >= 0.985f) {
            armed_ = false;
            crest_ = 0.0f;
        }
    }
    if (crest_ >= 0.0f) {
        crest_ += dt / kCrestTime;
        if (crest_ >= 1.0f) {
            crest_ = -1.0f;
            glow_ = 1.0f;
        }
        Invalidate();
        moving = true;
    } else if (glow_ > 0.0f) {
        glow_ = std::max(0.0f, glow_ - dt / kGlowTime);
        Invalidate();
        moving = true;
    }
    const bool drawn = drawn_;
    drawn_ = false;
    if (indeterminate_ && drawn && Visible()) {
        // 一遍 = 液体从左端涌出、流到右端收拢；减少动态时放慢到 3 倍。
        const float period = still ? kSweep * 3.0f : kSweep;
        phase_ += dt / period;
        if (phase_ >= 1.0f) phase_ -= std::floor(phase_);
        moving = true;
    }
    return moving;
}

// ---------------------------------------------------------------- Spinner

Spinner& Spinner::SizeClass(SpinnerSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

Spinner& Spinner::Color(lg::Color color) {
    color_ = color;
    Invalidate();
    return *this;
}

float Spinner::Side() const noexcept {
    return size_ == SpinnerSize::Small ? 16.0f : (size_ == SpinnerSize::Large ? 32.0f : 24.0f);
}

lg::Size Spinner::Measure(lg::Size, const lg::Theme&) {
    const float s = Side() + 4.0f;
    return {s, s};
}

void Spinner::Draw(lg::Painter& painter, const lg::Theme& theme) {
    // 只在真正画出来时转：滚出视口 / 隐藏后下一拍就停钟（零静止开销），回来时由这里重新起钟。
    drawn_ = true;
    Animate();
    const bool dark = IsDarkTheme(theme);
    const float side = Side();
    const lg::Point c{absolute_.x + absolute_.w * 0.5f, absolute_.y + absolute_.h * 0.5f};
    lg::Color ink = color_.a > 0.0f ? color_ : (dark ? lg::Color{1, 1, 1, 1} : neutral::k900);
    if (!Enabled()) ink.a *= 0.4f;

    // 每颗点自己就是一滴清透玻璃：玻璃下面压着一颗墨点（玻璃把墨点的边沿弯折、给它一圈亮边和投影），
    // 没有整片盖住的大圆盘。领头那滴最饱满、墨最浓，后面的水珠一颗颗缩小变淡 —— 像一串被甩开的液滴。
    constexpr int kDots = 8;
    const float ring = side * 0.36f;
    const float bead = std::max(3.5f, side * 0.30f);   // 领头水珠直径
    const float head = turn_ * kDots;
    const lg::Color surface = Surface(theme);
    const lg::Material material = ResolveMaterial();
    const float alpha = Enabled() ? 1.0f : 0.4f;
    // 从最淡的画到领头：领头那滴压在邻居上面。
    int order[kDots];
    float behind_of[kDots];
    for (int i = 0; i < kDots; ++i) {
        float behind = head - static_cast<float>(i);
        behind -= std::floor(behind / kDots) * kDots;   // 0..8：落后领头几颗
        behind_of[i] = behind;
        order[i] = i;
    }
    std::sort(order, order + kDots, [&](int l, int r) { return behind_of[l] > behind_of[r]; });
    for (int k = 0; k < kDots; ++k) {
        const int i = order[k];
        const float w = std::pow(1.0f - behind_of[i] / kDots, 1.6f);   // 1 = 领头
        const float ang = (static_cast<float>(i) / kDots) * 2.0f * std::numbers::pi_v<float> - std::numbers::pi_v<float> * 0.5f;
        const lg::Point p{c.x + std::cos(ang) * ring, c.y + std::sin(ang) * ring};
        const float d = bead * (0.55f + 0.45f * w);
        const float core = d * 0.80f;   // 墨点几乎撑满水珠：玻璃只留一圈弯折的边，读成一滴墨水而不是眼珠
        const lg::Rect cr{p.x - core * 0.5f, p.y - core * 0.5f, core, core};
        const lg::Color col = WithAlpha(ink, 0.18f + 0.82f * w);
        painter.FillRoundedRect(cr, core * 0.5f, col);
        const GlassOverlay layer{OverlayKind::Rect, cr, core * 0.5f, col};
        cap::Spec s;
        s.center = p;
        s.w = s.h = d;
        s.press = 0.0f;
        s.alpha = alpha * (0.55f + 0.45f * w);
        s.dark = dark;
        s.surface = surface;
        s.material = material;
        s.overlays = &layer;
        s.overlay_count = 1;
        cap::Paint(painter, *this, s);
    }
}

bool Spinner::TickMotion(float dt) {
    GlassOf::TickMotion(dt);
    const bool drawn = drawn_;
    drawn_ = false;
    if (!drawn || !Visible()) return false;
    // 减少动态：放慢到 3 倍（转圈表示“在忙”，不能完全停）。
    const float period = MotionScale() <= 0.0f ? 2.7f : 0.9f;
    turn_ += dt / period;
    turn_ -= std::floor(turn_);
    return true;
}

}  // namespace lg
