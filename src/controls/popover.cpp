// popover.cpp —— 玻璃浮层：Popup 的 morph 开法 + glass-popover.tsx 的尺寸。
#include "lg/Popover.h"
#include "lg/Type.h"

namespace lg {

Popover::Popover() {
    look_.opening = PopupOpening::Morph;
    look_.over = PopupOver::Center;
    look_.way = -1.0f;            // from="bottom"
    look_.panel_width = 288.0f;   // w-72
    look_.radius = 26.0f;         // rounded-[26px]
    look_.pad = 16.0f;            // p-4
    look_.list = false;
    look_.side_offset = 0.0f;
    look_.height = 48.0f;         // h-12
    look_.pad_l = look_.pad_r = 20.0f;
    look_.gap = 8.0f;
    look_.font = type::kBody;
    look_.weight = 500;
}

Popover::Popover(std::wstring_view text, Icon lead) : Popover() {
    trigger_text_ = std::wstring(text);
    look_.lead = lead;
}

Popover& Popover::Text(std::wstring_view text) {
    trigger_text_ = std::wstring(text);
    RelayoutParent();
    return *this;
}

Popover& Popover::Lead(Icon icon) {
    look_.lead = icon;
    RelayoutParent();
    return *this;
}

Popover& Popover::FromTop(bool top) {
    look_.way = top ? 1.0f : -1.0f;
    return *this;
}

Popover& Popover::Over(PopupOver over) {
    look_.over = over;
    ItemsChanged();
    return *this;
}

Popover& Popover::Width(float w) {
    look_.panel_width = w;
    ItemsChanged();
    return *this;
}

Popover& Popover::Title(std::wstring_view text) {
    PopupItem it;
    it.kind = PopupItemKind::Title;
    it.label = std::wstring(text);
    items_.push_back(std::move(it));
    ItemsChanged();
    return *this;
}

Popover& Popover::Description(std::wstring_view text) {
    PopupItem it;
    it.kind = PopupItemKind::Text;
    it.label = std::wstring(text);
    items_.push_back(std::move(it));
    ItemsChanged();
    return *this;
}

Popover& Popover::Close(std::wstring_view label, Icon icon, std::function<void()> on_select, bool solid) {
    PopupItem it;
    it.kind = PopupItemKind::Close;
    it.label = std::wstring(label);
    it.icon = icon;
    it.on_select = std::move(on_select);
    it.solid = solid;
    items_.push_back(std::move(it));
    ItemsChanged();
    return *this;
}

}  // namespace lg
