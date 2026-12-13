// color_picker.cpp —— 液态玻璃取色器：着色玻璃珠 + 从珠子里流出来的面玻璃面板（见 ColorPicker.h）。
#include <windows.h>
#include "lg/Type.h"
#include "lg/ColorPicker.h"
#include "pane_glass.h"
#include "lg/Core.h"
#include "lg/Window.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace lg {

namespace {
// ---- 面板布局 ----
constexpr float kPanelW = 248.0f;
constexpr float kPad = 14.0f;
constexpr float kGapY = 12.0f;
constexpr float kPlaneH = 150.0f;
constexpr float kPlaneR = 12.0f;
constexpr float kBarH = 12.0f;
constexpr float kFieldH = 30.0f;
constexpr float kDot = 20.0f;
constexpr float kPanelR = 20.0f;
constexpr float kSideOffset = 12.0f;
constexpr float kEdge = 8.0f;
// ---- 流出 / 流回（按 Popup 的 Stretch 语法：远边领先、近边跟着，颈部随近边松开）----
constexpr kit::SpringParam kLeadOpen{12.5f, 0.72f};    // 远边略冲过头再落定
constexpr kit::SpringParam kFollowOpen{9.5f, 0.92f};
constexpr kit::SpringParam kLeadClose{15.0f, 1.0f};
constexpr kit::SpringParam kFollowClose{21.0f, 1.0f};  // 近边先回去：面板被吸回珠子
constexpr float kNeck = 24.0f;                          // 连着时的融合半径
constexpr float kSag = 3.0f;                            // 连着时珠子向面板下垂
// ---- 拨块（透镜）----
constexpr kit::SpringParam kKnobPress{16.0f, 0.6f};
constexpr kit::SpringParam kGlide{14.0f, 0.75f};        // 预设 / 键盘：拨块滑过去
constexpr kit::SpringParam kFollowDrag{40.0f, 0.999f};  // 拖动：紧跟指针
constexpr float kPlaneKnob = 22.0f, kPlaneLens = 46.0f;
constexpr float kBarKnobW = 17.0f, kBarKnobH = 20.0f, kBarLensW = 42.0f, kBarLensH = 34.0f;
constexpr float kChecker = 4.0f;

const lg::Color kDefaultPresets[] = {
    lg::Color::Hex(0xFF3B30), lg::Color::Hex(0xFF9500), lg::Color::Hex(0xFFCC00),
    lg::Color::Hex(0x34C759), lg::Color::Hex(0x00C7BE), lg::Color::Hex(0x0A84FF),
    lg::Color::Hex(0x5E5CE6), lg::Color::Hex(0xFF2D55),
};

bool Inside(const lg::Rect& r, lg::Point p) noexcept {
    return p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom();
}
lg::Color Fade(lg::Color c, float a) noexcept { return {c.r, c.g, c.b, c.a * a}; }
bool KeyDown(int vk) noexcept { return (GetKeyState(vk) & 0x8000) != 0; }

lg::Color HsvToRgb(float h, float s, float v, float a) noexcept {
    h = h - std::floor(h);
    const float x = h * 6.0f;
    const int i = static_cast<int>(x) % 6;
    const float f = x - std::floor(x);
    const float p = v * (1.0f - s), q = v * (1.0f - s * f), t = v * (1.0f - s * (1.0f - f));
    switch (i) {
    case 0: return {v, t, p, a};
    case 1: return {q, v, p, a};
    case 2: return {p, v, t, a};
    case 3: return {p, q, v, a};
    case 4: return {t, p, v, a};
    default: return {v, p, q, a};
    }
}

int Byte(float v) noexcept { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

GlassOverlay RectOverlay(const lg::Rect& r, float radius, lg::Color c) {
    GlassOverlay o;
    o.kind = OverlayKind::Rect;
    o.rect = r;
    o.radius = radius;
    o.color = c;
    return o;
}
GlassOverlay GradientOverlay(const lg::Rect& r, float radius, const lg::Color* stops, int n, bool vertical) {
    GlassOverlay o;
    o.kind = OverlayKind::Gradient;
    o.rect = r;
    o.radius = radius;
    o.stops = stops;
    o.stop_count = n;
    o.vertical = vertical;
    return o;
}

// 面板玻璃此刻大致的颜色（拨块的透镜只采样页面：用它把页面盖住）。
lg::Color PanelTone(bool dark) noexcept {
    return dark ? lg::Color{0.085f, 0.088f, 0.094f, 1.0f} : lg::Color{0.965f, 0.965f, 0.972f, 1.0f};
}
}  // namespace

// ---------------------------------------------------------------- 构造 / 属性

ColorPicker::ColorPicker() {
    presets_.assign(std::begin(kDefaultPresets), std::end(kDefaultPresets));
    Value(lg::Color::Hex(0x0A84FF));
}

ColorPicker::ColorPicker(lg::Color color) : ColorPicker() { Value(color); }

ColorPicker::~ColorPicker() {
    if (attached_ && host_) host_->DetachTop(*this);
}

lg::Color ColorPicker::Value() const noexcept { return HsvToRgb(h_, s_, v_, show_alpha_ ? a_ : 1.0f); }

ColorPicker& ColorPicker::Value(lg::Color color) {
    const lg::Color now = Value();
    if (Byte(now.r) == Byte(color.r) && Byte(now.g) == Byte(color.g) && Byte(now.b) == Byte(color.b) &&
        (!show_alpha_ || Byte(now.a) == Byte(color.a))) {
        return *this;   // 同一颜色（例如 OnChange 里回写）：不打断正在拖的拨块
    }
    float h, s, v, a;
    FromColor(color, h, s, v, a);
    SetHsva(h, s, v, a, true, false);
    return *this;
}

ColorPicker& ColorPicker::Alpha(bool show) {
    show_alpha_ = show;
    if (!show) {
        a_ = 1.0f;
        da_.Snap(1.0f);
    }
    Repaint();
    return *this;
}

ColorPicker& ColorPicker::Presets(std::vector<lg::Color> colors) {
    presets_ = std::move(colors);
    if (presets_.size() > 10) presets_.resize(10);
    Repaint();
    return *this;
}

ColorPicker& ColorPicker::Side(ColorPickerSide side) {
    side_ = side;
    Repaint();
    return *this;
}

ColorPicker& ColorPicker::Diameter(float d) {
    diameter_ = std::clamp(d, 20.0f, 64.0f);
    RelayoutParent();
    return *this;
}

std::wstring ColorPicker::Hex() const {
    const lg::Color c = Value();
    wchar_t buf[16];
    if (c.a < 0.999f) swprintf_s(buf, L"#%02X%02X%02X%02X", Byte(c.r), Byte(c.g), Byte(c.b), Byte(c.a));
    else swprintf_s(buf, L"#%02X%02X%02X", Byte(c.r), Byte(c.g), Byte(c.b));
    return buf;
}

void ColorPicker::FromColor(lg::Color c, float& h, float& s, float& v, float& a) const {
    const float mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b});
    const float d = mx - mn;
    v = mx;
    s = mx > 0.0f ? d / mx : 0.0f;
    a = std::clamp(c.a, 0.0f, 1.0f);
    if (d <= 1e-6f) {
        h = h_;   // 灰：色相保持原样（拨块不乱跳）
        return;
    }
    if (mx == c.r) h = (c.g - c.b) / d / 6.0f;
    else if (mx == c.g) h = ((c.b - c.r) / d + 2.0f) / 6.0f;
    else h = ((c.r - c.g) / d + 4.0f) / 6.0f;
    if (h < 0.0f) h += 1.0f;
}

