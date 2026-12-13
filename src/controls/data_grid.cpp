// data_grid.cpp —— 单一滚动视口；表头与表体共享列边界。只为可见格保留文字排版。
#include "lg/DataGrid.h"
#include "lg/Draw.h"
#include "lg/Scroll.h"
#include "lg/Select.h"
#include "lg/TextBox.h"
#include "lg/Type.h"
#include "cap_glass.h"
#include "pane_glass.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>
#include <optional>
#include <span>

namespace lg {
namespace {
constexpr float kHead = 40.0f, kPad = 6.0f, kBar = 14.0f, kMinWidth = 40.0f;

std::optional<double> Decimal(std::wstring_view s) {
    if (!s.empty() && s.front() == L'+') {
        s.remove_prefix(1);
        if (!s.empty() && s.front() == L'-') return {};
    }
    if (s.empty()) return {};
    std::string bytes;
    bytes.reserve(s.size());
    for (wchar_t ch : s) {
        if (ch > 127) return {};
        bytes.push_back(static_cast<char>(ch));
    }
    double n{};
    const auto end = bytes.data() + bytes.size();
    const auto res = std::from_chars(bytes.data(), end, n);
    if (res.ec != std::errc{} || res.ptr != end || !std::isfinite(n)) return {};
    return n;
}

lg::Color Alpha(lg::Color c, float a) {
    c.a *= a;
    return c;
}

lg::Color Mix(lg::Color a, lg::Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

// 悬停底板在行间滑行；进度条数值变化时补间。都只在运动中 Animate。
constexpr kit::SpringParam kGlide{24.0f, 0.82f};
constexpr kit::SpringParam kFill = kit::FromDuration(0.55f, 0.1f);

// 外层布局可在测量后收缩或拉伸表格。内容宽按最终视口和固定列宽计算，避免右侧多出一段空滚动区。
class GridViewport : public lg::Scroll {
    void Arrange(const lg::Rect& a) override {
        content_w_ = std::max(a.w, ChildDesired(0).w);
        if (content_w_ <= a.w) {
            scroll_x_ = target_x_ = 0;
            spring_x_.Snap(0);
        }
        lg::Scroll::Arrange(a);
    }
};

// 不重复实现文本选区、撤销或组合输入；这里只补表格的取消键。
class GridEditor : public lg::TextBox {
public:
    explicit GridEditor(DataGrid& grid) : grid_(grid) {}
    bool HandlesEscape() const noexcept override { return true; }
    bool OnKey(uint32_t vk) override {
        if (vk != 0x1B || Composing()) return TextBox::OnKey(vk);
        grid_.CancelEdit();
        return true;
    }
private:
    DataGrid& grid_;
};

// 弹层关闭时要继续收到动画直到从 GlassHost 脱离，不能直接 Visible(false)。
class GridChoice : public lg::Select {
public:
    explicit GridChoice(DataGrid& grid) : grid_(grid) {
        look_.pad_l = look_.pad_r = 8.0f;
        Quick(true);
    }
    void Open(float height) {
        look_.height = height;
        OpenNow(true);
        Focus();
    }
    bool Focusable() const noexcept override { return IsOpen(); }
    bool HitTransparent() const noexcept override { return !IsOpen(); }
    void Prepare(lg::Painter& p, const lg::Theme& t) override {
        if (InTop()) lg::Select::Prepare(p, t);
    }
    void Draw(lg::Painter& p, const lg::Theme& t) override {
        if (InTop()) lg::Select::Draw(p, t);
    }
    bool TickMotion(float dt) override {
        const bool moving = lg::Select::TickMotion(dt);
        if (!IsOpen() && HasFocus()) grid_.Focus();
        return moving;
    }
    bool OnKey(uint32_t vk) override {
        lg::WeakRef<GridChoice> alive(this);
        const bool handled = lg::Select::OnKey(vk);
        if (alive && handled && !IsOpen() && HasFocus()) grid_.Focus();
        return handled;
    }
private:
    DataGrid& grid_;
};
}  // namespace

namespace detail {
class GridBody : public lg::PanelOf<GridBody> {
public:
    GridBody(DataGrid& grid, lg::Scroll& view) : owner(grid), scroll(view) {
        editor = &Add<GridEditor>(grid);
        editor->Visible(false).Chrome(false).ContentPadding(6.0f);
        editor->OnSubmit([this] { owner.CommitEdit(); });
        editor->OnFocused([this](bool focused) {
            if (!focused && editor->Visible() && !owner.CommitEdit()) owner.CancelEdit();
        });
        editor->OnTextChanged([this](std::wstring_view) { invalid = false; Invalidate(); });
        choice = &Add<GridChoice>(grid);
        choice->OnValueChange([this](const std::wstring& value) {
            const int r = selected, c = column;
            owner.Focus();
            owner.Edit(r, c, value);
        });
        choice->OnFocused([this](bool focused) { if (!focused && choice->IsOpen()) choice->Close(); });
    }

    DataGrid& owner;
    lg::Scroll& scroll;
    GridEditor* editor;
    GridChoice* choice;
    int choiceColumn = -1;
    std::vector<GridColumn> cols;
    std::vector<GridRow> rows;
    std::vector<int> order, position, ticks, eligible;
    std::function<bool(int, int)> editable;
    std::vector<bool> marked;
    std::vector<float> edges;
    std::vector<TextRun> labels, runs;
    DataGrid::CellEvent select, activate, click;
    std::function<std::wstring(int, int)> tip;
    std::function<bool(float)> wheel;
    int tipRow = -1, tipCol = -1;

    void ResetTip() {
        if (tipRow >= 0) ToolTip(L"");
        tipRow = tipCol = -1;
    }
    lg::Rect ToolTipAnchor() const override {
        if (!Valid(tipRow, tipCol) || edges.size() != cols.size() + 1) return AbsoluteBounds();
        const auto a = AbsoluteBounds();
        return Box(tipRow, tipCol).Offset(a.x, a.y).Intersect(scroll.AbsoluteBounds());
    }
    bool OnWheel(float delta) override {
        auto fn = wheel;
        return fn && fn(delta);
    }
    DataGrid::EditEvent edit;
    DataGrid::PaintEvent custom;
    int selected = -1, column = -1, sort = -1;
    int head_down = -1, resize = -1, down = -1, down_col = -1;
    float height = 42.0f, drag_origin = 0.0f, drag_width = 0.0f;
    bool ascending = true, pending = false, invalid = false;
    bool cellSelection = false;
    kit::Spring lens, heat, glide, headHeat;
    int hot = -1, hotCol = -1, headCol = -1;
    bool headHot = false;
    uint64_t revision = 0;
    // 正在补间的进度格（原始行列号）；静止后移除，平时为空。
    struct Fill { int row, col; kit::Spring s; };
    std::vector<Fill> fills;

