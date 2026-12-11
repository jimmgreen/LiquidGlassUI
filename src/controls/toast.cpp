// toast.cpp —— 玻璃通知：glass-toast.tsx 的 PLACE / FROM_TOP / FROM_BOTTOM / MOTION / ARRIVE / LEAVE，玻璃同 Dialog 的面板。
#include "lg/Toast.h"
#include "lg/Type.h"
#include "pane_glass.h"
#include "engine/icons.h"
#include "engine/typography.h"
#include <d2d1_3.h>
#include <wrl/client.h>
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr float kMaxW = 360.0f;        // 22.5rem
constexpr float kRadius = 22.0f;       // rounded-[22px]
constexpr float kPadL = 16.0f, kPadR = 12.0f, kPadY = 12.0f, kGapX = 12.0f;
constexpr float kIcon = 20.0f;
constexpr float kLine = 19.25f;        // text-sm leading-snug
constexpr float kTextGap = 2.0f;       // gap-0.5
constexpr float kBtnH = 32.0f, kBtnPadX = 14.0f;
constexpr float kPeek = 10.0f;         // 堆叠：每张多露 10px
constexpr float kShrink = 0.05f;       // 堆叠：每张小 5%
constexpr float kGap = 10.0f;          // 列表间隔
constexpr float kRow = 44.0f, kHead = kRow + 10.0f;
constexpr float kMove = 0.45f;         // translate / scale / height
constexpr float kFadeVis = 0.25f;      // opacity .25s ease-out
constexpr float kContent = 0.2f;       // 内容 opacity .2s
constexpr float kHeadFade = 0.3f;
// ARRIVE：从 80% 起，mass 1 stiffness 256 damping 19.2（ω16 ζ0.6），淡入 0.2 s。
constexpr kit::SpringParam kArrive{16.0f, 0.6f};
constexpr float kArriveFrom = 0.8f, kArriveFade = 0.2f;
// 页面迎接新通知（glass-toast.tsx LEAD / ARRIVE.wait / ARRIVE.haze，glass-gather.ts GATHER.in）：
// 显示 48 ms 后页面开始收向它将要站的地方（只是路过的通知不会惊动页面），通知再晚 0.5 × 360 ms 出现。
constexpr float kLead = 0.048f, kArriveWait = 0.5f, kGatherIn = 0.36f, kArriveHaze = 40.0f;
// LEAVE：0.15 s 淡出、放大到 1.03。
constexpr float kLeave = 0.15f, kLeaveScale = 1.03f;
constexpr float kLeaveBlur = 4.0f;   // 离开时文字糊掉（一个七分之一秒里，估计值 4px）
// 滑动（Base UI ToastRoot：SWIPE_THRESHOLD 40、REVERSE_CANCEL_THRESHOLD 10、反方向阻尼指数 0.5）
constexpr float kSwipe = 40.0f, kSwipeCancel = 10.0f, kSwipeOut = 0.3f, kPressSlop = 6.0f;
constexpr float kCorner = 22.0f;       // size-5.5，-top-1.5 -left-1.5
constexpr float kSpinTurn = 0.75f;
// 列表标题行的渐进磨砂：只磨页面（没有色、线、弯折、边），从行外很远处的 0 长到名字下面的两倍通知磨砂。
constexpr int kFrostSteps = 12;          // 叠几层（每层模糊差不到 0.4 mip，接缝看不出）
constexpr float kFrostReachY = 40.0f;    // 行外多远开始（够远，起点才看不出边）
constexpr float kFrostReachX = 44.0f;
constexpr float kFrostEase = 1.6f;       // 模糊随层数按幂次长：外圈极轻，越往里越快

constexpr lg::Color Hex(uint32_t rgb) noexcept {
    return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f, 1.0f};
}
lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
float Bezier(float x1, float y1, float x2, float y2, float x) noexcept {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    auto bx = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * x1 + 3.0f * (1 - t) * t * t * x2 + t * t * t; };
    auto by = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * y1 + 3.0f * (1 - t) * t * t * y2 + t * t * t; };
    float lo = 0.0f, hi = 1.0f, t = x;
    for (int i = 0; i < 22; ++i) {
        t = (lo + hi) * 0.5f;
        if (bx(t) < x) lo = t;
        else hi = t;
    }
    return by(t);
}
float EaseMove(float x) noexcept { return Bezier(0.22f, 1.0f, 0.36f, 1.0f, x); }
float EaseOut(float x) noexcept { return Bezier(0.0f, 0.0f, 0.58f, 1.0f, x); }
float EaseSwipe(float x) noexcept { return Bezier(0.32f, 0.72f, 0.0f, 1.0f, x); }
// 允许的方向跟手，反方向 √ 阻尼。
float Damp(float d) noexcept { return d >= 0.0f ? d : -std::sqrt(-d); }
bool In(const lg::Rect& r, lg::Point p) noexcept {
    return p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom();
}

std::vector<std::wstring> Wrap(const std::wstring& text, float size, uint16_t weight, float max_w) {
    std::vector<std::wstring> lines;
    TextRun probe;
    std::wstring line;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t next = pos + 1;
        if (text[pos] < 0x2E80) {
            next = text.find(L' ', pos);
            next = next == std::wstring::npos ? text.size() : next + 1;
        }
        const std::wstring piece = text.substr(pos, next - pos);
        std::wstring cand = line + piece;
        std::wstring trimmed = cand;
        while (!trimmed.empty() && trimmed.back() == L' ') trimmed.pop_back();
        probe.Set(trimmed, size, weight);
        if (!line.empty() && probe.Size().w > max_w) {
            while (!line.empty() && line.back() == L' ') line.pop_back();
            lines.push_back(line);
            line = piece;
        } else {
            line = cand;
        }
        pos = next;
    }
    while (!line.empty() && line.back() == L' ') line.pop_back();
    if (!line.empty()) lines.push_back(line);
    return lines;
}
}  // namespace

// ---- Tween ----

