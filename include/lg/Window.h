// lg/Window.h —— 底层名字层：窗口、应用（字体注册）、剪贴板。
// 指向 lg::rt（AppWindow 应用壳：WindowSpec、Root、定时器、快捷键、投递、模态弹出窗口）。
#pragma once
#include "Control.h"
#include "runtime/AppWindow.h"
#include "runtime/Clipboard.h"
#include "runtime/Window.h"

namespace lg {
using Window = rt::AppWindow;
using WindowSpec = rt::WindowSpec;
using Backdrop = rt::Backdrop;
using Frame = rt::Frame;
using UiDispatcher = rt::UiDispatcher;
using PostResult = rt::PostResult;
using App = rt::App;
namespace clipboard {
using rt::clipboard::Text;
}  // namespace clipboard
}  // namespace lg
