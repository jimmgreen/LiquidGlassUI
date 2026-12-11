// label.cpp —— lg::Label：随 Scheme 取色的页面文字，单行省略 / 多行换行 / 末行省略。
#include "lg/Label.h"
#include "lg/Type.h"
#include "lg/Draw.h"
#include "lg/GlassPaint.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

constexpr float kUnbounded = 100000.0f;
constexpr wchar_t kEllipsis[] = L"\u2026";
// 玻璃展开：停留 0.35 s 后从文字流开（略带回弹），离开 0.08 s 后缩回再淡出。
constexpr float kOpenDelay = 0.35f, kCloseDelay = 0.08f;
constexpr float kPadX = 10.0f, kPadY = 6.0f;
constexpr kit::SpringParam kFlow{15.0f, 0.62f};
constexpr kit::SpringParam kBack{22.0f, 0.9f};

struct RoleSpec {
    float size;
    uint16_t weight;
};

RoleSpec SpecOf(lg::TextRole role) noexcept {
    switch (role) {
    case lg::TextRole::Display: return {type::kDisplay, type::kSemibold};
    case lg::TextRole::Title: return {type::kTitle, type::kSemibold};
    case lg::TextRole::Subtitle: return {type::kSubtitle, type::kSemibold};
    case lg::TextRole::BodyStrong: return {type::kBody, type::kSemibold};
    case lg::TextRole::Caption: return {type::kCaption, type::kRegular};
    case lg::TextRole::CaptionStrong: return {type::kCaption, type::kSemibold};
    case lg::TextRole::Overline: return {type::kOverline, type::kSemibold};
    case lg::TextRole::Mono: return {type::kCaption, type::kRegular};
    case lg::TextRole::Numeric: return {type::kBody, type::kMedium};
    case lg::TextRole::Body:
    case lg::TextRole::Icon:
    default: return {type::kBody, type::kRegular};
    }
}

// 前 n 个 UTF-16 单元，不切开代理对，去掉末尾空白，再接“…”。
std::wstring Clipped(const std::wstring& text, size_t n) {
    if (n > 0 && n < text.size() && text[n - 1] >= 0xD800 && text[n - 1] <= 0xDBFF) --n;
    while (n > 0 && (text[n - 1] == L' ' || text[n - 1] == L'\t' || text[n - 1] == L'\n' || text[n - 1] == L'\r')) --n;
    std::wstring out = text.substr(0, n);
    out += kEllipsis;
    return out;
}

}  // namespace

Label::Label(std::wstring_view text, lg::TextRole role) : text_(text) {
    const RoleSpec s = SpecOf(role);
    size_ = s.size;
    weight_ = s.weight;
    if (role == lg::TextRole::Mono) family_ = L"Cascadia Mono";
}

Label::Label(std::wstring_view text, float size, uint16_t weight) : text_(text), size_(size), weight_(weight) {}

Label::~Label() {
    if (attached_ && host_) host_->DetachTop(*this);
}

Label& Label::Reveal(bool value) {
    reveal_ = value;
    if (!reveal_) open_ = false;
    Changed();
    return *this;
}

void Label::Changed() {
    laid_width_ = -1.0f;
    full_for_w_ = -1.0f;
    RelayoutParent();
    Invalidate();
}

Label& Label::Text(std::wstring_view text) {
    if (text_ == text) return *this;
    text_.assign(text);
    Changed();
    return *this;
}

Label& Label::Role(lg::TextRole role) {
    const RoleSpec s = SpecOf(role);
    size_ = s.size;
    weight_ = s.weight;
    family_ = role == lg::TextRole::Mono ? L"Cascadia Mono" : L"";
    Changed();
    return *this;
}

Label& Label::FontSize(float size) {
    if (size_ == size) return *this;
    size_ = size;
    Changed();
    return *this;
}

Label& Label::Weight(uint16_t weight) {
    if (weight_ == weight) return *this;
    weight_ = weight;
    Changed();
    return *this;
}

Label& Label::Family(std::wstring_view family) {
    if (family_ == family) return *this;
    family_.assign(family);
    Changed();
    return *this;
}

Label& Label::Italic(bool value) {
    if (italic_ == value) return *this;
    italic_ = value;
    Changed();
    return *this;
}

