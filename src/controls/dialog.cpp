// dialog.cpp —— 玻璃对话框：glass-dialog.tsx 的布局与 MOTION，玻璃与弹出面同一套（PANE）。
#include <windows.h>
#include "lg/Type.h"
#include "lg/Dialog.h"
#include "lg/Later.h"
#include "pane_glass.h"
#include "lg/Window.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace lg {

namespace {
constexpr uint32_t kVkTab = 0x09;
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkEscape = 0x1B;
constexpr uint32_t kVkSpace = 0x20;
constexpr uint32_t kVkBack = 0x08, kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkRight = 0x27, kVkDelete = 0x2E;

// 布局（PANE_LAYOUT / WIDTH / ACTION）
constexpr float kDialogW = 448.0f;   // 28rem
constexpr float kAlertW = 320.0f;    // 20rem
constexpr float kEdge = 16.0f;       // calc(100% − 2rem)
constexpr float kRadius = 38.0f;     // 14 + 24
constexpr float kPadX = 22.0f, kPadTop = 23.0f, kPadBottom = 14.0f;
constexpr float kGap = 16.0f;        // gap-4
constexpr float kFooterInset = 8.0f; // -mx-2：按钮离边 14
constexpr float kFooterTop = 10.0f;  // mt-2.5
constexpr float kDescUp = 10.0f;     // -mt-2.5
constexpr float kIconSize = 48.0f, kIconUp = 4.0f;   // size-12，-mb-1
constexpr float kBtnH = 48.0f, kBtnGap = 10.0f, kBtnPadX = 20.0f;
constexpr float kTitleSize = type::kSubtitle, kTitleLine = 22.0f;
constexpr float kDescSize = type::kBody, kDescLine = 20.0f;
// 表单输入框（glass-dialog-basic：-mx-2 h-12 rounded-full bg-current/8 px-5，字随面板 15px）
constexpr float kFieldPad = 20.0f, kFieldSize = type::kBody;
constexpr float kBlink = 0.53f;   // Windows 默认插入符闪烁
constexpr lg::Color kSelection{0.196f, 0.569f, 1.0f, 0.3f};   // 与 Search 同一选区色（#3291FF / 30%）
// MOTION
constexpr kit::SpringParam kRise{16.0f, 0.6f};
constexpr float kFrom = 0.92f, kSink = 0.97f;
constexpr float kFadeIn = 0.2f, kFadeOut = 0.15f;
constexpr float kPressTime = 0.15f;
// 复选框（"Don't ask again"）：方框 18、圆角 5，离字 8，比字的行低 2；字 14/20。
constexpr float kCheckBox = 18.0f, kCheckRadius = 5.0f, kCheckGap = 8.0f, kCheckDown = 2.0f;
constexpr float kCheckSize = 14.0f, kCheckLine = 20.0f, kCheckDraw = 0.2f;
// 按下按钮时面板的光（Popup 的 GLOW.select 同一组值）。
constexpr float kGlowSelect = 0.45f, kSelectReach = 1.6f, kSelectSpread = 1.2f;
constexpr uint32_t kVkPeriod = 0xBE;   // VK_OEM_PERIOD

constexpr lg::Color Hex(uint32_t rgb) noexcept {
    return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f, 1.0f};
}
lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
float Bezier(float x1, float y1, float x2, float y2, float x) noexcept {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    auto bx = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * x1 + 3.0f * (1 - t) * t * t * x2 + t * t * t; };
    auto by = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * y1 + 3.0f * (1 - t) * t * t * y2 + t * t * t; };
    float lo = 0.0f, hi = 1.0f, t = x;
    for (int i = 0; i < 22; ++i) {
        t = (lo + hi) * 0.5f;
        if (bx(t) < x) lo = t;
        else hi = t;
    }
    return by(t);
}
float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
float EaseOut(float x) noexcept { return Bezier(0.0f, 0.0f, 0.58f, 1.0f, x); }        // CSS ease-out
float EaseStrong(float x) noexcept { return Bezier(0.23f, 1.0f, 0.32f, 1.0f, x); }

// 按词换行（中文按字）。
std::vector<std::wstring> Wrap(const std::wstring& text, float size, uint16_t weight, float max_w) {
    std::vector<std::wstring> lines;
    TextRun probe;
    std::wstring line;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t next = pos + 1;
        if (text[pos] < 0x2E80) {
            next = text.find(L' ', pos);
            next = next == std::wstring::npos ? text.size() : next + 1;
        }
        const std::wstring piece = text.substr(pos, next - pos);
        std::wstring cand = line + piece;
        std::wstring trimmed = cand;
        while (!trimmed.empty() && trimmed.back() == L' ') trimmed.pop_back();
        probe.Set(trimmed, size, weight);
        if (!line.empty() && probe.Size().w > max_w) {
            while (!line.empty() && line.back() == L' ') line.pop_back();
            lines.push_back(line);
            line = piece;
        } else {
            line = cand;
        }
        pos = next;
    }
    while (!line.empty() && line.back() == L' ') line.pop_back();
    if (!line.empty()) lines.push_back(line);
    return lines;
}

bool KeyDown(int vk) noexcept { return (GetKeyState(vk) & 0x8000) != 0; }
bool IsWordChar(wchar_t c) noexcept { return std::iswalnum(c) || c == L'_' || c >= 0x2E80; }

