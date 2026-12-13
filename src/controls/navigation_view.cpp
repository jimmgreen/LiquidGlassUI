// navigation_view.cpp —— 导航窗格：面玻璃 + 汉堡钮收展（宽度弹簧）+ 选中行下的清透凸起玻璃垫
//                        + 左缘强调色液珠（前头 / 尾巴 / 液柱）+ 悬停霜 + 角标。
#include "lg/NavigationView.h"
#include "lg/Type.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnter = 0x0D, kVkSpace = 0x20, kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26,
                   kVkRight = 0x27, kVkDown = 0x28;
constexpr float kCompact = 56.0f;   // 收起宽
constexpr float kPad = 8.0f;        // 窗格内边距
constexpr float kRowH = 40.0f, kRowGap = 2.0f, kSectionH = 30.0f, kTopH = 40.0f, kIcon = 18.0f;
constexpr float kRadius = 20.0f;
constexpr kit::SpringParam kOpen{14.0f, 0.86f};      // 收展
constexpr kit::SpringParam kPadSlide{17.0f, 0.62f};  // 选中垫滑动（欠阻尼）
constexpr kit::SpringParam kHead{19.0f, 0.62f};
constexpr kit::SpringParam kTail{8.5f, 0.92f};
constexpr kit::SpringParam kHover{20.0f, 0.8f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
}  // namespace

// ---- 内容 ----
int NavigationView::Item(lg::Icon icon, std::wstring_view label) {
    Row r;
    r.icon = icon;
    r.label = std::wstring(label);
    rows_.push_back(std::move(r));
    if (selected_ < 0) selected_ = Count() - 1;
    laid_h_ = -1.0f;
    RelayoutParent();
    return Count() - 1;
}

int NavigationView::FooterItem(lg::Icon icon, std::wstring_view label) {
    const int i = Item(icon, label);
    rows_[static_cast<size_t>(i)].footer = true;
    if (selected_ == i && i > 0) {
        // 底部项不抢默认选中：有普通项时选第一个普通项。
        for (int k = 0; k < Count(); ++k) {
            if (Selectable(k) && !rows_[static_cast<size_t>(k)].footer) { selected_ = k; break; }
        }
    }
    return i;
}

NavigationView& NavigationView::Section(std::wstring_view label) {
    Row r;
    r.section = true;
    r.label = std::wstring(label);
    rows_.push_back(std::move(r));
    laid_h_ = -1.0f;
    RelayoutParent();
    return *this;
}

NavigationView& NavigationView::Title(std::wstring_view title) {
    title_ = std::wstring(title);
    Invalidate();
    return *this;
}

NavigationView& NavigationView::Select(int index) {
    if (Selectable(index)) Choose(index, false);
    return *this;
}

NavigationView& NavigationView::Expanded(bool expanded) {
    SetExpanded(expanded, false);
    return *this;
}

NavigationView& NavigationView::ExpandedWidth(float width) {
    expanded_w_ = std::max(kCompact + 80.0f, width);
    RelayoutParent();
    return *this;
}

NavigationView& NavigationView::Height(float height) {
    height_ = std::max(0.0f, height);
    laid_h_ = -1.0f;
    RelayoutParent();
    return *this;
}

NavigationView& NavigationView::SetBadge(int index, int count) {
    if (index >= 0 && index < Count()) {
        rows_[static_cast<size_t>(index)].badge = std::max(0, count);
        Invalidate();
    }
    return *this;
}

NavigationView& NavigationView::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

std::wstring NavigationView::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return title_.empty() ? L"Navigation" : title_;
}

std::wstring NavigationView::AutomationItemName(int i) const {
    if (i < 0 || i >= Count()) return {};
    return rows_[static_cast<size_t>(i)].label;
}

bool NavigationView::AutomationSelectIndex(int i) {
    if (!Selectable(i)) return false;
    Choose(i, true);
    return true;
}

// ---- 行为 ----
bool NavigationView::Selectable(int i) const noexcept {
    return i >= 0 && i < Count() && !rows_[static_cast<size_t>(i)].section;
}

