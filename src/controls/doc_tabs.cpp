// doc_tabs.cpp —— lg::DocTabs：选中玻璃流动 + 关闭时玻璃水滴被吸走。
// windows.h 须在 LUMEN 头之前（Ctrl 键状态）。
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "lg/Type.h"
#include "lg/DocTabs.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

constexpr float kH = 30.0f;          // 标签 / 选中玻璃高
constexpr float kPadX = 12.0f;
constexpr float kIcon = 14.0f;
constexpr float kImage = 16.0f;      // 彩色文件图标
constexpr float kGap = 7.0f;
constexpr float kCloseD = 18.0f;     // × 圆直径
constexpr float kFont = type::kCaption;
constexpr float kMinW = 96.0f, kMaxW = 220.0f, kSqueezeW = 72.0f;
constexpr float kSpace = 6.0f;       // 标签间距：大于标题到右槽的距离，圆点 / × 一眼看出属于哪个标签
constexpr float kSlotGap = 4.0f;     // 标题 → 右槽（× / 未保存圆点）
constexpr float kTrail = 8.0f;       // 右槽 → 标签右缘
constexpr float kAddD = 24.0f;       // + 珠
constexpr float kAddGap = 8.0f;
constexpr float kSwell = 0.22f;      // 流动时鼓起
constexpr float kFuse = 14.0f;       // 水滴与选中玻璃融合半径

// 标签自然宽：左内边距 + 图标 + 标题 + 右槽。
float TabWidthFor(float natural) {
    return std::clamp(natural + kPadX + kSlotGap + kCloseD + kTrail, kMinW, kMaxW);
}

constexpr kit::SpringParam kReflow{22.0f, 0.86f};   // 标签补位
constexpr kit::SpringParam kFlow{17.0f, 0.62f};     // 选中玻璃流过去（略回弹）
constexpr kit::SpringParam kAppear{14.0f, 0.9f};
constexpr kit::SpringParam kHover{20.0f, 0.9f};
constexpr kit::SpringParam kDrop{9.0f, 1.0f};       // 水滴收缩

lg::Color WithA(lg::Color c, float a) { c.a *= a; return c; }

}  // namespace

int DocTabs::Add(std::wstring_view title, lg::IconImage image, bool select) {
    const int idx = Add(title, lg::Icon::None, select);
    Tab& t = tabs_[static_cast<size_t>(idx)];
    t.image = std::move(image);
    if (!t.image.Empty()) {
        t.natural = kImage + kGap + t.run.Size().w;
        RelayoutParent();
        Layout();
        Animate();
    }
    return idx;
}

int DocTabs::Add(std::wstring_view title, lg::Icon icon, bool select) {
    Tab t;
    t.title = std::wstring(title);
    t.icon = icon;
    t.run.Set(t.title, kFont, 500);
    t.natural = (icon != lg::Icon::None ? kIcon + kGap : 0.0f) + t.run.Size().w;
    tabs_.push_back(std::move(t));
    const int idx = Count() - 1;
    if (selected_ < 0 || select) Choose(idx);
    RelayoutParent();
    Layout();
    Animate();
    return idx;
}

DocTabs& DocTabs::Title(int index, std::wstring_view title) {
    if (index < 0 || index >= Count()) return *this;
    Tab& t = tabs_[static_cast<size_t>(index)];
    t.title = std::wstring(title);
    t.run.Set(t.title, kFont, 500);
    t.natural = (!t.image.Empty() ? kImage + kGap : t.icon != lg::Icon::None ? kIcon + kGap : 0.0f) + t.run.Size().w;
    RelayoutParent();
    Layout();
    Animate();
    return *this;
}

DocTabs& DocTabs::Modified(int index, bool modified) {
    if (index >= 0 && index < Count()) tabs_[static_cast<size_t>(index)].modified = modified;
    Invalidate();
    return *this;
}

DocTabs& DocTabs::Select(int index) {
    Choose(index);
    return *this;
}

std::wstring_view DocTabs::TitleOf(int index) const {
    if (index < 0 || index >= Count()) return {};
    return tabs_[static_cast<size_t>(index)].title;
}

DocTabs& DocTabs::ShowAdd(bool on) {
    show_add_ = on;
    RelayoutParent();
    Layout();
    return *this;
}

void DocTabs::Choose(int index) {
    if (index < 0 || index >= Count() || index == selected_) return;
    selected_ = index;
    Animate();
    if (on_select_) on_select_(index);
}

