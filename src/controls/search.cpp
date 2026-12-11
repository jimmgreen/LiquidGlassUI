// search.cpp —— 玻璃搜索框。排序、补全、键盘照抄 glass-search.tsx；液滴的芽出照抄 glass-layer.tsx 的 BUD 与
// engine.ts 的 SPRINGS.budBody / budOut / budIn；高度弹簧照抄 SEARCH.opening / closing。数值不要随手调。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "lg/Type.h"
#include "lg/Search.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <set>

namespace lg {

namespace {
constexpr float kHeight = 48.0f;
constexpr int kDroplets = 4;
constexpr float kGap = 8.0f, kBodyMin = 120.0f;
constexpr float kMelt = 0.091f;
constexpr float kRowOut = 0.5f, kRowBack = 0.248f, kRowOutQuick = 0.25f, kRowBackQuick = 0.2f;
constexpr float kIconFrom = 0.7f, kIconTo = 0.99f, kIconScale = 0.4f, kIconBlur = 7.0f;
constexpr float kFlowSpeed = 44.0f, kFlowGap = 40.0f, kFlowFade = 14.0f;
struct Mass {
    float m, k, c;
};
constexpr Mass kOpening{7.0f, 586.0f, 132.0f}, kClosing{4.0f, 307.0f, 132.0f};
constexpr Mass kOpeningQuick{1.0f, 545.0f, 47.0f}, kClosingQuick{1.0f, 841.0f, 58.0f};
// BUD（engine.ts）
constexpr float kBudWait = 0.117f, kBudLead = 0.05f, kBudStagger = 0.02f, kBudFrom = 0.5f;
constexpr float kBudSeed = 0.35f, kBudGrown = 0.55f, kBudGrownStep = 0.05f, kBudOvershoot = 0.06f, kBudSoftness = 0.26f;
constexpr kit::SpringParam kBudBody{9.0f, 0.6f}, kBudOut{10.8f, 0.75f}, kBudIn{31.46f, 1.0f};
// 输入框玻璃（与 Input 相同）
constexpr float kTint = 0.74f, kOutline = 0.13f;
constexpr float kShadow = 1.74f, kShadowSoftness = 4.17f, kShadowOffset = 1.82f;
constexpr float kFrostMip = 2.6f;

float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }

float Bezier(float x1, float y1, float x2, float y2, float x) noexcept {
    x = std::clamp(x, 0.0f, 1.0f);
    auto bx = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * x1 + 3.0f * (1 - t) * t * t * x2 + t * t * t; };
    auto by = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * y1 + 3.0f * (1 - t) * t * t * y2 + t * t * t; };
    float lo = 0.0f, hi = 1.0f, t = x;
    for (int i = 0; i < 24; ++i) {
        t = (lo + hi) * 0.5f;
        if (bx(t) < x) lo = t;
        else hi = t;
    }
    return by(t);
}
float EaseSoft(float x) noexcept { return Bezier(0.2f, 0.8f, 0.2f, 1.0f, x); }

// 有质量的弹簧（mass / stiffness / damping），含过阻尼（关上 ζ ≈ 1.88），解析解。
bool StepMass(kit::Spring& s, float target, Mass p, float dt) {
    const float m = std::max(0.05f, p.m), k = std::max(1.0f, p.k);
    const float omega = std::sqrt(k / m), zeta = std::max(0.05f, p.c) / (2.0f * std::sqrt(k * m));
    if (zeta <= 1.0005f) return s.Step(target, {omega, std::min(zeta, 0.9999f)}, dt);
    const float d = s.x - target, v = s.v;
    const float q = std::sqrt(zeta * zeta - 1.0f);
    const float r1 = -omega * (zeta - q), r2 = -omega * (zeta + q);
    const float c1 = (v - r2 * d) / (r1 - r2), c2 = d - c1;
    const float e1 = std::exp(r1 * dt), e2 = std::exp(r2 * dt);
    s.x = target + c1 * e1 + c2 * e2;
    s.v = c1 * r1 * e1 + c2 * r2 * e2;
    const float scale = std::max(1.0f, std::fabs(target));
    if (std::fabs(s.x - target) < 5e-4f * scale && std::fabs(s.v) < 0.005f * scale) {
        s.x = target;
        s.v = 0.0f;
        return false;
    }
    return true;
}

// 不分大小写与重音（ç = c，İ = i）：分解后去掉组合附加符，再小写。
std::wstring Fold(std::wstring_view text) {
    if (text.empty()) return {};
    std::wstring src(text);
    int n = FoldStringW(MAP_COMPOSITE, src.c_str(), static_cast<int>(src.size()), nullptr, 0);
    std::wstring dec;
    if (n > 0) {
        dec.resize(static_cast<size_t>(n));
        FoldStringW(MAP_COMPOSITE, src.c_str(), static_cast<int>(src.size()), dec.data(), n);
    } else {
        dec = src;
    }
    std::wstring out;
    out.reserve(dec.size());
    for (wchar_t c : dec) {
        if (c >= 0x0300 && c <= 0x036F) continue;
        if (c == 0x0131) c = L'i';   // ı
        out.push_back(static_cast<wchar_t>(std::towlower(c)));
    }
    return out;
}

std::wstring Trim(std::wstring_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::iswspace(s[a])) ++a;
    while (b > a && std::iswspace(s[b - 1])) --b;
    return std::wstring(s.substr(a, b - a));
}

bool StartsWith(const std::wstring& s, const std::wstring& p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }

// 结果回答输入的程度：0 = 不回答。标签开头最重，然后词开头、任何地方、关键词。
int Rank(const SearchItem& item, const std::wstring& typed) {
    if (typed.empty()) return 1;
    const std::wstring text = Fold(item.label);
    if (StartsWith(text, typed)) return 5;
    size_t i = 0;
    while (i < text.size()) {
        size_t j = i;
        while (j < text.size() && !(std::iswspace(text[j]) || text[j] == L'-' || text[j] == L'_' || text[j] == L'.' || text[j] == L'/')) ++j;
        if (j > i && text.compare(i, std::min(typed.size(), j - i), typed) == 0 && j - i >= typed.size()) return 4;
        i = j + 1;
    }
    if (text.find(typed) != std::wstring::npos) return 3;
    for (const std::wstring& k : item.keywords) {
        if (Fold(k).find(typed) != std::wstring::npos) return 2;
    }
    return 0;
}

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

Search::Search() {
    Chrome(false);
    TextBox::OnTextChanged([this](std::wstring_view) { Typed(); });
    Restyle();
}

Search::Search(std::wstring_view placeholder) : Search() { Placeholder(placeholder); }

Search::~Search() {
    *alive_ = false;
    Detach();
}

void Search::Restyle() {
    lg::TextTypography t;
    t.family = std::wstring(OverlayFontFamily());
    t.size = type::kSubtitle;
    t.weight = 500;   // font-medium
    Typography(t);
    probe_.Set(L"Mg", type::kSubtitle, type::kMedium);
    placeholder_run_.Set(placeholder_text_, type::kSubtitle, type::kRegular);
    empty_run_.Set(empty_text_, type::kBody, type::kRegular);
    chosen_run_.Set(chosen_index_ >= 0 ? layers_[static_cast<size_t>(chosen_index_)].label : std::wstring{}, type::kCaption, type::kMedium);
    const float top = std::max(0.0f, (kHeight - probe_.Size().h) * 0.5f);
    if (std::fabs(top - laid_pad_top_) > 0.01f) {
        laid_pad_top_ = top;
        ContentPadding(top);
    }
    SelectionFill({0.196f, 0.569f, 1.0f, 0.3f});
    Invalidate();
}

Search& Search::Layers(std::vector<SearchLayer> layers) {
    layers_ = std::move(layers);
    chosen_index_ = -1;
    for (size_t i = 0; i < layers_.size(); ++i) {
        if (!chosen_.empty() && layers_[i].value == chosen_) chosen_index_ = static_cast<int>(i);
    }
    Restyle();
    Refresh();
    return *this;
}

Search& Search::Layer(SearchLayer layer) {
    layers_.push_back(std::move(layer));
    Refresh();
    return *this;
}

Search& Search::Placeholder(std::wstring_view text) {
    placeholder_text_ = std::wstring(text);
    TextBox::Placeholder(text);
    placeholder_run_.Set(placeholder_text_, type::kSubtitle, type::kRegular);
    flow_t_ = 0.0f;
    Repaint();
    return *this;
}

Search& Search::Width(float w) {
    width_ = std::max(96.0f, w);
    RelayoutParent();
    return *this;
}

Search& Search::Empty(std::wstring_view text) {
    empty_text_ = std::wstring(text);
    empty_run_.Set(empty_text_, type::kBody, type::kRegular);
    return *this;
}

Search& Search::ChooseLayer(std::wstring_view value) {
    int found = -1;
    for (size_t i = 0; i < layers_.size(); ++i) {
        if (layers_[i].value == value) found = static_cast<int>(i);
    }
    chosen_ = std::wstring(value);
    chosen_index_ = found;
    Restyle();
    Ask();
    Refresh();
    return *this;
}

// ---- 结果 ----

void Search::Typed() {
    highlight_ = 0;
    if (query_changed_) query_changed_(Text());
    Ask();
    Refresh();
    Animate();
    Repaint();
}

void Search::Ask() {
    ++ask_id_;
    waiting_ = 0;
    if (!Active()) {
        remote_.clear();
        return;
    }
    const int id = ask_id_;
    const std::wstring query = Text();
    std::vector<size_t> asked;
    for (size_t i = 0; i < layers_.size(); ++i) {
        if (layers_[i].search && (chosen_index_ < 0 || static_cast<int>(i) == chosen_index_)) asked.push_back(i);
    }
    waiting_ = static_cast<int>(asked.size());
    std::weak_ptr<bool> alive = alive_;
    for (size_t i : asked) {
        const std::wstring value = layers_[i].value;
        layers_[i].search(query, [this, alive, id, value](std::vector<SearchItem> items) {
            const auto a = alive.lock();
            if (!a || !*a || id != ask_id_) return;
            remote_[value] = std::move(items);   // 上一次回答一直留到下一次回答来
            waiting_ = std::max(0, waiting_ - 1);
            Refresh();
            Animate();
            Repaint();
        });
    }
}

void Search::Refresh() {
    rows_.clear();
    chips_.clear();
    if (Active()) {
        const std::wstring typed = Fold(Trim(Text()));
        std::set<std::wstring> seen;
        std::vector<Row> found;
        for (size_t li = 0; li < layers_.size(); ++li) {
            if (chosen_index_ >= 0 && static_cast<int>(li) != chosen_index_) continue;
            const SearchLayer& l = layers_[li];
            auto take = [&](const SearchItem& item, int score) {
                const std::wstring key = l.value + L":" + item.value;
                if (score <= 0 || seen.count(key)) return;
                seen.insert(key);
                found.push_back({static_cast<int>(li), item, score});
            };
            for (const SearchItem& item : l.items) take(item, Rank(item, typed));
            auto it = remote_.find(l.value);
            if (it != remote_.end()) {
                for (const SearchItem& item : it->second) take(item, std::max(1, Rank(item, typed)));
            }
        }
        std::stable_sort(found.begin(), found.end(), [](const Row& a, const Row& b) { return a.score > b.score; });
        std::vector<bool> answered(layers_.size(), false);
        for (const Row& r : found) answered[static_cast<size_t>(r.layer)] = true;
        if (static_cast<int>(found.size()) > limit_) found.resize(static_cast<size_t>(limit_));
        rows_ = std::move(found);
        if (chosen_index_ < 0) {
            for (size_t i = 0; i < layers_.size(); ++i) {
                if (answered[i]) chips_.push_back(static_cast<int>(i));
            }
        }
    }
    if (highlight_ >= static_cast<int>(rows_.size())) highlight_ = 0;
    Prime();
}

