// avatar.cpp —— 玻璃头像：彩色圆盘上盖一颗清透玻璃珠；头像组是一串互相融住的水珠，指针进入时被拨开。
#include "lg/Avatar.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace lg {

namespace {
constexpr kit::SpringParam kSwell{16.0f, 0.62f};
constexpr kit::SpringParam kSpreadIn{13.0f, 0.66f};
constexpr kit::SpringParam kSpreadOut{11.0f, 0.86f};
constexpr float kHoverSwell = 0.06f;
constexpr float kGroupSwell = 0.10f;
constexpr float kOverlap = 0.70f;      // 叠住时的步距 = 直径 × 0.7
constexpr float kSpreadGap = 6.0f;     // 拨开后的间隙
constexpr float kBeadTint = 0.06f;

lg::Color Hex(uint32_t v) noexcept {
    return {((v >> 16) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f, 1.0f};
}

lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {kit::Lerp(a.r, b.r, t), kit::Lerp(a.g, b.g, t), kit::Lerp(a.b, b.b, t), kit::Lerp(a.a, b.a, t)};
}

lg::Color StatusColor(AvatarStatus s) noexcept {
    switch (s) {
    case AvatarStatus::Online: return Hex(0x22C55E);
    case AvatarStatus::Busy: return Hex(0xEF4444);
    case AvatarStatus::Away: return Hex(0xF59E0B);
    default: return {};
    }
}

float FontFor(float d) noexcept { return std::round(d * 0.38f); }

// 状态点：一圈页面底色 + 一颗带高光的小珠子（太小，不走折射）。
void PaintStatus(lg::Painter& painter, lg::Point center, float d, AvatarStatus s, lg::Color surface, float alpha) {
    if (s == AvatarStatus::None) return;
    const float r = std::max(3.5f, d * 0.13f);
    const float off = d * 0.5f * 0.7071f;
    const lg::Point c{center.x + off, center.y + off};
    lg::Color ring = surface;
    ring.a = (ring.a <= 0.0f ? 1.0f : ring.a) * alpha;
    painter.FillRoundedRect(CenterRect(c.x, c.y, r + 2.0f, r + 2.0f), r + 2.0f, ring);
    lg::Color base = StatusColor(s);
    base.a *= alpha;
    const lg::Rect b = CenterRect(c.x, c.y, r, r);
    painter.FillRoundedRectLinear(b, r, Mix(base, {1, 1, 1, base.a}, 0.35f), base);
    painter.FillRoundedRectLinear({b.x + r * 0.45f, b.y + r * 0.25f, r * 1.1f, r * 0.8f}, r * 0.4f,
                                  {1, 1, 1, 0.65f * alpha}, {1, 1, 1, 0.0f});
}
}  // namespace

// ───────────────────────── Avatar ─────────────────────────

std::wstring Avatar::InitialsOf(std::wstring_view name) {
    std::wstring out;
    bool start = true;
    for (wchar_t ch : name) {
        if (std::iswspace(ch) || ch == L'-' || ch == L'.') {
            start = true;
            continue;
        }
        if (start) {
            // CJK 名字：取第一个字即可。
            if (ch >= 0x2E80) return out.empty() ? std::wstring(1, ch) : out;
            out.push_back(static_cast<wchar_t>(std::towupper(ch)));
            if (out.size() >= 2) break;
        }
        start = false;
    }
    return out;
}

lg::Color Avatar::ColorOf(std::wstring_view name, bool dark) noexcept {
    static const uint32_t kPalette[8] = {0x6366F1, 0x0EA5E9, 0x10B981, 0xF59E0B, 0xF43F5E, 0x8B5CF6, 0x14B8A6, 0xF97316};
    uint32_t h = 2166136261u;
    for (wchar_t ch : name) h = (h ^ static_cast<uint32_t>(ch)) * 16777619u;
    h ^= h >> 13;   // 混一下：FNV 低位对相近名字区分度差
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    lg::Color c = Hex(kPalette[h % 8u]);
    if (dark) c = Mix(c, {0, 0, 0, 1}, 0.12f);
    return c;
}

float Avatar::Diameter(GlassSize size) noexcept {
    switch (size) {
    case GlassSize::Small: return 28.0f;
    case GlassSize::Large: return 48.0f;
    case GlassSize::XLarge: return 64.0f;
    default: return 36.0f;
    }
}

Avatar::Avatar(std::wstring_view name) { Name(name); }

