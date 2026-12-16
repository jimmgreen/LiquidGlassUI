// segmented.cpp —— 玻璃分段选择器：单选时一滴玻璃前快后慢地“流”到新项；多选时每个选中项各一滴，相邻的融成一块。
#include "lg/Segmented.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkReturn = 0x0D, kVkSpace = 0x20, kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26,
                   kVkRight = 0x27, kVkDown = 0x28;
constexpr float kMargin = 4.0f;                    // 轨道外：玻璃膨胀的余量
constexpr float kTextPad = 16.0f;
constexpr kit::SpringParam kLead{24.0f, 0.82f};    // 前沿：先到
constexpr kit::SpringParam kTrail{12.0f, 0.9f};    // 后沿：后到 → 液滴先伸长再收尾
constexpr kit::SpringParam kGrowOn{15.0f, 0.68f};
constexpr kit::SpringParam kGrowOff{20.0f, 1.0f};
constexpr float kPressGrow = 0.06f;                // 按住时液滴鼓起

float Clamp01(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }
}  // namespace

Segmented::Segmented(std::initializer_list<std::wstring_view> items, int selected) {
    for (auto t : items) Item(t);
    Select(selected);
}

Segmented& Segmented::Item(std::wstring_view text, lg::Icon icon) {
    Entry e;
    e.text = std::wstring(text);
    e.icon = icon;
    items_.push_back(std::move(e));
    placed_ = false;
    RelayoutParent();
    return *this;
}

Segmented& Segmented::IconItem(lg::Icon icon, std::wstring_view name) {
    Entry e;
    e.text = std::wstring(name);
    e.icon = icon;
    e.icon_only = true;
    items_.push_back(std::move(e));
    placed_ = false;
    RelayoutParent();
    return *this;
}

Segmented& Segmented::Multiple(bool multiple) {
    multiple_ = multiple;
    if (multiple_ && !items_.empty()) {
        bool any = false;
        for (const auto& e : items_) any = any || e.on;
        if (!any && selected_ >= 0 && selected_ < static_cast<int>(items_.size())) {
            items_[static_cast<size_t>(selected_)].on = true;
            items_[static_cast<size_t>(selected_)].grow.Snap(1.0f);
        }
    }
    Invalidate();
    return *this;
}

Segmented& Segmented::Select(int index) {
    if (items_.empty()) return *this;
    index = !multiple_ && index < 0 ? -1 : std::clamp(index, 0, static_cast<int>(items_.size()) - 1);
    selected_ = index;
    if (multiple_) {
        for (size_t i = 0; i < items_.size(); ++i) {
            items_[i].on = static_cast<int>(i) == index;
            items_[i].grow.Snap(items_[i].on ? 1.0f : 0.0f);
        }
    }
    placed_ = false;   // 程序设置：直接到位
    Invalidate();
    return *this;
}

Segmented& Segmented::Glide(int index) {
    if (multiple_ || items_.empty()) return Select(index);
    index = index < 0 ? -1 : std::clamp(index, 0, static_cast<int>(items_.size()) - 1);
    if (index == selected_) return *this;
    // 从“都不选”出来、或换成都不选：液滴直接在新位置（或消失），不从无处流过来。
    if (selected_ < 0 || index < 0 || MotionScale() <= 0.0f) placed_ = false;
    selected_ = index;
    Animate();
    Invalidate();
    return *this;
}

Segmented& Segmented::ItemWeight(int index, float weight) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return *this;
    items_[static_cast<size_t>(index)].weight = weight > 0.0f ? weight : 1.0f;
    RelayoutParent();
    return *this;
}

Segmented& Segmented::ItemEnabled(int index, bool enabled) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return *this;
    Entry& e = items_[static_cast<size_t>(index)];
    if (e.enabled == enabled) return *this;
    e.enabled = enabled;
    if (!enabled && hot_ == index) hot_ = -1;
    Invalidate();
    return *this;
}

Segmented& Segmented::ItemInk(int index, lg::Color ink) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return *this;
    items_[static_cast<size_t>(index)].ink = ink;
    Invalidate();
    return *this;
}

Segmented& Segmented::ItemBadge(int index, std::wstring_view text, lg::Color tint) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return *this;
    Entry& e = items_[static_cast<size_t>(index)];
    if (e.badge == text && e.badge_tint.r == tint.r && e.badge_tint.g == tint.g && e.badge_tint.b == tint.b &&
        e.badge_tint.a == tint.a)
        return *this;
    e.badge.assign(text);
    e.badge_tint = tint;
    RelayoutParent();
    Invalidate();
    return *this;
}

