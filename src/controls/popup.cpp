// popup.cpp —— 液态玻璃弹出面。动作逐项照抄 glass-popup.tsx（createMorph：stretch / morph 两种开法）
// 与 engine.ts（GOOEY / MORPH / GLOW / MORPH_GLOW / QUICK）；数值不要随手调。
#include "engine/typography.h"
#include "lg/Popup.h"
#include "lg/Type.h"

#include <chrono>
#include <cwctype>
#include "lg/Core.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace lg {

namespace {
constexpr uint32_t kVkTab = 0x09;
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkEscape = 0x1B;
constexpr uint32_t kVkSpace = 0x20;
constexpr uint32_t kVkEnd = 0x23;
constexpr uint32_t kVkHome = 0x24;
constexpr uint32_t kVkLeft = 0x25;
constexpr uint32_t kVkRight = 0x27;
constexpr uint32_t kVkUp = 0x26;
constexpr uint32_t kVkDown = 0x28;

constexpr float kLabelLine = 20.0f;   // text-sm 行高
constexpr float kLabelGap = 8.0f;     // gap-2
constexpr float kIcon = 16.0f;        // [&_svg]:size-4
constexpr float kItemH = 40.0f;       // h-10
constexpr float kItemR = 16.0f;       // rounded-2xl
constexpr float kItemPadX = 14.0f;    // px-3.5
constexpr float kItemGap = 10.0f;     // gap-2.5
constexpr float kSeparatorH = 9.0f;   // my-1 + h-px
constexpr float kContentGap = 12.0f;  // Popover gap-3
constexpr float kCloseGap = 6.0f;     // gap-1.5
constexpr float kTitleLine = 24.0f;   // text-base
constexpr float kTextLine = 22.75f;   // text-sm leading-relaxed
constexpr float kGroupLabelH = 28.0f;  // Menu Label：pt-2 + text-xs 行高 16 + pb-1
// engine.ts MENU（grow）
constexpr float kMenuOpen = 0.94f, kMenuOpenBounce = 0.18f;
constexpr float kMenuClose = 0.56f, kMenuCloseBounce = 0.1f;
constexpr float kQuickMenuOpen = 0.4f, kQuickMenuClose = 0.27f;
constexpr float kMenuLead = 1.6f, kMenuFollow = 1.4f;
constexpr float kMenuRound = 0.34f, kMenuRoundFrom = 0.35f, kMenuRoundUntil = 0.8f;
constexpr float kMenuLabelFrom = 0.02f, kMenuLabelTo = 0.3f;
constexpr float kMenuContentFrom = 0.4f, kMenuContentTo = 0.9f;
constexpr float kMenuCloseFade = 0.12f;
constexpr float kMenuFrostFrom = 0.0f, kMenuFrostTo = 0.3f;
constexpr float kMenuLabelBlur = 3.0f, kMenuContentBlur = 6.0f;   // MENU：控件标签离开时的模糊、内容出场的模糊（CSS px）
constexpr float kMorphContentBlur = 5.5f;                       // MORPH：内容从这么糊聚焦
constexpr float kSoftMin = 1.25f;   // SOFT_MIN = 2 设备像素（按 1.5 倍缩放折算）：更小的模糊不画

// engine.ts GOOEY
constexpr float kWeight = 6.0f;
constexpr float kOpenSpeed = 11.0f;
constexpr float kCloseSpeed = 26.0f;
constexpr float kDetachAt = 0.1f;
constexpr float kSnapSpeed = 5.6f;
constexpr float kNeckSoftness = 50.0f;
constexpr float kNeckPull = 11.0f;
constexpr float kKick = 6.0f;
constexpr float kRecoilSpeed = 4.0f;
constexpr float kTriggerSag = 6.0f;
constexpr float kItemsAt = 0.85f;
constexpr float kItemsGap = 0.06f;
constexpr float kItemsFade = 0.22f;
constexpr float kSmallNeckSoftness = 14.0f;
constexpr float kSmallNeck = 0.6f;
constexpr float kSmallNeckWide = 1.2f;
// glass-popup.tsx
constexpr kit::SpringParam kAttach{28.0f, 1.0f};
constexpr kit::SpringParam kLetGo{16.0f, 1.0f};
constexpr float kNearEdge = 0.3f;
constexpr float kListOut = 0.07f;
constexpr float kSettle = 0.16f;
constexpr float kMaxStretch = 1.06f;
constexpr float kLetterTime = 0.4f;   // LETTER
constexpr float kLetterGap = 0.01f;
// engine.ts MORPH
constexpr float kMorphOpenSpeed = 30.0f;
constexpr float kMorphCrossSpeed = 16.0f;
constexpr float kMorphCrossDamping = 0.58f;
constexpr float kMorphCalmSpeed = 12.0f;
constexpr float kMorphLabelOut = 0.02f;
constexpr float kMorphContentFade = 0.75f;
constexpr float kMorphCornersFrom = 0.3f;
constexpr float kMorphWeight = 8.0f;
constexpr float kMorphKick = 8.0f;
constexpr float kMorphSwingSpeed = 17.5f;
constexpr float kMorphSwingDamping = 0.6f;
constexpr float kMorphThrow = 80.0f;
constexpr float kMorphOpenDelay = 0.1f;
constexpr float kMorphDrop = 60.0f;
constexpr float kMorphDropDelay = 0.2f;
constexpr float kMorphDropSpeed = 9.0f;
constexpr float kMorphCloseSpeed = 14.0f;
constexpr float kMorphCloseFade = 0.12f;
constexpr float kMorphCloseGlowReach = 1.0f;
constexpr float kMorphFrostTo = 0.05f;
// engine.ts QUICK
constexpr float kQuickStretchOpen = 2.12f, kQuickStretchClose = 1.12f;
constexpr float kQuickMorphOpen = 3.4f, kQuickMorphClose = 2.08f;
// engine.ts GLOW（选择光与打开光）
constexpr float kGlowSelect = 0.45f;
constexpr float kSelectReach = 1.6f;
constexpr float kSelectSpread = 1.2f;
constexpr float kSelectLeave = 0.5f;
constexpr float kGlowCover = 0.9f;
constexpr float kGlowCoverFade = 10.0f;
constexpr float kMorphGlowStack = 3.5f;
constexpr float kMorphGlowHold = 0.5f;
// glass-popup.tsx CARD / LINE：弹出面的玻璃
constexpr float kCardTint = 0.6f;
constexpr float kFrostMix = 0.89f;
constexpr float kFrostEdge = 1.15f;
constexpr float kLineWidthCss = 0.3f;
// 子菜单（网站 GlassMenuSubContent；流出的方式按 MENU 的 grow 语法设计：远边 1−(1−p)^1.6 领先、近边 p^1.4 跟着）
constexpr float kSubOffset = 8.0f;            // 子卡与菜单卡之间的缝（sideOffset）
constexpr float kSubNeck = 30.0f;             // 刚流出时与菜单卡的融合半径：颈部随后拉细、断开
constexpr kit::SpringParam kSubOpen{11.5f, 0.74f};    // 略冲过头再落定
constexpr kit::SpringParam kSubClose{18.0f, 1.0f};
constexpr kit::SpringParam kSubDrop{30.0f, 1.0f};     // 整个菜单在关：子卡先快速流回

float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
bool Inside(const lg::Rect& r, lg::Point p) noexcept {
    return p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom();
}

// glass-popup.tsx fitIn：w × h（半尺寸）的盒子要缩多少才能放进圆角玻璃 g。
float FitIn(float ghx, float ghy, float gr, float w, float h) {
    const float r = std::min({gr, ghx, ghy});
    auto inside = [&](float k) {
        const float dx = w * k, dy = h * k;
        if (dx > ghx + 0.5f || dy > ghy + 0.5f) return false;
        const float qx = dx - (ghx - r), qy = dy - (ghy - r);
        return qx <= 0.0f || qy <= 0.0f || qx * qx + qy * qy <= (r + 0.5f) * (r + 0.5f);
    };
    if (inside(1.0f)) return 1.0f;
    float lo = 0.2f, hi = 1.0f;
    for (int i = 0; i < 12; ++i) {
        const float mid = (lo + hi) * 0.5f;
        if (inside(mid)) lo = mid;
        else hi = mid;
    }
    return lo;
}

constexpr lg::Color Hex(uint32_t rgb) noexcept {
    return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f, 1.0f};
}

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}

// 选中值用蓝色玻璃保留，鼠标掠过其他项时只铺一层中性高光，键盘另有细描边。
void PaintMenuRow(lg::Painter& painter, const PageColors& page, const lg::Rect& r, bool selected,
                  bool hot, bool keyboard, float alpha, bool soft = false) {
    if (r.w < 2.0f || r.h < 2.0f || (!selected && !hot)) return;
    const auto row = r.Inset(0.75f, 1.0f);
    const float radius = std::min(kItemR, row.h * 0.36f);
    const auto tint = selected ? page.ring : page.foreground;
    const float strength = selected ? (page.dark ? 0.32f : 0.18f) : (soft ? (page.dark ? 0.13f : 0.085f) : 0.11f);
    painter.FillRoundedRectLinear(row, radius, WithAlpha(tint, strength * 0.65f * alpha), WithAlpha(tint, strength * alpha));
    if (selected || keyboard)
        painter.StrokeRoundedRect(row, radius, WithAlpha(page.ring, alpha * (keyboard ? 0.88f : 0.38f)), keyboard ? 1.5f : 0.85f);
}
}  // namespace

Popup::~Popup() { Detach(); }

void Popup::ItemsChanged() {
    laid_ = false;
    content_width_ = -1.0f;
    selected_hint_ = highlight_ = press_slot_ = -1;
    drag_offset_ = -1.0f;
    scroll_ = 0.0f;
    if (open_) {
        if (items_.empty()) Close();
        else Layout();
    }
    Repaint();
}

// ---- 尺寸与布局 ----

lg::Size Popup::Measure(lg::Size available, const lg::Theme&) {
    label_.Set(label_text_, type::kBody, type::kMedium);
    value_run_.Set(TriggerText(), look_.font, look_.weight);
    const float top = label_text_.empty() ? 0.0f : kLabelLine + kLabelGap;
    float w = look_.width;
    if (w <= 0.0f) {
        if (look_.icon_only) w = look_.height;
        else {
            w = look_.pad_l + look_.pad_r + value_run_.Size().w;
            if (look_.lead != Icon::None) w += kIcon + (value_run_.Empty() ? 0.0f : look_.gap);
            if (look_.chevron) w += look_.gap + kIcon;
        }
    }
    // 等高列表的宽高由 Layout 校验。父级重新测量不应丢弃整张选项表。
    if (look_.max_list <= 0.0f) laid_ = false;
    return {rt::Bounded(available.w) ? std::min(w, available.w) : w, top + look_.height};
}

float Popup::NaturalPanelWidth() {
    if (look_.panel_width > 0.0f) return look_.panel_width;
    if (content_width_ >= 0.0f) {
        return std::max(look_.min_width, std::ceil(content_width_ + look_.pad * 2.0f));
    }
    float w = 0.0f;
    TextRun probe;
    for (const PopupItem& it : items_) {
        if (it.kind != PopupItemKind::Option && it.kind != PopupItemKind::Action && it.kind != PopupItemKind::Check &&
            it.kind != PopupItemKind::Radio && it.kind != PopupItemKind::Sub) {
            continue;
        }
        probe.Set(it.label, 15.0f, it.kind == PopupItemKind::Option ? 600 : 500);
        float iw = kItemPadX * 2.0f + probe.Size().w;
        if (it.icon != Icon::None) iw += kIcon + kItemGap;
        if (it.kind == PopupItemKind::Check || it.kind == PopupItemKind::Radio || it.kind == PopupItemKind::Sub) {
            iw += 16.0f + kIcon;   // ml-auto pl-4（Sub：右侧 ›）
        }
        if (!it.shortcut.empty()) {
            probe.Set(it.shortcut, type::kCaption, type::kRegular);
            iw += 24.0f + probe.Size().w;   // ml-auto pl-6
        }
        w = std::max(w, iw);
    }
    content_width_ = w;
    return std::max(look_.min_width, std::ceil(w + look_.pad * 2.0f));
}