Avatar& Avatar::Name(std::wstring_view name) {
    name_ = std::wstring(name);
    initials_ = InitialsOf(name);
    accessible_name_ = name_;
    Invalidate();
    return *this;
}

Avatar& Avatar::Color(lg::Color color) {
    color_ = color;
    has_color_ = true;
    Invalidate();
    return *this;
}

Avatar& Avatar::Status(AvatarStatus status) {
    status_ = status;
    Invalidate();
    return *this;
}

Avatar& Avatar::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

lg::Size Avatar::Measure(lg::Size, const lg::Theme&) {
    const float d = Diameter(size_);
    const float m = std::ceil(d * 0.12f);
    return {d + m * 2.0f, d + m * 2.0f};
}

lg::Rect Avatar::Disc() const {
    const float d = Diameter(size_);
    return CenterRect(absolute_.x + absolute_.w * 0.5f, absolute_.y + absolute_.h * 0.5f, d * 0.5f, d * 0.5f);
}

void Avatar::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    const lg::Rect r = Disc();
    run_.Set(initials_, FontFor(r.w), 600);
    if (!initials_.empty()) run_.Prepare(painter, run_.CenterIn(r), {1, 1, 1, 1}, ColorOf(name_, IsDarkTheme(theme)));
}

void Avatar::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = IsDarkTheme(theme);
    const lg::Rect disc = Disc();
    const float d = disc.w;
    const float alpha = Enabled() ? 1.0f : 0.5f;
    const lg::Color fill = has_color_ ? color_ : ColorOf(name_, dark);
    const lg::Color white{1, 1, 1, alpha};
    // 盘与字（没有宿主 / 不走折射时就是它们本身）。
    painter.FillRoundedRectLinear(disc, d * 0.5f, Mix(fill, {1, 1, 1, 1}, 0.12f), fill);
    const float is = std::round(d * 0.5f);
    const lg::Rect icon_r = CenterRect(disc.x + d * 0.5f, disc.y + d * 0.5f, is * 0.5f, is * 0.5f);
    run_.Set(initials_, FontFor(d), 600);
    if (!initials_.empty()) run_.Draw(painter, run_.CenterIn(disc), white, fill);
    else DrawIcon(painter, lg::Icon::Users, icon_r, white);

    // 玻璃珠：盘的大小，指针 / 按压时鼓起。
    const float k = 1.0f + swell_.x + kHoverSwell * std::clamp(press_.x, 0.0f, 1.2f);
    const lg::Rect g_r = ScaleRect(disc, k, k);
    GlassOverlay layers[2];
    layers[0].kind = OverlayKind::Rect;
    layers[0].rect = disc;
    layers[0].radius = d * 0.5f;
    layers[0].color = fill;
    if (!initials_.empty()) {
        layers[1].kind = OverlayKind::Text;
        layers[1].rect = disc;
        layers[1].text = initials_;
        layers[1].font_size = FontFor(d);
        layers[1].font_weight = 600;
    } else {
        layers[1].kind = OverlayKind::Icon;
        layers[1].rect = icon_r;
        layers[1].icon = lg::Icon::Users;
    }
    layers[1].color = {1, 1, 1, 1};
    GlassPaint g;
    g.shape = {g_r, g_r.w * 0.5f};
    g.material = ResolveMaterial();
        g.material.tint = kBeadTint;   // 盖色极薄：圆盘的颜色要透出来
    g.rest_height = d;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = alpha;
    g.overlays = layers;
    g.overlay_count = 2;
    FillLight(g, g_r, dark);
    PaintGlass(painter, *this, g);
    PaintStatus(painter, {disc.x + d * 0.5f, disc.y + d * 0.5f}, d * k, status_, Surface(theme), alpha);
}

void Avatar::OnMouseEnter() {
    GlassOf::OnMouseEnter();
    Animate();
}

void Avatar::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    if (pressed_) EndPress();
    Animate();
}

void Avatar::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    BeginPress(local, Disc(), false);
}

void Avatar::OnMouseUp(lg::Point, uint32_t) {
    if (pressed_) EndPress();
}

bool Avatar::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float t = hovered_ && Enabled() ? kHoverSwell : 0.0f;
    if (MotionScale() <= 0.0f) swell_.Snap(t);
    else moving = swell_.Step(t, kSwell, dt) || moving;
    return moving;
}

// ───────────────────────── AvatarGroup ─────────────────────────

AvatarGroup& AvatarGroup::Add(std::wstring_view name, AvatarStatus status) {
    people_.push_back({std::wstring(name), status});
    Rebuild();
    RelayoutParent();
    return *this;
}