float Toaster::Tween::Value() const noexcept { return Lerp(from, to, dur <= 0.0f ? 1.0f : EaseMove(t)); }
void Toaster::Tween::Go(float target, float duration) noexcept {
    if (std::fabs(target - to) < 1e-4f) return;
    from = Value();
    to = target;
    dur = duration;
    t = 0.0f;
}
bool Toaster::Tween::Step(float dt) noexcept {
    if (t >= 1.0f) return false;
    t = dur <= 0.0f ? 1.0f : std::min(1.0f, t + dt / dur);
    return true;
}

// ---- 属性 ----

Toaster::Toaster() = default;

Toaster::~Toaster() {
    if (attached_ && host_) host_->DetachTop(*this);
}

Toaster& Toaster::Side(ToastSide side) {
    side_ = side;
    return *this;
}
Toaster& Toaster::Align(ToastAlign align) {
    align_ = align;
    return *this;
}
Toaster& Toaster::Offset(float px) {
    offset_ = px;
    return *this;
}
Toaster& Toaster::MaxVisible(int n) {
    max_visible_ = std::max(1, n);
    return *this;
}
Toaster& Toaster::Title(std::wstring_view text) {
    title_ = std::wstring(text);
    return *this;
}
Toaster& Toaster::Labels(std::wstring_view less, std::wstring_view clear) {
    less_ = std::wstring(less);
    clear_ = std::wstring(clear);
    return *this;
}

Toaster& Toaster::Gather(bool enabled) {
    gather_ = enabled;
    return *this;
}

// ---- 队列 ----

int Toaster::Show(ToastSpec spec) {
    Attach();
    Item it;
    it.id = next_id_++;
    it.spec = std::move(spec);
    it.left = it.spec.duration;
    it.arrive.Snap(kArriveFrom);
    // 最新的通知由页面迎接（关闭动效 / 不支持时立刻出现）。
    if (gather_ && host_ && host_->CanGather()) {
        it.lead = kLead;
        it.wait = kLead + std::round(kGatherIn * kArriveWait * 1000.0f) / 1000.0f;
    }
    it.content.Snap(1.0f);
    it.vis.Snap(1.0f);
    items_.insert(items_.begin(), std::move(it));
    Retarget();
    Animate();
    Repaint();
    return items_.front().id;
}

int Toaster::Show(std::wstring_view title, std::wstring_view description, std::wstring_view action,
                  std::function<void()> on_action) {
    ToastSpec s;
    s.title = std::wstring(title);
    s.description = std::wstring(description);
    s.action = std::wstring(action);
    s.on_action = std::move(on_action);
    return Show(std::move(s));
}

namespace {
ToastSpec Typed(ToastType type, std::wstring_view title, std::wstring_view description) {
    ToastSpec s;
    s.type = type;
    s.title = std::wstring(title);
    s.description = std::wstring(description);
    return s;
}
}  // namespace

int Toaster::Success(std::wstring_view t, std::wstring_view d) { return Show(Typed(ToastType::Success, t, d)); }
int Toaster::Info(std::wstring_view t, std::wstring_view d) { return Show(Typed(ToastType::Info, t, d)); }
int Toaster::Warning(std::wstring_view t, std::wstring_view d) { return Show(Typed(ToastType::Warning, t, d)); }
int Toaster::Error(std::wstring_view t, std::wstring_view d) { return Show(Typed(ToastType::Error, t, d)); }
int Toaster::Loading(std::wstring_view t, std::wstring_view d) { return Show(Typed(ToastType::Loading, t, d)); }

void Toaster::Update(int id, ToastSpec spec) {
    for (Item& it : items_) {
        if (it.id != id || it.leaving) continue;
        it.spec = std::move(spec);
        it.left = it.spec.duration;
        it.h = 0.0f;   // 重新排版
        Retarget();
        Animate();
        Repaint();
        return;
    }
}

void Toaster::Dismiss(int id) {
    for (Item& it : items_) {
        if (it.id == id && !it.leaving) {
            it.leaving = true;
            it.leave_t = 0.0f;
        }
    }
    if (Live() <= 1) listed_ = false;
    Retarget();
    Animate();
    Repaint();
}

void Toaster::Clear() {
    for (Item& it : items_) {
        if (!it.leaving) {
            it.leaving = true;
            it.leave_t = 0.0f;
        }
    }
    listed_ = false;
    Retarget();
    Animate();
    Repaint();
}

int Toaster::Count() const noexcept { return Live(); }

int Toaster::Live() const noexcept {
    int n = 0;
    for (const Item& it : items_) n += it.leaving ? 0 : 1;
    return n;
}

bool Toaster::Open() const noexcept { return listed_ && Live() > 1; }

void Toaster::Attach() {
    if (attached_) return;
    host_ = FindGlassHost(*this);
    if (!host_) return;
    host_->AttachTop(*this);
    attached_ = true;
}

void Toaster::Repaint() {
    if (host_) host_->RepaintTop();
}

// ---- 布局 ----

void Toaster::Layout(Item& it, float w) {
    if (it.h > 0.0f && std::fabs(width_ - w) < 0.5f) return;
    TextRun probe;
    it.action_w = 0.0f;
    if (!it.spec.action.empty()) {
        probe.Set(it.spec.action, type::kCaption, type::kSemibold);
        it.action_w = std::ceil(probe.Size().w + kBtnPadX * 2.0f);
    }
    float tw = w - kPadL - kPadR;
    if (it.spec.type != ToastType::Plain) tw -= kIcon + kGapX;
    if (it.action_w > 0.0f) tw -= it.action_w + kGapX;
    it.title_lines = Wrap(it.spec.title, 14.0f, 600, tw);
    it.desc_lines = Wrap(it.spec.description, 14.0f, 400, tw);
    float th = kLine * static_cast<float>(it.title_lines.size());
    if (!it.desc_lines.empty()) th += kTextGap + kLine * static_cast<float>(it.desc_lines.size());
    float inner = th + 4.0f;   // py-0.5
    if (it.action_w > 0.0f) inner = std::max(inner, kBtnH);
    if (it.spec.type != ToastType::Plain) inner = std::max(inner, kIcon);
    it.h = std::ceil(inner + kPadY * 2.0f);
    it.runs.clear();
    it.runs.resize(it.title_lines.size() + it.desc_lines.size() + 1);
}