void Popup::Layout() {
    const uint32_t font_generation = engine::FontGeneration();
    if (layout_font_generation_ != font_generation) {
        layout_font_generation_ = font_generation;
        slot_runs_.clear();
        side_runs_.clear();
        content_width_ = -1.0f;
        laid_ = false;
    }
    float want_w = look_.match_width ? absolute_.w : NaturalPanelWidth();
    if (look_.match_width && host_) {
        // 小列的下拉面板可以比触发器宽。不能为计算宽度而遍历测量几千个选项。
        const float room = std::max(1.0f, host_->AbsoluteBounds().w - 16.0f);
        want_w = std::min(room, std::max(want_w, 136.0f));
    }
    float limit = look_.max_list;
    if (limit > 0.0f && host_) {
        const auto a = TriggerRect(), hb = host_->AbsoluteBounds();
        const float space = std::max(a.y - hb.y, hb.Bottom() - a.Bottom()) - 8.0f - look_.side_offset - look_.pad * 2;
        limit = std::min(limit, std::max(1.0f, std::floor(space / look_.row_height)) * look_.row_height);
    }
    if (laid_ && std::fabs(want_w - panel_w_) < 0.01f && list_limit_ == limit) return;
    list_limit_ = limit;
    laid_ = true;
    panel_w_ = want_w;
    const float iw = std::max(0.0f, panel_w_ - look_.pad * 2.0f);
    slots_.clear();
    slots_.reserve(items_.size());
    run_base_.clear();
    run_base_.reserve(items_.size());
    int runs = 0;
    float y = 0.0f;
    TextRun probe;
    PopupItemKind prev = PopupItemKind::Separator;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const PopupItem& it = items_[i];
        Slot s;
        s.item = i;
        float h = look_.row_height;
        if (!look_.list && !slots_.empty()) {
            // Popover：gap-3；说明紧跟标题（-mt-2）；关闭按钮之间 gap-1.5。
            float gap = kContentGap;
            if (it.kind == PopupItemKind::Close && prev == PopupItemKind::Close) gap = kCloseGap;
            else if (it.kind == PopupItemKind::Text && prev == PopupItemKind::Title) gap = kContentGap - 8.0f;
            y += gap;
        }
        switch (it.kind) {
        case PopupItemKind::Separator: h = kSeparatorH; break;
        case PopupItemKind::Title: h = kTitleLine; break;
        case PopupItemKind::Label: h = kGroupLabelH; break;
        case PopupItemKind::Text: {
            // 按词换行（px-1：两侧各 4）。
            const float max_w = iw - 8.0f;
            std::wstring line;
            size_t pos = 0;
            const std::wstring& t = it.label;
            while (pos <= t.size()) {
                size_t next = t.find(L' ', pos);
                if (next == std::wstring::npos) next = t.size();
                const std::wstring word = t.substr(pos, next - pos);
                const std::wstring cand = line.empty() ? word : line + L" " + word;
                probe.Set(cand, type::kBody, type::kRegular);
                if (!line.empty() && probe.Size().w > max_w) {
                    s.lines.push_back(line);
                    line = word;
                } else {
                    line = cand;
                }
                pos = next + 1;
            }
            if (!line.empty()) s.lines.push_back(line);
            h = kTextLine * static_cast<float>(std::max<size_t>(s.lines.size(), 1));
            break;
        }
        default: break;
        }
        s.r = {0.0f, y, iw, h};
        y += h;
        run_base_.push_back(runs);
        runs += it.kind == PopupItemKind::Text ? static_cast<int>(std::max<size_t>(s.lines.size(), 1)) : 1;
        slots_.push_back(std::move(s));
        prev = it.kind;
    }
    scroll_max_ = limit > 0.0f ? std::max(0.0f, y - limit) : 0.0f;
    // 等高选项一项一行，循环复用可见范围。多行说明仍保留每段独立的排版。
    const bool bounded = scroll_max_ > 0 && static_cast<size_t>(runs) == slots_.size();
    const size_t visible = bounded ? static_cast<size_t>(std::ceil(limit / look_.row_height)) + 1 : slots_.size();
    slot_runs_.resize(bounded ? visible : static_cast<size_t>(runs));
    side_runs_.resize(visible);
    panel_h_ = y - scroll_max_ + look_.pad * 2.0f;
    scroll_ = std::min(scroll_, scroll_max_);
    RevealHighlight();
}

lg::Rect Popup::TriggerRect() const {
    const float top = label_text_.empty() ? 0.0f : kLabelLine + kLabelGap;
    return {absolute_.x, absolute_.y + top, absolute_.w, look_.height};
}

lg::Rect Popup::PanelRect(const lg::Rect& a) const {
    const float w = panel_w_, h = panel_h_;
    lg::Rect c{a.x + (a.w - w) * 0.5f, a.y + (a.h - h) * 0.5f, w, h};
    if (Morphs() && look_.over == PopupOver::Edge) {
        // 边对边：顶边对齐控件顶边、朝下长；下方放不下且上方放得下时底边对齐控件底边、朝上长。
        c.y = a.y;
        if (host_) {
            const lg::Rect& hb = host_->AbsoluteBounds();
            if (c.Bottom() > hb.Bottom() - 8.0f && a.Bottom() - h >= hb.y + 8.0f) c.y = a.Bottom() - h;
        }
    } else if (!Morphs()) {
        // side（默认下方）+ align；主边放不下且对面放得下时翻过去（UI SDK 的定位，collision padding 8）。
        const float off = look_.side_offset;
        const PopupAlign al = look_.align != PopupAlign::Auto ? look_.align
                                                              : (look_.align_start ? PopupAlign::Start : PopupAlign::Center);
        const bool vertical = look_.side == PopupSide::Bottom || look_.side == PopupSide::Top;
        auto along = [&](float lo, float len, float size) {
            return al == PopupAlign::Start ? lo : al == PopupAlign::End ? lo + len - size : lo + (len - size) * 0.5f;
        };
        auto put = [&](PopupSide sd) {
            lg::Rect r{0.0f, 0.0f, w, h};
            if (sd == PopupSide::Bottom || sd == PopupSide::Top) {
                r.x = along(a.x, a.w, w);
                r.y = sd == PopupSide::Bottom ? a.Bottom() + off : a.y - off - h;
            } else {
                r.y = along(a.y, a.h, h);
                r.x = sd == PopupSide::Right ? a.Right() + off : a.x - off - w;
            }
            return r;
        };
        auto fits = [&](const lg::Rect& r, const lg::Rect& hb) {
            return vertical ? (r.y >= hb.y + 8.0f && r.Bottom() <= hb.Bottom() - 8.0f)
                            : (r.x >= hb.x + 8.0f && r.Right() <= hb.Right() - 8.0f);
        };
        auto opposite = [](PopupSide sd) {
            switch (sd) {
            case PopupSide::Bottom: return PopupSide::Top;
            case PopupSide::Top: return PopupSide::Bottom;
            case PopupSide::Left: return PopupSide::Right;
            default: return PopupSide::Left;
            }
        };
        c = put(look_.side);
        if (host_) {
            const lg::Rect& hb = host_->AbsoluteBounds();
            const lg::Rect flip = put(opposite(look_.side));
            if (!fits(c, hb) && fits(flip, hb)) c = flip;
            if (!vertical) {   // 左右两边：竖直方向保持在宿主里
                c.y = std::clamp(c.y, hb.y + 8.0f, std::max(hb.y + 8.0f, hb.Bottom() - 8.0f - h));
                return c;
            }
            // 上下两边：沿边方向平移回宿主里（collision shift，碰撞边距 8）——靠窗口右缘的“更多”按钮、
            // 右键在右缘附近打开的菜单不再伸出窗口；两边都放不下时竖直方向也夹回宿主。
            c.x = std::clamp(c.x, hb.x + 8.0f, std::max(hb.x + 8.0f, hb.Right() - 8.0f - w));
            if (!fits(c, hb)) c.y = std::clamp(c.y, hb.y + 8.0f, std::max(hb.y + 8.0f, hb.Bottom() - 8.0f - h));
        }
    }
    return c;
}

lg::Rect Popup::SlotRect(const lg::Rect& c, int i) const {
    const lg::Rect& r = slots_[static_cast<size_t>(i)].r;
    return {c.x + look_.pad + r.x, c.y + look_.pad + r.y - scroll_, std::max(0.0f, r.w - (scroll_max_ > 0.0f ? 8.0f : 0.0f)), r.h};
}

// 限高列表仅含等高选项。绘制、命中和入场时钟共用同一可见范围。
int Popup::FirstVisible() const { return static_cast<int>(scroll_ / look_.row_height); }

int Popup::VisibleCount() const {
    if (scroll_max_ <= 0.0f) return static_cast<int>(slots_.size());
    return std::min(static_cast<int>(slots_.size()) - FirstVisible(), static_cast<int>(list_limit_ / look_.row_height) + 1);
}

void Popup::RevealHighlight() {
    if (scroll_max_ <= 0.0f || !Pickable(highlight_)) return;
    const auto& r = slots_[static_cast<size_t>(highlight_)].r;
    scroll_ = std::clamp(scroll_, r.Bottom() - list_limit_, r.y);
}

lg::Rect Popup::Thumb(const lg::Rect& c) const {
    const auto view = c.Inset(look_.pad, look_.pad);
    return rt::MakeScrollThumb(view, list_limit_ + scroll_max_, scroll_, drag_offset_ >= 0.0f ? 1.0f : 0.5f,
                               true, 4.0f, 0.0f, 14.0f).rect;
}

void Popup::DragThumb(const lg::Rect& c, float y) {
    const float travel = list_limit_ - 8.0f - Thumb(c).h;
    if (travel <= 0.0f) return;
    scroll_ = scroll_max_ * kit::Saturate((y - c.y - look_.pad - 4.0f - drag_offset_) / travel);
    highlight_ = press_slot_ = -1;
    Repaint();
}

bool Popup::TopWheel(lg::Point p, float delta) {
    if (!open_ || scroll_max_ <= 0.0f || !Inside(PanelRect(TriggerRect()), p)) return false;
    by_key_ = false;
    scroll_ = std::clamp(scroll_ - delta * 2.0f * look_.row_height, 0.0f, scroll_max_);
    press_slot_ = -1;
    highlight_ = SlotAt(p);
    Repaint();
    return true;
}

bool Popup::Pickable(int i) const {
    if (i < 0 || i >= static_cast<int>(slots_.size())) return false;
    const PopupItem& it = items_[static_cast<size_t>(slots_[static_cast<size_t>(i)].item)];
    return !it.disabled && (it.kind == PopupItemKind::Option || it.kind == PopupItemKind::Action ||
                            it.kind == PopupItemKind::Close || it.kind == PopupItemKind::Check ||
                            it.kind == PopupItemKind::Radio || it.kind == PopupItemKind::Sub);
}

int Popup::SlotAt(lg::Point p) const {
    if (!attached_ || !open_) return -1;
    const lg::Rect c = PanelRect(TriggerRect());
    if (!Inside(c.Inset(look_.pad, look_.pad), p)) return -1;
    const int end = FirstVisible() + VisibleCount();
    for (int i = FirstVisible(); i < end; ++i) {
        if (Pickable(i) && Inside(SlotRect(c, i), p)) return i;
    }
    return -1;
}

int Popup::FirstPickable(int from, int step) const {
    const int n = static_cast<int>(slots_.size());
    for (int i = from; i >= 0 && i < n; i += step) {
        if (Pickable(i)) return i;
    }
    return -1;
}

kit::GlowSet Popup::GlowTune(float* cover_until) const {
    const lg::Rect a = TriggerRect();
    const float compact = 1.0f - kit::Smooth(2.0f, 2.4f, a.w / std::max(a.h, 1.0f));
    kit::GlowSet t = kit::kGlow;
    const kit::GlowSet& s = kit::kGlowSmall;
    t.reach = Lerp(t.reach, s.reach, compact);
    t.spread = Lerp(t.spread, s.spread, compact);
    t.rise_speed = Lerp(t.rise_speed, s.rise_speed, compact);
    if (Morphs()) {   // MORPH_GLOW：停得更久、叠得更高
        t.stack = kMorphGlowStack;
        t.hold = kMorphGlowHold;
    }
    if (cover_until) *cover_until = Lerp(0.1f, 0.5f, compact);
    return t;
}

// ---- 几何 ----

