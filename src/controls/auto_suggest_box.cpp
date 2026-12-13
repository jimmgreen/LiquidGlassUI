// auto_suggest_box.cpp —— 自动补全：Input 的玻璃框 + 从下唇涌出的磨砂候选面板（见 AutoSuggestBox.h）。
#include <windows.h>
#include "lg/Type.h"
#include "lg/AutoSuggestBox.h"
#include "lg/Core.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace lg {

namespace {
constexpr float kGap = 6.0f;          // 面板离框
constexpr float kPad = 6.0f;          // 面板内边距
constexpr float kRowH = 36.0f;
constexpr float kRowR = 12.0f;
constexpr float kPanelR = 18.0f;
constexpr kit::SpringParam kLeadOpen{17.0f, 0.74f};
constexpr kit::SpringParam kFollowOpen{13.0f, 0.95f};
constexpr kit::SpringParam kLeadClose{20.0f, 1.0f};
constexpr kit::SpringParam kFollowClose{26.0f, 1.0f};
constexpr kit::SpringParam kHeight{16.0f, 0.8f};
constexpr kit::SpringParam kGlide{20.0f, 0.74f};
constexpr kit::SpringParam kFade{18.0f, 1.0f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
bool In(const lg::Rect& r, lg::Point p) noexcept { return p.x >= r.x && p.y >= r.y && p.x <= r.Right() && p.y <= r.Bottom(); }
std::wstring Lower(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out) c = static_cast<wchar_t>(std::towlower(c));
    return out;
}
// 匹配等级：开头 3 > 词开头 2 > 包含 1；0 = 不匹配。
int Rank(const std::wstring& text, const std::wstring& q, size_t& at) {
    if (q.empty()) {
        at = 0;
        return 1;
    }
    const std::wstring t = Lower(text);
    size_t pos = t.find(q);
    if (pos == std::wstring::npos) return 0;
    at = pos;
    if (pos == 0) return 3;
    for (size_t p = pos; p != std::wstring::npos; p = t.find(q, p + 1)) {
        const wchar_t prev = t[p - 1];
        if (std::iswspace(prev) || prev == L'-' || prev == L'_' || prev == L'.' || prev == L'/' || prev == L'(') {
            at = p;
            return 2;
        }
    }
    return 1;
}
}  // namespace

AutoSuggestBox::AutoSuggestBox() { Init(); }
AutoSuggestBox::AutoSuggestBox(std::wstring_view placeholder, InputSize size) : Input(placeholder, size) { Init(); }
AutoSuggestBox::~AutoSuggestBox() { Detach(); }

void AutoSuggestBox::Init() {
    OnTextChanged([this](std::wstring_view) {
        if (!suppress_) Update(false);
    });
}

// ---- 设置 ----
AutoSuggestBox& AutoSuggestBox::Items(const std::vector<std::wstring>& items) {
    items_.clear();
    for (const auto& s : items) items_.push_back(Suggestion{s, {}, lg::Icon::None});
    if (open_) Update(false);
    return *this;
}
AutoSuggestBox& AutoSuggestBox::Suggestions(std::vector<Suggestion> items) {
    items_ = std::move(items);
    if (open_) Update(false);
    return *this;
}
AutoSuggestBox& AutoSuggestBox::Source(std::function<std::vector<Suggestion>(std::wstring_view)> fn) {
    source_ = std::move(fn);
    return *this;
}
AutoSuggestBox& AutoSuggestBox::MaxResults(int n) {
    max_results_ = std::max(1, n);
    return *this;
}
AutoSuggestBox& AutoSuggestBox::MinChars(int n) {
    min_chars_ = std::max(0, n);
    return *this;
}
AutoSuggestBox& AutoSuggestBox::EmptyText(std::wstring_view text) {
    empty_text_ = std::wstring(text);
    return *this;
}

void AutoSuggestBox::Refresh() {
    if (HasFocus()) Update(false);
}

