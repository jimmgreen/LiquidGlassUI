// lg/Menu.h —— 玻璃菜单（网站 GlassMenu，glass-menu.tsx；Popup 的 grow 开法，见 Popup.h）：
//   按钮的玻璃就是菜单：按下后轮廓朝菜单所在的一边先流过去（领先边 1−(1−p)^1.6，另一边 p^1.4），
//   途中圆角不小于短边 0.34 倍，文字在 0.02–0.3 之间淡出，内容在 0.4–0.9 之间显出；
//   开 0.94 s（回弹 0.18）、关 0.56 s（0.1），一根弹簧两个方向，半路掉头从原处接着走。没有按下的光（GLOW）。
// 尺寸：触发器 h-12 px-5 圆角 15px 500（IconOnly：w-12 圆形）；菜单 sideOffset 8、默认左对齐（Align(false) 居中），
//   min-w-44 rounded-3xl p-1.5，项 h-10 rounded-2xl px-3.5 15px 500，高亮 current/10；
//   CheckItem 右侧勾（选中不关菜单）、RadioItem 右侧圆点（同组互斥）、Label 12px 500 0.55、快捷键 13px 0.5。
// Side / Align：菜单在按钮哪一边（bottom / top / left / right，放不下翻到对面）、沿边 start / center / end。
// 子菜单（GlassMenuSub）：Sub(label) … EndSub() 之间的项进子菜单。子卡从它那一行里流出来——行的胶囊长成卡片，
//   远边领先、近边跟着，刚离开时与菜单卡液态融合，颈部拉细后断开；收回沿原路流回那一行。默认在右边、第一项对齐那一行。
// Disabled()：上一项变淡、指针与键盘都跳过；KeepOpen()：上一项选中后不关（closeOnSelect={false}）。
// Events: Item 的 on_select（按下即运行并关上菜单）、CheckItem / RadioItem 的 on_check
// Keys: Enter / Space / ↑ / ↓ 打开；打开后 ↑ ↓ Home End 移动高亮，Enter / Space 选中，Esc / Tab 关闭；
//   → / Enter 打开子菜单、← / Esc 收起；打字母跳到以它开头的项（typeahead，1 s 内连打累积）
#pragma once
#include "Popup.h"

namespace lg {

class Menu : public Popup {
public:
    Menu();
    explicit Menu(std::wstring_view text, Icon lead = Icon::None);

    Menu& Text(std::wstring_view text);
    // 文字前的图标；没有文字时是圆形图标按钮（w-12 px-0）。
    Menu& Lead(Icon icon);
    // true（默认）= 左对齐触发器（align="start"）；false = 居中。
    Menu& AlignStart(bool start);
    Menu& MinWidth(float w);
    Menu& Item(std::wstring_view label, Icon icon = Icon::None, std::function<void()> on_select = {},
               bool destructive = false, std::wstring_view shortcut = {});
    Menu& CheckItem(std::wstring_view label, bool checked, std::function<void(bool)> on_check = {});
    Menu& RadioItem(int group, std::wstring_view label, bool checked, std::function<void()> on_select = {});
    Menu& Label(std::wstring_view text);
    Menu& Separator();
    Menu& Side(PopupSide side);
    Menu& Align(PopupAlign align);
    // 子菜单：之后的 Item / CheckItem / RadioItem / Label / Separator 进子菜单，直到 EndSub()。
    Menu& Sub(std::wstring_view label, Icon icon = Icon::None);
    Menu& EndSub();
    Menu& Disabled(bool disabled = true);
    Menu& KeepOpen(bool keep = true);
    Menu& Quick(bool quick) {
        Popup::Quick(quick);
        return *this;
    }
    Menu& Under(UnderFn fn) {
        Popup::Under(std::move(fn));
        return *this;
    }

protected:
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Button;
    }
    std::wstring AutomationName() const override { return trigger_text_; }

private:
    void Push(PopupItem it);
    PopupItem* Last();
    bool in_sub_ = false;
};

} // namespace lg