void NavigationView::Choose(int i, bool notify) {
    if (!Selectable(i)) return;
    const bool changed = i != selected_;
    selected_ = i;
    Animate();
    Invalidate();
    if (changed) {
        NotifyAutomation(rt::AutomationChange::Selection);
        if (notify && select_) select_(selected_);
    }
}

void NavigationView::SetExpanded(bool expanded, bool notify) {
    if (expanded == expanded_) return;
    expanded_ = expanded;
    if (MotionScale() <= 0.0f) open_.Snap(expanded ? 1.0f : 0.0f);
    Animate();
    RelayoutParent();
    if (notify && toggle_) toggle_(expanded_);
}

// ---- 几何 ----
float NavigationView::Width() const noexcept {
    const float k = std::clamp(open_.x, -0.05f, 1.05f);
    return kCompact + (expanded_w_ - kCompact) * k;
}

float NavigationView::NaturalHeight() const noexcept {
    float main = 0.0f, foot = 0.0f;
    for (const Row& r : rows_) {
        const float h = (r.section ? kSectionH : kRowH) + kRowGap;
        (r.footer ? foot : main) += h;
    }
    return kPad + kTopH + 8.0f + main + (foot > 0.0f ? 16.0f + foot : 0.0f) + kPad;
}

lg::Size NavigationView::Measure(lg::Size available, const lg::Theme&) {
    float w = Width();
    if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, available.w);
    // 高：给了 Height 就用它（至少放得下内容），否则按内容；不随可用高拉伸（底部项靠 Height 钉到底）
    const float h = height_ > 0.0f ? std::max(height_, NaturalHeight()) : NaturalHeight();
    return {w, h};
}

void NavigationView::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    laid_h_ = -1.0f;
    Lay();
}

void NavigationView::Lay() {
    const float h = absolute_.h;
    if (h == laid_h_) return;
    laid_h_ = h;
    float y = kPad + kTopH + 8.0f;
    for (Row& r : rows_) {
        if (r.footer) continue;
        r.h = r.section ? kSectionH : kRowH;
        r.y = y;
        y += r.h + kRowGap;
    }
    // 底部项：从底往上排
    float foot = 0.0f;
    for (const Row& r : rows_) {
        if (r.footer) foot += kRowH + kRowGap;
    }
    float fy = std::max(y + 16.0f, h - kPad - foot + kRowGap);
    for (Row& r : rows_) {
        if (!r.footer) continue;
        r.h = kRowH;
        r.y = fy;
        fy += kRowH + kRowGap;
    }
}

lg::Rect NavigationView::RowRect(int i) const {
    const Row& r = rows_[static_cast<size_t>(i)];
    return {kPad, r.y, std::max(kRowH, Width() - kPad * 2.0f), r.h};
}

lg::Rect NavigationView::ToggleRect() const { return {kPad, kPad, kRowH, kTopH}; }

int NavigationView::HitRow(lg::Point local) const {
    if (local.x < 0.0f || local.x > Width()) return -1;
    const lg::Rect t = ToggleRect();
    if (local.y >= t.y && local.y <= t.Bottom() && local.x <= t.Right() + 4.0f) return kToggle;
    for (int i = 0; i < Count(); ++i) {
        if (!Selectable(i)) continue;
        const lg::Rect b = RowRect(i);
        if (local.y >= b.y - kRowGap * 0.5f && local.y <= b.Bottom() + kRowGap * 0.5f) return i;
    }
    return -1;
}

lg::CursorShape NavigationView::CursorAt(lg::Point local) const {
    return HitRow(local) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 指针 / 键盘 ----
void NavigationView::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_ = HitRow(local);
    if (down_ < 0) return;
    const lg::Rect b = down_ == kToggle ? ToggleRect() : RowRect(down_);
    BeginPress(local, {absolute_.x + b.x, absolute_.y + b.y, b.w, b.h}, false);
    Animate();
}