    void Wake() {
        Animate();
        owner.Invalidate();
    }
    float Progress(int r, int c) const {
        return static_cast<float>(std::clamp(Decimal(owner.Cell(r, c)).value_or(0), 0.0, 100.0));
    }
    float ShownProgress(int r, int c) const {
        for (const auto& f : fills) if (f.row == r && f.col == c) return std::clamp(f.s.x, 0.0f, 100.0f);
        return Progress(r, c);
    }

    bool Valid(int r, int c) const {
        return r >= 0 && r < owner.Count() && c >= 0 && c < owner.ColumnCount();
    }
    void LayoutColumns(float viewport) {
        float width = kPad + kBar, weight = 0;
        for (const auto& col : cols) {
            if (!col.visible) continue;
            width += col.width;
            weight += col.grow;
        }
        const float extra = weight > 0 ? std::max(0.0f, viewport - width) / weight : 0;
        edges.resize(cols.size() + 1);
        edges[0] = kPad;
        for (size_t i = 0; i < cols.size(); ++i)
            edges[i + 1] = edges[i] + (cols[i].visible ? cols[i].width + extra * cols[i].grow : 0);
    }
    // 列边界包含隐藏列的重复值。只为穿过视口的列分配文字布局。
    std::pair<int, int> VisibleColumns(float left, float width) const {
        const auto first = std::upper_bound(edges.begin(), edges.end(), left);
        const auto last = std::lower_bound(edges.begin(), edges.end(), left + width);
        return {std::max(0, static_cast<int>(first - edges.begin()) - 1),
                std::min(owner.ColumnCount(), static_cast<int>(last - edges.begin()))};
    }
    void Apply(std::span<GridCellUpdate> updates);
    int Col(float x) const {
        if (edges.size() != cols.size() + 1 || x < edges.front() || x >= edges.back()) return -1;
        return static_cast<int>(std::upper_bound(edges.begin(), edges.end(), x) - edges.begin()) - 1;
    }
    int Grip(float x) const {
        for (size_t i = 1; i < edges.size(); ++i)
            if (cols[i - 1].visible && std::abs(edges[i] - x) <= 4.0f) return static_cast<int>(i) - 1;
        return -1;
    }
    int Row(float y) const { return owner.DataIndex(static_cast<int>(std::floor(y / height))); }
    lg::Rect Box(int r, int c) const {
        return {edges[c], owner.ViewIndex(r) * height, edges[c + 1] - edges[c], height};
    }
    void Reorder() {
        order.resize(rows.size());
        std::iota(order.begin(), order.end(), 0);
        if (sort >= 0) {
            const auto kind = cols[sort].kind;
            if (kind == GridKind::Number || kind == GridKind::Progress) {
                std::vector<std::optional<double>> keys;
                keys.reserve(rows.size());
                for (int r : order) keys.push_back(Decimal(owner.Cell(r, sort)));
                std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
                    if (!keys[a] || !keys[b]) return keys[a] && !keys[b];
                    return ascending ? *keys[a] < *keys[b] : *keys[a] > *keys[b];
                });
            } else {
                std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
                    const auto& x = owner.Cell(a, sort);
                    const auto& y = owner.Cell(b, sort);
                    return ascending ? x < y : x > y;
                });
            }
        }
        position.resize(rows.size());
        for (int i = 0; i < owner.Count(); ++i) position[order[i]] = i;
        lens.Snap(static_cast<float>(owner.ViewIndex(selected)));
        down = hot = -1;
        ResetTip();
        owner.Invalidate();
    }
    int NextColumn(int c, int step) const {
        for (; c >= 0 && c < owner.ColumnCount(); c += step) if (cols[c].visible) return c;
        return -1;
    }
    void Recount() {
        ticks.assign(cols.size(), 0);
        eligible.assign(cols.size(), 0);
        for (int c = 0; c < owner.ColumnCount(); ++c) {
            if (cols[c].kind != GridKind::Check) continue;
            for (int r = 0; r < owner.Count(); ++r) {
                if (cols[c].editable && !owner.CanEdit(r, c)) continue;
                ++eligible[c];
                ticks[c] += owner.Cell(r, c) == L"1";
            }
        }
    }
    void Reset() {
        ++revision;
        selected = column = head_down = resize = -1;
        fills.clear();
        Reorder();
        Recount();
        scroll.ScrollToY(0, false);
        RelayoutParent();
    }
    void Reveal() {
        const auto v = scroll.AbsoluteBounds();
        if (!Valid(selected, column)) return;
        if (v.IsEmpty() || edges.size() != cols.size() + 1) {
            pending = true;
            return;
        }
        pending = false;
        const auto cell = Box(selected, column);
        if (cell.y < scroll.OffsetY()) scroll.ScrollToY(cell.y, false);
        else if (cell.Bottom() > scroll.OffsetY() + v.h - kBar)
            scroll.ScrollToY(cell.Bottom() - v.h + kBar, false);
        if (cell.x < scroll.OffsetX() + kPad) scroll.ScrollToX(cell.x - kPad, false);
        else if (cell.Right() > scroll.OffsetX() + v.w - kBar)
            scroll.ScrollToX(std::min(cell.x - kPad, cell.Right() - v.w + kBar), false);
    }
    void MoveLens(int previous) {
        const int target = owner.ViewIndex(selected);
        if (previous < 0 || target < 0 || !HostOf() || MotionScale() <= 0 ||
            std::abs(lens.x - target) * height > scroll.AbsoluteBounds().h) lens.Snap(static_cast<float>(target));
        else if (previous != selected) Animate();
        owner.Invalidate();
    }
    void PlaceEditor() {
        if (!Valid(selected, column) || edges.size() != cols.size() + 1) return;
        const auto bounds = Box(selected, column).Inset(3, 4);
        if (editor->Visible()) {
            SetChildBounds(*editor, bounds);
            ArrangeChildAt(0);
        }
        if (cols[column].kind == GridKind::Choice) {
            SetChildBounds(*choice, bounds);
            ArrangeChildAt(1);
        }
    }
    void Action(int row, int col) {
        if (!Valid(row, col)) return;
        const auto& spec = cols[col];
        if (spec.kind == GridKind::Check && owner.CanEdit(row, col))
            owner.Edit(row, col, owner.Cell(row, col) == L"1" ? L"0" : L"1");
        else if (owner.CanEdit(row, col) && (spec.kind == GridKind::Text || spec.kind == GridKind::Number ||
                                   spec.kind == GridKind::Choice)) owner.BeginEdit(row, col);
        else if (auto notify = activate) notify(row, col);
    }
    void Header(lg::Painter& p, const lg::Theme& t, bool prepare);

