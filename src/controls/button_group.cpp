// button_group.cpp —— 按钮组：一块（或几块嵌套）玻璃，形变与 Button 相同（glass-layer.tsx）。
// 尺寸照 glass-button-group.tsx：items / pads / gaps / rules / bodies；展开词照 GlassReveal(keep)。
#include "lg/ButtonGroup.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkSpace = 0x20;
constexpr uint32_t kVkLeft = 0x25;
constexpr uint32_t kVkUp = 0x26;
constexpr uint32_t kVkRight = 0x27;
constexpr uint32_t kVkDown = 0x28;
constexpr float kRuleSpan = 5.0f;     // 1px 线 + 两侧 mx-0.5 / my-0.5
constexpr float kRuleInset = 10.0f;   // 竖排时 mx-2.5
constexpr float kReveal = 0.32f;      // GLASS_REVEAL duration-[320ms]

// cubic-bezier(0.4, 0, 0.6, 1)：先解 x(t) = p，再取 y(t)。
float RevealEase(float p) {
    p = std::clamp(p, 0.0f, 1.0f);
    const float x1 = 0.4f, x2 = 0.6f;
    auto bx = [&](float t) { const float u = 1.0f - t; return 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t; };
    auto dx = [&](float t) {
        const float u = 1.0f - t;
        return 3 * u * u * x1 + 6 * u * t * (x2 - x1) + 3 * t * t * (1.0f - x2);
    };
    float t = p;
    for (int i = 0; i < 6; ++i) {
        const float d = dx(t);
        if (std::fabs(d) < 1e-5f) break;
        t = std::clamp(t - (bx(t) - p) / d, 0.0f, 1.0f);
    }
    const float u = 1.0f - t;
    return 3 * u * t * t + t * t * t;   // y1 = 0, y2 = 1
}

float Luma(lg::Color c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }
} // namespace

ButtonGroup::ButtonGroup() {
    // 网站：默认 tinted 白色玻璃（WHITE = 'bg-white text-neutral-900'，浅/暗页一样）。
    material_ = lg::Material::Tinted(lg::Color{1.0f, 1.0f, 1.0f, 1.0f});
    own_material_ = true;
    bodies_.push_back(Body_{});
}

ButtonGroup& ButtonGroup::Item(std::wstring_view text, std::function<void()> handler) {
    return Item(lg::Icon::None, text, std::move(handler));
}

ButtonGroup& ButtonGroup::Item(lg::Icon icon, std::wstring_view text, std::function<void()> handler) {
    Item_ item;
    item.text = std::wstring(text);
    item.icon = icon;
    item.click = std::move(handler);
    item.body = static_cast<int>(bodies_.size()) - 1;
    items_.push_back(std::move(item));
    RelayoutParent();
    return *this;
}

ButtonGroup& ButtonGroup::IconItem(lg::Icon icon, std::wstring_view name, std::function<void()> handler) {
    Item_ item;
    item.text = std::wstring(name);   // 只作无障碍名，不画
    item.icon = icon;
    item.square = true;
    item.click = std::move(handler);
    item.body = static_cast<int>(bodies_.size()) - 1;
    items_.push_back(std::move(item));
    RelayoutParent();
    return *this;
}

ButtonGroup& ButtonGroup::Reveal(lg::Icon icon, std::wstring_view word, std::function<void()> handler, bool open) {
    Item_ item;
    item.text = std::wstring(word);
    item.icon = icon;
    item.reveal = true;
    item.keep_open = open;
    item.open = open ? 1.0f : 0.0f;
    item.click = std::move(handler);
    item.body = static_cast<int>(bodies_.size()) - 1;
    items_.push_back(std::move(item));
    RelayoutParent();
    return *this;
}

ButtonGroup& ButtonGroup::Text(std::wstring_view text, lg::Icon icon) {
    Item_ item;
    item.kind = Kind::Text;
    item.text = std::wstring(text);
    item.icon = icon;
    item.body = static_cast<int>(bodies_.size()) - 1;
    items_.push_back(std::move(item));
    RelayoutParent();
    return *this;
}

