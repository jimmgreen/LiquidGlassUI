// tree.cpp —— lg::Tree：子行从父行底下流出、导槽随之灌下的玻璃大纲树。选中胶囊与 List 同一套透镜。
#include "lg/Tree.h"
#include "lg/Type.h"
#include "lg/Draw.h"
#include "lg/Glass.h"
#include "lg/GlassPaint.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace lg {
namespace {

constexpr uint32_t kVkReturn = 0x0D, kVkEnd = 0x23, kVkHome = 0x24;
constexpr uint32_t kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr float kRowDefault = 34.0f;
constexpr float kTop = 4.0f;             // 内容上下留白
constexpr float kInsetX = 6.0f;
constexpr float kInsetY = 1.5f;
constexpr float kBarRoom = 14.0f;
constexpr float kPadX = 8.0f;
constexpr float kIndent = 18.0f;         // 每级缩进
constexpr float kChevronSlot = 18.0f;    // 箭头占位
constexpr float kIcon = 16.0f, kIconGap = 8.0f;
constexpr float kTitle = type::kBody, kSmall = type::kCaption;
constexpr float kRadius = 10.0f;
constexpr float kOptionUnits = 80.0f;
constexpr float kOptics = kOptionUnits * 1.35f / 120.0f;
constexpr float kTravelH = 0.35f;
constexpr float kTravelW = 0.04f;
constexpr kit::SpringParam kOpen{15.0f, 0.62f};     // 子行流出：与 Label 展开同一根弹簧（略带回弹）
constexpr kit::SpringParam kClose{20.0f, 0.9f};     // 流回：更利落，不回弹
constexpr kit::SpringParam kHoverSlide{18.0f, 0.55f};
constexpr kit::SpringParam kLift{30.0f, 0.8f};

}  // namespace

namespace detail {

struct TreeNode {
    int parent = -1;
    std::vector<int> kids;
    std::wstring title, trailing;
    lg::Icon icon = lg::Icon::None;
    TextRun title_run, trail_run;
    bool laid = false;
    bool expanded = false;
    kit::Spring open{};   // 0 收起 → 1 展开（可略超 1：回弹）
};

struct TreeRow {
    int id;
    int depth;
    float y;              // 行顶（本地 DIP）
    float clip_top, clip_bot;
    float alpha;
};

struct TreeGroove {
    float x, top, bot, alpha;
};

class TreeBody : public GlassOf<TreeBody> {
    friend class lg::Tree;

public:
    explicit TreeBody(Tree& owner) : owner_(owner) {}

    std::vector<std::unique_ptr<TreeNode>> nodes;
    std::vector<int> roots;
    int selected = -1;
    float row_h = kRowDefault;
    lg::Color tint{0.0f, 0.0f, 0.0f, 0.0f};
    std::function<void(int)> on_select, on_activate;
    std::function<void(int, bool)> on_expand;

    bool Valid(int id) const noexcept { return id >= 0 && id < static_cast<int>(nodes.size()); }
    TreeNode& N(int id) { return *nodes[static_cast<size_t>(id)]; }
    const TreeNode& N(int id) const { return *nodes[static_cast<size_t>(id)]; }
    const std::vector<int>& Kids(int id) const { return id < 0 ? roots : N(id).kids; }

    int Append(int parent, std::wstring_view title, std::wstring_view trailing, lg::Icon icon) {
        auto n = std::make_unique<TreeNode>();
        n->parent = Valid(parent) ? parent : -1;
        n->title = title;
        n->trailing = trailing;
        n->icon = icon;
        const int id = static_cast<int>(nodes.size());
        (n->parent < 0 ? roots : N(parent).kids).push_back(id);
        nodes.push_back(std::move(n));
        return id;
    }

    void Repaint() { Invalidate(); }
    void Changed() {
        active_ = false;
        RelayoutParent();
        Invalidate();
    }