protected:
    lg::Size Measure(lg::Size, const lg::Theme& t) override {
        if (editor->Visible()) MeasureChildAt(0, {edges.back(), height}, t);
        return {owner.ContentSize().w, height * owner.Count() + kBar};
    }
    void Arrange(const lg::Rect& a) override {
        if (a.x != AbsoluteBounds().x) owner.Invalidate();  // 横向滚动要一起重绘视口外的表头
        lg::Control::Arrange(a);
        PlaceEditor();
    }
    void OnMouseDown(lg::Point local, uint32_t buttons) override {
        down = -1;
        if (!(buttons & rt::kMouseLeft)) return;
        owner.Focus();
        const int r = Row(local.y), c = Col(local.x);
        if (!Valid(r, c)) return;
        down = r;
        down_col = c;
        // 按下到抬起之间不要移动半露出的行，否则按钮和勾选会错过释放事件。
        owner.SetCurrent(r, c, false);
        owner.Invalidate();   // 按钮格的按下态
    }
    void OnMouseUp(lg::Point local, uint32_t) override {
        const int r = down, c = down_col;
        down = -1;
        owner.Invalidate();
        if (!Valid(r, c) || r != Row(local.y) || c != Col(local.x) || !scroll.AbsoluteBounds().Contains(
            local.x + AbsoluteBounds().x, local.y + AbsoluteBounds().y)) return;
        const auto kind = cols[c].kind;
        if (kind == GridKind::Button || kind == GridKind::Check || kind == GridKind::Choice) Action(r, c);
        else if (auto fn = click) fn(r, c);
    }
    void OnMouseDoubleClick(lg::Point local) override {
        const int r = Row(local.y), c = Col(local.x);
        if (down != r || down_col != c || !Valid(r, c)) return;
        down = -1;
        const auto kind = cols[c].kind;
        if (kind != GridKind::Check && kind != GridKind::Button && kind != GridKind::Choice) Action(r, c);
    }
    void OnMouseMove(lg::Point local, uint32_t) override {
        const int now = Row(local.y);
        if (tip) {
            const int c = Col(local.x);
            if (now != tipRow || c != tipCol) {
                if (Valid(now, c)) {
                    tipRow = now;
                    tipCol = c;
                    ToolTip(tip(now, c));
                } else ResetTip();
            }
        }
        if (headHot) {   // 指针从表头进入表体时，DataGrid 不一定收到离开
            headHot = false;
            headCol = -1;
            Animate();
            owner.Invalidate();
        }
        const int col = Col(local.x);
        if (now == hot) {
            if (col != hotCol) {
                hotCol = col;
                owner.Invalidate();
            }
            return;
        }
        // 从表外进入时直接落在该行，行间移动时底板滑过去。
        if (now >= 0 && (hot < 0 || heat.x < 0.05f)) glide.Snap(static_cast<float>(owner.ViewIndex(now)));
        hot = now;
        hotCol = col;
        Animate();
        Invalidate();
    }
    void OnMouseLeave() override {
        lg::Control::OnMouseLeave();
        ResetTip();
        hot = hotCol = -1;
        Animate();
        owner.Invalidate();
    }
    lg::CursorShape CursorAt(lg::Point local) const override {
        const int c = Col(local.x);
        if (!Valid(Row(local.y), c)) return lg::CursorShape::Arrow;
        const auto& spec = cols[c];
        if (click || spec.kind == GridKind::Button || (owner.CanEdit(Row(local.y), c) &&
            (spec.kind == GridKind::Check || spec.kind == GridKind::Choice))) return lg::CursorShape::Hand;
        return lg::CursorShape::Arrow;
    }
    bool OnAnimate(float dt) override {
        const float target = static_cast<float>(owner.ViewIndex(selected));
        const float hover = hot < 0 ? 0.0f : 1.0f;
        const float head = headHot || resize >= 0 ? 1.0f : 0.0f;
        bool moving = lg::Control::OnAnimate(dt);
        if (MotionScale() <= 0) {
            lens.Snap(target);
            heat.Snap(hover);
            headHeat.Snap(head);
            if (hot >= 0) glide.Snap(static_cast<float>(owner.ViewIndex(hot)));
            fills.clear();
        } else {
            moving = lens.Step(target, kit::kSlide, dt) || moving;
            moving = heat.Step(hover, kit::kPress, dt) || moving;
            moving = headHeat.Step(head, kit::kPress, dt) || moving;
            if (hot >= 0) moving = glide.Step(static_cast<float>(owner.ViewIndex(hot)), kGlide, dt) || moving;
            for (auto it = fills.begin(); it != fills.end();) {
                if (!Valid(it->row, it->col) || !it->s.Step(Progress(it->row, it->col), kFill, dt)) it = fills.erase(it);
                else {
                    moving = true;
                    ++it;
                }
            }
        }
        owner.Invalidate();
        return moving;
    }
    void Prepare(lg::Painter& p, const lg::Theme& t) override { Paint(p, t, true); }
    void Draw(lg::Painter& p, const lg::Theme& t) override { Paint(p, t, false); }
    void Paint(lg::Painter& p, const lg::Theme& t, bool prepare);
};

namespace {
void CheckMark(lg::Painter& p, lg::Rect r, GridCheck state, const PageColors& page, bool enabled) {
    const lg::Rect box{std::round(r.x + r.w * 0.5f - 8), std::round(r.y + r.h * 0.5f - 8), 16, 16};
    const auto ink = enabled ? page.foreground : page.muted_fg;
    if (state == GridCheck::Off) p.StrokeRoundedRect(box, 5, Alpha(ink, 0.38f), 1.25f);
    else {
        const lg::Color white{1, 1, 1, 1};
        const auto tint = enabled ? page.ring : page.muted_fg;
        p.FillRoundedRect(box, 5, tint);
        p.FillRoundedRectLinear(box, 5, Alpha(white, 0.16f), Alpha(white, 0.0f));
        p.StrokeRoundedRect(box.Inset(0.5f, 0.5f), 4.5f, Alpha(white, 0.36f), 0.8f);
        if (state == GridCheck::Mixed) p.FillRoundedRect(box.Inset(3.5f, 7), 1, white);
        else DrawIcon(p, lg::Icon::Check, box.Inset(1, 1), white, 2.6f);
    }
}

void TextCell(lg::Painter& p, TextRun& run, lg::Rect box, lg::Align align, lg::Color ink,
              lg::Color back, bool prepare) {
    if (run.Empty() || box.IsEmpty()) return;
    auto origin = run.CenterIn(box);
    if (align == lg::Align::Leading || run.Size().w > box.w) origin.x = box.x;
    else if (align == lg::Align::Trailing) origin.x = box.Right() - run.Size().w;
    origin.x = std::round(origin.x);
    if (prepare) run.Prepare(p, origin, ink, back);
    else {
        p.PushClip(box);
        run.Draw(p, origin, ink, back);
        p.PopClip();
    }
}
}  // namespace

