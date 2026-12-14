// lg/Flyout.h —— 液态玻璃浮出面板：点一下触发按钮，一块磨砂玻璃从按钮里流出来，里面放任意控件。
//   打开   玻璃从触发器的形状流成面板：远边领先（ω19 ζ0.82，略回弹）、近边从按钮下唇跟着（平方缓入），
//          像从按钮里倒出来；内容在后半程淡入并裁在玻璃里。下方放不下时翻到上方，再不行放到侧边
//   打开中 触发按钮保持“选中”的实色玻璃，看得出是谁的面板；焦点进面板（InitialFocus 或第一个可聚焦控件）
//   关闭   Esc、点面板外面、再点触发按钮、或代码 Close()；沿原路流回按钮，焦点回到按钮
//   面板   可选标题（15px semibold）+ Content() 里的任意控件；默认宽 320，内容过高时面板内滚动
// 也可以不用自带按钮：ShowAt(其它控件) 从那个控件流出来（Trigger().Visible(false) 隐藏自带按钮）。
// Events: OnOpened()、OnClosed()
// Keys: 触发按钮 Enter / Space 打开；面板里 Tab 循环，Esc 关；无障碍为 Button + ExpandCollapse
#pragma once
#include "Button.h"
#include "Control.h"
#include <functional>
#include <string>

namespace lg {

class Label;

namespace detail {
class FlyoutPane;
class FlyoutTrigger;
}  // namespace detail

class Flyout : public lg::Panel {
public:
    explicit Flyout(std::wstring_view trigger_text = {});
    ~Flyout() override;

    lg::Button& Trigger() noexcept;                     // 自带的触发按钮（改文字、图标、Tint 都行）
    lg::Column& Content() noexcept;                     // 面板里的控件放这里
    Flyout& Title(std::wstring_view text);              // 空 = 不显示标题
    Flyout& Width(float width);                         // 面板宽（默认 320，至少 180）
    Flyout& InitialFocus(lg::Control& control);         // 打开时先聚焦它（须在 Content 里）
    Flyout& OnOpened(std::function<void()> fn) { opened_ = std::move(fn); return *this; }
    Flyout& OnClosed(std::function<void()> fn) { closed_ = std::move(fn); return *this; }

    void Open();                                        // 从触发按钮流出来
    void ShowAt(lg::Control& anchor);                   // 从任意控件流出来
    void Close();
    void Toggle();
    bool IsOpen() const noexcept;
    lg::Rect PaneBounds() const noexcept;               // 面板当前的绝对矩形（测试 / 定位用）

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;

private:
    friend class detail::FlyoutPane;
    friend class detail::FlyoutTrigger;
    using lg::Panel::Add;
    using lg::Panel::Remove;
    void Closed();                                      // 面板关上（任何途径）后调用

    detail::FlyoutTrigger& trigger_;
    detail::FlyoutPane& pane_;
    std::function<void()> opened_, closed_;
};

}  // namespace lg
