// tooltip.cpp —— 玻璃提示：包住的控件被指着 / 取得键盘焦点时，从它的边上长出一枚面玻璃小胶囊。
#include "lg/Tooltip.h"
#include "lg/Type.h"
#include "pane_glass.h"
#include "lg/Core.h"
#include "lg/Window.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace lg {

namespace {
constexpr float kH = 28.0f, kPadX = 10.0f, kFont = type::kCaption;
constexpr float kPadY = 6.0f, kLineGap = 1.0f;   // 多行：上下内边距、行距
constexpr float kMaxW = 300.0f;                  // 单行文字超过它就在中文标点处折行
constexpr float kNever = 1.0e6f;                 // 接管模式：让窗口原生提示永远等不到
constexpr float kGap = 8.0f, kEdge = 8.0f;
constexpr float kCloseDelay = 0.1f;
constexpr float kRelay = 0.4f;            // 刚关的提示接力窗口
constexpr float kFadeIn = 0.12f, kFadeOut = 0.1f;
constexpr float kFrom = 0.86f, kTo = 0.94f;   // 出场起点 / 退场终点缩放
constexpr float kBlur = 3.0f;
constexpr kit::SpringParam kGrow{22.0f, 0.68f};

double Now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
double g_last_close = -1e9;   // 同一进程内的提示接力（UI 线程独占）

bool AnyFocusVisible(const lg::Control& c) {
    if (c.FocusVisible()) return true;
    if (const lg::Panel* p = c.AsPanel()) {
        for (size_t i = 0; i < p->ChildCount(); ++i) {
            if (const lg::Control* k = p->ChildAt(i); k && AnyFocusVisible(*k)) return true;
        }
    }
    return false;
}
}  // namespace

Tooltip::Tooltip() {
    Orientation(Orient::Horizontal);
    // 悬停判定走窗口的 Hovered()（见 HoveredInside）
    scale_.Snap(kFrom);
}

Tooltip::Tooltip(std::wstring_view text, TooltipSide side) : Tooltip() {
    text_ = std::wstring(text);
    side_ = side;
}

Tooltip::~Tooltip() {
    native_.Disconnect();
    if (attached_ && host_) host_->DetachTop(*this);
}

Tooltip& Tooltip::Track(lg::Window& window) {
    track_ = true;
    side_ = TooltipSide::Bottom;
    native_ = window.BindNativeMessage([this](uint32_t msg, std::uintptr_t, std::intptr_t) { Native(msg); });
    return *this;
}

void Tooltip::Native(uint32_t msg) {
    switch (msg) {
    case 0x0200:   // WM_MOUSEMOVE：窗口处理完这条消息后悬停目标才更新，下一帧再看
    case 0x02A3:   // WM_MOUSELEAVE
        Animate();
        break;
    case 0x0201: case 0x0204: case 0x0207: case 0x020B:   // 各键按下
    case 0x020A: case 0x020E:                             // 滚轮
    case 0x0100: case 0x0104:                             // 按键
        if (open_ || fade_ > 0.0f || owner_) {
            hushed_ = true;
            hushed_owner_ = owner_;
        }
        Animate();
        break;
    default: break;
    }
}

const lg::Control* Tooltip::TrackTarget() const {
    const auto* w = WindowOf();
    const lg::Control* h = w ? w->Hovered() : nullptr;
    return h && h->Enabled() && h->HasToolTip() && !h->ToolTip().empty() ? h : nullptr;
}

void Tooltip::Load(const lg::Control& target) {
    owner_ = &target;
    anchor_ = target.ToolTipAnchor();
    if (target.ToolTip() != text_) {
        text_ = target.ToolTip();
        Invalidate();
    }
}

