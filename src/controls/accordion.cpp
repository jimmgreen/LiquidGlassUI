// accordion.cpp —— glass-accordion.tsx：bindPills（MORPH / LABEL / CONTENT / CONTROL）与 bindTiles（STIFFNESS / DAMPING / GAP / CORNER / ANSWER）。
#include "lg/Accordion.h"
#include "lg/Type.h"
#include "pane_glass.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
// ---- 药丸（PILL / LABEL / CARD / CONTENT）----
constexpr float kPillH = 56.0f;            // h-14
constexpr float kPillR = 28.0f;            // rounded-[28px]
constexpr float kLabelPs = 14.0f, kLabelPe = 32.0f, kLabelIcon = 28.0f, kLabelGap = 12.0f;   // ps-3.5 pe-8 size-7 gap-3
constexpr float kCardPad = 28.0f;          // p-7
constexpr float kCardMax = 400.0f;         // max-w-[min(25rem,100cqw-5rem)]
constexpr float kListGap = 12.0f;          // gap-3
constexpr float kRootPadX = 16.0f;         // px-4
constexpr float kRootGap = 24.0f;          // sm:gap-6
constexpr float kCtl = 36.0f, kCtlGap = 20.0f;   // size-9，gap-5
constexpr float kLine = 24.0f;             // text-base
// MORPH：0.45 s cubic-bezier(0.645, 0.045, 0.355, 1)；quick 0.3 / 0.25。
constexpr float kMorph = 0.45f, kMorphClose = 0.45f, kMorphQuick = 0.3f, kMorphQuickClose = 0.25f;
// ---- 方块（TILE / ANSWER）----
constexpr float kTileMax = 448.0f;         // max-w-md
constexpr float kTilePadX = 24.0f;         // px-6
constexpr float kTrigPadY = 10.0f;         // py-2.5
constexpr float kChev = 16.0f, kChevGap = 16.0f;   // size-4，gap-4
constexpr float kAnswerLine = 26.0f;       // leading-relaxed
constexpr float kAnswerPadB = 10.0f;       // pb-2.5
constexpr float kAnswerBlur = 2.0f;        // 答案出场的模糊
// GLOW 的 select 值：选择 / 打开的光是 0.45 次按下，范围 1.6 × 高，淡出时再扩散 1.2 × 高。
constexpr float kGlowSelect = 0.45f, kSelectReach = 1.6f, kSelectSpread = 1.2f;
constexpr float kGap = 10.0f, kCorner = 18.0f;
constexpr float kStiff = 300.0f, kDampBounce = 20.0f, kDampFlat = 35.0f;
constexpr float kStiffQuick = 545.0f, kDampQuickBounce = 35.0f, kDampQuickFlat = 47.0f;

constexpr uint32_t kVkReturn = 0x0D, kVkEscape = 0x1B, kVkSpace = 0x20, kVkEnd = 0x23, kVkHome = 0x24, kVkUp = 0x26,
                   kVkDown = 0x28;

float Bezier(float x1, float y1, float x2, float y2, float x) noexcept {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    auto bx = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * x1 + 3.0f * (1 - t) * t * t * x2 + t * t * t; };
    auto by = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * y1 + 3.0f * (1 - t) * t * t * y2 + t * t * t; };
    float lo = 0.0f, hi = 1.0f, t = x;
    for (int i = 0; i < 24; ++i) {
        t = (lo + hi) * 0.5f;
        if (bx(t) < x) lo = t;
        else hi = t;
    }
    return by(t);
}
float Morph(float x) noexcept { return Bezier(0.645f, 0.045f, 0.355f, 1.0f, x); }
lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
bool In(const lg::Rect& r, lg::Point p) noexcept {
    return p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom();
}

// 两种字重的一段文字（“**标题.** 正文”）按宽度折行。natural = 不折行时的宽度。
struct Piece {
    std::wstring word;
    bool bold;
};
float Width(const std::wstring& s, float size, uint16_t weight) {
    if (s.empty()) return 0.0f;
    TextRun probe;
    probe.Set(s, size, weight);
    return probe.Size().w;
}
template <class LineT>
std::vector<LineT> WrapMixed(const std::wstring& bold, const std::wstring& rest, float size, uint16_t wb, uint16_t wr,
                             float max_w, float& natural) {
    std::vector<Piece> words;
    auto split = [&](const std::wstring& s, bool b) {
        size_t pos = 0;
        while (pos < s.size()) {
            while (pos < s.size() && s[pos] == L' ') ++pos;
            if (pos >= s.size()) break;
            size_t end = s.find(L' ', pos);
            if (end == std::wstring::npos) end = s.size();
            words.push_back({s.substr(pos, end - pos), b});
            pos = end;
        }
    };
    split(bold, true);
    split(rest, false);
    auto measure = [&](const std::wstring& b, const std::wstring& r) {
        return Width(b, size, wb) + Width(r, size, wr);
    };
    std::vector<LineT> lines;
    std::wstring lb, lr;
    natural = 0.0f;
    {
        std::wstring ab, ar;
        for (const Piece& p : words) {
            if (p.bold) ab += (ab.empty() ? L"" : L" ") + p.word;
            else ar += ((ab.empty() && ar.empty()) ? L"" : L" ") + p.word;
        }
        natural = std::ceil(measure(ab, ar));
    }
    for (const Piece& p : words) {
        std::wstring cb = lb, cr = lr;
        const bool empty = cb.empty() && cr.empty();
        if (p.bold) cb += (empty ? L"" : L" ") + p.word;
        else cr += (empty ? L"" : L" ") + p.word;
        if (!empty && measure(cb, cr) > max_w + 0.5f) {
            LineT l;
            l.bold = lb;
            l.rest = lr;
            lines.push_back(std::move(l));
            lb.clear();
            lr.clear();
            if (p.bold) lb = p.word;
            else lr = p.word;
        } else {
            lb = cb;
            lr = cr;
        }
    }
    if (!lb.empty() || !lr.empty()) {
        LineT l;
        l.bold = lb;
        l.rest = lr;
        lines.push_back(std::move(l));
    }
    return lines;
}

