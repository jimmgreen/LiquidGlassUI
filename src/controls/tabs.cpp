// tabs.cpp —— 玻璃分段控件，照抄 glass-tabs.tsx 与 glass-lens.tsx（OPTION_UNITS 80、
// TRAVEL_W 0.12、TRAVEL_H 0.35、HOLD 100ms、GRACE 80ms、SPRINGS.slide / drag / press）。
#include "lg/Tabs.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkLeft = 0x25;
constexpr uint32_t kVkUp = 0x26;
constexpr uint32_t kVkDown = 0x28;
constexpr uint32_t kVkRight = 0x27;
constexpr float kOptionUnits = 80.0f;
constexpr float kOptics = kOptionUnits * 1.35f / 120.0f;
constexpr float kTravelW = 0.12f;
constexpr float kTravelH = 0.35f;
constexpr float kHold = 0.100f;
constexpr float kGrace = 0.080f;
constexpr float kPad = 4.0f;   // p-1
constexpr float kGap = 4.0f;   // gap-1

lg::Color Ink(bool dark, bool selected) {
    if (selected) return dark ? lg::Color{1, 1, 1, 1} : lg::Color{0.09f, 0.09f, 0.09f, 1};   // neutral-900
    return dark ? lg::Color{0.639f, 0.639f, 0.639f, 1} : lg::Color{0.451f, 0.451f, 0.451f, 1};  // 400 / 500
}
}

Tabs::Tabs(std::initializer_list<std::wstring_view> items, int selected) {
    Items(items);
    selected_ = std::clamp(selected, 0, std::max(0, static_cast<int>(items_.size()) - 1));
}

Tabs& Tabs::Items(std::initializer_list<std::wstring_view> items) {
    items_.clear();
    for (auto t : items) items_.push_back({std::wstring(t)});
    selected_ = std::clamp(selected_, 0, std::max(0, static_cast<int>(items_.size()) - 1));
    RelayoutParent();
    return *this;
}

Tabs& Tabs::Item(std::wstring_view text, lg::Icon icon) {
    Seg seg;
    seg.text = std::wstring(text);
    seg.icon = icon;
    items_.push_back(std::move(seg));
    RelayoutParent();
    return *this;
}

Tabs& Tabs::Vertical(bool vertical) {
    vertical_ = vertical;
    RelayoutParent();
    return *this;
}

Tabs& Tabs::Select(int index) {
    Choose(index, true);
    return *this;
}

Tabs& Tabs::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

Tabs& Tabs::HighlightColor(lg::Color color) {
    highlight_ = color;
    Invalidate();
    return *this;
}

Tabs& Tabs::HighlightCorner(float radius) {
    hl_corner_ = radius;
    Invalidate();
    return *this;
}

Tabs& Tabs::SelectedInk(lg::Color light, lg::Color dark) {
    sel_ink_light_ = light;
    sel_ink_dark_ = dark;
    Invalidate();
    return *this;
}

lg::Color Tabs::SelInk(bool dark) const {
    const lg::Color c = dark ? sel_ink_dark_ : sel_ink_light_;
    return c.a > 0.0f ? c : Ink(dark, true);
}

namespace {
float Luminance(lg::Color c) {
    auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
}
}  // namespace

// glass-lens.tsx through()：选中色在轨道上的对比度不低于标签自己的颜色时取选中色，否则保持自己的。
lg::Color Tabs::Through(bool dark, lg::Color track, lg::Color own) const {
    const lg::Color sel = SelInk(dark);
    auto reads = [&](lg::Color c) {
        const lg::Color m{kit::Lerp(track.r, c.r, c.a), kit::Lerp(track.g, c.g, c.a), kit::Lerp(track.b, c.b, c.a), 1.0f};
        const float a = Luminance(m), b = Luminance(track);
        return (std::max(a, b) + 0.05f) / (std::min(a, b) + 0.05f);
    };
    return reads(sel) >= reads(own) ? sel : own;
}

float Tabs::HlCorner(float w, float h) const noexcept {
    const float pill = std::min(w, h) * 0.5f;
    return hl_corner_ < 0.0f ? pill : std::min(hl_corner_, pill);
}