Label& Label::Tone(LabelTone tone) {
    if (tone_ == tone) return *this;
    tone_ = tone;
    Invalidate();
    return *this;
}

Label& Label::Ink(lg::Color color) {
    ink_ = color;
    Invalidate();
    return *this;
}

Label& Label::TextAlign(lg::Align align) {
    if (align_ == align) return *this;
    align_ = align;
    Changed();
    return *this;
}

Label& Label::Wrap(bool value) {
    if (wrap_ == value) return *this;
    wrap_ = value;
    Changed();
    return *this;
}

Label& Label::MaxLines(int lines) {
    lines = std::max(0, lines);
    if (max_lines_ == lines) return *this;
    max_lines_ = lines;
    Changed();
    return *this;
}

Label& Label::LineHeight(float px) {
    if (line_height_ == px) return *this;
    line_height_ = std::max(0.0f, px);
    Changed();
    return *this;
}

lg::TextTypography Label::Typography() const {
    lg::TextTypography t;
    t.family = family_.empty() ? std::wstring(OverlayFontFamily()) : family_;
    t.size = size_;
    t.weight = weight_;
    t.italic = italic_;
    t.line_height = line_height_;
    t.alignment = wrap_ ? align_ : lg::Align::Leading;   // 多行由排版逐行对齐；单行在 Origin 里整体平移
    return t;
}

lg::Size Label::Fit(float width) {
    width = std::max(1.0f, std::min(width, kUnbounded));
    const lg::TextTypography t = Typography();
    truncated_ = false;
    if (!wrap_) {
        layout_.Layout(text_, t, kUnbounded, false);
        natural_w_ = layout_.ContentSize().w;
        shown_ = text_;
        if (!text_.empty() && natural_w_ > width + 0.5f) {
            // 二分：能放下的最长前缀 + “…”。
            size_t lo = 0, hi = text_.size();
            while (lo < hi) {
                const size_t mid = (lo + hi + 1) / 2;
                layout_.Layout(Clipped(text_, mid), t, kUnbounded, false);
                if (layout_.ContentSize().w <= width + 0.5f) lo = mid;
                else hi = mid - 1;
            }
            shown_ = Clipped(text_, lo);
            layout_.Layout(shown_, t, kUnbounded, false);
            truncated_ = true;
        }
    } else {
        layout_.Layout(text_, t, width, true);
        natural_w_ = width;
        shown_ = text_;
        if (max_lines_ > 0 && layout_.Lines().size() > static_cast<size_t>(max_lines_)) {
            size_t lo = 0, hi = text_.size();
            while (lo < hi) {
                const size_t mid = (lo + hi + 1) / 2;
                layout_.Layout(Clipped(text_, mid), t, width, true);
                if (layout_.Lines().size() <= static_cast<size_t>(max_lines_)) lo = mid;
                else hi = mid - 1;
            }
            shown_ = Clipped(text_, lo);
            layout_.Layout(shown_, t, width, true);
            truncated_ = true;
        }
    }
    laid_width_ = width;
    content_ = text_.empty() ? lg::Size{0.0f, std::ceil(size_ * 1.25f)} : layout_.ContentSize();
    if (wrap_) content_.w = std::min(content_.w, width);

    // 省略时把全文作为提示（调用方自己设过提示则不动）。
    if (truncated_ && !reveal_ && (!HasToolTip() || auto_tip_)) {
        if (lg::Control::ToolTip() != text_) ToolTip(std::wstring_view(text_));
        auto_tip_ = true;
    } else if ((!truncated_ || reveal_) && auto_tip_) {
        ToolTip(std::wstring_view{});
        auto_tip_ = false;
    }
    return content_;
}

lg::Size Label::Measure(lg::Size available, const lg::Theme&) {
    if (!wrap_) {
        // 期望整行宽；父级给得更窄时在 Arrange 里省略。
        if (laid_width_ < 0.0f) Fit(kUnbounded);
        measured_h_ = std::ceil(content_.h);
        return {std::ceil(natural_w_), measured_h_};
    }
    // 多行：可用宽无限（Row 的主轴、滚动区）时，用 MaxSize 宽，否则用上次实际排布的宽度。
    float w = available.w;
    if (w >= kUnbounded * 0.5f) {
        const float cap = lg::Control::MaxSize().w;
        if (cap > 0.0f && cap < kUnbounded * 0.5f) w = cap;
        else if (arranged_w_ > 0.0f) w = arranged_w_;
        else w = kUnbounded;
    }
    if (std::fabs(w - laid_width_) > 0.25f) Fit(w);
    measured_h_ = std::ceil(content_.h);
    return {std::ceil(content_.w), measured_h_};
}