std::wstring Search::Completion() const {
    if (rows_.empty()) return {};
    const std::wstring& q = Text();
    const std::wstring& label = rows_.front().item.label;
    if (q.empty() || q.size() >= 32 || label.size() <= q.size()) return {};
    if (Fold(label.substr(0, q.size())) != Fold(q)) return {};
    return label.substr(q.size());
}

void Search::SetQuery(std::wstring_view text) {
    Text(text);
    SetCaret(Text().size());
    NotifyChanged();
}

void Search::Pick(int layer) {
    chosen_index_ = layer;
    chosen_ = layer >= 0 ? layers_[static_cast<size_t>(layer)].value : std::wstring{};
    highlight_ = 0;
    Restyle();
    if (layer_changed_) layer_changed_(chosen_);
    Focus();
    Ask();
    Refresh();
    Animate();
    Repaint();
}

void Search::Run(int row) {
    if (row < 0 || row >= static_cast<int>(rows_.size())) return;
    const Row r = rows_[static_cast<size_t>(row)];
    if (r.item.disabled) return;
    if (action_) action_(r.item, layers_[static_cast<size_t>(r.layer)]);
    SetQuery(L"");   // 找到了：动作完成后框清空
}

// ---- 状态 ----

int Search::DropCount() const noexcept {
    const float w = absolute_.w > 1.0f ? absolute_.w : width_;
    const int fit = std::min(kDroplets, static_cast<int>(std::floor((w - kBodyMin) / (kHeight + kGap))));
    return layers_.size() > 1 && fit > 1 ? std::min(fit, static_cast<int>(layers_.size())) : 0;
}

void Search::Prime() {
    // 液滴：空框在焦点或指针下等过了才芽出；回去时框等它们回来再打开（meltMs）。
    const int n = DropCount();
    const bool waitable = (focus_ || hover_) && !Active() && n > 0;
    if (!waitable) {
        rest_ = 0.0f;
        rested_ = false;
    }
    apart_ = waitable && rested_;
    if (apart_ != was_apart_) {
        was_apart_ = apart_;
        if (!apart_) melting_ = kMelt;
        pad_from_ = Lerp(pad_from_, pad_to_, EaseSoft(pad_t_));
        pad_to_ = apart_ ? static_cast<float>(n) * (kHeight + kGap) + 8.0f : 14.0f;
        pad_t_ = 0.0f;
        pad_time_ = apart_ ? (quick_ ? kRowOutQuick : kRowOut) : (quick_ ? kRowBackQuick : kRowBack);
        Animate();
    }
    const bool open = Active() && (!rows_.empty() || waiting_ == 0);
    if (open != open_) {
        open_ = open;
        if (!open) leaving_ = true;
        Animate();
    }
    if (open_) {
        shown_rows_ = rows_;
        shown_chips_ = chips_;
        shown_root_ = chosen_index_ < 0;
    }
    if (open_ || leaving_ || tall_.x > kHeight + 0.5f) Attach();
}

void Search::Attach() {
    if (attached_) return;
    host_ = FindGlassHost(*this);
    if (!host_) return;
    host_->AttachTop(*this);
    attached_ = true;
    Invalidate();
}

void Search::Detach() {
    if (!attached_) return;
    attached_ = false;
    if (host_) host_->DetachTop(*this);
    Invalidate();
}

void Search::Repaint() {
    if (attached_ && host_) host_->RepaintTop();
    else Invalidate();
}

float Search::BodyHeight() const noexcept {
    if (!open_ && !leaving_) return 0.0f;
    float h = 1.0f;   // mx-4 h-px 分隔线
    if (shown_chips_.size() > 1) h += 10.0f + 28.0f;
    if (!shown_rows_.empty()) {
        float list = 12.0f;
        for (const Row& r : shown_rows_) list += r.item.description.empty() ? 44.0f : 48.0f;
        h += std::min(list, 320.0f);   // max-h-[min(20rem,60vh)]
    } else if (open_ && waiting_ == 0) {
        h += 68.0f;   // px-4 py-6 text-sm
    }
    return h;
}

float Search::Room() const noexcept { return Lerp(pad_from_, pad_to_, EaseSoft(pad_t_)); }

Search::Frame Search::Geometry() const {
    Frame f;
    f.w = absolute_.w;
    f.h = std::max(kHeight * 0.85f, tall_.x);
    f.n = DropCount();
    f.body_w = f.w;
    if (f.n > 0) {
        const float t = std::clamp(drop_.x, 0.0f, 1.2f);
        const float pull = static_cast<float>(f.n) * (kHeight + kGap);   // 本体停在第一颗液滴之前一个间隔处
        f.body_w = std::max(kHeight, f.w - pull * t);
        const float x0 = f.w - kHeight * 0.5f - static_cast<float>(f.n - 1) * (kHeight + kGap);
        for (int i = 0; i < f.n; ++i) {
            const float xi = f.w - kHeight * 0.5f - static_cast<float>(f.n - 1 - i) * (kHeight + kGap);
            const float d = std::min(buds_[i].x, 1.0f + kBudOvershoot);
            f.dsize[i] = Lerp(kBudSeed, 1.0f, kit::Smooth(0.0f, std::min(1.0f, kBudGrown + static_cast<float>(i) * kBudGrownStep), d));
            f.dx[i] = Lerp(Lerp(x0, xi, kBudFrom), xi, d);
            f.dr[i] = kHeight * 0.5f * f.dsize[i];
            f.dout[i] = kit::Saturate(d);
            f.dk[i] = d <= 0.001f ? -1.0f
                                  : kHeight * kBudSoftness * kit::Smooth(0.0f, 0.15f, d) * (1.0f - kit::Smooth(0.8f, 1.0f, d)) *
                                        (1.0f - 0.6f * closing_);
        }
    }
    return f;
}