lg::Rect Toaster::Region() const {
    if (!host_) return {};
    const lg::Rect& hb = host_->AbsoluteBounds();
    const float w = std::min(kMaxW, hb.w - offset_ * 2.0f);
    float x = hb.Right() - offset_ - w;
    if (align_ == ToastAlign::Start) x = hb.x + offset_;
    else if (align_ == ToastAlign::Center) x = hb.x + (hb.w - w) * 0.5f;
    const float base = side_ == ToastSide::Top ? hb.y + offset_ : hb.Bottom() - offset_;
    return {std::round(x), base, w, 0.0f};
}

void Toaster::Retarget() {
    if (!host_) host_ = FindGlassHost(*this);
    if (!host_) return;
    const lg::Rect reg = Region();
    for (Item& it : items_) Layout(it, reg.w);
    width_ = reg.w;
    std::vector<Item*> live;
    for (Item& it : items_) {
        if (!it.leaving) live.push_back(&it);
    }
    const int n = static_cast<int>(live.size());
    if (n == 0) return;
    const bool open = Open();
    const float fh = live[0]->h;
    const int nv = std::min(n, max_visible_);
    for (int k = 0; k < n; ++k) {
        Item& it = *live[static_cast<size_t>(k)];
        float y, h, sc, content, vis;
        if (open) {
            // 列表：标题行下面一张接一张（底部：标题行在下，往上排）。
            float before = 0.0f;
            if (side_ == ToastSide::Top) {
                for (int j = 0; j < k; ++j) before += live[static_cast<size_t>(j)]->h;
                y = kHead + before + static_cast<float>(k) * kGap;
            } else {
                for (int j = k + 1; j < n; ++j) before += live[static_cast<size_t>(j)]->h;
                y = kHead + before + static_cast<float>(n - 1 - k) * kGap;
            }
            h = it.h;
            sc = 1.0f;
            content = 1.0f;
            vis = 1.0f;
        } else {
            // 一堆：和最新的一样高、每张低 10px 小 5%（底部：最新的被下面的托起）。
            const int idx = std::min(k, nv - 1);
            y = side_ == ToastSide::Top ? static_cast<float>(idx) * kPeek : static_cast<float>(nv - 1 - idx) * kPeek;
            h = k == 0 ? it.h : fh;
            sc = 1.0f - static_cast<float>(idx) * kShrink;
            content = k == 0 ? 1.0f : 0.0f;
            vis = k < nv ? 1.0f : 0.0f;
        }
        if (!it.placed) {
            it.y.Snap(y);
            it.height.Snap(h);
            it.scale.Snap(sc);
            it.content.Snap(content);
            it.vis.Snap(vis);
            it.placed = true;
        } else {
            it.y.Go(y, kMove);
            it.height.Go(h, kMove);
            it.scale.Go(sc, kMove);
            it.content.Go(content, kContent);
            it.vis.Go(vis, kFadeVis);
        }
    }
    head_.Go(open ? 1.0f : 0.0f, kHeadFade);
}

lg::Point Toaster::GatherPoint(const Item& it) const {
    // 顶部：区域顶 + 位置 + 半高；底部：站在后面那些上面（堆里每张高 10 px，列表在标题行下）。
    const lg::Rect reg = Region();
    const float y = it.y.to, h = it.height.to;
    const float cy = side_ == ToastSide::Top ? reg.y + y + h * 0.5f : reg.y - y - h * 0.5f;
    return {reg.x + reg.w * 0.5f, cy};
}

Toaster::Placed Toaster::Place(const Item& it) const {
    Placed pl;
    const lg::Rect reg = Region();
    const float y = it.y.Value(), h = it.height.Value();
    lg::Rect r0 = side_ == ToastSide::Top ? lg::Rect{reg.x, reg.y + y, reg.w, h}
                                             : lg::Rect{reg.x, reg.y - y - h, reg.w, h};
    float s = it.scale.Value() * it.arrive.x;
    float op = EaseOut(std::min(1.0f, it.arrive_t / kArriveFade)) * std::clamp(it.vis.Value(), 0.0f, 1.0f);
    if (it.leaving && it.swipe == 0) {
        const float k = EaseOut(std::min(1.0f, it.leave_t / kLeave));
        op *= 1.0f - k;
        s *= Lerp(1.0f, kLeaveScale, k);
    } else if (it.leaving) {
        // 滑走：整段 0.3 s 一边飞一边淡出，不放大。
        op *= 1.0f - EaseOut(std::min(1.0f, it.leave_t / kSwipeOut));
    }
    // 滑动：跟手 / 回去走 ox oy；滑走时从松手处飞向那一侧（left/right 110%，up/down 100%）。
    float dx = it.ox.Value(), dy = it.oy.Value();
    if (it.leaving && it.swipe != 0) {
        const float k = EaseSwipe(std::min(1.0f, it.leave_t / kSwipeOut));
        dx = it.swipe == 1 ? Lerp(it.swipe_x, r0.w * 1.1f, k) : it.swipe_x;
        dy = it.swipe == 2 ? Lerp(it.swipe_y, r0.h, k) : it.swipe_y;
    }
    r0.x += dx;
    r0.y += dy;
    // origin-bottom：以底边中点缩放。
    const float w = r0.w * s, hh = r0.h * s;
    pl.r = {r0.x + (r0.w - w) * 0.5f, r0.Bottom() - hh, w, hh};
    pl.op = std::clamp(op, 0.0f, 1.0f);
    pl.content = std::clamp(it.content.Value(), 0.0f, 1.0f);
    pl.scale = s;
    return pl;
}

