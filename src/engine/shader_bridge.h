// shader_bridge.h —— 引擎私有：程序化背景着色器的效果对象与常量缓冲。
// 第 3 阶段第 8 步起用库自己的 D2D 自定义效果（src/runtime/shader_effect，lg_backdrop.hlsl），不再借用 LUMEN 内部源码。
#pragma once
#include "runtime/shader_effect.h"

namespace lg::engine {
using lg::rt::CreateShaderEffect;
using lg::rt::SetShaderConstants;
using lg::rt::ShaderConstants;
}  // namespace lg::engine