// 透镜圆角：胶囊保持胶囊；圆角矩形的圆角随膨胀（swell）与长出（bud）一起长。
float Tabs::LensCorner(const lg::Rect& lens) const noexcept {
    const float pill = std::min(lens.w, lens.h) * 0.5f;
    if (hl_corner_ < 0.0f) return pill;
    const float s = std::clamp(bud_.x, 0.0f, 1.15f);
    const float swell = 1.0f + kTravelH * std::clamp(lp_.x, -0.12f, 1.15f);
    return std::min(hl_corner_ * swell * s, pill);
}

float Tabs::ItemH() const noexcept {
    return size_ == GlassSize::Small ? 28.0f : (size_ == GlassSize::Medium ? 32.0f : 40.0f);
}
float Tabs::PadX() const noexcept {
    return size_ == GlassSize::Small ? 12.0f : (size_ == GlassSize::Medium ? 14.0f : 16.0f);
}
float Tabs::FontSize() const noexcept {
    return size_ == GlassSize::Small ? type::kCaption : type::kBody;
}

// glass-tabs.tsx sizes：[&_svg]:size-3.5 / 4 / 4，gap-1.5 / 1.5 / 2；stacked 圆角 18 / 20 / 24。
float Tabs::IconSize() const noexcept { return size_ == GlassSize::Small ? 14.0f : 16.0f; }
float Tabs::ContentGap() const noexcept { return size_ == GlassSize::Large ? 8.0f : 6.0f; }
float Tabs::Corner() const noexcept {
    if (hl_corner_ >= 0.0f) return std::min(hl_corner_ + kPad, absolute_.h * 0.5f);   // 与高亮同心
    if (!vertical_) return absolute_.h * 0.5f;
    return size_ == GlassSize::Small ? 18.0f : (size_ == GlassSize::Medium ? 20.0f : 24.0f);
}

void Tabs::ContentRects(int i, lg::Rect& icon, lg::Rect& text) const {
    const Seg& s = items_[static_cast<size_t>(i)];
    const lg::Rect r = SegRect(i);
    const lg::Size ts = s.run.Size();
    const bool has_icon = s.icon != lg::Icon::None;
    const float is = has_icon ? IconSize() : 0.0f;
    const float content = is + (has_icon && ts.w > 0.0f ? ContentGap() : 0.0f) + ts.w;
    const float x0 = r.x + (r.w - content) * 0.5f, cy = r.y + r.h * 0.5f;
    icon = {x0, cy - is * 0.5f, is, is};
    const float tx = x0 + content - ts.w;
    text = {tx, r.y, ts.w, r.h};
}

lg::Color Tabs::HighlightOf(bool dark) const {
    if (highlight_.a > 0.0f) return highlight_;
    return dark ? lg::Color{0.251f, 0.251f, 0.251f, 1.0f} : lg::Color{1, 1, 1, 1};   // neutral-700 / white
}

lg::Size Tabs::Measure(lg::Size, const lg::Theme&) {
    float main = kPad * 2.0f, widest = 0.0f;
    for (size_t i = 0; i < items_.size(); ++i) {
        Seg& s = items_[i];
        s.run.Set(s.text, FontSize(), 600);
        const bool has_icon = s.icon != lg::Icon::None;
        s.natural = (has_icon ? IconSize() : 0.0f) + (has_icon && !s.text.empty() ? ContentGap() : 0.0f) + s.run.Size().w;
        const float w = std::max(ItemH(), s.natural + PadX() * 2.0f);
        widest = std::max(widest, w);
        main += (vertical_ ? ItemH() : w) + (i ? kGap : 0.0f);
    }
    if (vertical_) return {widest + kPad * 2.0f, main};   // items-stretch：同宽
    return {main, ItemH() + kPad * 2.0f};
}

void Tabs::Arrange(const lg::Rect& absolute) {
    GlassOf::Arrange(absolute);
    Layout();
}

void Tabs::Layout() {
    float m = kPad;
    for (auto& s : items_) {
        if (s.natural <= 0.0f) {
            s.run.Set(s.text, FontSize(), 600);
            const bool has_icon = s.icon != lg::Icon::None;
            s.natural = (has_icon ? IconSize() : 0.0f) + (has_icon && !s.text.empty() ? ContentGap() : 0.0f) + s.run.Size().w;
        }
        if (vertical_) {
            s.w = std::max(0.0f, absolute_.w - kPad * 2.0f);
            s.h = ItemH();
            s.x = absolute_.w * 0.5f;
            s.y = m + s.h * 0.5f;
            m += s.h + kGap;
        } else {
            s.w = std::max(ItemH(), s.natural + PadX() * 2.0f);
            s.h = ItemH();
            s.x = m + s.w * 0.5f;
            s.y = absolute_.h * 0.5f;
            m += s.w + kGap;
        }
    }
    if (!active_ && !items_.empty()) Place(SegBox(selected_));
}

