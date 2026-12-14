// drop_zone.cpp —— 拖放区：浅凹的玻璃盆，拖进来时强调色液体从盆底涌上来，放下时涌满再退，珠子凝成对勾。
#include "lg/DropZone.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include "lg/runtime/Dialogs.h"
#include "crest.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace lg {

namespace {
constexpr uint32_t kVkReturn = 0x0D, kVkSpace = 0x20;
constexpr float kPi = 3.14159265f;
constexpr float kRadius = 22.0f;
constexpr float kBead = 56.0f;            // 玻璃珠直径
constexpr float kBlock = 56.0f + 14.0f + 20.0f + 4.0f + 18.0f;   // 珠 + 间隙 + 标题行 + 间隙 + 说明行
constexpr float kOverLevel = 0.40f;       // 拖进时液面高度（占盆高）
constexpr float kSurgeLevel = 1.08f;      // 放下时涌满
constexpr float kHold = 1.6f;             // 成功态停留
constexpr float kBad = 1.1f;              // 拒收态停留
constexpr float kSurge = 0.22f;
constexpr float kCrestTime = 0.8f;        // 四色浪一遍（s）：要赶在液体退下去（约 0.5 s）之前翻到最高
constexpr float kCrestGap = 13.0f;        // 相邻两层浪面的间距（DIP）
constexpr kit::SpringParam kRise{9.0f, 0.62f};
constexpr kit::SpringParam kDrain{6.0f, 0.92f};
constexpr kit::SpringParam kLift{14.0f, 0.58f};
constexpr kit::SpringParam kRim{18.0f, 1.0f};
constexpr kit::SpringParam kTone{14.0f, 1.0f};
constexpr kit::SpringParam kDone{16.0f, 0.70f};
constexpr kit::SpringParam kShake{34.0f, 0.22f};
const lg::Color kDangerColor = lg::Color::Hex(0xEF4444);

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}
std::wstring FileName(const std::wstring& path) {
    const size_t k = path.find_last_of(L"\\/");
    return k == std::wstring::npos ? path : path.substr(k + 1);
}
}  // namespace

DropZone::DropZone() : title_(L"Drop files here"), hint_(L"or click to browse") {}

DropZone& DropZone::Title(std::wstring_view text) {
    title_ = std::wstring(text);
    Invalidate();
    return *this;
}

DropZone& DropZone::Hint(std::wstring_view text) {
    hint_ = std::wstring(text);
    Invalidate();
    return *this;
}

DropZone& DropZone::Accept(std::wstring_view extensions) {
    exts_.clear();
    std::wstring cur;
    auto push = [&]() {
        std::wstring e;
        for (wchar_t c : cur)
            if (c != L' ' && c != L'.' && c != L'*') e.push_back(static_cast<wchar_t>(std::towlower(c)));
        if (!e.empty()) exts_.push_back(e);
        cur.clear();
    };
    for (wchar_t c : extensions) {
        if (c == L',' || c == L';' || c == L' ') push();
        else cur.push_back(c);
    }
    push();
    Invalidate();
    return *this;
}

DropZone& DropZone::Multiple(bool on) {
    multiple_ = on;
    return *this;
}

DropZone& DropZone::Browse(bool on) {
    browse_ = on;
    Invalidate();
    return *this;
}

DropZone& DropZone::Width(float width) {
    width_ = std::max(0.0f, width);
    RelayoutParent();
    return *this;
}

DropZone& DropZone::Height(float height) {
    height_ = std::max(120.0f, height);
    RelayoutParent();
    return *this;
}

DropZone& DropZone::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

bool DropZone::Accepts(std::wstring_view path) const {
    if (exts_.empty()) return true;
    const std::wstring name = FileName(std::wstring(path));
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 >= name.size()) return false;
    const std::wstring ext = Lower(name.substr(dot + 1));
    return std::find(exts_.begin(), exts_.end(), ext) != exts_.end();
}

std::vector<std::wstring> DropZone::Matching(const std::vector<std::wstring>& paths) const {
    std::vector<std::wstring> ok;
    for (const auto& p : paths)
        if (Accepts(p)) ok.push_back(p);
    if (!multiple_ && ok.size() > 1) ok.resize(1);
    return ok;
}