    void SetExpanded(int id, bool on, bool animate) {
        if (!Valid(id)) return;
        TreeNode& n = N(id);
        if (n.kids.empty() || n.expanded == on) return;
        n.expanded = on;
        if (!animate || MotionScale() <= 0.0f || !WindowOf()) {
            n.open.Snap(on ? 1.0f : 0.0f);
        } else {
            if (std::find(moving_.begin(), moving_.end(), id) == moving_.end()) moving_.push_back(id);
            Animate();
        }
        // 选中项被收进去了：选中退回到这个节点（原地，不走透镜）。
        if (!on && selected >= 0 && IsAncestor(id, selected)) Select(id, false);
        RelayoutParent();
        Invalidate();
        if (on_expand) on_expand(id, on);
    }

    void Select(int id, bool slide) {
        if (!Valid(id)) id = -1;
        if (id == selected) return;
        const int before = selected;
        // 祖先先展开。
        for (int p = id >= 0 ? N(id).parent : -1; p >= 0; p = N(p).parent) SetExpanded(p, true, slide);
        selected = id;
        if (id >= 0) {
            float y_before = 0.0f;
            if (before >= 0 && slide && MotionScale() > 0.0f && WindowOf() && Locate(before, false, y_before)) {
                if (!active_) Place(y_before + row_h * 0.5f);
                active_ = true;
            } else {
                active_ = false;
            }
            Reveal(id, slide);
        }
        Animate();
        Invalidate();
        if (on_select) on_select(selected);
    }

    // 键盘顺序：按“已展开”标志（不看动画进度）铺开的可见节点。
    void Order(int id, std::vector<int>& out) const {
        for (int k : Kids(id)) {
            out.push_back(k);
            if (N(k).expanded) Order(k, out);
        }
    }

    bool Key(uint32_t vk) {
        if (nodes.empty()) return false;
        std::vector<int> order;
        Order(-1, order);
        const auto it = std::find(order.begin(), order.end(), selected);
        const int pos = it == order.end() ? -1 : static_cast<int>(it - order.begin());
        const int n = static_cast<int>(order.size());
        switch (vk) {
        case kVkUp: Select(order[static_cast<size_t>(std::max(0, pos - 1))], true); return true;
        case kVkDown: Select(order[static_cast<size_t>(std::min(n - 1, pos + 1))], true); return true;
        case kVkHome: Select(order.front(), true); return true;
        case kVkEnd: Select(order.back(), true); return true;
        case kVkRight:
            if (selected < 0) return false;
            if (!N(selected).kids.empty() && !N(selected).expanded) SetExpanded(selected, true, true);
            else if (!N(selected).kids.empty()) Select(N(selected).kids.front(), true);
            return true;
        case kVkLeft:
            if (selected < 0) return false;
            if (N(selected).expanded) SetExpanded(selected, false, true);
            else if (N(selected).parent >= 0) Select(N(selected).parent, true);
            return true;
        case kVkReturn:
            if (selected < 0) return false;
            if (on_activate) on_activate(selected);
            else SetExpanded(selected, !N(selected).expanded, true);
            return true;
        default: return false;
        }
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme&) override {
        const float w = available.w < 1e5f ? available.w : 300.0f;
        float total = 0.0f;
        for (int r : roots) total += row_h + Grow(r, false) * Inner(r, false);
        return {w, total + kTop * 2.0f};
    }

    void Arrange(const lg::Rect& absolute) override {
        lg::ControlOf<TreeBody>::Arrange(absolute);
        if (pending_reveal_ >= 0 && owner_.AbsoluteBounds().h >= 1.0f) Reveal(pending_reveal_, false);
    }

    void OnMouseLeave() override {
        GlassOf::OnMouseLeave();
        Animate();
    }

    void OnMouseDown(lg::Point local, uint32_t) override {
        if (!owner_.HasFocus()) owner_.Focus();
        const TreeRow* r = RowAt(local.y);
        if (!r) return;
        const TreeNode& n = N(r->id);
        // 点箭头 = 只展开 / 收起（不改选中，与 Finder / 资源管理器一致）；已选中的父项再点一次也展开 / 收起。
        const float chev_x = ChevronX(r->depth);
        const bool on_chevron = std::fabs(local.x + AbsoluteBounds().x - chev_x) <= kChevronSlot * 0.6f;
        if (!n.kids.empty() && (on_chevron || r->id == selected)) {
            SetExpanded(r->id, !n.expanded, true);
            return;
        }
        if (on_chevron) return;
        Select(r->id, true);
    }