void GridBody::Header(lg::Painter& p, const lg::Theme& t, bool prepare) {
    const auto page = PageOf(owner, t);
    const auto a = owner.AbsoluteBounds();
    if (a.w < 12 || a.h < 8 || edges.size() != cols.size() + 1) return;
    const lg::Rect bar{a.x, a.y, a.w, std::min(a.h, kHead)};
    if (!prepare) {
        DrawBoxShadow(p, a, 18.0f, 10.0f, 28.0f, {0, 0, 0, page.dark ? 0.18f : 0.09f});
        pane::Paint(p, owner, a.Inset(0.5f, 0.5f), 18, 1, page.dark, page.stage, HostMaterial(owner));
        p.StrokeRoundedRect(a.Inset(0.5f, 0.5f), 18, page.border_strong, 1);
        // 表头不再是一条灰胶囊：玻璃顶部一层很淡的磨砂渐变，底边一根发丝线把表头和表体分开。
        p.PushClip(bar);
        p.FillRoundedRectLinear({a.x + 1, a.y + 1, a.w - 2, bar.h + 16}, 17,
            Alpha(page.foreground, page.dark ? 0.06f : 0.04f), Alpha(page.foreground, 0.0f));
        p.PopClip();
        p.FillRoundedRect({a.x + kPad + 6, bar.Bottom() - 1, std::max(0.0f, a.w - 2 * kPad - 12), 1}, 0.5f,
            Alpha(page.foreground, page.dark ? 0.12f : 0.085f));
        p.PushClip(bar.Inset(4, 0));
    }
    const auto [begin, end] = VisibleColumns(scroll.OffsetX(), bar.w);
    const int lastCol = NextColumn(owner.ColumnCount() - 1, -1);
    const float divider = kit::Saturate(headHeat.x);
    labels.resize(end - begin);
    for (int i = begin; i < end; ++i) {
        const auto& col = cols[i];
        lg::Rect r{bar.x + edges[i] - scroll.OffsetX(), bar.y, edges[i + 1] - edges[i], bar.h};
        if (r.Intersect(bar).IsEmpty()) continue;
        // 列分隔只在指向表头 / 拖宽时浮现，静止的表头保持干净；正在拖的那根用强调色。
        if (!prepare && i != lastCol && col.visible) {
            const bool dragging = resize == i;
            const float k = dragging ? 1.0f : divider;
            if (k > 0.01f) p.FillRoundedRect({r.Right() - 0.75f, r.y + 12, 1.5f, 16}, 0.75f,
                dragging ? page.ring : Alpha(page.border_strong, k));
        }
        if (col.kind == GridKind::Check) {
            if (!prepare) CheckMark(p, r, owner.CheckState(i), page, col.editable && eligible[i] > 0);
            continue;
        }
        auto box = r.Inset(9, 0);
        if (i == sort) {
            if (!prepare) DrawIcon(p, ascending ? lg::Icon::ArrowUp02 : lg::Icon::ArrowDown02,
                {box.Right() - 13, r.y + (r.h - 13) / 2, 13, 13}, page.ring);
            box.w -= 16;
        }
        auto& label = labels[i - begin];
        label.Set(col.title, type::kCaption, 600);
        const bool lit = i == sort || (i == headCol && col.sortable && resize < 0);
        TextCell(p, label, box, col.align, lit ? page.foreground : page.muted_fg, page.stage, prepare);
    }
    if (!prepare) p.PopClip();
}

