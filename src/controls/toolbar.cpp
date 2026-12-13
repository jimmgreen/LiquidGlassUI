// toolbar.cpp —— 工具条：面玻璃胶囊 + 悬停清透珠 + 开关的实色玻璃（相邻融合）+ 单选组的液珠 + 刻痕 + 溢出玻璃菜单。
#include "lg/Toolbar.h"
#include "lg/Type.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnter = 0x0D, kVkSpace = 0x20, kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkRight = 0x27;
constexpr int kOverflow = 1000;                       // 溢出钮的虚拟序号
constexpr float kPad = 4.0f, kGap = 2.0f, kSep = 13.0f, kIcon = 18.0f;
constexpr kit::SpringParam kBeadSlide{17.0f, 0.62f};  // 悬停珠在项之间滑动（欠阻尼）
constexpr kit::SpringParam kHead{19.0f, 0.62f};
constexpr kit::SpringParam kTail{8.5f, 0.92f};
constexpr kit::SpringParam kCondense{15.0f, 0.6f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
}  // namespace

// ---- 内容 ----
int Toolbar::Button(lg::Icon icon, std::wstring_view label, std::function<void()> fn, std::wstring_view tooltip) {
    Item it;
    it.kind = Kind::Command;
    it.icon = icon;
    it.label = std::wstring(label);
    it.tooltip = std::wstring(tooltip);
    it.fn = std::move(fn);
    items_.push_back(std::move(it));
    laid_w_ = -1.0f;
    RelayoutParent();
    return static_cast<int>(items_.size()) - 1;
}

int Toolbar::Toggle(lg::Icon icon, std::wstring_view label, bool on, std::function<void(bool)> fn, std::wstring_view tooltip) {
    Item it;
    it.kind = Kind::Toggle;
    it.icon = icon;
    it.label = std::wstring(label);
    it.tooltip = std::wstring(tooltip);
    it.on = on;
    it.toggle_fn = std::move(fn);
    it.presence.Snap(on ? 1.0f : 0.0f);
    items_.push_back(std::move(it));
    laid_w_ = -1.0f;
    RelayoutParent();
    return static_cast<int>(items_.size()) - 1;
}

int Toolbar::Choice(int group, lg::Icon icon, std::wstring_view label, bool selected, std::function<void()> fn,
                    std::wstring_view tooltip) {
    group = std::clamp(group, 0, 15);
    if (selected) {
        for (Item& o : items_) {
            if (o.kind == Kind::Choice && o.group == group) o.on = false;
        }
    }
    Item it;
    it.kind = Kind::Choice;
    it.icon = icon;
    it.label = std::wstring(label);
    it.tooltip = std::wstring(tooltip);
    it.group = group;
    it.on = selected;
    it.fn = std::move(fn);
    items_.push_back(std::move(it));
    Group(group).placed = false;
    laid_w_ = -1.0f;
    RelayoutParent();
    return static_cast<int>(items_.size()) - 1;
}

Toolbar& Toolbar::Separator() {
    Item it;
    it.kind = Kind::Separator;
    items_.push_back(std::move(it));
    laid_w_ = -1.0f;
    RelayoutParent();
    return *this;
}

Toolbar& Toolbar::Compact(bool compact) {
    compact_ = compact;
    laid_w_ = -1.0f;
    for (GroupState& g : groups_) g.placed = false;
    RelayoutParent();
    return *this;
}

Toolbar& Toolbar::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

Toolbar& Toolbar::SetToggle(int index, bool on) {
    if (index < 0 || index >= Count() || items_[static_cast<size_t>(index)].kind != Kind::Toggle) return *this;
    items_[static_cast<size_t>(index)].on = on;
    Animate();
    Invalidate();
    return *this;
}

Toolbar& Toolbar::Select(int index) {
    if (index < 0 || index >= Count()) return *this;
    Item& it = items_[static_cast<size_t>(index)];
    if (it.kind != Kind::Choice) return *this;
    for (Item& o : items_) {
        if (o.kind == Kind::Choice && o.group == it.group) o.on = false;
    }
    it.on = true;
    Animate();
    Invalidate();
    return *this;
}

bool Toolbar::IsOn(int index) const noexcept {
    return index >= 0 && index < Count() && items_[static_cast<size_t>(index)].on;
}

int Toolbar::Selected(int group) const noexcept {
    for (int i = 0; i < Count(); ++i) {
        const Item& it = items_[static_cast<size_t>(i)];
        if (it.kind == Kind::Choice && it.group == group && it.on) return i;
    }
    return -1;
}