// 质量 1 的弹簧，0.25 ms 切片（粗了会少掉一点回弹）。返回是否还在动。
bool StepSpring(Accordion::Spr& s, float k, float c, float dt) {
    if (s.x == s.to && s.v == 0.0f) return false;
    const int slices = std::max(1, static_cast<int>(std::ceil(dt / 0.00025f)));
    const float h = dt / static_cast<float>(slices);
    for (int i = 0; i < slices; ++i) {
        s.v += (-k * (s.x - s.to) - c * s.v) * h;
        s.x += s.v * h;
    }
    if (std::fabs(s.x - s.to) < 0.05f && std::fabs(s.v) < 0.5f) {
        s.x = s.to;
        s.v = 0.0f;
        return false;
    }
    return true;
}

// head：从当前值奔向新尺寸；半路掉头时，回程按来程的完成度缩短（CSS transition 反向的做法）。
void Head(Accordion::Side& s, float from, float to, float open_s, float close_s) {
    const bool back = s.t < s.d && std::fabs(to - s.from) < 0.5f;
    const float come = s.d > 0.0f ? Morph(std::min(1.0f, s.t / s.d)) : 1.0f;
    s.k = back ? std::clamp(come * s.k + (1.0f - s.k), 0.0f, 1.0f) : 1.0f;
    s.from = s.x = from;
    s.to = to;
    s.t = 0.0f;
    s.d = (to >= from ? open_s : close_s) * s.k;
}
bool Walk(Accordion::Side& s, float dt) {
    s.t += dt;
    if (s.t >= s.d) {
        s.x = s.to;
        return false;
    }
    s.x = s.from + (s.to - s.from) * Morph(s.t / s.d);
    return true;
}

void PlusCircle(lg::Painter& painter, const lg::Rect& r, lg::Color ink) {
    const float k = r.w / 24.0f;
    const lg::Point c{r.x + 12.0f * k, r.y + 12.0f * k};
    const float sw = 1.5f * k;
    painter.DrawArc(c, 10.0f * k, 0.0f, 360.0f, ink, sw);
    painter.DrawLine({c.x - 4.0f * k, c.y}, {c.x + 4.0f * k, c.y}, ink, sw);
    painter.DrawLine({c.x, c.y - 4.0f * k}, {c.x, c.y + 4.0f * k}, ink, sw);
}
}  // namespace

// 上 / 下 / 关闭钮：网站的 Escape 在手风琴根上处理（键盘事件冒泡上来），焦点在钮上时也要能关；
// 关闭钮按下后焦点回到手风琴（网站：回到药丸）。
class CtlButton final : public Button {
public:
    using Button::Button;
    std::function<bool()> escape;

protected:
    bool OnKey(uint32_t vk) override {
        if (vk == kVkEscape && escape && escape()) return true;
        return Button::OnKey(vk);
    }
};

// ---- Fade ----

float Accordion::Fade::Value() const noexcept {
    if (dur <= 0.0f) return t >= delay ? to : from;
    const float p = std::clamp((t - delay) / dur, 0.0f, 1.0f);
    return from + (to - from) * Bezier(x1, y1, x2, y2, p);
}
void Accordion::Fade::Go(float target, float delay_s, float dur_s) noexcept {
    if (std::fabs(target - to) < 1e-4f && t < delay + dur) return;
    from = Value();
    to = target;
    t = 0.0f;
    delay = delay_s;
    dur = dur_s;
}
void Accordion::Fade::Snap(float v) noexcept {
    from = to = v;
    t = delay = dur = 0.0f;
}
bool Accordion::Fade::Step(float dt) noexcept {
    if (t >= delay + dur) return false;
    t += dt;
    return t < delay + dur;
}

// ---- 构造 / 设置 ----