void GridBody::Paint(lg::Painter& p, const lg::Theme& t, bool prepare) {
    const auto page = PageOf(owner, t);
    const auto a = AbsoluteBounds(), view = scroll.AbsoluteBounds();
    if (view.IsEmpty() || edges.size() != cols.size() + 1 || cols.empty()) return;
    const int first = std::clamp(static_cast<int>(std::floor((view.y - a.y) / height)), 0, owner.Count());
    const int last = std::clamp(static_cast<int>(std::ceil((view.Bottom() - a.y) / height)), first, owner.Count());
    // 每一行复用一个循环槽，滚动一行只会替换进入视口的那一行。
    const int slots = static_cast<int>(std::ceil(view.h / height)) + 1;
    const auto [begin, end] = VisibleColumns(view.x - a.x, view.w);
    const size_t stride = end - begin;
    runs.resize(static_cast<size_t>(slots) * stride);
    const auto band = [&](float index) {
        return lg::Rect{view.x + kPad, a.y + index * height + 2, std::max(1.0f, view.w - kBar - kPad), height - 4};
    };
    const lg::Color white{1, 1, 1, 1};
    const int lensRow = owner.ViewIndex(selected);
    if (!prepare) {
        // 行间发丝线：两端留白，选中行和悬停行上下两根让出来。
        const float x0 = view.x + kPad + 12, x1 = view.Right() - kBar - 10;
        const auto line = Alpha(page.foreground, page.dark ? 0.07f : 0.06f);
        const int hoverRow = heat.x > 0.5f ? static_cast<int>(std::lround(glide.x)) : -9;
        for (int i = std::max(first, 1); i < last; ++i) {
            if (i == lensRow || i == lensRow + 1 || i == hoverRow || i == hoverRow + 1 || x1 <= x0) continue;
            p.FillRoundedRect({x0, std::round(a.y + i * height) - 0.5f, x1 - x0, 1}, 0.5f, line);
        }
        // 悬停底板：一块在行间滑行的淡色板，靠近选中透镜时让开。
        const float h = kit::Saturate(heat.x);
        if (h > 0.01f && glide.x > -0.5f) {
            float k = h;
            if (selected >= 0 && !cellSelection) k *= kit::Saturate(std::abs(glide.x - lens.x));
            if (k > 0.01f) {
                const auto strip = band(glide.x);
                p.FillRoundedRectLinear(strip, 11, Alpha(page.foreground, (page.dark ? 0.075f : 0.06f) * k),
                    Alpha(page.foreground, (page.dark ? 0.05f : 0.035f) * k));
            }
        }
    }
    if (!prepare && selected >= 0) {
        // 仅选中行使用一块玻璃。格内文字在透镜上方单独绘制，移动时数值也保持清晰。
        auto r = band(lens.x);
        if (cellSelection && Valid(selected, column)) {
            r.x = a.x + edges[column] + 2;
            r.w = std::max(1.0f, edges[column + 1] - edges[column] - 4);
        }
        // 液滴：滑动时顺着运动方向拉长、横向微收，停下回弹成原形。
        const float stretch = std::min(0.38f, std::abs(lens.v) * 0.028f);
        if (stretch > 0.001f) {
            const float dw = r.w * stretch * 0.035f, dh = r.h * stretch;
            r = {r.x + dw / 2, r.y - dh / 2, r.w - dw, r.h + dh};
        }
        if (!view.Intersect(r).IsEmpty()) {
            cap::Spec spec;
            spec.center = {r.x + r.w / 2, r.y + r.h / 2};
            spec.w = r.w;
            spec.h = r.h;
            spec.radius = 11;
            spec.dark = page.dark;
            spec.surface = page.stage;
            spec.material = HostMaterial(owner);
            spec.press = std::min(1.0f, std::abs(lens.v) * 0.05f);
            spec.swell = 1.006f;
            cap::Paint(p, owner, spec);
            // 淡色染透 + 顶部一层高光，上沿一道贴着圆角的月牙亮边：像透镜，不像色块。
            p.FillRoundedRect(r, 11, Alpha(page.ring, page.dark ? 0.2f : 0.085f));
            p.FillRoundedRectLinear(r.Inset(1, 1), 10, Alpha(white, page.dark ? 0.09f : 0.42f), Alpha(white, 0.0f));
            p.StrokeRoundedRect(r.Inset(0.5f, 0.5f), 10.5f, Alpha(page.ring, page.dark ? 0.42f : 0.26f), 0.8f);
            p.DrawInnerLight(r, 11, Alpha(white, page.dark ? 0.16f : 0.75f), Alpha(page.ring, page.dark ? 0.0f : 0.08f));
        }
    }
    for (int i = first; i < last; ++i) {
        const int r = order[i];
        const auto strip = band(static_cast<float>(i));
        if (!prepare) {
            if (marked[r]) {
                p.FillRoundedRect(strip, 11, Alpha(page.ring, 0.09f));
                p.FillRoundedRect({strip.x, strip.y + 9, 3, strip.h - 18}, 1.5f, page.ring);
            }
        }
        for (int c = begin; c < end; ++c) {
            const auto& col = cols[c];
            const auto cell = Box(r, c).Offset(a.x, a.y);
            if (cell.Intersect(view).IsEmpty()) continue;
            const auto& value = owner.Cell(r, c);
            const bool current = selected == r && column == c;
            const auto focus = cell.Inset(3, 4);
            if (current && editor->Visible()) {
                if (!prepare) {
                    p.FillRoundedRect(focus, 8, page.surface);
                    p.StrokeRoundedRect(focus, 8, invalid ? t.danger : page.ring, 1.5f);
                }
                continue;
            }
            auto box = cell.Inset(9, 2);
            auto& run = runs[static_cast<size_t>(i % slots) * stride + (c - begin)];
            const auto ink = marked[r] || (cellSelection ? current : r == selected) ? page.foreground : Alpha(page.foreground, 0.9f);
            if (col.kind == GridKind::Check) {
                if (!prepare) CheckMark(p, cell, value == L"1" ? GridCheck::On : GridCheck::Off, page, owner.CanEdit(r, c));
            } else if (col.kind == GridKind::Custom && custom) {
                if (!prepare) p.PushClip(cell);
                custom(p, t, box, r, c, prepare);
                if (!prepare) p.PopClip();
            } else if (col.kind == GridKind::Progress) {
                const int n = static_cast<int>(std::clamp(Decimal(value).value_or(0), 0.0, 100.0));
                if (!prepare && box.w > 50) {
                    // 嵌进玻璃的槽：上深下浅、槽壁上暗下亮；液柱上亮下饱和、液面月牙高光（与 Progress 一致）。满格转成功色。
                    const lg::Rect track{box.x, std::round(box.y + box.h / 2) - 3, box.w - 46, 6};
                    p.FillRoundedRectLinear(track, 3, Alpha(page.foreground, page.dark ? 0.17f : 0.11f),
                        Alpha(page.foreground, page.dark ? 0.09f : 0.05f));
                    p.DrawInnerLight(track, 3, lg::Color{0, 0, 0, page.dark ? 0.22f : 0.06f}, Alpha(white, page.dark ? 0.05f : 0.55f));
                    const float shown = ShownProgress(r, c);
                    if (shown > 0.05f) {
                        lg::Rect fill = track;
                        fill.w = std::max(6.0f, track.w * shown * 0.01f);
                        const auto tint = Mix(page.ring, t.success, kit::Smooth(96.0f, 100.0f, shown));
                        p.FillRoundedRectLinear(fill, 3, Mix(tint, white, page.dark ? 0.22f : 0.3f), tint);
                        if (fill.w > 6) p.DrawInnerLight(fill, 3, Alpha(white, 0.42f), lg::Color{0, 0, 0, 0});
                    }
                }
                run.Set(std::to_wstring(n) + L"%", type::kCaption, 500);
                TextCell(p, run, box, lg::Align::Trailing, n == 0 ? page.muted_fg : ink, page.stage, prepare);
            } else {
                const bool button = col.kind == GridKind::Button;
                const bool over = button && hot == r && hotCol == c;
                if (!prepare && button) {
                    // 中性玻璃小胶囊：整列不再是一排蓝块。指向时染一点强调色，按下内缩并压暗。
                    // 复用表面的颜色和高光，避免每个单元格再采样一次背景。
                    const bool pressed = down == r && down_col == c;
                    auto pill = cell.Inset(8, std::max(6.0f, (cell.h - 26) / 2));
                    if (pressed) pill = pill.Inset(1.0f, 0.75f);
                    const float rr = pill.h / 2;
                    p.FillRoundedRectLinear(pill, rr,
                        Alpha(white, page.dark ? (over ? 0.2f : 0.12f) : (over ? 0.96f : 0.8f)),
                        Alpha(white, page.dark ? (over ? 0.1f : 0.05f) : (over ? 0.66f : 0.46f)));
                    if (over) p.FillRoundedRect(pill, rr, Alpha(page.ring, page.dark ? 0.18f : 0.09f));
                    if (pressed) p.FillRoundedRect(pill, rr, Alpha(page.foreground, page.dark ? 0.08f : 0.06f));
                    p.StrokeRoundedRect(pill.Inset(0.4f, 0.4f), rr - 0.4f,
                        over ? Alpha(page.ring, page.dark ? 0.55f : 0.4f) : Alpha(page.foreground, page.dark ? 0.16f : 0.11f), 0.8f);
                    // 上沿月牙高光、下沿一丝暗边（Painter::DrawInnerLight），贴着胶囊的弧走，不画浮线。
                    if (!pressed) p.DrawInnerLight(pill, rr, Alpha(white, page.dark ? 0.12f : 0.95f), Alpha(page.foreground, page.dark ? 0.0f : 0.05f));
                }
                if (col.kind == GridKind::Choice && owner.CanEdit(r, c)) {
                    // 下拉箭头平时退到背景里，只在指向或选中的行露出来。
                    const bool live = hot == r || selected == r;
                    if (!prepare) DrawIcon(p, lg::Icon::ChevronDown, {box.Right() - 13, box.y + (box.h - 13) / 2, 13, 13},
                        live ? page.muted_fg : Alpha(page.muted_fg, 0.4f));
                    box.w -= 16;
                }
                run.Set(value, button ? type::kCaption : type::kBody, button || marked[r] ? 600 : 500, col.font);
                TextCell(p, run, box, button ? lg::Align::Center : col.align, over ? page.ring : ink, page.stage, prepare);
            }
            if (!prepare && current && owner.FocusVisible()) DrawFocusRing(p, focus.Inset(1, 1), 7);
        }
    }
}
}  // namespace detail