AvatarGroup& AvatarGroup::Max(int n) {
    max_ = std::max(0, n);
    Rebuild();
    RelayoutParent();
    return *this;
}

AvatarGroup& AvatarGroup::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

void AvatarGroup::Rebuild() {
    const int total = static_cast<int>(people_.size());
    int cap = max_ > 0 ? std::min(max_, total) : total;
    cap = std::min(cap, 11);   // 每颗两层覆盖，最多 24 层
    const bool more = cap < total;
    const int faces = more ? std::max(0, cap - 1) : cap;
    beads_.clear();
    for (int i = 0; i < faces; ++i) {
        Bead b;
        b.name = people_[static_cast<size_t>(i)].name;
        b.initials = Avatar::InitialsOf(b.name);
        b.status = people_[static_cast<size_t>(i)].status;
        b.index = i;
        beads_.push_back(std::move(b));
    }
    if (more) {
        Bead b;
        b.more = true;
        b.initials = L"+" + std::to_wstring(total - faces);
        b.name = b.initials;
        beads_.push_back(std::move(b));
    }
    if (hot_ >= Shown()) hot_ = -1;
}

lg::Size AvatarGroup::Measure(lg::Size, const lg::Theme&) {
    const float d = Avatar::Diameter(size_);
    const float m = std::ceil(d * 0.12f);
    const int n = Shown();
    // 宽度按“拨开”时预留，拨开不会挤动旁边的控件。
    const float w = n <= 0 ? 0.0f : d + (d + kSpreadGap) * static_cast<float>(n - 1);
    return {w + m * 2.0f, d + m * 2.0f};
}

float AvatarGroup::CenterX(int k) const noexcept {
    const float d = Avatar::Diameter(size_);
    const float m = std::ceil(d * 0.12f);
    const float step = kit::Lerp(d * kOverlap, d + kSpreadGap, spread_.x);
    return m + d * 0.5f + step * static_cast<float>(k);
}

int AvatarGroup::BeadAt(lg::Point local) const {
    const float d = Avatar::Diameter(size_);
    const float cy = absolute_.h * 0.5f;
    // 右边的珠子盖在左边上面：从右往左找。
    for (int k = Shown() - 1; k >= 0; --k) {
        const float dx = local.x - CenterX(k), dy = local.y - cy;
        if (dx * dx + dy * dy <= d * d * 0.25f) return k;
    }
    return -1;
}

void AvatarGroup::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float d = Avatar::Diameter(size_);
    const float cy = absolute_.y + absolute_.h * 0.5f;
    for (int k = 0; k < Shown(); ++k) {
        Bead& b = beads_[static_cast<size_t>(k)];
        const lg::Rect disc = CenterRect(absolute_.x + CenterX(k), cy, d * 0.5f, d * 0.5f);
        b.run.Set(b.initials, b.more ? std::round(d * 0.34f) : FontFor(d), 600);
        const lg::Color fill = b.more ? (dark ? neutral::k700 : neutral::k400) : Avatar::ColorOf(b.name, dark);
        if (prepare) b.run.Prepare(painter, b.run.CenterIn(disc), {1, 1, 1, 1}, fill);
    }
}

void AvatarGroup::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintText(painter, theme, true); }

