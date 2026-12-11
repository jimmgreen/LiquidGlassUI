// icons.h —— 库内部：图标几何（SVG 路径 → ID2D1PathGeometry，按工厂缓存）。
#pragma once
#include "lg/Icons.h"
#include <d2d1_1.h>

namespace lg::engine {

// 24×24 视口的几何（失败返回 nullptr）。几何与设备无关，按工厂缓存，工厂变化时整体重建。
ID2D1PathGeometry* IconGeometry(ID2D1Factory* factory, Icon icon);
// 默认描边宽（视口单位）：Hugeicons 1.5，Kit 图标 2。
float IconStroke(Icon icon) noexcept;
// 圆头圆角描边样式（按工厂缓存）。
ID2D1StrokeStyle* IconStrokeStyle(ID2D1Factory* factory);

// 在 dc 上画图标：box 为当前变换下的坐标（DIP），图标按 box 短边缩放并居中。
// stroke ≤ 0 用默认描边；fill = 同时以 currentColor 填充（网站 fill-current）。
void DrawIconOn(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, Icon icon, D2D1_RECT_F box, float stroke,
                bool fill);

} // namespace lg::engine