// ---- 布局 ----

lg::Size Search::Measure(lg::Size available, const lg::Theme& theme) {
    (void)theme;
    float w = width_;
    if (available.w > 1.0f && available.w < 1.0e4f) w = std::min(w, available.w);
    return {w, kHeight};
}

float Search::PadLeft() const {
    float l = 16.0f + 18.0f + 10.0f;   // pl-4、放大镜 18、gap-2.5
    if (chosen_index_ >= 0) l += 8.0f + 14.0f + 6.0f + chosen_run_.Size().w + 10.0f + 10.0f;
    return l;
}

float Search::PadRight() const {
    float r = Room();
    if (open_ && !rows_.empty() && melting_ <= 0.0f) r += 24.0f + 10.0f;   // 最佳结果的图标
    return r;
}

// ---- 动画 ----

bool Search::OnAnimate(float dt) {
    const bool base = TextBox::OnAnimate(dt);
    dt = std::min(dt, 0.05f);
    const bool still = MotionScale() <= 0.0f;
    bool moving = false;
    const int n = DropCount();
    const bool waitable = (focus_ || hover_) && !Active() && n > 0;
    if (waitable && !rested_) {
        rest_ += dt;
        if (rest_ >= layers_after_) rested_ = true;
        moving = true;
    }
    Prime();
    if (still) {
        drop_.Snap(apart_ ? 1.0f : 0.0f);
        for (int i = 0; i < kDroplets; ++i) buds_[i].Snap(apart_ && i < n ? 1.0f : 0.0f);
        closing_ = apart_ ? 0.0f : 1.0f;
        melting_ = 0.0f;
        pad_t_ = 1.0f;
        light_.Snap(holding_ ? 1.0f : 0.0f);
    } else {
        moving = drop_.Step(apart_ ? 1.0f : 0.0f, apart_ ? kBudBody : kBudIn, dt) || moving;
        bud_clock_ = apart_ ? bud_clock_ + dt : 0.0f;
        for (int i = 0; i < kDroplets; ++i) {
            const bool out = apart_ && i < n &&
                             bud_clock_ >= kBudWait + (i ? kBudLead + static_cast<float>(i - 1) * kBudStagger : 0.0f);
            if (buds_[i].Step(out ? 1.0f : 0.0f, out ? kBudOut : kBudIn, dt) || (apart_ && i < n && !out)) moving = true;
        }
        closing_ = kit::Saturate(closing_ + (apart_ ? -1.0f : 1.0f) * dt * 12.0f);
        if (closing_ > 0.0f && closing_ < 1.0f) moving = true;
        if (melting_ > 0.0f) {
            melting_ = std::max(0.0f, melting_ - dt);
            moving = true;
        }
        if (pad_t_ < 1.0f) {
            pad_t_ = std::min(1.0f, pad_t_ + dt / pad_time_);
            moving = true;
        }
        moving = light_.Step(holding_ ? 1.0f : 0.0f, holding_ ? kit::kLight.rise : kit::kLight.fade, dt) || moving;
        const float aim = hover_ ? 1.0f : 0.0f;
        aim_mix_ += (aim - aim_mix_) * std::min(1.0f, dt * 10.0f);
        if (std::fabs(aim_mix_ - aim) < 0.002f) aim_mix_ = aim;
        else moving = true;
    }
    // 高度：打开时长成结果（液滴回来之后），关上时盖住它们。已经开着且静止时，结果数变了直接到位。
    const float goal = kHeight + (open_ && melting_ <= 0.0f ? BodyHeight() : 0.0f);
    if (still || (open_ && std::fabs(tall_.v) <= 0.5f && tall_.x > kHeight + 0.5f)) {
        tall_.Snap(goal);
    } else {
        const Mass p = open_ ? (quick_ ? kOpeningQuick : kOpening) : (quick_ ? kClosingQuick : kClosing);
        moving = StepMass(tall_, goal, p, std::min(dt, 1.0f / 30.0f)) || moving;
    }
    if (!open_ && leaving_ && std::fabs(tall_.x - kHeight) < 0.01f && std::fabs(tall_.v) < 0.01f) {
        tall_.Snap(kHeight);
        leaving_ = false;
        shown_rows_.clear();
        shown_chips_.clear();
    }
    if (attached_ && !open_ && !leaving_ && tall_.x <= kHeight + 0.01f) Detach();
    // 放不下的占位符一直流动
    if (Text().empty() && !placeholder_text_.empty()) {
        const float room = absolute_.w - PadLeft() - PadRight();
        if (placeholder_run_.Size().w > room + 0.5f) {
            flow_t_ += dt;
            moving = true;
        } else {
            flow_t_ = 0.0f;
        }
    }
    Repaint();
    return base || moving;
}

// ---- 键盘 ----