float Segmented::BadgeW(const Entry& e) {
    if (e.badge.empty() || e.icon_only) return 0.0f;
    return 6.0f + std::max(18.0f, e.badge_run.Size().w + 10.0f);
}

int Segmented::StepEnabled(int from, int step) const {
    const int n = static_cast<int>(items_.size());
    for (int i = from + step; i >= 0 && i < n; i += step)
        if (items_[static_cast<size_t>(i)].enabled) return i;
    return from;
}

Segmented& Segmented::Toggle(int index, bool on) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return *this;
    items_[static_cast<size_t>(index)].on = on;
    Animate();
    Invalidate();
    return *this;
}

bool Segmented::IsOn(int index) const noexcept {
    if (index < 0 || index >= static_cast<int>(items_.size())) return false;
    return multiple_ ? items_[static_cast<size_t>(index)].on : index == selected_;
}

Segmented& Segmented::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

Segmented& Segmented::Clear() {
    items_.clear();
    selected_ = 0;
    hot_ = down_ = focus_ = -1;
    placed_ = false;
    RelayoutParent();
    return *this;
}

Segmented& Segmented::LabelSize(float px) {
    if (label_size_ != px) {
        label_size_ = px;
        RelayoutParent();
    }
    return *this;
}

Segmented& Segmented::FillWidth(bool fill) {
    fill_ = fill;
    RelayoutParent();
    return *this;
}

std::wstring Segmented::AutomationItemName(int i) const {
    if (i < 0 || i >= static_cast<int>(items_.size())) return {};
    return items_[static_cast<size_t>(i)].text;
}

float Segmented::ItemH() const noexcept {
    return size_ == GlassSize::Small ? 26.0f : (size_ == GlassSize::Large || size_ == GlassSize::XLarge ? 38.0f : 30.0f);
}

lg::Size Segmented::Measure(lg::Size available, const lg::Theme&) {
    const float h = ItemH();
    const float font = label_size_ > 0.0f ? label_size_ : h >= 38.0f ? type::kBody : type::kCaption;
    const float is = h >= 38.0f ? 16.0f : 14.0f;
    // 每单位权重的宽：最挤的那一项说了算。
    float unit = 0.0f, total = 0.0f;
    for (auto& e : items_) {
        e.run.Set(e.icon_only ? std::wstring_view{} : std::wstring_view(e.text), font, 500);
        e.badge_run.Set(e.badge, std::max(9.0f, font - 1.5f), 600);
        const float content = e.icon_only ? is : (e.icon != lg::Icon::None ? is + 6.0f : 0.0f) + e.run.Size().w + BadgeW(e);
        unit = std::max(unit, std::max(h, e.icon_only ? h : content + kTextPad * 2.0f) / e.weight);
        total += e.weight;
    }
    natural_w_ = unit * total + Pad() * 2.0f + kMargin * 2.0f;
    float w = natural_w_;
    if (fill_ && available.w > 0.0f && available.w < 1e6f) w = std::max(w, available.w);
    return {w, h + Pad() * 2.0f + kMargin * 2.0f};
}

void Segmented::Arrange(const lg::Rect& absolute) {
    GlassOf::Arrange(absolute);
    Layout();
}

void Segmented::Layout() {
    if (items_.empty()) return;
    const float inner = std::max(0.0f, absolute_.w - kMargin * 2.0f - Pad() * 2.0f);
    float total = 0.0f;
    for (const auto& e : items_) total += e.weight;
    float x = kMargin + Pad();
    for (auto& e : items_) {
        e.x = x;
        e.w = inner * e.weight / std::max(1e-3f, total);
        x += e.w;
    }
    const float cell = inner / static_cast<float>(items_.size());
    if (selected_ < 0 && !multiple_) {
        placed_ = false;   // 没有液滴；选中时直接出现在那一项
    } else if (!placed_ && cell > 0.0f) {
        const Entry& s = items_[static_cast<size_t>(std::clamp(selected_, 0, static_cast<int>(items_.size()) - 1))];
        lo_.Snap(s.x);
        hi_.Snap(s.x + s.w);
        placed_ = true;
    }
}

int Segmented::HitIndex(lg::Point local) const {
    if (local.y < kMargin - 2.0f || local.y > absolute_.h - kMargin + 2.0f) return -1;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Entry& e = items_[static_cast<size_t>(i)];
        if (local.x >= e.x && local.x < e.x + e.w) return e.enabled ? i : -1;
    }
    return -1;
}

