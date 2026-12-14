// flyout.cpp —— 浮出面板：触发按钮 + 从按钮里流出来的磨砂玻璃（ModalSurface 的 morph 路径）。
#include "lg/Flyout.h"
#include "lg/ContentDialog.h"
#include "lg/Label.h"
#include "lg/Type.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace detail {

namespace {
constexpr uint32_t kVkDown = 0x28;
}

// ---- 触发按钮：普通玻璃按钮，打开时保持选中；带 ExpandCollapse ----
class FlyoutTrigger final : public lg::Button {
public:
    FlyoutTrigger(Flyout& owner, std::wstring_view text) : lg::Button(text), owner_(owner) {}

protected:
    void OnMouseUp(lg::Point local, uint32_t buttons) override {
        const bool was = pressed_;
        lg::Button::OnMouseUp(local, buttons);
        if (was && LocalInside(absolute_, local) && CanInteract()) owner_.Toggle();
    }
    bool OnKey(uint32_t vk) override {
        if (CanInteract() && vk == kVkDown) {
            owner_.Open();
            return true;
        }
        return lg::Button::OnKey(vk);   // Enter / Space → AutomationInvoke → Toggle（带按下的光）
    }
    bool AutomationInvoke() override {
        if (!CanInteract()) return false;
        owner_.Toggle();
        return true;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::Button::AutomationPatterns() | lg::rt::kPatternExpand; }
    int AutomationExpandState() const noexcept override { return owner_.IsOpen() ? 1 : 0; }
    bool AutomationExpand() override {
        owner_.Open();
        return owner_.IsOpen();
    }
    bool AutomationCollapse() override {
        owner_.Close();
        return !owner_.IsOpen();
    }

private:
    Flyout& owner_;
};

// ---- 面板：从锚点流出来的磨砂玻璃，不压暗页面，点外面就关 ----
class FlyoutPane final : public ModalSurface {
public:
    explicit FlyoutPane(Flyout& owner)
        : ModalSurface(320.0f), owner_(owner), title_(stack_.Add<lg::Label>()), content_(stack_.Add<lg::Column>()) {
        stack_.Padding(18.0f, 8.0f).Spacing(10.0f);
        morph_ = true;
        dim_ = 0.0f;
        dismiss_outside_ = true;
        title_.FontSize(15.0f).Weight(type::kSemibold).Wrap(true).Visible(false);
        content_.Spacing(10.0f).AlignCross(CrossAlign::Stretch);
    }
    bool Show(lg::Control& anchor) {
        anchor_ = &anchor;
        return Present();
    }
    bool Hide() { return Dismiss(); }
    void Focus(lg::Control* c) { initial_ = c; }
    void SetWidth(float w) { Resize(w); }

    lg::Label& title_;
    lg::Column& content_;

private:
    void Cancel() override { owner_.Close(); }
    Flyout& owner_;
};

}  // namespace detail

Flyout::Flyout(std::wstring_view trigger_text)
    : trigger_(Add<detail::FlyoutTrigger>(*this, trigger_text.empty() ? std::wstring_view(L"Open") : trigger_text)),
      pane_(Add<detail::FlyoutPane>(*this)) {}

Flyout::~Flyout() = default;

lg::Button& Flyout::Trigger() noexcept { return trigger_; }
lg::Column& Flyout::Content() noexcept { return pane_.content_; }

Flyout& Flyout::Title(std::wstring_view text) {
    pane_.title_.Text(text).Visible(!text.empty());
    pane_.AccessibleName(text);
    return *this;
}

Flyout& Flyout::Width(float width) {
    pane_.SetWidth(width);
    return *this;
}

Flyout& Flyout::InitialFocus(lg::Control& control) {
    pane_.Focus(&control);
    return *this;
}

void Flyout::Open() { ShowAt(trigger_); }

void Flyout::ShowAt(lg::Control& anchor) {
    if (IsOpen() || !Enabled()) return;
    if (!pane_.Show(anchor)) return;
    // 打开期间触发按钮凝成一滴淡强调色玻璃：看得出是谁的面板
    // 浅色页面上太淡的实色玻璃会让白字发灰，浓一些
    if (&anchor == &trigger_) {
        const bool dark = HostOf() && PageOf(*this, HostOf()->HostTheme()).dark;
        trigger_.Selected(true, {tokens::kAccent.r, tokens::kAccent.g, tokens::kAccent.b, dark ? 0.30f : 0.62f});
    }
    if (opened_) opened_();
}

void Flyout::Close() {
    if (pane_.Hide()) Closed();
}

void Flyout::Toggle() {
    if (IsOpen()) Close();
    else Open();
}

void Flyout::Closed() {
    trigger_.Selected(false);
    if (closed_) closed_();
}

bool Flyout::IsOpen() const noexcept { return pane_.IsOpen(); }
lg::Rect Flyout::PaneBounds() const noexcept { return pane_.PaneBounds(); }

lg::Size Flyout::Measure(lg::Size available, const lg::Theme& theme) {
    const lg::Size s = MeasureChildAt(0, available, theme);
    MeasureChildAt(1, available, theme);
    return trigger_.Visible() ? s : lg::Size{0.0f, 0.0f};
}

void Flyout::Arrange(const lg::Rect& absolute) {
    SetChildBounds(trigger_, {0.0f, 0.0f, absolute.w, absolute.h});
    lg::Panel::Arrange(absolute);
}

}  // namespace lg