    void OnMouseDoubleClick(lg::Point local) override {
        const TreeRow* r = RowAt(local.y);
        if (r && on_activate) on_activate(r->id);
    }

    bool TickMotion(float dt) override {
        bool moving = GlassOf::TickMotion(dt);
        const bool still = MotionScale() <= 0.0f;
        // 展开 / 收起
        bool relayout = false;
        for (size_t i = 0; i < moving_.size();) {
            TreeNode& n = N(moving_[i]);
            const float to = n.expanded ? 1.0f : 0.0f;
            bool m = false;
            if (still) n.open.Snap(to);
            else m = n.open.Step(to, n.expanded ? kOpen : kClose, dt);
            relayout = true;
            if (!m) moving_.erase(moving_.begin() + static_cast<ptrdiff_t>(i));
            else ++i;
        }
        if (relayout) {
            RelayoutParent();
            moving = true;
        }
        // 悬停胶囊
        const TreeRow* hot = hovered_ ? RowAt(pointer_.y) : nullptr;
        if (hot) {
            const float cy = hot->y + row_h * 0.5f;
            if (ha_.x < 0.02f || still) hy_.Snap(cy);
            else moving = hy_.Step(cy, kHoverSlide, dt) || moving;
        }
        if (still) ha_.Snap(hot ? 1.0f : 0.0f);
        else moving = ha_.Step(hot ? 1.0f : 0.0f, {22.0f, 1.0f}, dt) || moving;
        // 行进透镜
        if (!active_ || selected < 0) return moving;
        float y = 0.0f;
        if (still || !Locate(selected, false, y)) {
            active_ = false;
            return moving;
        }
        const float goal = y + row_h * 0.5f;
        bool m = my_.Step(goal, kit::kSlide, dt);
        const bool traveling = std::fabs(my_.x - goal) > row_h * 0.06f;
        if (was_traveling_ && !traveling) Flash({0.0f, 0.0f}, CapsuleAt(goal - row_h * 0.5f), true);
        was_traveling_ = traveling;
        m = lp_.Step(traveling ? 1.0f : 0.0f, traveling ? kLift : kit::kPress, dt) || m;
        if (!m && flash_.x <= 0.004f) active_ = false;
        return m || moving || active_;
    }

    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }

private:
    // ---- 几何 ----
    float Grow(int id, bool fin) const {
        const TreeNode& n = N(id);
        if (n.kids.empty()) return 0.0f;
        return fin ? (n.expanded ? 1.0f : 0.0f) : std::max(0.0f, n.open.x);
    }
    // 子树（不含自己）在完全展开时的高度；子孙按各自展开量计。
    float Inner(int id, bool fin) const {
        float s = 0.0f;
        for (int k : N(id).kids) {
            s += row_h;
            const float g = Grow(k, fin);
            if (g > 0.001f) s += g * Inner(k, fin);
        }
        return s;
    }

    bool IsAncestor(int a, int id) const {
        for (int p = Valid(id) ? N(id).parent : -1; p >= 0; p = N(p).parent) {
            if (p == a) return true;
        }
        return false;
    }

    // 节点行顶（本地 DIP）；fin = 按展开标志（动画终点）。
    bool Find(int id, float y, int target, bool fin, float& out) const {
        if (id == target) {
            out = y;
            return true;
        }
        const float g = Grow(id, fin);
        if (g <= 0.001f) return false;
        const float inner = Inner(id, fin);
        float cy = y + row_h - (1.0f - std::min(g, 1.0f)) * inner;
        for (int k : N(id).kids) {
            if (Find(k, cy, target, fin, out)) return true;
            const float gk = Grow(k, fin);
            cy += row_h + (gk > 0.001f ? gk * Inner(k, fin) : 0.0f);
        }
        return false;
    }
    bool Locate(int target, bool fin, float& out) const {
        float y = kTop;
        for (int r : roots) {
            if (Find(r, y, target, fin, out)) return true;
            const float g = Grow(r, fin);
            y += row_h + (g > 0.001f ? g * Inner(r, fin) : 0.0f);
        }
        return false;
    }