void ColorPicker::SetHsva(float h, float s, float v, float a, bool glide, bool notify) {
    h_ = std::clamp(h, 0.0f, 1.0f);
    s_ = std::clamp(s, 0.0f, 1.0f);
    v_ = std::clamp(v, 0.0f, 1.0f);
    a_ = show_alpha_ ? std::clamp(a, 0.0f, 1.0f) : 1.0f;
    glide_ = glide;
    if (!attached_ || MotionScale() <= 0.0f) {
        // 收着时（珠子只显示颜色）直接到位。
        dh_.Snap(h_);
        ds_.Snap(s_);
        dv_.Snap(v_);
        da_.Snap(a_);
        Invalidate();
    } else {
        Animate();
    }
    if (!editing_) {
        hex_text_.clear();
    }
    Repaint();
    if (notify) Notify();
}

void ColorPicker::Notify() {
    if (change_) change_(Value());
}

// ---------------------------------------------------------------- 布局 / 几何

lg::Size ColorPicker::Measure(lg::Size, const lg::Theme&) { return {diameter_ + 8.0f, diameter_ + 8.0f}; }

ColorPicker::Layout ColorPicker::MakeLayout() const {
    Layout l;
    const float inner = kPanelW - kPad * 2.0f;
    float y = kPad;
    l.plane = {kPad, y, inner, kPlaneH};
    y += kPlaneH + kGapY + 2.0f;
    l.hue = {kPad, y, inner, kBarH};
    y += kBarH + kGapY + 2.0f;
    if (show_alpha_) {
        l.alpha = {kPad, y, inner, kBarH};
        y += kBarH + kGapY;
    }
    const float pct_w = show_alpha_ ? 64.0f : 0.0f;
    l.field = {kPad, y, inner - (show_alpha_ ? pct_w + 8.0f : 0.0f), kFieldH};
    l.percent = {kPad + inner - pct_w, y, pct_w, kFieldH};
    y += kFieldH;
    if (!presets_.empty()) {
        y += kGapY;
        const int n = static_cast<int>(presets_.size());
        const float step = n > 1 ? (inner - kDot) / static_cast<float>(n - 1) : 0.0f;
        for (int i = 0; i < n; ++i) l.presets.push_back({kPad + step * static_cast<float>(i), y, kDot, kDot});
        y += kDot;
    }
    l.w = kPanelW;
    l.h = y + kPad;
    return l;
}

lg::Rect ColorPicker::BeadRect() const {
    const float d = diameter_;
    return {absolute_.x + (absolute_.w - d) * 0.5f, absolute_.y + (absolute_.h - d) * 0.5f, d, d};
}

lg::Rect ColorPicker::PanelRect(const lg::Rect& rest, float& dir) const {
    const Layout l = MakeLayout();
    const lg::Rect bounds = host_ ? host_->AbsoluteBounds() : lg::Rect{rest.x - 1e4f, rest.y - 1e4f, 2e4f, 2e4f};
    const float below = rest.Bottom() + kSideOffset, above = rest.y - kSideOffset - l.h;
    bool down = side_ == ColorPickerSide::Bottom;
    if (down && below + l.h > bounds.Bottom() - kEdge && above >= bounds.y + kEdge) down = false;
    if (!down && above < bounds.y + kEdge && below + l.h <= bounds.Bottom() - kEdge) down = true;
    dir = down ? 1.0f : -1.0f;
    float x = rest.x + rest.w * 0.5f - l.w * 0.5f;
    x = std::clamp(x, bounds.x + kEdge, std::max(bounds.x + kEdge, bounds.Right() - kEdge - l.w));
    // 上下都放不下时允许面板覆盖色珠，确保底部预设色也能点到。
    const float y = std::clamp(down ? below : above, bounds.y + kEdge,
                               std::max(bounds.y + kEdge, bounds.Bottom() - kEdge - l.h));
    return {x, y, l.w, l.h};
}