Accordion::Accordion() {
    auto& prev = Add<CtlButton>(L"");
    auto& next = Add<CtlButton>(L"");
    auto& close = Add<CtlButton>(L"");
    prev_ = &prev;
    next_ = &next;
    close_ = &close;
    for (CtlButton* c : {&prev, &next, &close}) {
        c->escape = [this]() {
            if (Value() < 0) return false;
            focus_ = Value();
            Close();
            Focus();
            return true;
        };
    }
    prev_->Icon(lg::Icon::KitChevronUp).Pull(false).OnClick([this]() { Step(-1); });
    next_->Icon(lg::Icon::KitChevronDownBold).Pull(false).OnClick([this]() { Step(1); });
    close_->Icon(lg::Icon::KitCloseBold).Pull(false).OnClick([this]() {
        focus_ = std::max(0, Value());
        Close();
        Focus();
    });
    prev_->AccessibleName(L"Previous");
    next_->AccessibleName(L"Next");
    close_->AccessibleName(L"Close");
    for (Button* b : {prev_, next_, close_}) b->Visible(false);
    ctl_op_.Snap(0.0f);
    ctl_scale_.Snap(0.9f);
}

Accordion::~Accordion() = default;

Accordion& Accordion::Variant(AccordionVariant variant) {
    variant_ = variant;
    started_ = false;
    for (Entry& e : items_) e.laid_w = -1.0f;
    RelayoutParent();
    return *this;
}

Accordion& Accordion::Item(std::wstring_view title, std::wstring_view text, bool open) {
    Entry e;
    e.title = std::wstring(title);
    e.text = std::wstring(text);
    e.open = open;
    e.label.Snap(open ? 0.0f : 1.0f);
    e.content.Snap(open ? 1.0f : 0.0f);
    e.chevron.Snap(open ? 1.0f : 0.0f);
    e.chevron.x1 = 0.4f, e.chevron.y1 = 0.0f, e.chevron.x2 = 0.2f, e.chevron.y2 = 1.0f;   // Tailwind 默认缓动
    e.answer.Snap(open ? 1.0f : 0.0f);
    e.answer.x1 = 0.22f, e.answer.y1 = 1.0f, e.answer.x2 = 0.36f, e.answer.y2 = 1.0f;
    items_.push_back(std::move(e));
    if (!multiple_ && open) {
        for (size_t i = 0; i + 1 < items_.size(); ++i) items_[i].open = false;
    }
    started_ = false;
    RelayoutParent();
    return *this;
}

Accordion& Accordion::StageHeight(float h) {
    stage_h_ = h;
    RelayoutParent();
    return *this;
}
Accordion& Accordion::MaxWidth(float w) {
    max_w_ = w;
    RelayoutParent();
    return *this;
}
Accordion& Accordion::Bounce(bool on) {
    bounce_ = on;
    return *this;
}
Accordion& Accordion::Quick(bool on) {
    quick_ = on;
    return *this;
}
Accordion& Accordion::Multiple(bool on) {
    multiple_ = on;
    return *this;
}
Accordion& Accordion::Collapsible(bool on) {
    collapsible_ = on;
    return *this;
}
Accordion& Accordion::Under(UnderFn fn) {
    under_ = std::move(fn);
    return *this;
}
Accordion& Accordion::OnValueChange(std::function<void(int)> fn) {
    on_change_ = std::move(fn);
    return *this;
}

int Accordion::Value() const {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].open) return static_cast<int>(i);
    }
    return -1;
}

void Accordion::Open(int index) { SetOpen(index, true); }

void Accordion::Close() {
    bool any = false;
    for (Entry& e : items_) {
        any = any || e.open;
        e.open = false;
    }
    if (!any) return;
    Aim(false);
    Changed();
}

void Accordion::SetOpen(int index, bool open) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    Entry& e = items_[static_cast<size_t>(index)];
    if (e.open == open) return;
    if (!open && !collapsible_) {
        int n = 0;
        for (const Entry& x : items_) n += x.open ? 1 : 0;
        if (n <= 1) return;
    }
    if (open && !multiple_) {
        for (Entry& x : items_) x.open = false;
    }
    e.open = open;
    Aim(false);
    Changed();
}

void Accordion::Changed() {
    SyncControls();
    if (on_change_) on_change_(Value());
    Animate();
    Invalidate();
}

int Accordion::Next(int offset) const {
    int i = Value();
    if (i < 0) return -1;
    i += offset;
    return i >= 0 && i < static_cast<int>(items_.size()) ? i : -1;
}

void Accordion::Step(int offset) {
    const int to = Next(offset);
    if (to < 0) return;
    focus_ = to;
    for (Entry& x : items_) x.open = false;
    items_[static_cast<size_t>(to)].open = true;
    Aim(false);
    Changed();
}

// ---- 布局 ----

lg::Size Accordion::Measure(lg::Size available, const lg::Theme& theme) {
    for (size_t i = 0; i < 3; ++i) MeasureChildAt(i, {kCtl, kCtl}, theme);
    const bool pills = variant_ == AccordionVariant::Pills;
    float w = max_w_ > 0.0f ? max_w_ : 576.0f;
    if (std::isfinite(available.w) && available.w > 0.0f) w = std::min(w, available.w);
    const float h = stage_h_ > 0.0f ? stage_h_ : (pills ? 544.0f : 480.0f);
    return {w, h};
}

lg::Rect Accordion::Stage() const { return AbsoluteBounds(); }

