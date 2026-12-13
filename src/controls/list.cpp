// list.cpp —— lg::List：虚拟化玻璃列表。选中胶囊与 Tabs 同一套透镜（静止磨砂高亮 ↔ 行进中的清透透镜）。
#include "lg/List.h"
#include "engine/typography.h"
#include "lg/Type.h"
#include "lg/Draw.h"
#include "lg/Glass.h"
#include "lg/GlassPaint.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace lg {
namespace {

constexpr uint32_t kVkReturn = 0x0D, kVkPrior = 0x21, kVkNext = 0x22, kVkEnd = 0x23, kVkHome = 0x24;
constexpr uint32_t kVkUp = 0x26, kVkDown = 0x28;
constexpr float kRow1 = 40.0f, kRow2 = 56.0f;
constexpr float kInsetX = 6.0f;          // 胶囊离两侧
constexpr float kInsetY = 2.0f;          // 胶囊离行上下
constexpr float kBarRoom = 14.0f;        // 可滚动时右侧让出给滑块（Scroll 透镜 8 DIP + 余量）
constexpr float kPadX = 12.0f;           // 胶囊内边距
constexpr float kIcon = 18.0f, kIconGap = 10.0f;
constexpr float kTitle = type::kBody, kSmall = type::kCaption;
constexpr float kRadius = 12.0f;
constexpr float kOptionUnits = 80.0f;    // Tabs 的透镜设计单位
constexpr float kOptics = kOptionUnits * 1.35f / 120.0f;
constexpr float kTravelH = 0.35f;        // 行进中沿运动方向拉长
constexpr float kTravelW = 0.04f;
constexpr kit::SpringParam kHoverSlide{18.0f, 0.55f};
constexpr kit::SpringParam kLift{30.0f, 0.8f};    // 起步：透镜很快变清透（行间距离短，kPress 来不及张开）
constexpr float kBead = 64.0f;

}  // namespace

namespace detail {

struct ListRow {
    ListItem item;
    std::wstring group;
    int data = -1;
    bool header = false, grouped = false, expanded = true;
};

struct RowText {
    int view = -1;
    uint32_t font_generation = 0;
    TextRun title, detail, trail;
};

class ListBody : public GlassOf<ListBody> {
    friend class lg::List;

public:
    explicit ListBody(List& owner) : owner_(owner) {}

    std::vector<std::unique_ptr<ListRow>> entries;
    std::vector<ListRow*> rows;
    std::vector<int> positions;   // 数据行 → 可见行，折叠时为 -1
    std::vector<RowText> text{1};
    int down = -1;
    bool on_click = false, two_lines = false, command_style = false;
    std::function<void(std::wstring_view, bool)> on_expand;
    int selected = -1;
    float row_h = 0.0f;
    lg::Icon empty_icon = lg::Icon::None;
    std::wstring empty_title, empty_hint;
    TextRun empty_title_run, empty_hint_run;
    lg::Color tint{0.0f, 0.0f, 0.0f, 0.0f};
    std::function<void(int)> on_select, on_activate;

    float RowH() const noexcept {
        if (row_h > 0.0f) return row_h;
        return two_lines ? kRow2 : kRow1;
    }

    float RowsHeight() const noexcept {
        return rows.empty() ? 1.0f : RowH() * static_cast<float>(rows.size()) + 8.0f;
    }

    void Repaint() { Invalidate(); }

    void Append(ListItem item, const ListGroup* group = nullptr, bool header = false) {
        auto r = std::make_unique<ListRow>();
        r->item = std::move(item);
        r->header = header;
        r->grouped = group != nullptr;
        if (group && header) {
            r->group = group->id;
            r->expanded = group->expanded;
        }
        if (!header) {
            r->data = static_cast<int>(positions.size());
            positions.push_back(!group || group->expanded ? static_cast<int>(rows.size()) : -1);
        }
        if (!r->item.detail.empty()) two_lines = true;
        entries.push_back(std::move(r));
        if (header || !group || group->expanded) rows.push_back(entries.back().get());
    }

    void Expand(ListRow& header, bool open) {
        if (header.expanded == open) return;
        header.expanded = open;
        header.item.icon = open ? Icon::ChevronDown : Icon::ChevronRight;
        // 折叠时只重建双向索引，原始数据行号不变。
        ListRow* old = selected >= 0 ? rows[selected] : nullptr;
        rows.clear();
        for (auto& slot : text) slot.view = -1;
        selected = down = pending_reveal_ = -1;
        bool show = true;
        for (auto& row : entries) {
            if (row->header) show = row->expanded;
            const bool visible = show || row->header || !row->grouped;
            if (!row->header) positions[row->data] = visible ? static_cast<int>(rows.size()) : -1;
            if (!visible) continue;
            if (row.get() == old) selected = static_cast<int>(rows.size());
            rows.push_back(row.get());
        }
        Changed();
        if (auto fire = on_expand) {
            const auto id = header.group;
            fire(id, open);
        }
    }

