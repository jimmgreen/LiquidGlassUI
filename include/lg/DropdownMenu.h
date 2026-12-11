// lg/DropdownMenu.h —— 玻璃下拉菜单（网站 GlassDropdownMenu，glass-dropdown-menu.tsx）。
//   默认（不设 Over）：列表从整个按钮里鼓出来——Select 的 stretch 开法（颈、断开、选项依次到达、关上倒放）。
//   Over(Center / Edge)：按钮自己展开成菜单（Popover 的 morph 开法），菜单落在按钮周围 / 从按钮的边起；
//     按钮的文字离开，关上后一个字一个字回来；选项一起到。From(top) 默认：按钮被甩向下、菜单从上方落下。
// 尺寸：触发器 h-10 px-5 圆角，14px 600，图标 16，gap 8（Size(48, 24, 15, 500) 即演示的 h-12 px-6 text-[15px]）；
//   菜单 min-w-44 rounded-3xl p-1.5，sideOffset 12（Over 时 0）；项 h-10 rounded-2xl px-3.5 gap-2.5，15px 500，
//   高亮 current/10，destructive 红（red-600 / 暗 red-400），禁用 0.4；分隔线 1px current/15，左右 14、上下 4。
// Events: Item 的 on_select（按下即运行并关上菜单）
// Keys: Enter / Space / ↑ / ↓ 打开；打开后 ↑ ↓ Home End 移动高亮，Enter / Space 选中，Esc / Tab 关闭
#pragma once
#include "Popup.h"

namespace lg {

class DropdownMenu : public Popup {
public:
    DropdownMenu();
    explicit DropdownMenu(std::wstring_view text, Icon lead = Icon::None);

    DropdownMenu& Text(std::wstring_view text);
    // 文字前的图标；只有图标没有文字时是方形图标按钮（h × h）。
    DropdownMenu& Lead(Icon icon);
    // 文字后的 chevron（0.6 不透明）。
    DropdownMenu& Chevron(bool on = true);
    // 触发器尺寸：高、左右内边距、字号、字重。
    DropdownMenu& Size(float height, float pad_x, float font, uint16_t weight);
    // 按钮自己展开成菜单（morph）。
    DropdownMenu& Over(PopupOver over);
    // Over 时菜单从哪边来：true（默认）= 从上方落下，false = 从下方升起。
    DropdownMenu& FromTop(bool top);
    DropdownMenu& Item(std::wstring_view label, Icon icon = Icon::None, std::function<void()> on_select = {},
                       bool destructive = false, bool disabled = false);
    DropdownMenu& Separator();
    DropdownMenu& Quick(bool quick) {
        Popup::Quick(quick);
        return *this;
    }
    DropdownMenu& Under(UnderFn fn) {
        Popup::Under(std::move(fn));
        return *this;
    }

protected:
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Button;
    }
    std::wstring AutomationName() const override { return trigger_text_; }
};

} // namespace lg