ColorPicker::Frame ColorPicker::Geometry() const {
    Frame f;
    f.rest = BeadRect();
    const lg::Rect& a = f.rest;
    const float d = a.w;
    const float sk = kit::Lerp(1.0f, kit::kPressScale, std::clamp(press_.x, -0.12f, 1.15f));
    const float grow = d * kit::kHoverGrow;
    float hx = d * 0.5f * sk + grow * hover_x_.x;
    float hy = d * 0.5f * sk + grow * hover_y_.x;
    float cx = a.x + d * 0.5f, cy = a.y + d * 0.5f;
    f.panel = PanelRect(a, f.dir);
    const float dir = f.dir;
    const lg::Rect& c = f.panel;
    const float lead = lead_.x, follow = follow_.x;
    const float b = 1.0f - kit::Smooth(0.2f, 0.85f, follow);   // 桥：近边越过缝隙后松开
    const float edge = dir > 0.0f ? a.Bottom() : a.y;
    const float pnear = dir > 0.0f ? c.y : c.Bottom();
    const float pfar = dir > 0.0f ? c.Bottom() : c.y;
    float near_y = kit::Lerp(edge - dir * d * 0.35f, pnear, std::clamp(follow, -0.05f, 1.05f));
    float far_y = kit::Lerp(edge - dir * d * 0.2f, pfar, lead);
    if (dir * (far_y - near_y) < 1.0f) far_y = near_y + dir;
    const float reach = dir * (far_y - edge);
    f.out = kit::Smooth(0.0f, 48.0f, reach);
    // 连着时珠子向面板下垂、被拉长一点。
    const float hold = b * kit::Smooth(0.0f, 0.5f, kit::Saturate(lead)) * (open_ || lead > 0.01f ? 1.0f : 0.0f);
    cy += dir * kSag * hold;
    hy += hold * 1.5f;
    hx -= hold;
    f.bead = CenterRect(cx, cy, hx, hy);
    const float bhx = std::max(kit::Lerp(d * 0.3f, c.w * 0.5f, lead), 0.5f);
    const float bhy = std::max(std::fabs(far_y - near_y) * 0.5f, 0.5f);
    const float bcx = kit::Lerp(cx, c.x + c.w * 0.5f, kit::Saturate(follow));
    f.blob = CenterRect(bcx, (near_y + far_y) * 0.5f, bhx, bhy);
    f.blob_r = std::min({kit::Lerp(kPanelR, kPanelR * 1.5f, b), bhx, bhy});
    f.k = std::max(kNeck * b * kit::Smooth(0.0f, 60.0f, reach), 0.05f);
    f.neck_x = cx;
    f.neck_w = d * kit::Lerp(0.55f, 1.15f, b);
    return f;
}

ColorPicker::Part ColorPicker::PartAt(lg::Point p, int* preset) const {
    if (preset) *preset = -1;
    float dir;
    const lg::Rect panel = PanelRect(BeadRect(), dir);
    if (!Inside(panel, p)) return Part::None;
    const Layout l = MakeLayout();
    auto hit = [&](const lg::Rect& r, float slop) { return Inside(Abs(panel, r).Inset(-slop, -slop), p); };
    if (hit(l.plane, 4.0f)) return Part::Plane;
    if (hit(l.hue, 7.0f)) return Part::Hue;
    if (show_alpha_ && hit(l.alpha, 7.0f)) return Part::Alpha;
    if (hit(l.field, 0.0f) || (show_alpha_ && hit(l.percent, 0.0f))) return Part::Field;
    for (size_t i = 0; i < l.presets.size(); ++i) {
        if (hit(l.presets[i], 3.0f)) {
            if (preset) *preset = static_cast<int>(i);
            return Part::Preset;
        }
    }
    return Part::None;
}

// ---------------------------------------------------------------- 打开 / 关上

void ColorPicker::Attach() {
    if (attached_) return;
    host_ = FindGlassHost(*this);
    if (!host_) return;
    host_->AttachTop(*this);
    attached_ = true;
}

void ColorPicker::Detach() {
    if (!attached_) return;
    attached_ = false;
    if (host_) host_->DetachTop(*this);
    Invalidate();
}

void ColorPicker::Repaint() {
    if (attached_ && host_) host_->RepaintTop();
    Invalidate();
}

void ColorPicker::Open() {
    if (open_ || !Enabled()) return;
    Attach();
    if (!attached_) return;   // 没有 GlassHost：不能画顶层
    open_ = true;
    if (!HasFocus()) Focus();
    active_ = Part::Plane;
    editing_ = false;
    if (MotionScale() <= 0.0f) {
        lead_.Snap(1.0f);
        follow_.Snap(1.0f);
    }
    Animate();
    Repaint();
    NotifyAutomation(rt::AutomationChange::Expand);
}

void ColorPicker::Close() {
    if (!open_) return;
    if (editing_) CommitEdit();
    open_ = false;
    drag_ = Part::None;
    press_plane_.x = std::min(press_plane_.x, 1.0f);
    if (MotionScale() <= 0.0f) {
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        Detach();
    }
    Animate();
    Repaint();
    NotifyAutomation(rt::AutomationChange::Expand);
}

// ---------------------------------------------------------------- 输入

void ColorPicker::OnMouseDown(lg::Point local, uint32_t buttons) {
    (void)buttons;
    if (!Enabled()) return;
    keyboard_ = false;
    BeginPress(local, BeadRect(), true);
}

void ColorPicker::OnMouseUp(lg::Point local, uint32_t buttons) {
    (void)buttons;
    if (!pressed_) return;
    EndPress();
    if (LocalInside(absolute_, local)) {
        if (open_) Close();
        else Open();
    }
}

void ColorPicker::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf<ColorPicker>::OnMouseMove(local, buttons);
}

bool ColorPicker::CapturesTop(lg::Point) const {
    // 打开时整页都归它（外面按一下就关）；流回的路上不拦。
    return attached_ && open_;
}