Popup::Frame Popup::Geometry() const {
    Frame f;
    f.a = TriggerRect();
    const lg::Rect& a = f.a;
    const bool morphs = Morphs();
    // 触发器按 swPress 放大（夹到 6px）并按悬停错相膨胀，按住时被拖拽拉长。
    const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(a.w, 1.0f);
    const float sk = Lerp(1.0f, std::min(kit::kPressScale, max_scale), std::clamp(sw_press_.x, -0.12f, 1.15f));
    const float grow = a.h * kit::kHoverGrow;
    f.sc = std::max(0.5f, sw_scale_.x);
    f.pull_x = pull_.x.x;
    f.pull_y = pull_.y.x;
    const float b = Stretches() ? std::clamp(bridge_.x, 0.0f, 1.1f) : 0.0f;
    // 回弹按 1/128 取整（网站：尾巴很长，同一帧画一次）。
    const float thrown = std::round(recoil_.x * 128.0f) / 128.0f;
    const float rc = Stretches() ? thrown : 0.0f;  // Morph：整个被甩开，不被挤扁
    f.has_panel = attached_ && !slots_.empty();
    if (f.has_panel) {
        f.c = PanelRect(a);
        f.dir = f.c.y < a.y ? -1.0f : 1.0f;
    }
    // 连着时触发器向面板下垂（6px）并被拉扁；断开时被甩开。
    const float hold = f.has_panel && !morphs ? b * kit::Smooth(0.0f, 0.6f, kit::Saturate(open_s_.x)) : 0.0f;
    f.cx = a.x + a.w * 0.5f + f.pull_x;
    f.cy = a.y + a.h * 0.5f + f.dir * kTriggerSag * hold + f.pull_y + (morphs ? look_.way * kMorphThrow * thrown : 0.0f);
    f.hx = ((a.w * 0.5f) * sk + grow * sw_x_.x) * pull_.sx - 1.5f * hold + 3.2f * rc;
    f.hy = ((a.h * 0.5f) * sk + grow * sw_y_.x) * pull_.sy + hold - 2.0f * rc;
    f.sway_y = f.cy - (a.y + a.h * 0.5f) - f.pull_y;
    f.sway_sx = 1.0f + (3.2f * rc - 1.5f * hold) / (a.w * 0.5f);
    f.sway_sy = 1.0f + (hold - 2.0f * rc) / (a.h * 0.5f);
    f.t = kit::Saturate(open_s_.x);

    if (f.has_panel && Grows()) {
        // Grow：一个形状。控件此刻的轮廓（悬停膨胀或不）长成面板的框，面板所在的一边领先。
        const lg::Rect& c = f.c;
        const float p = open_s_.x;
        const bool apart_y = c.y >= a.Bottom() - 0.5f || c.Bottom() <= a.y + 0.5f;
        const bool apart_x = c.x >= a.Right() - 0.5f || c.Right() <= a.x + 0.5f;
        const float ccx = c.x + c.w * 0.5f, ccy = c.y + c.h * 0.5f;
        const float off_x = std::fabs(ccx - f.cx) / std::max(c.w, 1.0f);
        const float off_y = std::fabs(ccy - f.cy) / std::max(c.h, 1.0f);
        const bool along_y = apart_y == apart_x ? off_y >= off_x : apart_y;
        // 过了终点照弹簧走：形状略冲过自己的框再回来。
        auto ease = [p](bool leads) {
            return p >= 1.0f ? p : (leads ? 1.0f - std::pow(1.0f - std::max(p, 0.0f), kMenuLead)
                                          : std::pow(std::max(p, 0.0f), kMenuFollow));
        };
        const float px = ease(!along_y), py = ease(along_y);
        const float hx = std::max(Lerp(f.hx, c.w * 0.5f, px), 0.5f);
        const float hy = std::max(Lerp(f.hy, c.h * 0.5f, py), 0.5f);
        const float cx = Lerp(f.cx, ccx, px);
        const float cy = Lerp(f.cy, ccy, py);
        // 圆角：从控件的（胶囊）到面板自己的，途中不小于短边的 0.34 倍。
        const float half = std::min(hx, hy);
        const float far_t = kit::Saturate(p);
        const float own = Lerp(std::min(f.hx, f.hy), std::min(look_.radius, half), far_t);
        const float round = std::min(half, std::max(own, 2.0f * kMenuRound * half));
        f.br = std::min(half, Lerp(own, round, 1.0f - kit::Smooth(kMenuRoundFrom, kMenuRoundUntil, far_t)));
        f.bx = cx;
        f.by = cy;
        f.bhx = hx;
        f.bhy = hy;
        f.k = 0.05f;
        f.out = kit::Smooth(0.0f, 48.0f, 2.0f * std::max(hx - f.hx, hy - f.hy));
        f.card = kit::Smooth(kMenuFrostFrom, kMenuFrostTo, f.t);
        f.blob = f.t > 0.004f || open_;
        f.parted = false;
        f.label = 1.0f - kit::Smooth(kMenuLabelFrom, kMenuLabelTo, f.t);
    } else if (f.has_panel && Stretches()) {
        const lg::Rect& c = f.c;
        const float y = std::clamp(open_s_.x, -0.04f, 1.08f);
        const float t = f.t;
        const float dir = f.dir;
        const float edge = dir < 0.0f ? a.y : a.Bottom();
        const float panel_near = dir < 0.0f ? c.Bottom() : c.y;
        const float panel_far = dir < 0.0f ? c.y : c.Bottom();
        // 面板从触发器里面出发：近边先越过缝隙，桥还连着时向触发器回靠（neckPull）。
        const float near_y = Lerp(edge - dir * 6.0f, panel_near - dir * kNeckPull * b, kit::Smooth(0.0f, kNearEdge, t));
        const float far_y = Lerp(edge - dir, panel_far, y);
        f.bhx = Lerp(a.w * 0.3f, c.w * 0.5f, y) * (1.0f - 0.012f * rc);
        f.bhy = std::max(std::fabs(far_y - near_y) * 0.5f, 0.5f);
        f.out = kit::Smooth(0.0f, 48.0f, dir * (far_y - edge));
        // 融合半径随面板伸出的长度增长：伸出前满强度会把触发器鼓起来，没有则两块之间是一道折痕。
        const float compact = 1.0f - kit::Smooth(2.0f, 2.4f, a.w / std::max(a.h, 1.0f));
        f.k = std::max(Lerp(kNeckSoftness, kSmallNeckSoftness, compact) * b *
                           kit::Smooth(0.0f, 90.0f, dir * (far_y - edge)),
                       0.05f);
        // 两条相对的边：融合半径大于两倍缝隙时还连着。
        f.joined = f.k > 2.0f * std::max(dir * (near_y - (f.cy + dir * f.hy)), 0.0f);
        f.bx = Lerp(f.cx, c.x + c.w * 0.5f, t);
        f.by = (near_y + far_y) * 0.5f;
        // 连着时更圆：表面张力随颈部一起松开。
        f.br = std::min({Lerp(look_.radius, look_.radius * 1.8f, b), f.bhx, f.bhy});
        // 桥一开始横跨整个触发器，随后收成中间的一道颈。
        f.neck_x = f.cx;
        f.neck_w = std::max(a.w * Lerp(0.2f, 0.6f, kit::Saturate(b)),
                            compact * a.h * Lerp(kSmallNeck, kSmallNeckWide, kit::Saturate(b)));
        f.card = (1.0f - kit::Smooth(0.0f, 0.35f, kit::Saturate(b))) * kit::Smooth(0.35f, 0.8f, t);
        f.parted = f.card > 0.0f && !f.joined;
        // 面板伸出触发器之前没有第二块（避免面板材质在触发器里面露出一小块）。
        f.blob = f.out > 0.0f && (t > 0.004f || open_);
    } else if (f.has_panel) {
        // Morph：同样两块玻璃，面板就从控件本身长出来——从控件的框长到自己的框，
        // 走得远的一边（open）领先，另一边（cross）跟着；一路是卡片的玻璃。
        const lg::Rect& c = f.c;
        const float ccx = c.x + c.w * 0.5f, ccy = c.y + c.h * 0.5f;
        const bool tall = std::fabs(c.h - a.h) >= std::fabs(c.w - a.w);
        const float lead = open_s_.x, follow = cross_.x;
        const float hx = std::max(Lerp(f.hx, c.w * 0.5f, tall ? follow : lead), 1.0f);
        const float hy = std::max(Lerp(f.hy, c.h * 0.5f, tall ? lead : follow), 1.0f);
        const float cx = Lerp(f.cx, ccx, tall ? follow : lead);
        // 长大时被带到原位上方 60px（从下方来则在下方），随后在自己的软弹簧上落进去。
        const float cl = kit::Saturate(lead);
        const float cy = Lerp(f.cy, ccy, tall ? lead : follow) - look_.way * kMorphDrop * (cl - std::min(drop_.x, cl));
        // 长大时一路圆润；落定时才是自己的圆角。
        const float r = std::min({Lerp(std::min(hx, hy), look_.radius, kit::Smooth(kMorphCornersFrom, 1.0f, kit::Saturate(calm_.x))),
                                  hx, hy});
        f.bx = cx;
        f.by = cy;
        f.bhx = hx;
        f.bhy = hy;
        f.br = r;
        f.k = 0.05f;
        f.out = kit::Smooth(0.0f, 48.0f, 2.0f * std::max(hx - f.hx, hy - f.hy));
        // 内容随玻璃一样大（各边最多偏离均匀缩放 1.06 倍），角上放不进圆角时再缩一点。
        const float fx = hx / std::max(c.w * 0.5f, 1.0f), fy = hy / std::max(c.h * 0.5f, 1.0f);
        const float even = std::sqrt(std::max(fx * fy, 1e-6f));
        const float zx = std::clamp(even * std::clamp(fx / even, 1.0f / kMaxStretch, kMaxStretch), 0.1f, 1.5f);
        const float zy = std::clamp(even * std::clamp(fy / even, 1.0f / kMaxStretch, kMaxStretch), 0.1f, 1.5f);
        const float lw = (c.w - look_.pad * 2.0f) * 0.5f, lh = (c.h - look_.pad * 2.0f) * 0.5f;
        const float fit = FitIn(hx, hy, r, lw * zx, lh * zy);
        f.kx = zx * fit;
        f.ky = zy * fit;
        f.rx = cx - ccx;
        f.ry = cy - ccy;
        f.card = kit::Smooth(0.0f, kMorphFrostTo, kit::Saturate(calm_.x));
        f.blob = f.t > 0.004f || open_;
        f.parted = f.blob && f.card >= 0.999f;
        f.label = 1.0f - kit::Smooth(0.0f, kMorphLabelOut, f.t);
    }

    // 光（GLOW）：打开它的那一下随面板长大直到盖住整块；列表里的选择光留在选择处，并随面板离开。
    if (glow_.x > 0.004f) {
        const kit::GlowSet tune = GlowTune();
        const float wide = glow_wide_ && f.blob ? kit::Smooth(0.0f, 1.0f, f.t) : 0.0f;
        const float spreading = kit::Saturate(glow_spread_.x);
        const float reach = a.h * f.sc * (glow_list_ ? kSelectReach + kSelectSpread * spreading
                                                     : tune.reach + tune.spread * spreading);
        // Morph 的柔和关闭把选择光带回控件，在那里慢慢熄灭。
        const bool carried = morphs && glow_list_ && !open_;
        const float home = carried ? 1.0f - kit::Smooth(0.0f, 1.0f, f.t) : 0.0f;
        const float ox = f.blob ? f.bx - f.cx : 0.0f, oy = f.blob ? f.by - f.cy : 0.0f;
        f.lit_x = Lerp(Lerp(glow_at_.x, 0.0f, home), ox, wide);
        f.lit_y = Lerp(Lerp(glow_at_.y - f.sway_y, 0.0f, home), oy, wide);
        f.lit_r = Lerp(Lerp(reach, std::min(reach, a.h * f.sc * kMorphCloseGlowReach), home),
                       std::max(reach, 2.0f * kGlowCover * std::hypot(f.bhx, f.bhy)), wide);
        f.lit_amount = std::max(0.0f, glow_.x) * tune.amount *
                       (glow_list_ && !carried ? kit::Smooth(kSelectLeave, 1.0f, f.t) : 1.0f);
        f.lit_blob = glow_wide_ || glow_list_;
    }
    return f;
}

// ---- 弹簧 ----

bool Popup::StepItems(float goal, float dt, bool still, float fixed) {
    const float count = static_cast<float>(VisibleCount());
    if (Grows()) {
        // 整个列表一开始就在原位：玻璃盖过去时显出来；关上时内容先走（0.12 s）。
        const float follows = still ? goal : kit::Smooth(kMenuContentFrom, kMenuContentTo, kit::Saturate(open_s_.x));
        out_ = !still && goal <= 0.0f ? std::min(follows, std::max(0.0f, out_ - dt / kMenuCloseFade)) : follows;
        reveal_ = out_ > 0.0f ? 99.0f : 0.0f;
        return false;
    }
    if (Morphs()) {
        // 内容从一开始就在长大的玻璃里：随 calm 聚焦淡入，不排队；关上时内容先走（0.12 s）。
        const float follows = still ? goal : kit::Smooth(0.0f, kMorphContentFade, kit::Saturate(calm_.x));
        out_ = !still && goal <= 0.0f ? std::min(follows, std::max(0.0f, out_ - dt / kMorphCloseFade)) : follows;
        reveal_ = out_ > 0.0f ? 99.0f : 0.0f;
        return false;
    }
    if (fixed >= 0.0f) {
        // 倒放：列表停在开法里那一刻的样子，并先于玻璃淡出。
        reveal_ = fixed;
        out_ = std::max(0.0f, out_ - dt / kListOut);
    } else if (still) {
        reveal_ = goal > 0.0f ? 99.0f : 0.0f;
        out_ = goal;
    } else if (goal > 0.0f) {
        out_ = 1.0f;
        if (open_s_.x > kItemsAt) reveal_ = std::min(reveal_ + dt, 99.0f);
    } else {
        out_ = std::max(0.0f, out_ - dt / kListOut);
        if (out_ <= 0.0f) reveal_ = 0.0f;
    }
    const bool arriving = (goal > 0.0f || fixed >= 0.0f) && reveal_ < count * kItemsGap + kItemsFade;
    return goal > 0.0f ? arriving : out_ > 0.0f;
}

float Popup::ItemIn(int i) const {
    const float all = static_cast<float>(VisibleCount()) * kItemsGap + kItemsFade;
    return kit::Saturate((std::min(reveal_, all) - static_cast<float>(i) * kItemsGap) / kItemsFade);
}