bool Search::OnKey(uint32_t vk) {
    const std::wstring completion = Completion();
    const bool at_end = SelectionStart() == Text().size() && SelectionEnd() == Text().size();
    if (!completion.empty() && ((vk == VK_TAB && (GetKeyState(VK_SHIFT) & 0x8000) == 0) || (vk == VK_RIGHT && at_end))) {
        SetQuery(rows_.front().item.label);
        return true;
    }
    if (vk == VK_BACK && Text().empty() && chosen_index_ >= 0) {
        Pick(-1);
        return true;
    }
    if (vk == VK_ESCAPE && (!Text().empty() || chosen_index_ >= 0)) {
        if (!Text().empty()) SetQuery(L"");
        else Pick(-1);
        return true;
    }
    if (open_ && !rows_.empty()) {
        const int last = static_cast<int>(rows_.size()) - 1;
        if (vk == VK_DOWN || vk == VK_UP) {
            highlight_ = vk == VK_DOWN ? (highlight_ >= last ? 0 : highlight_ + 1) : (highlight_ <= 0 ? last : highlight_ - 1);
            Repaint();
            return true;
        }
        if (vk == VK_HOME && (GetKeyState(VK_CONTROL) & 0x8000)) {
            highlight_ = 0;
            Repaint();
            return true;
        }
        if (vk == VK_RETURN) {
            Run(highlight_);
            return true;
        }
    }
    return TextBox::OnKey(vk);
}

void Search::OnFocusChanged(bool focused) {
    TextBox::OnFocusChanged(focused);
    focus_ = focused;
    Animate();
}

// ---- 指针（框那一行） ----

int Search::DropAt(lg::Point p) const noexcept {
    if (!apart_) return -1;
    const Frame f = Geometry();
    for (int i = 0; i < f.n; ++i) {
        if (f.dout[i] < 0.5f) continue;
        if (std::hypot(p.x - f.dx[i], p.y - kHeight * 0.5f) <= f.dr[i]) return i;
    }
    return -1;
}

bool Search::InChosenChip(lg::Point p) const noexcept {
    if (chosen_index_ < 0) return false;
    const float x = 44.0f, w = 8.0f + 14.0f + 6.0f + chosen_run_.Size().w + 10.0f;
    return p.x >= x && p.x <= x + w && p.y >= 10.0f && p.y <= 38.0f;
}

void Search::OnMouseEnter() {
    TextBox::OnMouseEnter();
    hover_ = true;
    Animate();
}

void Search::OnMouseLeave() {
    TextBox::OnMouseLeave();
    hover_ = false;
    Animate();
}

void Search::OnMouseDown(lg::Point local, uint32_t buttons) {
    pointer_ = local;
    const Frame f = Geometry();
    light_at_ = {std::clamp(local.x - f.body_w * 0.5f, -f.body_w * 0.5f, f.body_w * 0.5f),
                 std::clamp(local.y - kHeight * 0.5f, -kHeight * 0.5f, kHeight * 0.5f)};
    holding_ = true;
    Animate();
    pressed_drop_ = DropAt(local);
    if (pressed_drop_ >= 0) return;
    pressed_chosen_ = InChosenChip(local);
    if (pressed_chosen_) return;
    TextBox::OnMouseDown(local, buttons);   // 按在玻璃上 = 光标进框
}

void Search::OnMouseMove(lg::Point local, uint32_t buttons) {
    pointer_ = local;
    if (hover_) Animate();
    if (pressed_drop_ >= 0 || pressed_chosen_) return;
    TextBox::OnMouseMove(local, buttons);
}

void Search::OnMouseUp(lg::Point local, uint32_t buttons) {
    holding_ = false;
    Animate();
    if (pressed_drop_ >= 0) {
        const int i = pressed_drop_;
        pressed_drop_ = -1;
        if (DropAt(local) == i && i < static_cast<int>(layers_.size())) Pick(i);
        return;
    }
    if (pressed_chosen_) {
        pressed_chosen_ = false;
        if (InChosenChip(local)) Pick(-1);
        return;
    }
    TextBox::OnMouseUp(local, buttons);
}

lg::CursorShape Search::CursorAt(lg::Point local) const {
    if (DropAt(local) >= 0 || InChosenChip(local)) return lg::CursorShape::Hand;
    return TextBox::CursorAt(local);
}

// ---- 指针（结果，顶层） ----

int Search::RowAt(lg::Point p, bool any) const noexcept {
    if (!open_ && !any) return -1;
    const lg::Rect& a = absolute_;
    if (p.x < a.x + 6.0f || p.x > a.Right() - 6.0f) return -1;
    for (size_t i = 0; i < row_views_.size() && i < rows_.size(); ++i) {
        const RowView& v = row_views_[i];
        if (p.y >= a.y + v.y && p.y < a.y + v.y + v.h && a.y + v.y + v.h <= a.y + tall_.x + 0.5f) return static_cast<int>(i);
    }
    return -1;
}

int Search::ChipAt(lg::Point p, bool any) const noexcept {
    if ((!open_ && !any) || shown_chips_.size() <= 1) return -1;
    const lg::Rect& a = absolute_;
    const float y = a.y + kHeight + 1.0f + 10.0f;
    if (p.y < y || p.y > y + 28.0f || y + 28.0f > a.y + tall_.x) return -1;
    for (const ChipView& c : chip_views_) {
        if (p.x >= a.x + c.x && p.x <= a.x + c.x + c.w) return c.layer;
    }
    return -1;
}

bool Search::CapturesTop(lg::Point p) const {
    const lg::Rect& a = absolute_;
    return attached_ && tall_.x > kHeight + 0.5f && p.x >= a.x && p.x <= a.Right() && p.y >= a.y + kHeight &&
           p.y <= a.y + tall_.x;
}

void Search::TopMouseDown(lg::Point p, uint32_t) {
    pressed_row_ = RowAt(p);
    pressed_chip_ = pressed_row_ >= 0 ? -1 : ChipAt(p);
    if (pressed_row_ >= 0) highlight_ = pressed_row_;
    // 结果面板是框的一部分：按在上面焦点留在框里（网站 onMouseDown preventDefault），
    // 不然页面拿走焦点、框收起，松手时层标签 / 结果已经不在了。
    Focus();
    Repaint();
}