void Accordion::Layout(Entry& e) {
    const lg::Rect a = Stage();
    if (std::fabs(e.laid_w - a.w) < 0.5f) return;
    e.laid_w = a.w;
    float natural = 0.0f;
    if (variant_ == AccordionVariant::Pills) {
        e.label_run.Set(e.title, type::kSubtitle, type::kMedium);
        e.label_w = std::ceil(kLabelPs + kLabelIcon + kLabelGap + e.label_run.Size().w + kLabelPe);
        // 卡片宽 = 内容自己的宽（w-max），不超过 min(400, 容器内宽 − 80)。
        const float max_card = std::max(160.0f, std::min(kCardMax, a.w - 2.0f * kRootPadX - 80.0f));
        e.lines = WrapMixed<Line>(e.title + L".", e.text, 16.0f, 500, 400, max_card - 2.0f * kCardPad, natural);
        e.card_w = std::min(max_card, natural + 2.0f * kCardPad);
        e.card_h = 2.0f * kCardPad + kLine * static_cast<float>(std::max<size_t>(1, e.lines.size()));
    } else {
        const float inner = std::min(kTileMax, a.w) - 2.0f * kTilePadX;
        e.head_lines = WrapMixed<Line>(e.title, L"", 16.0f, 600, 400, inner - kChev - kChevGap, natural);
        e.trigger_h = 2.0f * kTrigPadY + kLine * static_cast<float>(std::max<size_t>(1, e.head_lines.size()));
        e.lines = WrapMixed<Line>(L"", e.text, 16.0f, 400, 400, inner, natural);
        e.answer_h = kAnswerLine * static_cast<float>(e.lines.size()) + kAnswerPadB;
    }
}

void Accordion::Arrange(const lg::Rect& absolute) {
    lg::Panel::Arrange(absolute);
    for (Entry& e : items_) Layout(e);
    if (!started_) {
        started_ = true;
        Aim(true);
        SyncControls();
        ctl_op_.Snap(ctl_op_.to);
        ctl_scale_.Snap(ctl_scale_.to);
    }
    // 子级 bounds 是相对本控件的；ArrangeChildAt 再排到绝对坐标。
    const lg::Rect a = Stage();
    const float cy = a.h * 0.5f;
    SetChildBounds(*prev_, {kRootPadX, std::round(cy - kCtl - kCtlGap * 0.5f), kCtl, kCtl});
    SetChildBounds(*next_, {kRootPadX, std::round(cy + kCtlGap * 0.5f), kCtl, kCtl});
    SetChildBounds(*close_, {a.w - 16.0f - kCtl, 16.0f, kCtl, kCtl});
    for (size_t i = 0; i < 3; ++i) ArrangeChildAt(i);
}

void Accordion::Aim(bool still) {
    const bool reduced = MotionScale() <= 0.0f;
    // 首次排版前（如构造时 SetOpen 默认展开）一律直接到位：网站的柔光不在初见时亮。
    const bool jump = still || reduced || !started_;
    if (variant_ == AccordionVariant::Pills) {
        const float open_s = quick_ ? kMorphQuick : kMorph, close_s = quick_ ? kMorphQuickClose : kMorphClose;
        for (Entry& e : items_) {
            const bool target_open = e.open;
            const float tw = target_open ? e.card_w : e.label_w, th = target_open ? e.card_h : kPillH;
            if (target_open == e.aimed && !jump) continue;
            // 打开的药丸边长边亮起柔光（网站 lightGlass：按在中心、没有按下的光；高度取药丸此刻的高）。
            if (target_open && !e.aimed && !jump) LightUp(e, e.moving ? e.h.x : kPillH);
            e.aimed = target_open;
            // 标签马上走（150 ms 缩到 90%），卡片缩回 200 ms 后再回来；内容 150 ms 后来、150 ms 走。
            if (target_open) {
                e.label.Go(0.0f, 0.0f, 0.15f);
                e.content.Go(1.0f, quick_ ? 0.1f : 0.15f, quick_ ? 0.2f : 0.4f);
                e.content.x1 = quick_ ? 0.23f : 0.0f, e.content.y1 = quick_ ? 1.0f : 0.0f;
                e.content.x2 = quick_ ? 0.32f : 0.58f, e.content.y2 = 1.0f;
            } else {
                e.label.Go(1.0f, quick_ ? 0.15f : 0.2f, quick_ ? 0.15f : 0.3f);
                e.content.Go(0.0f, 0.0f, quick_ ? 0.12f : 0.15f);
            }
            if (jump) {
                e.label.Snap(target_open ? 0.0f : 1.0f);
                e.content.Snap(target_open ? 1.0f : 0.0f);
                e.moving = false;
                continue;
            }
            const float fw = e.moving ? e.w.x : (target_open ? e.label_w : e.card_w);
            const float fh = e.moving ? e.h.x : (target_open ? kPillH : e.card_h);
            Head(e.w, fw, tw, open_s, close_s);
            Head(e.h, fh, th, open_s, close_s);
            e.moving = true;
        }
    } else {
        const size_t n = items_.size();
        for (size_t i = 0; i < n; ++i) {
            Entry& e = items_[i];
            // 打开的方块离开邻居时亮起柔光（同上，高度取方块此刻的高）。
            if (e.open && !e.aimed && !jump) LightUp(e, e.trigger_h + std::max(0.0f, e.height.x));
            e.aimed = e.open;
            const bool above = i > 0 && items_[i - 1].open;
            const bool below = i + 1 < n && items_[i + 1].open;
            const float rmt = e.open ? kGap : (i == 0 || above ? 0.0f : -1.0f);
            const float rmb = e.open ? kGap : 0.0f;
            const float rtop = e.open || i == 0 || above ? kCorner : 0.0f;
            const float rbot = e.open || i + 1 == n || below ? kCorner : 0.0f;
            e.mt.to = rmt;
            e.mb.to = rmb;
            e.top.to = rtop;
            e.bottom.to = rbot;
            if (e.open) {
                if (!e.settled) e.height.to = e.answer_h;
            } else {
                if (e.settled) {
                    e.height.x = e.answer_h;
                    e.height.v = 0.0f;
                    e.settled = false;
                }
                e.height.to = 0.0f;
            }
            e.chevron.Go(e.open ? 1.0f : 0.0f, 0.0f, 0.2f);
            e.answer.Go(e.open ? 1.0f : 0.0f, 0.0f, 0.3f);
            if (jump) {
                for (Spr* s : {&e.height, &e.mt, &e.mb, &e.top, &e.bottom}) {
                    s->x = s->to;
                    s->v = 0.0f;
                }
                if (e.open) e.settled = true;
                e.chevron.Snap(e.open ? 1.0f : 0.0f);
                e.answer.Snap(e.open ? 1.0f : 0.0f);
            }
        }
    }
    Animate();
}