void Label::Arrange(const lg::Rect& absolute) {
    lg::ControlOf<Label>::Arrange(absolute);
    if (wrap_) {
        arranged_w_ = absolute.w;
        if (std::fabs(absolute.w - laid_width_) > 0.25f) Fit(absolute.w);
        // 宽度和量的时候不同 → 行数变了：请父级按新高度再排一次（宽度不变后即收敛）。
        if (std::fabs(std::ceil(content_.h) - measured_h_) > 0.5f) RelayoutParent();
        return;
    }
    const bool need = (absolute.w + 0.5f < natural_w_) != truncated_ ||
                      (truncated_ && std::fabs(absolute.w - laid_width_) > 0.25f);
    if (need) Fit(absolute.w + 0.5f < natural_w_ ? absolute.w : kUnbounded);
}

lg::Color Label::InkOf(const lg::Theme& theme) const {
    if (ink_.a > 0.0f) return ink_;
    const lg::PageColors p = lg::PageOf(*this, theme);
    lg::Color c;
    switch (tone_) {
    // 通透：次级 / 三级 = 前景色按 muted / faint 的明度差换成透明度，彩色玻璃上透出底色。
    case LabelTone::Secondary: c = p.foreground; c.a *= p.dark ? 0.66f : 0.62f; break;
    case LabelTone::Tertiary: c = p.foreground; c.a *= p.dark ? 0.44f : 0.42f; break;
    case LabelTone::Accent: c = p.ring; break;
    case LabelTone::Success: c = lg::Color::Hex(p.dark ? 0x4ADE80 : 0x16A34A); break;
    case LabelTone::Warning: c = lg::Color::Hex(p.dark ? 0xFBBF24 : 0xB45309); break;
    case LabelTone::Danger: c = lg::Color::Hex(p.dark ? 0xF87171 : 0xDC2626); break;
    case LabelTone::Primary:
    default: c = p.foreground; break;
    }
    if (!Enabled()) c.a *= 0.45f;
    return c;
}

lg::Point Label::Origin() const {
    const lg::Rect r = AbsoluteBounds();
    float x = r.x;
    if (!wrap_) {
        const float spare = r.w - content_.w;
        if (align_ == lg::Align::Center) x += spare * 0.5f;
        else if (align_ == lg::Align::Trailing) x += spare;
    }
    // 单行在控件里竖直居中（工具栏、行内）；多行贴顶。
    const float y = wrap_ ? r.y : r.y + std::max(0.0f, (r.h - content_.h) * 0.5f);
    return {std::round(x), std::round(y)};
}

void Label::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (shown_.empty() || laid_width_ < 0.0f) return;
    const lg::PageColors p = lg::PageOf(*this, theme);
    lg::Color ink = InkOf(theme);
    ink.a *= 1.0f - std::clamp(fade_, 0.0f, 1.0f);   // 展开时原文让给玻璃里的全文
    if (prepare) layout_.Prepare(painter, Origin(), ink, p.stage);
    else if (ink.a > 0.0f) layout_.Draw(painter, Origin(), ink, p.stage);
}

void Label::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }

void Label::OnMouseEnter() {
    lg::ControlOf<Label>::OnMouseEnter();
    if (reveal_ && truncated_) Animate();
}

void Label::OnMouseLeave() {
    lg::ControlOf<Label>::OnMouseLeave();
    if (open_ || fade_ > 0.0f) Animate();
}