// ---- 筛选 ----
void AutoSuggestBox::Update(bool force_open) {
    const std::wstring q = Lower(Text());
    results_.clear();
    const bool enough = static_cast<int>(Text().size()) >= min_chars_;
    if (enough) {
        if (source_) {
            for (auto& s : source_(Text())) {
                Hit h;
                const int rank = Rank(s.text, q, h.at);
                h.rank = std::max(1, rank);
                h.len = rank > 0 ? q.size() : 0;   // 来源自己筛的：没有字面匹配就不加粗
                h.s = std::move(s);
                results_.push_back(std::move(h));
            }
        } else {
            for (const auto& s : items_) {
                Hit h;
                h.rank = Rank(s.text, q, h.at);
                if (h.rank == 0) continue;
                h.len = q.size();
                h.s = s;
                results_.push_back(std::move(h));
            }
            std::stable_sort(results_.begin(), results_.end(), [](const Hit& a, const Hit& b) { return a.rank > b.rank; });
        }
        if (static_cast<int>(results_.size()) > max_results_) results_.resize(static_cast<size_t>(max_results_));
    }
    highlight_ = -1;
    pressed_ = -1;
    const bool show = enough && HasFocus() && (!results_.empty() || (!empty_text_.empty() && !Text().empty()));
    if (show || (force_open && enough && (!results_.empty() || !empty_text_.empty()))) Open();
    else Close();
    Repaint();
}

float AutoSuggestBox::FieldHeight() const noexcept {
    switch (SizeClass()) {
    case InputSize::Small: return 32.0f;
    case InputSize::Large: return 48.0f;
    default: return 40.0f;
    }
}

float AutoSuggestBox::ContentHeight() const noexcept {
    const int n = std::max(1, static_cast<int>(results_.size()));
    return kPad * 2.0f + kRowH * static_cast<float>(n);
}

// ---- 打开 / 收起 ----
void AutoSuggestBox::Attach() {
    if (attached_) return;
    host_ = FindGlassHost(*this);
    if (!host_) return;
    host_->AttachTop(*this);
    attached_ = true;
}

void AutoSuggestBox::Detach() {
    if (!attached_) return;
    attached_ = false;
    if (host_) host_->DetachTop(*this);
}

void AutoSuggestBox::Repaint() {
    if (attached_ && host_) host_->RepaintTop();
    Invalidate();
    Animate();
}

void AutoSuggestBox::Open() {
    const bool was = attached_;
    Attach();
    if (!attached_) return;
    if (!was) {
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        ph_.Snap(ContentHeight());
        ha_.Snap(0.0f);
        hy_.Snap(0.0f);
    }
    open_ = true;
    if (MotionScale() <= 0.0f) {
        lead_.Snap(1.0f);
        follow_.Snap(1.0f);
    }
    Repaint();
}

void AutoSuggestBox::Close() {
    blur_pending_ = false;
    if (!open_) return;
    open_ = false;
    highlight_ = pressed_ = -1;
    if (MotionScale() <= 0.0f) {
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        Detach();
    }
    Repaint();
}

void AutoSuggestBox::Pick(int index) {
    if (index < 0 || index >= static_cast<int>(results_.size())) return;
    const Suggestion s = results_[static_cast<size_t>(index)].s;
    // 补进框里：可撤销、照常通知 OnTextChanged，但不再筛一次。
    PushUndo();
    suppress_ = true;
    Text(s.text);
    Select(s.text.size(), s.text.size());
    NotifyChanged();
    suppress_ = false;
    Close();
    if (pick_) pick_(s);
}