bool Popup::AdvanceMorph(float dt, float goal) {
    // 关上（closeSoft）：所有边同一个无回弹弹簧，落地减速；控件不被甩、不膨胀、不亮。
    const kit::SpringParam back{kMorphCloseSpeed, 1.0f};
    if (goal > 0.0f && !pushed_) {
        pushed_ = true;
        // 回去的路上又打开：从原处接着走，不再甩、不再等。
        if (open_s_.x > 0.02f) waited_ = std::max(kMorphOpenDelay, kMorphDropDelay);
        else {
            waited_ = 0.0f;
            recoil_.v += kMorphKick / kMorphWeight;   // 按下的力量把控件甩下去
        }
    }
    if (goal <= 0.0f) pushed_ = false;
    // 面板等控件被甩出去（0.1 s）再从控件里长出来。
    const bool held = goal > 0.0f && waited_ < kMorphOpenDelay;
    if (goal > 0.0f) waited_ += dt;
    const bool m1 = held || open_s_.Step(goal, goal > 0.0f ? kit::SpringParam{kMorphOpenSpeed, 1.0f} : back, dt);
    const bool m2 = held || cross_.Step(goal, goal > 0.0f ? kit::SpringParam{kMorphCrossSpeed, kMorphCrossDamping} : back, dt);
    const bool m3 = held || calm_.Step(goal, goal > 0.0f ? kit::SpringParam{kMorphCalmSpeed, 1.0f} : back, dt);
    // 0.2 s 后面板在自己的软弹簧上落进原位。
    const bool falls = goal > 0.0f && waited_ >= kMorphDropDelay;
    const bool m5 = (goal > 0.0f && !falls) ||
                    drop_.Step(falls ? 1.0f : goal, goal > 0.0f ? kit::SpringParam{kMorphDropSpeed, 1.0f} : back, dt);
    bool m4 = recoil_.Step(0.0f, goal > 0.0f ? kit::SpringParam{kMorphSwingSpeed / std::sqrt(kMorphWeight), kMorphSwingDamping}
                                             : back, dt);
    if (m4 && std::fabs(recoil_.x) < 0.006f && std::fabs(recoil_.v) < 0.02f) {
        recoil_.Snap(0.0f);
        m4 = false;
    }
    StepItems(goal, dt, false);
    if (goal <= 0.0f && std::max({open_s_.x, cross_.x, calm_.x}) < 0.004f) {
        open_s_.Snap(0.0f);
        cross_.Snap(0.0f);
        calm_.Snap(0.0f);
        drop_.Snap(0.0f);
        if (!m4) recoil_.Snap(0.0f);
        out_ = 0.0f;
        reveal_ = 0.0f;
        landed_ = true;
        return m4;
    }
    landed_ = false;
    return m1 || m2 || m3 || m4 || m5;
}

bool Popup::AdvanceGrow(float dt, float goal) {
    // 一根弹簧两个方向：半路掉头，从原处带着原来的速度接着走。
    const float period = goal > 0.0f ? (quick_ ? kQuickMenuOpen : kMenuOpen) : (quick_ ? kQuickMenuClose : kMenuClose);
    const float bounce = goal > 0.0f ? kMenuOpenBounce : kMenuCloseBounce;
    const kit::SpringParam sp{6.2831853f / std::max(period, 0.05f), 1.0f - std::clamp(bounce, 0.0f, 0.95f)};
    bool moving = open_s_.Step(goal, sp, dt);
    StepItems(goal, dt, false);
    // 回到控件上、几乎静止：弹出面离开。
    if (goal <= 0.0f && open_s_.x <= 0.012f && std::fabs(open_s_.v) <= 0.15f) {
        open_s_.Snap(0.0f);
        if (!landed_) {
            landed_ = true;
            StepItems(0.0f, dt, true);
        }
        return false;
    }
    landed_ = false;
    return moving || (goal <= 0.0f && out_ > 0.0f);
}

bool Popup::Advance(float dt, bool still) {
    const float goal = open_ ? 1.0f : 0.0f;
    if (still) {
        open_s_.Snap(goal);
        cross_.Snap(goal);
        calm_.Snap(goal);
        drop_.Snap(goal);
        bridge_.Snap(0.0f);
        recoil_.Snap(0.0f);
        StepItems(goal, dt, true);
        rec_.clear();
        rewind_ = -1.0f;
        pushed_ = snapped_ = false;
        landed_ = goal <= 0.0f;
        return false;
    }
    if (goal > 0.0f && open_s_.x == 0.0f && !pushed_) {
        rec_.clear();
        rec_t_ = 0.0f;
    }
    if (Grows()) return AdvanceGrow(dt, goal);
    if (quick_) {
        dt *= Morphs() ? (goal > 0.0f ? kQuickMorphOpen : kQuickMorphClose)
                       : (goal > 0.0f ? kQuickStretchOpen : kQuickStretchClose);
    }
    if (Morphs()) return AdvanceMorph(dt, goal);
    // 关上 = 开法倒着放：同样的帧，反过来。
    if (goal <= 0.0f && rewind_ < 0.0f && rec_.size() > 1 && open_s_.x > 0.004f) {
        // 跳过已经静止的尾巴，那里没有看得见的东西可以倒回。
        const float shown = static_cast<float>(VisibleCount()) * kItemsGap + kItemsFade;
        size_t i = rec_.size() - 1;
        while (i > 0 && rec_[i].open >= 0.995f && rec_[i].bridge <= 0.02f && rec_[i].reveal >= shown) --i;
        rewind_ = rec_[std::min(i + 1, rec_.size() - 1)].t;
    }
    if (goal > 0.0f && rewind_ >= 0.0f) {
        // 倒放途中又打开：开法从这一帧接着走。
        const float at = rewind_;
        rec_.erase(std::remove_if(rec_.begin(), rec_.end(), [at](const Rec& r) { return r.t > at; }), rec_.end());
        rec_t_ = at;
        rewind_ = -1.0f;
        open_s_.v = bridge_.v = recoil_.v = 0.0f;
        pushed_ = open_s_.x > 0.02f;
    }
    if (rewind_ >= 0.0f) {
        rewind_ -= dt * (kCloseSpeed / kOpenSpeed);
        if (rewind_ <= 0.0f || rec_.size() < 2) {
            rewind_ = -1.0f;
            rec_.clear();
            open_s_.Snap(0.0f);
            bridge_.Snap(0.0f);
            recoil_.Snap(0.0f);
            pushed_ = snapped_ = was_joined_ = false;
            StepItems(0.0f, dt, true);
            return false;
        }
        size_t j = rec_.size() - 2;
        while (j > 0 && rec_[j].t > rewind_) --j;
        const Rec& f0 = rec_[j];
        const Rec& f1 = rec_[j + 1];
        const float u = kit::Saturate((rewind_ - f0.t) / std::max(f1.t - f0.t, 1e-4f));
        open_s_.x = Lerp(f0.open, f1.open, u);
        bridge_.x = Lerp(f0.bridge, f1.bridge, u);
        recoil_.x = Lerp(f0.rc, f1.rc, u);
        open_s_.v = bridge_.v = recoil_.v = 0.0f;
        snapped_ = f0.snapped;
        was_joined_ = joined_;
        StepItems(0.0f, dt, false, Lerp(f0.reveal, f1.reveal, u));
        return true;
    }
    const float kick = kKick / kWeight;
    const bool m1 = open_s_.Step(goal, goal > 0.0f ? kit::SpringParam{kOpenSpeed, 1.0f}
                                                     : kit::SpringParam{kCloseSpeed, 0.7f}, dt);
    const bool attached = goal > 0.0f ? open_s_.x < kDetachAt : true;
    const kit::SpringParam bs = attached || goal <= 0.0f ? kAttach
                                : (snapped_ ? kLetGo : kit::SpringParam{kSnapSpeed, 1.0f});
    const bool m2 = bridge_.Step(attached ? 1.0f : 0.0f, bs, dt);
    // 冲击：面板推出去、颈部断开、面板回撞。
    if (goal > 0.0f && !pushed_ && open_s_.x > 0.02f) {
        pushed_ = true;
        recoil_.v += kick * 0.5f;
    }
    if (goal <= 0.0f) pushed_ = snapped_ = false;
    if (was_joined_ && !joined_ && goal > 0.0f && !snapped_) {
        snapped_ = true;
        recoil_.v += kick;
    }
    if (!was_joined_ && joined_ && goal <= 0.0f) recoil_.v += kick * 0.5f;
    was_joined_ = joined_;
    bool m3 = recoil_.Step(0.0f, {kRecoilSpeed / std::sqrt(kWeight), 0.999f}, dt);
    if (m3 && std::fabs(recoil_.x) < 0.006f && std::fabs(recoil_.v) < 0.02f) {
        recoil_.Snap(0.0f);
        m3 = false;
    }
    const bool m4 = StepItems(goal, dt, false);
    const bool moving = m1 || m2 || m3 || m4;
    if (goal > 0.0f && moving && rec_.size() < 1500) {
        rec_t_ += dt;
        rec_.push_back({rec_t_, open_s_.x, bridge_.x, recoil_.x, reveal_, snapped_});
    }
    return moving;
}

bool Popup::StepSwell(float dt, bool still) {
    const bool shut = !open_ && open_s_.x < 0.004f;
    if (still) {
        sw_press_.Snap(0.0f);
        sw_x_.Snap(0.0f);
        sw_y_.Snap(0.0f);
        sw_scale_.Snap(1.0f);
        glow_.Snap(0.0f);
        glow_spread_.Snap(0.0f);
        glow_hold_ = 0.0f;
        settle_ = 0.0f;
        letters_ = -1.0f;
        was_shut_ = shut;
        return false;
    }
    // 弹出面刚收回：Stretch 的触发器像被悬停一样接住它再放开；Morph 的文字一个字一个字回来。
    if (shut && !was_shut_) {
        if (Morphs()) letters_ = 0.0f;
        else settle_ = kSettle;
    }
    if (!shut) letters_ = -1.0f;
    was_shut_ = shut;
    bool spelling = false;
    if (letters_ >= 0.0f) {
        letters_ += dt;
        const float all = kLetterTime + kLetterGap * static_cast<float>(TriggerText().size());
        if (letters_ >= all) letters_ = -1.0f;
        else spelling = true;
    }
    const bool greeting = settle_ > 0.0f;
    settle_ = std::max(0.0f, settle_ - dt);
    const lg::Rect a = TriggerRect();
    const bool over = pointer_.x >= 0.0f && pointer_.x <= absolute_.w && pointer_.y >= a.y - absolute_.y &&
                      pointer_.y <= a.Bottom() - absolute_.y;
    const float hov = ((hovered_ && over) || greeting) && shut && Enabled() ? 1.0f : 0.0f;
    const bool down = pressed_ && shut;
    const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(a.w, 1.0f);
    const float target = down ? std::min(kit::kPressScale, max_scale)
                              : (hov > 0.0f ? std::min(kit::kHoverScale, max_scale) : 1.0f);
    bool moving = sw_press_.Step(down ? 1.0f : 0.0f, kit::kPress, dt);
    moving = sw_x_.Step(hov, kit::kHoverX, dt) || moving;
    moving = sw_y_.Step(hov, kit::kHoverY, dt) || moving;
    moving = sw_scale_.Step(target, kit::kPress, dt) || moving;
    // 收着时它是按钮：按住的指针拖着它走（PULL）；打开后它的玻璃属于弹出面，不动。
    const float lx = a.w * 0.5f, ly = a.y - absolute_.y + a.h * 0.5f;
    moving = pull_.Step(down, pointer_.x - lx, pointer_.y - ly, down_at_.x, down_at_.y, a.w, a.h, dt) || moving;
    // GLOW：打开它的那一下是一闪（面板出来一点就放开）；别的按下跟按住时长。
    float cover_until = 0.1f;
    const kit::GlowSet tune = GlowTune(&cover_until);
    const bool opening = glow_wide_ && open_;
    const bool on = opening ? open_s_.x < cover_until : (pressed_ || glow_hold_ > 0.0f);
    const bool holding = glow_hold_ > 0.0f;
    glow_hold_ = std::max(0.0f, glow_hold_ - dt);
    const bool ga = glow_.Step(on ? glow_level_ : 0.0f,
                               {on ? tune.rise_speed : (opening ? kGlowCoverFade : tune.fade_speed), 1.0f}, dt);
    const bool gb = glow_spread_.Step(on || glow_.x > 0.004f ? 1.0f : 0.0f, {tune.spread_speed, 1.0f}, dt);
    return moving || holding || ga || (gb && glow_.x > 0.004f) || greeting || spelling;
}

void Popup::Light(lg::Point p, float gain, bool in_list, bool wide, bool center) {
    const lg::Rect a = TriggerRect();
    const float cx = a.x + a.w * 0.5f, cy = a.y + a.h * 0.5f;
    if (glow_.x < 0.08f) glow_spread_.Snap(0.0f);
    // 按在控件上的光留在它的框里；列表里的选择光落在原处。
    if (Grows()) return;   // MENU：没有按下的光（GLOW）
    const float inf = std::numeric_limits<float>::infinity();
    const float reach = in_list ? inf : 0.5f;
    glow_at_ = center ? lg::Point{0.0f, 0.0f}
                      : lg::Point{std::clamp(p.x - cx, -a.w * reach, a.w * reach),
                                     std::clamp(p.y - cy, -a.h * reach, a.h * reach)};
    const kit::GlowSet tune = GlowTune();
    glow_level_ = std::min(std::max(glow_.x, 0.0f) + gain * (in_list ? kGlowSelect : 1.0f), tune.stack);
    glow_wide_ = wide;
    glow_list_ = in_list;
    glow_hold_ = tune.hold;
    Animate();
}

bool Popup::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);   // LIGHT（按住的白光）与边缘光朝向
    Layout();
    const bool still = MotionScale() <= 0.0f;
    // 键盘开关：这一帧走静止路径，一切直接到终点。
    const bool snap = still || (open_ != was_open_ && by_key_);
    was_open_ = open_;
    bool m = Advance(dt, snap);
    m = StepSwell(dt, snap) || m;
    m = StepSub(dt, still) || m;
    joined_ = Geometry().joined;
    // 玻璃回到触发器里、什么都不动了：弹出面离开顶层。
    if (attached_ && !open_ && rewind_ < 0.0f && open_s_.x < 0.004f && out_ <= 0.0f && (Stretches() || landed_)) Detach();
    Repaint();
    return moving || m;
}

void Popup::Attach() {
    if (attached_) return;
    host_ = FindGlassHost(*this);
    if (!host_) return;
    host_->AttachTop(*this);
    attached_ = true;
}

void Popup::Detach() {
    if (!attached_) return;
    attached_ = false;
    sub_want_ = sub_shown_ = -1;
    sub_s_.Snap(0.0f);
    sub_focus_ = false;
    if (host_) host_->DetachTop(*this);
    Invalidate();
}