Toolbar::GroupState& Toolbar::Group(int g) {
    if (g >= static_cast<int>(groups_.size())) groups_.resize(static_cast<size_t>(g) + 1);
    return groups_[static_cast<size_t>(g)];
}

std::wstring Toolbar::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    std::wstring s;
    for (const Item& it : items_) {
        const std::wstring& n = it.label.empty() ? it.tooltip : it.label;
        if (n.empty()) continue;
        if (!s.empty()) s += L", ";
        s += n;
    }
    return s;
}

// ---- 布局 ----
float Toolbar::WidthOf(Item& it) const {
    if (it.kind == Kind::Separator) return kSep;
    if (it.label.empty() || it.kind == Kind::Overflow) return Cell();
    it.run.Set(it.label, 13.0f, type::kMedium);
    const float icon = it.icon != lg::Icon::None ? kIcon + 6.0f : 0.0f;
    return std::ceil(12.0f + icon + it.run.Size().w + 12.0f);
}

void Toolbar::Lay(float width) {
    if (width == laid_w_) return;
    laid_w_ = width;
    overflow_.kind = Kind::Overflow;
    overflow_.w = Cell();
    float x = kPad;
    float natural = kPad;
    for (Item& it : items_) {
        it.w = WidthOf(it);
        natural += it.w + kGap;
    }
    natural += kPad - kGap;
    has_overflow_ = natural > width + 0.5f && !items_.empty();
    shown_ = Count();
    if (has_overflow_) {
        const float limit = width - kPad - Cell() - kGap;
        shown_ = 0;
        for (Item& it : items_) {
            if (x + it.w > limit) break;
            x += it.w + kGap;
            ++shown_;
        }
        while (shown_ > 0 && items_[static_cast<size_t>(shown_) - 1].kind == Kind::Separator) --shown_;
    }
    x = kPad;
    for (int i = 0; i < Count(); ++i) {
        Item& it = items_[static_cast<size_t>(i)];
        if (i >= shown_) {
            it.box = {};
            continue;
        }
        it.box = {x, kPad, it.w, Cell()};
        x += it.w + kGap;
    }
    if (has_overflow_) {
        overflow_.box = {x, kPad, Cell(), Cell()};
        x += Cell() + kGap;
    }
    used_w_ = std::min(width, x - kGap + kPad);   // 收进溢出后胶囊收到最后一项（不留空尾巴）
}

lg::Size Toolbar::Measure(lg::Size available, const lg::Theme&) {
    float natural = kPad;
    for (Item& it : items_) natural += WidthOf(it) + kGap;
    natural += kPad - kGap;
    natural_ = natural;
    float w = rt::Bounded(available.w) && available.w > 0.0f ? std::min(natural, available.w) : natural;
    if (w < natural) {
        // 放不下：按收进溢出后的实际宽度报给父级（居中时胶囊仍然居中）。
        laid_w_ = -1.0f;
        Lay(w);
        w = used_w_;
    }
    return {std::max(w, H()), H()};
}

void Toolbar::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    Lay(BarWidth());
}

float Toolbar::BarWidth() const noexcept {
    // 父级把控件拉宽时胶囊仍按内容宽（放不下才进溢出）。
    return natural_ > 0.0f ? std::min(absolute_.w, natural_) : absolute_.w;
}

int Toolbar::HitItem(lg::Point local) const {
    if (local.y < 0.0f || local.y > H()) return -1;
    for (int i = 0; i < shown_; ++i) {
        const lg::Rect& b = items_[static_cast<size_t>(i)].box;
        if (items_[static_cast<size_t>(i)].kind != Kind::Separator && local.x >= b.x - kGap * 0.5f &&
            local.x <= b.Right() + kGap * 0.5f) {
            return i;
        }
    }
    if (has_overflow_ && local.x >= overflow_.box.x - kGap * 0.5f && local.x <= overflow_.box.Right()) return kOverflow;
    return -1;
}

bool Toolbar::Clickable(int index) const noexcept {
    if (index == kOverflow) return has_overflow_;
    return index >= 0 && index < shown_ && items_[static_cast<size_t>(index)].kind != Kind::Separator;
}