void ColorPicker::TopMouseDown(lg::Point p, uint32_t) {
    if (!open_) return;
    keyboard_ = false;
    // 顶层的按下交给宿主：键盘焦点留在取色器上（Hex 输入、方向键、Esc）。
    if (!HasFocus()) Focus();
    int preset = -1;
    const Part part = PartAt(p, &preset);
    if (part == Part::None) {
        float dir;
        const lg::Rect panel = PanelRect(BeadRect(), dir);
        if (Inside(panel, p)) return;   // 面板空白处：什么也不做
        if (Inside(BeadRect(), p)) {
            // 按在珠子上：点亮珠子并收起。
            pointer_ = {p.x - absolute_.x, p.y - absolute_.y};
            Flash({p.x - (BeadRect().x + BeadRect().w * 0.5f), p.y - (BeadRect().y + BeadRect().h * 0.5f)}, BeadRect(),
                  true);
        }
        Close();
        return;
    }
    if (editing_ && part != Part::Field) CommitEdit();
    switch (part) {
    case Part::Plane:
    case Part::Hue:
    case Part::Alpha:
        drag_ = part;
        active_ = part;
        DragTo(p);
        break;
    case Part::Field:
        active_ = Part::Field;
        if (!editing_) BeginEdit({});
        break;
    case Part::Preset: {
        const lg::Color c = presets_[static_cast<size_t>(preset)];
        float h, s, v, a;
        FromColor(c, h, s, v, a);
        SetHsva(h, s, v, show_alpha_ ? a_ : 1.0f, true, true);
        hot_preset_ = preset;
        // 选好了：拨块先滑过去，面板随后流回珠子。
        Close();
        break;
    }
    default: break;
    }
    Animate();
    Repaint();
}

void ColorPicker::TopMouseMove(lg::Point p, uint32_t) {
    if (drag_ != Part::None) {
        DragTo(p);
        return;
    }
    int preset = -1;
    const Part part = open_ ? PartAt(p, &preset) : Part::None;
    if (part != hot_ || preset != hot_preset_) {
        hot_ = part;
        hot_preset_ = preset;
        Repaint();
    }
}

void ColorPicker::TopMouseUp(lg::Point, uint32_t) {
    if (drag_ != Part::None) {
        drag_ = Part::None;
        Animate();
        Repaint();
    }
}

void ColorPicker::TopMouseLeave() {
    if (hot_ != Part::None || hot_preset_ >= 0) {
        hot_ = Part::None;
        hot_preset_ = -1;
        Repaint();
    }
}

lg::CursorShape ColorPicker::TopCursor(lg::Point p) const {
    if (drag_ != Part::None) return lg::CursorShape::Hand;
    switch (PartAt(p)) {
    case Part::Plane:
    case Part::Hue:
    case Part::Alpha:
    case Part::Preset: return lg::CursorShape::Hand;
    case Part::Field: return lg::CursorShape::IBeam;
    default: return Inside(BeadRect(), p) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
    }
}

void ColorPicker::DragTo(lg::Point p) {
    float dir;
    const lg::Rect panel = PanelRect(BeadRect(), dir);
    const Layout l = MakeLayout();
    auto frac = [](float v, float a, float w) { return std::clamp((v - a) / std::max(w, 1.0f), 0.0f, 1.0f); };
    switch (drag_) {
    case Part::Plane: {
        const lg::Rect r = Abs(panel, l.plane);
        SetHsva(h_, frac(p.x, r.x, r.w), 1.0f - frac(p.y, r.y, r.h), a_, false, true);
        break;
    }
    case Part::Hue: {
        const lg::Rect r = Abs(panel, l.hue);
        SetHsva(frac(p.x, r.x, r.w), s_, v_, a_, false, true);
        break;
    }
    case Part::Alpha: {
        const lg::Rect r = Abs(panel, l.alpha);
        SetHsva(h_, s_, v_, frac(p.x, r.x, r.w), false, true);
        break;
    }
    default: break;
    }
}

void ColorPicker::BeginEdit(std::wstring seed) {
    editing_ = true;
    replace_ = seed.empty();
    edit_ = std::move(seed);
    Repaint();
}

bool ColorPicker::ParseHex(const std::wstring& text, lg::Color& out) const {
    std::wstring t;
    for (wchar_t ch : text) {
        if (std::iswxdigit(ch)) t.push_back(ch);
    }
    auto nib = [](wchar_t ch) -> int {
        if (ch >= L'0' && ch <= L'9') return ch - L'0';
        return (std::towlower(ch) - L'a') + 10;
    };
    auto byte = [&](size_t i) { return static_cast<float>(nib(t[i]) * 16 + nib(t[i + 1])) / 255.0f; };
    if (t.size() == 3 || t.size() == 4) {
        float v[4] = {1, 1, 1, 1};
        for (size_t i = 0; i < t.size(); ++i) v[i] = static_cast<float>(nib(t[i]) * 17) / 255.0f;
        out = {v[0], v[1], v[2], v[3]};
        return true;
    }
    if (t.size() == 6 || t.size() == 8) {
        out = {byte(0), byte(2), byte(4), t.size() == 8 ? byte(6) : 1.0f};
        return true;
    }
    return false;
}

void ColorPicker::CommitEdit() {
    if (!editing_) return;
    editing_ = false;
    lg::Color c{};
    if (!edit_.empty() && ParseHex(edit_, c)) {
        float h, s, v, a;
        FromColor(c, h, s, v, a);
        const bool has_alpha = edit_.size() == 4 || edit_.size() == 8;
        SetHsva(h, s, v, has_alpha ? a : a_, true, true);
    }
    edit_.clear();
    Repaint();
}