void Accordion::SyncControls() {
    const bool pills = variant_ == AccordionVariant::Pills;
    const bool shown = pills && Value() >= 0;
    if (shown) {
        for (Button* b : {prev_, next_, close_}) b->Visible(true);
        ctl_op_.Go(1.0f, 0.0f, 0.15f);
        ctl_scale_.Go(1.0f, 0.0f, 0.25f);
    } else {
        ctl_op_.Go(0.0f, 0.0f, 0.15f);
        ctl_scale_.Go(0.9f, 0.0f, 0.15f);
    }
    prev_->Enabled(Next(-1) >= 0);
    next_->Enabled(Next(1) >= 0);
    if (!pills) {
        for (Button* b : {prev_, next_, close_}) b->Visible(false);
    }
}

float Accordion::PillsHeight() const {
    float h = 0.0f;
    for (size_t i = 0; i < items_.size(); ++i) {
        const Entry& e = items_[i];
        h += e.moving ? e.h.x : (e.open ? e.card_h : kPillH);
        if (i + 1 < items_.size()) h += kListGap;
    }
    return h;
}

lg::Rect Accordion::PillRect(size_t index) const {
    const lg::Rect a = Stage();
    const float x = a.x + kRootPadX + kCtl + kRootGap;
    float y = a.y + (a.h - PillsHeight()) * 0.5f;
    for (size_t i = 0; i < items_.size(); ++i) {
        const Entry& e = items_[i];
        const float w = e.moving ? e.w.x : (e.open ? e.card_w : e.label_w);
        const float h = e.moving ? e.h.x : (e.open ? e.card_h : kPillH);
        if (i == index) return {x, y, w, h};
        y += h + kListGap;
    }
    return {};
}

float Accordion::TilesHeight() const {
    float h = 0.0f;
    for (const Entry& e : items_) {
        const float ph = e.settled ? e.answer_h : e.height.x;
        h += e.mt.x + e.trigger_h + std::max(0.0f, ph) + std::min(0.0f, ph) + e.mb.x;
    }
    return h;
}

lg::Rect Accordion::TileRect(size_t index) const {
    const lg::Rect a = Stage();
    const float w = std::min(kTileMax, a.w);
    const float x = a.x + (a.w - w) * 0.5f;
    float y = a.y + (a.h - TilesHeight()) * 0.5f;
    for (size_t i = 0; i < items_.size(); ++i) {
        const Entry& e = items_[i];
        const float ph = e.settled ? e.answer_h : e.height.x;
        y += e.mt.x;
        const float h = e.trigger_h + std::max(0.0f, ph);
        if (i == index) return {x, y, w, h};
        y += h + std::min(0.0f, ph) + e.mb.x;
    }
    return {};
}

// ---- 动画 ----

