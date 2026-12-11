// lg/Popover.h —— 玻璃浮层（网站 GlassPopover，glass-popover.tsx）：按钮就地展开成的一小块面板。
//   按下：按钮被自己的重量甩开（80px，0.1 s 后）再从自己里面长出面板——一路圆润，略冲过头再落定；
//   按钮的文字先离开，内容随玻璃一起放大、聚焦。关上（选一项、Esc、点外面）：内容先走，
//   玻璃平静地滑回按钮、落地减速，按钮的文字一个字一个字回来。
//   From(bottom) 默认：按钮被甩向上、面板从下方升起；FromTop：按钮被甩向下、面板从上方落下。
//   Over(Center) 默认：面板围着按钮；Over(Edge)：从按钮的边起朝外长。
// 尺寸：触发器 h-12 px-5 圆角，15px 500，图标 16，gap 8；面板 w-72 rounded-[26px] p-4，内容 gap-3；
//   Title 16/600；Description 14px leading-relaxed 0.7、紧跟标题（-mt-2）；
//   Close h-10 圆角 px-4 14/600：quiet = current/10（悬停 /15），solid = neutral-900（暗：白），按下 0.97。
// Events: Close 的 on_select（按下即运行并关上浮层）
// Keys: Enter / Space / ↑ / ↓ 打开；打开后 ↑ ↓ 在 Close 按钮间移动，Enter / Space 按下，Esc / Tab 关闭
#pragma once
#include "Popup.h"

namespace lg {

class Popover : public Popup {
public:
    Popover();
    explicit Popover(std::wstring_view text, Icon lead = Icon::None);

    Popover& Text(std::wstring_view text);
    Popover& Lead(Icon icon);
    Popover& FromTop(bool top);
    Popover& Over(PopupOver over);
    Popover& Width(float w);
    Popover& Title(std::wstring_view text);
    Popover& Description(std::wstring_view text);
    Popover& Close(std::wstring_view label, Icon icon = Icon::None, std::function<void()> on_select = {},
                   bool solid = false);
    Popover& Quick(bool quick) {
        Popup::Quick(quick);
        return *this;
    }
    Popover& Under(UnderFn fn) {
        Popup::Under(std::move(fn));
        return *this;
    }
    void Dismiss() { Popup::Close(); }

protected:
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Button;
    }
    std::wstring AutomationName() const override { return trigger_text_; }
};

} // namespace lg
