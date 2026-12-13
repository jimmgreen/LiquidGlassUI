// lg/FormField.h —— 任意编辑器的外置标题与持续提示，状态色沿用 Label。
#pragma once
#include "Label.h"
#include <functional>

namespace lg {

class FormField : public Column {
public:
    explicit FormField(std::wstring_view label = {});
    FormField& Title(std::wstring_view text);
    FormField& Help(std::wstring_view text);
    FormField& Error(std::wstring_view text);
    const std::wstring& Error() const noexcept { return error_; }
    FormField& Required(bool on = true);
    FormField& Validator(std::function<std::wstring()> fn) { validator_ = std::move(fn); return *this; }
    bool Validate();
    Column& Content() noexcept { return *content_; }
    template<class T, class... Args>
    T& Add(Args&&... args) {
        auto& c = content_->Add<T>(std::forward<Args>(args)...);
        auto& base = static_cast<Control&>(c);
        if (base.AccessibleName().empty()) base.AccessibleName(title_->Text());
        base.AccessibleHelp(note_->Text());
        return c;
    }

private:
    void RefreshNote();
    using Column::Clear;
    using Column::Remove;
    Label *title_, *required_, *note_;
    Column* content_;
    std::wstring help_, error_;
    std::function<std::wstring()> validator_;
};

} // namespace lg