lg::CursorShape Toolbar::CursorAt(lg::Point local) const {
    return Clickable(HitItem(local)) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 行为 ----
void Toolbar::Activate(int index) {
    if (index == kOverflow) {
        OpenOverflow();
        return;
    }
    if (index < 0 || index >= Count()) return;
    Item& it = items_[static_cast<size_t>(index)];
    switch (it.kind) {
    case Kind::Command:
        if (it.fn) it.fn();
        break;
    case Kind::Toggle:
        it.on = !it.on;
        Animate();
        Invalidate();
        if (it.toggle_fn) it.toggle_fn(it.on);
        break;
    case Kind::Choice:
        if (!it.on) {
            Select(index);
            if (it.fn) it.fn();
        }
        break;
    default: break;
    }
    NotifyAutomation(rt::AutomationChange::Value);
}

void Toolbar::OpenOverflow() {
    if (!host_ || !has_overflow_) return;
    std::vector<rt::PopupMenuItem> menu;
    for (int i = shown_; i < Count(); ++i) {
        const Item& it = items_[static_cast<size_t>(i)];
        if (it.kind == Kind::Separator) {
            if (!menu.empty() && !menu.back().label.empty()) menu.push_back({0, L"", L"", true});
            continue;
        }
        rt::PopupMenuItem m;
        m.id = i + 1;
        m.label = it.label.empty() ? it.tooltip : it.label;
        m.checked = (it.kind == Kind::Toggle || it.kind == Kind::Choice) && it.on;
        menu.push_back(std::move(m));
    }
    while (!menu.empty() && menu.back().label.empty()) menu.pop_back();
    if (menu.empty()) return;
    const int picked = host_->HostPopupMenu(menu, {absolute_.x + overflow_.box.x, absolute_.y + H() + 6.0f}, menu_tone_);
    hot_ = down_ = -1;
    if (pressed_) EndPress();
    Animate();
    if (picked > 0) Activate(picked - 1);
}

void Toolbar::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_ = HitItem(local);
    if (!Clickable(down_)) {
        down_ = -1;
        return;
    }
    const lg::Rect b = down_ == kOverflow ? overflow_.box : items_[static_cast<size_t>(down_)].box;
    BeginPress(local, {absolute_.x + b.x, absolute_.y + b.y, b.w, b.h}, true);
    Animate();
}

void Toolbar::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    Animate();
    if (was >= 0 && HitItem(local) == was) Activate(was);
}

void Toolbar::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = HitItem(local);
    if (h != hot_) {
        hot_ = Clickable(h) ? h : -1;
        // 悬停项的提示（图标项没有文字时尤其需要）。
        std::wstring tip;
        if (hot_ == kOverflow) tip = L"More";
        else if (hot_ >= 0) tip = items_[static_cast<size_t>(hot_)].tooltip;
        ToolTip(tip);
        Animate();
    }
}

void Toolbar::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = down_ = -1;
    if (pressed_) EndPress();
    Animate();
}

bool Toolbar::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    std::vector<int> order;
    for (int i = 0; i < shown_; ++i) {
        if (Clickable(i)) order.push_back(i);
    }
    if (has_overflow_) order.push_back(kOverflow);
    if (order.empty()) return false;
    auto pos = std::find(order.begin(), order.end(), focus_);
    int k = pos == order.end() ? -1 : static_cast<int>(pos - order.begin());
    switch (vk) {
    case kVkLeft: k = k < 0 ? 0 : std::max(0, k - 1); break;
    case kVkRight: k = k < 0 ? 0 : std::min(static_cast<int>(order.size()) - 1, k + 1); break;
    case kVkHome: k = 0; break;
    case kVkEnd: k = static_cast<int>(order.size()) - 1; break;
    case kVkEnter:
    case kVkSpace:
        Activate(k < 0 ? order[0] : order[static_cast<size_t>(k)]);
        if (k < 0) focus_ = order[0];
        Invalidate();
        return true;
    default: return false;
    }
    focus_ = order[static_cast<size_t>(k)];
    Invalidate();
    return true;
}

