// pagination.cpp —— 玻璃分页：当前页是一颗强调色液态玻璃珠，换页时前头先走、尾巴被拉成液柱 / 断成水珠再融回去。
#include "lg/Pagination.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkRight = 0x27;
constexpr float kGap = 4.0f;
constexpr kit::SpringParam kHead{19.0f, 0.62f};   // 前头：先到，到了还晃一下
constexpr kit::SpringParam kTail{8.5f, 0.92f};    // 尾巴：留在原格，被拉细，再流过去融回前头
constexpr kit::SpringParam kPulse{11.0f, 0.9f};
constexpr float kStretchPerSpeed = 0.0009f;       // 前头按速度拉长（每 DIP/s）
constexpr float kStretchMax = 0.35f;
constexpr float kCohesion = 0.62f;                // 融合半径 = 格 × 0.62：颈部能拉多长

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
}  // namespace

Pagination::Pagination(int count, int page) {
    count_ = std::max(1, count);
    page_ = std::clamp(page, 1, count_);
    Rebuild();
}

Pagination& Pagination::Count(int count) {
    count_ = std::max(1, count);
    page_ = std::clamp(page_, 1, count_);
    Rebuild();
    placed_ = false;
    RelayoutParent();
    return *this;
}

Pagination& Pagination::Page(int page) {
    Go(page, false);
    return *this;
}

Pagination& Pagination::Siblings(int n) {
    siblings_ = std::clamp(n, 0, 4);
    Rebuild();
    placed_ = false;
    RelayoutParent();
    return *this;
}

Pagination& Pagination::SizeClass(GlassSize size) {
    size_ = size;
    Rebuild();
    placed_ = false;
    RelayoutParent();
    return *this;
}

Pagination& Pagination::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

std::wstring Pagination::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return L"Page " + std::to_wstring(page_) + L" of " + std::to_wstring(count_);
}

float Pagination::Cell() const noexcept {
    return size_ == GlassSize::Small ? 28.0f : (size_ == GlassSize::Large || size_ == GlassSize::XLarge ? 40.0f : 32.0f);
}

void Pagination::Rebuild() {
    // 要显示的页码：页数不多时全部；多时 首、尾、当前 ± siblings、两个省略号（格子总数固定）。
    std::vector<int> pages;
    const int total = siblings_ * 2 + 5;
    if (count_ <= total) {
        for (int i = 1; i <= count_; ++i) pages.push_back(i);
    } else {
        const int left = std::max(page_ - siblings_, 1), right = std::min(page_ + siblings_, count_);
        const bool dots_l = left > 2, dots_r = right < count_ - 1;
        const int run = 3 + 2 * siblings_;
        if (!dots_l && dots_r) {
            for (int i = 1; i <= run; ++i) pages.push_back(i);
            pages.push_back(0);
            pages.push_back(count_);
        } else if (dots_l && !dots_r) {
            pages.push_back(1);
            pages.push_back(0);
            for (int i = count_ - run + 1; i <= count_; ++i) pages.push_back(i);
        } else {
            pages.push_back(1);
            pages.push_back(0);
            for (int i = left; i <= right; ++i) pages.push_back(i);
            pages.push_back(0);
            pages.push_back(count_);
        }
    }
    const size_t want = pages.size() + 2;
    if (slots_.size() != want) slots_.resize(want);
    const float c = Cell();
    const float m = std::ceil(c * 0.2f);   // 透镜膨胀 / 拉长的余量
    float x = m;
    for (size_t i = 0; i < want; ++i) {
        Slot& s = slots_[i];
        s.page = i == 0 ? -1 : (i + 1 == want ? -2 : pages[i - 1]);
        s.label = s.page > 0 ? std::to_wstring(s.page) : (s.page == 0 ? std::wstring(L"\u2026") : std::wstring());
        s.r = {x, m, c, c};
        x += c + kGap;
    }
}

lg::Size Pagination::Measure(lg::Size, const lg::Theme&) {
    const float c = Cell();
    const float m = std::ceil(c * 0.2f);
    const float n = static_cast<float>(slots_.size());
    return {n * c + (n - 1.0f) * kGap + m * 2.0f, c + m * 2.0f};
}

int Pagination::SlotAt(lg::Point local) const {
    for (int i = 0; i < static_cast<int>(slots_.size()); ++i) {
        const lg::Rect& r = slots_[static_cast<size_t>(i)].r;
        if (local.x >= r.x - kGap * 0.5f && local.x <= r.Right() + kGap * 0.5f && local.y >= r.y - 4.0f &&
            local.y <= r.Bottom() + 4.0f) {
            return i;
        }
    }
    return -1;
}

int Pagination::SlotOfPage(int page) const {
    for (int i = 0; i < static_cast<int>(slots_.size()); ++i) {
        if (slots_[static_cast<size_t>(i)].page == page) return i;
    }
    return -1;
}

bool Pagination::Usable(const Slot& s) const noexcept {
    if (!Enabled()) return false;
    if (s.page == -1) return page_ > 1;
    if (s.page == -2) return page_ < count_;
    return true;
}