    void Reveal(int id, bool animate) {
        const float vh = owner_.AbsoluteBounds().h;
        if (vh < 1.0f) {
            pending_reveal_ = id;
            return;
        }
        pending_reveal_ = -1;
        float top = 0.0f;
        if (!Locate(id, true, top)) return;
        const float y = owner_.OffsetY();
        if (top < y) owner_.ScrollToY(std::max(0.0f, top - kTop), animate);
        else if (top + row_h > y + vh) owner_.ScrollToY(top + row_h - vh + kTop, animate);
    }

    // 铺开视口里的行（本地坐标）。收起与视口外的子树整棵跳过。
    float Walk(int id, int depth, float y, float ct, float cb, float alpha, float vt, float vb) {
        if (y < cb && y + row_h > ct && y + row_h > vt && y < vb) rows_.push_back({id, depth, y, ct, cb, alpha});
        const float g = Grow(id, false);
        if (g <= 0.001f) return row_h;
        const float inner = inner_[static_cast<size_t>(id)];
        const float vis = g * inner;
        const float top = y + row_h;
        const float slide = std::min(g, 1.0f);
        const float nct = std::max(ct, top);
        const float ncb = std::min(cb, top + std::min(vis, inner));
        if (ncb > nct && top + vis > vt && top < vb) {
            float cy = top - (1.0f - slide) * inner;
            float last_center = top;
            for (int k : N(id).kids) {
                const float gk = Grow(k, false);
                const float hk = row_h + (gk > 0.001f ? gk * inner_[static_cast<size_t>(k)] : 0.0f);
                if (cy + hk > nct && cy < ncb) Walk(k, depth + 1, cy, nct, ncb, alpha * kit::Saturate(g), vt, vb);
                last_center = cy + row_h * 0.5f;
                cy += hk;
            }
            grooves_.push_back({ChevronX(depth), top + 1.0f, std::min(last_center, ncb), alpha * kit::Saturate(g * 1.4f)});
        }
        return row_h + vis;
    }

    float FillInner(int id) {
        float s = 0.0f;
        for (int k : N(id).kids) {
            s += row_h;
            const float g = Grow(k, false);
            if (g > 0.001f) s += g * FillInner(k);
        }
        inner_[static_cast<size_t>(id)] = s;
        return s;
    }

    void Layout() {
        rows_.clear();
        grooves_.clear();
        inner_.assign(nodes.size(), 0.0f);
        const lg::Rect a = AbsoluteBounds();
        const lg::Rect v = owner_.AbsoluteBounds();
        const float vt = v.y - a.y - row_h, vb = v.Bottom() - a.y + row_h;
        float y = kTop;
        for (int r : roots) {
            if (Grow(r, false) > 0.001f) FillInner(r);
            y += Walk(r, 0, y, -1e9f, 1e9f, 1.0f, vt, vb);
        }
    }

    const TreeRow* RowAt(float local_y) const {
        for (const TreeRow& r : rows_) {
            if (local_y >= std::max(r.y, r.clip_top) && local_y < std::min(r.y + row_h, r.clip_bot) && r.alpha > 0.5f) return &r;
        }
        return nullptr;
    }

