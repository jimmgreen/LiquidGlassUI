// lg/Core.h —— 底层名字层：几何、颜色、对齐、文字角色、主题、画笔、文字排版。
// 库与应用一律写 lg::X；名字指向库自己的底层 lg::rt（include/lg/runtime），别名本身零开销。
#pragma once
#include "runtime/Geometry.h"
#include "runtime/Painter.h"
#include "runtime/Text.h"
#include "runtime/Theme.h"
#define LG_BASE ::lg::rt

namespace lg {
// 几何与颜色
using Color = LG_BASE::Color;
using Point = LG_BASE::Point;
using Size = LG_BASE::Size;
using Rect = LG_BASE::Rect;
using Thickness = LG_BASE::Thickness;   // 外边距 / 内边距（左 上 右 下）
// 布局与文字
using Align = LG_BASE::Align;
using MainAlign = LG_BASE::MainAlign;
using CrossAlign = LG_BASE::CrossAlign;
using TextRole = LG_BASE::TextRole;
using TextTypography = LG_BASE::TextTypography;
using TextLayout = LG_BASE::TextLayout;
// 主题与绘制
using Theme = LG_BASE::Theme;
using ThemeOverride = LG_BASE::ThemeOverride;   // 局部改主题尺寸（输入框 / 按钮高度等）
using Painter = LG_BASE::Painter;
}  // namespace lg