void Segmented::Commit(int index) {
    if (index < 0 || index >= static_cast<int>(items_.size()) || index == selected_) return;
    if (selected_ < 0 || MotionScale() <= 0.0f) placed_ = false;   // 从“都不选”出来：液滴直接出现
    selected_ = index;
    Animate();
    Invalidate();
    if (change_) change_(selected_);
}

void Segmented::FlipItem(int index) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    Entry& e = items_[static_cast<size_t>(index)];
    e.on = !e.on;
    selected_ = index;
    Animate();
    Invalidate();
    if (toggle_) toggle_(index, e.on);
}

float Segmented::Coverage(size_t i) const {
    const Entry& e = items_[i];
    if (multiple_) return Clamp01(e.grow.x);
    if (selected_ < 0) return 0.0f;
    const float l = std::max(lo_.x, e.x), r = std::min(hi_.x, e.x + e.w);
    return Clamp01((r - l) / std::max(1.0f, e.w));
}

lg::Color Segmented::Ink(const lg::Theme& theme, float sel, const Entry* item) const {
    const bool dark = IsDarkTheme(theme);
    const lg::Color fg = dark ? lg::Color{1, 1, 1, 1} : neutral::k900;
    const lg::Color mu = dark ? neutral::k400 : neutral::k500;
    lg::Color c{kit::Lerp(mu.r, fg.r, sel), kit::Lerp(mu.g, fg.g, sel), kit::Lerp(mu.b, fg.b, sel), 1.0f};
    if (item && item->ink.a > 0.0f) c = {item->ink.r, item->ink.g, item->ink.b, 1.0f};   // 提示色不随液滴变
    if (!CanInteract() || (item && !item->enabled)) c.a = 0.4f;
    return c;
}

void Segmented::PaintLabels(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const float h = ItemH();
    const float is_text = h >= 38.0f ? 16.0f : 14.0f;
    const lg::Color back = Surface(theme);
    const float cy = absolute_.y + kMargin + Pad() + h * 0.5f;
    for (size_t i = 0; i < items_.size(); ++i) {
        Entry& e = items_[i];
        float sel = Coverage(i);
        if (static_cast<int>(i) == hot_ && CanInteract()) sel = std::max(sel, 0.45f);
        const lg::Color ink = Ink(theme, sel, &e);
        const bool icon = e.icon != lg::Icon::None;
        // 只有图标的方形分段：图标是这一格唯一的内容，取分段高的 60%（Medium 18），不是字旁的 14。
        const float is = e.icon_only ? std::round(h * 0.6f) : is_text;
        const float badge_w = BadgeW(e);
        const float content = e.icon_only ? is : (icon ? is + 6.0f : 0.0f) + e.run.Size().w + badge_w;
        const float x0 = absolute_.x + e.x + (e.w - content) * 0.5f;
        const lg::Point at{x0 + (icon ? is + 6.0f : 0.0f), cy - e.run.Size().h * 0.5f};
        // 计数小珠：字后 6 DIP，18 高的胶囊；有提示色时珠与数字都随它，否则随这一项的字色。
        const lg::Rect bead{at.x + e.run.Size().w + 6.0f, cy - 9.0f, badge_w - 6.0f, 18.0f};
        const lg::Color bead_ink = e.badge_tint.a > 0.0f ? lg::Color{e.badge_tint.r, e.badge_tint.g, e.badge_tint.b, ink.a} : ink;
        const lg::Point bead_at{bead.x + (bead.w - e.badge_run.Size().w) * 0.5f, cy - e.badge_run.Size().h * 0.5f};
        if (prepare) {
            if (!e.icon_only) e.run.Prepare(painter, at, ink, back);
            if (badge_w > 0.0f) e.badge_run.Prepare(painter, bead_at, bead_ink, back);
            continue;
        }
        if (icon) DrawIcon(painter, e.icon, {x0, cy - is * 0.5f, is, is}, ink);
        if (!e.icon_only) e.run.Draw(painter, at, ink, back);
        if (badge_w > 0.0f) {
            painter.FillRoundedRect(bead, 9.0f, {bead_ink.r, bead_ink.g, bead_ink.b, bead_ink.a * (e.badge_tint.a > 0.0f ? 0.16f : 0.10f)});
            e.badge_run.Draw(painter, bead_at, bead_ink, back);
        }
        if (FocusVisible() && static_cast<int>(i) == focus_) {
            DrawFocusRing(painter, {absolute_.x + e.x, cy - h * 0.5f, e.w, h}, h * 0.5f);
        }
    }
}

