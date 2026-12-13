// carousel.cpp —— 轮播：圆角画框 + 视差图片 + 浮在图片上的清透玻璃（页码胶囊里的白色液珠、左右箭头珠）。
#include "lg/Carousel.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkRight = 0x27;
constexpr kit::SpringParam kPage{13.0f, 0.8f};     // 落页：略过冲
constexpr kit::SpringParam kHead{19.0f, 0.62f};
constexpr kit::SpringParam kTail{8.5f, 0.92f};
constexpr kit::SpringParam kArrows{14.0f, 0.8f};
constexpr float kParallax = 0.3f;
constexpr float kArrow = 18.0f;    // 箭头珠半径
constexpr float kDotGap = 14.0f;   // 点距
constexpr float kDot = 3.0f;       // 点半径
constexpr float kPill = 9.0f;      // 当前页液珠半宽

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
double NowSec() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
}  // namespace

int Carousel::Add(IconImage image, std::wstring_view title, std::wstring_view caption) {
    Slide s;
    s.image = std::move(image);
    s.title = std::wstring(title);
    s.caption = std::wstring(caption);
    slides_.push_back(std::move(s));
    Invalidate();
    return Count() - 1;
}

Carousel& Carousel::Select(int index) {
    Go(index, false);
    return *this;
}

Carousel& Carousel::Height(float height) {
    height_ = std::max(120.0f, height);
    RelayoutParent();
    return *this;
}

Carousel& Carousel::CornerRadius(float radius) {
    radius_ = std::max(0.0f, radius);
    Invalidate();
    return *this;
}

std::wstring Carousel::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return L"Carousel";
}

std::wstring Carousel::AutomationItemName(int i) const {
    if (i < 0 || i >= Count()) return {};
    const Slide& s = slides_[static_cast<size_t>(i)];
    return s.caption.empty() ? s.title : s.title + L" — " + s.caption;
}

bool Carousel::AutomationSelectIndex(int i) {
    if (i < 0 || i >= Count()) return false;
    Go(i, true);
    return true;
}

void Carousel::Go(int index, bool notify) {
    if (slides_.empty()) return;
    index = std::clamp(index, 0, Count() - 1);
    const bool changed = index != index_;
    index_ = index;
    Animate();
    Invalidate();
    if (changed) {
        NotifyAutomation(rt::AutomationChange::Selection);
        if (notify && change_) change_(index_);
    }
}

// ---- 几何 ----
lg::Size Carousel::Measure(lg::Size available, const lg::Theme&) {
    const float w = rt::Bounded(available.w) && available.w > 0.0f ? std::min(available.w, 720.0f) : 520.0f;
    return {w, height_};
}

lg::Rect Carousel::Frame() const { return {absolute_.x, absolute_.y, absolute_.w, std::min(absolute_.h, height_)}; }

lg::Rect Carousel::ArrowRect(int dir) const {
    const lg::Rect f = Frame();
    const float cx = dir < 0 ? f.x + 16.0f + kArrow : f.Right() - 16.0f - kArrow;
    return CenterRect(cx, f.y + f.h * 0.5f, kArrow, kArrow);
}

lg::Rect Carousel::PagerRect() const {
    const lg::Rect f = Frame();
    const float w = std::max(1, Count() - 1) * kDotGap + kPill * 2.0f + 20.0f;
    return CenterRect(f.x + f.w * 0.5f, f.Bottom() - 22.0f, w * 0.5f, 12.0f);
}

lg::Point Carousel::DotCenter(int i) const {
    const lg::Rect p = PagerRect();
    const float x0 = p.x + p.w * 0.5f - (Count() - 1) * kDotGap * 0.5f;
    return {x0 + i * kDotGap, p.y + p.h * 0.5f};
}

Carousel::Part Carousel::PartAt(lg::Point local, int* dot) const {
    const lg::Point a{absolute_.x + local.x, absolute_.y + local.y};
    auto in = [&](const lg::Rect& r, float pad) {
        return a.x >= r.x - pad && a.x <= r.Right() + pad && a.y >= r.y - pad && a.y <= r.Bottom() + pad;
    };
    const lg::Rect f = Frame();
    if (!in(f, 0.0f)) return Part::None;
    if (Count() > 1) {
        if (index_ > 0 && in(ArrowRect(-1), 4.0f)) return Part::Prev;
        if (index_ < Count() - 1 && in(ArrowRect(1), 4.0f)) return Part::Next;
        if (in(PagerRect(), 2.0f)) {
            int best = 0;
            float bd = 1e9f;
            for (int i = 0; i < Count(); ++i) {
                const float d = std::fabs(DotCenter(i).x - a.x);
                if (d < bd) { bd = d; best = i; }
            }
            if (dot) *dot = best;
            return Part::Dot;
        }
    }
    return Part::Body;
}