void Pagination::Go(int page, bool notify) {
    page = std::clamp(page, 1, count_);
    if (page == page_) return;
    const int was_slot = SlotOfPage(page_);
    page_ = page;
    Rebuild();
    // 当前格没动、只换了数字（中间窗口滚动）：圆片原地鼓成玻璃再落回。
    if (placed_ && SlotOfPage(page_) == was_slot && MotionScale() > 0.0f) pulse_.v += 9.0f;
    Animate();
    Invalidate();
    if (notify && change_) change_(page_);
}

void Pagination::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.86f} : neutral::k700;
    const lg::Color muted = dark ? neutral::k400 : neutral::k500;
    const float c = Cell();
    const float font = c >= 40.0f ? type::kSubtitle : (c <= 28.0f ? type::kCaption : type::kBody);
    const float pill_cx = absolute_.x + pill_.x;
    for (Slot& s : slots_) {
        if (s.page < 0) {
            if (prepare) continue;
            // 箭头：细 ‹ ›（1.75 线宽，圆头圆角）。
            const float cx = absolute_.x + s.r.x + s.r.w * 0.5f, cy = absolute_.y + s.r.y + s.r.h * 0.5f;
            const float k = c / 32.0f;
            const float dir = s.page == -1 ? 1.0f : -1.0f;
            const lg::Point pts[3] = {{cx + 2.5f * k * dir, cy - 5.5f * k}, {cx - 2.5f * k * dir, cy},
                                         {cx + 2.5f * k * dir, cy + 5.5f * k}};
            const float a = Usable(s) ? 1.0f : 0.3f;
            StrokeRoundPolyline(painter, pts, 3, WithAlpha(ink, a * alpha), 1.75f);
            continue;
        }
        s.run.Set(s.label, font, 500);
        // 被圆片盖住多少，字就多白（圆片滑过时，字跟着它变色）。
        const float cx = absolute_.x + s.r.x + s.r.w * 0.5f;
        // 前头或尾巴盖住多少，字就多白（尾巴细了，盖得就少）。
        const float tail_cx = absolute_.x + tail_.x;
        const float tail_k = 1.0f - 0.45f * kit::Smooth(0.0f, c * 3.0f, std::fabs(pill_.x - tail_.x));
        const float cover_h = std::clamp(1.0f - std::fabs(cx - pill_cx) / (c * 0.6f), 0.0f, 1.0f);
        const float cover_t = std::clamp(1.0f - std::fabs(cx - tail_cx) / (c * 0.6f * tail_k), 0.0f, 1.0f) * tail_k;
        const float cover = s.page > 0 ? std::max(cover_h, cover_t) : 0.0f;
        const lg::Color col = WithAlpha(Mix(s.page == 0 ? muted : ink, {1, 1, 1, 1}, cover), alpha);
        const lg::Rect abs{absolute_.x + s.r.x, absolute_.y + s.r.y, s.r.w, s.r.h};
        const lg::Point at = s.run.CenterIn(abs);
        if (prepare) s.run.Prepare(painter, at, col, Surface(theme));
        else s.run.Draw(painter, at, col, cover > 0.5f ? (accent_.a > 0.0f ? accent_ : tokens::kAccent) : Surface(theme));
    }
}

void Pagination::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintText(painter, theme, true); }