void Search::TopMouseMove(lg::Point p, uint32_t) {
    const int r = RowAt(p);
    if (r >= 0 && r != highlight_) {
        highlight_ = r;
        Repaint();
    }
}

void Search::TopMouseUp(lg::Point p, uint32_t) {
    const int row = pressed_row_, chip = pressed_chip_;
    pressed_row_ = pressed_chip_ = -1;
    if (row >= 0 && RowAt(p, true) == row) {
        Run(row);
        Focus();
    } else if (chip >= 0 && ChipAt(p, true) == chip) {
        Pick(chip);
    } else if (row >= 0 || chip >= 0) {
        Focus();   // 拖出去松手：什么都不做，焦点仍在框里
    }
}

void Search::TopMouseLeave() { pressed_row_ = pressed_chip_ = -1; }

lg::CursorShape Search::TopCursor(lg::Point p) const {
    return RowAt(p) >= 0 || ChipAt(p) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 绘制 ----

void Search::PaintGlassBody(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool dark) {
    const lg::Rect& a = absolute_;
    const lg::Rect body{a.x, a.y, f.body_w, f.h};
    const float radius = std::min(24.0f, f.h * 0.5f);

    under_buf_.clear();
    if (under_) under_(lg::Rect{a.x, a.y, f.w, f.h}.Inset(-24.0f, -24.0f), under_buf_);

    lg::Material mat = HostMaterial(*this);
    if (!mat.tinted) {
        mat.tint = kTint;
        mat.color = {dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, 0.0f};
        mat.outline = kOutline;
    }
    mat.saturation = 2.0f;
    mat.inner = 0.25f;
    mat.reflection = 0.25f;
    mat.caustic = 0.25f;
    mat.rim = 0.75f;
    mat.shadow = kShadow;

    GlassPaint g;
    g.shape = {body, radius};
    g.material = mat;
    g.rest_height = kHeight;   // 不论开多大，按框的高度着色
    g.dark = dark;
    g.surface = PageOf(*this, theme).stage;
    g.alpha = Enabled() ? 1.0f : 0.4f;
    {
        kit::LayerLook look;
        look.tint = mat.tinted ? mat.tint : kTint;
        look.refraction = mat.refraction;
        look.dispersion = mat.dispersion;
        look.magnify = mat.magnify;
        look.light = mat.light;
        look.shadow = kShadow;
        look.rim = mat.rim;
        look.inner = mat.inner;
        look.reflection = mat.reflection;
        look.caustic = mat.caustic;
        look.swell = false;
        g.has_lens = true;
        g.lens = kit::LayerLens(kHeight, 0.0f, look);
        g.lens.shadow_opacity = 0.12f * 0.55f * kShadow;
        g.lens.shadow_softness = 34.0f * 0.6f * kShadowSoftness;
        g.lens.shadow_offset = 22.0f * 0.5f * kShadowOffset;
        if (!mat.tinted) {
            g.lens.blur_center = kFrostMip;
            g.lens.blur_edge = kFrostMip;
        }
    }
    {
        const float cx = body.x + body.w * 0.5f, cy = body.y + kHeight * 0.5f;
        const float dx = a.x + pointer_.x - cx, dy = a.y + pointer_.y - cy;
        g.light.aim = std::hypot(dx, dy) > 0.5f
                          ? std::round(std::atan2(dy, dx) * (360.0f / 3.14159265f)) * (3.14159265f / 360.0f)
                          : -1.5707963f;
        g.light.aim_mix = aim_mix_;
        const float shine = kit::Saturate(light_.x);
        if (shine > 0.0f) {
            const float side = std::max(body.w, kHeight) * 0.5f;
            g.light.light = {light_at_.x, light_at_.y - (f.h - kHeight) * 0.5f};
            g.light.light_radius = std::clamp(kit::kLight.size * 2.0f * side, kit::kLight.size_min, kit::kLight.size_max);
            g.light.light_white = shine * (dark ? kit::kLight.strength_dark : kit::kLight.strength);
        }
    }
    g.overlays = under_buf_.data();
    g.overlay_count = static_cast<int>(std::min<size_t>(under_buf_.size(), kMaxGlassOverlays));

    // 液滴链：每颗融进它前面的那块（本体，然后前一颗）。
    GlassShape shapes[1 + kDroplets];
    int live[1 + kDroplets];
    int count = 0;
    shapes[0] = {body, radius};
    live[count++] = 0;
    for (int i = 0; i < f.n; ++i) {
        if (f.dk[i] < 0.0f) continue;
        shapes[1 + i] = {CenterRect(a.x + f.dx[i], a.y + kHeight * 0.5f, f.dr[i], f.dr[i]), f.dr[i]};
        live[count++] = 1 + i;
    }
    if (count == 1) {
        lg::PaintGlass(painter, *this, g);
        return;
    }
    for (int c = 0; c < count; ++c) {
        const int s = live[c];
        GlassShape near_shapes[2];
        int nn = 0;
        float k = 0.0f;
        if (c > 0) {
            near_shapes[nn++] = shapes[live[c - 1]];
            k = std::max(k, f.dk[s - 1]);
        }
        if (c + 1 < count) {
            near_shapes[nn++] = shapes[live[c + 1]];
            k = std::max(k, f.dk[live[c + 1] - 1]);
        }
        GlassPaint d = g;
        d.shape = shapes[s];
        d.neighbors = near_shapes;
        d.neighbor_count = nn;
        d.smooth_k = k;
        const float ox = (body.x + body.w * 0.5f) - (shapes[s].rect.x + shapes[s].rect.w * 0.5f);
        d.light.light.x += ox;
        lg::PaintGlass(painter, *this, d);
    }
}

void Search::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const Frame f = Geometry();
    const lg::Rect& a = absolute_;
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    if (!Enabled()) ink.a *= 0.4f;
    const lg::Color back = page.stage;
    auto text = [&](TextRun& run, lg::Point o, lg::Color c) {
        if (prepare) run.Prepare(painter, o, c, back);
        else run.Draw(painter, o, c, back);
    };
    auto icon = [&](lg::Icon i, lg::Rect r, lg::Color c, float stroke = 0.0f) {
        if (!prepare) DrawIcon(painter, i, r, c, stroke);
    };

    if (!prepare) PaintGlassBody(painter, theme, f, dark);

    // 放大镜（18，60%）
    icon(lg::Icon::KitSearch, {a.x + 16.0f, a.y + 15.0f, 18.0f, 18.0f}, WithAlpha(ink, 0.6f));
    // 选中的层：框里的小胶囊（h-7 rounded-full bg-current/10 pl-2 pr-2.5 gap-1.5，13px 500，图标 14）
    if (chosen_index_ >= 0) {
        const SearchLayer& l = layers_[static_cast<size_t>(chosen_index_)];
        const float x = a.x + 44.0f, w = 8.0f + 14.0f + 6.0f + chosen_run_.Size().w + 10.0f;
        if (!prepare) painter.FillRoundedRect({x, a.y + 10.0f, w, 28.0f}, 14.0f, WithAlpha(ink, 0.1f));
        icon(l.icon, {x + 8.0f, a.y + 17.0f, 14.0f, 14.0f}, ink);
        text(chosen_run_, {x + 28.0f, a.y + 24.0f - chosen_run_.Size().h * 0.5f}, ink);
    }

    // 文字区
    const float tx0 = a.x + PadLeft(), tx1 = a.x + f.w - PadRight();
    const lg::Rect room{tx0 - 1.0f, a.y, std::max(1.0f, tx1 - tx0 + 2.0f), kHeight};
    if (!prepare) painter.PushClip(room);
    if (Text().empty() && !Composing() && !placeholder_text_.empty()) {
        const float pw = placeholder_run_.Size().w;
        const float py = a.y + (kHeight - placeholder_run_.Size().h) * 0.5f;
        if (pw > tx1 - tx0 + 0.5f) {
            // 放不下：两份首尾相接，以 44 px/s 流过（相隔 40）。
            // 两端 14px 渐隐（mask-image）：切成 7 条 2px 的窄条，逐条降低不透明度。
            const float period = pw + kFlowGap;
            const float off = std::fmod(flow_t_ * kFlowSpeed, period);
            const float fade = std::min(kFlowFade, (tx1 - tx0) * 0.5f);
            auto both = [&](float alpha) {
                text(placeholder_run_, {tx0 - off, py}, WithAlpha(ink, 0.5f * alpha));
                text(placeholder_run_, {tx0 - off + period, py}, WithAlpha(ink, 0.5f * alpha));
            };
            if (prepare) {
                both(1.0f);
            } else {
                painter.PushClip({tx0 + fade, a.y, std::max(1.0f, tx1 - tx0 - 2.0f * fade), kHeight});
                both(1.0f);
                painter.PopClip();
                constexpr int kStrips = 7;
                const float sw = fade / kStrips;
                for (int k = 0; k < kStrips; ++k) {
                    const float alpha = (static_cast<float>(k) + 0.5f) / kStrips;
                    painter.PushClip({tx0 + sw * k, a.y, sw, kHeight});
                    both(alpha);
                    painter.PopClip();
                    painter.PushClip({tx1 - sw * (k + 1), a.y, sw, kHeight});
                    both(alpha);
                    painter.PopClip();
                }
            }
        } else {
            text(placeholder_run_, {tx0, py}, WithAlpha(ink, 0.5f));
        }
    }
    // 补全：最佳结果以输入开头时，后半截跟在文字后（bg-current/15 rounded-[5px]），再淡淡写上它在哪一层。
    const std::wstring completion = Completion();
    if (!completion.empty()) {
        query_run_.Set(Text(), type::kSubtitle, type::kMedium);
        completion_run_.Set(completion, type::kSubtitle, type::kMedium);
        tail_run_.Set(L" \u2014 " + layers_[static_cast<size_t>(rows_.front().layer)].label, type::kSubtitle, type::kRegular);
        const float cx = tx0 + query_run_.Size().w;
        const lg::Size cs = completion_run_.Size();
        const float cy = a.y + (kHeight - cs.h) * 0.5f;
        if (!prepare) painter.FillRoundedRect({cx, cy, cs.w, cs.h}, 5.0f, WithAlpha(ink, 0.15f));
        text(completion_run_, {cx, cy}, ink);
        text(tail_run_, {cx + cs.w, a.y + (kHeight - tail_run_.Size().h) * 0.5f}, WithAlpha(ink, 0.5f));
    }
    if (!prepare) painter.PopClip();
    if (prepare) {
        TextBox::Prepare(painter, theme);
    } else {
        painter.PushClip(room);
        TextBox::Draw(painter, theme);
        painter.PopClip();
    }

    // 最佳结果的图标：框拿回末端之后出现在那里
    if (open_ && !rows_.empty() && melting_ <= 0.0f) {
        const Row& top = rows_.front();
        const lg::Icon i = top.item.icon != lg::Icon::None ? top.item.icon : layers_[static_cast<size_t>(top.layer)].icon;
        icon(i, {a.x + f.w - Room() - 24.0f + 2.0f, a.y + 14.0f, 20.0f, 20.0f}, ink);
    }

    // 液滴里的图标：随液滴走，到 70%→99% 时淡入、从 0.4 倍长大、从 7px 模糊里清晰
    if (!prepare) {
        for (int i = 0; i < f.n && i < static_cast<int>(layers_.size()); ++i) {
            if (f.dk[i] < 0.0f) continue;
            const float focus = kit::Saturate((f.dout[i] - kIconFrom) / std::max(0.01f, kIconTo - kIconFrom));
            if (focus <= 0.0f) continue;
            const float s = 20.0f * (kIconScale + (1.0f - kIconScale) * focus) * f.dsize[i];
            const float cx = a.x + f.dx[i], cy = a.y + kHeight * 0.5f;
            DrawIconBlurred(painter, layers_[static_cast<size_t>(i)].icon, {cx - s * 0.5f, cy - s * 0.5f, s, s},
                            WithAlpha(ink, focus), (1.0f - focus) * kIconBlur);
        }
    }

    // 结果：在玻璃里，被它的边缘切掉
    if (f.h <= kHeight + 0.5f || (!open_ && !leaving_)) return;
    const lg::Rect clip{a.x, a.y + kHeight, f.w, f.h - kHeight};
    if (!prepare) painter.PushClip(clip);
    float y = kHeight;
    if (!prepare) painter.FillRect({a.x + 16.0f, a.y + y, f.w - 32.0f, 1.0f}, WithAlpha(ink, 0.1f));
    y += 1.0f;
    // 回答了的层：一排小胶囊（px-3 pt-2.5 gap-1.5）
    if (shown_chips_.size() > 1) {
        y += 10.0f;
        chip_views_.resize(shown_chips_.size());
        float x = 12.0f;
        for (size_t i = 0; i < shown_chips_.size(); ++i) {
            ChipView& c = chip_views_[i];
            const SearchLayer& l = layers_[static_cast<size_t>(shown_chips_[i])];
            c.layer = shown_chips_[i];
            c.text.Set(l.label, type::kCaption, type::kMedium);
            c.x = x;
            c.w = 8.0f + 14.0f + 6.0f + c.text.Size().w + 10.0f;
            if (!prepare) painter.FillRoundedRect({a.x + x, a.y + y, c.w, 28.0f}, 14.0f, WithAlpha(ink, pressed_chip_ == c.layer ? 0.15f : 0.1f));
            icon(l.icon, {a.x + x + 8.0f, a.y + y + 7.0f, 14.0f, 14.0f}, ink);
            text(c.text, {a.x + x + 28.0f, a.y + y + 14.0f - c.text.Size().h * 0.5f}, ink);
            x += c.w + 6.0f;
        }
        y += 28.0f;
    } else {
        chip_views_.clear();
    }
    if (!shown_rows_.empty()) {
        y += 6.0f;
        row_views_.resize(shown_rows_.size());
        for (size_t i = 0; i < shown_rows_.size(); ++i) {
            const Row& r = shown_rows_[i];
            RowView& v = row_views_[i];
            const SearchLayer& l = layers_[static_cast<size_t>(r.layer)];
            v.y = y;
            v.h = r.item.description.empty() ? 44.0f : 48.0f;
            const lg::Rect rr{a.x + 6.0f, a.y + y, f.w - 12.0f, v.h};
            const float dim = r.item.disabled ? 0.4f : 1.0f;
            if (!prepare && static_cast<int>(i) == highlight_) painter.FillRoundedRect(rr, 16.0f, WithAlpha(ink, 0.1f));
            const lg::Icon ic = r.item.icon != lg::Icon::None ? r.item.icon : l.icon;
            icon(ic, {rr.x + 10.0f + 4.0f, rr.y + (v.h - 20.0f) * 0.5f, 20.0f, 20.0f}, WithAlpha(ink, dim));
            const float lx = rr.x + 10.0f + 28.0f + 12.0f;
            v.label.Set(r.item.label, type::kBody, type::kMedium);
            float right = rr.Right() - 10.0f;
            if (shown_root_) {
                v.layer.Set(l.label, type::kCaption, type::kRegular);
                right -= 4.0f;
                text(v.layer, {right - v.layer.Size().w, rr.y + (v.h - v.layer.Size().h) * 0.5f}, WithAlpha(ink, 0.5f * dim));
                right -= v.layer.Size().w + 12.0f;
            }
            if (!prepare) painter.PushClip({lx, rr.y, std::max(1.0f, right - lx), v.h});
            if (r.item.description.empty()) {
                text(v.label, {lx, rr.y + (v.h - v.label.Size().h) * 0.5f}, WithAlpha(ink, dim));
            } else {
                v.desc.Set(r.item.description, type::kCaption, type::kRegular);
                const float top = rr.y + (v.h - 36.0f) * 0.5f;
                text(v.label, {lx, top + (20.0f - v.label.Size().h) * 0.5f}, WithAlpha(ink, dim));
                text(v.desc, {lx, top + 20.0f + (16.0f - v.desc.Size().h) * 0.5f}, WithAlpha(ink, 0.6f * dim));
            }
            if (!prepare) painter.PopClip();
            y += v.h;
        }
    } else {
        row_views_.clear();
        if (open_ && waiting_ == 0) {
            text(empty_run_, {a.x + (f.w - empty_run_.Size().w) * 0.5f, a.y + y + 24.0f + (20.0f - empty_run_.Size().h) * 0.5f},
                 WithAlpha(ink, 0.6f));
        }
    }
    if (!prepare) painter.PopClip();
}

void Search::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    Prime();
    const bool dark = PageOf(*this, theme).dark;
    if (dark_ != static_cast<int>(dark)) {
        dark_ = dark ? 1 : 0;
        Foreground(dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900);
        TextBackdrop(dark ? lg::Color{0.16f, 0.16f, 0.18f, 1.0f} : lg::Color{0.97f, 0.97f, 0.98f, 1.0f});
    }
    if (!attached_) Paint(painter, theme, true);
}

void Search::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (!attached_) Paint(painter, theme, false);
}

void Search::PrepareTop(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }

void Search::DrawTop(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

}  // namespace lg