bool Toolbar::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    // 悬停珠：跟着指针下的可点项滑动。
    const int target = down_ >= 0 ? down_ : hot_;
    if (target >= 0) {
        const lg::Rect b = target == kOverflow ? overflow_.box : items_[static_cast<size_t>(target)].box;
        const float cx = b.x + b.w * 0.5f;
        if (ba_.x < 0.02f || still) {
            bx_.Snap(cx);
            bw_.Snap(b.w);
        } else {
            moving = bx_.Step(cx, kBeadSlide, dt) || moving;
            moving = bw_.Step(b.w, kBeadSlide, dt) || moving;
        }
    }
    if (still) ba_.Snap(target >= 0 ? 1.0f : 0.0f);
    else moving = ba_.Step(target >= 0 ? 1.0f : 0.0f, kit::kPress, dt) || moving;
    // 开关的实色玻璃
    for (Item& it : items_) {
        if (it.kind != Kind::Toggle) continue;
        const float to = it.on ? 1.0f : 0.0f;
        if (still) it.presence.Snap(to);
        else moving = it.presence.Step(to, kCondense, dt) || moving;
    }
    // 单选组的液珠
    for (int g = 0; g < static_cast<int>(groups_.size()); ++g) {
        const int sel = Selected(g);
        GroupState& s = groups_[static_cast<size_t>(g)];
        if (sel < 0 || sel >= shown_) {
            s.placed = false;
            continue;
        }
        const lg::Rect b = items_[static_cast<size_t>(sel)].box;
        const float cx = b.x + b.w * 0.5f;
        if (!s.placed || still) {
            s.head.Snap(cx);
            s.tail.Snap(cx);
            s.width.Snap(b.w);
            s.placed = true;
            continue;
        }
        moving = s.head.Step(cx, kHead, dt) || moving;
        moving = s.tail.Step(cx, kTail, dt) || moving;
        moving = s.width.Step(b.w, kHead, dt) || moving;
    }
    return moving;
}

// ---- 绘制 ----
int Toolbar::GroupBlobs(const GroupState& s, lg::Rect out[2]) const {
    // 前头 + 尾巴（相对控件）。绘制与“图标被盖住多少”共用同一组矩形。
    const float cell = Cell();
    const float gap = std::fabs(s.head.x - s.tail.x);
    const float sep = kit::Smooth(0.0f, cell * 3.0f, gap);
    const float st = std::min(0.3f, std::fabs(s.head.v) * 0.0008f);
    const float w = std::max(s.width.x, cell);
    const float cy = H() * 0.5f;
    out[0] = CenterRect(s.head.x, cy, (w * (1.0f - 0.08f * sep) * (1.0f + st)) * 0.5f,
                        cell * (1.0f - 0.08f * sep) / std::sqrt(1.0f + st) * 0.5f);
    const float tw = cell * (1.0f - 0.45f * sep);
    out[1] = CenterRect(s.tail.x, cy, std::max(tw, w * (1.0f - sep)) * 0.5f, tw * 0.5f);
    return gap > 0.75f ? 2 : 1;
}