void Popup::Repaint() {
    if (attached_ && host_) host_->RepaintTop();
    else Invalidate();
}

void Popup::SetOpen(bool open, bool by_key) {
    if (open == open_) return;
    if (open && (items_.empty() || !CanInteract())) return;
    open_ = open;
    drag_offset_ = -1.0f;
    by_key_ = by_key;
    press_slot_ = -1;
    if (!open) CloseSub();
    if (open) {
        Attach();
        Layout();
        scroll_ = 0.0f;
        if (!MayHaveSelection()) selected_hint_ = -1;
        else if (!Pickable(selected_hint_) || !Selected(slots_[selected_hint_].item)) {
            selected_hint_ = -1;
            for (int i = 0; i < static_cast<int>(slots_.size()); ++i) {
                if (Pickable(i) && Selected(slots_[i].item)) {
                    selected_hint_ = i;
                    break;
                }
            }
        }
        highlight_ = selected_hint_;
        RevealHighlight();
        if (by_key) {
            if (highlight_ < 0 && look_.list) highlight_ = FirstPickable(0, 1);
            // 不经按下打开（键盘）：光从控件中心起。
            if (!pressed_ && glow_hold_ <= 0.0f && glow_.x < 0.08f) Light({}, 1.0f, false, true, true);
        }
    }
    Animate();
    Repaint();
}

void Popup::Choose(int slot, bool by_key) {
    if (!Pickable(slot)) return;
    if (items_[static_cast<size_t>(slots_[static_cast<size_t>(slot)].item)].kind == PopupItemKind::Sub) {
        OpenSub(slot, by_key);
        return;
    }
    Picked(slots_[static_cast<size_t>(slot)].item, by_key);
}

void Popup::Picked(int index, bool by_key) {
    PopupItem& pick = items_[static_cast<size_t>(index)];
    if (pick.kind == PopupItemKind::Check || pick.kind == PopupItemKind::Radio) {
        // 勾选 / 单选不关菜单（UI SDK closeOnClick = false）。
        if (pick.kind == PopupItemKind::Check) {
            pick.checked = !pick.checked;
        } else {
            for (PopupItem& o : items_) {
                if (o.kind == PopupItemKind::Radio && o.group == pick.group) o.checked = false;
            }
            pick.checked = true;
        }
        Repaint();
        if (pick.on_check) {
            const auto fn = pick.on_check;
            fn(pick.checked);
        }
        return;
    }
    if (!pick.keep_open) SetOpen(false, by_key);
    const PopupItem& it = items_[static_cast<size_t>(index)];
    if (it.on_select) {
        const auto fn = it.on_select;   // 回调可能改动 items_
        fn();
    }
}

// ---- 指针 / 键盘 ----

void Popup::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || open_) return;
    const lg::Rect a = TriggerRect();
    const lg::Point p{absolute_.x + local.x, absolute_.y + local.y};
    if (p.y < a.y || p.y > a.Bottom()) return;
    pointer_ = local;
    down_at_ = {local.x - a.w * 0.5f, local.y - (a.y - absolute_.y) - a.h * 0.5f};
    BeginPress(local, a, false);   // LIGHT（白光）；GLOW 由弹出面自己管
    Light(p, 1.0f, false, true);
}

void Popup::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    Animate();
}

void Popup::OnMouseUp(lg::Point local, uint32_t) {
    if (!pressed_) return;
    EndPress();
    // 在控件上松开才打开；从拖拽停下的地方开始开。
    const lg::Point p{absolute_.x + local.x, absolute_.y + local.y};
    if (Inside(TriggerRect(), p)) SetOpen(true, false);
}

bool Popup::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    if (!open_) {
        if (vk == kVkReturn || vk == kVkSpace || vk == kVkDown || vk == kVkUp) {
            SetOpen(true, true);
            return true;
        }
        return false;
    }
    by_key_ = true;
    if (sub_focus_ && sub_want_ >= 0) {
        const int m = static_cast<int>(items_[static_cast<size_t>(slots_[static_cast<size_t>(sub_want_)].item)].sub.size());
        switch (vk) {
        case kVkDown: {
            const int next = SubFirst(sub_hi_ < 0 ? 0 : sub_hi_ + 1, 1);
            if (next >= 0) sub_hi_ = next;
            Repaint();
            return true;
        }
        case kVkUp: {
            const int prev = SubFirst(sub_hi_ < 0 ? m - 1 : sub_hi_ - 1, -1);
            if (prev >= 0) sub_hi_ = prev;
            Repaint();
            return true;
        }
        case kVkHome:
            sub_hi_ = SubFirst(0, 1);
            Repaint();
            return true;
        case kVkEnd:
            sub_hi_ = SubFirst(m - 1, -1);
            Repaint();
            return true;
        case kVkReturn:
        case kVkSpace:
            if (sub_hi_ >= 0) PickSub(sub_hi_, true);
            return true;
        case kVkLeft:
        case kVkEscape:
            // ← / Esc：只收起子菜单，焦点回到那一行。
            CloseSub();
            return true;
        case kVkTab:
            SetOpen(false, true);
            return false;
        default:
            return true;
        }
    }
    const int n = static_cast<int>(slots_.size());
    switch (vk) {
    case kVkLeft:
        CloseSub();   // 指针打开的子菜单：← 也收起
        return true;
    case kVkRight:
        if (highlight_ >= 0 && Pickable(highlight_) &&
            items_[static_cast<size_t>(slots_[static_cast<size_t>(highlight_)].item)].kind == PopupItemKind::Sub) {
            OpenSub(highlight_, true);
        }
        return true;
    case 34:  // Page Down
    case 33: { // Page Up
        if (scroll_max_ <= 0.0f) return false;
        const int dir = vk == 34 ? 1 : -1;
        const int page = static_cast<int>(list_limit_ / look_.row_height);
        const int to = std::clamp(highlight_ + dir * page, 0, n - 1);
        highlight_ = FirstPickable(to, dir);
        if (highlight_ < 0) highlight_ = FirstPickable(to, -dir);
        RevealHighlight();
        Repaint();
        return true;
    }
    case kVkDown: {
        const int next = FirstPickable(highlight_ < 0 ? 0 : highlight_ + 1, 1);
        if (next >= 0) highlight_ = next;
        RevealHighlight();
        Repaint();
        return true;
    }
    case kVkUp: {
        const int prev = FirstPickable(highlight_ < 0 ? n - 1 : highlight_ - 1, -1);
        if (prev >= 0) highlight_ = prev;
        RevealHighlight();
        Repaint();
        return true;
    }
    case kVkHome:
        highlight_ = FirstPickable(0, 1);
        RevealHighlight();
        Repaint();
        return true;
    case kVkEnd:
        highlight_ = FirstPickable(n - 1, -1);
        RevealHighlight();
        Repaint();
        return true;
    case kVkReturn:
    case kVkSpace:
        if (highlight_ >= 0) Choose(highlight_, true);
        return true;
    case kVkEscape:
        SetOpen(false, true);
        return true;
    case kVkTab:
        SetOpen(false, true);
        return false;
    default:
        return false;
    }
}

bool Popup::CapturesTop(lg::Point p) const {
    // 打开时整页都归它（UI SDK：外面按一下就关）；关的路上不拦。
    return attached_ && open_ && CanInteract() && (!look_.panel_only || !Inside(TriggerRect(), p));
}

void Popup::TopMouseDown(lg::Point p, uint32_t) {
    if (!open_ || !CanInteract()) return;
    by_key_ = false;
    const lg::Rect a = TriggerRect();
    const lg::Rect c = PanelRect(a);
    {
        const SubGeo g = SubGeometry(Geometry());
        if (g.on && g.p > 0.3f && Inside(g.card, p)) {
            sub_press_ = SubRowAt(p);
            if (sub_press_ >= 0) sub_hi_ = sub_press_;
            Repaint();
            return;
        }
    }
    // Morph 的面板盖在控件上：先看面板。
    const bool in_panel = Inside(c, p);
    if (in_panel || !Inside(a, p)) {
        if (in_panel) {
            FocusPanelOwner();
            if (scroll_max_ > 0.0f && p.x >= c.Right() - look_.pad - 8.0f) {
                const auto thumb = Thumb(c);
                drag_offset_ = p.y >= thumb.y && p.y <= thumb.Bottom() ? p.y - thumb.y : thumb.h * 0.5f;
                DragThumb(c, p.y);
                return;
            }
            const int i = SlotAt(p);
            if (i >= 0) {
                press_slot_ = i;
                highlight_ = i;
                Light(p, 1.0f, true, false);   // 面板在选择处亮起（GLOW.select）
                Repaint();
            }
            return;
        }
        SetOpen(false, false);
        return;
    }
    // 按在打开的控件上：只点亮控件，按下即关。
    press_trigger_ = true;
    BeginPress({p.x - absolute_.x, p.y - absolute_.y}, a, false);
    Light(p, 1.0f, false, false);
    SetOpen(false, false);
}

void Popup::TopMouseMove(lg::Point p, uint32_t) {
    if (!open_) return;
    if (by_key_) { by_key_ = false; Repaint(); }
    if (drag_offset_ >= 0.0f && scroll_max_ > 0.0f) {
        DragThumb(PanelRect(TriggerRect()), p.y);
        return;
    }
    {
        const SubGeo g = SubGeometry(Geometry());
        if (g.on && g.p > 0.3f && Inside(g.card, p)) {
            const int r = SubRowAt(p);
            if (r != sub_hi_ && (r >= 0 || sub_press_ < 0)) {
                sub_hi_ = r;
                Repaint();
            }
            return;
        }
        if (sub_hi_ >= 0 && !sub_focus_) {
            sub_hi_ = -1;
            Repaint();
        }
    }
    const int i = SlotAt(p);
    // 指向子菜单行就流出子卡；指向别的项就把子卡收回（在缝里、卡外移动不改）。
    if (i >= 0 && items_[static_cast<size_t>(slots_[static_cast<size_t>(i)].item)].kind == PopupItemKind::Sub) {
        if (sub_want_ != i) OpenSub(i, false);
    } else if (i >= 0 && sub_want_ >= 0) {
        CloseSub();
    }
    if (i != highlight_ && (i >= 0 || press_slot_ < 0)) {
        highlight_ = i;
        Repaint();
    }
}

void Popup::TopMouseUp(lg::Point p, uint32_t) {
    if (drag_offset_ >= 0.0f) {
        drag_offset_ = -1.0f;
        Repaint();
    }
    if (!CanInteract()) { Close(); return; }
    if (sub_press_ >= 0) {
        const int r = sub_press_;
        sub_press_ = -1;
        if (SubRowAt(p) == r) PickSub(r, false);
        else Repaint();
        return;
    }
    if (press_trigger_) {
        press_trigger_ = false;
        EndPress();
    }
    if (press_slot_ >= 0) {
        const int i = press_slot_;
        press_slot_ = -1;
        if (SlotAt(p) == i) Choose(i, false);
        else Repaint();
    }
}

void Popup::TopMouseLeave() {
    if (highlight_ >= 0 && open_ && !by_key_) {
        highlight_ = -1;
        Repaint();
    }
}

lg::CursorShape Popup::TopCursor(lg::Point p) const {
    if (SubRowAt(p) >= 0) return lg::CursorShape::Hand;
    if (SlotAt(p) >= 0 || (!Morphs() && Inside(TriggerRect(), p))) return lg::CursorShape::Hand;
    return lg::CursorShape::Arrow;
}

// ---- 绘制 ----

