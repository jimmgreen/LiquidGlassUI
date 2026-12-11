// select.cpp —— 玻璃选择框：Popup 的 stretch 开法 + glass-select.tsx 的尺寸。
#include "lg/Select.h"
#include "lg/Type.h"

namespace lg {

Select::Select() {
    look_.opening = PopupOpening::Stretch;
    look_.match_width = true;
    look_.width = 256.0f;   // w-64
    look_.height = 48.0f;   // h-12
    look_.pad_l = 20.0f;    // pl-5
    look_.pad_r = 16.0f;    // pr-4
    look_.font = type::kBody;
    look_.weight = 500;
    look_.spread = true;
    look_.chevron = true;
    look_.soft_highlight = true;
    look_.max_list = 288.0f;   // max-h-72
}

Select::Select(std::wstring_view label) : Select() { label_text_ = std::wstring(label); }

Select& Select::Label(std::wstring_view label) {
    label_text_ = std::wstring(label);
    RelayoutParent();
    return *this;
}

Select& Select::Placeholder(std::wstring_view text) {
    placeholder_ = std::wstring(text);
    Invalidate();
    return *this;
}

Select& Select::Option(std::wstring_view value, std::wstring_view label, bool disabled) {
    PopupItem it;
    it.kind = PopupItemKind::Option;
    it.value = std::wstring(value);
    it.label = std::wstring(label);
    it.disabled = disabled;
    items_.push_back(std::move(it));
    ItemsChanged();
    return *this;
}

Select& Select::Options(std::vector<SelectOption> options) {
    items_.clear();
    for (SelectOption& o : options) Option(o.value, o.label, o.disabled);
    ItemsChanged();
    return *this;
}

Select& Select::Value(std::wstring_view value) {
    value_ = std::wstring(value);
    Invalidate();
    return *this;
}

bool Select::Selected(int index) const {
    return !value_.empty() && index >= 0 && index < static_cast<int>(items_.size()) &&
           items_[static_cast<size_t>(index)].value == value_;
}

std::wstring Select::TriggerText() const {
    for (const PopupItem& o : items_) {
        if (!value_.empty() && o.value == value_) return o.label;
    }
    return placeholder_;
}

void Select::Picked(int index, bool by_key) {
    const bool changed = items_[static_cast<size_t>(index)].value != value_;
    value_ = items_[static_cast<size_t>(index)].value;
    Popup::Picked(index, by_key);
    if (changed && changed_) changed_(value_);
}

}  // namespace lg