ButtonGroup& ButtonGroup::Separator() {
    Item_ item;
    item.kind = Kind::Separator;
    item.body = static_cast<int>(bodies_.size()) - 1;
    items_.push_back(std::move(item));
    RelayoutParent();
    return *this;
}

ButtonGroup& ButtonGroup::ItemEnabled(size_t index, bool enabled) {
    if (index < items_.size() && items_[index].enabled != enabled) {
        items_[index].enabled = enabled;
        Invalidate();
    }
    return *this;
}

ButtonGroup& ButtonGroup::Split() {
    if (bodies_.size() >= 1 + kMaxGlassNeighbors) return *this;
    const bool empty = items_.empty() || items_.back().body != static_cast<int>(bodies_.size()) - 1;
    if (!empty) bodies_.push_back(Body_{});
    return *this;
}

ButtonGroup& ButtonGroup::BodyTint(lg::Color fill, lg::Color ink, lg::Color dark_fill, lg::Color dark_ink) {
    Body_& b = bodies_.back();
    b.has_tint = true;
    b.clear = false;
    b.fill = fill;
    b.ink = ink;
    b.dark_fill = dark_fill.a > 0.0f ? dark_fill : fill;
    b.dark_ink = dark_ink.a > 0.0f ? dark_ink : ink;
    Invalidate();
    return *this;
}

ButtonGroup& ButtonGroup::BodyClear() {
    bodies_.back().clear = true;
    bodies_.back().has_tint = false;
    Invalidate();
    return *this;
}

ButtonGroup& ButtonGroup::SizeClass(GlassSize size) {
    size_ = size == GlassSize::XLarge ? GlassSize::Large : size;
    RelayoutParent();
    return *this;
}

ButtonGroup& ButtonGroup::Vertical(bool vertical) {
    vertical_ = vertical;
    RelayoutParent();
    return *this;
}

ButtonGroup& ButtonGroup::Gap(float gap) {
    gap_ = std::max(0.0f, gap);
    RelayoutParent();
    return *this;
}

// 网站 items：sm h-7 px-3 gap-1.5 13px 图标 14 / md h-8 px-3.5 gap-2 14px 图标 16 /
// lg h-10 px-4.5 gap-2 15px 图标 18；body p-0.5 / p-1 / p-1；竖排圆角 16 / 20 / 24；线 h-3.5 / h-4 / h-5。
float ButtonGroup::ItemHeight() const noexcept {
    return size_ == GlassSize::Small ? 28.0f : (size_ == GlassSize::Large ? 40.0f : 32.0f);
}
float ButtonGroup::BodyPad() const noexcept { return size_ == GlassSize::Small ? 2.0f : 4.0f; }
float ButtonGroup::ItemPad() const noexcept {
    return size_ == GlassSize::Small ? 12.0f : (size_ == GlassSize::Large ? 18.0f : 14.0f);
}
float ButtonGroup::ItemGap() const noexcept { return size_ == GlassSize::Small ? 6.0f : 8.0f; }
float ButtonGroup::IconSize() const noexcept {
    return size_ == GlassSize::Small ? 14.0f : (size_ == GlassSize::Large ? 18.0f : 16.0f);
}
float ButtonGroup::FontSize() const noexcept {
    return size_ == GlassSize::Large ? type::kSubtitle : type::kBody;
}
float ButtonGroup::RuleLength() const noexcept {
    return size_ == GlassSize::Small ? 14.0f : (size_ == GlassSize::Large ? 20.0f : 16.0f);
}
float ButtonGroup::Corner() const noexcept {
    return size_ == GlassSize::Small ? 16.0f : (size_ == GlassSize::Large ? 24.0f : 20.0f);
}

float ButtonGroup::Eased(const Item_& it) const noexcept {
    return it.keep_open ? 1.0f : RevealEase(it.open);
}