void Tooltip::Layout() {
    if (laid_ == text_ && !lines_.empty()) return;
    laid_ = text_;
    lines_.clear();
    std::wstring body = text_, hint;
    if (track_) {
        // “说明  ·  快捷键”：快捷键排成次级第二行。
        if (const size_t at = body.rfind(L"  \u00b7  "); at != std::wstring::npos && at > 0) {
            hint = body.substr(at + 5);
            body.resize(at);
        }
    }
    auto add = [this](std::wstring_view t, bool secondary) {
        Line& l = lines_.emplace_back();
        l.run.Set(t, kFont, secondary ? type::kRegular : type::kMedium);
        l.hint = secondary;
    };
    add(body, false);
    if (track_ && lines_.back().run.Size().w > kMaxW) {
        // 太长：在最靠近中间的中文标点后折一行。
        const size_t mid = body.size() / 2;
        size_t best = std::wstring::npos;
        for (size_t i = 1; i + 1 < body.size(); ++i) {
            const wchar_t c = body[i];
            if (c != L'\uff0c' && c != L'\uff1b' && c != L'\u3002' && c != L'\u3001' && c != L'\uff1a' && c != L'\u00b7') continue;
            if (best == std::wstring::npos || (i > mid ? i - mid : mid - i) < (best > mid ? best - mid : mid - best)) best = i;
        }
        if (best != std::wstring::npos) {
            std::wstring a = body.substr(0, best + 1), b = body.substr(best + 1);
            while (!a.empty() && a.back() == L' ') a.pop_back();
            if (a.size() > 1 && a.back() == L'\u00b7') { a.pop_back(); while (!a.empty() && a.back() == L' ') a.pop_back(); }
            while (!b.empty() && b.front() == L' ') b.erase(b.begin());
            lines_.clear();
            add(a, false);
            add(b, false);
        }
    }
    if (!hint.empty()) add(hint, true);
}

float Tooltip::BubbleW() const {
    float w = 0.0f;
    for (const Line& l : lines_) w = std::max(w, std::ceil(l.run.Size().w));
    return w + kPadX * 2.0f;
}

float Tooltip::BubbleH() const {
    if (lines_.size() <= 1) return kH;
    float h = kPadY * 2.0f + kLineGap * static_cast<float>(lines_.size() - 1);
    for (const Line& l : lines_) h += std::ceil(l.run.Size().h);
    return h;
}

Tooltip& Tooltip::Text(std::wstring_view text) {
    text_ = std::wstring(text);
    Invalidate();
    return *this;
}

Tooltip& Tooltip::Side(TooltipSide side) {
    side_ = side;
    Invalidate();
    return *this;
}

Tooltip& Tooltip::Delay(float seconds) {
    delay_ = std::max(0.0f, seconds);
    return *this;
}

bool Tooltip::FocusInside() const {
    for (size_t i = 0; i < ChildCount(); ++i) {
        if (const lg::Control* k = ChildAt(i); k && AnyFocusVisible(*k)) return true;
    }
    return false;
}

bool Tooltip::HoveredInside() const {
    // 窗口记录的悬停控件是自己或自己的后代（指针在按钮上时，悬停的是按钮）。
    const auto* w = WindowOf();
    const lg::Control* h = w ? w->Hovered() : nullptr;
    for (; h; h = h->Parent()) {
        if (h == this) return true;
    }
    return false;
}

bool Tooltip::Wanted() const {
    if (track_) {
        const lg::Control* t = TrackTarget();
        return t && !(hushed_ && t == hushed_owner_);
    }
    return !text_.empty() && Enabled() && (HoveredInside() || FocusInside());
}

void Tooltip::Draw(lg::Painter& painter, const lg::Theme& theme) {
    lg::StackPanel::Draw(painter, theme);
    if (!attached_) {
        host_ = FindGlassHost(*this);
        if (host_) {
            host_->AttachTop(*this);
            attached_ = true;
        }
    }
    // 焦点变化会重画本控件：这里起钟，OnAnimate 再判断要不要开。
    if (Wanted() != open_ || fade_ > 0.0f) Animate();
}