std::wstring DropZone::AcceptText() const {
    std::wstring s;
    for (size_t i = 0; i < exts_.size(); ++i) {
        if (i) s += i + 1 == exts_.size() ? L" or " : L", ";
        for (wchar_t c : exts_[i]) s.push_back(static_cast<wchar_t>(std::towupper(c)));
    }
    return s;
}

std::wstring DropZone::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return title_;
}

// ---- 拖放 ----
std::vector<std::wstring> DropZone::FilterFileDrop(std::vector<std::wstring> paths) const {
    if (!Enabled() || paths.empty()) return {};
    // 不合格也接下这次拖动：要在盆里告诉用户“只收哪些”，松手时抖一下，而不是毫无反应。
    refuse_ = Matching(paths).empty();
    return paths;
}

void DropZone::OnFileDrag(bool over) {
    over_ = over;
    if (over) hold_ = 0.0f;
    Animate();
    Invalidate();
}

void DropZone::OnFileDrop(std::vector<std::wstring> paths) { Deliver(std::move(paths)); }

void DropZone::Deliver(std::vector<std::wstring> paths) {
    over_ = false;
    std::vector<std::wstring> ok = Matching(paths);
    if (ok.empty()) {
        refuse_ = true;
        hold_ = 0.0f;
        bad_ = kBad;
        shake_.v = 520.0f;   // 左右一抖（DIP/s 的初速度）
        Animate();
        if (reject_) reject_(paths);
        return;
    }
    refuse_ = false;
    bad_ = 0.0f;
    hold_ = kHold;
    skipped_ = static_cast<int>(paths.size() - ok.size());
    surge_ = kSurge;
    crest_ = wave_ && MotionScale() > 0.0f ? 0.0f : -1.0f;
    result_ = ok.size() == 1 ? FileName(ok.front()) : std::to_wstring(ok.size()) + L" files added";
    if (result_.size() > 42) result_ = result_.substr(0, 26) + L"\u2026" + result_.substr(result_.size() - 14);   // 长文件名截中间
    Animate();
    NotifyAutomation(rt::AutomationChange::Name);
    if (drop_) drop_(ok);
}

// ---- 点击选文件 ----
void DropZone::Pick() {
    if (!browse_ || !CanInteract()) return;
    rt::Window* window = WindowOf();
    if (!window) return;
    std::wstring filter;
    if (!exts_.empty()) {
        filter = AcceptText() + L"|";
        for (size_t i = 0; i < exts_.size(); ++i) filter += (i ? L";*." : L"*.") + exts_[i];
    }
    WeakRef<DropZone> live(this);
    std::vector<std::wstring> paths;
    if (multiple_) {
        paths = rt::dialogs::PickFiles(*window, filter);
    } else if (auto one = rt::dialogs::PickFile(*window, filter)) {
        paths.push_back(*one);
    }
    if (live && !paths.empty()) Deliver(std::move(paths));
}

bool DropZone::AutomationInvoke() {
    if (!browse_ || !CanInteract()) return false;
    Pick();
    return true;
}

void DropZone::OnMouseDown(lg::Point local, uint32_t buttons) {
    if (!browse_ || !(buttons & rt::kMouseLeft) || !CanInteract()) return;
    if (!HasFocus()) Focus();
    BeginPress(local, BeadRect(), false);   // 按住：珠子里亮起 LIGHT
}

void DropZone::OnMouseUp(lg::Point local, uint32_t) {
    const bool was = pressed_;
    if (pressed_) EndPress();
    if (was && LocalInside(absolute_, local)) Pick();
}

bool DropZone::OnKey(uint32_t vk) {
    if (!browse_ || !CanInteract() || (vk != kVkReturn && vk != kVkSpace)) return false;
    Pick();
    return true;
}

// ---- 布局 ----
lg::Size DropZone::Measure(lg::Size available, const lg::Theme&) {
    float w = width_ > 0.0f ? width_ : (rt::Bounded(available.w) && available.w > 0.0f ? available.w : 480.0f);
    if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, available.w);
    return {std::max(w, 160.0f), height_};
}

lg::Rect DropZone::BeadRect() const noexcept {
    const lg::Rect& a = absolute_;
    const float top = a.y + std::max(10.0f, (a.h - kBlock) * 0.5f);
    const float lift = lift_.x;
    const float s = 1.0f + 0.08f * lift + 0.10f * std::max(0.0f, done_.x) * (1.0f - std::max(0.0f, done_.x));
    return CenterRect(a.x + shake_.x + a.w * 0.5f, top + kBead * 0.5f - 7.0f * lift, kBead * 0.5f * s, kBead * 0.5f * s);
}