void Segmented::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    Layout();
    PaintLabels(painter, theme, true);
}

void Segmented::Draw(lg::Painter& painter, const lg::Theme& theme) {
    Layout();
    if (items_.empty()) return;
    const bool dark = IsDarkTheme(theme);
    const float h = ItemH();
    const lg::Rect track{absolute_.x + kMargin, absolute_.y + kMargin, absolute_.w - kMargin * 2.0f, h + Pad() * 2.0f};
    const lg::Color tc = dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{0, 0, 0, 0.05f};
    painter.FillRoundedRect(track, track.h * 0.5f, tc);
    const float top = track.y + Pad();
    const float alpha = CanInteract() ? 1.0f : 0.4f;


    // 收集要画的液滴。
    struct Drop {
        lg::Rect r;
        float a;
        float press;
    };
    std::vector<Drop> drops;
    if (!multiple_ && selected_ >= 0) {
        const float l = lo_.x, r = hi_.x;
        const float w = std::max(h * 0.6f, r - l);
        const float rest = items_[static_cast<size_t>(std::clamp(selected_, 0, static_cast<int>(items_.size()) - 1))].w;
        // 伸长时竖向收窄（体积守恒的感觉），最多收 18%。
        const float st = std::max(0.0f, w / std::max(1.0f, rest) - 1.0f);
        const float hk = 1.0f / std::sqrt(1.0f + std::min(st, 0.5f) * 0.9f);
        lg::Rect g{absolute_.x + l, top + h * (1.0f - hk) * 0.5f, w, h * hk};
        const bool on_sel = down_ == selected_ && pressed_;
        const float p = on_sel ? Clamp01(press_.x) : 0.0f;
        g = ScaleRect(g, 1.0f + kPressGrow * p, 1.0f + kPressGrow * 1.6f * p);
        drops.push_back({g, alpha, on_sel ? press_.x : 0.0f});
    } else if (multiple_) {
        for (size_t i = 0; i < items_.size(); ++i) {
            const Entry& e = items_[i];
            const float k = Clamp01(e.grow.x);
            if (k <= 0.01f) continue;
            // 水珠 → 铺满：宽从 0.55h 长到 cell+1，高从 0.55h 长到 h；相邻两滴铺满时搭上 1 DIP，按 COHESION 融成一整块。
            const float full = e.w + 1.0f;
            const float w = kit::Lerp(std::min(h, full) * 0.55f, full, k);
            const float hh = h * (0.55f + 0.45f * k);
            lg::Rect g = CenterRect(absolute_.x + e.x + e.w * 0.5f, top + h * 0.5f, w * 0.5f, hh * 0.5f);
            const bool on_it = down_ == static_cast<int>(i) && pressed_;
            const float p = on_it ? Clamp01(press_.x) : 0.0f;
            g = ScaleRect(g, 1.0f + kPressGrow * p, 1.0f + kPressGrow * 1.6f * p);
            drops.push_back({g, alpha * std::min(1.0f, k * 1.6f), on_it ? press_.x : 0.0f});
        }
    }
    if (multiple_ && drops.size() > 1) {
        // 搭在一起的液滴合成一块玻璃（一圈边光，不是几颗各自的边光）；还没碰上的靠 smooth-min 拉出颈部。
        std::vector<Drop> merged;
        for (const Drop& d : drops) {
            if (!merged.empty() && d.r.x <= merged.back().r.Right() + 0.5f) {
                Drop& m = merged.back();
                const float x0 = std::min(m.r.x, d.r.x), y0 = std::min(m.r.y, d.r.y);
                const float x1 = std::max(m.r.Right(), d.r.Right()), y1 = std::max(m.r.Bottom(), d.r.Bottom());
                m.r = {x0, y0, x1 - x0, y1 - y0};
                m.a = std::max(m.a, d.a);
                m.press = std::max(m.press, d.press);
            } else {
                merged.push_back(d);
            }
        }
        drops.swap(merged);
    }
    if (drops.empty()) {
        PaintLabels(painter, theme, false);
        return;
    }

    std::vector<GlassShape> nb;
    for (size_t i = 0; i < drops.size(); ++i) {
        nb.clear();
        // 最近的 4 个邻居（按 x 距离）参与融合。
        std::vector<std::pair<float, size_t>> order;
        for (size_t j = 0; j < drops.size(); ++j) {
            if (j == i) continue;
            const float d = std::fabs((drops[j].r.x + drops[j].r.w * 0.5f) - (drops[i].r.x + drops[i].r.w * 0.5f));
            order.push_back({d, j});
        }
        std::sort(order.begin(), order.end());
        for (size_t q = 0; q < order.size() && nb.size() < static_cast<size_t>(kMaxGlassNeighbors); ++q) {
            const Drop& d = drops[order[q].second];
            nb.push_back({d.r, d.r.h * 0.5f});
        }
        GlassPaint g;
        g.shape = {drops[i].r, drops[i].r.h * 0.5f};
        g.material = ResolveMaterial();
        // 暗页：清透玻璃默认盖黑，会像轨道上的洞；改盖 #404040（与 Tabs 暗色高亮一致）。
        if (dark) g.material.color = {0.25f, 0.25f, 0.25f, 1.0f};
        g.rest_height = h;
        g.press = drops[i].press;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = drops[i].a;
        g.neighbors = nb.empty() ? nullptr : nb.data();
        g.neighbor_count = static_cast<int>(nb.size());
        g.smooth_k = kit::CohesionSoftness(h);
        FillLight(g, drops[i].r, dark);
        PaintGlass(painter, *this, g);
    }
    // 字在玻璃上面（与 Button 一致），选中项的字色随液滴覆盖程度过渡。
    PaintLabels(painter, theme, false);
}