void NavigationView::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    Animate();
    if (was < 0 || HitRow(local) != was) return;
    if (was == kToggle) SetExpanded(!expanded_, true);
    else Choose(was, true);
}

void NavigationView::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = HitRow(local);
    if (h != hot_) {
        hot_ = h;
        // 收起时文字看不见：悬停项的名字走提示
        std::wstring tip;
        if (hot_ == kToggle) tip = expanded_ ? L"Collapse" : L"Expand";
        else if (hot_ >= 0 && open_.x < 0.5f) tip = rows_[static_cast<size_t>(hot_)].label;
        ToolTip(tip);
        Animate();
    }
}

void NavigationView::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = down_ = -1;
    if (pressed_) EndPress();
    Animate();
}

bool NavigationView::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    std::vector<int> order;
    for (int i = 0; i < Count(); ++i) {
        if (Selectable(i) && !rows_[static_cast<size_t>(i)].footer) order.push_back(i);
    }
    for (int i = 0; i < Count(); ++i) {
        if (Selectable(i) && rows_[static_cast<size_t>(i)].footer) order.push_back(i);
    }
    switch (vk) {
    case kVkLeft: SetExpanded(false, true); return true;
    case kVkRight: SetExpanded(true, true); return true;
    case kVkEnter:
    case kVkSpace: return selected_ >= 0;
    default: break;
    }
    if (order.empty()) return false;
    auto pos = std::find(order.begin(), order.end(), selected_);
    int k = pos == order.end() ? -1 : static_cast<int>(pos - order.begin());
    const int last = static_cast<int>(order.size()) - 1;
    switch (vk) {
    case kVkUp: k = k < 0 ? 0 : std::max(0, k - 1); break;
    case kVkDown: k = k < 0 ? 0 : std::min(last, k + 1); break;
    case kVkHome: k = 0; break;
    case kVkEnd: k = last; break;
    default: return false;
    }
    Choose(order[static_cast<size_t>(k)], true);
    return true;
}

bool NavigationView::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const float ow = Width();
    if (still) open_.Snap(expanded_ ? 1.0f : 0.0f);
    else moving = open_.Step(expanded_ ? 1.0f : 0.0f, kOpen, dt) || moving;
    if (std::fabs(Width() - ow) > 0.01f) RelayoutParent();   // 宽度在走：父级跟着重排（只在动画期间）
    Lay();
    if (Selectable(selected_)) {
        const lg::Rect b = RowRect(selected_);
        const float cy = b.y + b.h * 0.5f;
        if (!placed_ || still) {
            pad_y_.Snap(cy);
            head_.Snap(cy);
            tail_.Snap(cy);
            placed_ = true;
        } else {
            moving = pad_y_.Step(cy, kPadSlide, dt) || moving;
            moving = head_.Step(cy, kHead, dt) || moving;
            moving = tail_.Step(cy, kTail, dt) || moving;
        }
    }
    const int target = down_ >= 0 && down_ != kToggle ? down_ : (hot_ != kToggle ? hot_ : -1);
    const bool show = target >= 0 && target != selected_;
    if (target >= 0) {
        const lg::Rect b = RowRect(target);
        const float cy = b.y + b.h * 0.5f;
        if (ha_.x < 0.02f || still) hy_.Snap(cy);
        else moving = hy_.Step(cy, kHover, dt) || moving;
    }
    if (still) ha_.Snap(show ? 1.0f : 0.0f);
    else moving = ha_.Step(show ? 1.0f : 0.0f, kit::kPress, dt) || moving;
    return moving;
}

