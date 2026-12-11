// dropdown_menu.cpp —— 玻璃下拉菜单：Popup 的两种开法 + glass-dropdown-menu.tsx 的尺寸。
#include "lg/DropdownMenu.h"
#include "lg/Type.h"

namespace lg {

DropdownMenu::DropdownMenu() {
    look_.opening = PopupOpening::Stretch;
    look_.min_width = 176.0f;   // min-w-44
    look_.side_offset = 12.0f;
    look_.height = 40.0f;       // h-10
    look_.pad_l = look_.pad_r = 20.0f;   // px-5
    look_.gap = 8.0f;
    look_.font = type::kBody;         // text-sm
    look_.weight = 600;
    look_.soft_highlight = false;   // current/10
    look_.way = 1.0f;           // from="top"
}

DropdownMenu::DropdownMenu(std::wstring_view text, Icon lead) : DropdownMenu() {
    trigger_text_ = std::wstring(text);
    look_.lead = lead;
    look_.icon_only = trigger_text_.empty() && lead != Icon::None;
}

DropdownMenu& DropdownMenu::Text(std::wstring_view text) {
    trigger_text_ = std::wstring(text);
    look_.icon_only = trigger_text_.empty() && look_.lead != Icon::None;
    RelayoutParent();
    return *this;
}

DropdownMenu& DropdownMenu::Lead(Icon icon) {
    look_.lead = icon;
    look_.icon_only = trigger_text_.empty() && icon != Icon::None;
    RelayoutParent();
    return *this;
}

DropdownMenu& DropdownMenu::Chevron(bool on) {
    look_.chevron = on;
    RelayoutParent();
    return *this;
}

DropdownMenu& DropdownMenu::Size(float height, float pad_x, float font, uint16_t weight) {
    look_.height = height;
    look_.pad_l = look_.pad_r = pad_x;
    look_.font = font;
    look_.weight = weight;
    RelayoutParent();
    return *this;
}

DropdownMenu& DropdownMenu::Over(PopupOver over) {
    look_.opening = PopupOpening::Morph;
    look_.over = over;
    look_.side_offset = 0.0f;
    ItemsChanged();
    return *this;
}

DropdownMenu& DropdownMenu::FromTop(bool top) {
    look_.way = top ? 1.0f : -1.0f;
    return *this;
}

DropdownMenu& DropdownMenu::Item(std::wstring_view label, Icon icon, std::function<void()> on_select, bool destructive,
                                 bool disabled) {
    PopupItem it;
    it.kind = PopupItemKind::Action;
    it.label = std::wstring(label);
    it.icon = icon;
    it.on_select = std::move(on_select);
    it.destructive = destructive;
    it.disabled = disabled;
    items_.push_back(std::move(it));
    ItemsChanged();
    return *this;
}

DropdownMenu& DropdownMenu::Separator() {
    PopupItem it;
    it.kind = PopupItemKind::Separator;
    items_.push_back(std::move(it));
    ItemsChanged();
    return *this;
}

}  // namespace lg