bool ColorPicker::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    if (!open_) {
        if (vk == VK_RETURN || vk == VK_SPACE || vk == VK_DOWN) {
            keyboard_ = true;
            Open();
            return true;
        }
        return false;
    }
    keyboard_ = true;
    const bool shift = KeyDown(VK_SHIFT);
    if (editing_) {
        switch (vk) {
        case VK_RETURN:
            CommitEdit();
            return true;
        case VK_ESCAPE:
            editing_ = false;
            edit_.clear();
            Repaint();
            return true;
        case VK_BACK:
            if (replace_) edit_.clear();
            else if (!edit_.empty()) edit_.pop_back();
            replace_ = false;
            Repaint();
            return true;
        case VK_TAB: break;
        default: return true;   // 输入时方向键等不移动拨块
        }
    }
    switch (vk) {
    case VK_ESCAPE:
    case VK_RETURN:
        Close();
        return true;
    case VK_TAB: {
        if (editing_) CommitEdit();
        const Part order[] = {Part::Plane, Part::Hue, Part::Alpha, Part::Field};
        int i = 0;
        for (int k = 0; k < 4; ++k) {
            if (order[k] == active_) i = k;
        }
        for (int step = 0; step < 4; ++step) {
            i = (i + (shift ? 3 : 1)) % 4;
            if (order[i] != Part::Alpha || show_alpha_) break;
        }
        active_ = order[i];
        if (active_ == Part::Field) BeginEdit({});
        Repaint();
        return true;
    }
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN: {
        const float sgn = vk == VK_LEFT || vk == VK_DOWN ? -1.0f : 1.0f;
        const bool horiz = vk == VK_LEFT || vk == VK_RIGHT;
        switch (active_) {
        case Part::Plane: {
            const float st = (shift ? 0.1f : 0.01f) * sgn;
            if (horiz) SetHsva(h_, s_ + st, v_, a_, true, true);
            else SetHsva(h_, s_, v_ + st, a_, true, true);
            break;
        }
        case Part::Hue: SetHsva(h_ + (shift ? 10.0f : 1.0f) / 360.0f * sgn, s_, v_, a_, true, true); break;
        case Part::Alpha: SetHsva(h_, s_, v_, a_ + (shift ? 0.1f : 0.01f) * sgn, true, true); break;
        default: break;
        }
        return true;
    }
    default: return false;
    }
}

bool ColorPicker::OnChar(wchar_t ch) {
    if (!open_) return false;
    if (ch == L'#' || std::iswxdigit(ch)) {
        if (!editing_) {
            active_ = Part::Field;
            BeginEdit({});
        }
        if (ch == L'#') {
            edit_.clear();
            replace_ = false;
        } else {
            if (replace_) edit_.clear();
            replace_ = false;
            if (edit_.size() < 8) edit_.push_back(static_cast<wchar_t>(std::towupper(ch)));
        }
        Repaint();
        return true;
    }
    return editing_;
}

// ---------------------------------------------------------------- 动画

bool ColorPicker::TickMotion(float dt) {
    bool moving = GlassOf<ColorPicker>::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const float open_t = open_ ? 1.0f : 0.0f;
    if (still) {
        lead_.Snap(open_t);
        follow_.Snap(open_t);
        dh_.Snap(h_);
        ds_.Snap(s_);
        dv_.Snap(v_);
        da_.Snap(a_);
        press_plane_.Snap(drag_ == Part::Plane ? 1.0f : 0.0f);
        press_hue_.Snap(drag_ == Part::Hue ? 1.0f : 0.0f);
        press_alpha_.Snap(drag_ == Part::Alpha ? 1.0f : 0.0f);
    } else {
        moving = lead_.Step(open_t, open_ ? kLeadOpen : kLeadClose, dt) || moving;
        moving = follow_.Step(open_t, open_ ? kFollowOpen : kFollowClose, dt) || moving;
        const kit::SpringParam vp = glide_ ? kGlide : kFollowDrag;
        moving = dh_.Step(h_, vp, dt) || moving;
        moving = ds_.Step(s_, vp, dt) || moving;
        moving = dv_.Step(v_, vp, dt) || moving;
        moving = da_.Step(a_, vp, dt) || moving;
        moving = press_plane_.Step(drag_ == Part::Plane ? 1.0f : 0.0f, kKnobPress, dt) || moving;
        moving = press_hue_.Step(drag_ == Part::Hue ? 1.0f : 0.0f, kKnobPress, dt) || moving;
        moving = press_alpha_.Step(drag_ == Part::Alpha ? 1.0f : 0.0f, kKnobPress, dt) || moving;
    }
    // 拨块按速度沿条拉长（Slider 的挤压：x 1+|s|，y 1−0.45|s|）。
    stretch_hue_ = std::clamp(dh_.v * 0.06f, -0.35f, 0.35f);
    stretch_alpha_ = std::clamp(da_.v * 0.06f, -0.35f, 0.35f);
    if (!open_ && attached_ && lead_.x < 0.003f && follow_.x < 0.003f && std::fabs(lead_.v) < 0.05f) {
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        Detach();
    }
    if (attached_ && host_) host_->RepaintTop();
    return moving;
}

// ---------------------------------------------------------------- 绘制

void ColorPicker::PaintBead(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool fused) {
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    const lg::Color c = HsvToRgb(dh_.x, ds_.x, dv_.x, 1.0f);
    const float a = show_alpha_ ? std::clamp(da_.x, 0.0f, 1.0f) : 1.0f;
    const lg::Rect& r = f.bead;
    const float rad = std::min(r.w, r.h) * 0.5f;
    GlassPaint g;
    g.shape = {r, rad};
    g.material = ResolveMaterial();
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = true;
    // 实色玻璃：颜色 = mix(页面, 颜色, alpha)，所以半透明的颜色就是半透明的珠子。
    g.material.color = {c.r, c.g, c.b, std::max(a, 0.02f)};
    g.rest_height = f.rest.h;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = Enabled() ? 1.0f : 0.4f;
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
    const GlassShape blob_shape{f.blob, f.blob_r};
    if (fused) {
        g.neighbors = &blob_shape;
        g.neighbor_count = 1;
        g.smooth_k = f.k;
        g.neck_x = f.neck_x;
        g.neck_w = f.neck_w;
    }
    if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(r, rad, Fade(c, a));
}