// ---- 绘制 ----
void NavigationView::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }
void NavigationView::Draw(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

void NavigationView::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    Lay();
    const lg::PageColors p = Page(theme);
    const bool dark = p.dark;
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const float w = absolute_.w > 0.0f ? std::min(Width(), absolute_.w) : Width();
    const lg::Rect pane{absolute_.x, absolute_.y, w, absolute_.h};
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color back = dark ? lg::Color{0.12f, 0.12f, 0.12f, 1.0f} : lg::Color{0.97f, 0.97f, 0.97f, 1.0f};
    lg::Color ink = p.foreground;
    ink.a *= dark ? 0.86f : 0.8f;
    lg::Color muted = p.foreground;
    muted.a *= dark ? 0.46f : 0.5f;
    const float open = kit::Saturate(open_.x);
    // 文字跟着宽度淡出：收到一半之前就看不见了，展开的后半程才浮现
    const float text_a = kit::Smooth(0.35f, 0.9f, open) * alpha;
    const float text_x = absolute_.x + kPad + 12.0f + kIcon + 14.0f;

    // 初次就位（第一帧还没跑过时钟）
    if (!placed_ && Selectable(selected_)) {
        const lg::Rect b = RowRect(selected_);
        const float cy = b.y + b.h * 0.5f;
        pad_y_.Snap(cy);
        head_.Snap(cy);
        tail_.Snap(cy);
        placed_ = true;
    }

    // 文字：Prepare 与 Draw 同参数
    auto label_at = [&](Row& r) {
        r.run.Set(r.label, r.section ? 11.5f : 13.5f, r.section ? type::kSemibold : type::kMedium);
        const float y = absolute_.y + r.y + (r.section ? r.h - r.run.Size().h - 4.0f : (r.h - r.run.Size().h) * 0.5f);
        return lg::Point{std::round(r.section ? absolute_.x + kPad + 12.0f : text_x), std::round(y)};
    };
    auto badge_text = [&](Row& r) {
        r.badge_run.Set(r.badge > 99 ? std::wstring(L"99+") : std::to_wstring(r.badge), 11.0f, type::kSemibold);
    };
    auto badge_rect = [&](const Row& r) {
        const float bw = std::max(20.0f, r.badge_run.Size().w + 12.0f);
        return lg::Rect{pane.Right() - kPad - 10.0f - bw, absolute_.y + r.y + (r.h - 20.0f) * 0.5f, bw, 20.0f};
    };
    auto title_at = [&]() {
        title_run_.Set(title_, 15.0f, type::kSemibold);
        return lg::Point{std::round(absolute_.x + kPad + kRowH + 8.0f),
                         std::round(absolute_.y + kPad + (kTopH - title_run_.Size().h) * 0.5f)};
    };

    if (prepare) {
        painter.PushClip(pane);
        if (!title_.empty()) title_run_.Prepare(painter, title_at(), Fade(p.foreground, text_a), back);
        for (int i = 0; i < Count(); ++i) {
            Row& r = rows_[static_cast<size_t>(i)];
            if (r.label.empty()) continue;
            const lg::Color c = r.section ? muted : (i == selected_ ? p.foreground : ink);
            r.run.Prepare(painter, label_at(r), Fade(c, text_a), back);
            if (r.badge > 0) {
                badge_text(r);
                r.badge_run.Prepare(painter, r.badge_run.CenterIn(badge_rect(r)), Fade({1, 1, 1, 1}, text_a), accent);
            }
        }
        painter.PopClip();
        return;
    }

    // 面玻璃
    DrawBoxShadow(painter, pane, kRadius, 4.0f, 18.0f, {0.0f, 0.0f, 0.0f, dark ? 0.34f : 0.10f});
    pane::Paint(painter, *this, pane, kRadius, alpha, dark, p.stage, HostMaterial(*this), 48.0f);

    painter.PushClip(pane);
    const float row_w = std::max(kRowH, w - kPad * 2.0f);

    // 悬停霜：很淡，按下略收
    const float ha = kit::Saturate(ha_.x);
    if (ha > 0.01f) {
        const float s = 1.0f - 0.03f * kit::Saturate(press_.x);
        const lg::Rect hb = CenterRect(absolute_.x + kPad + row_w * 0.5f, absolute_.y + hy_.x, row_w * 0.5f * s,
                                       kRowH * 0.5f * s);
        // 浅色面玻璃本身就白：霜用一点墨色压出来，再沿圆角补一道内凹高光，才读得出是一层
        painter.FillRoundedRect(hb, 12.0f, dark ? lg::Color{1, 1, 1, 0.055f * ha * alpha}
                                                : lg::Color{0.10f, 0.14f, 0.24f, 0.055f * ha * alpha});
        painter.DrawInnerLight(hb, 12.0f, dark ? lg::Color{1, 1, 1, 0.05f * ha * alpha} : lg::Color{1, 1, 1, 0.7f * ha * alpha},
                               {0, 0, 0, 0});
    }

    // 选中垫：清透凸起玻璃，欠阻尼滑到选中行
    if (Selectable(selected_)) {
        const float stretch = std::min(0.10f, std::fabs(pad_y_.v) * 0.00012f);
        const lg::Rect pb = CenterRect(absolute_.x + kPad + row_w * 0.5f, absolute_.y + pad_y_.x,
                                       row_w * 0.5f * (1.0f - stretch * 0.3f), kRowH * 0.5f * (1.0f + stretch));
        GlassPaint g;
        g.shape = {pb, 12.0f};
        g.material = ResolveMaterial();
        g.material.tinted = true;
        g.material.color = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.10f} : lg::Color{1.0f, 1.0f, 1.0f, 0.55f};
        g.rest_height = kRowH;
        g.press = down_ == selected_ ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = p.stage;
        g.alpha = alpha;
        if (!PaintGlass(painter, *this, g)) {
            painter.FillRoundedRect(pb, 12.0f, dark ? lg::Color{1, 1, 1, 0.1f} : lg::Color{1, 1, 1, 0.7f});
        }

        // 左缘强调色液珠：前头 + 尾巴，中间拉成液柱，远了断开（与 Calendar / Toolbar 同一套）
        const float bx = absolute_.x + kPad + 5.0f;
        const float ty = absolute_.y + tail_.x;
        const float hyv = absolute_.y + head_.x;
        const float gap = std::fabs(hyv - ty);
        const float sep = kit::Smooth(0.0f, kRowH * 2.5f, gap);
        const float st = std::min(0.5f, std::fabs(head_.v) * 0.0009f);
        const float hl = 8.0f * (1.0f + st) * (1.0f - 0.25f * sep);   // 前头半长
        const float hw = 1.75f / std::sqrt(1.0f + st);
        const lg::Rect head = CenterRect(bx, hyv, hw, hl);
        const float tl = std::max(1.6f, 8.0f * (1.0f - sep));
        const float tw = 1.75f * (1.0f - 0.3f * sep);
        const lg::Rect tail = CenterRect(bx, ty, tw, tl);
        painter.FillRoundedRect(head, hw, Fade(accent, alpha));
        if (gap > 0.5f) {
            painter.FillRoundedRect(tail, tw, Fade(accent, alpha));
            if (sep < 0.98f) {
                const float neck = 1.5f * (1.0f - sep);
                const lg::Rect n{bx - neck, std::min(hyv, ty), neck * 2.0f, gap};
                painter.FillRoundedRect(n, neck, Fade(accent, alpha));
            }
        }
        // 液珠的一点光晕：贴着行面晕开
        painter.FillRoundedRectRadial(CenterRect(bx + 2.0f, hyv, 10.0f, hl + 6.0f), 10.0f, {bx, hyv}, 14.0f,
                                      Fade(accent, 0.22f * alpha), Fade(accent, 0.0f), 0.1f);
    }

    // 汉堡钮
    {
        const lg::Rect t = ToggleRect().Offset(absolute_.x, absolute_.y);
        if (hot_ == kToggle || down_ == kToggle) {
            const float s = down_ == kToggle ? 1.0f - 0.05f * kit::Saturate(press_.x) : 1.0f;
            const lg::Rect tb = CenterRect(t.x + t.w * 0.5f, t.y + t.h * 0.5f, t.w * 0.5f * s, t.h * 0.5f * s);
            painter.FillRoundedRect(tb, 12.0f, dark ? lg::Color{1, 1, 1, 0.06f * alpha} : lg::Color{0.10f, 0.14f, 0.24f, 0.06f * alpha});
        }
        DrawIcon(painter, lg::Icon::Menu01,
                 {std::round(t.x + (t.w - kIcon) * 0.5f), std::round(t.y + (t.h - kIcon) * 0.5f), kIcon, kIcon},
                 Fade(ink, alpha));
        if (!title_.empty()) title_run_.Draw(painter, title_at(), Fade(p.foreground, text_a), back);
    }

    // 行：图标、文字、小标题刻痕、角标
    const lg::Color shade = dark ? lg::Color{0.0f, 0.0f, 0.0f, 0.5f} : lg::Color{0.0f, 0.0f, 0.0f, 0.10f};
    const lg::Color hi = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.08f} : lg::Color{1.0f, 1.0f, 1.0f, 0.85f};
    bool footer_line = false;
    for (int i = 0; i < Count(); ++i) {
        Row& r = rows_[static_cast<size_t>(i)];
        const float y = absolute_.y + r.y;
        if (r.footer && !footer_line) {
            // 底部组上方一道刻痕
            footer_line = true;
            const float ly = std::round(y - 9.0f);
            const lg::Rect g1{absolute_.x + kPad + 10.0f, ly, row_w - 20.0f, 1.0f};
            painter.FillRect(g1, Fade(shade, alpha));
            painter.FillRect({g1.x, ly + 1.0f, g1.w, 1.0f}, Fade(hi, alpha));
        }
        if (r.section) {
            if (!r.label.empty()) r.run.Draw(painter, label_at(r), Fade(muted, text_a), back);
            // 收起时小标题变成一道短刻痕
            const float la = (1.0f - kit::Smooth(0.0f, 0.5f, open)) * alpha;
            if (la > 0.01f) {
                const float ly = std::round(y + r.h * 0.5f + 2.0f);
                const lg::Rect g1{absolute_.x + kPad + 10.0f, ly, kRowH - 20.0f, 1.0f};
                painter.FillRect(g1, Fade(shade, la));
                painter.FillRect({g1.x, ly + 1.0f, g1.w, 1.0f}, Fade(hi, la));
            }
            continue;
        }
        const bool sel = i == selected_;
        const lg::Color ic = sel ? accent : ink;
        const lg::Rect irect{std::round(absolute_.x + kPad + 12.0f + 0.5f), std::round(y + (r.h - kIcon) * 0.5f), kIcon, kIcon};
        DrawIcon(painter, r.icon, irect, Fade(ic, alpha));
        if (!r.label.empty()) r.run.Draw(painter, label_at(r), Fade(sel ? p.foreground : ink, text_a), back);
        if (r.badge > 0) {
            badge_text(r);
            if (text_a > 0.01f) {
                const lg::Rect bb = badge_rect(r);
                painter.FillRoundedRect(bb, 10.0f, Fade(accent, text_a));
                painter.DrawInnerLight(bb, 10.0f, Fade({1, 1, 1, 1}, 0.35f * text_a), Fade({0, 0, 0, 1}, 0.12f * text_a));
                r.badge_run.Draw(painter, r.badge_run.CenterIn(bb), Fade({1, 1, 1, 1}, text_a), accent);
            }
            // 收起：图标右上角一颗小点
            const float da = (1.0f - kit::Smooth(0.2f, 0.7f, open)) * alpha;
            if (da > 0.01f) {
                const lg::Point d{irect.Right() + 1.0f, irect.y + 1.0f};
                painter.FillRoundedRect(CenterRect(d.x, d.y, 4.5f, 4.5f), 4.5f, Fade(dark ? back : lg::Color{1, 1, 1, 1}, da));
                painter.FillRoundedRect(CenterRect(d.x, d.y, 3.25f, 3.25f), 3.25f, Fade(accent, da));
            }
        }
    }
    painter.PopClip();

    if (FocusVisible() && Selectable(selected_)) {
        const lg::Rect b = RowRect(selected_).Offset(absolute_.x, absolute_.y);
        DrawFocusRing(painter, b, 12.0f, 1.0f);
    }
}

}  // namespace lg