// ---- 动画 ----
bool DropZone::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool refusing = (over_ && refuse_) || bad_ > 0.0f;
    const float level_to = surge_ > 0.0f ? kSurgeLevel : (over_ ? kOverLevel : 0.0f);
    const float tone_to = refusing ? 1.0f : 0.0f;
    const float done_to = hold_ > 0.0f ? 1.0f : 0.0f;
    if (MotionScale() <= 0.0f) {
        level_.Snap(over_ ? kOverLevel : 0.0f);
        lift_.Snap(over_ ? 1.0f : 0.0f);
        rim_.Snap(over_ ? 1.0f : 0.0f);
        tone_.Snap(over_ && refuse_ ? 1.0f : 0.0f);
        done_.Snap(0.0f);
        shake_.Snap(0.0f);
        hold_ = bad_ = surge_ = 0.0f;
        crest_ = -1.0f;
        return moving;
    }
    if (crest_ >= 0.0f) {
        crest_ += dt / kCrestTime;
        if (crest_ >= 1.0f) crest_ = -1.0f;
        moving = true;
    }
    if (hold_ > 0.0f) { hold_ = std::max(0.0f, hold_ - dt); moving = true; }
    if (bad_ > 0.0f) { bad_ = std::max(0.0f, bad_ - dt); moving = true; }
    if (surge_ > 0.0f) { surge_ = std::max(0.0f, surge_ - dt); moving = true; }
    moving = level_.Step(level_to, level_to > level_.x ? kRise : kDrain, dt) || moving;
    moving = lift_.Step(over_ ? 1.0f : 0.0f, kLift, dt) || moving;
    moving = rim_.Step(over_ || surge_ > 0.0f ? 1.0f : 0.0f, kRim, dt) || moving;
    moving = tone_.Step(tone_to, kTone, dt) || moving;
    moving = done_.Step(done_to, kDone, dt) || moving;
    moving = shake_.Step(0.0f, kShake, dt) || moving;
    // 液面在动：波相位走着（液体退干净就停）
    if (level_.x > 0.003f || over_) {
        phase_ += dt * 2.4f;
        if (phase_ > 2.0f * kPi * 100.0f) phase_ -= 2.0f * kPi * 100.0f;
        moving = true;
    }
    return moving;
}

// ---- 绘制 ----
void DropZone::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.94f} : neutral::k900;
    const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.52f} : neutral::k500;
    const lg::Color danger = dark ? Mix(kDangerColor, lg::Color{1, 1, 1, 1}, 0.25f) : kDangerColor;
    const lg::Color back = Surface(theme);
    // 文字跟状态走：成功 > 拒收 > 拖进 > 静止
    std::wstring title = title_, hint = hint_;
    if (hint_ == L"or click to browse" && !exts_.empty()) hint = L"or click to browse \u00B7 " + AcceptText();
    if (!browse_ && hint_ == L"or click to browse") hint = exts_.empty() ? L"" : AcceptText() + L" files";
    float t_danger = 0.0f;
    if (hold_ > 0.0f) {
        title = result_;
        hint = skipped_ > 0 ? L"Added \u00B7 " + std::to_wstring(skipped_) + L" skipped" : L"Added";
    } else if ((over_ && refuse_) || bad_ > 0.0f || (!over_ && tone_.x > 0.5f)) {
        title = L"Only " + AcceptText() + L" files";
        hint = over_ ? L"These files can\u2019t be added here" : L"Nothing was added";
        t_danger = 1.0f;
    } else if (over_) {
        title = L"Release to add";
        hint = multiple_ ? L"Drop anywhere in the box" : L"One file at a time";
    }
    title_run_.Set(title, 15.0f, type::kSemibold);
    hint_run_.Set(hint, 13.0f, type::kRegular);
    const lg::Rect& a = absolute_;
    const float top = a.y + std::max(10.0f, (a.h - kBlock) * 0.5f);
    const float cx = a.x + shake_.x + a.w * 0.5f;
    const lg::Point tp{cx - title_run_.Size().w * 0.5f, top + kBead + 14.0f + (20.0f - title_run_.Size().h) * 0.5f};
    const lg::Point hp{cx - hint_run_.Size().w * 0.5f, top + kBead + 14.0f + 24.0f + (18.0f - hint_run_.Size().h) * 0.5f};
    const lg::Color tc = Fade(Mix(ink, danger, t_danger), alpha);
    const lg::Color hc = Fade(Mix(muted, danger, 0.7f * t_danger), alpha);
    if (prepare) {
        title_run_.Prepare(painter, tp, tc, back);
        if (!hint_run_.Empty()) hint_run_.Prepare(painter, hp, hc, back);
    } else {
        title_run_.Draw(painter, tp, tc, back);
        if (!hint_run_.Empty()) hint_run_.Draw(painter, hp, hc, back);
    }
}