void ColorPicker::PaintKnob(lg::Painter& painter, const lg::Theme& theme, Part part, const lg::Rect& track,
                            lg::Point center, float press, float stretch, float alpha) {
    const bool dark = IsDarkTheme(theme);
    const bool plane = part == Part::Plane;
    // 拨块是一块透镜：静止时小，按住时鼓起并放大它下面的颜色。
    kit::Optics o = kit::SliderOptics();
    kit::Lens lens;
    float u;
    if (plane) {
        // 平面上的拨块：静止就是清透的（下面的颜色就是选中的颜色），按住鼓成放大镜。
        lens = kit::PressedLens(press, 60.0f, 60.0f, 120.0f, 120.0f, 0.0f, o);
        u = kPlaneKnob / 60.0f;
        lens.mag = 0.35f * kit::Saturate(press);
    } else {
        // 色相 / 透明度：同 Slider，静止是白色磨砂小药丸，按住变成清透透镜。
        lens = kit::PressedLens(press, kBarKnobW / 0.3f, kBarKnobH / 0.3f, kBarLensW / 0.3f, kBarLensH / 0.3f, 1.0f, o);
        u = 0.3f;
        lens.frost_center = {1.0f, 1.0f, 1.0f};
        lens.frost_edge = {0.914f, 0.922f, 0.937f};   // #e9ebef
    }
    lens.unit = u;
    const float sx = 1.0f + std::fabs(stretch), sy = 1.0f - std::fabs(stretch) * 0.45f;
    const float hx = lens.hx * u * sx, hy = lens.hy * u * sy;
    const lg::Rect glass{center.x - hx, center.y - hy, hx * 2.0f, hy * 2.0f};

    // 透镜下面：面板的颜色 + 这一部分的色带（透镜只采样页面，这里把它要弯折的东西交给它）。
    const lg::Color base = HsvToRgb(dh_.x, 1.0f, 1.0f, 1.0f);
    const lg::Color rgb = HsvToRgb(dh_.x, ds_.x, dv_.x, 1.0f);
    static const lg::Color kHue[7] = {
        {1, 0, 0, 1}, {1, 1, 0, 1}, {0, 1, 0, 1}, {0, 1, 1, 1}, {0, 0, 1, 1}, {1, 0, 1, 1}, {1, 0, 0, 1},
    };
    lg::Color sv_h[2] = {{1, 1, 1, 1}, base};
    lg::Color sv_v[2] = {{0, 0, 0, 0}, {0, 0, 0, 1}};
    alpha_stops_[0] = {rgb.r, rgb.g, rgb.b, 0.0f};
    alpha_stops_[1] = {rgb.r, rgb.g, rgb.b, 1.0f};
    GlassOverlay layers[24];
    int n = 0;
    layers[n++] = RectOverlay(glass.Inset(-24.0f, -24.0f), 0.0f, PanelTone(dark));
    if (plane) {
        layers[n++] = GradientOverlay(track, kPlaneR, sv_h, 2, false);
        layers[n++] = GradientOverlay(track, kPlaneR, sv_v, 2, true);
        // 静止时透镜里就是选中的颜色（一颗色珠）；按住时它退开，露出被放大的平面。
        const float rest = 1.0f - kit::Saturate(press);
        if (rest > 0.0f) layers[n++] = RectOverlay(glass, std::min(hx, hy), Fade(rgb, rest));
    } else if (part == Part::Hue) {
        layers[n++] = GradientOverlay(track, track.h * 0.5f, kHue, 7, false);
    } else {
        // 棋盘格（只铺透镜附近的几格）+ 透明 → 颜色。
        const lg::Color light{1, 1, 1, 1}, grey = dark ? lg::Color{0.32f, 0.32f, 0.34f, 1} : lg::Color{0.8f, 0.8f, 0.82f, 1};
        layers[n++] = RectOverlay(track, track.h * 0.5f, light);
        const float x0 = std::max(track.x, glass.x - 24.0f), x1 = std::min(track.Right(), glass.Right() + 24.0f);
        for (float x = track.x + std::floor((x0 - track.x) / kChecker) * kChecker; x < x1 && n < 22; x += kChecker) {
            const int col = static_cast<int>(std::lround((x - track.x) / kChecker));
            for (int row = 0; row < 3 && n < 22; ++row) {
                if ((col + row) % 2 == 0) continue;
                const float y = track.y + row * kChecker;
                const float w = std::min(kChecker, track.Right() - x);
                const float h = std::min(kChecker, track.Bottom() - y);
                if (w > 0.0f && h > 0.0f) layers[n++] = RectOverlay({x, y, w, h}, 0.0f, grey);
            }
        }
        layers[n++] = GradientOverlay(track, track.h * 0.5f, alpha_stops_, 2, false);
    }

    GlassPaint g;
    g.shape = {glass, std::min(std::max(0.0f, lens.radius) * u, std::min(hx, hy))};
    g.material = ResolveMaterial();
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = false;
    g.has_lens = true;
    g.lens = lens;
    g.mode = KitMode::Refract;
    g.press = press;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = alpha;
    g.overlays = layers;
    g.overlay_count = n;
    const bool real = PaintGlass(painter, *this, g);
    if (plane) {
        // 清透的拨块要看得见：一圈白线 + 一圈极淡的暗线（任何颜色上都分得清）。
        const float rr = std::min(hx, hy);
        painter.StrokeRoundedRect(glass.Inset(-0.5f, -0.5f), rr + 0.5f, {0, 0, 0, 0.18f * alpha}, 1.0f);
        painter.StrokeRoundedRect(glass.Inset(0.75f, 0.75f), rr - 0.75f, {1, 1, 1, 0.95f * alpha}, 2.0f);
        if (!real) painter.FillRoundedRect(glass.Inset(2.0f, 2.0f), rr - 2.0f, Fade(rgb, alpha));
    } else if (!real) {
        painter.FillRoundedRect(glass, std::min(hx, hy), Fade(tokens::kKnob, alpha));
    }
}