bool Tooltip::OnAnimate(float dt) {
    const bool base = lg::StackPanel::OnAnimate(dt);
    dt = std::min(dt, 0.05f);
    if (track_) {
        if (!attached_) {
            host_ = FindGlassHost(*this);
            if (host_) {
                host_->AttachTop(*this);
                attached_ = true;
            }
        }
        const lg::Control* t = TrackTarget();
        if (t != hushed_owner_) hushed_ = false, hushed_owner_ = nullptr;
        if (t) {
            // 原生提示静音：每个指到的控件第一次被看到时就把它的等待时间推到永远。
            if (t->ToolTipDelay() < kNever) const_cast<lg::Control*>(t)->ToolTipDelay(kNever);
            if (t != owner_) {
                // 换了控件：开着就原地换内容、重新长出来；否则从头等。
                if (open_ && !hushed_) {
                    Load(*t);
                    scale_.Snap(kFrom);
                } else {
                    wait_ = 0.0f;
                    if (fade_ <= 0.0f) Load(*t);
                }
            } else if (open_) {
                Load(*t);   // 文字可能变了（例如明暗按钮）
            }
        }
        if (fade_ <= 0.0f && !open_ && !t) owner_ = nullptr;
    }
    const bool want = Wanted();
    const bool still = MotionScale() <= 0.0f;
    bool moving = false;
    if (want != open_) {
        wait_ += dt;
        const float need = want ? (Now() - g_last_close < kRelay ? 0.0f : delay_) : kCloseDelay;
        if (wait_ >= need) {
            open_ = want;
            wait_ = 0.0f;
            if (open_) {
                // 新开：从朝向控件的那一边长出来。
                if (fade_ <= 0.0f) scale_.Snap(kFrom);
                // 接管模式：挪到顶层最上面，盖过之后才挂上的弹层（菜单、选择面板）。
                if (track_) {
                    if (const lg::Control* t = TrackTarget()) Load(*t);
                }
                if (track_ && host_ && fade_ <= 0.0f) {
                    host_->DetachTop(*this);
                    host_->AttachTop(*this);
                }
            } else {
                g_last_close = Now();
            }
        }
        moving = true;
    } else {
        wait_ = 0.0f;
    }
    if (open_) {
        fade_ = still ? 1.0f : std::min(1.0f, fade_ + dt / kFadeIn);
        if (still) scale_.Snap(1.0f);
        else moving = scale_.Step(1.0f, kGrow, dt) || moving;
        moving = moving || fade_ < 1.0f;
    } else if (fade_ > 0.0f) {
        fade_ = still ? 0.0f : std::max(0.0f, fade_ - dt / kFadeOut);
        // 退场：线性缩回 kTo（随淡出）。
        scale_.x = kTo + (std::min(scale_.x, 1.0f) - kTo) * fade_;
        scale_.v = 0.0f;
        moving = true;
    }
    // 只在有东西在动或还看得见时重画顶层（接管模式下每次指针移动都会走一帧，静止的那帧不碰合成）。
    if (moving || fade_ > 0.0f) {
        if (host_) host_->RepaintTop();
        Invalidate();
    }
    return base || moving;
}