void Pagination::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (slots_.empty()) return;
    const bool dark = IsDarkTheme(theme);
    const float c = Cell();
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const int cur = SlotOfPage(page_);
    const float target = cur >= 0 ? slots_[static_cast<size_t>(cur)].r.x + c * 0.5f : 0.0f;
    if (!placed_) {
        pill_.Snap(target);
        tail_.Snap(target);
        placed_ = true;
    }
    if (std::fabs(pill_.x - target) > 0.5f || std::fabs(tail_.x - target) > 0.5f) Animate();
    const float cy = absolute_.y + absolute_.h * 0.5f;

    // 悬停 / 按住的格子：淡底圆。
    if (hot_ >= 0 && hot_ < static_cast<int>(slots_.size()) && hot_ != cur && Usable(slots_[static_cast<size_t>(hot_)])) {
        const lg::Rect& r = slots_[static_cast<size_t>(hot_)].r;
        const float k = down_ == hot_ ? 1.8f : 1.0f;
        const lg::Color well = dark ? lg::Color{1, 1, 1, 0.08f * k} : lg::Color{0, 0, 0, 0.05f * k};
        painter.FillRoundedRect({absolute_.x + r.x, absolute_.y + r.y, r.w, r.h}, r.h * 0.5f, well);
    }

    // 液态圆片：前头（快弹簧）与尾巴（慢弹簧）两滴强调色玻璃，按 COHESION 做 smooth-min 融合。
    // 近距离换页：尾巴还没离开就被前头拉成一条液柱；远距离：颈部越拉越细直到断开成两滴，
    // 尾巴缩成小水珠追过去，碰到前头的瞬间又融回一颗；前头落位时晃一下。静止时两滴重合 = 一颗玻璃珠。
    const float pulse = std::clamp(pulse_.x, 0.0f, 1.0f);
    const float swell = 1.0f + 0.14f * pulse + 0.06f * std::clamp(press_.x, 0.0f, 1.0f);
    const float gap = std::fabs(pill_.x - tail_.x);
    const float sep = kit::Smooth(0.0f, c * 3.0f, gap);
    const float st = std::min(kStretchMax, std::fabs(pill_.v) * kStretchPerSpeed);
    const float dh = c * (1.0f - 0.1f * sep) * swell;                // 前头直径
    const float dt_ = c * (1.0f - 0.45f * sep) * swell;              // 尾巴：越远越细
    const lg::Rect head = CenterRect(absolute_.x + pill_.x, cy, dh * (1.0f + st) * 0.5f, dh / std::sqrt(1.0f + st) * 0.5f);
    const lg::Rect tail = CenterRect(absolute_.x + tail_.x, cy, dt_ * 0.5f, dt_ * 0.5f);
    const bool two = gap > 0.75f;

    // 无折射时的样子 + 白字的底：实色画一遍（被玻璃盖住）。
    painter.FillRoundedRect(head, head.h * 0.5f, WithAlpha(accent, alpha));
    if (two) painter.FillRoundedRect(tail, tail.h * 0.5f, WithAlpha(accent, alpha));

    lg::Material m = ResolveMaterial();
    m.tinted = true;
    m.color = accent;
    const float k = c * kCohesion;
    const lg::Rect blobs[2] = {head, tail};
    for (int i = 0; i < (two ? 2 : 1); ++i) {
        const lg::Rect& r = blobs[i];
        const lg::Rect& o = blobs[1 - i];
        const GlassShape nb{o, o.h * 0.5f};
        GlassPaint g;
        g.shape = {r, r.h * 0.5f};
        g.material = m;
        g.rest_height = c;
        g.press = i == 0 ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = alpha;
        if (two) {
            g.neighbors = &nb;
            g.neighbor_count = 1;
        }
        g.smooth_k = two ? k : kit::CohesionSoftness(c);
        FillLight(g, r, dark);
        PaintGlass(painter, *this, g);
    }

    PaintText(painter, theme, false);
    if (FocusVisible() && cur >= 0) {
        const lg::Rect& r = slots_[static_cast<size_t>(cur)].r;
        DrawFocusRing(painter, {absolute_.x + r.x, absolute_.y + r.y, r.w, r.h}, r.h * 0.5f, 2.0f);
    }
}

lg::CursorShape Pagination::CursorAt(lg::Point local) const {
    const int i = SlotAt(local);
    return i >= 0 && Usable(slots_[static_cast<size_t>(i)]) && slots_[static_cast<size_t>(i)].page != page_
               ? lg::CursorShape::Hand
               : lg::CursorShape::Arrow;
}

void Pagination::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_ = SlotAt(local);
    if (down_ >= 0 && slots_[static_cast<size_t>(down_)].page == page_) {
        // 按住当前页：圆片原地膨胀成玻璃（按点亮起）。
        const lg::Rect& r = slots_[static_cast<size_t>(down_)].r;
        BeginPress(local, {absolute_.x + r.x, absolute_.y + r.y, r.w, r.h}, false);
        pulse_.v += 6.0f;
    }
    Animate();
    Invalidate();
}

void Pagination::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    if (was < 0 || SlotAt(local) != was) {
        Invalidate();
        return;
    }
    const Slot& s = slots_[static_cast<size_t>(was)];
    if (!Usable(s)) return;
    if (s.page > 0) {
        Go(s.page, true);
    } else if (s.page == -1) {
        Go(page_ - 1, true);
    } else if (s.page == -2) {
        Go(page_ + 1, true);
    } else {
        // 省略号：朝它那一侧跳过一整段。
        const int jump = siblings_ * 2 + 1;
        Go(was < SlotOfPage(page_) ? page_ - jump : page_ + jump, true);
    }
}

void Pagination::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = SlotAt(local);
    if (h != hot_) {
        hot_ = h;
        Invalidate();
    }
}

void Pagination::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = -1;
    down_ = -1;
    if (pressed_) EndPress();
    Invalidate();
}

bool Pagination::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    switch (vk) {
    case kVkLeft:
        Go(page_ - 1, true);
        return true;
    case kVkRight:
        Go(page_ + 1, true);
        return true;
    case kVkHome:
        Go(1, true);
        return true;
    case kVkEnd:
        Go(count_, true);
        return true;
    default:
        return false;
    }
}

bool Pagination::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const int cur = SlotOfPage(page_);
    if (cur < 0 || !placed_) return moving;
    const float target = slots_[static_cast<size_t>(cur)].r.x + Cell() * 0.5f;
    if (MotionScale() <= 0.0f) {
        pill_.Snap(target);
        tail_.Snap(target);
        pulse_.Snap(0.0f);
        return moving;
    }
    moving = pill_.Step(target, kHead, dt) || moving;
    moving = tail_.Step(target, kTail, dt) || moving;
    moving = pulse_.Step(0.0f, kPulse, dt) || moving;
    return moving;
}

}  // namespace lg