void ColorPicker::PaintPanel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare) {
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    // 内容：近边越过缝隙、面板差不多长满时才出来；关的时候最先走。
    const float ca = kit::Smooth(0.55f, 1.0f, std::min(follow_.x, lead_.x));
    if (ca <= 0.003f) return;
    const Layout l = MakeLayout();
    const float dy = -f.dir * 8.0f * (1.0f - ca);
    const lg::Rect& P = f.panel;
    auto at = [&](const lg::Rect& r) { return Abs(P, r, dy); };
    const lg::Color ink = Fade(dark ? lg::Color{1, 1, 1, 1} : neutral::k900, ca);
    const lg::Color muted = Fade(neutral::k500, ca);
    const lg::Color back = PanelTone(dark);

    const lg::Rect plane = at(l.plane), hue = at(l.hue), field = at(l.field), pct = at(l.percent);
    const lg::Rect alpha_bar = show_alpha_ ? at(l.alpha) : lg::Rect{};
    const lg::Color base = HsvToRgb(dh_.x, 1.0f, 1.0f, ca);
    const lg::Color rgb = HsvToRgb(dh_.x, ds_.x, dv_.x, 1.0f);

    if (!prepare) {
        // 饱和度 / 明度平面：白 → 纯色（横）上叠 透明 → 黑（竖）。
        const lg::Color sv_h[2] = {{1, 1, 1, ca}, base};
        const lg::Color sv_v[2] = {{0, 0, 0, 0}, {0, 0, 0, ca}};
        FillGradient(painter, plane, kPlaneR, sv_h, 2, false);
        FillGradient(painter, plane, kPlaneR, sv_v, 2, true);
        painter.StrokeRoundedRect(plane.Inset(0.25f, 0.25f), kPlaneR, {0, 0, 0, 0.08f * ca}, 0.5f);
        // 色相条
        const lg::Color hue_stops[7] = {
            {1, 0, 0, ca}, {1, 1, 0, ca}, {0, 1, 0, ca}, {0, 1, 1, ca}, {0, 0, 1, ca}, {1, 0, 1, ca}, {1, 0, 0, ca},
        };
        FillGradient(painter, hue, hue.h * 0.5f, hue_stops, 7, false);
        // 透明度条：棋盘格 + 透明 → 颜色
        if (show_alpha_) {
            painter.FillRoundedRect(alpha_bar, alpha_bar.h * 0.5f, {1, 1, 1, ca});
            const lg::Color grey =
                dark ? lg::Color{0.32f, 0.32f, 0.34f, ca} : lg::Color{0.8f, 0.8f, 0.82f, ca};
            painter.PushRoundedClip(alpha_bar, alpha_bar.h * 0.5f);
            const int cols = static_cast<int>(std::ceil(alpha_bar.w / kChecker));
            for (int col = 0; col < cols; ++col) {
                for (int row = 0; row < 3; ++row) {
                    if ((col + row) % 2 == 0) continue;
                    painter.FillRect({alpha_bar.x + col * kChecker, alpha_bar.y + row * kChecker, kChecker, kChecker},
                                     grey);
                }
            }
            painter.PopRoundedClip();
            const lg::Color as[2] = {{rgb.r, rgb.g, rgb.b, 0.0f}, {rgb.r, rgb.g, rgb.b, ca}};
            FillGradient(painter, alpha_bar, alpha_bar.h * 0.5f, as, 2, false);
        }
        // Hex 输入框与百分比：面上的一道浅槽（网站输入框的“井”）。
        const lg::Color well = dark ? lg::Color{1, 1, 1, 0.07f * ca} : lg::Color{0, 0, 0, 0.045f * ca};
        const lg::Color edge = dark ? lg::Color{1, 1, 1, 0.08f * ca} : lg::Color{0, 0, 0, 0.06f * ca};
        painter.FillRoundedRect(field, field.h * 0.5f, well);
        painter.StrokeRoundedRect(field.Inset(0.25f, 0.25f), field.h * 0.5f, editing_ ? Fade(tokens::kAccent, ca) : edge,
                                  editing_ ? 1.5f : 0.5f);
        if (show_alpha_) {
            painter.FillRoundedRect(pct, pct.h * 0.5f, well);
            painter.StrokeRoundedRect(pct.Inset(0.25f, 0.25f), pct.h * 0.5f, edge, 0.5f);
        }
        // 颜色预览：输入框左端的一颗小色点（半透明时下面是棋盘格）。
        const lg::Rect sw{field.x + 7.0f, field.y + 7.0f, field.h - 14.0f, field.h - 14.0f};
        const float a = show_alpha_ ? std::clamp(da_.x, 0.0f, 1.0f) : 1.0f;
        if (a < 0.999f) {
            painter.FillRoundedRect(sw, sw.h * 0.5f, {1, 1, 1, ca});
            painter.PushRoundedClip(sw, sw.h * 0.5f);
            const float half = sw.w * 0.5f;
            painter.FillRect({sw.x, sw.y, half, half}, {0.75f, 0.75f, 0.77f, ca});
            painter.FillRect({sw.x + half, sw.y + half, half, half}, {0.75f, 0.75f, 0.77f, ca});
            painter.PopRoundedClip();
        }
        painter.FillRoundedRect(sw, sw.h * 0.5f, Fade(rgb, a * ca));
        painter.StrokeRoundedRect(sw, sw.h * 0.5f, {0, 0, 0, 0.12f * ca}, 0.5f);
        // 预设色点：页面上的小色珠（顶部一抹高光）；当前值的那颗有一圈环。
        for (size_t i = 0; i < l.presets.size(); ++i) {
            const lg::Color pc = presets_[i];
            lg::Rect r = at(l.presets[i]);
            const bool hot = static_cast<int>(i) == hot_preset_ && hot_ == Part::Preset;
            if (hot) r = r.Inset(-1.5f, -1.5f);
            painter.FillRoundedRect(r, r.h * 0.5f, Fade(pc, ca));
            painter.FillRoundedRectRadial(r, r.h * 0.5f, {r.x + r.w * 0.5f, r.y + r.h * 0.2f}, r.w * 0.6f,
                                          {1, 1, 1, 0.38f * ca}, {1, 1, 1, 0.0f});
            painter.StrokeRoundedRect(r, r.h * 0.5f, {0, 0, 0, 0.1f * ca}, 0.5f);
            const bool same = Byte(pc.r) == Byte(rgb.r) && Byte(pc.g) == Byte(rgb.g) && Byte(pc.b) == Byte(rgb.b);
            if (same) {
                painter.StrokeRoundedRect(r.Inset(-3.5f, -3.5f), r.h * 0.5f + 3.5f, Fade(ink, 0.85f), 1.5f);
            }
        }
    }

    // 文字（Prepare 与 Draw 同一组参数）。
    if (editing_) {
        hex_text_ = L"#" + edit_;
    } else {
        const lg::Color v = HsvToRgb(h_, s_, v_, 1.0f);
        wchar_t buf[16];
        swprintf_s(buf, L"#%02X%02X%02X", Byte(v.r), Byte(v.g), Byte(v.b));
        hex_text_ = buf;
    }
    hex_run_.Set(hex_text_, type::kCaption, type::kMedium);
    const float tx = field.x + field.h - 2.0f;
    const lg::Point hp{tx, field.y + (field.h - hex_run_.Size().h) * 0.5f};
    const lg::Color hex_ink = editing_ && replace_ ? Fade(ink, 0.55f) : ink;
    if (prepare) hex_run_.Prepare(painter, hp, hex_ink, back);
    else hex_run_.Draw(painter, hp, hex_ink, back);
    if (!prepare && editing_) {
        // 插入点（静止，不闪：静止时零开销）。
        const float cx = hp.x + hex_run_.Size().w + 1.5f;
        painter.FillRect({cx, field.y + 8.0f, 1.5f, field.h - 16.0f}, Fade(tokens::kAccent, ca));
    }
    if (show_alpha_) {
        pct_text_ = std::to_wstring(std::lround(a_ * 100.0f)) + L"%";
        pct_run_.Set(pct_text_, type::kCaption, type::kMedium);
        const lg::Point pp = pct_run_.CenterIn(pct);
        if (prepare) pct_run_.Prepare(painter, pp, muted, back);
        else pct_run_.Draw(painter, pp, muted, back);
    }
    if (prepare) return;

    // 拨块（透镜）在内容之上。
    const lg::Point pk{plane.x + std::clamp(ds_.x, 0.0f, 1.0f) * plane.w,
                          plane.y + (1.0f - std::clamp(dv_.x, 0.0f, 1.0f)) * plane.h};
    PaintKnob(painter, theme, Part::Plane, plane, pk, press_plane_.x, 0.0f, ca);
    {
        const float inset = kBarKnobW * 0.5f - 2.0f;
        const float x = hue.x + inset + std::clamp(dh_.x, 0.0f, 1.0f) * (hue.w - inset * 2.0f);
        PaintKnob(painter, theme, Part::Hue, hue, {x, hue.y + hue.h * 0.5f}, press_hue_.x, stretch_hue_, ca);
    }
    if (show_alpha_) {
        const float inset = kBarKnobW * 0.5f - 2.0f;
        const float x = alpha_bar.x + inset + std::clamp(da_.x, 0.0f, 1.0f) * (alpha_bar.w - inset * 2.0f);
        PaintKnob(painter, theme, Part::Alpha, alpha_bar, {x, alpha_bar.y + alpha_bar.h * 0.5f}, press_alpha_.x,
                  stretch_alpha_, ca);
    }
    // 键盘焦点：当前部分一圈焦点环。
    if (keyboard_ && HasFocus()) {
        switch (active_) {
        case Part::Plane: DrawFocusRing(painter, plane, kPlaneR, 3.0f); break;
        case Part::Hue: DrawFocusRing(painter, hue, hue.h * 0.5f, 4.0f); break;
        case Part::Alpha: DrawFocusRing(painter, alpha_bar, alpha_bar.h * 0.5f, 4.0f); break;
        case Part::Field: DrawFocusRing(painter, field, field.h * 0.5f, 2.0f); break;
        default: break;
        }
    }
}