void Toolbar::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }
void Toolbar::Draw(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

void Toolbar::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    Lay(BarWidth());
    const lg::PageColors p = Page(theme);
    const bool dark = p.dark;
    menu_tone_ = dark ? 2 : 1;   // 溢出菜单跟页面明暗（玻璃宿主的明暗可能与窗口主题不同）
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Rect c{absolute_.x, absolute_.y, used_w_ > 0.0f ? used_w_ : BarWidth(), H()};
    const float radius = c.h * 0.5f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color back = dark ? lg::Color{0.12f, 0.12f, 0.12f, 1.0f} : lg::Color{0.97f, 0.97f, 0.97f, 1.0f};
    lg::Color ink = p.foreground;
    ink.a *= dark ? 0.86f : 0.8f;
    const float cell = Cell();

    // 单选组液珠的初次就位（第一帧还没有跑过时钟）。
    for (int g = 0; g < static_cast<int>(groups_.size()); ++g) {
        GroupState& s = groups_[static_cast<size_t>(g)];
        const int sel = Selected(g);
        if (s.placed || sel < 0 || sel >= shown_) continue;
        const lg::Rect b = items_[static_cast<size_t>(sel)].box;
        s.head.Snap(b.x + b.w * 0.5f);
        s.tail.Snap(b.x + b.w * 0.5f);
        s.width.Snap(b.w);
        s.placed = true;
    }
    // 每项被实色玻璃盖住的程度 → 字 / 图标变白。
    // 每项被实色玻璃盖住的程度（按图标中心落在玻璃里多深）→ 字 / 图标变白。
    auto inside = [&](const lg::Rect& blob, float cx) {
        const float d = std::fabs(cx - (blob.x + blob.w * 0.5f)) - (blob.w * 0.5f - kIcon * 0.5f);
        const float tall = kit::Saturate((blob.h - kIcon * 0.6f) / (kIcon * 0.6f));
        return kit::Saturate(1.0f - d / (kIcon * 0.5f)) * tall;
    };
    auto cover = [&](int i) {
        const Item& it = items_[static_cast<size_t>(i)];
        if (it.kind == Kind::Toggle) return kit::Smooth(0.35f, 0.8f, it.presence.x);
        if (it.kind != Kind::Choice || it.group < 0 || it.group >= static_cast<int>(groups_.size())) return 0.0f;
        const GroupState& s = groups_[static_cast<size_t>(it.group)];
        if (!s.placed) return 0.0f;
        lg::Rect blobs[2];
        const int n = GroupBlobs(s, blobs);
        const float cx = it.label.empty() ? it.box.x + it.box.w * 0.5f : it.box.x + 12.0f + kIcon * 0.5f;
        float c = 0.0f;
        for (int k = 0; k < n; ++k) c = std::max(c, inside(blobs[k], cx));
        return c;
    };

    if (prepare) {
        for (int i = 0; i < shown_; ++i) {
            Item& it = items_[static_cast<size_t>(i)];
            if (it.kind == Kind::Separator || it.label.empty()) continue;
            const float tx = absolute_.x + it.box.x + 12.0f + (it.icon != lg::Icon::None ? kIcon + 6.0f : 0.0f);
            const lg::Point at{std::round(tx), std::round(c.y + (c.h - it.run.Size().h) * 0.5f)};
            it.run.Prepare(painter, at, Fade(Mix(ink, {1, 1, 1, 1}, cover(i)), alpha), back);
        }
        return;
    }

    // 面玻璃胶囊
    DrawBoxShadow(painter, c, radius, 3.0f, 12.0f, {0.0f, 0.0f, 0.0f, dark ? 0.34f : 0.10f});
    pane::Paint(painter, *this, c, radius, alpha, dark, p.stage, HostMaterial(*this), H());

    // 悬停清透珠
    const float ba = kit::Saturate(ba_.x);
    if (ba > 0.01f) {
        const float grow = cell * kit::kHoverGrow;
        const float hw = bw_.x * 0.5f + grow * 0.5f * hover_x_.x;
        const float hh = (cell * 0.5f + grow * 0.5f * hover_y_.x) * (0.85f + 0.15f * ba) * (1.0f + 0.06f * press_.x);
        const lg::Rect bead = CenterRect(absolute_.x + bx_.x, c.y + c.h * 0.5f, hw * (0.9f + 0.1f * ba), hh);
        GlassPaint g;
        g.shape = {bead, bead.h * 0.5f};
        g.material = ResolveMaterial();
        if (dark) {
            g.material.tinted = true;
            g.material.color = {1.0f, 1.0f, 1.0f, 0.08f};
        }
        g.rest_height = cell;
        g.press = press_.x;
        g.dark = dark;
        g.surface = p.stage;
        g.alpha = ba * alpha;
        FillLight(g, bead, dark);
        if (!PaintGlass(painter, *this, g)) {
            painter.FillRoundedRect(bead, bead.h * 0.5f, dark ? lg::Color{1, 1, 1, 0.1f * ba} : lg::Color{1, 1, 1, 0.6f * ba});
        }
    }

    // 开关：实色玻璃凝出，相邻两个打开的融成一块。
    lg::Material tint = ResolveMaterial();
    tint.tinted = true;
    tint.color = accent;
    auto toggle_rect = [&](const Item& it) {
        const float k = 0.6f + 0.4f * std::clamp(it.presence.x, 0.0f, 1.15f);
        const lg::Rect b{absolute_.x + it.box.x, absolute_.y + it.box.y, it.box.w, it.box.h};
        return ScaleRect(b, k, k);
    };
    for (int i = 0; i < shown_; ++i) {
        const Item& it = items_[static_cast<size_t>(i)];
        if (it.kind != Kind::Toggle || it.presence.x <= 0.01f) continue;
        const float a = alpha * kit::Smooth(0.0f, 0.4f, it.presence.x);
        const lg::Rect r = toggle_rect(it);
        painter.FillRoundedRect(r, r.h * 0.5f, Fade(accent, a));
        GlassShape nb[2];
        int n = 0;
        for (int j : {i - 1, i + 1}) {
            if (j < 0 || j >= shown_) continue;
            const Item& o = items_[static_cast<size_t>(j)];
            if (o.kind == Kind::Toggle && o.presence.x > 0.5f && it.presence.x > 0.5f) {
                const lg::Rect q = toggle_rect(o);
                nb[n++] = {q, q.h * 0.5f};
            }
        }
        GlassPaint g;
        g.shape = {r, r.h * 0.5f};
        g.material = tint;
        g.rest_height = cell;
        g.dark = dark;
        g.surface = p.stage;
        g.alpha = a;
        if (n > 0) {
            g.neighbors = nb;
            g.neighbor_count = n;
            g.smooth_k = 8.0f;
        }
        PaintGlass(painter, *this, g);
    }

    // 单选组：前头 + 尾巴两滴强调色玻璃，smooth-min 融合。
    for (int gi = 0; gi < static_cast<int>(groups_.size()); ++gi) {
        const GroupState& s = groups_[static_cast<size_t>(gi)];
        if (!s.placed) continue;
        lg::Rect rel[2];
        const int count = GroupBlobs(s, rel);
        const float gap = std::fabs(s.head.x - s.tail.x);
        const lg::Rect head = rel[0].Offset(absolute_.x, absolute_.y);
        const lg::Rect tail = rel[1].Offset(absolute_.x, absolute_.y);
        const bool two = count == 2;
        painter.FillRoundedRect(head, head.h * 0.5f, Fade(accent, alpha));
        if (two) painter.FillRoundedRect(tail, tail.h * 0.5f, Fade(accent, alpha));
        const lg::Rect blobs[2] = {head, tail};
        for (int i = 0; i < (two ? 2 : 1); ++i) {
            const GlassShape nb{blobs[1 - i], blobs[1 - i].h * 0.5f};
            GlassPaint g;
            g.shape = {blobs[i], blobs[i].h * 0.5f};
            g.material = tint;
            g.rest_height = cell;
            g.dark = dark;
            g.surface = p.stage;
            g.alpha = alpha;
            if (two) {
                g.neighbors = &nb;
                g.neighbor_count = 1;
                // 两滴几乎重合时 smooth-min 半径收到 0：否则并集会鼓成一大块。
                g.smooth_k = cell * 0.62f * kit::Smooth(0.0f, cell * 0.9f, gap);
            }
            PaintGlass(painter, *this, g);
        }
    }

    // 刻痕、图标、文字
    const lg::Color shade = dark ? lg::Color{0.0f, 0.0f, 0.0f, 0.5f} : lg::Color{0.0f, 0.0f, 0.0f, 0.12f};
    const lg::Color hi = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.09f} : lg::Color{1.0f, 1.0f, 1.0f, 0.9f};
    for (int i = 0; i < shown_; ++i) {
        Item& it = items_[static_cast<size_t>(i)];
        const lg::Rect b{absolute_.x + it.box.x, absolute_.y + it.box.y, it.box.w, it.box.h};
        if (it.kind == Kind::Separator) {
            const float x = std::round(b.x + b.w * 0.5f - 1.0f);
            const lg::Rect g1{x, c.y + 11.0f, 1.0f, c.h - 22.0f};
            painter.FillRect(g1, Fade(shade, alpha));
            painter.FillRect({x + 1.0f, g1.y, 1.0f, g1.h}, Fade(hi, alpha));
            continue;
        }
        const lg::Color col = Fade(Mix(ink, {1, 1, 1, 1}, cover(i)), alpha);
        if (it.icon != lg::Icon::None) {
            const float ix = it.label.empty() ? b.x + (b.w - kIcon) * 0.5f : b.x + 12.0f;
            DrawIcon(painter, it.icon, {std::round(ix), std::round(c.y + (c.h - kIcon) * 0.5f), kIcon, kIcon}, col);
        }
        if (!it.label.empty()) {
            const float tx = b.x + 12.0f + (it.icon != lg::Icon::None ? kIcon + 6.0f : 0.0f);
            const lg::Point at{std::round(tx), std::round(c.y + (c.h - it.run.Size().h) * 0.5f)};
            it.run.Draw(painter, at, col, back);
        }
    }
    if (has_overflow_) {
        // “…”：三颗小圆点。
        const float cx = absolute_.x + overflow_.box.x + overflow_.box.w * 0.5f, cy = c.y + c.h * 0.5f;
        for (int k = -1; k <= 1; ++k) {
            painter.FillRoundedRect(CenterRect(cx + k * 5.5f, cy, 1.75f, 1.75f), 1.75f, Fade(ink, alpha));
        }
    }
    if (FocusVisible() && Clickable(focus_)) {
        const lg::Rect b = focus_ == kOverflow ? overflow_.box : items_[static_cast<size_t>(focus_)].box;
        DrawFocusRing(painter, {absolute_.x + b.x, absolute_.y + b.y, b.w, b.h}, b.h * 0.5f, 1.0f);
    }
}

}  // namespace lg