DataGrid::DataGrid() {
    auto& view = Add<GridViewport>();
    view.Horizontal(true).AnchorEnabled(false);
    body_ = &view.Add<detail::GridBody>(*this, view);
    body_->LayoutColumns(0);
}
DataGrid::~DataGrid() = default;

DataGrid& DataGrid::Columns(std::vector<GridColumn> columns) {
    CancelEdit();
    for (auto& col : columns) {
        col.width = std::max(kMinWidth, col.width);
        col.grow = std::max(0.0f, col.grow);
    }
    body_->choiceColumn = -1;
    body_->cols = std::move(columns);
    body_->sort = -1;
    body_->LayoutColumns(AbsoluteBounds().w);
    body_->Reset();
    body_->scroll.ScrollToX(0, false);
    return *this;
}

DataGrid& DataGrid::Rows(std::vector<GridRow> rows) {
    CancelEdit();
    body_->rows = std::move(rows);
    body_->marked.assign(body_->rows.size(), false);
    body_->Reset();
    return *this;
}

DataGrid& DataGrid::RowHeight(float height) {
    body_->height = std::max(32.0f, height);
    body_->pending = Selected() >= 0;
    Relayout();
    return *this;
}

DataGrid& DataGrid::ColumnWidth(int c, float width) {
    if (c < 0 || c >= ColumnCount()) return *this;
    body_->cols[c].width = std::max(kMinWidth, width);
    body_->cols[c].grow = 0;
    body_->LayoutColumns(AbsoluteBounds().w);
    Relayout();
    return *this;
}

float DataGrid::ColumnWidth(int c) const noexcept {
    return c >= 0 && c < ColumnCount() ? body_->edges[c + 1] - body_->edges[c] : 0;
}
DataGrid& DataGrid::ColumnVisible(int c, bool visible) {
    if (c < 0 || c >= ColumnCount() || visible == ColumnVisible(c)) return *this;
    body_->cols[c].visible = visible;
    body_->LayoutColumns(AbsoluteBounds().w);
    body_->resize = body_->head_down = -1;
    body_->pending = Selected() >= 0;
    Relayout();
    if (!visible && SelectedColumn() == c) {
        const int next = body_->NextColumn(c + 1, 1);
        const int replacement = next >= 0 ? next : body_->NextColumn(c - 1, -1);
        Select(replacement < 0 ? -1 : Selected(), replacement);
    }
    return *this;
}
bool DataGrid::ColumnVisible(int c) const noexcept {
    return c >= 0 && c < ColumnCount() && body_->cols[c].visible;
}
float DataGrid::ColumnsWidth() const noexcept { return body_->edges.back() - kPad; }
lg::Size DataGrid::ContentSize() const noexcept {
    float w = kPad + kBar;
    for (const auto& col : body_->cols) if (col.visible) w += col.width;
    return {w, kHead + body_->height * Count() + kBar + 3};
}
DataGrid& DataGrid::EditableWhen(std::function<bool(int, int)> predicate) {
    body_->editable = std::move(predicate);
    return Refresh();
}
bool DataGrid::CanEdit(int r, int c) const {
    if (!body_->Valid(r, c) || !body_->cols[c].editable) return false;
    const auto kind = body_->cols[c].kind;
    return (kind == GridKind::Text || kind == GridKind::Number || kind == GridKind::Choice ||
            kind == GridKind::Check) && (!body_->editable || body_->editable(r, c));
}
DataGrid& DataGrid::Refresh() {
    if (Editing() && !CanEdit(Selected(), SelectedColumn())) CancelEdit();
    body_->Recount();
    Invalidate();
    return *this;
}
int DataGrid::Count() const noexcept { return static_cast<int>(body_->rows.size()); }
int DataGrid::ColumnCount() const noexcept { return static_cast<int>(body_->cols.size()); }
int DataGrid::Selected() const noexcept { return body_->selected; }
int DataGrid::SelectedColumn() const noexcept { return body_->column; }
int DataGrid::SortColumn() const noexcept { return body_->sort; }
bool DataGrid::Ascending() const noexcept { return body_->ascending; }
int DataGrid::DataIndex(int i) const noexcept { return i >= 0 && i < Count() ? body_->order[i] : -1; }
int DataGrid::ViewIndex(int r) const noexcept { return r >= 0 && r < Count() ? body_->position[r] : -1; }
const std::wstring& DataGrid::Cell(int r, int c) const {
    static const std::wstring empty;
    if (!body_->Valid(r, c) || body_->rows[r].size() <= static_cast<size_t>(c)) return empty;
    return body_->rows[r][c];
}

void detail::GridBody::Apply(std::span<GridCellUpdate> updates) {
    bool changed = false, reorder = false, reveal = false, tween = false;
    for (auto& [r, c, value] : updates) {
        if (!Valid(r, c) || owner.Cell(r, c) == value) continue;
        if (r == selected && c == column && owner.Editing()) owner.CancelEdit();
        auto& row = rows[r];
        if (row.size() <= static_cast<size_t>(c)) row.resize(c + 1);
        if (!editable && cols[c].kind == GridKind::Check) ticks[c] += (value == L"1") - (row[c] == L"1");
        if (cols[c].kind == GridKind::Progress && HostOf() && MotionScale() > 0) {
            // 从当前显示值（可能正在补间）出发，保留速度，连续改值不会跳。
            auto it = std::find_if(fills.begin(), fills.end(), [&](const Fill& f) { return f.row == r && f.col == c; });
            if (it == fills.end()) fills.push_back({r, c, {Progress(r, c), 0.0f}});
            tween = true;
        }
        row[c] = std::move(value);
        changed = true;
        if (sort == c) {
            reorder = true;
            reveal |= selected == r;
        }
    }
    if (!changed) return;
    if (tween) Animate();
    // 谓词可以引用其他列，全部写完后再按最终状态统计。
    if (editable) Recount();
    if (reorder) {
        Reorder();
        PlaceEditor();
        if (reveal) Reveal();
    } else owner.Invalidate();
}

