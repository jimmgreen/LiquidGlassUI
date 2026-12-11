// wave_effect.h —— Sweep 的波 D2D 自定义效果（lg_wave.hlsl）。库内部使用。
#pragma once
#include <d2d1_3.h>

namespace lg::engine {

// 与 lg_wave.hlsl 的 cbuffer 一一对应。
struct WaveConstants {
    float size[4];      // 点宽、点高、k、dpr
    float flip[4];      // flipX、flipY、像素宽、像素高
    float f[20];        // uF[0..18]
    float flags[4];     // content、revealed、lens、same
    float o1[4];        // floor、release、amplitude、lensWidth
    float o2[4];        // aberration、blur、blurAhead、blurBehind
    float o3[4];        // near、palCount、lead、tail
    float o4[4];        // strength、rimWidth、rimSoftness、corner
    float o5[4];        // uneven、pulse、hairW、hairO
    float o6[4];        // hairWhite、round
    float pal[9][4];    // OKLab
    float ahead[4];
    float behind[4];
    float lumps[7][4];
    float out[4];       // 输出矩形 l t r b（像素）
};
static_assert(sizeof(WaveConstants) == 33 * 16, "cbuffer layout");

ID2D1Effect* CreateWaveEffect(ID2D1DeviceContext* dc);
bool SetWaveConstants(ID2D1Effect* effect, const WaveConstants& constants);

} // namespace lg::engine
