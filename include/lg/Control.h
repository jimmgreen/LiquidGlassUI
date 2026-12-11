// lg/Control.h —— 底层名字层：控件树、面板、光标、无障碍角色与模式。
// 指向 lg::rt；派生、重写虚函数、限定调用基类（lg::Panel::Draw）都与原来一致。
#pragma once
#include "Core.h"
#include "runtime/Animate.h"
#include "runtime/Control.h"
#include "runtime/Panel.h"
#include "runtime/ScrollViewer.h"
#include "runtime/Signal.h"

namespace lg {
using Control = LG_BASE::Control;
template <class T>
using WeakRef = LG_BASE::WeakRef<T>;   // 控件弱引用（控件销毁后 Get() 返回空）
template <class D>
using ControlOf = LG_BASE::ControlOf<D>;
using Panel = LG_BASE::Panel;
template <class D>
using PanelOf = LG_BASE::PanelOf<D>;
using StackPanel = LG_BASE::StackPanel;
using Row = LG_BASE::Row;
using Column = LG_BASE::Column;
using ZStack = LG_BASE::ZStack;
using Spacer = LG_BASE::Spacer;
using WrapPanel = LG_BASE::WrapPanel;
using Grid = LG_BASE::Grid;
// 滚动视口（裁切、滚轮、触摸甩动、焦点滚入视野、锚点）；lg::Scroll 在它上面换成玻璃滚动条。
using ScrollViewer = LG_BASE::ScrollViewer;
using ScrollAlignment = LG_BASE::ScrollAlignment;
using CursorShape = LG_BASE::CursorShape;
// 事件订阅令牌（析构即断开）。
using Connection = LG_BASE::Connection;
// 无障碍（UIA）
using AutomationControlType = LG_BASE::AutomationControlType;
using LG_BASE::kPatternInvoke;
using LG_BASE::kPatternRange;
using LG_BASE::kPatternSelection;
using LG_BASE::kPatternToggle;

// 窗口拖动区协议：放进 WindowFrame 的控件若自己有「空白处」（如标签条末尾），实现它。
// 返回 true 的点由系统当标题栏处理（拖动、贴边分屏、双击最大化、右键系统菜单）。p 为窗口 DIP。
class CaptionDragSource {
public:
    virtual bool DragsWindowAt(lg::Point window_dip) const = 0;

protected:
    ~CaptionDragSource() = default;
};
}  // namespace lg