void DropZone::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    const lg::Rect r{absolute_.x + shake_.x, absolute_.y, absolute_.w, absolute_.h};
    painter.PrepareRoundedClip(r, kRadius);
    PaintText(painter, theme, true);
}

void DropZone::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Rect r{absolute_.x + shake_.x, absolute_.y, absolute_.w, absolute_.h};
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const float tone = kit::Saturate(tone_.x), rim = kit::Saturate(rim_.x), done = kit::Saturate(done_.x);
    const lg::Color liquid = Mix(accent, kDangerColor, tone);

    // 1. 外圈柔光（拖进时）
    if (rim > 0.01f) painter.DrawGlow(r, kRadius, Fade(liquid, (dark ? 0.26f : 0.20f) * rim * alpha), 0.8f);
    // 2. 浅凹的盆：底色 + 上沿暗、下沿亮（与凸起的玻璃相反）
    const lg::Color well = dark ? lg::Color{1, 1, 1, 0.035f} : lg::Color{0.10f, 0.14f, 0.24f, 0.045f};
    painter.FillRoundedRect(r, kRadius, Fade(well, alpha));
    if (rim > 0.01f) painter.FillRoundedRect(r, kRadius, Fade(liquid, 0.05f * rim * alpha));
    const lg::Color lip_dark = dark ? lg::Color{0, 0, 0, 0.42f} : lg::Color{0.10f, 0.14f, 0.24f, 0.10f};
    const lg::Color lip_light = dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{1, 1, 1, 0.85f};
    painter.DrawInnerLight(r, kRadius, Fade(lip_dark, alpha), Fade(lip_light, alpha));

    // 3. 液体：波浪液面 + 沿波走的光，裁在盆里
    const float level = std::max(0.0f, level_.x);
    if (level > 0.003f) {
        painter.PushRoundedClip(r, kRadius);
        const float surface = r.Bottom() - std::min(level, 1.2f) * r.h;
        const float amp = 3.6f * kit::Smooth(0.0f, 0.12f, level) * (1.0f - 0.6f * kit::Smooth(0.9f, 1.08f, level));
        constexpr int kN = 48;
        lg::Point pts[kN + 3];
        for (int i = 0; i <= kN; ++i) {
            const float x = r.x - 2.0f + (r.w + 4.0f) * static_cast<float>(i) / kN;
            const float u = (x - r.x) / 160.0f * 2.0f * kPi;
            const float y = surface + amp * (std::sin(u + phase_) * 0.7f + std::sin(u * 1.9f - phase_ * 1.3f) * 0.3f);
            pts[i] = {x, y};
        }
        pts[kN + 1] = {r.Right() + 2.0f, r.Bottom() + 2.0f};
        pts[kN + 2] = {r.x - 2.0f, r.Bottom() + 2.0f};
        const float deep = dark ? 0.30f : 0.26f;
        painter.FillPolygonLinear(pts, kN + 3, Fade(liquid, deep * alpha), Fade(liquid, 0.08f * alpha), surface - amp,
                                  r.Bottom());
        // 收下文件：液面下叠四层错相的浪（pale 在最上、deep 压底），每层自上往下淡掉；
        // 强度随浪翻上来再落回去（快起慢收的包络），四层一起就是一道彩色的浪。
        if (crest_ >= 0.0f) {
            const crest::Palette pal = crest::From(accent);
            const lg::Color tones[4] = {pal.pale, pal.light, pal.vivid, pal.deep};
            const float env = std::sin(kPi * std::pow(crest_, 0.6f));   // 快起慢收：约 0.25 s 到顶
            for (int k = 0; k < 4; ++k) {
                const float top = surface + kCrestGap * static_cast<float>(k) * (0.6f + 0.4f * env);
                const float ph = phase_ * (1.0f + 0.18f * k) + 0.9f * k;
                const float ak = amp * (1.0f + 0.35f * k) + 1.2f * env;
                lg::Point layer[kN + 3];
                for (int i = 0; i <= kN; ++i) {
                    const float x = pts[i].x;
                    const float u = (x - r.x) / 160.0f * 2.0f * kPi;
                    layer[i] = {x, top + ak * (std::sin(u + ph) * 0.7f + std::sin(u * 1.9f - ph * 1.3f) * 0.3f)};
                }
                layer[kN + 1] = pts[kN + 1];
                layer[kN + 2] = pts[kN + 2];
                const float a = (k == 0 ? 0.50f : 0.36f) * env * alpha;
                painter.FillPolygonLinear(layer, kN + 3, Fade(tones[k], a), Fade(tones[k], 0.0f),
                                          top - ak, top + kCrestGap * 3.0f + r.h * 0.35f);
            }
        }
        const lg::Color shine = dark ? Mix(liquid, lg::Color{1, 1, 1, 1}, 0.55f) : lg::Color{1, 1, 1, 1};
        painter.StrokeOpenPolyline(pts, kN + 1, Fade(shine, (dark ? 0.55f : 0.85f) * alpha), 1.3f);
        painter.PopRoundedClip();
    }

    // 4. 描边：静止虚线 → 拖进时收成实线强调色
    const lg::Rect edge = r.Inset(0.75f, 0.75f);
    const lg::Color dash = dark ? lg::Color{1, 1, 1, 0.22f} : lg::Color{0.10f, 0.14f, 0.24f, 0.24f};
    if (rim < 0.99f) painter.StrokeDashedRoundedRect(edge, kRadius - 0.75f, Fade(dash, (1.0f - rim) * alpha), 1.5f);
    if (rim > 0.01f) painter.StrokeRoundedRect(edge, kRadius - 0.75f, Fade(liquid, 0.85f * rim * alpha), 1.5f);

    // 5. 玻璃珠：静止清透；成功凝成强调色，拒收凝成危险色
    const lg::Rect bead = BeadRect();
    GlassPaint g;
    g.shape = {bead, bead.h * 0.5f};
    lg::Material m = ResolveMaterial();
    if (done > 0.5f) m = lg::Material::Tinted(accent);
    else if (tone > 0.5f) m = lg::Material::Tinted(kDangerColor);
    g.material = m;
    g.rest_height = kBead;
    g.press = std::max(kit::Saturate(press_.x), 0.35f * kit::Saturate(lift_.x));
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = alpha;
    FillLight(g, bead, dark);
    PaintGlass(painter, *this, g);
    // 图标：上传（拖进时箭头上下轻浮）/ 警示 / 对勾，交叉淡入
    const bool tinted = done > 0.5f || tone > 0.5f;
    const lg::Color ink = tinted ? lg::Color{1, 1, 1, 1} : (dark ? lg::Color{1, 1, 1, 0.92f} : neutral::k900);
    const float bob = over_ && !refuse_ ? -2.2f * std::sin(phase_ * 1.6f) * rim : 0.0f;
    const float cx = bead.x + bead.w * 0.5f, cy = bead.y + bead.h * 0.5f;
    const float up = (1.0f - done) * (1.0f - tone), warn = tone * (1.0f - done);
    if (up > 0.01f) DrawIcon(painter, Icon::CloudUpload, CenterRect(cx, cy + bob, 12.0f, 12.0f), Fade(ink, up * alpha));
    if (warn > 0.01f) DrawIcon(painter, Icon::Alert02, CenterRect(cx, cy, 12.0f, 12.0f), Fade(ink, warn * alpha));
    if (done > 0.01f) {
        const float s = 0.7f + 0.3f * done;
        DrawIcon(painter, Icon::Check, CenterRect(cx, cy, 12.0f * s, 12.0f * s), Fade(ink, done * alpha));
    }

    // 6. 文字（在玻璃之后）
    PaintText(painter, theme, false);
    if (FocusVisible()) DrawFocusRing(painter, r, kRadius, 2.0f);
}

}  // namespace lg
