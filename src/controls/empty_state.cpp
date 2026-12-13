#include "lg/EmptyState.h"

namespace lg {

EmptyState::EmptyState(lg::Icon icon, std::wstring_view title, std::wstring_view hint) {
    AlignMain(MainAlign::Center).AlignCross(CrossAlign::Center).Spacing(7).Padding(18, 24);
    icon_ = &Add<IconView>(icon, 28.f).Bead(16);
    icon_->Margin(Thickness{0, 0, 0, 7});
    title_ = &Add<Label>(title, TextRole::Subtitle).TextAlign(Align::Center).Wrap(true);
    hint_ = &Add<Label>(hint).TextAlign(Align::Center).Wrap(true).Tone(LabelTone::Secondary);
    hint_->MaxSize({360, 0});
    action_ = &Add<Button>(L"", GlassSize::Small);
    action_->Margin(Thickness{0, 10, 0, 0}).Visible(false);
    action_->OnClick([this] { if (auto fn = click_) fn(); });
    Icon(icon).Title(title).Hint(hint);
}

EmptyState& EmptyState::Icon(lg::Icon icon) {
    icon_->Glyph(icon).Visible(icon != lg::Icon::None);
    return *this;
}

EmptyState& EmptyState::Title(std::wstring_view value) {
    title_->Text(value).Visible(!value.empty());
    return *this;
}

EmptyState& EmptyState::Hint(std::wstring_view value) {
    hint_->Text(value).Visible(!value.empty());
    return *this;
}

EmptyState& EmptyState::Action(std::wstring_view text, std::function<void()> action) {
    click_ = std::move(action);
    action_->Text(text).Visible(!text.empty()).Enabled(static_cast<bool>(click_));
    return *this;
}

} // namespace lg