std::wstring Trim(const std::wstring& v) {
    size_t a = 0, b = v.size();
    while (a < b && std::iswspace(v[a])) ++a;
    while (b > a && std::iswspace(v[b - 1])) --b;
    return v.substr(a, b - a);
}
}  // namespace

Dialog::Dialog() = default;

Dialog::~Dialog() {
    *alive_ = false;
    Detach();
}

Dialog& Dialog::Alert(bool alert) {
    alert_ = alert;
    laid_for_ = -1.0f;
    return *this;
}
Dialog& Dialog::Title(std::wstring_view text) {
    title_ = std::wstring(text);
    laid_for_ = -1.0f;
    return *this;
}
Dialog& Dialog::Description(std::wstring_view text) {
    desc_ = std::wstring(text);
    laid_for_ = -1.0f;
    return *this;
}
Dialog& Dialog::Icon(lg::Icon icon) {
    icon_ = icon;
    laid_for_ = -1.0f;
    return *this;
}
Dialog& Dialog::Action(std::wstring_view label, DialogAction look, std::function<void()> fn) {
    Button b;
    b.label = std::wstring(label);
    b.look = look;
    b.fn = std::move(fn);
    buttons_.push_back(std::move(b));
    laid_for_ = -1.0f;
    return *this;
}
Dialog& Dialog::Stack(int mode) {
    stack_mode_ = mode;
    laid_for_ = -1.0f;
    return *this;
}
Dialog& Dialog::Dim(float dim) {
    dim_ = std::clamp(dim, 0.0f, 1.0f);
    return *this;
}
Dialog& Dialog::Field(std::wstring_view value, std::wstring_view placeholder,
                      std::function<void(const std::wstring&)> submit) {
    has_field_ = true;
    field_default_ = std::wstring(value);
    field_ = field_default_;
    placeholder_ = std::wstring(placeholder);
    submit_ = std::move(submit);
    Relayout();
    laid_for_ = -1.0f;
    return *this;
}

Dialog& Dialog::Check(std::wstring_view label, bool checked, std::function<void(bool)> fn) {
    has_check_ = true;
    check_label_ = std::wstring(label);
    check_on_ = checked;
    check_t_ = checked ? 1.0f : 0.0f;
    on_check_ = std::move(fn);
    laid_for_ = -1.0f;
    return *this;
}
Dialog& Dialog::Confirms() {
    if (!buttons_.empty()) buttons_.back().confirm = true;
    return *this;
}
void Dialog::Ask(std::function<void(bool)> answer) {
    // 开着（或另一个问题还没答）时排队，关上后依次打开。
    if (open_ || asking_) {
        asks_.push_back(std::move(answer));
        return;
    }
    asking_ = std::move(answer);
    Open();
    if (!open_ && asking_) {   // 没有宿主：打不开就当没同意
        auto a = std::move(asking_);
        asking_ = nullptr;
        a(false);
    }
}

void Dialog::Toggle() {
    check_on_ = !check_on_;
    Animate();
    Repaint();
    if (on_check_) {
        const auto fn = on_check_;
        fn(check_on_);
    }
}

// ---- 开关 ----

void Dialog::Open() {
    if (open_) return;
    host_ = FindGlassHost(*this);
    if (!host_) return;
    open_ = true;
    // 从此刻的样子接着走（CSS transition 被打断时同样如此）。
    if (op_ <= 0.0f) scale_.Snap(kFrom);
    op_from_ = op_;
    t_ = 0.0f;
    hot_ = down_ = -1;
    focus_ = buttons_.empty() ? -1 : 0;   // 第一个按钮（Alert：最不具破坏性的回答）
    selecting_ = false;
    check_focus_ = check_down_ = false;
    closed_by_ = -1;
    if (has_field_) {
        // 每次打开都从当前名字开始（defaultValue），焦点在框里、全文选中（autoFocus 的 input 被选中）。
        field_ = field_default_;
        Relayout();
        anchor_ = 0;
        caret_ = field_.size();
        scroll_ = 0.0f;
        field_focus_ = true;
        focus_ = -1;
    }
    // 关上时把焦点还回去（打开它的按钮）。
    return_to_ = nullptr;
    if (auto* w = WindowOf()) {
        lg::Control* f = w->Focused();
        if (f != this) return_to_ = f;
    }
    if (!attached_) {
        host_->AttachTop(*this);
        attached_ = true;
    }
    Focus();
    Wake();
    if (on_open_) on_open_(true);
    Animate();
    Repaint();
}

void Dialog::Close() {
    if (!open_) return;
    open_ = false;
    op_from_ = op_;
    sc_from_ = scale_.x;
    t_ = 0.0f;
    down_ = -1;
    selecting_ = false;
    ++blink_gen_;   // 停掉插入符
    if (lg::Control* r = return_to_) {
        return_to_ = nullptr;
        r->Focus();
    } else {
        Blur();
    }
    if (on_open_) on_open_(false);
    // createConfirm：只有确认按钮关上时回答 true。
    const int by = closed_by_;
    closed_by_ = -1;
    if (asking_) {
        auto a = std::move(asking_);
        asking_ = nullptr;
        a(by >= 0 && by < static_cast<int>(buttons_.size()) && buttons_[static_cast<size_t>(by)].confirm);
    }
    Animate();
    Repaint();
}

void Dialog::Detach() {
    if (!attached_) return;
    attached_ = false;
    if (host_) host_->DetachTop(*this);
}

void Dialog::Repaint() {
    if (host_) host_->RepaintTop();
}