float ButtonGroup::ItemExtent(Item_& it, bool fully_open) {
    const float ih = ItemHeight();
    if (it.kind == Kind::Separator) return kRuleSpan;
    if (it.kind == Kind::Text || (!it.square && !it.text.empty())) {
        it.run.Set(it.text, FontSize(), it.kind == Kind::Text ? 500 : 600);
    }
    if (vertical_) return ih;   // 竖排：每项一行高（宽由最宽项决定，items-stretch）
    if (it.square) return ih;
    const float icon = it.icon != lg::Icon::None ? IconSize() : 0.0f;
    const float word = it.run.Size().w;
    if (it.reveal) {
        const float o = fully_open ? 1.0f : Eased(it);
        return std::max(ih, 2.0f * ItemPad() * o + icon + (ItemGap() + word) * o);
    }
    const float content = icon + (icon > 0.0f && word > 0.0f ? ItemGap() : 0.0f) + word;
    return std::max(ih, content + 2.0f * ItemPad());
}

lg::Size ButtonGroup::Measure(lg::Size, const lg::Theme&) {
    const float ih = ItemHeight(), pad = BodyPad();
    float total = 0.0f, cross = ih;
    int body = -1;
    for (auto& item : items_) {
        if (item.body != body) {
            if (body >= 0) total += pad + gap_;
            total += pad;
            body = item.body;
        }
        total += ItemExtent(item, true);
        if (vertical_ && item.kind != Kind::Separator) {
            const float icon = item.icon != lg::Icon::None ? IconSize() : 0.0f;
            const float word = item.square ? 0.0f : item.run.Size().w;
            const float content = icon + (icon > 0.0f && word > 0.0f ? ItemGap() : 0.0f) + word;
            cross = std::max(cross, item.square ? ih : content + 2.0f * ItemPad());
        }
    }
    if (body >= 0) total += pad;
    span_ = std::max(total, ih);
    const float c = cross + pad * 2.0f;
    return vertical_ ? lg::Size{c, span_} : lg::Size{span_, c};
}

void ButtonGroup::Layout() {
    const float pad = BodyPad();
    const float avail = vertical_ ? absolute_.h : absolute_.w;
    const float cross = vertical_ ? absolute_.w : absolute_.h;
    // 当前长度（展开中的项按进度），在预留长度里居中（网站演示的父级 justify-center）。
    float current = 0.0f;
    int body = -1;
    for (auto& item : items_) {
        if (item.body != body) {
            if (body >= 0) current += pad + gap_;
            current += pad;
            body = item.body;
        }
        current += ItemExtent(item, false);
    }
    if (body >= 0) current += pad;
    float m = std::max(0.0f, (avail - current) * 0.5f);
    body = -1;
    for (auto& b : bodies_) b.w = b.h = 0.0f;
    auto close = [&](int b) {
        Body_& bd = bodies_[static_cast<size_t>(b)];
        m += pad;
        if (vertical_) {
            bd.h = m - bd.y;
            bd.x = 0.0f;
            bd.w = cross;
        } else {
            bd.w = m - bd.x;
            bd.y = 0.0f;
            bd.h = cross;
        }
    };
    for (auto& item : items_) {
        if (item.body != body) {
            if (body >= 0) {
                close(body);
                m += gap_;
            }
            body = item.body;
            (vertical_ ? bodies_[static_cast<size_t>(body)].y : bodies_[static_cast<size_t>(body)].x) = m;
            m += pad;
        }
        const float e = ItemExtent(item, false);
        if (vertical_) {
            item.x = pad;
            item.w = cross - pad * 2.0f;
            item.y = m;
            item.h = e;
        } else {
            item.x = m;
            item.w = e;
            item.y = pad;
            item.h = cross - pad * 2.0f;
        }
        m += e;
    }
    if (body >= 0) close(body);
}

lg::Rect ButtonGroup::BodyGlass(size_t i) const {
    const Body_& b = bodies_[i];
    const float rest = vertical_ ? b.w : b.h;            // 透镜按交叉轴尺寸（一项的厚度）定形变
    const float length = std::max(std::max(b.w, b.h), 1.0f);
    const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / length;
    const float p = std::clamp(b.press.x, -0.12f, 1.15f);
    const float k = kit::Lerp(1.0f, std::min(kit::kPressScale, max_scale), p);
    const float grow = rest * kit::kHoverGrow;
    return CenterRect(absolute_.x + b.x + b.w * 0.5f, absolute_.y + b.y + b.h * 0.5f,
                      (b.w * 0.5f) * k + grow * b.hover_x.x, (b.h * 0.5f) * k + grow * b.hover_y.x);
}