    float RightInset() const {
        return kInsetX + (owner_.ContentHeight() > owner_.AbsoluteBounds().h + 0.5f ? kBarRoom - kInsetX * 0.5f : 0.0f);
    }
    float ChevronX(int depth) const { return AbsoluteBounds().x + kInsetX + kPadX + depth * kIndent + kChevronSlot * 0.5f - 2.0f; }
    lg::Rect CapsuleAt(float local_top) const {
        const lg::Rect a = AbsoluteBounds();
        return {a.x + kInsetX, a.y + local_top + kInsetY, a.w - kInsetX - RightInset(), row_h - kInsetY * 2.0f};
    }
    lg::Rect LensRect() const {
        const lg::Rect a = AbsoluteBounds();
        const float p = std::clamp(lp_.x, -0.12f, 1.15f);
        const float full = a.w - kInsetX - RightInset();
        const float hw = full * 0.5f * (1.0f - kTravelW * p);
        const float hh = (row_h - kInsetY * 2.0f) * 0.5f * (1.0f + kTravelH * p);
        const float cx = a.x + kInsetX + full * 0.5f;
        return {cx - hw, a.y + my_.x - hh, hw * 2.0f, hh * 2.0f};
    }
    void Place(float center) {
        my_.Snap(center);
        lp_.Snap(0.0f);
    }
    lg::Color SelColor(bool dark) const noexcept {
        if (tint.a > 0.0f) return tint;
        return dark ? lg::Color{0.235f, 0.235f, 0.243f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
    }

    struct Cells {
        lg::Point chev;
        lg::Rect icon;
        lg::Point title, trail;
        float title_w;
    };
    Cells CellsOf(const TreeRow& r) {
        TreeNode& n = N(r.id);
        if (!n.laid) {
            n.title_run.Set(n.title, kTitle, r.depth == 0 ? 600 : 400);
            n.trail_run.Set(n.trailing, kSmall, 500);
            n.laid = true;
        }
        const lg::Rect a = AbsoluteBounds();
        const float cy = a.y + r.y + row_h * 0.5f;
        Cells c;
        c.chev = {ChevronX(r.depth), cy};
        float x = a.x + kInsetX + kPadX + r.depth * kIndent + kChevronSlot;
        if (n.icon != lg::Icon::None) {
            c.icon = {x, std::round(cy - kIcon * 0.5f), kIcon, kIcon};
            x += kIcon + kIconGap;
        }
        const float right = a.x + a.w - RightInset() - kPadX - 4.0f;
        const float tw = n.trail_run.Empty() ? 0.0f : std::ceil(n.trail_run.Size().w);
        c.title = {std::round(x), std::round(cy - n.title_run.Size().h * 0.5f)};
        c.title_w = std::max(0.0f, std::min(n.title_run.Size().w, right - tw - 10.0f - x));
        c.trail = {std::round(right - tw), std::round(cy - n.trail_run.Size().h * 0.5f)};
        return c;
    }

    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        if (nodes.empty()) return;
        if (prepare) Layout();
        const lg::PageColors p = Page(theme);
        const bool dark = p.dark;
        const lg::Rect a = AbsoluteBounds();
        const lg::Color back = p.stage;
        lg::Color ink = p.foreground;
        lg::Color muted = p.foreground;
        muted.a *= dark ? 0.62f : 0.58f;
        lg::Color faint = p.foreground;
        faint.a *= dark ? 0.44f : 0.42f;
        const bool lens = active_ && selected >= 0;
        const float pc = lens ? kit::Saturate(lp_.x) : 0.0f;
        if (prepare && lens) painter.PrepareRoundedClip(LensRect(), kRadius);
        auto fade = [](lg::Color c, float k) { return lg::Color{c.r, c.g, c.b, c.a * k}; };

        if (!prepare) {
            // 导槽：刻进玻璃的细槽，随子行一起往下灌。
            const lg::Color shade = dark ? lg::Color{0.0f, 0.0f, 0.0f, 0.45f} : lg::Color{0.0f, 0.0f, 0.0f, 0.10f};
            const lg::Color hi = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.07f} : lg::Color{1.0f, 1.0f, 1.0f, 0.85f};
            for (const TreeGroove& g : grooves_) {
                if (g.bot - g.top < 1.0f || g.alpha < 0.01f) continue;
                const float x = std::round(g.x);
                const lg::Rect gr{x, a.y + g.top, 1.0f, g.bot - g.top};
                painter.FillRoundedRect(gr, 0.5f, fade(shade, g.alpha));
                painter.FillRoundedRect({x + 1.0f, gr.y, 1.0f, gr.h}, 0.5f, fade(hi, g.alpha));
            }
            // 悬停
            const float ha = kit::Saturate(ha_.x);
            const TreeRow* hot = ha > 0.01f ? RowAt(hy_.x) : nullptr;
            if (ha > 0.01f && (!hot || hot->id != selected || lens)) {
                const lg::Rect hr = CapsuleAt(hy_.x - row_h * 0.5f);
                painter.FillRoundedRect(hr, kRadius, dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.06f * ha} : lg::Color{0.0f, 0.0f, 0.0f, 0.045f * ha});
            }
            // 静止选中胶囊（跟着行走：展开 / 收起时不变透镜）
            if (selected >= 0 && !lens) {
                for (const TreeRow& r : rows_) {
                    if (r.id != selected) continue;
                    const lg::Rect sr = CapsuleAt(r.y);
                    painter.PushClip({a.x, a.y + r.clip_top, a.w, std::max(0.0f, r.clip_bot - r.clip_top)});
                    DrawBoxShadow(painter, sr, kRadius, 2.0f, 8.0f, {0.0f, 0.0f, 0.0f, (dark ? 0.35f : 0.10f) * r.alpha});
                    painter.FillRoundedRect(sr, kRadius, fade(SelColor(dark), r.alpha));
                    painter.StrokeRoundedRect(sr, kRadius, dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.10f * r.alpha} : lg::Color{0.0f, 0.0f, 0.0f, 0.05f * r.alpha}, 0.5f);
                    painter.PopClip();
                }
            }
        }

        // 行
        for (const TreeRow& r : rows_) {
            const TreeNode& n = N(r.id);
            const Cells c = CellsOf(r);
            const bool on_tint = tint.a > 0.0f && r.id == selected && !lens;
            const lg::Color ti = fade(on_tint ? lg::Color{1, 1, 1, 1} : ink, r.alpha);
            const lg::Color mi = fade(on_tint ? lg::Color{1, 1, 1, 0.8f} : muted, r.alpha);
            const lg::Color fi = fade(on_tint ? lg::Color{1, 1, 1, 0.7f} : faint, r.alpha);
            const bool clipped = r.clip_top > r.y || r.clip_bot < r.y + row_h;
            if (clipped) painter.PushClip({a.x, a.y + r.clip_top, a.w, std::max(0.0f, r.clip_bot - r.clip_top)});
            if (prepare) {
                N(r.id).title_run.Prepare(painter, c.title, ti, back);
                if (!n.trail_run.Empty()) N(r.id).trail_run.Prepare(painter, c.trail, fi, back);
                if (clipped) painter.PopClip();
                continue;
            }
            if (!n.kids.empty()) {
                const float deg = -90.0f + 90.0f * std::max(0.0f, n.open.x);
                painter.DrawChevron(c.chev, 9.0f, deg, mi, 1.6f);
            }
            if (n.icon != lg::Icon::None) DrawIcon(painter, n.icon, c.icon, mi);
            painter.PushClip({c.title.x, a.y + r.y, c.title_w, row_h});
            N(r.id).title_run.Draw(painter, c.title, ti, back);
            painter.PopClip();
            if (!n.trail_run.Empty()) N(r.id).trail_run.Draw(painter, c.trail, fi, back);
            if (clipped) painter.PopClip();
        }
        if (prepare) return;

        if (lens) {
            const lg::Rect lr = LensRect();
            GlassOverlay layers[kMaxGlassOverlays];
            int k = 0;
            for (const TreeRow& r : rows_) {
                if (k + 3 > kMaxGlassOverlays) break;
                if (a.y + r.y + row_h < lr.y - row_h || a.y + r.y > lr.Bottom() + row_h) continue;
                const TreeNode& n = N(r.id);
                const Cells c = CellsOf(r);
                const lg::Size ts = n.title_run.Size();
                GlassOverlay t{OverlayKind::Text, {c.title.x, c.title.y, ts.w, ts.h}, 0.0f, ink};
                t.text = n.title;
                t.font_size = kTitle;
                t.font_weight = r.depth == 0 ? 600 : 400;
                t.clip = {c.title.x, c.title.y - 2.0f, c.title_w, ts.h + 4.0f};
                layers[k++] = t;
                if (n.icon != lg::Icon::None) {
                    GlassOverlay ic{OverlayKind::Icon, c.icon, 0.0f, muted};
                    ic.icon = n.icon;
                    layers[k++] = ic;
                }
                if (!n.trail_run.Empty()) {
                    const lg::Size rs = n.trail_run.Size();
                    GlassOverlay t2{OverlayKind::Text, {c.trail.x, c.trail.y, rs.w, rs.h}, 0.0f, faint};
                    t2.text = n.trailing;
                    t2.font_size = kSmall;
                    t2.font_weight = 500;
                    layers[k++] = t2;
                }
            }
            const float frost = 1.0f - pc;
            const float unit = (row_h - kInsetY * 2.0f) / kOptionUnits;
            const float bevel = kit::Lerp(kOptionUnits * 0.42f, 62.0f * kOptics, pc);
            kit::Lens L;
            L.unit = unit;
            L.hx = lr.w * 0.5f / unit;
            L.hy = lr.h * 0.5f / unit;
            L.radius = kRadius / unit;
            L.bevel = std::min(bevel, kRadius / unit * 1.2f);
            L.band = bevel * 0.35f;
            L.refract = kit::Lerp(6.0f, 37.0f, pc) * kOptics * kit::Lerp(0.06f, 1.0f, pc);
            L.mag = 0.12f * pc;
            L.disp = 0.12f * pc;
            L.blur_center = kit::Lerp(0.35f, 4.0f, frost);
            L.blur_edge = kit::Lerp(2.2f, 4.0f, frost);
            L.frost = frost;
            L.shadow_opacity = 0.10f * kit::Lerp(0.55f, 1.0f, pc);
            L.shadow_softness = 18.0f * kOptics * kit::Lerp(0.6f, 1.0f, pc);
            L.shadow_offset = 9.0f * kOptics * kit::Lerp(0.5f, 1.0f, pc);
            L.rim = 0.55f * pc;
            L.caustic = 0.08f * pc;
            L.inner = 0.1f * pc;
            L.top_refl = 0.3f * pc;
            L.top_base = 0.02f * pc;
            L.fresnel = 0.02f;
            L.runtime_palette = false;
            const lg::Color hl = SelColor(dark);
            GlassPaint g;
            g.shape = {lr, std::min(kRadius * (1.0f + 0.4f * pc), lr.h * 0.5f)};
            g.material = ResolveMaterial();
            g.material.optics = GlassOptics::Kit;
            g.material.tinted = false;
            g.material.color = hl;
            g.has_lens = true;
            g.lens = L;
            g.mode = KitMode::Refract;
            g.press = pc;
            g.dark = dark;
            g.surface = p.stage;
            g.overlays = layers;
            g.overlay_count = k;
            FillLight(g, lr, dark);
            if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(lr, kRadius, hl);
            const float front = 1.0f - pc;
            if (front > 0.004f) {
                painter.PushRoundedClip(lr, kRadius);
                for (const TreeRow& r : rows_) {
                    if (a.y + r.y + row_h < lr.y || a.y + r.y > lr.Bottom()) continue;
                    const TreeNode& n = N(r.id);
                    const Cells c = CellsOf(r);
                    if (!n.kids.empty()) painter.DrawChevron(c.chev, 9.0f, -90.0f + 90.0f * std::max(0.0f, n.open.x), fade(muted, front), 1.6f);
                    if (n.icon != lg::Icon::None) DrawIcon(painter, n.icon, c.icon, fade(muted, front));
                    N(r.id).title_run.Draw(painter, c.title, fade(ink, front), back);
                    if (!n.trail_run.Empty()) N(r.id).trail_run.Draw(painter, c.trail, fade(faint, front), back);
                }
                painter.PopRoundedClip();
            }
        }
        if (owner_.FocusVisible() && selected >= 0) {
            for (const TreeRow& r : rows_) {
                if (r.id == selected) DrawFocusRing(painter, CapsuleAt(r.y), kRadius);
            }
        }
    }

    Tree& owner_;
    std::vector<TreeRow> rows_;
    std::vector<TreeGroove> grooves_;
    std::vector<float> inner_;
    std::vector<int> moving_;
    bool active_ = false;
    bool was_traveling_ = false;
    int pending_reveal_ = -1;
    kit::Spring my_{}, lp_{};
    kit::Spring hy_{}, ha_{};
};

}  // namespace detail