lg::CursorShape Carousel::CursorAt(lg::Point local) const {
    const Part p = PartAt(local);
    return p == Part::Prev || p == Part::Next || p == Part::Dot ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 指针 / 键盘 ----
void Carousel::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || slides_.empty()) return;
    pointer_ = local;
    down_ = PartAt(local, &down_dot_);
    if (down_ == Part::Prev || down_ == Part::Next) {
        BeginPress(local, ArrowRect(down_ == Part::Prev ? -1 : 1), true);
    } else if (down_ == Part::Body && Count() > 1) {
        dragging_ = true;
        moved_ = false;
        drag_x0_ = local.x;
        drag_pos0_ = pos_.x;
        drag_index_ = index_;
        last_x_ = local.x;
        last_t_ = NowSec();
        drag_v_ = 0.0f;
    }
    Animate();
}

void Carousel::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (dragging_) {
        const float w = std::max(1.0f, absolute_.w);
        float p = drag_pos0_ - (local.x - drag_x0_) / w;
        // 两端橡皮筋：越拉越沉（最多拉出 0.18 页）
        const float last = static_cast<float>(Count() - 1);
        if (p < 0.0f) p = -0.18f * (1.0f - std::exp(p / 0.18f * 1.6f) );
        else if (p > last) p = last + 0.18f * (1.0f - std::exp(-(p - last) / 0.18f * 1.6f));
        if (std::fabs(local.x - drag_x0_) > 4.0f) moved_ = true;
        const double t = NowSec();
        const double dt = std::max(0.004, t - last_t_);   // 同帧连发的事件不放大速度
        drag_v_ = drag_v_ * 0.6f + 0.4f * static_cast<float>((local.x - last_x_) / dt);
        last_x_ = local.x;
        last_t_ = t;
        pos_.Snap(p);
        Invalidate();
        Animate();
        return;
    }
    const Part h = PartAt(local);
    if (h != hot_) {
        hot_ = h;
        Animate();
    }
}

void Carousel::OnMouseUp(lg::Point local, uint32_t) {
    const Part was = down_;
    down_ = Part::None;
    if (pressed_) EndPress();
    if (dragging_) {
        dragging_ = false;
        const float w = std::max(1.0f, absolute_.w);
        // 按住停下再松手不算甩：最后一次移动距今超过 80ms，速度清零
        if (NowSec() - last_t_ > 0.08) drag_v_ = 0.0f;
        // 甩动：速度超过 0.35 页/秒按方向翻一页（相对起拖时的页，最多一页）；否则按位置落到最近一页
        const float pages_per_s = std::clamp(-drag_v_ / w, -4.0f, 4.0f);
        int target = static_cast<int>(std::lround(pos_.x));
        if (std::fabs(pages_per_s) > 0.35f && moved_) target = drag_index_ + (pages_per_s > 0.0f ? 1 : -1);
        pos_.v = moved_ ? pages_per_s : 0.0f;   // 松手速度带进弹簧
        Go(target, true);
        return;
    }
    const Part now = PartAt(local);
    if (was == Part::Prev && now == Part::Prev) Go(index_ - 1, true);
    else if (was == Part::Next && now == Part::Next) Go(index_ + 1, true);
    else if (was == Part::Dot && now == Part::Dot) Go(down_dot_, true);
    Animate();
}

void Carousel::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = Part::None;
    Animate();
}

bool Carousel::OnKey(uint32_t vk) {
    if (!Enabled() || Count() < 2) return false;
    switch (vk) {
    case kVkLeft: Go(index_ - 1, true); return true;
    case kVkRight: Go(index_ + 1, true); return true;
    case kVkHome: Go(0, true); return true;
    case kVkEnd: Go(Count() - 1, true); return true;
    default: return false;
    }
}

bool Carousel::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const float to = static_cast<float>(index_);
    const float shown = hovered_ || dragging_ || FocusVisible() ? 1.0f : 0.0f;
    if (still) {
        if (!dragging_) pos_.Snap(to);
        head_.Snap(to);
        tail_.Snap(to);
        arrows_.Snap(shown);
        return moving;
    }
    if (!dragging_) moving = pos_.Step(to, kPage, dt) || moving;
    else moving = true;
    // 页码液珠跟着页面走（拖动时也跟手）
    const float aim = dragging_ ? std::clamp(pos_.x, 0.0f, static_cast<float>(Count() - 1)) : to;
    moving = head_.Step(aim, kHead, dt) || moving;
    moving = tail_.Step(aim, kTail, dt) || moving;
    moving = arrows_.Step(shown, kArrows, dt) || moving;
    return moving;
}