    void Activate(int index) {
        if (index < 0 || index >= static_cast<int>(rows.size())) return;
        auto& entry = *rows[index];
        if (entry.header) Expand(entry, !entry.expanded);
        else if (auto fire = on_activate) fire(index);
    }

    // 只滚列表自己的视口（EnsureVisible 会一路冒泡把外层页面也滚走）。未排版时记下，排版后再滚。
    void Reveal(int index, bool animate) {
        const float vh = owner_.AbsoluteBounds().h;
        // 分组过滤后可能在新一轮 Measure 前就恢复了选择。此时旧滚动范围会截掉目标位置。
        if (vh < 1.0f || std::fabs(owner_.ContentHeight() - RowsHeight()) > 0.5f) {
            pending_reveal_ = index;
            return;
        }
        pending_reveal_ = -1;
        const float h = RowH();
        const float top = 4.0f + index * h;
        const float y = owner_.OffsetY();
        if (top < y) owner_.ScrollToY(std::max(0.0f, top - 4.0f), animate);
        else if (top + h > y + vh) owner_.ScrollToY(top + h - vh + 4.0f, animate);
    }

    void Changed() {
        ClearRowTip();
        if (selected >= static_cast<int>(rows.size())) selected = static_cast<int>(rows.size()) - 1;
        active_ = false;
        RelayoutParent();
        Invalidate();
    }

    void Select(int index, bool slide) {
        const int n = static_cast<int>(rows.size());
        index = n == 0 ? -1 : std::clamp(index, -1, n - 1);
        if (index == selected) return;
        const int before = selected;
        pending_reveal_ = -1;
        selected = index;
        if (index >= 0) {
            const float h = RowH();
            if (before < 0 || !slide || MotionScale() <= 0.0f || !WindowOf()) {
                Place(index);
            } else {
                if (!active_) Place(before);
                active_ = true;
            }
            Reveal(index, slide);
        }
        Animate();
        Invalidate();
        if (auto fire = on_select) fire(selected);
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme&) override {
        const float w = available.w < 1e5f ? available.w : 320.0f;
        return {w, RowsHeight()};  // 空状态只占 1 DIP，免被裁掉。
    }

    void Arrange(const lg::Rect& absolute) override {
        if (absolute.w != AbsoluteBounds().w || absolute.y != AbsoluteBounds().y) ClearRowTip();
        lg::ControlOf<ListBody>::Arrange(absolute);
        if (pending_reveal_ >= 0 && owner_.AbsoluteBounds().h >= 1.0f) Reveal(pending_reveal_, false);
    }

    void OnMouseMove(lg::Point local, uint32_t buttons) override {
        GlassOf::OnMouseMove(local, buttons);
        const int i = RowAt(local.y);
        if (i == tip_row_) return;
        ClearRowTip();
        if (i < 0 || !rows[i]->grouped) return;
        auto& r = *rows[i];
        const auto layout = LayoutRow(i, r);
        if (!layout.trim && (layout.trail_visible || r.item.trailing.empty())) return;
        tip_row_ = i;
        ToolTip(r.item.trailing.empty() ? r.item.title : r.item.title + L"  ·  " + r.item.trailing);
    }

    lg::Rect ToolTipAnchor() const override {
        return tip_row_ >= 0 ? CapsuleRect(tip_row_) : AbsoluteBounds();
    }

    void OnMouseLeave() override {
        ClearRowTip();
        GlassOf::OnMouseLeave();
        Animate();
    }

    void OnMouseDown(lg::Point local, uint32_t) override {
        if (!owner_.HasFocus()) owner_.Focus();   // 焦点给列表本身（视口大小），键盘随后可用
        const int i = RowAt(local.y);
        if (i < 0) return;
        down = i;
        const lg::Rect lr = CapsuleRect(i);
        BeginPress(local, lr, false);   // 按住：胶囊里亮一束白光（LIGHT）
        Select(i, true);
    }

    void OnMouseUp(lg::Point local, uint32_t) override {
        if (pressed_) EndPress();
        const int i = down;
        down = -1;
        if (i >= 0 && RowAt(local.y) == i && local.x >= 0 && local.x < AbsoluteBounds().w &&
            (on_click || rows[i]->header)) Activate(i);
    }

    void OnMouseDoubleClick(lg::Point local) override {
        const int i = RowAt(local.y);
        if (i >= 0 && !on_click && !rows[i]->header) Activate(i);
    }