lg::Rect Toaster::HeadRect() const {
    const lg::Rect reg = Region();
    return side_ == ToastSide::Top ? lg::Rect{reg.x, reg.y, reg.w, kRow} : lg::Rect{reg.x, reg.y - kRow, reg.w, kRow};
}

lg::Rect Toaster::ClearRect() const {
    const lg::Rect hr = HeadRect();
    TextRun probe;
    probe.Set(clear_, type::kCaption, type::kSemibold);
    const float w = std::ceil(probe.Size().w + kBtnPadX * 2.0f);
    return {hr.Right() - 6.0f - w, hr.y + (kRow - kBtnH) * 0.5f, w, kBtnH};
}

lg::Rect Toaster::LessRect() const {
    const lg::Rect c = ClearRect();
    TextRun probe;
    probe.Set(less_, type::kCaption, type::kSemibold);
    const float w = std::ceil(probe.Size().w + kBtnPadX * 2.0f);
    return {c.x - 8.0f - w, c.y, w, kBtnH};
}

lg::Rect Toaster::ActionRect(const Item& it, const Placed& pl) const {
    // 内容坐标（未缩放）→ 屏幕：按 Place 的缩放换算。
    const float s = pl.scale;
    const float rw = pl.r.w / s, rh = pl.r.h / s;
    const float x = rw - kPadR - it.action_w, y = (rh - kBtnH) * 0.5f;
    return {pl.r.x + x * s, pl.r.y + y * s, it.action_w * s, kBtnH * s};
}

lg::Rect Toaster::CornerRect(const Placed& pl) const {
    return {pl.r.x - 6.0f, pl.r.y - 6.0f, kCorner, kCorner};
}

int Toaster::Hit(lg::Point p, Part& part) const {
    part = Part::None;
    const bool open = Open();
    if (open && head_.Value() > 0.5f) {
        if (In(ClearRect(), p)) {
            part = Part::ClearAll;
            return -1;
        }
        if (In(LessRect(), p)) {
            part = Part::Less;
            return -1;
        }
    }
    int front = -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[static_cast<size_t>(i)].leaving) {
            front = i;
            break;
        }
    }
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& it = items_[static_cast<size_t>(i)];
        if (it.leaving) continue;
        const Placed pl = Place(it);
        if (pl.op < 0.05f) continue;
        if ((open || i == front) && hot_ == i && In(CornerRect(pl), p)) {
            part = Part::Close;
            return i;
        }
        if (!In(pl.r, p)) continue;
        if ((open || i == front) && it.action_w > 0.0f && In(ActionRect(it, pl), p)) part = Part::Action;
        else if ((open || i == front) && In(CornerRect(pl), p)) part = Part::Close;
        else part = Part::Body;
        return i;
    }
    return -1;
}

// ---- 动作 ----

bool Toaster::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const bool paused = hovering_ || Open();
    int front = -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[static_cast<size_t>(i)].leaving) {
            front = i;
            break;
        }
    }
    bool dismissed = false;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        Item& it = items_[static_cast<size_t>(i)];
        const float step = still ? 99.0f : dt;
        it.y.Step(step);
        it.height.Step(step);
        it.scale.Step(step);
        it.content.Step(step);
        it.vis.Step(step);
        it.ox.Step(step);
        it.oy.Step(step);
        if (it.lead > 0.0f) {
            it.lead -= dt;
            // 到点时还在、还是最前面那张，页面才收拢。
            if (it.lead <= 0.0f && !it.leaving && i == front && host_ && !still)
                host_->Gather(GatherPoint(it), GatherOptions{420.0f, kArriveHaze});
        }
        if (it.wait > 0.0f && !still && !it.leaving) {
            it.wait -= dt;
        } else {
            it.wait = 0.0f;
            if (still) it.arrive.Snap(1.0f);
            else it.arrive.Step(1.0f, kArrive, dt);
            it.arrive_t += dt;
        }
        if (it.leaving) it.leave_t += still ? kSwipeOut : dt;
        it.spin = std::fmod(it.spin + dt / kSpinTurn, 1.0f);
        const bool corner = !it.leaving && hot_ == i && (Open() || i == front);
        it.corner = std::clamp(it.corner + (corner ? 1.0f : -1.0f) * dt / 0.15f, 0.0f, 1.0f);
        const bool ah = hot_ == i && hot_part_ == Part::Action;
        it.action_hover = std::clamp(it.action_hover + (ah ? 1.0f : -1.0f) * dt / 0.15f, 0.0f, 1.0f);
        const bool ap = ah && down_ == i && down_part_ == Part::Action;
        it.action_press = std::clamp(it.action_press + (ap ? 1.0f : -1.0f) * dt / 0.15f, 0.0f, 1.0f);
        const bool cp = hot_ == i && hot_part_ == Part::Close && down_ == i && down_part_ == Part::Close;
        it.close_press = std::clamp(it.close_press + (cp ? 1.0f : -1.0f) * dt / 0.15f, 0.0f, 1.0f);
        // 计时：指针在上面或列表展开时暂停；Loading 不计时。
        if (!it.leaving && !paused && it.spec.type != ToastType::Loading && it.spec.duration > 0.0f) {
            it.left -= dt;
            if (it.left <= 0.0f) {
                it.leaving = true;
                it.leave_t = 0.0f;
                dismissed = true;
            }
        }
    }
    const size_t before = items_.size();
    items_.erase(std::remove_if(items_.begin(), items_.end(), [](const Item& it) { return it.leaving && it.leave_t >= (it.swipe != 0 ? kSwipeOut : kLeave); }),
                 items_.end());
    if (dismissed || items_.size() != before) {
        if (Live() <= 1) listed_ = false;
        hot_ = down_ = -1;
        Retarget();
    }
    head_.Step(still ? 99.0f : dt);
    if (items_.empty() && head_.Value() <= 0.0f && attached_ && host_) {
        host_->DetachTop(*this);
        attached_ = false;
    }
    Repaint();
    return moving || !items_.empty() || head_.t < 1.0f;
}