DataGrid& DataGrid::SetCell(int r, int c, std::wstring value) {
    GridCellUpdate update{r, c, std::move(value)};
    body_->Apply({&update, 1});
    return *this;
}

DataGrid& DataGrid::SetCells(std::vector<GridCellUpdate> updates) {
    body_->Apply(updates);
    return *this;
}

bool DataGrid::Edit(int r, int c, std::wstring value) {
    if (!body_->Valid(r, c)) return false;
    const auto& col = body_->cols[c];
    if (!CanEdit(r, c)) return false;
    switch (col.kind) {
    case GridKind::Number: if (!(col.allow_empty && value.empty()) && !Decimal(value)) return false; break;
    case GridKind::Choice:
        if (std::find(col.choices.begin(), col.choices.end(), value) == col.choices.end()) return false;
        break;
    case GridKind::Check: if (value != L"1" && value != L"0") return false; break;
    case GridKind::Text: break;
    default: return false;
    }
    const bool changed = Cell(r, c) != value;
    if (Editing() && r == Selected() && c == SelectedColumn()) CancelEdit();
    if (!changed) return true;
    SetCell(r, c, value);
    if (auto notify = body_->edit) notify(r, c, value);
    return true;
}

bool DataGrid::BeginEdit(int r, int c) {
    if (!ColumnVisible(c) || !CanEdit(r, c)) return false;
    const auto kind = body_->cols[c].kind;
    if (kind != GridKind::Text && kind != GridKind::Number && kind != GridKind::Choice) return false;
    if (kind == GridKind::Choice && body_->cols[c].choices.empty()) return false;
    if (Editing() && r == Selected() && c == SelectedColumn()) return true;
    const auto revision = body_->revision;
    lg::WeakRef<DataGrid> self(this);
    Select(r, c);
    if (!self || revision != body_->revision || Selected() != r || SelectedColumn() != c) return false;
    const auto& col = body_->cols[c];
    if (kind == GridKind::Choice) {
        if (body_->choiceColumn != c) {
            std::vector<SelectOption> options;
            options.reserve(col.choices.size());
            for (const auto& label : col.choices) options.push_back({label, label});
            body_->choice->Options(std::move(options));
            body_->choiceColumn = c;
        }
        body_->choice->Value(Cell(r, c));
        body_->PlaceEditor();
        body_->choice->Open(body_->height - 8);
    } else {
        auto& edit = *body_->editor;
        body_->invalid = false;
        edit.Visible(true).ImeEnabled(kind == GridKind::Text).FontFamily(col.font).ResetDocument(Cell(r, c));
        edit.AccessibleName(col.title);
        if (auto host = HostOf()) {
            const auto page = PageOf(*this, host->HostTheme());
            edit.Foreground(page.foreground).TextBackdrop(page.surface).SelectionFill(Alpha(page.ring, 0.32f));
        }
        body_->PlaceEditor();
        edit.Focus();
        edit.SelectAll();
    }
    Invalidate();
    return true;
}

bool DataGrid::Editing() const noexcept { return body_->editor->Visible() || body_->choice->IsOpen(); }
bool DataGrid::CommitEdit() {
    if (body_->choice->IsOpen()) { CancelEdit(); return true; }
    if (!body_->editor->Visible()) return true;
    if (body_->editor->Composing()) return false;
    if (Edit(Selected(), SelectedColumn(), body_->editor->Text())) return true;
    body_->invalid = true;
    Invalidate();
    return false;
}
void DataGrid::CancelEdit() {
    const bool focus = body_->editor->HasFocus() || body_->choice->HasFocus();
    body_->editor->Visible(false);
    if (body_->choice->IsOpen()) body_->choice->Close();
    if (focus) Focus();
}

GridCheck DataGrid::CheckState(int c) const noexcept {
    if (c < 0 || c >= ColumnCount() || body_->ticks[c] == 0) return GridCheck::Off;
    return body_->ticks[c] == body_->eligible[c] ? GridCheck::On : GridCheck::Mixed;
}
DataGrid& DataGrid::CheckAll(int c, bool on) {
    if (c < 0 || c >= ColumnCount() || body_->cols[c].kind != GridKind::Check) return *this;
    const int total = on ? body_->eligible[c] : 0;
    if (body_->ticks[c] == total) return *this;
    for (int r = 0; r < Count(); ++r) {
        if (body_->cols[c].editable && !CanEdit(r, c)) continue;
        auto& row = body_->rows[r];
        if (row.size() <= static_cast<size_t>(c)) row.resize(c + 1);
        row[c] = on ? L"1" : L"0";
    }
    body_->ticks[c] = total;
    if (body_->editable) body_->Recount();
    if (SortColumn() == c) body_->Reorder();
    Invalidate();
    return *this;
}
DataGrid& DataGrid::Highlight(int row, bool on) {
    if (row >= 0 && row < Count()) body_->marked[row] = on;
    Invalidate();
    return *this;
}
DataGrid& DataGrid::Select(int row, int column) { return SetCurrent(row, column, true); }
DataGrid& DataGrid::SetCurrent(int row, int column, bool reveal) {
    if (row == -1) column = -1;
    else {
        if (!body_->Valid(row, column)) return *this;
        if (!ColumnVisible(column)) column = body_->NextColumn(0, 1);
        if (column < 0) return *this;
    }
    if (Selected() == row && SelectedColumn() == column) {
        if (reveal) body_->Reveal();
        return *this;
    }
    CancelEdit();
    const int previous = Selected();
    body_->selected = row;
    body_->column = column;
    if (reveal) body_->Reveal();
    body_->MoveLens(previous);
    NotifyAutomation(rt::AutomationChange::Selection);
    if (auto notify = body_->select) notify(row, column);
    return *this;
}
DataGrid& DataGrid::Sort(int c, bool ascending) {
    if (c < -1 || c >= ColumnCount() || (c >= 0 && !body_->cols[c].sortable)) return *this;
    body_->sort = c;
    body_->ascending = ascending;
    body_->Reorder();
    body_->PlaceEditor();
    body_->Reveal();
    return *this;
}
DataGrid& DataGrid::CellSelection(bool enabled) { body_->cellSelection = enabled; Invalidate(); return *this; }
DataGrid& DataGrid::OnCellClick(CellEvent fn) { body_->click = std::move(fn); return *this; }
DataGrid& DataGrid::CellToolTip(std::function<std::wstring(int, int)> fn) {
    body_->ResetTip();
    body_->tip = std::move(fn);
    return *this;
}
DataGrid& DataGrid::OnWheelScroll(std::function<bool(float)> fn) { body_->wheel = std::move(fn); return *this; }
DataGrid& DataGrid::OnSelect(CellEvent fn) { body_->select = std::move(fn); return *this; }
DataGrid& DataGrid::OnActivate(CellEvent fn) { body_->activate = std::move(fn); return *this; }
DataGrid& DataGrid::OnEdit(EditEvent fn) { body_->edit = std::move(fn); return *this; }
DataGrid& DataGrid::OnPaintCell(PaintEvent fn) { body_->custom = std::move(fn); Invalidate(); return *this; }

