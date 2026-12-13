// select.cpp —— 玻璃选择框：Popup 的 stretch 开法 + glass-select.tsx 的尺寸。
#include "lg/Select.h"
#include "lg/Type.h"
#include <algorithm>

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
    look_.max_list = look_.row_height * visible_rows_;
}

Select::Select(std::wstring_view label) : Select() { label_text_ = std::wstring(label); }

Select& Select::SizeClass(GlassSize size) {
    const bool small = size == GlassSize::Small;
    const bool large = size == GlassSize::Large;
    look_.height = large ? 48.0f : (small ? 32.0f : 40.0f);
    look_.row_height = small ? 32.0f : 40.0f;
    look_.font = small ? 13.0f : type::kBody;
    look_.pad_l = large ? 20.0f : (small ? 12.0f : 16.0f);
    look_.pad_r = look_.pad_l - 4.0f;
    look_.side_offset = large ? 12.0f : 6.0f;
    look_.radius = small ? 18.0f : 24.0f;
    MaxVisibleRows(visible_rows_);
    RelayoutParent();
    return *this;
}

Select& Select::Width(float width) {
    look_.width = std::max(width, 64.0f);
    RelayoutParent();
    return *this;
}

Select& Select::MaxVisibleRows(int rows) {
    visible_rows_ = std::max(1, rows);
    look_.max_list = look_.row_height * visible_rows_;
    ItemsChanged();
    return *this;
}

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
    value_index_ = -2;
    ItemsChanged();
    return *this;
}

Select& Select::Options(std::vector<SelectOption> options) {
    items_.clear();
    value_index_ = -2;
    items_.reserve(options.size());
    for (SelectOption& o : options) {
        auto& it = items_.emplace_back();
        it.kind = PopupItemKind::Option;
        it.label = std::move(o.label);
        it.value = std::move(o.value);
        it.disabled = o.disabled;
    }
    ItemsChanged();
    return *this;
}

Select& Select::Value(std::wstring_view value) {
    if (value_ == value) return *this;
    value_ = std::wstring(value);
    value_index_ = -2;
    Invalidate();
    return *this;
}

bool Select::Selected(int index) const {
    return !value_.empty() && index >= 0 && index < static_cast<int>(items_.size()) &&
           items_[static_cast<size_t>(index)].value == value_;
}

std::wstring Select::TriggerText() const {
    if (value_index_ == -2) {
        value_index_ = -1;
        if (!value_.empty()) {
            const auto it = std::find_if(items_.begin(), items_.end(), [&](const auto& o) { return o.value == value_; });
            if (it != items_.end()) value_index_ = static_cast<int>(it - items_.begin());
        }
    }
    return value_index_ >= 0 ? items_[value_index_].label : placeholder_;
}

void Select::Picked(int index, bool by_key) {
    const bool changed = items_[static_cast<size_t>(index)].value != value_;
    Value(items_[static_cast<size_t>(index)].value);
    Popup::Picked(index, by_key);
    if (changed && changed_) changed_(value_);
}

}  // namespace lg