// ---- 指针 ----

bool Toaster::CapturesTop(lg::Point p) const {
    if (!attached_) return false;
    Part part;
    return Hit(p, part) >= 0 || part != Part::None;
}

void Toaster::TopMouseMove(lg::Point p, uint32_t) {
    if (drag_id_ != 0) {
        Item* it = nullptr;
        for (Item& x : items_) {
            if (x.id == drag_id_ && !x.leaving) it = &x;
        }
        if (!it) {
            drag_id_ = 0;
            return;
        }
        const float dx = p.x - drag_from_.x, dy = p.y - drag_from_.y;
        drag_moved_ = std::max(drag_moved_, std::hypot(dx, dy));
        if (drag_axis_ == 0 && std::hypot(dx, dy) > 1.0f) drag_axis_ = std::fabs(dx) >= std::fabs(dy) ? 1 : 2;
        if (drag_axis_ != 0) {
            const float d = drag_axis_ == 1 ? dx : dy;
            drag_max_ = std::max(drag_max_, d);
            // data-[swiping]：没有过渡，直接跟手。
            it->ox.Snap(drag_axis_ == 1 ? Damp(dx) : 0.0f);
            it->oy.Snap(drag_axis_ == 2 ? Damp(dy) : 0.0f);
            Animate();
        }
        return;
    }
    Part part;
    const int i = Hit(p, part);
    const bool over = i >= 0 || part != Part::None;
    if (i != hot_ || part != hot_part_ || over != hovering_) {
        hot_ = i;
        hot_part_ = part;
        hovering_ = over;
        Animate();
    }
}

void Toaster::TopMouseDown(lg::Point p, uint32_t) {
    Part part;
    const int i = Hit(p, part);
    hot_ = i;
    hot_part_ = part;
    down_ = i;
    down_part_ = part;
    // 正文上按下：可能是滑动（按钮上不滑，同 Base UI 忽略交互元素）。
    drag_id_ = 0;
    if (i >= 0 && part == Part::Body && MotionScale() > 0.0f) {
        drag_id_ = items_[static_cast<size_t>(i)].id;
        drag_from_ = p;
        drag_axis_ = 0;
        drag_max_ = drag_moved_ = 0.0f;
    }
    Animate();
}

void Toaster::TopMouseUp(lg::Point p, uint32_t) {
    if (drag_id_ != 0) {
        const int id = drag_id_;
        drag_id_ = 0;
        for (Item& it : items_) {
            if (it.id != id || it.leaving) continue;
            const float d = drag_axis_ == 1 ? p.x - drag_from_.x : drag_axis_ == 2 ? p.y - drag_from_.y : 0.0f;
            if (drag_axis_ != 0 && d >= kSwipe && drag_max_ - d <= kSwipeCancel) {
                it.swipe = drag_axis_;
                it.swipe_x = it.ox.Value();
                it.swipe_y = it.oy.Value();
                Dismiss(id);
            } else {
                it.ox.Go(0.0f, kMove);
                it.oy.Go(0.0f, kMove);
            }
        }
        if (drag_moved_ > kPressSlop) {   // 滑过的松手不是“按一下”
            down_ = -1;
            down_part_ = Part::None;
            Animate();
            return;
        }
    }
    Part part;
    const int i = Hit(p, part);
    const int was = down_;
    const Part was_part = down_part_;
    down_ = -1;
    down_part_ = Part::None;
    if (i != was || part != was_part) {
        Animate();
        return;
    }
    switch (part) {
    case Part::Action: {
        const auto fn = items_[static_cast<size_t>(i)].spec.on_action;
        Dismiss(items_[static_cast<size_t>(i)].id);
        if (fn) fn();
        break;
    }
    case Part::Close: Dismiss(items_[static_cast<size_t>(i)].id); break;
    case Part::Body:
        // 按一下这一堆：展开成列表。
        if (!Open() && Live() > 1) {
            listed_ = true;
            Retarget();
        }
        break;
    case Part::Less:
        listed_ = false;
        Retarget();
        break;
    case Part::ClearAll: Clear(); break;
    default: break;
    }
    Animate();
}

void Toaster::TopMouseLeave() {
    if (drag_id_ != 0) return;   // 拖着出了区域：仍由 TopMouseMove / Up 收尾
    hot_ = -1;
    hot_part_ = Part::None;
    hovering_ = false;
    Animate();
}

lg::CursorShape Toaster::TopCursor(lg::Point p) const {
    Part part;
    const int i = Hit(p, part);
    if (part == Part::Action || part == Part::Close || part == Part::Less || part == Part::ClearAll) {
        return lg::CursorShape::Hand;
    }
    if (part == Part::Body && i >= 0 && !Open() && Live() > 1) return lg::CursorShape::Hand;
    return lg::CursorShape::Arrow;
}

// ---- 绘制 ----