Tabs::Box Tabs::SegBox(int i) const {
    const Seg& s = items_[static_cast<size_t>(std::clamp(i, 0, static_cast<int>(items_.size()) - 1))];
    return {s.x, s.y, s.w, s.h};
}

float Tabs::SegMain(int i) const noexcept {
    const Seg& s = items_[static_cast<size_t>(i)];
    return vertical_ ? s.y : s.x;
}

Tabs::Box Tabs::DragBox(float main) const {
    const Box b = SegBox(Nearest(main));
    const float lo = SegMain(0), hi = SegMain(static_cast<int>(items_.size()) - 1);
    const float c = std::clamp(main, lo, hi);
    return vertical_ ? Box{b.x, c, b.w, b.h} : Box{c, b.y, b.w, b.h};
}

lg::Rect Tabs::SegRect(int i) const {
    const Box b = SegBox(i);
    return {absolute_.x + b.x - b.w * 0.5f, absolute_.y + b.y - b.h * 0.5f, b.w, b.h};
}

int Tabs::Nearest(float main) const {
    int best = -1;
    float d = 1e9f;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const float dd = std::fabs(SegMain(i) - main);
        if (dd < d) {
            d = dd;
            best = i;
        }
    }
    return best;
}

void Tabs::Place(const Box& b) {
    mx_.Snap(b.x);
    my_.Snap(b.y);
    mw_.Snap(b.w);
    mh_.Snap(b.h);
}

void Tabs::Start() {
    if (active_ || items_.empty()) return;
    Place(SegBox(selected_));
    active_ = true;
    Animate();
}

void Tabs::Stop() {
    active_ = apart_ = leaving_ = false;
    lp_.Snap(0.0f);
    bud_.Snap(1.0f);
    fade_ = 1.0f;
    if (!items_.empty()) Place(SegBox(selected_));
    Invalidate();
}

void Tabs::Choose(int index, bool slide) {
    if (items_.empty()) return;
    index = std::clamp(index, 0, static_cast<int>(items_.size()) - 1);
    if (apart_) {   // 按出来的玻璃从此就是选中项的透镜：落位
        apart_ = leaving_ = false;
        grace_ = 0.0f;
    }
    if (index == selected_) {
        Animate();
        return;
    }
    const bool still = MotionScale() <= 0.0f;
    if (!slide || by_key_ || still) {
        selected_ = index;
        if (active_ && !lens_pressed_) Stop();
        else if (!active_) Place(SegBox(selected_));
    } else {
        Start();
        selected_ = index;
    }
    Animate();
    if (select_) select_(selected_);
}

lg::Rect Tabs::LensRect() const {
    const float s = std::clamp(bud_.x, 0.0f, 1.15f);
    const float p = std::clamp(lp_.x, -0.12f, 1.15f);
    const float hx = mw_.x * 0.5f * (1.0f + kTravelW * p) * s;
    const float hy = mh_.x * 0.5f * (1.0f + kTravelH * p) * s;
    return {absolute_.x + mx_.x - hx, absolute_.y + my_.x - hy, hx * 2.0f, hy * 2.0f};
}

void Tabs::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (items_.empty()) return;
    lens_rect_ = LensRect();
    if (LensVisible()) painter.PrepareRoundedClip(lens_rect_, LensCorner(lens_rect_));
    // 标签：与 Draw 相同的原点；颜色只影响绘制，准备一次即可。
    const bool dark = IsDarkTheme(theme);
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        TextRun& run = items_[static_cast<size_t>(i)].run;
        run.Set(items_[static_cast<size_t>(i)].text, FontSize(), 600);
        lg::Rect ir, tr;
        ContentRects(i, ir, tr);
        run.Prepare(painter, run.CenterIn(tr), i == selected_ ? SelInk(dark) : Ink(dark, false), Surface(theme));
    }
}