lg::Size DataGrid::Measure(lg::Size available, const lg::Theme& t) {
    const float w = rt::Bounded(available.w) ? available.w : 540;
    const float h = rt::Bounded(available.h) ? std::min(available.h, 340.0f) : 340;
    body_->LayoutColumns(w);
    MeasureChildAt(0, {w, std::max(0.0f, h - kHead)}, t);
    return {w, h};
}
void DataGrid::Arrange(const lg::Rect& a) {
    lg::Control::Arrange(a);
    body_->LayoutColumns(a.w);
    const float h = std::max(0.0f, a.h - kHead - 3);
    SetChildBounds(body_->scroll, {0, kHead, a.w, h});
    ArrangeChildAt(0);
    if (body_->pending) body_->Reveal();
}
void DataGrid::Prepare(lg::Painter& p, const lg::Theme& t) { body_->Header(p, t, true); }
void DataGrid::Draw(lg::Painter& p, const lg::Theme& t) { body_->Header(p, t, false); }

void DataGrid::OnMouseDown(lg::Point local, uint32_t buttons) {
    body_->resize = body_->head_down = -1;
    if (!(buttons & rt::kMouseLeft) || local.y >= kHead) return;
    const auto x = local.x + body_->scroll.OffsetX();
    body_->resize = body_->Grip(x);
    body_->drag_origin = local.x;
    body_->drag_width = ColumnWidth(body_->resize);
    body_->head_down = body_->Col(x);
}
void DataGrid::OnMouseMove(lg::Point local, uint32_t buttons) {
    if (body_->resize >= 0 && (buttons & rt::kMouseLeft))
        ColumnWidth(body_->resize, body_->drag_width + local.x - body_->drag_origin);
    const bool inside = local.y >= 0 && local.y < kHead;
    const int col = inside ? body_->Col(local.x + body_->scroll.OffsetX()) : -1;
    if (inside != body_->headHot || col != body_->headCol) {
        body_->headHot = inside;
        body_->headCol = col;
        body_->Wake();
    }
}
void DataGrid::OnMouseLeave() {
    lg::Control::OnMouseLeave();
    if (!body_->headHot && body_->headCol < 0) return;
    body_->headHot = false;
    body_->headCol = -1;
    body_->Wake();
}
void DataGrid::OnMouseUp(lg::Point local, uint32_t) {
    const int col = body_->head_down;
    body_->head_down = -1;
    if (body_->resize >= 0) { body_->resize = -1; body_->Wake(); return; }
    if (local.y < 0 || local.y >= kHead || col < 0 || col != body_->Col(local.x + body_->scroll.OffsetX())) return;
    const auto& spec = body_->cols[col];
    if (spec.kind == GridKind::Check) {
        if (!spec.editable || !body_->eligible[col]) return;
        const bool on = CheckState(col) != GridCheck::On;
        CheckAll(col, on);
        if (auto notify = body_->edit) notify(-1, col, on ? L"1" : L"0");
    } else if (spec.sortable) Sort(col, col != SortColumn() || !Ascending());
}
lg::CursorShape DataGrid::CursorAt(lg::Point local) const {
    if (local.y >= kHead) return lg::CursorShape::Arrow;
    const auto x = local.x + body_->scroll.OffsetX();
    if (body_->Grip(x) >= 0) return lg::CursorShape::SizeWE;
    const int c = body_->Col(x);
    if (c < 0) return lg::CursorShape::Arrow;
    const auto& spec = body_->cols[c];
    return (spec.kind == GridKind::Check ? spec.editable : spec.sortable) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}
bool DataGrid::Focusable() const noexcept { return Count() > 0 && body_->NextColumn(0, 1) >= 0; }
bool DataGrid::OnKey(uint32_t vk) {
    if (!Focusable()) return false;
    int i = ViewIndex(Selected()), c = SelectedColumn() < 0 ? body_->NextColumn(0, 1) : SelectedColumn();
    const int page = std::max(1, static_cast<int>(body_->scroll.AbsoluteBounds().h / body_->height) - 1);
    switch (vk) {
    case 0x25: case 0x27: {
        const int step = vk == 0x25 ? -1 : 1;
        const int next = body_->NextColumn(c + step, step);
        if (next >= 0) c = next;
        break;
    }
    case 0x26: --i; break;
    case 0x28: ++i; break;
    case 0x21: i -= page; break;
    case 0x22: i += page; break;
    case 0x24: i = 0; break;
    case 0x23: i = Count() - 1; break;
    case 0x71: return BeginEdit(Selected(), c);
    case 0x0D: case 0x20:
        if (i >= 0) { body_->Action(Selected(), c); return true; }
        break;
    default: return false;
    }
    Select(DataIndex(std::clamp(i, 0, Count() - 1)), std::clamp(c, 0, ColumnCount() - 1));
    return true;
}
lg::AutomationControlType DataGrid::AutomationType() const noexcept { return lg::AutomationControlType::List; }
int DataGrid::AutomationSelectedIndex() const noexcept { return ViewIndex(Selected()); }
int DataGrid::AutomationItemCount() const noexcept { return Count(); }
bool DataGrid::AutomationSelectIndex(int i) {
    if (DataIndex(i) < 0 || !ColumnCount()) return false;
    Select(DataIndex(i), std::max(0, SelectedColumn()));
    return true;
}
std::wstring DataGrid::AutomationItemName(int i) const {
    std::wstring label;
    for (int c = 0; c < ColumnCount(); ++c) {
        if (!ColumnVisible(c)) continue;
        if (!label.empty()) label += L"  ";
        label += Cell(DataIndex(i), c);
    }
    return label;
}
}  // namespace lg