lg::CursorShape Segmented::CursorAt(lg::Point local) const {
    return HitIndex(local) >= 0 && CanInteract() ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void Segmented::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = CanInteract() ? HitIndex(local) : -1;
    if (h != hot_) {
        hot_ = h;
        Invalidate();
    }
}

void Segmented::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = -1;
    down_ = -1;
    if (pressed_) EndPress();
    Invalidate();
}

void Segmented::OnMouseDown(lg::Point local, uint32_t) {
    if (!CanInteract()) return;
    pointer_ = local;
    down_ = HitIndex(local);
    if (down_ < 0) return;
    focus_ = down_;
    const Entry& e = items_[static_cast<size_t>(down_)];
    const float h = ItemH();
    BeginPress(local, {absolute_.x + e.x, absolute_.y + kMargin + Pad(), e.w, h}, false);
    // 单选：按下就开始流过去（像 iOS），松开前已经在路上。
    if (!multiple_) Commit(down_);
}

void Segmented::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    if (multiple_ && was >= 0 && HitIndex(local) == was) FlipItem(was);
    Animate();
}

bool Segmented::OnKey(uint32_t vk) {
    if (!CanInteract() || items_.empty()) return false;
    const int n = static_cast<int>(items_.size());
    int cur = focus_ >= 0 ? focus_ : selected_;
    int next = cur;
    switch (vk) {
    case kVkLeft:
    case kVkUp: next = StepEnabled(cur, -1); break;
    case kVkRight:
    case kVkDown: next = StepEnabled(cur, 1); break;
    case kVkHome: next = StepEnabled(-1, 1); break;
    case kVkEnd: next = StepEnabled(n, -1); break;
    case kVkSpace:
    case kVkReturn:
        if (multiple_) {
            FlipItem(cur);
            focus_ = cur;
        }
        return true;
    default: return false;
    }
    focus_ = next;
    if (!multiple_) Commit(next);
    Invalidate();
    return true;
}

bool Segmented::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    if (items_.empty()) return moving;
    const bool still = MotionScale() <= 0.0f;
    if (!multiple_ && placed_ && selected_ >= 0) {
        const Entry& s = items_[static_cast<size_t>(std::clamp(selected_, 0, static_cast<int>(items_.size()) - 1))];
        const float tl = s.x, tr = s.x + s.w;
        if (still) {
            lo_.Snap(tl);
            hi_.Snap(tr);
        } else {
            // 往右走：右边是前沿（快），左边是后沿（慢）；往左反之。
            const bool right = tl > lo_.x + 0.5f;
            const bool left = tr < hi_.x - 0.5f;
            moving = lo_.Step(tl, right ? kTrail : kLead, dt) || moving;
            moving = hi_.Step(tr, left ? kTrail : kLead, dt) || moving;
            if (hi_.x < lo_.x + 1.0f) hi_.x = lo_.x + 1.0f;
        }
    }
    for (auto& e : items_) {
        const float t = multiple_ && e.on ? 1.0f : 0.0f;
        if (still || !multiple_) {
            e.grow.Snap(t);
        } else {
            moving = e.grow.Step(t, e.on ? kGrowOn : kGrowOff, dt) || moving;
            if (e.grow.x < 0.0f) e.grow.Snap(0.0f);
        }
    }
    return moving;
}

}  // namespace lg
