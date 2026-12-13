// lg/Shader.h —— 底层名字层：程序化背景着色器参数（MeshGradient 等）。
// 指向 lg::rt 的着色器背景。
#pragma once
#include "Core.h"
#include "runtime/Shader.h"

namespace lg {
using ShaderParams = LG_BASE::ShaderParams;
using ShaderPalette = LG_BASE::ShaderPalette;
using ShaderShape = LG_BASE::ShaderShape;
using ShaderKind = LG_BASE::ShaderKind;
using LG_BASE::kShaderMaxColors;
// 工作台背景随明暗主题调整，保证玻璃上的小字号有足够对比度。
inline ShaderParams WorkspaceBackdrop(bool dark = false) {
    ShaderParams p;
    p.kind = ShaderKind::MeshGradient;
    p.palette = dark
        ? ShaderPalette::Of({Color::Hex(0x243E60), Color::Hex(0x302953), Color::Hex(0x101727), Color::Hex(0x103A43)})
        : ShaderPalette::Of({Color::Hex(0xBEDCFB), Color::Hex(0xE8E3FA), Color::Hex(0xEDF5FF), Color::Hex(0xC8F1EC)});
    p.shape.distortion = 0.9f;
    p.shape.swirl = 0.35f;
    return p;
}

// 树苗背景（取值 8，即 lg::rt::ShaderKind::Saplings；常量保留给旧调用点）：一张失焦的“风里的几棵小树苗”——左侧奶油花云、
// 天蓝竖带、斜枝互生小叶、枝间奶油白小花、右侧深绿叶影。time 推进 = 风（枝摆叶颤），center = 指针光
// （配合 GlassHost::BackdropPointer：指针移动才起风、光跟着指针，静止零开销）。
// 调色板：0 天光奶油 1 远景绿 2 天蓝 3 受光叶 4 背光叶 / 叶影 5 花与光（alpha = 各自强度）。
inline constexpr ShaderKind kShaderSaplings = static_cast<ShaderKind>(8);
// 树苗背景的现成参数：浅色 = 白天（奶油、鼠尾草绿、天蓝），深色 = 同一处夜里（青墨、暗绿、月光蓝、暗暖花）。
inline ShaderParams SaplingsBackdrop(bool dark = false) {
    using C = LG_BASE::Color;
    ShaderParams p;
    p.kind = kShaderSaplings;
    p.palette = dark ? ShaderPalette::Of({C::Hex(0x14222A), C::Hex(0x0C1A14), C::Hex(0x24506E, 0.80f), C::Hex(0x4D6B3A, 0.85f),
                                          C::Hex(0x22381F, 0.85f), C::Hex(0xD9C995, 0.28f)})
                     : ShaderPalette::Of({C::Hex(0xF6F3DF), C::Hex(0xB8CFA6), C::Hex(0x9CC6EA, 0.85f), C::Hex(0xB9D27E, 0.92f),
                                          C::Hex(0x7FA765, 0.85f), C::Hex(0xFFFBE8, 0.95f)});
    p.center = {0.5f, 0.5f};
    p.grain = 0.06f;
    p.intensity = 1.0f;
    p.scale = 1.0f;
    p.time = 23.0f;
    return p;
}
// 用 LiquidGlassUI 自己的背景着色器（含树苗等 LG 种类）把 params 画进 r（DIP，跟随当前变换，可先 PushRoundedClip）。
// 用于缩略图 / 背景选择器预览：与 GlassHost::BackdropShader 同参数同画面。效果对象按设备缓存；失败返回 false。
bool PaintShader(Painter& painter, const Rect& r, const ShaderParams& params);
}  // namespace lg