void Tabs::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (items_.empty()) return;
    const bool dark = IsDarkTheme(theme);
    const lg::Rect& a = absolute_;
    const lg::Color track = dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{0, 0, 0, 0.05f};
    const lg::Color hl = HighlightOf(dark);
    const lg::Color sel_ink = SelInk(dark);
    // 清透透镜下（back 层）标签的颜色：读得清楚时取选中色（按轨道叠在页面底色上的颜色判断）。
    const lg::Color page_bg = Surface(theme);
    const lg::Color track_seen{kit::Lerp(page_bg.r, track.r, track.a), kit::Lerp(page_bg.g, track.g, track.a),
                                  kit::Lerp(page_bg.b, track.b, track.a), 1.0f};
    const lg::Color under = Through(dark, track_seen, Ink(dark, false));
    const lg::Color back = Surface(theme);
    const bool lens = LensVisible();
    const float pc = kit::Saturate(lp_.x);
    // data-glass-traveling：玻璃张开时，选中项标签按未选中色画（在清透玻璃下才读得出）。
    const bool traveling = lens && pc > 0.02f && !leaving_;

    painter.FillRoundedRect(a, Corner(), track);
    // 平的高亮：透镜在场时隐藏；按出来的玻璃期间淡出（140ms）。
    const float hl_alpha = lens ? (apart_ ? fade_ : 0.0f) : 1.0f;
    if (!lens || apart_) {
        const lg::Rect r = SegRect(selected_);
        if (hl_alpha > 0.01f) painter.FillRoundedRect(r, HlCorner(r.w, r.h), {hl.r, hl.g, hl.b, hl.a * hl_alpha});
    }

    // 标签先画在页面上（网站 DOM 标签 z-20），透镜随后盖在上面（网站 canvas z-30）：
    // 透镜里只看得到弯折后的 back 层标签，不会和平直的标签叠成重影。
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const bool sel = i == selected_ && !traveling;
        const bool hot = hovered_ && i == Nearest(Main(pointer_)) && !pressed_;
        TextRun& run = items_[static_cast<size_t>(i)].run;
        lg::Rect ir, tr;
        ContentRects(i, ir, tr);
        const lg::Color ink = sel ? sel_ink : Ink(dark, hot);
        if (items_[static_cast<size_t>(i)].icon != lg::Icon::None) DrawIcon(painter, items_[static_cast<size_t>(i)].icon, ir, ink);
        run.Draw(painter, run.CenterIn(tr), ink, back);
    }
    if (lens) {
        // 透镜下方（back）：轨道 + 标签（透镜下标签取选中色，若在轨道上读得更清楚——这里两种主题都是）。
        GlassOverlay layers[kMaxGlassOverlays];
        int n = 0;
        layers[n++] = {OverlayKind::Rect, a, Corner(), track};
        for (int i = 0; i < static_cast<int>(items_.size()) && n < kMaxGlassOverlays; ++i) {
            lg::Rect ir, tr;
            ContentRects(i, ir, tr);
            if (items_[static_cast<size_t>(i)].icon != lg::Icon::None && n + 1 < kMaxGlassOverlays) {
                GlassOverlay ic{OverlayKind::Icon, ir, 0.0f, under};
                ic.icon = items_[static_cast<size_t>(i)].icon;
                layers[n++] = ic;
            }
            GlassOverlay t{OverlayKind::Text, tr, 0.0f, under};
            t.text = items_[static_cast<size_t>(i)].text;
            t.font_size = FontSize();
            t.font_weight = 600;
            layers[n++] = t;
        }

        const float s = std::clamp(bud_.x, 0.0f, 1.15f);
        const float frost = 1.0f - pc;
        const lg::Rect lr = LensRect();
        const float bevel = kit::Lerp(kOptionUnits * 0.42f, 62.0f * kOptics, pc);
        const float corner = LensCorner(lr);
        const bool pill = hl_corner_ < 0.0f;
        kit::Lens l;
        l.unit = mh_.x / kOptionUnits * s;
        l.hx = lr.w * 0.5f / std::max(l.unit, 1e-3f);
        l.hy = lr.h * 0.5f / std::max(l.unit, 1e-3f);
        // 方角透镜：弯折留在角里（bevel ≤ 圆角 × 1.2），弯折带 = bevel × 0.35。
        l.bevel = pill ? bevel : std::min(bevel, corner / std::max(l.unit, 1e-3f) * 1.2f);
        l.band = pill ? 0.0f : bevel * 0.35f;
        l.refract = kit::Lerp(6.0f, 37.0f, pc) * kOptics * kit::Lerp(0.06f, 1.0f, pc);
        l.mag = 0.12f * pc;
        l.disp = 0.12f * pc;
        l.blur_center = kit::Lerp(0.35f, 4.0f, frost);
        l.blur_edge = kit::Lerp(2.2f, 4.0f, frost);
        l.frost = frost;
        l.shadow_opacity = 0.12f * kit::Lerp(0.55f, 1.0f, pc);
        l.shadow_softness = 34.0f * kOptics * kit::Lerp(0.6f, 1.0f, pc);
        l.shadow_offset = 22.0f * kOptics * kit::Lerp(0.5f, 1.0f, pc);
        // strength = pc：边缘光、焦散、内阴影、顶部反射随张开出现（平的高亮没有）。
        l.rim = 0.55f * pc;
        l.caustic = 0.08f * pc;
        l.inner = 0.1f * pc;
        l.top_refl = 0.3f * pc;
        l.top_base = 0.02f * pc;
        l.fresnel = 0.02f;
        l.edge_clear = 0.0f;
        l.runtime_palette = false;

        GlassPaint g;
        g.shape = {lr, corner};
        g.material = ResolveMaterial();
        g.material.optics = GlassOptics::Kit;
        g.material.tinted = false;
        g.material.color = hl;   // 透镜颜色 = 高亮色
        g.has_lens = true;
        g.lens = l;
        g.mode = KitMode::Refract;
        g.press = pc;
        g.dark = dark;
        g.surface = Surface(theme);
        g.overlays = layers;
        g.overlay_count = n;
        FillLight(g, lr, dark);
        if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(lr, corner, hl);
    }

    // front 层（选中色标签，平直）：只在磨砂的平高亮状态出现，随透镜张开淡出
    // （engine.ts：fg = texture(uFront) * mask * cover * uFrost，uFrost = 1 - press）。
    const float front = lens ? 1.0f - pc : 0.0f;
    if (lens && front > 0.004f) {
        const lg::Color sel_front{sel_ink.r, sel_ink.g, sel_ink.b, sel_ink.a * front};
        painter.PushRoundedClip(lens_rect_, LensCorner(lens_rect_));
        for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        {
            TextRun& run = items_[static_cast<size_t>(i)].run;
            lg::Rect ir, tr;
            ContentRects(i, ir, tr);
            if (items_[static_cast<size_t>(i)].icon != lg::Icon::None) DrawIcon(painter, items_[static_cast<size_t>(i)].icon, ir, sel_front);
            run.Draw(painter, run.CenterIn(tr), sel_front, back);
        }
        painter.PopRoundedClip();
    }
    if (FocusVisible()) {
        const lg::Rect fr = SegRect(selected_);
        DrawFocusRing(painter, fr, HlCorner(fr.w, fr.h));   // ring-2
    }
}