bool Accordion::OnAnimate(float dt) {
    bool moving = lg::Panel::OnAnimate(dt);
    dt = std::clamp(dt, 0.0f, 0.064f);
    if (variant_ == AccordionVariant::Pills) {
        for (Entry& e : items_) {
            if (e.moving) {
                const bool wide = Walk(e.w, dt);
                const bool tall = Walk(e.h, dt);
                e.moving = wide || tall;
                moving = true;
            }
            moving = e.label.Step(dt) || moving;
            moving = e.content.Step(dt) || moving;
        }
    } else {
        const float k = quick_ ? kStiffQuick : kStiff;
        const float c = bounce_ ? (quick_ ? kDampQuickBounce : kDampBounce) : (quick_ ? kDampQuickFlat : kDampFlat);
        for (Entry& e : items_) {
            const bool h = StepSpring(e.height, k, c, dt);
            bool edges = false;
            for (Spr* s : {&e.mt, &e.mb, &e.top, &e.bottom}) edges = StepSpring(*s, k, c, dt) || edges;
            if (!h && e.height.to > 0.0f && !e.settled) e.settled = true;
            moving = moving || h || edges;
            moving = e.chevron.Step(dt) || moving;
            moving = e.answer.Step(dt) || moving;
        }
    }
    // 柔光：上升 → 保持 hold → 淡出并扩散（GLOW 的弹簧）。
    const bool still = MotionScale() <= 0.0f;
    for (Entry& e : items_) {
        if (e.glow.x <= 0.004f && e.glow_hold <= 0.0f && e.glow_level <= 0.0f) continue;
        if (still) {
            e.glow.Snap(0.0f);
            e.spread.Snap(0.0f);
            e.glow_hold = e.glow_level = 0.0f;
            continue;
        }
        const bool lit = e.glow_hold > 0.0f;
        e.glow_hold = std::max(0.0f, e.glow_hold - dt);
        const kit::GlowSet& t = kit::kGlow;
        const bool a = e.glow.Step(lit ? e.glow_level : 0.0f, {lit ? t.rise_speed : t.fade_speed, 1.0f}, dt);
        const bool b = e.spread.Step(lit || e.glow.x > 0.004f ? 1.0f : 0.0f, {t.spread_speed, 1.0f}, dt);
        if (lit || a || (b && e.glow.x > 0.004f)) moving = true;
        else e.glow_level = 0.0f;
    }
    const bool c1 = ctl_op_.Step(dt);
    const bool c2 = ctl_scale_.Step(dt);
    if (c1 || c2) moving = true;
    else if (ctl_op_.to <= 0.0f && prev_->Visible()) {
        for (Button* b : {prev_, next_, close_}) b->Visible(false);
    }
    Invalidate();
    return moving;
}

void Accordion::PushChildDrawAt(size_t index, lg::Painter& painter) const {
    if (index > 2) return;
    const lg::Control* c = ChildAt(index);
    if (!c) return;
    const lg::Rect& r = c->AbsoluteBounds();
    painter.PushOpacity(std::clamp(ctl_op_.Value(), 0.0f, 1.0f));
    const float s = ctl_scale_.Value();
    painter.PushScale({r.x + r.w * 0.5f, r.y + r.h * 0.5f}, s, s);
}

void Accordion::PopChildDrawAt(size_t index, lg::Painter& painter) const {
    if (index > 2) return;
    if (!ChildAt(index)) return;
    painter.PopTransform();
    painter.PopOpacity();
}

// ---- 绘制 ----

void Accordion::LightUp(Entry& e, float height) {
    // 还亮着的光从它现在的范围继续扩散，只有新光从小开始；连按叠加到 stack 为止。
    if (e.glow.x < 0.08f) e.spread.Snap(0.0f);
    e.glow_h = std::max(1.0f, height);
    e.glow_level = std::min(std::max(e.glow.x, 0.0f) + kGlowSelect, kit::kGlow.stack);
    e.glow_hold = kit::kGlow.hold;
}

void Accordion::PaintGlassRect(lg::Painter& painter, const lg::Rect& r, float top_r, float bottom_r, bool dark,
                               lg::Color surface, const Entry& e) {
    // 柔光（相对玻璃中心）：选择的光——宽而软，范围 (1.6 + 1.2 × 扩散) × 高，亮度 0.45 次按下。
    GlassLight light{};
    const bool glowing = e.glow.x > 0.004f;
    if (glowing) {
        light.glow_radius = e.glow_h * (kSelectReach + kSelectSpread * std::clamp(e.spread.x, 0.0f, 1.0f));
        light.glow_amount = std::max(0.0f, e.glow.x) * kit::kGlow.amount;
    }
    const GlassLight* lp = glowing ? &light : nullptr;
    under_buf_.clear();
    if (under_) under_(r.Inset(-24.0f, -24.0f), under_buf_);
    const int n = static_cast<int>(std::min<size_t>(under_buf_.size(), kMaxGlassOverlays));
    const GlassOverlay* ov = n > 0 ? under_buf_.data() : nullptr;
    const lg::Material m = HostMaterial(*this);
    if (std::fabs(top_r - bottom_r) < 0.25f) {
        pane::Paint(painter, *this, r, std::min(top_r, std::min(r.w, r.h) * 0.5f), 1.0f, dark, surface, m, r.h, ov, n, lp);
        return;
    }
    // 上下圆角不同（方块）：上半用上圆角、下半用下圆角，各画一块往另一边延长的玻璃再裁到自己那一半。
    const float mid = std::round(r.y + r.h * 0.5f);
    painter.PushClip({r.x - 2.0f, r.y - 2.0f, r.w + 4.0f, mid - r.y + 2.0f});
    // 两半各自的玻璃中心离方块中心 ∓ 半高：光仍落在方块中心。
    light.glow = {0.0f, -r.h * 0.5f};
    pane::Paint(painter, *this, {r.x, r.y, r.w, r.h * 2.0f}, std::min(top_r, r.w * 0.5f), 1.0f, dark, surface, m, r.h,
                ov, n, lp);
    painter.PopClip();
    painter.PushClip({r.x - 2.0f, mid, r.w + 4.0f, r.Bottom() - mid + 2.0f});
    light.glow = {0.0f, r.h * 0.5f};
    pane::Paint(painter, *this, {r.x, r.y - r.h, r.w, r.h * 2.0f}, std::min(bottom_r, r.w * 0.5f), 1.0f, dark, surface,
                m, r.h, ov, n, lp);
    painter.PopClip();
}