Tree::Tree() { body_ = &static_cast<lg::ScrollViewer&>(*this).Add<detail::TreeBody>(*this); }

Tree::~Tree() = default;

int Tree::Add(int parent, std::wstring_view title, std::wstring_view trailing, lg::Icon icon) {
    const int id = body_->Append(parent, title, trailing, icon);
    body_->Changed();
    return id;
}

bool Tree::SetItems(std::span<const TreeItem> items) {
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].parent < -1 || items[i].parent >= static_cast<int>(i)) return false;
    // 一次性换入，避免逐节点布局，也避免在构造失败时留下无效的父子索引。
    detail::TreeBody fresh(*this);
    fresh.nodes.reserve(items.size());
    for (const auto& item : items) fresh.Append(item.parent, item.title, item.trailing, item.icon);
    for (size_t i = 0; i < items.size(); ++i) {
        auto& n = *fresh.nodes[i];
        if (items[i].expanded && !n.kids.empty()) {
            n.expanded = true;
            n.open.Snap(1);
        }
    }
    body_->nodes.swap(fresh.nodes);
    body_->roots.swap(fresh.roots);
    body_->selected = -1;
    body_->moving_.clear();
    body_->rows_.clear();  // 下一次 Prepare 前不要命中旧节点。
    body_->Changed();
    return true;
}