void DocTabs::Close(int index) {
    if (index < 0 || index >= Count()) return;
    if (on_close_ && !on_close_(index)) return;
    // 留下一滴玻璃：选中标签 = 选中玻璃的形状；其他 = × 下的小珠。
    drop_.from = index == selected_ ? LensRect() : CloseRect(index);
    drop_.s = {1.0f, 0.0f};
    drop_.alive = MotionScale() > 0.0f;
    const bool was_sel = index == selected_;
    tabs_.erase(tabs_.begin() + index);
    if (down_.index == index) down_ = {};
    if (tabs_.empty()) {
        selected_ = -1;
    } else if (was_sel) {
        selected_ = -1;   // 让 Choose 触发 OnSelect
        Choose(std::min(index, Count() - 1));
    } else if (index < selected_) {
        --selected_;      // 同一个文档，只是序号前移：不触发 OnSelect
    }
    RelayoutParent();
    Layout();
    Animate();
}

float DocTabs::AddSlot() const noexcept { return show_add_ ? kAddGap + kAddD + 4.0f : 0.0f; }

lg::Size DocTabs::Measure(lg::Size available, const lg::Theme&) {
    float w = 0.0f;
    for (const Tab& t : tabs_) w += TabWidthFor(t.natural) + kSpace;
    w += AddSlot() + 4.0f;
    // 标签条铺满所在行：关掉标签时只补位，不让整条重新居中（+ 不会从指针下溜走）。
    if (available.w < 1e5f) w = available.w;
    return {w, kH + 6.0f};
}

void DocTabs::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    Layout();
}

void DocTabs::Layout() {
    const lg::Rect a = AbsoluteBounds();
    const float room = std::max(0.0f, a.w - AddSlot() - 4.0f);
    float want = 0.0f;
    for (const Tab& t : tabs_) want += TabWidthFor(t.natural) + kSpace;
    // 放不下：先等分，宽的让给窄的；最窄 kSqueezeW。
    const float share = tabs_.empty() ? 0.0f : room / static_cast<float>(tabs_.size()) - kSpace;
    float x = 2.0f;
    const bool still = MotionScale() <= 0.0f;
    for (Tab& t : tabs_) {
        float w = TabWidthFor(t.natural);
        if (want > room) w = std::max(kSqueezeW, std::min(w, share));
        t.tx = x;
        t.tw = w;
        if (t.fresh) {
            t.fresh = false;
            t.x.Snap(x);
            t.w.Snap(still ? w : w * 0.4f);
            t.op.Snap(still ? 1.0f : 0.0f);
        }
        x += w + kSpace;
    }
    add_tx_ = x + kAddGap;
    if (add_fresh_ || still) {
        add_fresh_ = false;
        add_x_.Snap(add_tx_);
    }
    Animate();
}

lg::Rect DocTabs::TabRect(int i) const {
    const lg::Rect a = AbsoluteBounds();
    const Tab& t = tabs_[static_cast<size_t>(i)];
    return {a.x + t.x.x, a.y + (a.h - kH) * 0.5f, std::max(0.0f, t.w.x), kH};
}

lg::Rect DocTabs::CloseRect(int i) const {
    const lg::Rect r = TabRect(i);
    // 右槽紧跟标题（短标题被 kMinW 撑宽时也不甩到最右、悬在两个标签之间）；挤窄时贴右缘。
    const float hug = r.x + kPadX + tabs_[static_cast<size_t>(i)].natural + kSlotGap + kCloseD * 0.5f;
    const float cx = std::min(hug, r.x + r.w - kTrail - kCloseD * 0.5f);
    return CenterRect(cx, r.y + r.h * 0.5f, kCloseD * 0.5f, kCloseD * 0.5f);
}

lg::Rect DocTabs::AddRect() const {
    const lg::Rect a = AbsoluteBounds();
    return {a.x + add_x_.x, a.y + (a.h - kAddD) * 0.5f, kAddD, kAddD};
}

lg::Rect DocTabs::LensRect() const {
    const lg::Rect a = AbsoluteBounds();
    if (selected_ < 0) return {};
    const Tab& t = tabs_[static_cast<size_t>(selected_)];
    // 流动中鼓起：离目标越远越鼓（高 +22%、宽 +6%）。
    const float travel = kit::Saturate(std::fabs(lx_.x - t.x.x) / 36.0f + std::fabs(lx_.v) / 900.0f);
    const float w = std::max(0.0f, lw_.x) * (1.0f + 0.06f * travel);
    const float h = kH * (1.0f + kSwell * travel);
    const float cx = a.x + lx_.x + lw_.x * 0.5f;
    return CenterRect(cx, a.y + a.h * 0.5f, w * 0.5f, h * 0.5f);
}