void Dialog::Choose(int i) {
    if (i < 0 || i >= static_cast<int>(buttons_.size())) return;
    // 有表单时 Solid 是 type="submit"：先过 required，再关。
    if (has_field_ && buttons_[static_cast<size_t>(i)].look == DialogAction::Solid) {
        Submit();
        return;
    }
    const auto fn = buttons_[static_cast<size_t>(i)].fn;
    closed_by_ = i;
    Close();
    if (fn) fn();
}

void Dialog::Submit() {
    const std::wstring v = Trim(field_);
    if (v.empty()) {
        // required：空的不提交、不关，焦点回到框里（浏览器的提示气泡不移植）。
        field_focus_ = true;
        check_focus_ = false;
        focus_ = -1;
        Wake();
        Repaint();
        return;
    }
    field_default_ = v;
    std::function<void()> fn;
    for (const Button& b : buttons_) {
        if (b.look == DialogAction::Solid) {
            fn = b.fn;
            break;
        }
    }
    const auto submit = submit_;
    Close();
    if (submit) submit(v);
    if (fn) fn();
}

// ---- 输入框 ----

void Dialog::Relayout() {
    lg::TextTypography t;
    t.family = std::wstring(OverlayFontFamily());
    t.size = kFieldSize;
    t.weight = 400;
    field_layout_.Layout(field_, t, 100000.0f, false);
}

lg::Rect Dialog::FieldRect() const {
    const lg::Rect pane = PaneRect();
    const float fx = kPadX - kFooterInset;
    return {pane.x + fx, pane.y + field_y_, pane_w_ - fx * 2.0f, kBtnH};
}

bool Dialog::InField(lg::Point p) const {
    if (!has_field_) return false;
    const lg::Rect r = FieldRect();
    return p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom();
}

size_t Dialog::CaretAt(lg::Point p) const {
    if (field_.empty()) return 0;
    const lg::Rect r = FieldRect();
    const lg::Rect c = field_layout_.Caret(0);
    const float x = p.x - (r.x + kFieldPad) + scroll_;
    return std::min(field_layout_.HitTest({x, c.y + c.h * 0.5f}).index, field_.size());
}

void Dialog::EraseSelection() {
    if (caret_ == anchor_) return;
    const size_t lo = std::min(caret_, anchor_), hi = std::max(caret_, anchor_);
    field_.erase(lo, hi - lo);
    caret_ = anchor_ = lo;
}

void Dialog::Insert(std::wstring_view text) {
    std::wstring clean;
    for (wchar_t c : text) {
        if (c == L'\r' || c == L'\n' || c == L'\t') clean.push_back(L' ');   // 单行
        else if (c >= 0x20 && c != 0x7F) clean.push_back(c);
    }
    EraseSelection();
    field_.insert(caret_, clean);
    caret_ += clean.size();
    anchor_ = caret_;
    Relayout();
    Wake();
    Repaint();
}

void Dialog::Wake() {
    caret_on_ = true;
    const uint64_t gen = ++blink_gen_;
    if (!open_ || !field_focus_) return;
    if (auto* w = WindowOf()) {
        auto alive = alive_;
        Later(*w, kBlink, [this, alive, gen]() {
            if (*alive) Blink(gen);
        });
    }
}

void Dialog::Blink(uint64_t gen) {
    if (gen != blink_gen_ || !open_ || !field_focus_) return;
    caret_on_ = !caret_on_;
    Repaint();
    if (auto* w = WindowOf()) {
        auto alive = alive_;
        Later(*w, kBlink, [this, alive, gen]() {
            if (*alive) Blink(gen);
        });
    }
}

void Dialog::OnFocusChanged(bool focused) {
    GlassOf::OnFocusChanged(focused);
    // 窗口失去激活时逻辑焦点也走了：插入符停下；回来时（或点回面板）重新开始闪。
    if (focused) Wake();
    else ++blink_gen_;
    Repaint();
}

bool Dialog::OnChar(wchar_t ch) {
    if (!open_ || !field_focus_) return false;
    if (ch < 0x20 || ch == 0x7F) return true;   // Ctrl+字母 / Enter / Esc 的字符由 OnKey 处理
    Insert(std::wstring_view(&ch, 1));
    return true;
}

bool Dialog::ImeCaret(lg::Point& window_dip, float& height_dip) const {
    if (!open_ || !field_focus_) return false;
    const lg::Rect r = FieldRect();
    const lg::Rect c = field_layout_.Caret(caret_);
    const float line = c.h > 0.0f ? c.h : kFieldSize * 1.25f;
    window_dip = {r.x + kFieldPad - scroll_ + c.x, r.y + (kBtnH - line) * 0.5f};
    height_dip = line;
    return true;
}

// ---- 布局 ----