void AvatarGroup::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const int n = Shown();
    if (n <= 0) return;
    const bool dark = IsDarkTheme(theme);
    const float d = Avatar::Diameter(size_);
    const float cy = absolute_.y + absolute_.h * 0.5f;
    const float alpha = Enabled() ? 1.0f : 0.5f;
    // 画的次序：左到右，指针所在那颗最后（浮到最上）。
    std::vector<int> order;
    for (int k = 0; k < n; ++k) {
        if (k != hot_) order.push_back(k);
    }
    if (hot_ >= 0) order.push_back(hot_);

    std::vector<lg::Rect> disc(static_cast<size_t>(n)), glass(static_cast<size_t>(n));
    std::vector<lg::Color> fill(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k) {
        const Bead& b = beads_[static_cast<size_t>(k)];
        disc[k] = CenterRect(absolute_.x + CenterX(k), cy, d * 0.5f, d * 0.5f);
        const float s = 1.0f + b.swell.x + (k == down_ ? kHoverSwell * std::clamp(press_.x, 0.0f, 1.2f) : 0.0f);
        glass[k] = ScaleRect(disc[k], s, s);
        fill[k] = b.more ? (dark ? neutral::k700 : neutral::k400) : Avatar::ColorOf(b.name, dark);
        // 相邻两颗撞色时换一个（融在一起的珠子要分得清）。
        if (!b.more && k > 0 && fill[k].r == fill[k - 1].r && fill[k].g == fill[k - 1].g && fill[k].b == fill[k - 1].b) {
            fill[k] = Avatar::ColorOf(b.name + L"\u00B7", dark);
        }
    }
    // 先把盘与字正常画一遍（无折射时的样子），覆盖层也按同样次序交给玻璃。
    std::vector<GlassOverlay> layers;
    layers.reserve(static_cast<size_t>(n) * 2);
    for (int k : order) {
        Bead& b = beads_[static_cast<size_t>(k)];
        const lg::Rect& r = disc[k];
        painter.FillRoundedRectLinear(r, d * 0.5f, Mix(fill[k], {1, 1, 1, 1}, 0.12f), fill[k]);
        b.run.Set(b.initials, b.more ? std::round(d * 0.34f) : FontFor(d), 600);
        b.run.Draw(painter, b.run.CenterIn(r), {1, 1, 1, alpha}, fill[k]);
        GlassOverlay o;
        o.kind = OverlayKind::Rect;
        o.rect = r;
        o.radius = d * 0.5f;
        o.color = fill[k];
        layers.push_back(o);
        GlassOverlay t;
        t.kind = OverlayKind::Text;
        t.rect = r;
        t.color = {1, 1, 1, 1};
        t.text = b.initials;
        t.font_size = b.more ? std::round(d * 0.34f) : FontFor(d);
        t.font_weight = 600;
        layers.push_back(t);
    }
    std::vector<GlassShape> nb;
    for (int k : order) {
        nb.clear();
        if (k > 0) nb.push_back({glass[k - 1], glass[k - 1].w * 0.5f});
        if (k + 1 < n) nb.push_back({glass[k + 1], glass[k + 1].w * 0.5f});
        GlassPaint g;
        g.shape = {glass[k], glass[k].w * 0.5f};
        g.material = ResolveMaterial();
        g.material.tint = kBeadTint;   // 盖色极薄：圆盘的颜色要透出来
        g.rest_height = d;
        g.press = k == down_ ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = alpha;
        g.neighbors = nb.empty() ? nullptr : nb.data();
        g.neighbor_count = static_cast<int>(nb.size());
        g.smooth_k = kit::CohesionSoftness(d);
        g.overlays = layers.data();
        g.overlay_count = static_cast<int>(layers.size());
        if (k == hot_ || k == down_) FillLight(g, glass[k], dark);
        else g.light.aim_mix = 0.0f;
        PaintGlass(painter, *this, g);
    }
    for (int k : order) {
        const Bead& b = beads_[static_cast<size_t>(k)];
        PaintStatus(painter, {absolute_.x + CenterX(k), cy}, glass[k].w, b.status, Surface(theme), alpha);
    }
}

lg::CursorShape AvatarGroup::CursorAt(lg::Point local) const {
    return click_ && BeadAt(local) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void AvatarGroup::OnMouseEnter() {
    GlassOf::OnMouseEnter();
    Animate();
}

void AvatarGroup::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = BeadAt(local);
    if (h != hot_) {
        hot_ = h;
        Animate();
        Invalidate();
    }
}

void AvatarGroup::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = down_ = -1;
    if (pressed_) EndPress();
    Animate();
}

void AvatarGroup::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    down_ = BeadAt(local);
    if (down_ < 0) return;
    const float d = Avatar::Diameter(size_);
    BeginPress(local, CenterRect(absolute_.x + CenterX(down_), absolute_.y + absolute_.h * 0.5f, d * 0.5f, d * 0.5f), false);
}

void AvatarGroup::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    if (was >= 0 && BeadAt(local) == was && click_) {
        const Bead& b = beads_[static_cast<size_t>(was)];
        click_(b.more ? -1 : b.index);
    }
}

bool AvatarGroup::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const float t = hovered_ && Enabled() ? 1.0f : 0.0f;
    if (still) spread_.Snap(t);
    else moving = spread_.Step(t, t > 0.5f ? kSpreadIn : kSpreadOut, dt) || moving;
    for (int k = 0; k < Shown(); ++k) {
        Bead& b = beads_[static_cast<size_t>(k)];
        const float s = k == hot_ ? kGroupSwell : 0.0f;
        if (still) b.swell.Snap(s);
        else moving = b.swell.Step(s, kSwell, dt) || moving;
    }
    if (moving) Invalidate();
    return moving;
}

}  // namespace lg