// ---- 键盘 / 焦点 ----
bool AutoSuggestBox::OnKey(uint32_t vk) {
    if (Composing()) return Input::OnKey(vk);
    const int n = static_cast<int>(results_.size());
    if (open_) {
        if ((vk == VK_DOWN || vk == VK_UP) && n > 0) {
            if (vk == VK_DOWN) highlight_ = highlight_ >= n - 1 ? 0 : highlight_ + 1;
            else highlight_ = highlight_ <= 0 ? n - 1 : highlight_ - 1;
            by_key_ = true;
            Repaint();
            return true;
        }
        if (vk == VK_ESCAPE) {
            Close();
            return true;
        }
        if (vk == VK_RETURN && highlight_ >= 0) {
            Pick(highlight_);
            return true;
        }
    } else if (vk == VK_DOWN) {
        Update(true);
        if (open_) return true;
    }
    if (vk == VK_RETURN) {
        Close();
        if (query_) query_(Text());
    }
    return Input::OnKey(vk);
}

void AutoSuggestBox::OnFocusChanged(bool focused) {
    Input::OnFocusChanged(focused);
    if (focused) {
        blur_pending_ = false;
        if (min_chars_ == 0 || !Text().empty()) Update(false);
    } else if (open_) {
        blur_pending_ = true;   // 面板里的按下会紧接着把焦点要回来
        Animate();
    }
}

// ---- 指针（面板） ----
lg::Rect AutoSuggestBox::RowRect(const Frame& f, float index) const {
    return {f.panel.x + kPad, f.panel.y + kPad + kRowH * index, f.panel.w - kPad * 2.0f, kRowH};
}

int AutoSuggestBox::RowAt(lg::Point p) const {
    if (!open_ || results_.empty()) return -1;
    const Frame f = Geometry();
    if (!In(f.blob, p)) return -1;
    for (int i = 0; i < static_cast<int>(results_.size()); ++i)
        if (In(RowRect(f, static_cast<float>(i)), p)) return i;
    return -1;
}

bool AutoSuggestBox::CapturesTop(lg::Point p) const {
    if (!attached_ || !open_) return false;
    return In(Geometry().blob, p);
}

void AutoSuggestBox::TopMouseDown(lg::Point p, uint32_t) {
    blur_pending_ = false;
    if (!HasFocus()) Focus();
    pressed_ = RowAt(p);
    Repaint();
}

void AutoSuggestBox::TopMouseMove(lg::Point p, uint32_t) {
    if (!open_) return;
    const int r = RowAt(p);
    if (r >= 0 && r != highlight_) {
        highlight_ = r;
        by_key_ = false;
        Repaint();
    }
}

void AutoSuggestBox::TopMouseUp(lg::Point p, uint32_t) {
    const int was = pressed_;
    pressed_ = -1;
    if (was >= 0 && RowAt(p) == was) Pick(was);
    else Repaint();
}

void AutoSuggestBox::TopMouseLeave() {
    pressed_ = -1;
    if (!by_key_ && highlight_ >= 0) {
        highlight_ = -1;
        Repaint();
    }
}