void Dialog::Layout(float host_w) {
    if (std::fabs(laid_for_ - host_w) < 0.5f) return;
    laid_for_ = host_w;
    pane_w_ = std::min(alert_ ? kAlertW : kDialogW, host_w - kEdge * 2.0f);
    const float inner = pane_w_ - kPadX * 2.0f;
    float y = kPadTop;
    bool first = true;
    auto gap = [&](float g) {
        if (!first) y += g;
        first = false;
    };
    if (icon_ != lg::Icon::None) {
        gap(kGap);
        icon_y_ = y;
        y += kIconSize - kIconUp;
    }
    title_lines_.clear();
    desc_lines_.clear();
    if (!title_.empty()) {
        gap(kGap);
        title_y_ = y;
        title_lines_ = Wrap(title_, kTitleSize, 600, inner);
        y += kTitleLine * static_cast<float>(title_lines_.size());
    }
    if (!desc_.empty()) {
        gap(kGap - kDescUp);
        desc_y_ = y;
        desc_lines_ = Wrap(desc_, kDescSize, 400, inner);
        y += kDescLine * static_cast<float>(desc_lines_.size());
    }
    if (has_field_) {
        // <form class="flex flex-col gap-4">：框在正文下 16、按钮在框下 16 + mt-2.5。
        gap(kGap);
        field_y_ = y;
        y += kBtnH;
    }
    if (has_check_) {
        // 复选框在按钮上方一行（与正文 / 输入框同一个 gap-4）。
        gap(kGap);
        check_y_ = y;
        check_run_.Set(check_label_, kCheckSize, 400);
        check_w_ = kCheckBox + kCheckGap + check_run_.Size().w;
        y += kCheckLine;
    }
    // 按钮：每个从半行起、不比自己的字窄；放不下就换行（Cancel 去下面）。
    const int n = static_cast<int>(buttons_.size());
    if (n > 0) {
        gap(kGap + kFooterTop);
        const float fx = kPadX - kFooterInset, fw = pane_w_ - fx * 2.0f;
        const float half = (fw - kBtnGap) * 0.5f;
        bool fits = true;
        TextRun probe;
        for (const Button& b : buttons_) {
            probe.Set(b.label, type::kBody, type::kSemibold);
            if (probe.Size().w + kBtnPadX * 2.0f > half) fits = false;
        }
        stacked_ = stack_mode_ == 1 || (stack_mode_ == -1 && (n > 2 || (n == 2 && !fits)));
        if (!stacked_ && n <= 2) {
            const float w = n == 1 ? fw : half;
            for (int i = 0; i < n; ++i) {
                buttons_[static_cast<size_t>(i)].r = {fx + (w + kBtnGap) * static_cast<float>(i), y, w, kBtnH};
            }
            y += kBtnH;
        } else if (!stacked_) {
            const float w = (fw - kBtnGap * static_cast<float>(n - 1)) / static_cast<float>(n);
            for (int i = 0; i < n; ++i) {
                buttons_[static_cast<size_t>(i)].r = {fx + (w + kBtnGap) * static_cast<float>(i), y, w, kBtnH};
            }
            y += kBtnH;
        } else {
            // flex-col-reverse：最后一个（主操作）在最上。
            for (int i = n - 1; i >= 0; --i) {
                buttons_[static_cast<size_t>(i)].r = {fx, y, fw, kBtnH};
                y += kBtnH + (i > 0 ? kBtnGap : 0.0f);
            }
        }
    }
    pane_h_ = y + kPadBottom;
    runs_.clear();
    runs_.resize(title_lines_.size() + desc_lines_.size() + buttons_.size());
}

lg::Rect Dialog::PaneRect() const {
    if (!host_) return {};
    const lg::Rect hb = Area();
    return {std::round(hb.x + (hb.w - pane_w_) * 0.5f), std::round(hb.y + (hb.h - pane_h_) * 0.5f), pane_w_, pane_h_};
}

lg::Rect Dialog::CheckRect() const {
    if (!has_check_) return {};
    const lg::Rect pane = PaneRect();
    return {pane.x + kPadX, pane.y + check_y_, check_w_, kCheckLine};
}

int Dialog::ButtonAt(lg::Point p) const {
    const lg::Rect pane = PaneRect();
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        const lg::Rect& r = buttons_[static_cast<size_t>(i)].r;
        const float x = p.x - pane.x, y = p.y - pane.y;
        if (x >= r.x && x <= r.Right() && y >= r.y && y <= r.Bottom()) return i;
    }
    return -1;
}

// ---- 动作 ----

bool Dialog::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    t_ += dt;
    if (open_) {
        op_ = still ? 1.0f : Lerp(op_from_, 1.0f, EaseOut(std::min(1.0f, t_ / kFadeIn)));
        if (still) scale_.Snap(1.0f);
        else moving = scale_.Step(1.0f, kRise, dt) || moving;
        moving = moving || t_ < kFadeIn;
    } else {
        const float k = still ? 1.0f : EaseStrong(std::min(1.0f, t_ / kFadeOut));
        op_ = Lerp(op_from_, 0.0f, k);
        scale_.Snap(Lerp(sc_from_, kSink, k));
        if (k >= 1.0f) {
            op_ = 0.0f;
            Detach();
        } else {
            moving = true;
        }
        // 排队的问题：前一个关完，下一个接着打开（不离开顶层）。
        if (k >= 1.0f && !asks_.empty() && !asking_) {
            asking_ = std::move(asks_.front());
            asks_.erase(asks_.begin());
            Open();
            moving = true;
        }
    }
    // 勾画出来 / 收回。
    {
        const float target = check_on_ ? 1.0f : 0.0f;
        if (check_t_ != target) {
            const float step = still ? 1.0f : dt / kCheckDraw;
            check_t_ = check_t_ < target ? std::min(target, check_t_ + step) : std::max(target, check_t_ - step);
            moving = true;
        }
    }
    // GLOW：按下即亮（快升），按住保持，松开后 hold 再淡出并扩散。
    if (still) {
        glow_.Snap(0.0f);
        glow_spread_.Snap(0.0f);
        glow_hold_ = 0.0f;
    } else {
        const kit::GlowSet tune = kit::kGlow;
        const bool on = down_ >= 0 || glow_hold_ > 0.0f;
        const bool holding = glow_hold_ > 0.0f;
        glow_hold_ = std::max(0.0f, glow_hold_ - dt);
        const bool ga = glow_.Step(on ? glow_level_ : 0.0f, {on ? tune.rise_speed : tune.fade_speed, 1.0f}, dt);
        const bool gb = glow_spread_.Step(on || glow_.x > 0.004f ? 1.0f : 0.0f, {tune.spread_speed, 1.0f}, dt);
        moving = moving || holding || ga || (gb && glow_.x > 0.004f);
    }
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        Button& b = buttons_[static_cast<size_t>(i)];
        const float pt = down_ == i && hot_ == i ? 1.0f : 0.0f;
        const float ht = hot_ == i ? 1.0f : 0.0f;
        const float step = still ? 1.0f : dt / kPressTime;
        auto toward = [&](float& v, float target) {
            if (v == target) return;
            v = v < target ? std::min(target, v + step) : std::max(target, v - step);
            moving = true;
        };
        toward(b.press, pt);
        toward(b.hover, ht);
    }
    Repaint();
    return moving;
}