float ButtonGroup::BodyRadius(size_t, const lg::Rect& glass) const {
    const float half = std::min(glass.w, glass.h) * 0.5f;
    return vertical_ ? std::min(half, Corner()) : half;   // 横排 rounded-full
}

lg::Material ButtonGroup::BodyMaterial(size_t i) const {
    const Body_& b = bodies_[i];
    lg::Material m = ResolveMaterial();
    if (b.clear) {
        const lg::Material c = lg::Material::Clear();
        m.tinted = false;
        m.tint = c.tint;
        m.color = c.color;
    } else if (b.has_tint) {
        m.tinted = true;
    }
    return m;
}

lg::Color ButtonGroup::BodyInk(size_t i, const lg::Theme& theme) const {
    const Body_& b = bodies_[i];
    const bool dark = IsDarkTheme(theme);
    if (b.has_tint) return dark ? b.dark_ink : b.ink;
    const lg::Material m = BodyMaterial(i);
    if (!m.tinted) return GlassInk(theme);
    // 实色玻璃：按色块亮度取黑/白（默认白玻璃 → neutral-900）
    return m.color.a > 0.0f && Luma(m.color) < 0.55f ? lg::Color{1, 1, 1, 1} : neutral::k900;
}

int ButtonGroup::HitIndex(lg::Point local) const {
    for (size_t i = 0; i < items_.size(); ++i) {
        const Item_& it = items_[i];
        if (it.kind != Kind::Button || !it.enabled) continue;
        if (local.x >= it.x && local.x < it.x + it.w && local.y >= it.y && local.y < it.y + it.h) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int ButtonGroup::BodyAt(lg::Point local) const {
    for (size_t i = 0; i < bodies_.size(); ++i) {
        const Body_& b = bodies_[i];
        if (local.x >= b.x && local.x < b.x + b.w && local.y >= b.y && local.y < b.y + b.h) return static_cast<int>(i);
    }
    return -1;
}

void ButtonGroup::PaintItems(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const lg::Color back = Surface(theme);
    const float ih = ItemHeight(), is = IconSize();
    for (size_t i = 0; i < bodies_.size(); ++i) {
        if (bodies_[i].w <= 0.0f) continue;
        const lg::Rect glass = BodyGlass(i);
        const lg::Color ink = BodyInk(i, theme);
        const lg::Point c{glass.x + glass.w * 0.5f, glass.y + glass.h * 0.5f};
        const float sc = bodies_[i].scale.x;
        // 项与分隔线随所在玻璃一起缩放（网站对整块宿主写 CSS scale）；Prepare 与 Draw 同一变换。
        painter.PushScale(c, sc, sc);
        for (size_t k = 0; k < items_.size(); ++k) {
            Item_& it = items_[k];
            if (it.body != static_cast<int>(i)) continue;
            const lg::Rect r{absolute_.x + it.x, absolute_.y + it.y, it.w, it.h};
            if (it.kind == Kind::Separator) {
                if (prepare) continue;
                const lg::Color line{ink.r, ink.g, ink.b, ink.a * 0.2f};
                if (vertical_) {
                    painter.FillRect({r.x + kRuleInset - BodyPad(), r.y + r.h * 0.5f - 0.5f, r.w - 2.0f * (kRuleInset - BodyPad()), 1.0f},
                                     line);
                } else {
                    const float len = RuleLength();
                    painter.FillRect({r.x + r.w * 0.5f - 0.5f, r.y + (r.h - len) * 0.5f, 1.0f, len}, line);
                }
                continue;
            }
            lg::Color fg = ink;
            if (it.kind == Kind::Text) fg.a *= 0.7f;
            if (!it.enabled || !Enabled()) fg.a *= 0.4f;
            const bool has_icon = it.icon != lg::Icon::None;
            const float cy = r.y + r.h * 0.5f;
            if (it.square || (it.text.empty() && has_icon)) {
                if (!prepare) DrawIcon(painter, it.icon, {r.x + (r.w - is) * 0.5f, cy - is * 0.5f, is, is}, fg);
                continue;
            }
            const lg::Size ts = it.run.Size();
            if (it.reveal) {
                // GlassReveal keep：图标留在原处，词（含前面的 gap）从无到有，宽 × open、不透明度 × open。
                const float o = Eased(it);
                const float word_w = (ItemGap() + ts.w) * o;
                const float x0 = r.x + (r.w - (is + word_w)) * 0.5f;
                if (!prepare) DrawIcon(painter, it.icon, {x0, cy - is * 0.5f, is, is}, fg);
                const lg::Point at{x0 + is + ItemGap(), cy - ts.h * 0.5f};
                if (prepare) {
                    it.run.Prepare(painter, at, fg, back);
                } else if (o > 0.01f) {
                    const bool clip = o < 0.99f;
                    if (clip) painter.PushClip({x0 + is, r.y, word_w, r.h});
                    it.run.Draw(painter, at, {fg.r, fg.g, fg.b, fg.a * o}, back);
                    if (clip) painter.PopClip();
                }
            } else {
                const float content = (has_icon ? is + ItemGap() : 0.0f) + ts.w;
                const float x0 = r.x + (r.w - content) * 0.5f;
                if (has_icon && !prepare) DrawIcon(painter, it.icon, {x0, cy - is * 0.5f, is, is}, fg);
                const lg::Point at{x0 + (has_icon ? is + ItemGap() : 0.0f), cy - ts.h * 0.5f};
                if (prepare) it.run.Prepare(painter, at, fg, back);
                else it.run.Draw(painter, at, fg, back);
            }
            if (!prepare && it.kind == Kind::Button && FocusVisible() && static_cast<int>(k) == focus_) {
                DrawFocusRing(painter, {r.x, cy - ih * 0.5f, r.w, ih}, ih * 0.5f);   // ring-2
            }
        }
        painter.PopTransform();
    }
}

void ButtonGroup::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    Layout();
    PaintItems(painter, theme, true);
}

void ButtonGroup::Draw(lg::Painter& painter, const lg::Theme& theme) {
    Layout();
    const bool dark = IsDarkTheme(theme);
    const size_t n = bodies_.size();
    std::vector<lg::Rect> glass(n);
    for (size_t i = 0; i < n; ++i) glass[i] = BodyGlass(i);
    for (size_t i = 0; i < n; ++i) {
        if (bodies_[i].w <= 0.0f) continue;
        scratch_.clear();
        for (size_t j = 0; j < n && scratch_.size() < static_cast<size_t>(kMaxGlassNeighbors); ++j) {
            if (j != i && bodies_[j].w > 0.0f) scratch_.push_back({glass[j], BodyRadius(j, glass[j])});
        }
        const float rest = vertical_ ? bodies_[i].w : bodies_[i].h;
        GlassPaint g;
        g.shape = {glass[i], BodyRadius(i, glass[i])};
        g.material = BodyMaterial(i);
        if (bodies_[i].has_tint) g.material.color = dark ? bodies_[i].dark_fill : bodies_[i].fill;
        g.rest_height = rest;
        g.press = bodies_[i].press.x;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = Enabled() ? 1.0f : 0.5f;
        g.neighbors = scratch_.data();
        g.neighbor_count = static_cast<int>(scratch_.size());
        g.smooth_k = kit::CohesionSoftness(rest);
        if (static_cast<int>(i) == down_body_ || static_cast<int>(i) == hot_body_) FillLight(g, glass[i], dark);
        else g.light.aim_mix = 0.0f;
        PaintGlass(painter, *this, g);
    }
    PaintItems(painter, theme, false);
}

void ButtonGroup::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int hot = HitIndex(local);
    const int body = BodyAt(local);
    if (hot != hot_ || body != hot_body_) {
        hot_ = hot;
        hot_body_ = body;
        Animate();
    }
}