// ---- 绘制 ----
void Carousel::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }
void Carousel::Draw(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

// 一页的图片层（图 + 底部渐暗），slot 为该页此刻的位置；透镜里会按放大变换再画一次。
void Carousel::PaintSlide(lg::Painter& painter, int i, const lg::Rect& slot) {
    Slide& s = slides_[static_cast<size_t>(i)];
    const lg::Rect f = Frame();
    const float w = f.w;
    const float off = slot.x - f.x;
    const lg::Color scrim{0.02f, 0.03f, 0.06f, 1.0f};
    if (!s.image.Empty()) {
        const lg::Size px = s.image.PixelSize();
        const float k = std::max(w / std::max(1.0f, px.w), f.h / std::max(1.0f, px.h)) * 1.06f;
        const float iw = px.w * k, ih = px.h * k;
        const float cx = slot.x + w * 0.5f - off * kParallax;
        s.image.Draw(painter, {cx - iw * 0.5f, f.y + (f.h - ih) * 0.5f, iw, ih});
    }
    // 底部渐暗：衬标题与页码
    const float sh = std::min(f.h * 0.55f, 170.0f);
    painter.FillRoundedRectLinear({slot.x, f.Bottom() - sh, w, sh}, 0.0f, Fade(scrim, 0.0f), Fade(scrim, 0.5f));
}

// 透镜玻璃：阴影 → 珠内放大重画脚下的图片 → 霜 → 内凹高光 + 细亮边。
void Carousel::PaintLens(lg::Painter& painter, const lg::Rect& r, float magnify, float a) {
    if (a <= 0.01f) return;
    const lg::Rect f = Frame();
    const float rad = r.h * 0.5f;
    const lg::Point c{r.x + r.w * 0.5f, r.y + r.h * 0.5f};
    const lg::Color white{1, 1, 1, 1}, ink{0.0f, 0.02f, 0.06f, 1.0f};
    // 落在图片上的软影（偏下）
    painter.FillRoundedRect({r.x - 0.5f, r.y + 1.5f, r.w + 1.0f, r.h + 1.0f}, rad + 0.5f, Fade(ink, 0.16f * a));
    painter.PushOpacity(a);
    painter.PushRoundedClip(r, rad);
    painter.PushScale(c, magnify, magnify);
    for (int i = 0; i < Count(); ++i) {
        const float off = (static_cast<float>(i) - pos_.x) * f.w;
        if (off <= -f.w || off >= f.w) continue;
        const lg::Rect slot{f.x + off, f.y, f.w, f.h};
        painter.PushClip(slot);
        PaintSlide(painter, i, slot);
        painter.PopClip();
    }
    painter.PopTransform();
    // 霜：上亮下透，让珠子在亮图和暗图上都读得出来
    painter.FillRoundedRectLinear(r, rad, Fade(white, 0.30f), Fade(white, 0.10f));
    // 底缘一圈聚光（透镜把光收到下沿）
    painter.FillRoundedRectRadial(r, rad, {c.x, r.Bottom() - rad * 0.35f}, rad * 1.1f, Fade(white, 0.18f), Fade(white, 0.0f), 0.2f);
    painter.PopRoundedClip();
    painter.DrawInnerLight(r, rad, Fade(white, 0.75f), Fade(ink, 0.22f));
    painter.StrokeRoundedRect(r, rad, Fade(white, 0.30f), 1.0f);
    painter.PopOpacity();
}

void Carousel::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const lg::Rect f = Frame();
    const float w = f.w;
    const float alpha = Enabled() ? 1.0f : 0.5f;
    const lg::Color white{1, 1, 1, 1};
    const lg::Color scrim{0.02f, 0.03f, 0.06f, 1.0f};

    if (prepare) painter.PrepareRoundedClip(f, radius_);
    else {
        // 空画框：一块安静的底
        painter.FillRoundedRect(f, radius_, dark ? lg::Color{1, 1, 1, 0.04f} : lg::Color{0.1f, 0.12f, 0.2f, 0.05f});
        painter.PushRoundedClip(f, radius_);
    }

    for (int i = 0; i < Count(); ++i) {
        Slide& s = slides_[static_cast<size_t>(i)];
        const float off = (static_cast<float>(i) - pos_.x) * w;
        if (off <= -w || off >= w) continue;
        const lg::Rect slot{f.x + off, f.y, w, f.h};
        // 文字：随页面走，再多一点视差（标题领先）
        const float tx = slot.x + 28.0f + off * 0.12f;
        s.title_run.Set(s.title, 22.0f, type::kSemibold);
        s.caption_run.Set(s.caption, 14.0f, type::kRegular);
        const float cap_h = s.caption.empty() ? 0.0f : s.caption_run.Size().h + 4.0f;
        const lg::Point title_at{std::round(tx), std::round(f.Bottom() - 52.0f - cap_h - s.title_run.Size().h)};
        const lg::Point cap_at{std::round(tx), std::round(f.Bottom() - 52.0f - s.caption_run.Size().h)};
        const float vis = kit::Saturate(1.0f - std::fabs(off) / w * 1.6f);
        if (prepare) {
            if (!s.title.empty()) s.title_run.Prepare(painter, title_at, Fade(white, vis * alpha), scrim);
            if (!s.caption.empty()) s.caption_run.Prepare(painter, cap_at, Fade(white, 0.8f * vis * alpha), scrim);
            continue;
        }
        painter.PushClip(slot);
        PaintSlide(painter, i, slot);
        if (!s.title.empty()) s.title_run.Draw(painter, title_at, Fade(white, vis * alpha), scrim);
        if (!s.caption.empty()) s.caption_run.Draw(painter, cap_at, Fade(white, 0.8f * vis * alpha), scrim);
        painter.PopClip();
    }

    // 玻璃浮在图片上：页码胶囊 + 箭头珠。
    // 玻璃折射的是它脚下的这张图（不是页面背景）：珠内把图片按珠心放大重画 = 透镜，
    // 再罩一层上亮下透的霜、沿圆角的内凹高光和一圈细亮边。
    if (Count() > 1) {
        const lg::Rect pager = PagerRect();
        if (prepare) painter.PrepareRoundedClip(pager, pager.h * 0.5f);
        else PaintLens(painter, pager, 1.14f, alpha);
        if (!prepare) {
            for (int i = 0; i < Count(); ++i) {
                const lg::Point d = DotCenter(i);
                painter.FillRoundedRect(CenterRect(d.x, d.y, kDot, kDot), kDot, Fade(white, 0.55f * alpha));
            }
            // 当前页：白色液珠（前头 + 尾巴，smooth-min 融合；几乎重合时半径收到 0）
            const lg::Point d0 = DotCenter(0);
            const float hx = d0.x + head_.x * kDotGap, tx = d0.x + tail_.x * kDotGap;
            const float gap = std::fabs(hx - tx);
            const float sep = kit::Smooth(0.0f, kDotGap * 2.5f, gap);
            const lg::Rect head = CenterRect(hx, d0.y, kPill * (1.0f - 0.15f * sep), kDot + 0.5f);
            const float th = (kDot + 0.5f) * (1.0f - 0.35f * sep);
            const lg::Rect tail = CenterRect(tx, d0.y, std::max(th, kPill * (1.0f - sep)), th);
            painter.FillRoundedRect(head, head.h * 0.5f, Fade(white, 0.97f * alpha));
            if (gap > 0.5f) {
                painter.FillRoundedRect(tail, tail.h * 0.5f, Fade(white, 0.97f * alpha));
                // 颈：两滴之间一条随距离变细的液柱（分开超过 2.5 个点距就断）
                if (sep < 0.98f) {
                    const float neck = th * 0.9f * (1.0f - sep);
                    const lg::Rect n{std::min(hx, tx), d0.y - neck, gap, neck * 2.0f};
                    painter.FillRoundedRect(n, neck, Fade(white, 0.97f * alpha));
                }
            }
        }

        const float a = kit::Saturate(arrows_.x) * alpha;
        if (a > 0.01f) {
            for (int dir : {-1, 1}) {
                const bool can = dir < 0 ? index_ > 0 : index_ < Count() - 1;
                const float k = can ? 1.0f : 0.4f;
                lg::Rect r = ArrowRect(dir);
                const bool hot = hot_ == (dir < 0 ? Part::Prev : Part::Next);
                const bool down = down_ == (dir < 0 ? Part::Prev : Part::Next);
                const float grow = (hot && can ? 1.5f : 0.0f) - (down ? 1.5f * kit::Saturate(press_.x) : 0.0f);
                r = CenterRect(r.x + r.w * 0.5f + (1.0f - a) * 10.0f * dir, r.y + r.h * 0.5f, kArrow + grow, kArrow + grow);
                if (prepare) {
                    painter.PrepareRoundedClip(r, r.h * 0.5f);
                    continue;
                }
                // 按下时透镜更凸（放大更多），松开弹回
                PaintLens(painter, r, 1.22f + (down ? 0.08f * kit::Saturate(press_.x) : 0.0f), a * k);
                // chevron 0° 朝下、顺时针为正：左 = 90°，右 = −90°
                painter.DrawChevron({r.x + r.w * 0.5f + (dir < 0 ? -1.0f : 1.0f), r.y + r.h * 0.5f}, 18.0f,
                                    dir < 0 ? 90.0f : -90.0f, Fade(white, 0.96f * a * k), 1.8f);
            }
        }
    }
    if (prepare) return;
    painter.PopRoundedClip();
    if (FocusVisible()) DrawFocusRing(painter, f, radius_, 2.0f);
}

}  // namespace lg