DocTabs::HitResult DocTabs::Hit(lg::Point local) const {
    const lg::Rect a = AbsoluteBounds();
    const lg::Point p{a.x + local.x, a.y + local.y};
    if (show_add_) {
        const lg::Rect r = AddRect();
        if (p.x >= r.x - 4.0f && p.x <= r.x + r.w + 4.0f && p.y >= a.y && p.y <= a.y + a.h) return {Part::Add, -1};
    }
    for (int i = 0; i < Count(); ++i) {
        const lg::Rect r = TabRect(i);
        if (p.x < r.x || p.x >= r.x + r.w || p.y < r.y - 3.0f || p.y > r.y + r.h + 3.0f) continue;
        const lg::Rect c = CloseRect(i);
        const float dx = p.x - (c.x + c.w * 0.5f), dy = p.y - (c.y + c.h * 0.5f);
        if (r.w >= kSqueezeW - 1.0f && dx * dx + dy * dy <= (kCloseD * 0.5f + 3.0f) * (kCloseD * 0.5f + 3.0f)) return {Part::Close, i};
        return {Part::Tab, i};
    }
    return {};
}

bool DocTabs::DragsWindowAt(lg::Point window_dip) const {
    const lg::Rect a = AbsoluteBounds();
    return Hit({window_dip.x - a.x, window_dip.y - a.y}).part == Part::None;
}

void DocTabs::OnMouseDown(lg::Point local, uint32_t buttons) {
    Focus();
    down_ = Hit(local);
    if (down_.part == Part::Tab) {
        // 中键（若底层转发 MK_MBUTTON）直接关闭；左键按下即选中（像浏览器）。
        if (buttons & 0x10u) {
            Close(down_.index);
            down_ = {};
            return;
        }
        Choose(down_.index);
    }
    Animate();
}

void DocTabs::OnMouseUp(lg::Point local, uint32_t) {
    const HitResult was = down_;
    down_ = {};
    const HitResult now = Hit(local);
    if (was.part == Part::Close && now.part == Part::Close && now.index == was.index) Close(was.index);
    else if (was.part == Part::Add && now.part == Part::Add && on_add_) on_add_();
    Animate();
}

void DocTabs::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    Animate();
}

bool DocTabs::OnKey(uint32_t vk) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (ctrl && vk == 'W') { Close(selected_); return true; }
    if (ctrl && vk == 'T') { if (on_add_) on_add_(); return true; }
    if (Count() == 0) return false;
    switch (vk) {
    case VK_LEFT: Choose(std::max(0, selected_ - 1)); return true;
    case VK_RIGHT: Choose(std::min(Count() - 1, selected_ + 1)); return true;
    case VK_HOME: Choose(0); return true;
    case VK_END: Choose(Count() - 1); return true;
    case VK_DELETE: Close(selected_); return true;
    default: return false;
    }
}

bool DocTabs::AutomationSelectIndex(int index) {
    if (index < 0 || index >= Count()) return false;
    Choose(index);
    return true;
}

std::wstring DocTabs::AutomationItemName(int index) const { return std::wstring(TitleOf(index)); }

bool DocTabs::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const HitResult hot = hovered_ ? Hit(pointer_) : HitResult{};
    auto step = [&](kit::Spring& s, float to, kit::SpringParam p) {
        if (still) s.Snap(to);
        else moving = s.Step(to, p, dt) || moving;
    };
    for (int i = 0; i < Count(); ++i) {
        Tab& t = tabs_[static_cast<size_t>(i)];
        step(t.x, t.tx, kReflow);
        step(t.w, t.tw, kReflow);
        step(t.op, 1.0f, kAppear);
        const bool over = hot.index == i && (hot.part == Part::Tab || hot.part == Part::Close);
        step(t.hv, over && i != selected_ ? 1.0f : 0.0f, kHover);
        step(t.cx, over || i == selected_ ? 1.0f : 0.0f, kHover);
        step(t.xb, hot.part == Part::Close && hot.index == i ? (down_.part == Part::Close && down_.index == i ? 0.75f : 1.0f) : 0.0f,
             kit::kHoverX);
    }
    if (selected_ >= 0) {
        const Tab& t = tabs_[static_cast<size_t>(selected_)];
        if (lens_fresh_ || still) {
            lx_.Snap(t.x.x);
            lw_.Snap(t.w.x);
            lens_fresh_ = false;
        } else {
            moving = lx_.Step(t.x.x, kFlow, dt) || moving;
            moving = lw_.Step(t.w.x, kFlow, dt) || moving;
        }
    } else {
        lens_fresh_ = true;
    }
    step(add_x_, add_tx_, kReflow);
    step(add_grow_, hot.part == Part::Add ? (down_.part == Part::Add ? 0.7f : 1.0f) : 0.0f, kit::kHoverX);
    if (drop_.alive) {
        if (still) drop_.alive = false;
        else {
            moving = drop_.s.Step(0.0f, kDrop, dt) || moving;
            if (drop_.s.x < 0.03f) drop_.alive = false;
        }
    }
    return moving;
}