bool Label::OnAnimate(float dt_seconds) {
    const bool base = lg::ControlOf<Label>::OnAnimate(dt_seconds);
    const float dt = std::min(dt_seconds, 0.05f);
    const bool want = reveal_ && truncated_ && hovered_ && Enabled();
    const bool still = MotionScale() <= 0.0f;
    bool moving = false;
    if (want != open_) {
        wait_ += dt;
        if (wait_ >= (want ? kOpenDelay : kCloseDelay)) {
            open_ = want;
            wait_ = 0.0f;
            if (open_) {
                if (!attached_) {
                    host_ = FindGlassHost(*this);
                    if (host_) {
                        host_->AttachTop(*this);
                        attached_ = true;
                    }
                }
                if (fade_ <= 0.0f) grow_.Snap(0.0f);
            }
        }
        moving = true;
    } else {
        wait_ = 0.0f;
    }
    if (open_) {
        fade_ = still ? 1.0f : std::min(1.0f, fade_ + dt / 0.1f);
        if (still) grow_.Snap(1.0f);
        else moving = grow_.Step(1.0f, kFlow, dt) || moving;
        moving = moving || fade_ < 1.0f;
    } else if (fade_ > 0.0f) {
        if (still) {
            grow_.Snap(0.0f);
            fade_ = 0.0f;
        } else {
            grow_.Step(0.0f, kBack, dt);
            // 先缩回文字，再淡出。
            if (grow_.x < 0.15f) fade_ = std::max(0.0f, fade_ - dt / 0.08f);
            moving = true;
        }
    }
    if (host_) host_->RepaintTop();
    Invalidate();
    return base || moving;
}

lg::Rect Label::RevealRect(float t) const {
    const lg::Point o = Origin();
    const lg::Rect rest{o.x - kPadX, o.y - kPadY, content_.w + kPadX * 2.0f, content_.h + kPadY * 2.0f};
    if (!wrap_) {
        float full = std::ceil(full_size_.w) + kPadX * 2.0f;
        if (host_) full = std::min(full, host_->AbsoluteBounds().Right() - 8.0f - rest.x);
        full = std::max(full, rest.w);
        return {rest.x, rest.y, rest.w + (full - rest.w) * t, rest.h};
    }
    const float full = std::max(rest.h, std::ceil(full_size_.h) + kPadY * 2.0f);
    return {rest.x, rest.y, rest.w, rest.h + (full - rest.h) * t};
}

void Label::PaintReveal(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (fade_ <= 0.0f || text_.empty()) return;
    const float key = wrap_ ? laid_width_ : kUnbounded;
    if (std::fabs(full_for_w_ - key) > 0.25f) {
        full_.Layout(text_, Typography(), key, wrap_);
        full_size_ = full_.ContentSize();
        full_for_w_ = key;
    }
    const lg::PageColors p = lg::PageOf(*this, theme);
    const bool dark = p.dark;
    const float t = grow_.x;
    const lg::Rect r = RevealRect(t);
    const float radius = wrap_ ? 14.0f : r.h * 0.5f;
    lg::Color ink = InkOf(theme);
    ink.a *= fade_;
    const lg::Color back = dark ? lg::Color{0.12f, 0.12f, 0.12f, 1.0f} : lg::Color{0.97f, 0.97f, 0.97f, 1.0f};
    if (prepare) {
        full_.Prepare(painter, Origin(), ink, back);
        return;
    }
    DrawBoxShadow(painter, r, radius, 6.0f * std::max(0.0f, t), 18.0f, {0.0f, 0.0f, 0.0f, (dark ? 0.32f : 0.12f) * fade_});
    pane::Paint(painter, *this, r, radius, fade_, dark, p.stage, HostMaterial(*this), content_.h + kPadY * 2.0f);
    // 全文从原位续出：玻璃流到哪，字就露到哪。
    painter.PushClip({r.x + kPadX * 0.5f, r.y + 1.0f, std::max(0.0f, r.w - kPadX), std::max(0.0f, r.h - 2.0f)});
    full_.Draw(painter, Origin(), ink, back);
    painter.PopClip();
}

void Label::PrepareTop(lg::Painter& painter, const lg::Theme& theme) { PaintReveal(painter, theme, true); }

void Label::DrawTop(lg::Painter& painter, const lg::Theme& theme) { PaintReveal(painter, theme, false); }

void Label::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const lg::Rect r = AbsoluteBounds();
    const bool clip = truncated_ || content_.h > r.h + 0.5f;
    if (clip) painter.PushClip(r);
    Paint(painter, theme, false);
    if (clip) painter.PopClip();
}

}  // namespace lg
