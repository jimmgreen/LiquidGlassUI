// gather_effect.h —— 页面聚拢 / 波纹 D2D 自定义效果（glass-gather.ts）。库内部使用。
// 四个输入：场区页面截图（锐利）与三张预模糊图；输出 = 只在页面被挪动或变软处的那部分截图。
#pragma once
#include <d2d1_3.h>

namespace lg::engine {

// glass-gather.ts 的 GATHER（毫秒 / CSS px）。
struct GatherTune {
    float span = 420.0f, reach = 1.15f;
    float in = 360.0f, release = 220.0f, run = 1100.0f, ramp = 140.0f, ring_in = 120.0f;
    float peek = 0.08f, tight = 28.0f, pull = 0.16f, falloff = 0.45f;
    float haze = 16.0f, crest = 22.0f, trough = 8.0f, wake = 14.0f, split = 2.0f;
};
inline constexpr GatherTune kGather{};

// 与 lg_gather.hlsl 的 cbuffer 一一对应。
struct GatherConstants {
    float a[4];      // res.xy（CSS px），dpr，span
    float b[4];      // O.xy，reach，scale
    float c[4];      // gather，haze，front，width
    float d[4];      // ring，pull，falloff，split
    float wave[4];   // haze，crest，trough，wake
    float keep[4];   // 保留区中心 xy、半尺寸 zw
    float e[4];      // keep_r，场区像素宽，场区像素高，0
    float out[4];    // 输出矩形 l t r b（场区像素）
};
static_assert(sizeof(GatherConstants) == 8 * 16, "cbuffer layout");

// gatherPage 的一帧：t 毫秒处页面收进多少、模糊圈多软、波峰在哪（CSS px）多强。
struct GatherFrame {
    float gather = 0.0f, haze = 0.0f, front = 0.0f, ring = 0.0f;
};
// 返回 false 表示这次聚拢已结束。top0 在收拢段被写入（松开时的深度）。
bool GatherAt(float t_ms, float from, float reach, float& top0, GatherFrame& out) noexcept;
// shownWithin：这一帧离点多远之内可能有东西显示（CSS px，0 = 哪儿都没有）。
float GatherShownWithin(float a, float b, float l, float reach) noexcept;

ID2D1Effect* CreateGatherEffect(ID2D1DeviceContext* dc);
bool SetGatherConstants(ID2D1Effect* effect, const GatherConstants& constants);

} // namespace lg::engine