bool Tree::UpdateItem(int id, std::wstring_view title, std::wstring_view trailing) {
    if (!body_->Valid(id)) return false;
    auto& n = body_->N(id);
    n.title = title;
    n.trailing = trailing;
    n.laid = false;
    body_->Repaint();
    return true;
}

Tree& Tree::Clear() {
    body_->nodes.clear();
    body_->roots.clear();
    body_->selected = -1;
    body_->moving_.clear();
    body_->rows_.clear();  // 下一次 Prepare 前不要命中旧节点。
    body_->Changed();
    return *this;
}

int Tree::Count() const noexcept { return static_cast<int>(body_->nodes.size()); }

int Tree::Parent(int id) const noexcept { return body_->Valid(id) ? body_->N(id).parent : -1; }

const std::wstring& Tree::Title(int id) const { return body_->nodes.at(static_cast<size_t>(id))->title; }

Tree& Tree::Expand(int id, bool expanded) {
    body_->SetExpanded(id, expanded, true);
    return *this;
}

bool Tree::Expanded(int id) const noexcept { return body_->Valid(id) && body_->N(id).expanded; }

Tree& Tree::ExpandAll(bool expanded) {
    for (int i = 0; i < Count(); ++i) body_->SetExpanded(i, expanded, true);
    return *this;
}

