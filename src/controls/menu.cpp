// menu.cpp —— 玻璃菜单：Popup 的 grow 开法 + glass-menu.tsx 的尺寸。
#include "lg/Menu.h"
#include "lg/Type.h"

namespace lg {

Menu::Menu() {
    look_.opening = PopupOpening::Grow;
    look_.min_width = 176.0f;   // min-w-44
    look_.side_offset = 8.0f;
    look_.align_start = true;
    look_.height = 48.0f;       // h-12
    look_.pad_l = look_.pad_r = 20.0f;
    look_.gap = 8.0f;
    look_.font = type::kBody;
    look_.weight = 500;
    look_.soft_highlight = false;   // current/10
}

Menu::Menu(std::wstring_view text, Icon lead) : Menu() {
    trigger_text_ = std::wstring(text);
    look_.lead = lead;
    look_.icon_only = trigger_text_.empty() && lead != Icon::None;
}

Menu& Menu::Text(std::wstring_view text) {
    trigger_text_ = std::wstring(text);
    look_.icon_only = trigger_text_.empty() && look_.lead != Icon::None;
    RelayoutParent();
    return *this;
}

Menu& Menu::Lead(Icon icon) {
    look_.lead = icon;
    look_.icon_only = trigger_text_.empty() && icon != Icon::None;
    RelayoutParent();
    return *this;
}

Menu& Menu::AlignStart(bool start) {
    look_.align_start = start;
    return *this;
}

Menu& Menu::MinWidth(float w) {
    look_.min_width = w;
    ItemsChanged();
    return *this;
}

Menu& Menu::Item(std::wstring_view label, Icon icon, std::function<void()> on_select, bool destructive,
                 std::wstring_view shortcut) {
    PopupItem it;
    it.kind = PopupItemKind::Action;
    it.label = std::wstring(label);
    it.icon = icon;
    it.on_select = std::move(on_select);
    it.destructive = destructive;
    it.shortcut = std::wstring(shortcut);
    Push(std::move(it));
    return *this;
}

Menu& Menu::CheckItem(std::wstring_view label, bool checked, std::function<void(bool)> on_check) {
    PopupItem it;
    it.kind = PopupItemKind::Check;
    it.label = std::wstring(label);
    it.checked = checked;
    it.on_check = std::move(on_check);
    Push(std::move(it));
    return *this;
}

Menu& Menu::RadioItem(int group, std::wstring_view label, bool checked, std::function<void()> on_select) {
    PopupItem it;
    it.kind = PopupItemKind::Radio;
    it.group = group;
    it.label = std::wstring(label);
    it.checked = checked;
    if (on_select) {
        it.on_check = [fn = std::move(on_select)](bool on) {
            if (on) fn();
        };
    }
    Push(std::move(it));
    return *this;
}

Menu& Menu::Label(std::wstring_view text) {
    PopupItem it;
    it.kind = PopupItemKind::Label;
    it.label = std::wstring(text);
    Push(std::move(it));
    return *this;
}

Menu& Menu::Separator() {
    PopupItem it;
    it.kind = PopupItemKind::Separator;
    Push(std::move(it));
    return *this;
}

void Menu::Push(PopupItem it) {
    if (in_sub_ && !items_.empty() && items_.back().kind == PopupItemKind::Sub) items_.back().sub.push_back(std::move(it));
    else items_.push_back(std::move(it));
    ItemsChanged();
}

PopupItem* Menu::Last() {
    if (items_.empty()) return nullptr;
    PopupItem& b = items_.back();
    if (in_sub_ && b.kind == PopupItemKind::Sub && !b.sub.empty()) return &b.sub.back();
    return &b;
}

Menu& Menu::Side(PopupSide side) {
    look_.side = side;
    return *this;
}

Menu& Menu::Align(PopupAlign align) {
    look_.align = align;
    return *this;
}

Menu& Menu::Sub(std::wstring_view label, Icon icon) {
    in_sub_ = false;
    PopupItem it;
    it.kind = PopupItemKind::Sub;
    it.label = std::wstring(label);
    it.icon = icon;
    items_.push_back(std::move(it));
    in_sub_ = true;
    ItemsChanged();
    return *this;
}

Menu& Menu::EndSub() {
    in_sub_ = false;
    return *this;
}

Menu& Menu::Disabled(bool disabled) {
    if (PopupItem* it = Last()) it->disabled = disabled;
    ItemsChanged();
    return *this;
}

Menu& Menu::KeepOpen(bool keep) {
    if (PopupItem* it = Last()) it->keep_open = keep;
    return *this;
}

}  // namespace lg