void DocTabs::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    GlassOf::Prepare(painter, theme);
}

void DocTabs::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const lg::PageColors p = Page(theme);
    const bool dark = p.dark;
    const lg::Rect a = AbsoluteBounds();
    painter.PushClip({a.x, a.y - 8.0f, a.w, a.h + 16.0f});

    // 1. 悬停胶囊（未选中的标签）
    for (int i = 0; i < Count(); ++i) {
        const Tab& t = tabs_[static_cast<size_t>(i)];
        const float h = kit::Saturate(t.hv.x);
        if (h < 0.01f) continue;
        const lg::Rect r = TabRect(i);
        painter.FillRoundedRect(r, r.h * 0.5f, dark ? lg::Color{1, 1, 1, 0.06f * h} : lg::Color{0, 0, 0, 0.045f * h});
    }

    // 2. 玻璃：选中玻璃 + 关闭留下的水滴（互为邻居做 smooth-min：水滴被选中玻璃拉出液颈再断开）
    lg::Material mat = ResolveMaterial();
    if (dark) {
        mat.tinted = true;
        mat.color = {1.0f, 1.0f, 1.0f, 0.08f};
    }
    GlassShape lens{}, drop{};
    const bool has_lens = selected_ >= 0 && lw_.x > 1.0f;
    if (has_lens) {
        const lg::Rect r = LensRect();
        lens = {r, r.h * 0.5f};
    }
    const bool has_drop = drop_.alive;
    if (has_drop) {
        const float s = kit::Saturate(drop_.s.x);
        const lg::Rect f = drop_.from;
        const float hh0 = f.h * 0.5f, hw0 = f.w * 0.5f;
        // 先收成圆（宽比高收得快），再整体缩没。
        const float hh = hh0 * (0.35f + 0.65f * s);
        const float hw = std::max(hh, hh0 * s + (hw0 - hh0) * s * s * s);
        drop = {CenterRect(f.x + f.w * 0.5f, f.y + f.h * 0.5f, hw, hh), hh};
    }
    // + 珠也参与：它滑过关掉留下的水滴时一起融合。
    GlassShape addg{};
    if (show_add_) {
        const float g0 = std::max(0.0f, add_grow_.x);
        const lg::Rect r0 = AddRect();
        const float rad = kAddD * 0.5f * (1.0f + 0.16f * g0);
        addg = {CenterRect(r0.x + r0.w * 0.5f, r0.y + r0.h * 0.5f, rad, rad), rad};
    }
    auto paint = [&](const GlassShape& shape, const GlassShape* other, int count, float alpha, float rest) {
        GlassPaint g;
        g.shape = shape;
        g.material = mat;
        g.rest_height = rest;
        g.dark = dark;
        g.surface = p.stage;
        g.alpha = alpha;
        if (other && count > 0) {
            g.neighbors = other;
            g.neighbor_count = count;
            g.smooth_k = kFuse;
        }
        if (!PaintGlass(painter, *this, g))
            painter.FillRoundedRect(shape.rect, shape.radius, dark ? lg::Color{1, 1, 1, 0.1f * alpha} : lg::Color{1, 1, 1, 0.7f * alpha});
    };
    const float drop_a = std::min(1.0f, drop_.s.x * 2.5f);
    if (has_drop) {
        GlassShape nb[2];
        int n = 0;
        if (has_lens) nb[n++] = lens;
        if (show_add_) nb[n++] = addg;
        paint(drop, nb, n, drop_a, kH);
    }
    if (has_lens) paint(lens, has_drop ? &drop : nullptr, has_drop ? 1 : 0, 1.0f, kH);

    // 3. 标签内容
    const float active_a = 0.92f, idle_a = dark ? 0.6f : 0.58f;
    for (int i = 0; i < Count(); ++i) {
        Tab& t = tabs_[static_cast<size_t>(i)];
        const lg::Rect r = TabRect(i);
        if (r.w < 8.0f) continue;
        const float op = kit::Saturate(t.op.x);
        const bool sel = i == selected_;
        const lg::Color ink = WithA(p.foreground, (sel ? active_a : idle_a + 0.22f * kit::Saturate(t.hv.x)) * op);
        const float cxv = kit::Saturate(t.cx.x);
        const lg::Rect c = CloseRect(i);
        // 内容区：给右槽让位（挤窄时标题被裁）。
        const float right = c.x - kSlotGap;
        painter.PushClip({r.x + 2.0f, r.y, std::max(0.0f, right - r.x - 2.0f), r.h});
        float x = r.x + kPadX;
        if (!t.image.Empty()) {
            t.image.Draw(painter, {x, std::round(r.y + (r.h - kImage) * 0.5f), kImage, kImage});
            x += kImage + kGap;
        } else if (t.icon != lg::Icon::None) {
            DrawIcon(painter, t.icon, {x, std::round(r.y + (r.h - kIcon) * 0.5f), kIcon, kIcon}, WithA(ink, sel ? 1.0f : 0.9f));
            x += kIcon + kGap;
        }
        const lg::Point o{std::round(x), std::round(r.y + (r.h - t.run.Size().h) * 0.5f)};
        t.run.Prepare(painter, o, ink, p.stage);
        t.run.Draw(painter, o, ink, p.stage);
        painter.PopClip();
        // 右侧槽：× / 未保存圆点
        const float xb = std::max(0.0f, t.xb.x);
        if (xb > 0.01f) {
            // × 下的小玻璃珠（悬停鼓起）
            const float rad = kCloseD * 0.5f * (0.75f + 0.25f * xb);
            const lg::Rect br = CenterRect(c.x + c.w * 0.5f, c.y + c.h * 0.5f, rad, rad);
            GlassPaint g;
            g.shape = {br, rad};
            g.material = mat;
            if (!dark) {
                g.material.tinted = true;
                g.material.color = {0.0f, 0.0f, 0.0f, 0.06f};
            }
            g.rest_height = kCloseD;
            g.dark = dark;
            g.surface = p.stage;
            g.alpha = std::min(1.0f, xb);
            if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(br, rad, WithA(p.foreground, 0.08f * xb));
        }
        const bool dot = t.modified && cxv < 0.5f;
        if (dot || (t.modified && i != selected_ && kit::Saturate(t.hv.x) < 0.5f)) {
            const float d = 7.0f;
            painter.FillRoundedRect(CenterRect(c.x + c.w * 0.5f, c.y + c.h * 0.5f, d * 0.5f, d * 0.5f), d * 0.5f,
                                    WithA(p.foreground, (sel ? 0.7f : 0.5f) * op));
        } else if (cxv > 0.01f) {
            const float is = 10.0f;
            DrawIcon(painter, lg::Icon::KitClose, CenterRect(c.x + c.w * 0.5f, c.y + c.h * 0.5f, is * 0.5f, is * 0.5f),
                     WithA(p.foreground, (0.45f + 0.4f * kit::Saturate(xb)) * cxv * op));
        }
    }

    // 4. 新建珠
    if (show_add_) {
        const lg::Rect r = addg.rect;
        const float rad = addg.radius;
        paint(addg, has_drop ? &drop : nullptr, has_drop ? 1 : 0, 1.0f, kAddD);
        DrawIcon(painter, lg::Icon::KitPlus, CenterRect(r.x + r.w * 0.5f, r.y + r.h * 0.5f, 6.0f * rad / (kAddD * 0.5f), 6.0f * rad / (kAddD * 0.5f)),
                 WithA(p.foreground, dark ? 0.8f : 0.72f));
    }
    painter.PopClip();
    // 焦点环落在目标标签上（不跟着流动中鼓起的玻璃晃）。
    if (FocusVisible() && selected_ >= 0) {
        const Tab& t = tabs_[static_cast<size_t>(selected_)];
        DrawFocusRing(painter, {a.x + t.tx, a.y + (a.h - kH) * 0.5f, t.tw, kH}, kH * 0.5f, 1.0f);
    }
}

}  // namespace lg
