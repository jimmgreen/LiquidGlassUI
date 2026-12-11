// typography.h —— 库内部：覆盖层文字的字体集合（lg::AddFont 注册的文件）。
#pragma once
#include <dwrite.h>
#include <cstdint>
#include <functional>
#include "lg/Core.h"

struct ID2D1DeviceContext;
struct ID2D1SolidColorBrush;

namespace lg::engine {

// 覆盖层字体：返回要用的族名，*collection 为自定义集合（族在其中时）或 nullptr（系统集合）。
// 族名在下一次 AddFont/SetOverlayFontFamily 前有效。
const wchar_t* OverlayFont(IDWriteFactory* factory, IDWriteFontCollection** collection);
// 字体配置代数：变化时调用方须丢弃文字格式与覆盖层缓存。
uint32_t FontGeneration() noexcept;

// 任意内容的真高斯模糊（库内部，控件自绘图标用）：draw(aux, white, x, y, k) 在设备像素里画白色内容——
// 盒左上角为 (x, y)，k = 每 DIP 的像素数；画刷透明度可以变（淡部分照样淡）。key 标识内容（同 key 复用蒙版，
// 内容随参数变时把参数并进 key）。颜色 / 透明度 / 模糊只在贴回时施加一次。不可用时返回 false（调用方自行退回）。
using BlurDrawFn = std::function<void(ID2D1DeviceContext* aux, ID2D1SolidColorBrush* white, float x, float y, float k)>;
bool DrawBlurredCustom(lg::Painter& painter, const lg::Rect& box, lg::Color color, float blur, uint64_t key,
                       const BlurDrawFn& draw);

} // namespace lg::engine