void Popup::PaintGlasses(lg::Painter& painter, const lg::Theme& theme, const Frame& f) {
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    const lg::Rect tr = CenterRect(f.cx, f.cy, f.hx, f.hy);
    const lg::Rect br = CenterRect(f.bx, f.by, f.bhx, f.bhy);
    const bool blob = f.has_panel && f.blob;

    // 透镜下方的页面内容
    under_buf_.clear();
    if (under_) {
        lg::Rect area = tr;
        if (blob) {
            const float l = std::min(tr.x, br.x), t = std::min(tr.y, br.y);
            area = {l, t, std::max(tr.Right(), br.Right()) - l, std::max(tr.Bottom(), br.Bottom()) - t};
        }
        under_(area.Inset(-24.0f, -24.0f), under_buf_);
    }
    const int overlays = static_cast<int>(std::min<size_t>(under_buf_.size(), kMaxGlassOverlays));

    // 面板的 CSS 投影：跟着鼓出来的面板，不透明度 = 伸出的程度。
    if (blob && f.out > 0.0f) {
        if (dark) {
            DrawBoxShadow(painter, br, f.br, 22.0f, 55.0f, {0.0f, 0.0f, 0.0f, 0.34f * f.out});
        } else {
            DrawBoxShadow(painter, br, f.br, 20.0f, 48.0f, {0.0f, 0.0f, 0.0f, 0.105f * f.out});
            DrawBoxShadow(painter, br, f.br, 3.0f, 10.0f, {0.0f, 0.0f, 0.0f, 0.045f * f.out});
        }
    }

    const GlassShape body_shape{tr, std::min(f.hx, f.hy)};
    const GlassShape blob_shape{br, f.br};
    const bool fused = blob && !f.parted && Stretches() && !look_.panel_only;
    // Grow：一个形状，控件的玻璃（清透、有光）在 0–0.3 之间让位给卡片的玻璃。
    const bool grow_one = Grows() && blob;
    const bool morph_card = Morphs() && blob;

    // 触发器：按钮的玻璃（自己的光与投影；投影随面板打开加深）。Morph：随面板落定让位给卡片。
    if (!look_.panel_only && !(morph_card && f.parted) && !(grow_one && f.card >= 0.999f)) {
        GlassPaint g;
        g.shape = grow_one ? blob_shape : body_shape;
        g.material = ResolveMaterial();
        g.rest_height = f.a.h * f.sc;
        g.press = sw_press_.x;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = (CanInteract() ? 1.0f : 0.4f) * (morph_card || grow_one ? 1.0f - f.card : 1.0f);
        FillLight(g, grow_one ? CenterRect(f.bx, f.by, f.bhx, f.bhy) : tr, dark);
        g.light.glow = {f.lit_x, f.lit_y};
        g.light.glow_radius = f.lit_r;
        g.light.glow_amount = f.lit_amount;
        {
            kit::LayerLook look;
            const lg::Material& m = g.material;
            look.tint = m.tint;
            look.refraction = m.refraction;
            look.dispersion = m.dispersion;
            look.magnify = m.magnify;
            look.light = m.light;
            look.shadow = m.shadow;
            look.clear_blur = m.clear_blur;
            look.clear_blur_edge = m.clear_blur_edge;
            g.has_lens = true;
            g.lens = kit::LayerLens(g.rest_height, g.press, look);
            const float strength = morph_card || grow_one ? 1.0f - f.card : 1.0f;
            g.lens.shadow_opacity = 0.12f * Lerp(0.55f, 1.0f, f.t) * std::max(0.0f, m.shadow) * strength;
            g.lens.shadow_softness = 34.0f * Lerp(0.6f, 1.0f, f.t);
            g.lens.shadow_offset = 22.0f * Lerp(0.5f, 1.0f, f.t);
        }
        if (fused) {
            g.neighbors = &blob_shape;
            g.neighbor_count = 1;
            g.smooth_k = f.k;
            g.neck_x = f.neck_x;
            g.neck_w = f.neck_w;
        }
        g.overlays = under_buf_.data();
        g.overlay_count = overlays;
        PaintGlass(painter, *this, g);
    }

    if (!blob) return;
    // 面板：弹出面自己的玻璃，从离开控件起就是它（没有光、没有透镜投影，细线描边）。
    GlassPaint p;
    p.shape = blob_shape;
    lg::Material pm = ResolveMaterial();
    pm.tint = kCardTint;
    pm.tinted = false;
    pm.color = {dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, 0.0f};
    pm.saturation = 1.5f;
    pm.dispersion = 0.0f;
    pm.cursor_light = false;
    // 0.3 CSS px 的线按覆盖面积折算成 1 设备像素线的强度。
    const float line_k = kLineWidthCss;
    pm.line = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.79f * line_k} : lg::Color{0.0f, 0.0f, 0.0f, 0.08f * line_k};
    p.material = pm;
    p.dark = dark;
    p.surface = Surface(theme);
    p.has_lens = true;
    {
        kit::LayerLook look;
        look.tint = kCardTint;
        look.refraction = pm.refraction;
        look.dispersion = 0.0f;
        look.light = 0.0f;
        look.shadow = 0.0f;
        p.lens = kit::LayerLens(f.a.h * f.sc, 0.0f, look);
        // 10.25px 磨砂只透 11% 锐利页面（frostMix 0.89）；边缘更厚（frostEdge 1.15）。
        p.lens.blur_center = kFrostMix * pm.frost_lod;
        p.lens.blur_edge = std::min(1.0f, kFrostMix * kFrostEdge) * pm.frost_lod;
        p.lens.bend_curve = 12.0f;
        p.lens.bend_depth = 0.7f;
        p.lens.shadow_opacity = 0.0f;
    }
    if (f.lit_blob && f.lit_amount > 0.0f) {
        p.light.glow = {f.lit_x - (f.bx - f.cx), f.lit_y - (f.by - f.cy)};
        p.light.glow_radius = f.lit_r;
        p.light.glow_amount = f.lit_amount;
    }
    if (fused) {
        p.neighbors = &body_shape;
        p.neighbor_count = 1;
        p.smooth_k = f.k;
        p.neck_x = f.neck_x;
        p.neck_w = f.neck_w;
    }
    const SubGeo sg = SubGeometry(f);
    const GlassShape sub_shape{sg.glass, sg.radius};
    if (sg.on && !fused) {
        // 子卡刚从这里流出去：与菜单卡融在一起，颈部随后拉细断开。
        p.neighbors = &sub_shape;
        p.neighbor_count = 1;
        p.smooth_k = sg.k;
    }
    if (grow_one) p.alpha = f.card;
    p.overlays = under_buf_.data();
    p.overlay_count = overlays;
    PaintGlass(painter, *this, p);
}

void Popup::PaintTrigger(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare) {
    if (look_.panel_only) return;
    const lg::Rect& a = f.a;
    if (f.label <= 0.002f) return;
    lg::Color ink = GlassInk(theme);
    if (!CanInteract()) ink.a *= 0.56f;
    ink.a *= f.label;
    const lg::Color back = Surface(theme);
    // MENU：标签随玻璃离开时变软（labelBlur × away）；Morph 的 labelBlur 为 0。
    float soft = Grows() ? kMenuLabelBlur * (1.0f - f.label) : 0.0f;
    if (soft < kSoftMin) soft = 0.0f;
    auto run_at = [&](TextRun& run, lg::Point at, lg::Color tc) {
        if (soft > 0.0f) DrawRunBlurred(painter, run, at, tc, soft, prepare, back);
        else if (prepare) run.Prepare(painter, at, tc, back);
        else run.Draw(painter, at, tc, back);
    };
    auto icon_at = [&](Icon ic, const lg::Rect& r, lg::Color tc) {
        if (soft > 0.0f) DrawIconBlurred(painter, ic, r, tc, soft);
        else DrawIcon(painter, ic, r, tc);
    };
    // 内容随宿主缩放（悬停 / 按下），跟着拖拽走，并随下垂、甩动与回弹一起挤压（--glass-sway）。
    painter.PushTranslate(f.pull_x, f.pull_y + f.sway_y);
    painter.PushScale({a.x + a.w * 0.5f, a.y + a.h * 0.5f}, f.sc * f.sway_sx, f.sc * f.sway_sy);
    const std::wstring text = TriggerText();
    value_run_.Set(text, look_.font, look_.weight);
    // 文字逐字回来（LETTER：每个字 0.4 s，间隔 0.01 s，从黑到原色淡入）。图标与第一个字同时。
    auto letter = [&](int i) {
        if (letters_ < 0.0f) return 1.0f;
        const float u = kit::Saturate((letters_ - kLetterGap * static_cast<float>(i)) / kLetterTime);
        return 1.0f - (1.0f - u) * (1.0f - u);
    };
    auto tone = [&](float e) {
        lg::Color c{ink.r * e, ink.g * e, ink.b * e, ink.a * e};
        return c;
    };
    const float ty = a.y + (a.h - value_run_.Size().h) * 0.5f;
    float x = a.x + look_.pad_l;
    if (look_.icon_only) {
        if (!prepare) icon_at(look_.lead, {a.x + (a.w - kIcon) * 0.5f, a.y + (a.h - kIcon) * 0.5f, kIcon, kIcon}, tone(letter(0)));
    } else {
        if (!look_.spread && look_.width > 0.0f) {
            float cw = value_run_.Size().w;
            if (look_.lead != Icon::None) cw += kIcon + look_.gap;
            if (look_.chevron) cw += look_.gap + kIcon;
            x = a.x + (a.w - cw) * 0.5f;
        }
        if (look_.lead != Icon::None) {
            if (!prepare) icon_at(look_.lead, {x, a.y + (a.h - kIcon) * 0.5f, kIcon, kIcon}, tone(letter(0)));
            x += kIcon + look_.gap;
        }
        if (look_.spread) painter.PushClip({x, a.y, std::max(0.0f, a.Right() - x - look_.pad_r - kIcon - look_.gap), a.h});
        if (letters_ < 0.0f) {
            run_at(value_run_, {x, ty}, ink);
        } else {
            // 每个字一段，位置取前缀宽度。
            const size_t n = text.size();
            if (char_text_ != text) {
                char_text_ = text;
                char_runs_.clear();
                char_runs_.resize(n);
                char_x_.assign(n, 0.0f);
                TextRun probe;
                for (size_t i = 0; i < n; ++i) {
                    char_runs_[i].Set(std::wstring_view(text).substr(i, 1), look_.font, look_.weight);
                    if (i > 0) {
                        probe.Set(std::wstring_view(text).substr(0, i), look_.font, look_.weight);
                        char_x_[i] = probe.Size().w;
                    }
                }
            }
            for (size_t i = 0; i < n; ++i) {
                if (text[i] == L' ') continue;
                const lg::Color c = tone(letter(static_cast<int>(i)));
                const lg::Point at{x + char_x_[i], ty};
                run_at(char_runs_[i], at, c);
            }
        }
        if (look_.spread) painter.PopClip();
        if (look_.chevron && !prepare) {
            const float cx = look_.spread ? a.Right() - look_.pad_r - kIcon : x + value_run_.Size().w + look_.gap;
            lg::Color chev = tone(letter(0));
            chev.a *= 0.6f;
            icon_at(Icon::KitChevronDown, {cx, a.y + (a.h - kIcon) * 0.5f, kIcon, kIcon}, chev);
        }
    }
    painter.PopTransform();
    painter.PopTransform();
}