namespace {
// 类型图标的真高斯模糊：与 PaintIcon 同一套几何，画进白色蒙版（淡圈 = 白 × 0.35），上色 / 模糊一次完成。
bool PaintIconBlurred(ToastType type, float spin_now, lg::Painter& painter, lg::Rect r, lg::Color ink, float blur) {
    using Microsoft::WRL::ComPtr;
    const float spin = type == ToastType::Loading ? spin_now : 0.0f;
    const uint64_t key = (static_cast<uint64_t>(type) << 32) ^ static_cast<uint64_t>(std::lround(spin * 720.0f));
    return engine::DrawBlurredCustom(painter, r, ink, blur, key, [&](ID2D1DeviceContext* dc, ID2D1SolidColorBrush* white,
                                                                     float x, float y, float px) {
        const float k = r.w / 24.0f * px;
        auto P = [&](float u, float v) { return D2D1::Point2F(x + u * k, y + v * k); };
        const float sw = 2.0f * k;
        ComPtr<ID2D1Factory> factory;
        dc->GetFactory(&factory);
        ID2D1StrokeStyle* round = engine::IconStrokeStyle(factory.Get());
        auto line = [&](std::initializer_list<D2D1_POINT_2F> pts, float a) {
            ComPtr<ID2D1PathGeometry> geo;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) return;
            auto i = pts.begin();
            sink->BeginFigure(*i, D2D1_FIGURE_BEGIN_HOLLOW);
            for (++i; i != pts.end(); ++i) sink->AddLine(*i);
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (FAILED(sink->Close())) return;
            white->SetColor(D2D1::ColorF(1, 1, 1, a));
            dc->DrawGeometry(geo.Get(), white, sw, round);
        };
        auto ring = [&](float a) {
            white->SetColor(D2D1::ColorF(1, 1, 1, a));
            dc->DrawEllipse(D2D1::Ellipse(P(12, 12), 9.0f * k, 9.0f * k), white, sw);
        };
        auto dot = [&](float u, float v) {
            white->SetColor(D2D1::ColorF(1, 1, 1, 1));
            dc->FillEllipse(D2D1::Ellipse(P(u, v), sw * 0.5f, sw * 0.5f), white);
        };
        switch (type) {
        case ToastType::Success:
            ring(0.35f);
            line({P(8, 12.5f), P(10.75f, 15.25f), P(16, 9.5f)}, 1.0f);
            break;
        case ToastType::Info:
            ring(0.35f);
            line({P(12, 11), P(12, 16.5f)}, 1.0f);
            dot(12, 7.75f);
            break;
        case ToastType::Warning:
            line({P(12, 4.5f), P(20.5f, 19), P(3.5f, 19), P(12, 4.5f)}, 0.35f);
            line({P(12, 10.5f), P(12, 14.25f)}, 1.0f);
            dot(12, 16.9f);
            break;
        case ToastType::Error:
            ring(0.35f);
            line({P(9, 9), P(15, 15)}, 1.0f);
            line({P(15, 9), P(9, 15)}, 1.0f);
            break;
        case ToastType::Loading: {
            ring(0.2f);
            // 90° 弧，从 −90° + spin × 360° 起顺时针。
            const float a0 = (-90.0f + spin * 360.0f) * 0.0174533f, a1 = a0 + 1.5707963f;
            const float rr = 9.0f * k;
            ComPtr<ID2D1PathGeometry> geo;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) break;
            const D2D1_POINT_2F c = P(12, 12);
            sink->BeginFigure(D2D1::Point2F(c.x + rr * std::cos(a0), c.y + rr * std::sin(a0)), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(c.x + rr * std::cos(a1), c.y + rr * std::sin(a1)), D2D1::SizeF(rr, rr),
                                          0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (FAILED(sink->Close())) break;
            white->SetColor(D2D1::ColorF(1, 1, 1, 1));
            dc->DrawGeometry(geo.Get(), white, sw, round);
            break;
        }
        default: break;
        }
    });
}
}  // namespace

void Toaster::PaintIcon(lg::Painter& painter, const Item& it, lg::Rect r, lg::Color ink) const {
    const float k = r.w / 24.0f;
    auto P = [&](float x, float y) { return lg::Point{r.x + x * k, r.y + y * k}; };
    const float sw = 2.0f * k;
    const lg::Color faint = WithAlpha(ink, 0.35f);
    auto dot = [&](float x, float y) {
        const lg::Point c = P(x, y);
        painter.FillRoundedRect({c.x - sw * 0.5f, c.y - sw * 0.5f, sw, sw}, sw * 0.5f, ink);
    };
    switch (it.spec.type) {
    case ToastType::Success: {
        painter.DrawArc(P(12, 12), 9.0f * k, 0.0f, 360.0f, faint, sw);
        const lg::Point pts[3] = {P(8, 12.5f), P(10.75f, 15.25f), P(16, 9.5f)};
        painter.StrokeOpenPolyline(pts, 3, ink, sw);
        break;
    }
    case ToastType::Info: {
        painter.DrawArc(P(12, 12), 9.0f * k, 0.0f, 360.0f, faint, sw);
        const lg::Point pts[2] = {P(12, 11), P(12, 16.5f)};
        painter.StrokeOpenPolyline(pts, 2, ink, sw);
        dot(12, 7.75f);
        break;
    }
    case ToastType::Warning: {
        const lg::Point tri[4] = {P(12, 4.5f), P(20.5f, 19), P(3.5f, 19), P(12, 4.5f)};
        painter.StrokeOpenPolyline(tri, 4, faint, sw);
        const lg::Point pts[2] = {P(12, 10.5f), P(12, 14.25f)};
        painter.StrokeOpenPolyline(pts, 2, ink, sw);
        dot(12, 16.9f);
        break;
    }
    case ToastType::Error: {
        painter.DrawArc(P(12, 12), 9.0f * k, 0.0f, 360.0f, faint, sw);
        const lg::Point a[2] = {P(9, 9), P(15, 15)};
        const lg::Point b[2] = {P(15, 9), P(9, 15)};
        painter.StrokeOpenPolyline(a, 2, ink, sw);
        painter.StrokeOpenPolyline(b, 2, ink, sw);
        break;
    }
    case ToastType::Loading:
        painter.DrawArc(P(12, 12), 9.0f * k, 0.0f, 360.0f, WithAlpha(ink, 0.2f), sw);
        painter.DrawArc(P(12, 12), 9.0f * k, -90.0f + it.spin * 360.0f, 90.0f, ink, sw);
        break;
    default: break;
    }
}

