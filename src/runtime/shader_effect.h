// shader_effect.h —— 库内部：运行程序化背景着色器（shaders/lg_backdrop.hlsl）的 Direct2D 零输入自定义效果。
// lg_runtime 与 liquidglass 引擎（GlassHost 背景源）共用；不含 LUMEN。
#pragma once
#include <d2d1_3.h>

namespace lg::rt {

struct ShaderParams;

// 与 lg_backdrop.hlsl 的 cbuffer 布局一致（16 字节行）。
struct ShaderConstants {
    float size[2];
    float time;
    float kind;
    float scale;
    float intensity;
    float grain;
    float seed;
    float center[2];
    float dpi;
    float color_count;
    float tint[4];
    float back[4];
    float distortion;
    float swirl;
    float shift_red;
    float shift_blue;
    float repetition;
    float softness;
    float contour;
    float angle;
    float metal_distortion;
    float pad[3];
    float colors[8][4];
};
static_assert(sizeof(ShaderConstants) == 256, "cbuffer layout");

// 在 dc 上建效果（首次用时向该 dc 的工厂注册效果类）。设备跑不了（如 9.x 特性级）返回 nullptr，调用方回退。
ID2D1Effect* CreateShaderEffect(ID2D1DeviceContext* dc);
// 写常量。
bool SetShaderConstants(ID2D1Effect* effect, const ShaderConstants& constants);
// 参数 → 常量（夹取、时间回绕）。w / h 为输出物理像素，dpi 为物理像素 / DIP。
void FillShaderConstants(ShaderConstants& c, const ShaderParams& params, float w, float h, float dpi, float time);

}  // namespace lg::rt