void ButtonGroup::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = -1;
    hot_body_ = -1;
    Animate();
}

void ButtonGroup::OnFocusChanged(bool focused) {
    GlassOf::OnFocusChanged(focused);
    Animate();   // 键盘焦点展开/收起 reveal 词
}

void ButtonGroup::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    down_ = HitIndex(local);
    down_body_ = BodyAt(local);
    if (down_ < 0 || down_body_ < 0) return;
    focus_ = down_;
    BeginPress(local, BodyGlass(static_cast<size_t>(down_body_)), true);
}

void ButtonGroup::OnMouseUp(lg::Point local, uint32_t) {
    const int down = down_;
    down_ = -1;
    if (!pressed_) return;
    EndPress();
    if (down >= 0 && down == HitIndex(local) && items_[static_cast<size_t>(down)].click) {
        items_[static_cast<size_t>(down)].click();
    }
}

void ButtonGroup::Step(int dir) {
    const int n = static_cast<int>(items_.size());
    int i = focus_;
    for (int k = 0; k < n; ++k) {
        i = (i + dir + n) % n;   // 网站 loop 默认 true
        const Item_& it = items_[static_cast<size_t>(i)];
        if (it.kind == Kind::Button && it.enabled) break;
    }
    focus_ = i;
    Animate();
}