void Popup::PaintPanel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare) {
    if (!f.has_panel || out_ <= 0.0f || !f.blob) return;
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    const lg::Color ink = GlassInk(theme);
    const lg::Color back = dark ? lg::Color{0.0f, 0.0f, 0.0f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
    const bool morphs = Morphs();
    const lg::Rect& c = f.c;
    // --glass-soft：内容出场时从模糊里聚焦（Morph 随 calm，Menu 随内容淡入），关上淡出时也一样软。
    float soft = 0.0f;
    if (morphs) soft = kMorphContentBlur * (1.0f - kit::Smooth(0.0f, 1.0f, kit::Saturate(calm_.x)));
    else if (Grows() && out_ > 0.0f && out_ < 1.0f) soft = kMenuContentBlur * (1.0f - out_);
    if (soft < kSoftMin) soft = 0.0f;
    auto text = [&](TextRun& run, lg::Point at, lg::Color tc, lg::Color bg) {
        if (soft > 0.0f) DrawRunBlurred(painter, run, at, tc, soft, prepare, bg);
        else if (prepare) run.Prepare(painter, at, tc, bg);
        else run.Draw(painter, at, tc, bg);
    };
    auto icon = [&](Icon ic, const lg::Rect& r, lg::Color tc) {
        if (prepare) return;
        if (soft > 0.0f) DrawIconBlurred(painter, ic, r, tc, soft);
        else DrawIcon(painter, ic, r, tc);
    };
    // Morph：内容随玻璃放大、裁成玻璃的形状。
    const lg::Rect glass = CenterRect(f.bx, f.by, f.bhx, f.bhy);
    const bool clipped = morphs || Grows();   // Grow：玻璃盖过的地方才显出内容
    if (clipped) {
        // 圆角裁剪资源在 Prepare 里备好；Push / Pop 只在 Draw 里提交。
        if (prepare) painter.PrepareRoundedClip(glass, f.br);
        else painter.PushRoundedClip(glass, f.br);
    }
    if (morphs) {
        painter.PushTranslate(f.rx, f.ry);
        painter.PushScale({c.x + c.w * 0.5f, c.y + c.h * 0.5f}, f.kx, f.ky);
    }
    if (look_.max_list > 0.0f) {
        lg::Rect clip = c.Inset(look_.pad, look_.pad);
        if (scroll_max_ > 0.0f) clip.w = std::max(0.0f, clip.w - 8.0f);
        painter.PushClip(clip);
    }
    const int first = FirstVisible(), end = first + VisibleCount();
    for (int i = first; i < end; ++i) {
        const Slot& slot = slots_[static_cast<size_t>(i)];
        const PopupItem& it = items_[static_cast<size_t>(slot.item)];
        const float in = morphs || Grows() ? 1.0f : ItemIn(i - first);
        const float alpha = out_ * in * (it.disabled ? 0.46f : 1.0f);
        if (alpha <= 0.002f) continue;
        lg::Rect r = SlotRect(c, i);
        r.y += (1.0f - in) * 6.0f;   // 上移 6px 到位
        TextRun& run = slot_runs_[static_cast<size_t>(run_base_[i]) % slot_runs_.size()];
        const bool hi = i == highlight_ && open_;
        switch (it.kind) {
        case PopupItemKind::Separator:
            if (!prepare) painter.FillRect({r.x + kItemPadX, r.y + 4.0f, r.w - kItemPadX * 2.0f, 1.0f}, WithAlpha(ink, 0.15f * alpha));
            break;
        case PopupItemKind::Label: {
            // px-3.5 pt-2 pb-1 text-xs 500 opacity-55
            run.Set(it.label, type::kCaption, type::kMedium);
            const lg::Color tc = WithAlpha(ink, 0.55f * alpha);
            const lg::Point at{r.x + kItemPadX, r.y + 8.0f + (16.0f - run.Size().h) * 0.5f};
            text(run, at, tc, back);
            break;
        }
        case PopupItemKind::Option:
        case PopupItemKind::Action:
        case PopupItemKind::Check:
        case PopupItemKind::Radio:
        case PopupItemKind::Sub: {
            const bool sub_row = it.kind == PopupItemKind::Sub && i == sub_shown_ && sub_s_.x > 0.05f;
            const bool selected = Selected(slot.item);
            const bool option = it.kind == PopupItemKind::Option;
            const bool marked = option && selected && !it.disabled;
            if (!prepare) PaintMenuRow(painter, page, r, marked, hi || sub_row, hi && by_key_, alpha, look_.soft_highlight);
            run.Set(it.label, it.kind == PopupItemKind::Option ? look_.font : 15.0f, selected ? 600 : 500);
            lg::Color tc = ink;
            if (it.destructive) tc = dark ? Hex(0xF87171) : Hex(0xDC2626);
            tc.a *= alpha;
            float x = r.x + kItemPadX;
            if (it.icon != Icon::None) {
                icon(it.icon, {x, r.y + (r.h - kIcon) * 0.5f, kIcon, kIcon}, tc);
                x += kIcon + kItemGap;
            }
            const lg::Point at{x, r.y + (r.h - run.Size().h) * 0.5f};
            const float ix = r.Right() - kItemPadX - kIcon, iy = r.y + (r.h - kIcon) * 0.5f;
            const float available = std::max(0.0f, (marked ? ix - 4.0f : r.Right() - kItemPadX) - x);
            if (option && run.Size().w > available) {
                const auto role = look_.font < 14.0f ? (marked ? rt::TextRole::CaptionStrong : rt::TextRole::Caption)
                                                     : (marked ? rt::TextRole::BodyStrong : rt::TextRole::Body);
                if (!prepare && available > 1.0f) painter.DrawText(it.label, {x, r.y, available, r.h}, role, tc);
            } else {
                text(run, at, tc, back);
            }
            if (marked && ix >= x) icon(Icon::KitCheck, {ix, iy, kIcon, kIcon}, WithAlpha(page.ring, alpha));
            if (it.kind == PopupItemKind::Check && it.checked && !prepare) {
                // M5 12.5l4.5 4.5L19 7.5，描边 2.4
                const float s = kIcon / 24.0f;
                const lg::Point pts[3] = {{ix + 5.0f * s, iy + 12.5f * s}, {ix + 9.5f * s, iy + 17.0f * s},
                                             {ix + 19.0f * s, iy + 7.5f * s}};
                painter.StrokeOpenPolyline(pts, 3, tc, 2.4f * s);
            }
            if (it.kind == PopupItemKind::Sub && !prepare) {
                // ›：子菜单在右（翻到左边时朝左）
                const float s = kIcon / 24.0f;
                const SubGeo sg = SubGeometry(f);
                const float dir = sg.on && sg.card.x < c.x ? -1.0f : 1.0f;
                const float mx = ix + 12.0f * s;
                // lucide chevron-right：m9 18 6-6-6-6
                const lg::Point pts[3] = {{mx - 3.0f * s * dir, iy + 6.0f * s}, {mx + 3.0f * s * dir, iy + 12.0f * s},
                                             {mx - 3.0f * s * dir, iy + 18.0f * s}};
                painter.StrokeOpenPolyline(pts, 3, WithAlpha(tc, 0.6f), 2.0f * s);
            }
            if (it.kind == PopupItemKind::Radio && it.checked && !prepare) {
                // size-2 圆点
                painter.FillRoundedRect({ix + kIcon * 0.5f - 4.0f, iy + kIcon * 0.5f - 4.0f, 8.0f, 8.0f}, 4.0f, tc);
            }
            if (!it.shortcut.empty()) {
                // ml-auto pl-6 text-[13px] font-normal tracking-wide opacity-50
                TextRun& sr = side_runs_[static_cast<size_t>(i) % side_runs_.size()];
                sr.Set(it.shortcut, type::kCaption, type::kRegular);
                const lg::Color sc = WithAlpha(tc, 0.5f);
                const lg::Point sat{r.Right() - kItemPadX - sr.Size().w, r.y + (r.h - sr.Size().h) * 0.5f};
                text(sr, sat, sc, back);
            }
            break;
        }
        case PopupItemKind::Title: {
            run.Set(it.label, type::kSubtitle, type::kSemibold);
            const lg::Color tc = WithAlpha(ink, alpha);
            const lg::Point at{r.x + 4.0f, r.y + (r.h - run.Size().h) * 0.5f};
            text(run, at, tc, back);
            break;
        }
        case PopupItemKind::Text: {
            const lg::Color tc = WithAlpha(ink, 0.7f * alpha);
            for (size_t l = 0; l < slot.lines.size(); ++l) {
                TextRun& lr = slot_runs_[(static_cast<size_t>(run_base_[i]) + l) % slot_runs_.size()];
                lr.Set(slot.lines[l], type::kBody, type::kRegular);
                const lg::Point at{r.x + 4.0f, r.y + kTextLine * static_cast<float>(l) + (kTextLine - lr.Size().h) * 0.5f};
                text(lr, at, tc, back);
            }
            break;
        }
        case PopupItemKind::Close: {
            // h-10 圆角按钮：quiet = current/10（悬停 /15），solid = neutral-900（暗：白）。按下缩到 0.97。
            const bool down = press_slot_ == i;
            const float sc = down ? 0.97f : 1.0f;
            painter.PushScale({r.x + r.w * 0.5f, r.y + r.h * 0.5f}, sc, sc);
            lg::Color bg, tc;
            if (it.solid) {
                bg = dark ? (hi ? Hex(0xE5E5E5) : lg::Color{1, 1, 1, 1})
                          : (hi ? Hex(0x262626) : Hex(0x171717));
                tc = dark ? Hex(0x171717) : lg::Color{1, 1, 1, 1};
            } else {
                bg = WithAlpha(ink, hi ? 0.15f : 0.10f);
                tc = ink;
            }
            bg.a *= alpha;
            tc.a *= alpha;
            if (!prepare) painter.FillRoundedRect(r, r.h * 0.5f, bg);
            run.Set(it.label, type::kBody, type::kSemibold);
            float x = r.x + 16.0f;   // justify-start px-4
            if (it.icon != Icon::None) {
                icon(it.icon, {x, r.y + (r.h - kIcon) * 0.5f, kIcon, kIcon}, tc);
                x += kIcon + 8.0f;
            }
            const lg::Point at{x, r.y + (r.h - run.Size().h) * 0.5f};
            text(run, at, tc, it.solid ? bg : back);
            painter.PopTransform();
            break;
        }
        }
    }
    if (look_.max_list > 0.0f) painter.PopClip();
    if (scroll_max_ > 0.0f && !prepare) {
        const auto thumb = Thumb(c);
        const bool held = drag_offset_ >= 0.0f;
        const float mid = thumb.x + thumb.w * 0.5f;
        painter.FillRoundedRect({mid - 1, c.y + look_.pad + 4, 2, list_limit_ - 8}, 1, WithAlpha(ink, out_ * 0.08f));
        painter.FillRoundedRect(thumb, thumb.w * 0.5f, WithAlpha(held ? page.ring : ink, out_ * (held ? 0.88f : 0.34f)));
    }
    if (morphs) {
        painter.PopTransform();
        painter.PopTransform();
    }
    if (clipped && !prepare) painter.PopRoundedClip();
}

// ---- 子菜单 ----

bool Popup::SubPickable(int row) const {
    if (sub_want_ < 0) return false;
    const auto& sub = items_[static_cast<size_t>(slots_[static_cast<size_t>(sub_want_)].item)].sub;
    if (row < 0 || row >= static_cast<int>(sub.size())) return false;
    const PopupItem& it = sub[static_cast<size_t>(row)];
    return !it.disabled && (it.kind == PopupItemKind::Action || it.kind == PopupItemKind::Option ||
                            it.kind == PopupItemKind::Check || it.kind == PopupItemKind::Radio);
}

int Popup::SubFirst(int from, int step) const {
    if (sub_want_ < 0) return -1;
    const int n = static_cast<int>(items_[static_cast<size_t>(slots_[static_cast<size_t>(sub_want_)].item)].sub.size());
    for (int i = from; i >= 0 && i < n; i += step) {
        if (SubPickable(i)) return i;
    }
    return -1;
}

void Popup::LayoutSub() {
    if (sub_shown_ < 0 || sub_shown_ >= static_cast<int>(slots_.size())) return;
    if (sub_laid_ == sub_shown_) return;
    sub_laid_ = sub_shown_;
    const auto& sub = items_[static_cast<size_t>(slots_[static_cast<size_t>(sub_shown_)].item)].sub;
    // 宽：与主菜单同一套量法（min-w-44，项 px-3.5，右侧勾 / 快捷键）。
    TextRun probe;
    float w = 0.0f;
    for (const PopupItem& it : sub) {
        if (it.kind == PopupItemKind::Separator || it.kind == PopupItemKind::Label) continue;
        probe.Set(it.label, type::kBody, type::kMedium);
        float iw = kItemPadX * 2.0f + probe.Size().w;
        if (it.icon != Icon::None) iw += kIcon + kItemGap;
        if (it.kind == PopupItemKind::Check || it.kind == PopupItemKind::Radio) iw += 16.0f + kIcon;
        if (!it.shortcut.empty()) {
            probe.Set(it.shortcut, type::kCaption, type::kRegular);
            iw += 24.0f + probe.Size().w;
        }
        w = std::max(w, iw);
    }
    sub_w_ = std::max(look_.min_width, std::ceil(w + look_.pad * 2.0f));
    sub_rows_.clear();
    float y = 0.0f;
    for (const PopupItem& it : sub) {
        const float h = it.kind == PopupItemKind::Separator ? kSeparatorH : it.kind == PopupItemKind::Label ? kGroupLabelH : kItemH;
        sub_rows_.push_back({0.0f, y, sub_w_ - look_.pad * 2.0f, h});
        y += h;
    }
    sub_h_ = y + look_.pad * 2.0f;
    sub_runs_.clear();
    sub_runs_.resize(sub.size());
    sub_side_.clear();
    sub_side_.resize(sub.size());
}

Popup::SubGeo Popup::SubGeometry(const Frame& f) const {
    SubGeo g;
    if (sub_shown_ < 0 || sub_laid_ != sub_shown_ || !f.has_panel || !f.blob || sub_s_.x <= 0.002f) return g;
    if (sub_shown_ >= static_cast<int>(slots_.size())) return g;
    g.on = true;
    const lg::Rect& c = f.c;
    g.row = SlotRect(c, sub_shown_);
    // 子卡在菜单右边（放不下翻到左边），第一项与那一行对齐（side right、align start、sideOffset 8）。
    lg::Rect card{c.Right() + kSubOffset, g.row.y - look_.pad, sub_w_, sub_h_};
    bool left = false;
    if (host_) {
        const lg::Rect& hb = host_->AbsoluteBounds();
        if (card.Right() > hb.Right() - 8.0f && c.x - kSubOffset - sub_w_ >= hb.x + 8.0f) {
            card.x = c.x - kSubOffset - sub_w_;
            left = true;
        }
        card.y = std::clamp(card.y, hb.y + 8.0f, std::max(hb.y + 8.0f, hb.Bottom() - 8.0f - sub_h_));
    }
    g.card = card;
    // 流出：从那一行的胶囊开始，远边（离菜单远的一边、往下长的底边）领先 1−(1−p)^1.6，近边跟着 p^1.4；
    // 过了终点照弹簧走——整张卡略鼓一点再落回。
    const float p = sub_s_.x;
    const float q = kit::Saturate(p);
    const float lead = 1.0f - std::pow(1.0f - q, kMenuLead);
    const float follow = std::pow(q, kMenuFollow);
    const float over = std::max(p - 1.0f, 0.0f) * 14.0f;
    const lg::Rect& r = g.row;
    float l, rt;
    if (!left) {
        l = Lerp(r.x + r.w * 0.5f, card.x, follow);
        rt = Lerp(r.Right(), card.Right(), lead) + over;
    } else {
        rt = Lerp(r.x + r.w * 0.5f, card.Right(), follow);
        l = Lerp(r.x, card.x, lead) - over;
    }
    const float t = Lerp(r.y, card.y, follow) - over * 0.3f;
    const float b = Lerp(r.Bottom(), card.Bottom(), lead) + over * 0.3f;
    g.glass = {l, t, std::max(rt - l, 1.0f), std::max(b - t, 1.0f)};
    const float half = std::min(g.glass.w, g.glass.h) * 0.5f;
    g.radius = std::min(half, Lerp(kItemR, look_.radius, q));
    g.p = p;
    // 与菜单卡的融合：在卡里时是一体的，越出缝后颈部拉细，过了 0.85 断开。
    g.k = kSubNeck * (1.0f - kit::Smooth(0.35f, 0.85f, q));
    g.content = open_ && sub_want_ == sub_shown_ ? kit::Smooth(0.5f, 0.95f, q) : kit::Smooth(0.55f, 1.0f, q);
    return g;
}

int Popup::SubRowAt(lg::Point p) const {
    if (!attached_ || !open_ || sub_want_ < 0 || sub_want_ != sub_shown_) return -1;
    const SubGeo g = SubGeometry(Geometry());
    if (!g.on || g.p < 0.3f || !Inside(g.card, p)) return -1;
    for (int i = 0; i < static_cast<int>(sub_rows_.size()); ++i) {
        const lg::Rect& r = sub_rows_[static_cast<size_t>(i)];
        const lg::Rect a{g.card.x + look_.pad + r.x, g.card.y + look_.pad + r.y, r.w, r.h};
        if (SubPickable(i) && Inside(a, p)) return i;
    }
    return -1;
}

void Popup::OpenSub(int slot, bool by_key) {
    if (slot < 0 || slot >= static_cast<int>(slots_.size())) return;
    const PopupItem& it = items_[static_cast<size_t>(slots_[static_cast<size_t>(slot)].item)];
    if (it.kind != PopupItemKind::Sub || it.sub.empty()) return;
    highlight_ = slot;
    sub_want_ = slot;
    sub_focus_ = by_key;
    sub_hi_ = by_key ? SubFirst(0, 1) : -1;
    sub_press_ = -1;
    Animate();
    Repaint();
}

void Popup::CloseSub() {
    if (sub_want_ < 0) return;
    sub_want_ = -1;
    sub_focus_ = false;
    sub_hi_ = -1;
    sub_press_ = -1;
    Animate();
    Repaint();
}

bool Popup::StepSub(float dt, bool still) {
    if (sub_want_ != sub_shown_) {
        // 换一个子菜单：旧的先流回自己那一行，再从新的那一行流出。
        if (sub_shown_ >= 0 && sub_s_.x > 0.02f && !still) {
            sub_s_.Step(0.0f, kSubDrop, dt);
            Repaint();
            return true;
        }
        sub_shown_ = sub_want_;
        sub_s_.Snap(0.0f);
        sub_laid_ = -1;
        LayoutSub();
    }
    if (sub_shown_ < 0) return false;
    const float goal = open_ && sub_want_ == sub_shown_ ? 1.0f : 0.0f;
    if (still) {
        sub_s_.Snap(goal);
    } else {
        const kit::SpringParam sp = goal > 0.0f ? kSubOpen : (open_ ? kSubClose : kSubDrop);
        sub_s_.Step(goal, sp, dt);
    }
    if (goal <= 0.0f && sub_s_.x <= 0.01f && std::fabs(sub_s_.v) <= 0.2f) {
        sub_s_.Snap(0.0f);
        sub_shown_ = -1;
        return false;
    }
    return std::fabs(sub_s_.x - goal) > 0.0005f || std::fabs(sub_s_.v) > 0.002f;
}

void Popup::PickSub(int row, bool by_key) {
    if (!SubPickable(row)) return;
    const int item = slots_[static_cast<size_t>(sub_want_)].item;
    PopupItem& pick = items_[static_cast<size_t>(item)].sub[static_cast<size_t>(row)];
    if (pick.kind == PopupItemKind::Check || pick.kind == PopupItemKind::Radio) {
        if (pick.kind == PopupItemKind::Check) {
            pick.checked = !pick.checked;
        } else {
            for (PopupItem& o : items_[static_cast<size_t>(item)].sub) {
                if (o.kind == PopupItemKind::Radio && o.group == pick.group) o.checked = false;
            }
            pick.checked = true;
        }
        Repaint();
        if (pick.on_check) {
            const auto fn = pick.on_check;
            fn(pick.checked);
        }
        return;
    }
    const auto fn = pick.on_select;
    if (!pick.keep_open) SetOpen(false, by_key);
    if (fn) fn();
}

void Popup::PaintSubGlass(lg::Painter& painter, const lg::Theme& theme, const Frame& f, const SubGeo& g) {
    const bool dark = Page(theme).dark;
    sub_under_buf_.clear();
    if (under_) under_(g.glass.Inset(-24.0f, -24.0f), sub_under_buf_);
    const int overlays = static_cast<int>(std::min<size_t>(sub_under_buf_.size(), kMaxGlassOverlays));
    // CSS 投影随卡片离开菜单卡显出。
    const float shade = kit::Smooth(0.3f, 1.0f, kit::Saturate(g.p));
    if (shade > 0.0f) {
        if (dark) {
            DrawBoxShadow(painter, g.glass, g.radius, 22.0f, 55.0f, {0.0f, 0.0f, 0.0f, 0.34f * shade});
        } else {
            DrawBoxShadow(painter, g.glass, g.radius, 20.0f, 48.0f, {0.0f, 0.0f, 0.0f, 0.105f * shade});
            DrawBoxShadow(painter, g.glass, g.radius, 3.0f, 10.0f, {0.0f, 0.0f, 0.0f, 0.045f * shade});
        }
    }
    const GlassShape card_shape{CenterRect(f.bx, f.by, f.bhx, f.bhy), f.br};
    GlassPaint p;
    p.shape = {g.glass, g.radius};
    lg::Material pm = ResolveMaterial();
    pm.tint = kCardTint;
    pm.tinted = false;
    pm.color = {dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, 0.0f};
    pm.saturation = 1.5f;
    pm.dispersion = 0.0f;
    pm.cursor_light = false;
    pm.line = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.79f * kLineWidthCss} : lg::Color{0.0f, 0.0f, 0.0f, 0.08f * kLineWidthCss};
    p.material = pm;
    p.dark = dark;
    p.surface = Surface(theme);
    p.has_lens = true;
    {
        kit::LayerLook look;
        look.tint = kCardTint;
        look.refraction = pm.refraction;
        look.dispersion = 0.0f;
        look.light = 0.0f;
        look.shadow = 0.0f;
        p.lens = kit::LayerLens(kItemH, 0.0f, look);
        p.lens.blur_center = kFrostMix * pm.frost_lod;
        p.lens.blur_edge = std::min(1.0f, kFrostMix * kFrostEdge) * pm.frost_lod;
        p.lens.bend_curve = 12.0f;
        p.lens.bend_depth = 0.7f;
        p.lens.shadow_opacity = 0.0f;
    }
    if (g.k > 0.5f) {
        p.neighbors = &card_shape;
        p.neighbor_count = 1;
        p.smooth_k = g.k;
    }
    p.alpha = out_;
    p.overlays = sub_under_buf_.data();
    p.overlay_count = overlays;
    PaintGlass(painter, *this, p);
}