// ---- 指针 / 键盘 ----

bool Dialog::CapturesTop(lg::Point p) const {
    // 打开时整页都归它（模态）；inline 只拦框里（modal="trap-focus"：框外的页面照常可用）；关的路上不拦。
    if (!attached_ || !open_) return false;
    if (!frame_) return true;
    const lg::Rect a = Area();
    return p.x >= a.x && p.x <= a.Right() && p.y >= a.y && p.y <= a.Bottom();
}

lg::Rect Dialog::Area() const {
    if (frame_) return frame_->AbsoluteBounds();
    return host_ ? host_->AbsoluteBounds() : lg::Rect{};
}

Dialog& Dialog::Inline(lg::Control& frame, float radius) {
    frame_ = &frame;
    frame_r_ = std::max(0.0f, radius);
    laid_for_ = -1.0f;
    return *this;
}

void Dialog::TopMouseDown(lg::Point p, uint32_t) {
    if (!open_) return;
    const lg::Rect pane = PaneRect();
    const bool inside = p.x >= pane.x && p.x <= pane.Right() && p.y >= pane.y && p.y <= pane.Bottom();
    if (!inside) {
        if (!alert_) Close();   // Alert：外面按一下不关
        return;
    }
    // 模态：按在面板上把键盘焦点收回来（窗口失活再回来后逻辑焦点可能已被清掉）。
    if (!HasFocus()) Focus();
    if (InField(p)) {
        field_focus_ = true;
        check_focus_ = false;
        focus_ = -1;
        caret_ = CaretAt(p);
        if (!KeyDown(VK_SHIFT)) anchor_ = caret_;
        selecting_ = true;
        Wake();
        Repaint();
        return;
    }
    if (has_check_) {
        const lg::Rect cr = CheckRect();
        if (p.x >= cr.x && p.x <= cr.Right() && p.y >= cr.y && p.y <= cr.Bottom()) {
            check_down_ = true;
            check_focus_ = true;
            field_focus_ = false;
            focus_ = -1;
            Repaint();
            return;
        }
    }
    down_ = ButtonAt(p);
    hot_ = down_;
    if (down_ >= 0) {
        focus_ = down_;
        field_focus_ = false;   // 按钮拿走焦点
        check_focus_ = false;
        // 按在关闭部件上：面板在按点处亮起（GLOW.select）。
        if (glow_.x < 0.08f) glow_spread_.Snap(0.0f);
        glow_at_ = {p.x - (pane.x + pane.w * 0.5f), p.y - (pane.y + pane.h * 0.5f)};
        glow_level_ = std::min(std::max(glow_.x, 0.0f) + kGlowSelect, kit::kGlow.stack);
        glow_hold_ = kit::kGlow.hold;
    }
    Animate();
}

void Dialog::TopMouseMove(lg::Point p, uint32_t) {
    if (!open_) return;
    if (selecting_) {
        const size_t c = CaretAt(p);
        if (c != caret_) {
            caret_ = c;
            Wake();
            Repaint();
        }
        return;
    }
    const int i = ButtonAt(p);
    if (i != hot_) {
        hot_ = i;
        Animate();
    }
}

void Dialog::TopMouseUp(lg::Point p, uint32_t) {
    const int was = down_;
    down_ = -1;
    selecting_ = false;
    if (check_down_) {
        check_down_ = false;
        const lg::Rect cr = CheckRect();
        if (open_ && p.x >= cr.x && p.x <= cr.Right() && p.y >= cr.y && p.y <= cr.Bottom()) Toggle();
    }
    if (open_ && was >= 0 && ButtonAt(p) == was) Choose(was);
    Animate();
}

void Dialog::TopMouseLeave() {
    hot_ = -1;
    Animate();
}

