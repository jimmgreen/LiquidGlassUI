#include "lg/SettingsCard.h"

namespace lg {

SettingsCard::SettingsCard(std::wstring_view title, lg::Icon icon) {
    Radius(22);
    Padding(18, 15);
    auto& line = Add<Row>();
    line.AlignCross(CrossAlign::Center).Spacing(14);
    icon_ = &line.Add<IconView>(icon, 19.f).Bead(10);
    icon_->Visible(icon != lg::Icon::None);
    auto& text = line.Add<Column>();
    text.Spacing(3).Grow();
    title_ = &text.Add<Label>(title, TextRole::BodyStrong).Wrap(true);
    detail_ = &text.Add<Label>(L"", TextRole::Caption).Wrap(true).Tone(LabelTone::Secondary);
    detail_->Visible(false);
    actions_ = &line.Add<Row>();
    actions_->AlignCross(CrossAlign::Center).Spacing(8);
}

SettingsCard& SettingsCard::Icon(lg::Icon icon) {
    icon_->Glyph(icon).Visible(icon != lg::Icon::None);
    return *this;
}

SettingsCard& SettingsCard::Title(std::wstring_view text) {
    title_->Text(text);
    return *this;
}

SettingsCard& SettingsCard::Description(std::wstring_view text) {
    detail_->Text(text).Visible(!text.empty());
    return *this;
}

} // namespace lg