void Tabs::OnMouseDown(lg::Point local, uint32_t) {
    by_key_ = false;
    if (!Enabled() || items_.empty() || down_index_ >= 0) return;
    const int hit = Nearest(Main(local));
    if (hit < 0) return;
    if (leaving_) Stop();
    hold_ = grace_ = 0.0f;
    lens_pressed_ = true;
    pointer_ = local;
    BeginPress(local, SegRect(hit), false);
    moved_ = false;
    have_drag_ = false;
    down_index_ = hit;
    down_x_ = Main(local);
    const bool other = !active_ && hit != selected_ && MotionScale() > 0.0f;
    if (other) hold_ = kHold;
    else if (MotionScale() > 0.0f) Start();
    Animate();
}

void Tabs::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    Invalidate();   // 悬停色
    if (down_index_ < 0 || !lens_pressed_) return;
    if (!moved_ && std::fabs(Main(local) - down_x_) < 4.0f) return;
    moved_ = true;
    have_drag_ = true;
    drag_x_ = Main(local);
    if (hold_ > 0.0f) {   // 还没按够就拖：玻璃立刻出现
        hold_ = 0.0f;
        apart_ = active_ = true;
        Place(DragBox(drag_x_));
        bud_.Snap(0.0f);
        lp_.Snap(1.0f);
    }
    Animate();
}