Tree& Tree::Select(int id) {
    body_->Select(id, true);
    return *this;
}

int Tree::Selected() const noexcept { return body_->selected; }

Tree& Tree::RowHeight(float height) {
    body_->row_h = std::max(20.0f, height);
    body_->Changed();
    return *this;
}

Tree& Tree::SelectionTint(lg::Color color) {
    body_->tint = color;
    body_->Repaint();
    return *this;
}

Tree& Tree::OnSelect(std::function<void(int)> fn) {
    body_->on_select = std::move(fn);
    return *this;
}

Tree& Tree::OnActivate(std::function<void(int)> fn) {
    body_->on_activate = std::move(fn);
    return *this;
}

Tree& Tree::OnExpand(std::function<void(int, bool)> fn) {
    body_->on_expand = std::move(fn);
    return *this;
}

bool Tree::Focusable() const noexcept { return !body_->nodes.empty(); }

bool Tree::OnKey(uint32_t vk) { return body_->Key(vk) || lg::Scroll::OnKey(vk); }

lg::AutomationControlType Tree::AutomationType() const noexcept { return lg::AutomationControlType::Tree; }

std::wstring Tree::AutomationName() const {
    return body_->Valid(body_->selected) ? body_->N(body_->selected).title : lg::Scroll::AutomationName();
}

int Tree::AutomationExpandState() const noexcept {
    const int s = body_->selected;
    if (!body_->Valid(s) || body_->N(s).kids.empty()) return 3;   // LeafNode
    return body_->N(s).expanded ? 1 : 0;
}

bool Tree::AutomationExpand() {
    body_->SetExpanded(body_->selected, true, true);
    return body_->Valid(body_->selected);
}

bool Tree::AutomationCollapse() {
    body_->SetExpanded(body_->selected, false, true);
    return body_->Valid(body_->selected);
}

}  // namespace lg