    bool Key(uint32_t vk) {
        const int n = static_cast<int>(rows.size());
        if (n == 0) return false;
        const int page = std::max(1, static_cast<int>(owner_.AbsoluteBounds().h / RowH()) - 1);
        const int cur = selected < 0 ? -1 : selected;
        switch (vk) {
        case kVkUp: Select(cur <= 0 ? 0 : cur - 1, true); return true;
        case kVkDown: Select(std::min(n - 1, cur + 1), true); return true;
        case kVkHome: Select(0, true); return true;
        case kVkEnd: Select(n - 1, true); return true;
        case kVkPrior: Select(std::max(0, cur - page), true); return true;
        case kVkNext: Select(std::min(n - 1, std::max(0, cur) + page), true); return true;
        case 0x25: case 0x27:
            if (cur < 0 || !rows[cur]->header) return false;
            Expand(*rows[cur], vk == 0x27);
            return true;
        case kVkReturn:
            if (cur >= 0) Activate(cur);
            return cur >= 0;
        default: return false;
        }
    }

    bool TickMotion(float dt) override {
        bool moving = GlassOf::TickMotion(dt);
        const bool still = MotionScale() <= 0.0f;
        // 悬停胶囊：滑到指针所在行，离开淡出。
        const int hot = hovered_ ? RowAt(pointer_.y) : -1;
        const float h = RowH();
        if (hot >= 0) {
            const float cy = hot * h + h * 0.5f + 4.0f;
            if (ha_.x < 0.02f || still) hy_.Snap(cy);   // 从无到有：原地出现，不从远处滑来
            else moving = hy_.Step(cy, kHoverSlide, dt) || moving;
        }
        if (still) ha_.Snap(hot >= 0 ? 1.0f : 0.0f);
        else moving = ha_.Step(hot >= 0 ? 1.0f : 0.0f, {22.0f, 1.0f}, dt) || moving;

        if (!active_ || selected < 0) return moving;
        if (still) {
            Place(selected);
            return moving;
        }
        const float goal_y = selected * h + h * 0.5f + 4.0f;
        const float goal_h = h - kInsetY * 2.0f;
        bool m = my_.Step(goal_y, kit::kSlide, dt);
        m = mh_.Step(goal_h, kit::kSlide, dt) || m;
        const bool traveling = std::fabs(my_.x - goal_y) > h * 0.06f;
        if (was_traveling_ && !traveling) Flash({0.0f, 0.0f}, CapsuleRect(selected), true);   // 落位轻闪
        was_traveling_ = traveling;
        m = lp_.Step(traveling ? 1.0f : 0.0f, traveling ? kLift : kit::kPress, dt) || m;
        if (!m && flash_.x <= 0.004f) active_ = false;
        return m || moving || active_;
    }

    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { PaintRows(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { PaintRows(painter, theme, false); }

private:
    void ClearRowTip() {
        if (tip_row_ < 0) return;
        tip_row_ = -1;
        ToolTip(L"");
    }

    int RowAt(float local_y) const {
        const float h = RowH();
        const int i = static_cast<int>(std::floor((local_y - 4.0f) / h));
        return (i >= 0 && i < static_cast<int>(rows.size())) ? i : -1;
    }

    void Place(int index) {
        const float h = RowH();
        my_.Snap(index * h + h * 0.5f + 4.0f);
        mh_.Snap(h - kInsetY * 2.0f);
        lp_.Snap(0.0f);
    }

    // 选中胶囊色（静止与透镜同色，落位交接无跳变）。暗页须不透明：半透明透镜会透出下面未弯折的字（重影）。
    lg::Color SelColor(const lg::PageColors& page) const noexcept {
        if (tint.a > 0.0f) return tint;
        if (command_style) {
            const float amount = page.dark ? 0.33f : 0.08f;
            return {kit::Lerp(page.surface.r, page.ring.r, amount),
                    kit::Lerp(page.surface.g, page.ring.g, amount),
                    kit::Lerp(page.surface.b, page.ring.b, amount), 1.0f};
        }
        return page.dark ? lg::Color{0.235f, 0.235f, 0.243f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
    }

    float RightInset() const {
        return kInsetX + (owner_.ContentHeight() > owner_.AbsoluteBounds().h + 0.5f ? kBarRoom - kInsetX * 0.5f : 0.0f);
    }

    // 某行静止胶囊（绝对 DIP）。
    lg::Rect CapsuleRect(int index) const {
        const lg::Rect a = AbsoluteBounds();
        const float h = RowH();
        return {a.x + kInsetX, a.y + 4.0f + index * h + kInsetY, a.w - kInsetX - RightInset(), h - kInsetY * 2.0f};
    }

    // 当前选中胶囊（含行进拉长；绝对 DIP）。
    lg::Rect LensRect() const {
        const lg::Rect a = AbsoluteBounds();
        const float p = std::clamp(lp_.x, -0.12f, 1.15f);
        const float full = a.w - kInsetX - RightInset();
        const float hw = full * 0.5f * (1.0f - kTravelW * p);
        const float hh = mh_.x * 0.5f * (1.0f + kTravelH * p);
        const float cx = a.x + kInsetX + full * 0.5f;
        return {cx - hw, a.y + my_.x - hh, hw * 2.0f, hh * 2.0f};
    }

    // 一行的内容位置。
    struct Layout {
        RowText& runs;
        lg::Rect icon;
        lg::Point title, detail, trail;
        lg::Rect title_box;
        bool trim = false, trail_visible = false;
    };
    Layout LayoutRow(int index, ListRow& r) {
        Layout l{text[static_cast<size_t>(index) % text.size()]};
        const uint32_t generation = engine::FontGeneration();
        if (l.runs.view != index || l.runs.font_generation != generation) {
            l.runs.title.Set(r.item.title, kTitle, r.header ? 600 : 500);
            l.runs.detail.Set(r.item.detail, kSmall, 400);
            l.runs.trail.Set(r.item.trailing, kSmall, 500);
            l.runs.view = index;
            l.runs.font_generation = generation;
        }
        const lg::Rect c = CapsuleRect(index);
        // 停靠窄栏先收紧装饰间距，再按每行真实字宽决定尾注能否同排。
        const bool tight = r.grouped && c.w < 232.0f;
        const float pad = tight ? 7.0f : kPadX;
        float x = c.x + pad;
        const float cy = c.y + c.h * 0.5f;
        if (!r.header && r.grouped) x += tight ? 6.0f : 14.0f;
        if (r.item.draw_icon || r.item.icon != lg::Icon::None || !r.item.image.Empty()) {
            l.icon = {x, std::round(cy - kIcon * 0.5f), kIcon, kIcon};
            x += kIcon + (tight ? 6.0f : kIconGap);
        }
        const lg::Size ts = l.runs.title.Size();
        const float right = c.Right() - pad;
        const float gap = tight ? 6.0f : 12.0f;
        const float tw = std::ceil(l.runs.trail.Size().w);
        l.trail_visible = !l.runs.trail.Empty() && (!r.grouped || right - x >= std::ceil(ts.w) + gap + tw);
        if (r.item.detail.empty()) {
            l.title = {std::round(x), std::round(cy - ts.h * 0.5f)};
        } else {
            const lg::Size ds = l.runs.detail.Size();
            const float total = ts.h + 2.0f + ds.h;
            l.title = {std::round(x), std::round(cy - total * 0.5f)};
            l.detail = {std::round(x), std::round(cy - total * 0.5f + ts.h + 2.0f)};
        }
        l.trail = {std::round(right - (l.trail_visible ? tw : 0.0f)), std::round(cy - l.runs.trail.Size().h * 0.5f)};
        const float room = std::max(0.0f, l.trail.x - l.title.x - (l.trail_visible || !r.grouped ? gap : 0.0f));
        l.title_box = {l.title.x, l.title.y, std::min(ts.w, room), ts.h};
        l.trim = r.grouped && ts.w > room + 0.5f;
        return l;
    }

    // 窄到连标题都放不下时，用画笔原有的 DirectWrite 整字省略，保留原文供 UIA 和提示读取。
    static void PaintTitle(lg::Painter& painter, ListRow& r, const Layout& l, lg::Color ink,
                           lg::Color back, bool prepare) {
        if (l.trim) {
            const auto role = r.header ? TextRole::BodyStrong : TextRole::Body;
            if (prepare) painter.PrepareText(r.item.title, l.title_box, role, ink);
            else painter.DrawText(r.item.title, l.title_box, role, ink);
        } else if (prepare) l.runs.title.Prepare(painter, l.title, ink, back);
        else l.runs.title.Draw(painter, l.title, ink, back);
    }

    void PaintEmpty(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors p = Page(theme);
        const lg::Rect v = owner_.AbsoluteBounds();
        empty_title_run.Set(empty_title, type::kBody, type::kSemibold);
        empty_hint_run.Set(empty_hint, type::kCaption, type::kRegular);
        const float block = kBead + 14.0f + empty_title_run.Size().h + (empty_hint.empty() ? 0.0f : 4.0f + empty_hint_run.Size().h);
        if (v.h < block) {
            if (prepare) painter.PrepareText(empty_title, v, TextRole::BodyStrong, p.foreground, Align::Center);
            else painter.DrawText(empty_title, v, TextRole::BodyStrong, p.foreground, Align::Center);
            return;
        }
        const float top = std::round(v.y + (v.h - block) * 0.5f);
        const float cx = v.x + v.w * 0.5f;
        const lg::Rect bead{std::round(cx - kBead * 0.5f), top, kBead, kBead};
        const lg::Point tp{std::round(cx - empty_title_run.Size().w * 0.5f), bead.Bottom() + 14.0f};
        const lg::Point hp{std::round(cx - empty_hint_run.Size().w * 0.5f), tp.y + empty_title_run.Size().h + 4.0f};
        lg::Color hint = p.foreground;
        hint.a *= 0.55f;
        if (prepare) {
            empty_title_run.Prepare(painter, tp, p.foreground, p.stage);
            if (!empty_hint.empty()) empty_hint_run.Prepare(painter, hp, hint, p.stage);
            return;
        }
        if (empty_icon != lg::Icon::None) {
            GlassPaint g;
            g.shape = {bead, kBead * 0.5f};
            g.material = ResolveMaterial();
            if (p.dark) {
                // 宿主只采样页面底（近黑），卡片里的清透玻璃会成黑盘：暗页用 8% 白着色——一颗磨砂亮珠。
                g.material.tinted = true;
                g.material.color = {1.0f, 1.0f, 1.0f, 0.08f};
            }
            g.rest_height = kBead;
            g.dark = p.dark;
            g.surface = p.stage;
            if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(bead, kBead * 0.5f, p.border);
            DrawIcon(painter, empty_icon, {cx - 13.0f, bead.y + kBead * 0.5f - 13.0f, 26.0f, 26.0f}, GlassInk(theme));
        }
        empty_title_run.Draw(painter, tp, p.foreground, p.stage);
        if (!empty_hint.empty()) empty_hint_run.Draw(painter, hp, hint, p.stage);
    }

    void PaintRows(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        if (rows.empty()) {
            PaintEmpty(painter, theme, prepare);
            return;
        }
        const lg::PageColors p = Page(theme);
        const bool dark = p.dark;
        const lg::Rect a = AbsoluteBounds();
        const lg::Rect v = owner_.AbsoluteBounds();
        const float h = RowH();
        const int n = static_cast<int>(rows.size());
        // 可见行、上下各一行预绘和边缘半行。滚动一行只替换一个文字槽。
        text.resize(std::min(n, static_cast<int>(std::ceil(v.h / h)) + 3));
        const int first = std::clamp(static_cast<int>(std::floor((v.y - a.y - 4.0f) / h)) - 1, 0, n);
        const int last = std::clamp(static_cast<int>(std::ceil((v.Bottom() - a.y - 4.0f) / h)) + 1, 0, n);
        const lg::Color ink = p.foreground;
        lg::Color muted = p.foreground;
        muted.a *= dark ? 0.62f : 0.58f;
        lg::Color faint = p.foreground;
        faint.a *= dark ? 0.44f : 0.42f;
        const lg::Color back = p.stage;
        const bool accent = command_style && tint.a <= 0.0f;
        if (command_style) {
            muted.a = dark ? 0.82f : 0.78f;
            faint.a = dark ? 0.68f : 0.62f;
        }

        const bool lens = active_ && selected >= 0;
        const float pc = lens ? kit::Saturate(lp_.x) : 0.0f;
        if (prepare && lens) painter.PrepareRoundedClip(LensRect(), kRadius);

        if (!prepare) {
            // 悬停：很淡的玻璃胶囊（选中行上不画）。
            const float ha = kit::Saturate(ha_.x);
            if (ha > 0.01f) {
                const int hot = RowAt(hy_.x);
                if (hot != selected || lens) {
                    const lg::Rect hr{a.x + kInsetX, a.y + hy_.x - (h - kInsetY * 2.0f) * 0.5f, a.w - kInsetX - RightInset(), h - kInsetY * 2.0f};
                    const lg::Color hc = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.06f * ha} : lg::Color{0.0f, 0.0f, 0.0f, 0.045f * ha};
                    if (command_style) {
                        const lg::Color top{1, 1, 1, (dark ? 0.13f : 0.63f) * ha};
                        const auto edge = dark ? ink : p.muted_fg;
                        const lg::Color bottom{edge.r, edge.g, edge.b, (dark ? 0.055f : 0.08f) * ha};
                        painter.FillRoundedRectLinear(hr, kRadius, top, bottom);
                        painter.StrokeRoundedRect(hr, kRadius, {ink.r, ink.g, ink.b, p.border.a * ha}, 0.75f);
                    } else painter.FillRoundedRect(hr, kRadius, hc);
                }
            }
            // 选中（静止）：凸起的磨砂胶囊——细投影 + 实色高光 + 0.5px 边。
            if (selected >= 0 && !lens && selected >= first - 1 && selected <= last) {
                const lg::Rect sr = CapsuleRect(selected);
                const lg::Color fill = SelColor(p);
                DrawBoxShadow(painter, sr, kRadius, 2.0f, 8.0f, {0.0f, 0.0f, 0.0f, dark ? 0.35f : 0.10f});
                painter.FillRoundedRect(sr, kRadius, fill);
                if (accent) {
                    const lg::Color top{1, 1, 1, dark ? 0.07f : 0.55f};
                    const lg::Color base{p.ring.r, p.ring.g, p.ring.b, dark ? 0.17f : 0.09f};
                    painter.FillRoundedRectLinear(sr, kRadius, top, base);
                    painter.StrokeRoundedRect(sr, kRadius, {base.r, base.g, base.b, dark ? 0.52f : 0.33f}, 0.9f);
                    const float bar = std::min(16.0f, sr.h * 0.55f);
                    if (sr.w > 14 && bar > 0)
                        painter.FillRoundedRect({sr.x + 4, sr.y + (sr.h - bar) * 0.5f, 3, bar}, 1.5f, p.ring);
                } else {
                    painter.StrokeRoundedRect(sr, kRadius, dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.10f} : lg::Color{0.0f, 0.0f, 0.0f, 0.05f}, 0.5f);
                }
            }
        }

        // 行内容。
        const bool on_tint = tint.a > 0.0f;
        for (int i = first; i < last; ++i) {
            ListRow& r = *rows[static_cast<size_t>(i)];
            const Layout l = LayoutRow(i, r);
            const bool sel_tinted = on_tint && i == selected && !lens;
            const lg::Color ti = sel_tinted ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : ink;
            const lg::Color di = sel_tinted ? lg::Color{1.0f, 1.0f, 1.0f, 0.8f} : muted;
            const bool current = accent && i == selected && !lens;
            const lg::Color fi = sel_tinted ? lg::Color{1.0f, 1.0f, 1.0f, 0.7f} : (current ? ink : faint);
            if (prepare) {
                if (r.item.draw_icon) r.item.draw_icon(painter, theme, l.icon, true);
                PaintTitle(painter, r, l, ti, back, true);
                if (!l.runs.detail.Empty()) l.runs.detail.Prepare(painter, l.detail, di, back);
                if (l.trail_visible) l.runs.trail.Prepare(painter, l.trail, fi, back);
                continue;
            }
            // 只在组头与当前命令上托起尾注。窄栏沿用标题优先的测量结果。
            if (command_style && r.grouped && l.trail_visible && (r.header || current)) {
                const auto c = CapsuleRect(i);
                const float cy = c.y + c.h * 0.5f;
                const auto size = l.runs.trail.Size();
                if (r.header && l.trail.x - l.title_box.Right() > 32.0f)
                    painter.DrawLine({l.title_box.Right() + 10, cy}, {l.trail.x - 16, cy}, p.border_strong, 0.8f);
                if (c.h >= 22 && l.trail.x - l.title_box.Right() >= 10.0f) {
                    const lg::Rect tag{l.trail.x - 6, cy - 10, size.w + 12, 20};
                    painter.FillRoundedRect(tag, 7, current ? lg::Color{p.ring.r, p.ring.g, p.ring.b, dark ? 0.24f : 0.13f} : p.border);
                }
            }
            if (r.item.draw_icon) r.item.draw_icon(painter, theme, l.icon, false);
            else if (!r.item.image.Empty()) r.item.image.Draw(painter, l.icon);
            else if (r.item.icon != lg::Icon::None) DrawIcon(painter, r.item.icon, l.icon, sel_tinted ? ti : (current ? ink : muted));
            painter.PushClip({l.title.x, a.y, std::max(0.0f, l.title_box.w), a.h});
            PaintTitle(painter, r, l, ti, back, false);
            painter.PopClip();
            if (!l.runs.detail.Empty()) {
                painter.PushClip({l.detail.x, a.y, std::max(0.0f, l.trail.x - 12.0f - l.detail.x), a.h});
                l.runs.detail.Draw(painter, l.detail, di, back);
                painter.PopClip();
            }
            if (l.trail_visible) l.runs.trail.Draw(painter, l.trail, fi, back);
        }
        if (prepare) return;

        if (lens) {
            // 行进中的透镜：与 Tabs 同一组光学（strength = pc），弯折下面经过的行。
            const lg::Rect lr = LensRect();
            GlassOverlay layers[kMaxGlassOverlays];
            int k = 0;
            for (int i = std::max(first, RowAt(lr.y - a.y) - 1); i < last && k + 4 <= kMaxGlassOverlays; ++i) {
                ListRow& r = *rows[static_cast<size_t>(i)];
                const Layout l = LayoutRow(i, r);
                if (l.title_box.y > lr.Bottom() + h) break;
                const lg::Size ts = l.runs.title.Size();
                GlassOverlay t{OverlayKind::Text, {l.title.x, l.title.y, ts.w, ts.h}, 0.0f, ink};
                t.text = r.item.title;
                t.font_size = kTitle;
                t.font_weight = r.header ? 600 : 500;
                t.clip = {l.title_box.x, l.title_box.y - 2.0f, l.title_box.w, l.title_box.h + 4.0f};
                layers[k++] = t;
                if (!r.item.image.Empty()) {
                    GlassOverlay ic{OverlayKind::Bitmap, l.icon, 0.0f, muted};
                    ic.bitmap = r.item.image.BitmapFor(painter, l.icon.w);
                    ic.progress = 1.0f;
                    if (ic.bitmap) layers[k++] = ic;
                } else if (r.item.icon != lg::Icon::None) {
                    GlassOverlay ic{OverlayKind::Icon, l.icon, 0.0f, muted};
                    ic.icon = r.item.icon;
                    layers[k++] = ic;
                }
                if (!l.runs.detail.Empty() && k < kMaxGlassOverlays) {
                    const lg::Size ds = l.runs.detail.Size();
                    GlassOverlay d{OverlayKind::Text, {l.detail.x, l.detail.y, ds.w, ds.h}, 0.0f, muted};
                    d.text = r.item.detail;
                    d.font_size = kSmall;
                    d.font_weight = 400;
                    d.clip = {l.detail.x, l.detail.y - 2.0f, std::max(0.0f, l.trail.x - 12.0f - l.detail.x), ds.h + 4.0f};
                    layers[k++] = d;
                }
                if (l.trail_visible && k < kMaxGlassOverlays) {
                    const lg::Size rs = l.runs.trail.Size();
                    GlassOverlay t2{OverlayKind::Text, {l.trail.x, l.trail.y, rs.w, rs.h}, 0.0f, faint};
                    t2.text = r.item.trailing;
                    t2.font_size = kSmall;
                    t2.font_weight = 500;
                    layers[k++] = t2;
                }
            }
            const float frost = 1.0f - pc;
            const float bevel = kit::Lerp(kOptionUnits * 0.42f, 62.0f * kOptics, pc);
            kit::Lens L;
            L.unit = (h - kInsetY * 2.0f) / kOptionUnits;
            L.hx = lr.w * 0.5f / std::max(L.unit, 1e-3f);
            L.hy = lr.h * 0.5f / std::max(L.unit, 1e-3f);
            L.radius = kRadius / std::max(L.unit, 1e-3f);
            L.bevel = std::min(bevel, kRadius / std::max(L.unit, 1e-3f) * 1.2f);
            L.band = bevel * 0.35f;
            L.refract = kit::Lerp(6.0f, 37.0f, pc) * kOptics * kit::Lerp(0.06f, 1.0f, pc);
            L.mag = 0.12f * pc;
            L.disp = 0.12f * pc;
            L.blur_center = kit::Lerp(0.35f, 4.0f, frost);
            L.blur_edge = kit::Lerp(2.2f, 4.0f, frost);
            L.frost = frost;
            // 行高只有 40–56 DIP：投影比 Tabs 收一半，免得透镜下拖一片紫灰。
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
            const lg::Color hl = SelColor(p);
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
            // 磨砂时（刚起步 / 将落位）透镜里看不清字：把选中行的字平直地叠回去，随张开淡出（Tabs front 层）。
            const float front = 1.0f - pc;
            if (front > 0.004f) {
                painter.PushRoundedClip(lr, kRadius);
                for (int i = std::max(first, RowAt(lr.y - a.y)); i < last && i <= RowAt(lr.Bottom() - a.y); ++i) {
                    if (i < 0) continue;
                    ListRow& r = *rows[static_cast<size_t>(i)];
                    const Layout l = LayoutRow(i, r);
                    const lg::Color fc{ink.r, ink.g, ink.b, ink.a * front};
                    if (r.item.draw_icon) r.item.draw_icon(painter, theme, l.icon, false);
                    else if (!r.item.image.Empty()) r.item.image.Draw(painter, l.icon);
                    else if (r.item.icon != lg::Icon::None) DrawIcon(painter, r.item.icon, l.icon, {muted.r, muted.g, muted.b, muted.a * front});
                    PaintTitle(painter, r, l, fc, back, false);
                    if (!l.runs.detail.Empty()) l.runs.detail.Draw(painter, l.detail, {muted.r, muted.g, muted.b, muted.a * front}, back);
                    if (l.trail_visible) l.runs.trail.Draw(painter, l.trail, {faint.r, faint.g, faint.b, faint.a * front}, back);
                }
                painter.PopRoundedClip();
            }
        }
        if (owner_.FocusVisible() && selected >= 0) DrawFocusRing(painter, CapsuleRect(selected), kRadius);
    }

    List& owner_;
    bool active_ = false;
    bool was_traveling_ = false;
    int pending_reveal_ = -1;
    int tip_row_ = -1;
    kit::Spring my_{}, mh_{}, lp_{};
    kit::Spring hy_{}, ha_{};   // 悬停胶囊：纵向位置、不透明度
};

}  // namespace detail

List::List() {
    // 虚拟列表只有一个贯穿全部行的子控件。锚定它会在排版结束时抵消 Reveal 的滚动。
    AnchorEnabled(false);
    body_ = &static_cast<lg::ScrollViewer&>(*this).Add<detail::ListBody>(*this);
}

List::~List() = default;

bool List::Focusable() const noexcept { return !body_->rows.empty(); }

bool List::OnKey(uint32_t vk) { return body_->Key(vk) || lg::Scroll::OnKey(vk); }

lg::AutomationControlType List::AutomationType() const noexcept { return lg::AutomationControlType::List; }

std::wstring List::AutomationName() const {
    const int i = body_->selected;
    return i >= 0 ? body_->rows[static_cast<size_t>(i)]->item.title : lg::Scroll::AutomationName();
}

int List::AutomationSelectedIndex() const noexcept { return body_->selected; }

int List::AutomationItemCount() const noexcept { return static_cast<int>(body_->rows.size()); }

bool List::AutomationSelectIndex(int index) {
    body_->Select(index, false);
    return true;
}

std::wstring List::AutomationItemName(int index) const {
    return index >= 0 && index < static_cast<int>(body_->rows.size()) ? body_->rows[static_cast<size_t>(index)]->item.title
                                                                       : std::wstring{};
}

List& List::Items(std::vector<ListItem> items) {
    const int old = SelectedDataIndex();
    Clear();
    body_->entries.reserve(items.size());
    body_->positions.reserve(items.size());
    body_->rows.reserve(items.size());
    for (auto& it : items) body_->Append(std::move(it));
    body_->selected = old;
    body_->Changed();
    return *this;
}

List& List::Groups(std::vector<ListGroup> groups) {
    Clear();
    size_t count = 0;
    for (const auto& group : groups) count += group.items.size();
    body_->entries.reserve(count + groups.size());
    body_->rows.reserve(count + groups.size());
    body_->positions.reserve(count);
    for (auto& group : groups) {
        const auto icon = group.expanded ? Icon::ChevronDown : Icon::ChevronRight;
        body_->Append({icon, group.title, {}, std::to_wstring(group.items.size())}, &group, true);
        for (auto& item : group.items) body_->Append(std::move(item), &group);
    }
    body_->Changed();
    return *this;
}

List& List::ExpandGroup(std::wstring_view id, bool expanded) {
    for (const auto& r : body_->entries) {
        if (r->header && r->group == id) { body_->Expand(*r, expanded); break; }
    }
    return *this;
}

bool List::GroupExpanded(std::wstring_view id) const {
    for (const auto& r : body_->entries) if (r->header && r->group == id) return r->expanded;
    return false;
}

int List::DataIndex(int view) const noexcept {
    return view >= 0 && view < static_cast<int>(Count()) ? body_->rows[view]->data : -1;
}

int List::ViewIndex(int data) const noexcept {
    return data >= 0 && static_cast<size_t>(data) < body_->positions.size() ? body_->positions[data] : -1;
}

List& List::ActivateOnClick(bool enabled) { body_->on_click = enabled; return *this; }

List& List::OnGroupExpanded(std::function<void(std::wstring_view, bool)> fn) {
    body_->on_expand = std::move(fn);
    return *this;
}

List& List::Add(ListItem item) {
    body_->Append(std::move(item));
    body_->Changed();
    return *this;
}

List& List::Add(lg::Icon icon, std::wstring_view title, std::wstring_view detail, std::wstring_view trailing) {
    return Add(ListItem{icon, std::wstring(title), std::wstring(detail), std::wstring(trailing)});
}

List& List::Clear() {
    body_->rows.clear();
    body_->entries.clear();
    body_->positions.clear();
    body_->text.clear();
    body_->text.resize(1);
    body_->two_lines = false;
    body_->selected = body_->down = body_->pending_reveal_ = -1;
    body_->Changed();
    return *this;
}

size_t List::Count() const noexcept { return body_->rows.size(); }

const ListItem& List::Item(size_t index) const { return body_->rows.at(index)->item; }

List& List::Select(int index) {
    body_->Select(index, true);
    return *this;
}

int List::Selected() const noexcept { return body_->selected; }

List& List::RowHeight(float height) {
    body_->row_h = std::max(0.0f, height);
    body_->Changed();
    return *this;
}

List& List::Empty(lg::Icon icon, std::wstring_view title, std::wstring_view hint) {
    body_->empty_icon = icon;
    body_->empty_title = std::wstring(title);
    body_->empty_hint = std::wstring(hint);
    body_->Changed();
    return *this;
}

List& List::SelectionTint(lg::Color color) {
    body_->tint = color;
    body_->Repaint();
    return *this;
}

List& List::CommandStyle(bool enabled) {
    if (body_->command_style != enabled) {
        body_->command_style = enabled;
        body_->Repaint();
    }
    return *this;
}

List& List::OnSelect(std::function<void(int)> fn) {
    body_->on_select = std::move(fn);
    return *this;
}

List& List::OnActivate(std::function<void(int)> fn) {
    body_->on_activate = std::move(fn);
    return *this;
}

}  // namespace lg