void Accordion::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (variant_ == AccordionVariant::Pills) PaintPills(painter, theme, true);
    else PaintTiles(painter, theme, true);
    lg::Panel::Prepare(painter, theme);
}

void Accordion::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (variant_ == AccordionVariant::Pills) PaintPills(painter, theme, false);
    else PaintTiles(painter, theme, false);
    lg::Panel::Draw(painter, theme);
}

void Accordion::PaintPills(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    const lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    const lg::Color back = dark ? lg::Color{0.0f, 0.0f, 0.0f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
    for (size_t i = 0; i < items_.size(); ++i) {
        Entry& e = items_[i];
        const lg::Rect r = PillRect(i);
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        const float rad = std::min(kPillR, std::min(r.w, r.h) * 0.5f);
        if (!prepare) {
            DrawBoxShadow(painter, r, rad, 1.0f, 2.0f, {0.0f, 0.0f, 0.0f, 0.05f});
            PaintGlassRect(painter, r, rad, rad, dark, page.stage, e);
        }
        // 显示的东西裁到药丸的形状（玻璃本身可以超出边）。
        if (prepare) painter.PrepareRoundedClip(r, rad);
        else painter.PushRoundedClip(r, rad);
        // 标签：以左边中点缩到 90%，淡出。
        const float lv = std::clamp(e.label.Value(), 0.0f, 1.0f);
        if (lv > 0.002f) {
            const float s = MotionScale() <= 0.0f ? 1.0f : 0.9f + 0.1f * lv;
            painter.PushScale({r.x, r.y + kPillH * 0.5f}, s, s);
            const lg::Color c = WithAlpha(ink, lv);
            if (!prepare) PlusCircle(painter, {r.x + kLabelPs, r.y + (kPillH - kLabelIcon) * 0.5f, kLabelIcon, kLabelIcon}, c);
            const lg::Point at{r.x + kLabelPs + kLabelIcon + kLabelGap, r.y + (kPillH - e.label_run.Size().h) * 0.5f};
            if (prepare) e.label_run.Prepare(painter, at, c, back);
            else e.label_run.Draw(painter, at, c, back);
            painter.PopTransform();
        }
        // 内容：从下面 16px 升上来淡入。
        const float cv = std::clamp(e.content.Value(), 0.0f, 1.0f);
        if (cv > 0.002f) {
            const float lift = MotionScale() <= 0.0f ? 0.0f : 16.0f * (1.0f - cv);
            float y = r.y + kCardPad + lift;
            const lg::Color c = WithAlpha(ink, cv);
            for (Line& l : e.lines) {
                float x = r.x + kCardPad;
                if (!l.bold.empty()) {
                    l.bold_run.Set(l.bold, type::kBody, type::kMedium);
                    const lg::Point at{x, y + (kLine - l.bold_run.Size().h) * 0.5f};
                    if (prepare) l.bold_run.Prepare(painter, at, c, back);
                    else l.bold_run.Draw(painter, at, c, back);
                    x += l.bold_run.Size().w;
                }
                if (!l.rest.empty()) {
                    l.rest_run.Set(l.rest, type::kBody, type::kRegular);   // 跟在粗体后面时已带前导空格
                    const lg::Point at{x, y + (kLine - l.rest_run.Size().h) * 0.5f};
                    if (prepare) l.rest_run.Prepare(painter, at, c, back);
                    else l.rest_run.Draw(painter, at, c, back);
                }
                y += kLine;
            }
        }
        if (!prepare) painter.PopRoundedClip();
        if (!prepare && FocusVisible() && focus_ == static_cast<int>(i)) DrawFocusRing(painter, r, rad, -2.0f);
    }
}

void Accordion::PaintTiles(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    const lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    const lg::Color back = dark ? lg::Color{0.0f, 0.0f, 0.0f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
    for (size_t i = 0; i < items_.size(); ++i) {
        Entry& e = items_[i];
        const lg::Rect r = TileRect(i);
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        const float tr = std::max(0.0f, e.top.x), br = std::max(0.0f, e.bottom.x);
        if (!prepare) {
            DrawBoxShadow(painter, r, std::max(tr, br), 1.0f, 2.0f, {0.0f, 0.0f, 0.0f, 0.05f});
            PaintGlassRect(painter, r, tr, br, dark, page.stage, e);
        }
        // 问题（16 / 600），右边箭头 16px、透明 60%，开着转 180°。
        float y = r.y + kTrigPadY;
        const bool hot = hot_ == static_cast<int>(i);
        for (Line& l : e.head_lines) {
            l.bold_run.Set(l.bold, type::kBody, type::kSemibold);
            const lg::Point at{r.x + kTilePadX, y + (kLine - l.bold_run.Size().h) * 0.5f};
            if (prepare) l.bold_run.Prepare(painter, at, ink, back);
            else {
                l.bold_run.Draw(painter, at, ink, back);
                // hover:underline
                if (hot) {
                    const float uy = at.y + l.bold_run.Size().h - 3.0f;
                    painter.DrawLine({at.x, uy}, {at.x + l.bold_run.Size().w, uy}, ink, 1.0f);
                }
            }
            y += kLine;
        }
        if (!prepare) {
            const lg::Rect cr{r.Right() - kTilePadX - kChev, r.y + kTrigPadY + 4.0f, kChev, kChev};
            const float deg = 180.0f * std::clamp(e.chevron.Value(), 0.0f, 1.0f);
            painter.PushRotate({cr.x + cr.w * 0.5f, cr.y + cr.h * 0.5f}, deg);
            DrawIcon(painter, lg::Icon::KitChevronDown, cr, WithAlpha(ink, 0.6f));
            painter.PopTransform();
        }
        // 答案：裁到面板的高度，70% 字色，0.3 s 淡入。
        const float ph = std::max(0.0f, e.settled ? e.answer_h : e.height.x);
        const float av = std::clamp(e.answer.Value(), 0.0f, 1.0f);
        if (ph > 0.5f && av > 0.002f) {
            const lg::Rect pr{r.x, r.y + e.trigger_h, r.w, ph};
            if (!prepare) painter.PushClip(pr);
            float ay = pr.y;
            const lg::Color c = WithAlpha(ink, 0.7f * av);
            // ANSWER：淡入的同时从 2px 模糊里清晰出来（filter: blur(2px) → 0）。
            const float blur = kAnswerBlur * (1.0f - av);
            for (Line& l : e.lines) {
                l.rest_run.Set(l.rest, type::kBody, type::kRegular);
                const lg::Point at{r.x + kTilePadX, ay + (kAnswerLine - l.rest_run.Size().h) * 0.5f};
                DrawRunBlurred(painter, l.rest_run, at, c, blur, prepare, back);
                ay += kAnswerLine;
            }
            if (!prepare) painter.PopClip();
        }
        if (!prepare && FocusVisible() && focus_ == static_cast<int>(i)) {
            DrawFocusRing(painter, {r.x + kTilePadX - 4.0f, r.y + 6.0f, r.w - 2.0f * kTilePadX + 8.0f, e.trigger_h - 12.0f},
                          8.0f, 2.0f);
        }
    }
}

// ---- 指针 / 键盘 ----

int Accordion::HitItem(lg::Point p) const {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (variant_ == AccordionVariant::Pills) {
            const lg::Rect r = PillRect(i);
            // 开着的卡片上没有触发器（标签藏起来了）。
            if (In(r, p) && !items_[i].open) return static_cast<int>(i);
        } else {
            const lg::Rect r = TileRect(i);
            if (In({r.x, r.y, r.w, items_[i].trigger_h}, p)) return static_cast<int>(i);
        }
    }
    return -1;
}

void Accordion::OnMouseDown(lg::Point local, uint32_t buttons) {
    lg::Panel::OnMouseDown(local, buttons);
    const lg::Rect& a = AbsoluteBounds();
    down_ = HitItem({a.x + local.x, a.y + local.y});
    if (down_ >= 0) focus_ = down_;
}

void Accordion::OnMouseMove(lg::Point local, uint32_t buttons) {
    lg::Panel::OnMouseMove(local, buttons);
    const lg::Rect& a = AbsoluteBounds();
    const int h = HitItem({a.x + local.x, a.y + local.y});
    if (h != hot_) {
        hot_ = h;
        Invalidate();
    }
}

void Accordion::OnMouseUp(lg::Point local, uint32_t buttons) {
    lg::Panel::OnMouseUp(local, buttons);
    const lg::Rect& a = AbsoluteBounds();
    const int h = HitItem({a.x + local.x, a.y + local.y});
    const int d = down_;
    down_ = -1;
    if (h < 0 || h != d) return;
    const bool open = items_[static_cast<size_t>(h)].open;
    SetOpen(h, !open);
}

void Accordion::OnMouseLeave() {
    lg::Panel::OnMouseLeave();
    if (hot_ != -1) {
        hot_ = -1;
        Invalidate();
    }
}

lg::CursorShape Accordion::CursorAt(lg::Point local) const {
    const lg::Rect& a = AbsoluteBounds();
    if (HitItem({a.x + local.x, a.y + local.y}) >= 0) return lg::CursorShape::Hand;
    return lg::Panel::CursorAt(local);
}

bool Accordion::OnKey(uint32_t vk) {
    const int n = static_cast<int>(items_.size());
    if (n == 0) return false;
    switch (vk) {
    case kVkEscape:
        // Esc 把开着的卡片交还药丸（方块没有这条）。
        if (variant_ == AccordionVariant::Pills && Value() >= 0) {
            focus_ = Value();
            Close();
            return true;
        }
        return false;
    case kVkUp: focus_ = (focus_ + n - 1) % n; break;
    case kVkDown: focus_ = (focus_ + 1) % n; break;
    case kVkHome: focus_ = 0; break;
    case kVkEnd: focus_ = n - 1; break;
    case kVkReturn:
    case kVkSpace: SetOpen(focus_, !items_[static_cast<size_t>(focus_)].open); return true;
    default: return false;
    }
    Invalidate();
    return true;
}

}  // namespace lg