lg::Rect Tooltip::Bubble(TooltipSide& side) const {
    const float w = BubbleW();
    const float bh = BubbleH();   // 高按行数来
    const lg::Rect a = track_ ? anchor_ : absolute_;
    const lg::Rect bounds = host_ ? host_->AbsoluteBounds() : lg::Rect{a.x - 1e4f, a.y - 1e4f, 2e4f, 2e4f};
    side = side_;
    // 放不下就翻到对边。
    switch (side) {
    case TooltipSide::Top:
        if (a.y - kGap - bh < bounds.y + kEdge) side = TooltipSide::Bottom;
        break;
    case TooltipSide::Bottom:
        if (a.Bottom() + kGap + bh > bounds.Bottom() - kEdge) side = TooltipSide::Top;
        break;
    case TooltipSide::Left:
        if (a.x - kGap - w < bounds.x + kEdge) side = TooltipSide::Right;
        break;
    case TooltipSide::Right:
        if (a.Right() + kGap + w > bounds.Right() - kEdge) side = TooltipSide::Left;
        break;
    }
    lg::Rect r{};
    switch (side) {
    case TooltipSide::Top: r = {a.x + (a.w - w) * 0.5f, a.y - kGap - bh, w, bh}; break;
    case TooltipSide::Bottom: r = {a.x + (a.w - w) * 0.5f, a.Bottom() + kGap, w, bh}; break;
    case TooltipSide::Left: r = {a.x - kGap - w, a.y + (a.h - bh) * 0.5f, w, bh}; break;
    case TooltipSide::Right: r = {a.Right() + kGap, a.y + (a.h - bh) * 0.5f, w, bh}; break;
    }
    // 左右超出宿主：向里推。
    r.x = std::clamp(r.x, bounds.x + kEdge, std::max(bounds.x + kEdge, bounds.Right() - kEdge - r.w));
    return r;
}

void Tooltip::PaintBubble(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (text_.empty()) return;
    Layout();
    if (fade_ <= 0.0f || lines_.empty()) return;
    TooltipSide side;
    const lg::Rect rest = Bubble(side);
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    const float s = scale_.x;
    // 缩放原点：朝向控件的那条边的中点（夹在控件的范围里）。
    const lg::Rect a = track_ ? anchor_ : absolute_;
    lg::Point o{};
    switch (side) {
    case TooltipSide::Top: o = {std::clamp(a.x + a.w * 0.5f, rest.x, rest.Right()), rest.Bottom()}; break;
    case TooltipSide::Bottom: o = {std::clamp(a.x + a.w * 0.5f, rest.x, rest.Right()), rest.y}; break;
    case TooltipSide::Left: o = {rest.Right(), rest.y + rest.h * 0.5f}; break;
    case TooltipSide::Right: o = {rest.x, rest.y + rest.h * 0.5f}; break;
    }
    const lg::Rect r{o.x + (rest.x - o.x) * s, o.y + (rest.y - o.y) * s, rest.w * s, rest.h * s};
    const float op = fade_;
    const lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, op} : lg::Color{0.09f, 0.09f, 0.09f, op};
    const lg::Color back = dark ? lg::Color{0.12f, 0.12f, 0.12f, 1.0f} : lg::Color{0.97f, 0.97f, 0.97f, 1.0f};
    const float blur = kBlur * (1.0f - op);
    const float radius = lines_.size() <= 1 ? r.h * 0.5f : 12.0f * s;
    if (!prepare) {
        DrawBoxShadow(painter, r, radius, 4.0f * s, 14.0f, {0.0f, 0.0f, 0.0f, (dark ? 0.3f : 0.1f) * op});
        pane::Paint(painter, *this, r, radius, op, dark, page.stage, HostMaterial(*this), rest.h);
    }
    painter.PushScale(o, s, s);
    if (lines_.size() == 1) {
        DrawRunBlurred(painter, lines_[0].run, lines_[0].run.CenterIn(rest), ink, blur, prepare, back);
    } else {
        // 多行左对齐；次级行（快捷键）用 60% 墨色。
        float y = rest.y + kPadY;
        for (Line& l : lines_) {
            const lg::Color c = l.hint ? lg::Color{ink.r, ink.g, ink.b, ink.a * 0.6f} : ink;
            DrawRunBlurred(painter, l.run, {rest.x + kPadX, y}, c, blur, prepare, back);
            y += std::ceil(l.run.Size().h) + kLineGap;
        }
    }
    painter.PopTransform();
}

void Tooltip::PrepareTop(lg::Painter& painter, const lg::Theme& theme) { PaintBubble(painter, theme, true); }

void Tooltip::DrawTop(lg::Painter& painter, const lg::Theme& theme) {
    PaintBubble(painter, theme, false);
}

}  // namespace lg