lg::CursorShape AutoSuggestBox::TopCursor(lg::Point p) const {
    return RowAt(p) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 动画 ----
bool AutoSuggestBox::OnAnimate(float dt) {
    bool moving = Input::OnAnimate(dt);
    dt = std::min(dt, 0.05f);
    if (blur_pending_) {
        blur_pending_ = false;
        if (!HasFocus()) Close();
    }
    if (!attached_) return moving;
    const float t = open_ ? 1.0f : 0.0f;
    const float h = ContentHeight();
    const float hl = highlight_ >= 0 ? 1.0f : 0.0f;
    if (MotionScale() <= 0.0f) {
        lead_.Snap(t);
        follow_.Snap(t);
        ph_.Snap(h);
        ha_.Snap(hl);
        if (highlight_ >= 0) hy_.Snap(static_cast<float>(highlight_));
    } else {
        moving = lead_.Step(t, open_ ? kLeadOpen : kLeadClose, dt) || moving;
        moving = follow_.Step(t, open_ ? kFollowOpen : kFollowClose, dt) || moving;
        moving = ph_.Step(h, kHeight, dt) || moving;
        // 高亮刚出现：直接在那一行凝出来，不从上一次的位置滑过来。
        if (highlight_ >= 0 && ha_.x < 0.02f) hy_.Snap(static_cast<float>(highlight_));
        if (highlight_ >= 0) moving = hy_.Step(static_cast<float>(highlight_), kGlide, dt) || moving;
        moving = ha_.Step(hl, kFade, dt) || moving;
    }
    if (!open_ && lead_.x < 0.003f && follow_.x < 0.003f && std::fabs(lead_.v) < 0.05f) {
        lead_.Snap(0.0f);
        follow_.Snap(0.0f);
        if (host_) host_->RepaintTop();
        Detach();
        return moving;
    }
    if (host_) host_->RepaintTop();
    return moving;
}

// ---- 几何 ----
AutoSuggestBox::Frame AutoSuggestBox::Geometry() const {
    Frame f;
    const lg::Rect a = AbsoluteBounds();
    const float fh = FieldHeight();
    f.field = {a.x, a.y + (a.h - fh) * 0.5f, a.w, fh};
    const float h = std::max(ph_.x, kRowH * 0.5f);
    f.panel = {f.field.x, f.field.Bottom() + kGap, f.field.w, h};
    // 从下唇涌出：起点贴着框的下沿（不盖住框里的字），远边领先带回弹、近边跟着。
    const float lip = f.field.Bottom() - 2.0f;
    const float lead = lead_.x, follow = follow_.x;
    const float top = kit::Lerp(lip, f.panel.y, std::clamp(follow, 0.0f, 1.05f));
    float bottom = kit::Lerp(lip + 2.0f, f.panel.Bottom(), lead);
    bottom = std::max(bottom, top + 1.0f);
    const float inset = kit::Lerp(f.field.h * 0.5f, 0.0f, kit::Saturate(lead));
    f.blob = {f.panel.x + inset, top, std::max(f.panel.w - inset * 2.0f, 2.0f), bottom - top};
    f.blob_r = std::min({kPanelR, f.blob.h * 0.5f, f.blob.w * 0.5f});
    f.out = kit::Smooth(0.0f, 40.0f, bottom - lip);
    f.content = kit::Smooth(0.45f, 1.0f, std::min(lead, follow));
    return f;
}

// ---- 绘制 ----
void AutoSuggestBox::PaintPanel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare) {
    const float ca = f.content;
    if (ca <= 0.003f) return;
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.95f} : neutral::k900;
    const lg::Color soft = dark ? lg::Color{1, 1, 1, 0.62f} : neutral::k500;
    const lg::Color faint = dark ? lg::Color{1, 1, 1, 0.42f} : lg::Color{0.10f, 0.12f, 0.18f, 0.45f};
    if (prepare) {
        painter.PrepareRoundedClip(f.blob, f.blob_r);
        return;
    }
    painter.PushRoundedClip(f.blob, f.blob_r);
    // 内容随面板下落：最后 8 DIP 跟着落定
    const float dy = -8.0f * (1.0f - ca);
    // 高亮药丸：沿行流动，走得快时沿运动方向拉长、两端收细
    if (ha_.x > 0.01f && !results_.empty()) {
        const float stretch = std::min(std::fabs(hy_.v) * 0.045f, 0.45f);
        lg::Rect r = RowRect(f, hy_.x);
        r.y += dy;
        const float cy = r.y + r.h * 0.5f, cx = r.x + r.w * 0.5f;
        const float hh = r.h * 0.5f * (1.0f + stretch), hw = r.w * 0.5f * (1.0f - 0.04f * stretch);
        r = {cx - hw, cy - hh, hw * 2.0f, hh * 2.0f};
        const float a = ca * kit::Saturate(ha_.x) * (pressed_ >= 0 ? 1.4f : 1.0f);
        const lg::Color fill = dark ? lg::Color{1, 1, 1, 0.11f} : lg::Color{0.10f, 0.14f, 0.24f, 0.075f};
        painter.FillRoundedRect(r, kRowR, Fade(fill, a));
        painter.DrawInnerLight(r, kRowR, Fade(dark ? lg::Color{1, 1, 1, 0.14f} : lg::Color{1, 1, 1, 0.95f}, a),
                               Fade(dark ? lg::Color{0, 0, 0, 0.35f} : lg::Color{0.10f, 0.14f, 0.24f, 0.07f}, a));
        if (by_key_ && highlight_ >= 0)
            painter.StrokeRoundedRect(r, kRowR, Fade(page.ring, a * 0.55f), 1.2f);
    }
    if (results_.empty()) {
        lg::Rect r = RowRect(f, 0.0f);
        r.y += dy;
        painter.DrawText(empty_text_, r.Inset(12.0f, 0.0f), lg::TextRole::Body, Fade(faint, ca));
    }
    for (int i = 0; i < static_cast<int>(results_.size()); ++i) {
        const Hit& h = results_[static_cast<size_t>(i)];
        lg::Rect r = RowRect(f, static_cast<float>(i));
        r.y += dy;
        if (r.y > f.blob.Bottom() || r.Bottom() < f.blob.y) continue;
        float x = r.x + 12.0f;
        if (h.s.icon != lg::Icon::None) {
            DrawIcon(painter, h.s.icon, {x, r.y + (r.h - 16.0f) * 0.5f, 16.0f, 16.0f}, Fade(soft, ca));
            x += 26.0f;
        }
        float right = r.Right() - 12.0f;
        if (!h.s.detail.empty()) {
            const float dw = std::min(painter.AdvanceText(h.s.detail, lg::TextRole::Caption), r.w * 0.4f);
            painter.DrawText(h.s.detail, {right - dw, r.y, dw, r.h}, lg::TextRole::Caption, Fade(faint, ca),
                             lg::Align::Trailing, dw);
            right -= dw + 12.0f;
        }
        // 文字：匹配段用 BodyStrong + 正文色，其余 Body + 淡色
        const std::wstring& t = h.s.text;
        const size_t at = std::min(h.at, t.size()), len = std::min(h.len, t.size() - at);
        const std::wstring_view parts[3] = {std::wstring_view(t).substr(0, at), std::wstring_view(t).substr(at, len),
                                            std::wstring_view(t).substr(at + len)};
        painter.PushClip({x, r.y, std::max(0.0f, right - x), r.h});
        for (int k = 0; k < 3; ++k) {
            if (parts[k].empty()) continue;
            const bool strong = k == 1;
            const lg::TextRole role = strong ? lg::TextRole::BodyStrong : lg::TextRole::Body;
            const float w = painter.AdvanceText(parts[k], role);
            painter.DrawText(parts[k], {x, r.y, w + 2.0f, r.h}, role, Fade(strong || len == 0 ? ink : soft, ca));
            x += w;
        }
        painter.PopClip();
    }
    painter.PopRoundedClip();
}

void AutoSuggestBox::PrepareTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!attached_) return;
    PaintPanel(painter, theme, Geometry(), true);
}

void AutoSuggestBox::DrawTop(lg::Painter& painter, const lg::Theme& theme) {
    if (!attached_) return;
    const Frame f = Geometry();
    if (f.out <= 0.0f || (lead_.x <= 0.004f && !open_)) return;
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    if (dark) {
        DrawBoxShadow(painter, f.blob, f.blob_r, 18.0f, 46.0f, {0, 0, 0, 0.32f * f.out});
    } else {
        DrawBoxShadow(painter, f.blob, f.blob_r, 14.0f, 38.0f, {0, 0, 0, 0.09f * f.out});
        DrawBoxShadow(painter, f.blob, f.blob_r, 2.0f, 8.0f, {0, 0, 0, 0.04f * f.out});
    }
    pane::Paint(painter, *this, f.blob, f.blob_r, 1.0f, dark, page.stage, HostMaterial(*this), 40.0f);
    PaintPanel(painter, theme, f, false);
}

}  // namespace lg