void Tabs::OnMouseUp(lg::Point local, uint32_t) {
    if (down_index_ < 0) return;
    const int down = down_index_;
    down_index_ = -1;
    lens_pressed_ = false;
    EndPress();
    hold_ = 0.0f;
    if (moved_ && have_drag_) {
        const int hit = Nearest(drag_x_);
        if (hit >= 0 && hit != selected_) Choose(hit, true);
        else apart_ = false;   // 拖回选中项：像拖动的透镜一样落位
    } else if (LocalInside(absolute_, local)) {
        // 点击（快速点击 → 滑过去；按出来的玻璃 → 点击随即选中它所在的项）。
        Choose(down, true);
    }
    if (apart_) grace_ = kGrace;   // 没有选中任何东西：80ms 后玻璃缩回
    have_drag_ = false;
    Animate();
}

bool Tabs::OnKey(uint32_t vk) {
    if (items_.empty() || !Enabled()) return false;
    const int n = static_cast<int>(items_.size());
    if (vk == kVkLeft || vk == kVkRight || vk == kVkUp || vk == kVkDown) {
        by_key_ = true;
        Choose((selected_ + (vk == kVkLeft || vk == kVkUp ? n - 1 : 1)) % n, true);
        by_key_ = false;
        return true;
    }
    return false;
}

bool Tabs::AutomationSelectIndex(int index) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return false;
    by_key_ = true;
    Choose(index, false);
    by_key_ = false;
    return true;
}

std::wstring Tabs::AutomationItemName(int index) const {
    if (index < 0 || index >= static_cast<int>(items_.size())) return {};
    return items_[static_cast<size_t>(index)].text;
}

bool Tabs::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    if (items_.empty()) return moving;
    // HOLD：按住其他项 100ms，玻璃从按点长出。
    if (hold_ > 0.0f) {
        hold_ -= dt;
        moving = true;
        if (hold_ <= 0.0f && lens_pressed_ && !active_) {
            hold_ = 0.0f;
            const float x = have_drag_ ? drag_x_ : down_x_;
            Place(DragBox(x));
            bud_.Snap(0.0f);
            lp_.Snap(1.0f);
            apart_ = active_ = true;
            drag_x_ = x;
            have_drag_ = true;
        }
    }
    if (grace_ > 0.0f) {
        grace_ -= dt;
        moving = true;
        if (grace_ <= 0.0f && apart_ && !lens_pressed_) leaving_ = true;
    }
    // 高亮淡出/回来（140ms ease-out）。
    const float fade_target = (apart_ && !leaving_) ? 0.0f : 1.0f;
    if (fade_ != fade_target) {
        fade_ += (fade_target > fade_ ? 1.0f : -1.0f) * dt / 0.14f;
        fade_ = kit::Saturate(fade_);
        moving = true;
    }
    if (!active_) return moving;
    if (MotionScale() <= 0.0f) {
        Stop();
        return moving;
    }
    Box goal = SegBox(selected_);
    if (have_drag_ && lens_pressed_) {
        goal = DragBox(drag_x_);
    } else if (apart_) {
        goal = {mx_.x, my_.x, mw_.x, mh_.x};   // 松开：留在长出来的地方
    }
    const kit::SpringParam sp = (have_drag_ && lens_pressed_) ? kit::kDrag : kit::kSlide;
    bool m = mx_.Step(goal.x, sp, dt);
    m = my_.Step(goal.y, sp, dt) || m;
    m = mw_.Step(goal.w, sp, dt) || m;
    m = mh_.Step(goal.h, sp, dt) || m;
    // 离目标 6% 选项宽之内前，透镜保持清透。
    const bool traveling = !(have_drag_ && lens_pressed_) &&
                           std::hypot(mx_.x - goal.x, my_.x - goal.y) >
                               (vertical_ ? SegBox(selected_).h : SegBox(selected_).w) * 0.06f;
    if (was_traveling_ && !traveling && !lens_pressed_ && !apart_ && !leaving_) {
        // 自己落位的透镜：轻轻一闪（GLOW brief）。
        const lg::Rect lr = LensRect();
        Flash({0.0f, 0.0f}, lr, true);
    }
    was_traveling_ = traveling;
    const bool open = lens_pressed_ || traveling || apart_;
    m = lp_.Step(open ? 1.0f : 0.0f, kit::kPress, dt) || m;
    m = bud_.Step(leaving_ ? 0.0f : 1.0f, kit::kPress, dt) || m;
    if (leaving_ && bud_.x < 0.02f) {
        Stop();
        return moving;
    }
    // 落位后，透镜要等光熄灭才交还给平的高亮。
    if (!m && !lens_pressed_ && !apart_ && flash_.x <= 0.004f) Stop();
    return m || moving || active_;
}

} // namespace lg