void Toaster::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (!host_) return;
    const lg::Rect reg = Region();
    if (std::fabs(reg.w - width_) > 0.5f) {
        for (Item& it : items_) it.h = 0.0f;
        Retarget();
    }
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    const lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    const lg::Color back = dark ? lg::Color{0.0f, 0.0f, 0.0f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};

    // 列表的标题行：名字 + Show less / Clear。
    const float hv = head_.Value();
    head_runs_.resize(3);
    if (hv > 0.002f) {
        const lg::Rect hr = HeadRect();
        if (!prepare) {
            // 渐进磨砂：一层套一层，外层大而轻、里层小而重；每层都直接取页面（不叠加），所以只有台阶没有累积。
            // 模糊按 mip 级线性长（半径按倍数长），最里层 = 通知磨砂 + 1 级（两倍）。
            const lg::Material base = ResolveMaterial();
            const float top_lod = pane::kFrostMix * base.frost_lod + 1.0f;
            for (int i = 0; i < kFrostSteps; ++i) {
                const float f = static_cast<float>(i + 1) / static_cast<float>(kFrostSteps);
                const float lod = top_lod * std::pow(f, kFrostEase);
                if (lod < 0.25f) continue;
                const lg::Rect r{hr.x - kFrostReachX * (1.0f - f), hr.y - kFrostReachY * (1.0f - f) + 6.0f * f,
                                    hr.w + 2.0f * kFrostReachX * (1.0f - f), hr.h + 2.0f * kFrostReachY * (1.0f - f) - 12.0f * f};
                GlassPaint g;
                g.shape = {r, r.h * 0.5f};
                lg::Material m = base;
                m.tint = 0.0f;
                m.tinted = false;
                m.color = {0.0f, 0.0f, 0.0f, 0.0f};
                m.refraction = 0.0f;
                m.dispersion = 0.0f;
                m.magnify = 0.0f;
                m.light = 0.0f;
                m.shadow = 0.0f;
                m.saturation = 1.0f;
                m.cursor_light = false;
                m.line = {0.0f, 0.0f, 0.0f, 0.0f};
                m.outline = 0.0f;
                g.material = m;
                g.dark = dark;
                g.surface = Surface(theme);
                // 外圈半透明叠上去：哪怕背后有画面没进背景（比如别的玻璃），起点也是渐隐而不是一刀切。
                g.alpha = hv * f;
                g.has_lens = true;
                kit::LayerLook look;
                look.tint = 0.0f;
                look.refraction = 0.0f;
                look.dispersion = 0.0f;
                look.light = 0.0f;
                look.shadow = 0.0f;
                g.lens = kit::LayerLens(kRow, 0.0f, look);
                g.lens.refract = 0.0f;
                g.lens.mag = 0.0f;
                g.lens.disp = 0.0f;
                g.lens.rim = g.lens.caustic = g.lens.inner = g.lens.top_refl = g.lens.top_base = g.lens.fresnel = 0.0f;
                g.lens.blur_center = g.lens.blur_edge = lod;
                g.lens.frost = 0.0f;
                g.lens.edge_clear = 0.0f;
                g.lens.shadow_opacity = 0.0f;
                g.mode = KitMode::Refract;
                PaintGlass(painter, *this, g);
            }
        }
        const float lift = (1.0f - hv) * 8.0f * (side_ == ToastSide::Top ? -1.0f : 1.0f);
        painter.PushTranslate(0.0f, lift);
        if (!title_.empty()) {
            TextRun& t = head_runs_[0];
            t.Set(title_, type::kBody, type::kSemibold);
            const lg::Point at{hr.x + 16.0f, hr.y + (kRow - t.Size().h) * 0.5f};
            if (prepare) t.Prepare(painter, at, WithAlpha(page.foreground, hv), page.stage);
            else t.Draw(painter, at, WithAlpha(page.foreground, hv), page.stage);
        }
        const lg::Rect pills[2] = {LessRect(), ClearRect()};
        const std::wstring* words[2] = {&less_, &clear_};
        for (int b = 0; b < 2; ++b) {
            const lg::Rect& r = pills[b];
            const bool hot = hot_ < 0 && hot_part_ == (b == 0 ? Part::Less : Part::ClearAll);
            if (!prepare) {
                DrawBoxShadow(painter, r, kBtnH * 0.5f, 2.0f, 8.0f, {0.0f, 0.0f, 0.0f, (dark ? 0.3f : 0.1f) * hv});
                const lg::Color bg = dark ? (hot ? Hex(0x404040) : Hex(0x262626)) : (hot ? Hex(0xF5F5F5) : lg::Color{1, 1, 1, 1});
                painter.FillRoundedRect(r, kBtnH * 0.5f, WithAlpha(bg, hv));
            }
            TextRun& t = head_runs_[static_cast<size_t>(1 + b)];
            t.Set(*words[b], type::kCaption, type::kSemibold);
            const lg::Point at{std::round(r.x + (r.w - t.Size().w) * 0.5f), r.y + (r.h - t.Size().h) * 0.5f};
            if (prepare) t.Prepare(painter, at, WithAlpha(ink, hv), back);
            else t.Draw(painter, at, WithAlpha(ink, hv), back);
        }
        painter.PopTransform();
    }

    int front = -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (!items_[static_cast<size_t>(i)].leaving) {
            front = i;
            break;
        }
    }
    // 旧的在后：从最后一张画到最新的。
    for (int i = static_cast<int>(items_.size()) - 1; i >= 0; --i) {
        Item& it = items_[static_cast<size_t>(i)];
        Layout(it, reg.w);
        const Placed pl = Place(it);
        if (pl.op <= 0.002f) continue;
        const float s = pl.scale;
        if (!prepare) {
            DrawBoxShadow(painter, pl.r, kRadius * s, 10.0f * s, 30.0f * s, {0.0f, 0.0f, 0.0f, 0.1f * pl.op});
            pane::Paint(painter, *this, pl.r, kRadius * s, pl.op, dark, Surface(theme), ResolveMaterial(), pl.r.h);
        }
        const float ca = pl.op * (i == front ? 1.0f : pl.content);
        // 离开（含滑走）：说的话在淡出的同时糊掉。
        const float lb = it.leaving ? kLeaveBlur * EaseOut(std::min(1.0f, it.leave_t / (it.swipe != 0 ? kSwipeOut : kLeave))) : 0.0f;
        if (ca > 0.002f) {
            // 内容裁到通知的高度，随玻璃缩放（未缩放坐标里排，再以底边中点缩放）。
            if (prepare) painter.PrepareRoundedClip(pl.r, kRadius * s);
            else painter.PushRoundedClip(pl.r, kRadius * s);
            const float rw = pl.r.w / s, rh = pl.r.h / s;
            const lg::Rect r0{pl.r.x + (pl.r.w - rw) * 0.5f, pl.r.Bottom() - rh, rw, rh};
            painter.PushScale({r0.x + r0.w * 0.5f, r0.Bottom()}, s, s);
            float x = r0.x + kPadL;
            if (it.spec.type != ToastType::Plain) {
                if (!prepare) {
                    const lg::Rect ir{x, r0.y + (r0.h - kIcon) * 0.5f, kIcon, kIcon};
                    if (lb < 0.25f) {
                        PaintIcon(painter, it, ir, WithAlpha(ink, ca));
                    } else if (!PaintIconBlurred(it.spec.type, it.spin, painter, ir, WithAlpha(ink, ca), lb)) {
                        // 退路：与 DrawRunBlurred 同样的近似（中心 + 两圈各 6 次，分摊不透明度）。
                        PaintIcon(painter, it, ir, WithAlpha(ink, ca * 0.3f));
                        for (int ring = 1; ring <= 2; ++ring) {
                            const float rr = lb * 0.5f * static_cast<float>(ring), w = ring == 1 ? 0.07f : 0.0467f;
                            for (int k = 0; k < 6; ++k) {
                                const float an = 1.0471976f * static_cast<float>(k) + (ring == 2 ? 0.5235988f : 0.0f);
                                PaintIcon(painter, it, {ir.x + rr * std::cos(an), ir.y + rr * std::sin(an), ir.w, ir.h},
                                          WithAlpha(ink, ca * w));
                            }
                        }
                    }
                }
                x += kIcon + kGapX;
            }
            float th = kLine * static_cast<float>(it.title_lines.size());
            if (!it.desc_lines.empty()) th += kTextGap + kLine * static_cast<float>(it.desc_lines.size());
            float y = r0.y + (r0.h - th) * 0.5f;
            size_t run = 0;
            for (const std::wstring& line : it.title_lines) {
                TextRun& t = it.runs[run++];
                t.Set(line, type::kBody, type::kSemibold);
                const lg::Point at{x, y + (kLine - t.Size().h) * 0.5f};
                DrawRunBlurred(painter, t, at, WithAlpha(ink, ca), lb, prepare, back);
                y += kLine;
            }
            if (!it.desc_lines.empty()) y += kTextGap;
            for (const std::wstring& line : it.desc_lines) {
                TextRun& t = it.runs[run++];
                t.Set(line, type::kBody, type::kRegular);
                const lg::Point at{x, y + (kLine - t.Size().h) * 0.5f};
                DrawRunBlurred(painter, t, at, WithAlpha(ink, 0.7f * ca), lb, prepare, back);
                y += kLine;
            }
            if (it.action_w > 0.0f) {
                const lg::Rect ar{r0.Right() - kPadR - it.action_w, r0.y + (r0.h - kBtnH) * 0.5f, it.action_w, kBtnH};
                const float k = Lerp(1.0f, 0.97f, it.action_press);
                painter.PushScale({ar.x + ar.w * 0.5f, ar.y + ar.h * 0.5f}, k, k);
                if (!prepare) painter.FillRoundedRect(ar, kBtnH * 0.5f, WithAlpha(ink, (0.10f + 0.05f * it.action_hover) * ca));
                TextRun& t = it.runs[run++];
                t.Set(it.spec.action, type::kCaption, type::kSemibold);
                const lg::Point at{std::round(ar.x + (ar.w - t.Size().w) * 0.5f), ar.y + (ar.h - t.Size().h) * 0.5f};
                DrawRunBlurred(painter, t, at, WithAlpha(ink, ca), lb, prepare, back);
                painter.PopTransform();
            }
            painter.PopTransform();
            if (!prepare) painter.PopRoundedClip();
        }
        // 左上角的关闭钮：悬停时出现，开始离开的那一刻就没了。
        if (!prepare && it.corner > 0.002f && !it.leaving) {
            const float a = it.corner * pl.op;
            const lg::Rect c = CornerRect(pl);
            const float k = Lerp(1.0f, 0.92f, it.close_press);
            painter.PushScale({c.x + c.w * 0.5f, c.y + c.h * 0.5f}, k, k);
            DrawBoxShadow(painter, c, kCorner * 0.5f, 2.0f, 6.0f, {0.0f, 0.0f, 0.0f, (dark ? 0.3f : 0.12f) * a});
            painter.FillRoundedRect(c.Inset(-0.5f, -0.5f), kCorner * 0.5f + 0.5f,
                                    dark ? lg::Color{1, 1, 1, 0.2f * a} : lg::Color{0, 0, 0, 0.12f * a});
            painter.FillRoundedRect(c, kCorner * 0.5f, WithAlpha(dark ? Hex(0x262626) : lg::Color{1, 1, 1, 1}, a));
            const bool hot = hot_ == i && hot_part_ == Part::Close;
            const lg::Color xc = dark ? (hot ? lg::Color{1, 1, 1, 1} : Hex(0xD4D4D4)) : (hot ? neutral::k900 : Hex(0x525252));
            const float q = 10.0f / 24.0f, ox = c.x + 6.0f, oy = c.y + 6.0f;
            const lg::Point l1[2] = {{ox + 6 * q, oy + 6 * q}, {ox + 18 * q, oy + 18 * q}};
            const lg::Point l2[2] = {{ox + 18 * q, oy + 6 * q}, {ox + 6 * q, oy + 18 * q}};
            painter.StrokeOpenPolyline(l1, 2, WithAlpha(xc, a), 2.75f * q);
            painter.StrokeOpenPolyline(l2, 2, WithAlpha(xc, a), 2.75f * q);
            painter.PopTransform();
        }
    }
}

void Toaster::PrepareTop(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }

void Toaster::DrawTop(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

}  // namespace lg