void ColorPicker::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (attached_) return;   // 打开 / 流回时珠子与面板都在顶层画（两块玻璃要融在一起）
    const Frame f = Geometry();
    PaintBead(painter, theme, f, false);
    if (FocusVisible()) DrawFocusRing(painter, f.rest, f.rest.h * 0.5f, 2.0f, true);
}

void ColorPicker::PrepareTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!attached_) return;
    PaintPanel(painter, theme, Geometry(), true);
}

void ColorPicker::DrawTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!attached_) return;
    const Frame f = Geometry();
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    const bool blob = f.out > 0.0f && (lead_.x > 0.004f || open_);
    const bool fused = blob && f.k > 0.06f;
    // 面板的投影：跟着鼓出来的面板，不透明度 = 伸出的程度。
    if (blob) {
        if (dark) {
            DrawBoxShadow(painter, f.blob, f.blob_r, 22.0f, 55.0f, {0, 0, 0, 0.34f * f.out});
        } else {
            DrawBoxShadow(painter, f.blob, f.blob_r, 20.0f, 48.0f, {0, 0, 0, 0.105f * f.out});
            DrawBoxShadow(painter, f.blob, f.blob_r, 3.0f, 10.0f, {0, 0, 0, 0.045f * f.out});
        }
    }
    PaintBead(painter, theme, f, fused);
    if (blob) {
        const GlassShape bead_shape{f.bead, std::min(f.bead.w, f.bead.h) * 0.5f};
        pane::Paint(painter, *this, f.blob, f.blob_r, 1.0f, dark, Surface(theme), ResolveMaterial(), 48.0f, nullptr, 0,
                    nullptr, fused ? &bead_shape : nullptr, fused ? f.k : 0.0f, f.neck_x, f.neck_w);
    }
    PaintPanel(painter, theme, f, false);
    if (FocusVisible() && !open_) DrawFocusRing(painter, f.rest, f.rest.h * 0.5f, 2.0f, true);
}

}  // namespace lg