bool ButtonGroup::OnKey(uint32_t vk) {
    if (items_.empty()) return false;
    const uint32_t prev = vertical_ ? kVkUp : kVkLeft, next = vertical_ ? kVkDown : kVkRight;
    if (vk == prev) {
        Step(-1);
        return true;
    }
    if (vk == next) {
        Step(1);
        return true;
    }
    if ((vk == kVkReturn || vk == kVkSpace) && Enabled()) {
        const int n = static_cast<int>(items_.size());
        const Item_& it = items_[static_cast<size_t>(std::clamp(focus_, 0, n - 1))];
        if (it.kind != Kind::Button || !it.enabled) return false;
        const size_t b = static_cast<size_t>(std::clamp(it.body, 0, static_cast<int>(bodies_.size()) - 1));
        down_body_ = static_cast<int>(b);
        const Body_& bd = bodies_[b];
        Flash({it.x + it.w * 0.5f - (bd.x + bd.w * 0.5f), it.y + it.h * 0.5f - (bd.y + bd.h * 0.5f)}, BodyGlass(b), false);
        if (it.click) it.click();
        return true;
    }
    return false;
}

bool ButtonGroup::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    // reveal：指针在上或键盘焦点在上时展开（触摸的 1200ms 停留不适用于桌面）。
    for (size_t k = 0; k < items_.size(); ++k) {
        Item_& it = items_[k];
        if (!it.reveal || it.keep_open) continue;
        const bool want = (Enabled() && hovered_ && hot_ == static_cast<int>(k)) || (FocusVisible() && focus_ == static_cast<int>(k));
        const float target = want ? 1.0f : 0.0f;
        if (it.open == target) continue;
        it.open = still ? target : (target > it.open ? std::min(target, it.open + dt / kReveal) : std::max(target, it.open - dt / kReveal));
        moving = true;
    }
    for (size_t i = 0; i < bodies_.size(); ++i) {
        Body_& b = bodies_[i];
        const bool hov = Enabled() && hovered_ && hot_body_ == static_cast<int>(i);
        const bool down = pressed_ && down_body_ == static_cast<int>(i);
        const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(std::max(b.w, b.h), 1.0f);
        const float target = down ? std::min(kit::kPressScale, max_scale) : (hov ? std::min(kit::kHoverScale, max_scale) : 1.0f);
        if (still) {
            b.hover_x.Snap(hov ? 1.0f : 0.0f);
            b.hover_y.Snap(hov ? 1.0f : 0.0f);
            b.press.Snap(down ? 1.0f : 0.0f);
            b.scale.Snap(target);
            continue;
        }
        moving = b.hover_x.Step(hov ? 1.0f : 0.0f, kit::kHoverX, dt) || moving;
        moving = b.hover_y.Step(hov ? 1.0f : 0.0f, kit::kHoverY, dt) || moving;
        moving = b.press.Step(down ? 1.0f : 0.0f, kit::kPress, dt) || moving;
        moving = b.scale.Step(target, kit::kPress, dt) || moving;
    }
    return moving;
}

} // namespace lg
