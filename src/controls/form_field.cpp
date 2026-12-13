#include "lg/FormField.h"

namespace lg {

FormField::FormField(std::wstring_view label) {
    Spacing(6);
    auto& header = Column::Add<Row>();
    header.AlignCross(CrossAlign::Center).Spacing(4);
    title_ = &header.Add<Label>(label, TextRole::CaptionStrong);
    required_ = &header.Add<Label>(L"*", TextRole::CaptionStrong).Tone(LabelTone::Danger);
    required_->Visible(false);
    content_ = &Column::Add<Column>();
    content_->Spacing(6);
    note_ = &Column::Add<Label>(L"", TextRole::Caption).Wrap(true);
    note_->Visible(false);
    header.Visible(!label.empty());
}

FormField& FormField::Title(std::wstring_view text) {
    for (size_t i = 0; i < content_->ChildCount(); ++i) {
        auto& c = content_->Child(i);
        if (c.AccessibleName() == title_->Text()) c.AccessibleName(text);
    }
    title_->Text(text);
    title_->Parent()->Visible(!text.empty());
    return *this;
}

FormField& FormField::Required(bool on) {
    required_->Visible(on);
    return *this;
}

FormField& FormField::Help(std::wstring_view text) {
    if (help_ != text) { help_ = text; RefreshNote(); }
    return *this;
}

FormField& FormField::Error(std::wstring_view text) {
    if (error_ != text) { error_ = text; RefreshNote(); }
    return *this;
}

void FormField::RefreshNote() {
    // 出错时使用同一个文字槽，清除错误后恢复帮助，不在编辑过程中弹出遮挡。
    const auto& text = error_.empty() ? help_ : error_;
    note_->Text(text).Tone(error_.empty() ? LabelTone::Secondary : LabelTone::Danger).Visible(!text.empty());
    for (size_t i = 0; i < content_->ChildCount(); ++i) content_->Child(i).AccessibleHelp(text);
}

bool FormField::Validate() {
    if (validator_) {
        WeakRef<FormField> self(this);
        const auto fn = validator_;
        const auto error = fn();
        if (!self) return false;
        Error(error);
    }
    return error_.empty();
}

} // namespace lg