lg::CursorShape Dialog::TopCursor(lg::Point p) const {
    if (InField(p) || selecting_) return lg::CursorShape::IBeam;
    if (has_check_) {
        const lg::Rect cr = CheckRect();
        if (p.x >= cr.x && p.x <= cr.Right() && p.y >= cr.y && p.y <= cr.Bottom()) return lg::CursorShape::Hand;
    }
    return ButtonAt(p) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

bool Dialog::OnKey(uint32_t vk) {
    if (!open_) return false;
    const int n = static_cast<int>(buttons_.size());
    if (vk == kVkEscape || (vk == kVkPeriod && KeyDown(VK_CONTROL))) {   // Ctrl+. = Command-Period
        Close();
        return true;
    }
    if (vk == kVkTab) {
        // 焦点困在对话框里（focus trap）：输入框 → 按钮 → 回到输入框；Shift+Tab 倒着走。
        std::vector<int> stops;
        if (has_field_) stops.push_back(-1);
        if (has_check_) stops.push_back(-2);
        for (int i = 0; i < n; ++i) stops.push_back(i);
        if (!stops.empty()) {
            const int cur = field_focus_ ? -1 : (check_focus_ ? -2 : focus_);
            int at = 0;
            for (int i = 0; i < static_cast<int>(stops.size()); ++i) {
                if (stops[static_cast<size_t>(i)] == cur) at = i;
            }
            const int m = static_cast<int>(stops.size());
            at = (at + (KeyDown(VK_SHIFT) ? m - 1 : 1)) % m;
            const int next = stops[static_cast<size_t>(at)];
            field_focus_ = next == -1;
            check_focus_ = next == -2;
            focus_ = next < 0 ? -1 : next;
            if (field_focus_) {   // Tab 进输入框：全文选中
                anchor_ = 0;
                caret_ = field_.size();
            }
            Wake();
        }
        Repaint();
        return true;
    }
    if (field_focus_) {
        const bool shift = KeyDown(VK_SHIFT), ctrl = KeyDown(VK_CONTROL);
        const size_t lo = std::min(caret_, anchor_), hi = std::max(caret_, anchor_);
        auto move = [&](size_t to) {
            caret_ = std::min(to, field_.size());
            if (!shift) anchor_ = caret_;
            Wake();
            Repaint();
        };
        auto word_left = [&](size_t i) {
            while (i > 0 && !IsWordChar(field_[i - 1])) --i;
            while (i > 0 && IsWordChar(field_[i - 1])) --i;
            return i;
        };
        auto word_right = [&](size_t i) {
            while (i < field_.size() && !IsWordChar(field_[i])) ++i;
            while (i < field_.size() && IsWordChar(field_[i])) ++i;
            return i;
        };
        auto step_left = [&](size_t i) {
            if (i == 0) return i;
            --i;
            if (i > 0 && field_[i] >= 0xDC00 && field_[i] <= 0xDFFF) --i;   // 代理对
            return i;
        };
        auto step_right = [&](size_t i) {
            if (i >= field_.size()) return i;
            ++i;
            if (i < field_.size() && field_[i] >= 0xDC00 && field_[i] <= 0xDFFF) ++i;
            return i;
        };
        switch (vk) {
        case kVkReturn:
            Submit();
            return true;
        case kVkLeft:
            if (!shift && lo != hi && !ctrl) move(lo);
            else move(ctrl ? word_left(caret_) : step_left(caret_));
            return true;
        case kVkRight:
            if (!shift && lo != hi && !ctrl) move(hi);
            else move(ctrl ? word_right(caret_) : step_right(caret_));
            return true;
        case kVkHome:
            move(0);
            return true;
        case kVkEnd:
            move(field_.size());
            return true;
        case kVkBack:
        case kVkDelete:
            if (lo == hi) {
                const bool back = vk == kVkBack;
                const size_t to = back ? (ctrl ? word_left(caret_) : step_left(caret_))
                                       : (ctrl ? word_right(caret_) : step_right(caret_));
                anchor_ = to;
            }
            EraseSelection();
            Relayout();
            Wake();
            Repaint();
            return true;
        default:
            break;
        }
        if (ctrl) {
            switch (vk) {
            case 'A':
                anchor_ = 0;
                caret_ = field_.size();
                Wake();
                Repaint();
                return true;
            case 'C':
            case 'X':
                if (lo != hi) {
                    lg::clipboard::Text(std::wstring_view(field_).substr(lo, hi - lo));
                    if (vk == 'X') {
                        EraseSelection();
                        Relayout();
                        Wake();
                        Repaint();
                    }
                }
                return true;
            case 'V':
                Insert(lg::clipboard::Text());
                return true;
            default:
                break;
            }
        }
        return false;   // 其余键（含空格）让给 OnChar
    }
    if (check_focus_) {
        if (vk == kVkSpace) {
            Toggle();
            return true;
        }
        if (vk == kVkReturn) {   // 表单里的 Enter：按主操作（Solid），没有就不动
            for (int i = n - 1; i >= 0; --i) {
                if (buttons_[static_cast<size_t>(i)].look == DialogAction::Solid) {
                    Choose(i);
                    break;
                }
            }
            return true;
        }
        return false;
    }
    switch (vk) {
    case kVkReturn:
    case kVkSpace:
        if (focus_ >= 0) Choose(focus_);
        return true;
    default:
        return false;
    }
}

// ---- 绘制 ----

void Dialog::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (!host_) return;
    const lg::Rect area = Area();
    Layout(area.w);
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    const lg::Rect pane = PaneRect();
    const float s = scale_.x;
    const lg::Point mid{pane.x + pane.w * 0.5f, pane.y + pane.h * 0.5f};
    const lg::Rect glass = CenterRect(mid.x, mid.y, pane.w * 0.5f * s, pane.h * 0.5f * s);
    const float op = std::clamp(op_, 0.0f, 1.0f);

    if (!prepare) {
        // 页面变暗（玻璃画的是没变暗的页面）。
        // 进 0.2 s、出 0.15 s，都是 ease-out。
        const float dk = open_ ? Lerp(op_from_, 1.0f, EaseOut(std::min(1.0f, t_ / kFadeIn)))
                               : Lerp(op_from_, 0.0f, EaseOut(std::min(1.0f, t_ / kFadeOut)));
        const float d = dim_ * std::clamp(dk, 0.0f, 1.0f);
        if (d > 0.001f) {
            // inline：暗层只盖住框（带框的圆角）；否则盖住整页。
            if (frame_ && frame_r_ > 0.0f) painter.FillRoundedRect(area, frame_r_, {0.0f, 0.0f, 0.0f, d});
            else painter.FillRect(area, {0.0f, 0.0f, 0.0f, d});
        }
        // 比卡片更深的投影：面板离开页面。
        DrawBoxShadow(painter, glass, kRadius * s, 28.0f * s, 70.0f * s, {0.0f, 0.0f, 0.0f, 0.16f * op});
        GlassLight light;
        if (glow_.x > 0.004f) {
            light.glow = {glow_at_.x * s, glow_at_.y * s};
            light.glow_radius = kBtnH * s * (kSelectReach + kSelectSpread * kit::Saturate(glow_spread_.x));
            light.glow_amount = std::max(0.0f, glow_.x) * kit::kGlow.amount;
        }
        pane::Paint(painter, *this, glass, kRadius * s, op, dark, Surface(theme), ResolveMaterial(), kBtnH, nullptr, 0,
                    &light);
    }

    // 内容随面板一起缩放、淡入淡出。
    painter.PushScale(mid, s, s);
    const lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    const lg::Color back = dark ? lg::Color{0.0f, 0.0f, 0.0f, 1.0f} : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
    size_t run = 0;
    auto text = [&](const std::wstring& t, float size, uint16_t weight, lg::Point at, lg::Color c, float line_h) {
        TextRun& r = runs_[run++];
        r.Set(t, size, weight);
        const lg::Point pt{at.x, at.y + (line_h - r.Size().h) * 0.5f};
        if (prepare) r.Prepare(painter, pt, c, back);
        else r.Draw(painter, pt, c, back);
        return r.Size().w;
    };
    if (icon_ != lg::Icon::None && !prepare) {
        const lg::Rect ir{pane.x + kPadX, pane.y + icon_y_, kIconSize, kIconSize};
        painter.FillRoundedRect(ir, kIconSize * 0.5f, WithAlpha(ink, 0.08f * op));
        DrawIcon(painter, icon_, {ir.x + 12.0f, ir.y + 12.0f, 24.0f, 24.0f}, WithAlpha(ink, op));
    }
    for (size_t l = 0; l < title_lines_.size(); ++l) {
        text(title_lines_[l], kTitleSize, 600, {pane.x + kPadX, pane.y + title_y_ + kTitleLine * static_cast<float>(l)},
             WithAlpha(ink, op), kTitleLine);
    }
    for (size_t l = 0; l < desc_lines_.size(); ++l) {
        text(desc_lines_[l], kDescSize, 400, {pane.x + kPadX, pane.y + desc_y_ + kDescLine * static_cast<float>(l)},
             WithAlpha(ink, 0.7f * op), kDescLine);
    }
    if (has_field_) {
        const lg::Rect fr = FieldRect();
        const float inner = fr.w - kFieldPad * 2.0f;
        const lg::Rect cr = field_layout_.Caret(caret_);
        const float line = cr.h > 0.0f ? cr.h : kFieldSize * 1.25f;
        // 插入符留在框里：超出右边向左滚，回到左边向右滚，字变短时不留空。
        const float total = std::max(field_.empty() ? 0.0f : field_layout_.ContentSize().w, cr.x);
        if (cr.x - scroll_ > inner) scroll_ = cr.x - inner;
        if (cr.x - scroll_ < 0.0f) scroll_ = cr.x;
        scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, total - inner));
        const lg::Point origin{fr.x + kFieldPad - scroll_, std::round(fr.y + (kBtnH - line) * 0.5f)};
        const bool focused = open_ && field_focus_;
        if (!prepare) painter.FillRoundedRect(fr, kBtnH * 0.5f, WithAlpha(ink, 0.08f * op));   // bg-current/8
        // 字与插入符只在内容框里（px-5），左右各让 2 给插入符。
        painter.PushClip({fr.x + kFieldPad - 2.0f, fr.y, inner + 4.0f, fr.h});
        if (!prepare && focused && caret_ != anchor_) {
            std::vector<lg::Rect> boxes;
            const size_t lo = std::min(caret_, anchor_), hi = std::max(caret_, anchor_);
            field_layout_.Selection(lo, hi - lo, boxes);
            for (const lg::Rect& bx : boxes) {
                painter.FillRect({origin.x + bx.x, origin.y + bx.y, bx.w, bx.h}, WithAlpha(kSelection, op));
            }
        }
        if (field_.empty()) {
            if (!placeholder_.empty()) {   // placeholder:opacity-50
                placeholder_run_.Set(placeholder_, kFieldSize, 400);
                const lg::Point at{fr.x + kFieldPad, std::round(fr.y + (kBtnH - placeholder_run_.Size().h) * 0.5f)};
                if (prepare) placeholder_run_.Prepare(painter, at, WithAlpha(ink, 0.5f * op), back);
                else placeholder_run_.Draw(painter, at, WithAlpha(ink, 0.5f * op), back);
            }
        } else if (prepare) {
            field_layout_.Prepare(painter, origin, WithAlpha(ink, op), back);
        } else {
            field_layout_.Draw(painter, origin, WithAlpha(ink, op), back);
        }
        // 插入符：有选区时不画（同浏览器），1px，随字色。
        if (!prepare && focused && HasFocus() && caret_on_ && caret_ == anchor_) {
            painter.FillRect({std::round(origin.x + cr.x), origin.y + cr.y, 1.0f, line}, WithAlpha(ink, op));
        }
        painter.PopClip();
        // focus-visible:outline-2 outline-offset-2 #3291FF（文字框获得焦点时总算 focus-visible）
        if (!prepare && focused) DrawFocusRing(painter, fr, kBtnH * 0.5f, 2.0f, false);
    }
    if (has_check_) {
        const lg::Rect row = CheckRect();
        const lg::Rect box{row.x, row.y + (kCheckLine - kCheckBox) * 0.5f + kCheckDown * 0.5f, kCheckBox, kCheckBox};
        const float k = EaseOut(check_t_);
        const lg::Color blue = dark ? Hex(0x0091FF) : Hex(0x0088FF);
        if (!prepare) {
            // 空着：current/8 底 + current/30 细边；勾上：蓝底渐入。
            painter.FillRoundedRect(box, kCheckRadius, WithAlpha(ink, 0.08f * (1.0f - k) * op));
            if (k < 1.0f) painter.StrokeRoundedRect(box, kCheckRadius, WithAlpha(ink, 0.3f * (1.0f - k) * op), 1.0f);
            if (k > 0.0f) painter.FillRoundedRect(box, kCheckRadius, WithAlpha(blue, k * op));
            // 白勾按 check_t_ 从左下画到右上。
            if (check_t_ > 0.0f) {
                const lg::Point a{box.x + 4.5f, box.y + 9.5f}, m{box.x + 7.5f, box.y + 12.5f}, e{box.x + 13.5f, box.y + 5.5f};
                const float l1 = std::hypot(m.x - a.x, m.y - a.y), l2 = std::hypot(e.x - m.x, e.y - m.y);
                const float len = (l1 + l2) * EaseOut(check_t_);
                lg::Point pts[3] = {a, m, e};
                int cnt = 3;
                if (len <= l1) {
                    const float t = len / l1;
                    pts[1] = {a.x + (m.x - a.x) * t, a.y + (m.y - a.y) * t};
                    cnt = 2;
                } else {
                    const float t = (len - l1) / l2;
                    pts[2] = {m.x + (e.x - m.x) * t, m.y + (e.y - m.y) * t};
                }
                painter.StrokeOpenPolyline(pts, cnt, {1.0f, 1.0f, 1.0f, op}, 2.0f);
            }
            if (open_ && check_focus_ && FocusVisible()) DrawFocusRing(painter, box, kCheckRadius, 2.0f, false);
        }
        const lg::Point at{box.Right() + kCheckGap, row.y + (kCheckLine - check_run_.Size().h) * 0.5f};
        if (prepare) check_run_.Prepare(painter, at, WithAlpha(ink, 0.85f * op), back);
        else check_run_.Draw(painter, at, WithAlpha(ink, 0.85f * op), back);
    }
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        const Button& b = buttons_[static_cast<size_t>(i)];
        lg::Rect r = b.r;
        r.x += pane.x;
        r.y += pane.y;
        const float k = Lerp(1.0f, 0.97f, EaseStrong(b.press));
        painter.PushScale({r.x + r.w * 0.5f, r.y + r.h * 0.5f}, k, k);
        lg::Color bg, tc;
        switch (b.look) {
        case DialogAction::Solid: {
            bg = dark ? Hex(0x0091FF) : Hex(0x0088FF);
            // hover:brightness-95（暗：110）
            const float br = 1.0f + (dark ? 0.10f : -0.05f) * b.hover;
            bg = {std::min(1.0f, bg.r * br), std::min(1.0f, bg.g * br), std::min(1.0f, bg.b * br), 1.0f};
            tc = {1.0f, 1.0f, 1.0f, 1.0f};
            break;
        }
        case DialogAction::Destructive:
            bg = WithAlpha(dark ? lg::Color{1, 1, 1, 1} : neutral::k900, 0.10f + 0.05f * b.hover);
            tc = dark ? Hex(0xFF4245) : Hex(0xFF383C);
            break;
        default:
            bg = WithAlpha(ink, 0.10f + 0.05f * b.hover);
            tc = ink;
            break;
        }
        if (!prepare) painter.FillRoundedRect(r, kBtnH * 0.5f, WithAlpha(bg, op));
        TextRun& tr = runs_[run++];
        tr.Set(b.label, type::kBody, type::kSemibold);
        const lg::Point at{std::round(r.x + (r.w - tr.Size().w) * 0.5f), r.y + (r.h - tr.Size().h) * 0.5f};
        if (prepare) tr.Prepare(painter, at, WithAlpha(tc, op), back);
        else tr.Draw(painter, at, WithAlpha(tc, op), back);
        painter.PopTransform();
        if (!prepare && open_ && i == focus_ && FocusVisible()) DrawFocusRing(painter, r, kBtnH * 0.5f, 2.0f, true);
    }
    painter.PopTransform();
}

void Dialog::PrepareTop(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }

void Dialog::DrawTop(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

}  // namespace lg