void Popup::PaintSub(lg::Painter& painter, const lg::Theme& theme, const SubGeo& g, bool prepare) {
    if (sub_shown_ < 0 || g.content <= 0.002f) return;
    const auto page = Page(theme);
    const bool dark = page.dark;
    const lg::Color ink = GlassInk(theme);
    const lg::Color back = dark ? lg::Color{0.0f, 0.0f, 0.0f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
    const auto& sub = items_[static_cast<size_t>(slots_[static_cast<size_t>(sub_shown_)].item)].sub;
    if (prepare) painter.PrepareRoundedClip(g.glass, g.radius);
    else painter.PushRoundedClip(g.glass, g.radius);
    for (int i = 0; i < static_cast<int>(sub.size()) && i < static_cast<int>(sub_rows_.size()); ++i) {
        const PopupItem& it = sub[static_cast<size_t>(i)];
        const float alpha = out_ * g.content * (it.disabled ? 0.46f : 1.0f);
        if (alpha <= 0.002f) continue;
        const lg::Rect& sr = sub_rows_[static_cast<size_t>(i)];
        const lg::Rect r{g.card.x + look_.pad + sr.x, g.card.y + look_.pad + sr.y + (1.0f - g.content) * 6.0f, sr.w, sr.h};
        TextRun& run = sub_runs_[static_cast<size_t>(i)];
        if (it.kind == PopupItemKind::Separator) {
            if (!prepare) painter.FillRect({r.x + kItemPadX, r.y + 4.0f, r.w - kItemPadX * 2.0f, 1.0f}, WithAlpha(ink, 0.15f * alpha));
            continue;
        }
        if (it.kind == PopupItemKind::Label) {
            run.Set(it.label, type::kCaption, type::kMedium);
            const lg::Color tc = WithAlpha(ink, 0.55f * alpha);
            const lg::Point at{r.x + kItemPadX, r.y + 8.0f + (16.0f - run.Size().h) * 0.5f};
            if (prepare) run.Prepare(painter, at, tc, back);
            else run.Draw(painter, at, tc, back);
            continue;
        }
        if (!prepare && i == sub_hi_ && open_) PaintMenuRow(painter, page, r, false, true, sub_focus_, alpha);
        run.Set(it.label, type::kBody, type::kMedium);
        lg::Color tc = ink;
        if (it.destructive) tc = dark ? Hex(0xF87171) : Hex(0xDC2626);
        tc.a *= alpha;
        float x = r.x + kItemPadX;
        if (it.icon != Icon::None) {
            if (!prepare) DrawIcon(painter, it.icon, {x, r.y + (r.h - kIcon) * 0.5f, kIcon, kIcon}, tc);
            x += kIcon + kItemGap;
        }
        const lg::Point at{x, r.y + (r.h - run.Size().h) * 0.5f};
        if (prepare) run.Prepare(painter, at, tc, back);
        else run.Draw(painter, at, tc, back);
        const float ix = r.Right() - kItemPadX - kIcon, iy = r.y + (r.h - kIcon) * 0.5f;
        if (it.kind == PopupItemKind::Check && it.checked && !prepare) {
            const float s = kIcon / 24.0f;
            const lg::Point pts[3] = {{ix + 5.0f * s, iy + 12.5f * s}, {ix + 9.5f * s, iy + 17.0f * s}, {ix + 19.0f * s, iy + 7.5f * s}};
            painter.StrokeOpenPolyline(pts, 3, tc, 2.4f * s);
        }
        if (it.kind == PopupItemKind::Radio && it.checked && !prepare) {
            painter.FillRoundedRect({ix + kIcon * 0.5f - 4.0f, iy + kIcon * 0.5f - 4.0f, 8.0f, 8.0f}, 4.0f, tc);
        }
        if (!it.shortcut.empty()) {
            TextRun& kr = sub_side_[static_cast<size_t>(i)];
            kr.Set(it.shortcut, type::kCaption, type::kRegular);
            const lg::Color sc = WithAlpha(tc, 0.5f);
            const lg::Point sat{r.Right() - kItemPadX - kr.Size().w, r.y + (r.h - kr.Size().h) * 0.5f};
            if (prepare) kr.Prepare(painter, sat, sc, back);
            else kr.Draw(painter, sat, sc, back);
        }
    }
    if (!prepare) painter.PopRoundedClip();
}

// ---- typeahead ----

bool Popup::OnChar(wchar_t ch) {
    if (!open_ || !look_.list || ch < 0x21 || ch == 0x7F) return false;
    const uint64_t now = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (now - typed_at_ > 1000) typed_.clear();
    typed_at_ = now;
    typed_.push_back(static_cast<wchar_t>(std::towlower(ch)));
    auto starts = [this](const std::wstring& label) {
        if (label.size() < typed_.size()) return false;
        for (size_t k = 0; k < typed_.size(); ++k) {
            if (static_cast<wchar_t>(std::towlower(label[k])) != typed_[k]) return false;
        }
        return true;
    };
    const bool in_sub = sub_focus_ && sub_want_ >= 0;
    const int cur = in_sub ? sub_hi_ : highlight_;
    const int n = in_sub ? static_cast<int>(items_[static_cast<size_t>(slots_[static_cast<size_t>(sub_want_)].item)].sub.size())
                         : static_cast<int>(slots_.size());
    // 只打了一个字母：从下一项找起（同一字母连按逐个跳）；多个字母：当前项也算。
    const int from = typed_.size() == 1 ? cur + 1 : std::max(cur, 0);
    for (int k = 0; k < n; ++k) {
        const int i = ((from + k) % n + n) % n;
        if (in_sub) {
            if (SubPickable(i) &&
                starts(items_[static_cast<size_t>(slots_[static_cast<size_t>(sub_want_)].item)].sub[static_cast<size_t>(i)].label)) {
                sub_hi_ = i;
                Repaint();
                return true;
            }
        } else if (Pickable(i) && starts(items_[static_cast<size_t>(slots_[static_cast<size_t>(i)].item)].label)) {
            highlight_ = i;
            RevealHighlight();
            if (sub_want_ >= 0 && sub_want_ != i) CloseSub();
            Repaint();
            return true;
        }
    }
    return true;
}

void Popup::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    const PageColors page = Page(theme);
    if (!label_text_.empty()) {
        label_.Prepare(painter, {absolute_.x, absolute_.y + (kLabelLine - label_.Size().h) * 0.5f}, page.foreground,
                       page.stage);
    }
    if (!Active()) PaintTrigger(painter, theme, Geometry(), true);
}

void Popup::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const PageColors page = Page(theme);
    if (!label_text_.empty()) {
        label_.Draw(painter, {absolute_.x, absolute_.y + (kLabelLine - label_.Size().h) * 0.5f}, page.foreground,
                    page.stage);
    }
    if (Active()) return;   // 打开时触发器与面板都在宿主顶层画
    const Frame f = Geometry();
    PaintGlasses(painter, theme, f);
    PaintTrigger(painter, theme, f, false);
    if (FocusVisible()) DrawFocusRing(painter, f.a, f.a.h * 0.5f, -2.0f);
}

void Popup::PrepareTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!CanInteract()) { Close(); return; }
    Layout();
    const Frame f = Geometry();
    PaintTrigger(painter, theme, f, true);
    PaintPanel(painter, theme, f, true);
    const SubGeo g = SubGeometry(f);
    if (g.on) PaintSub(painter, theme, g, true);
}

void Popup::DrawTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!CanInteract()) return;
    const Frame f = Geometry();
    PaintGlasses(painter, theme, f);
    const SubGeo g = SubGeometry(f);
    if (g.on) PaintSubGlass(painter, theme, f, g);
    PaintTrigger(painter, theme, f, false);
    PaintPanel(painter, theme, f, false);
    if (g.on) PaintSub(painter, theme, g, false);
    if (FocusVisible() && (Stretches() || !f.blob)) DrawFocusRing(painter, f.a, f.a.h * 0.5f, -2.0f);
}

}  // namespace lg
