// lg_gather.hlsl —— 页面聚拢 / 波纹（glass-gather.ts 的 FRAGMENT 逐行移植，ps_4_0）
// 页面先被吸向一点（近处读得更远 → 往里收），四周一圈模糊；松开后一道波峰从该点向外跑，
// 波峰把页面往外推、后面较弱的波谷往回拉，表面起伏后归平；波峰处读色分开（RGB 分离）。
// 坐标与网站一致用 CSS px（DIP）；只在位移 + 模糊 ≥ 0.2 px 处输出（其余透明，下面就是活页面）。
// 输入 0..3：场区页面截图 —— 锐利、σ≈1.44 / 2.9 / 8.1 px 高斯（代替网站纹理 mip 的 lod 0 / 2 / 3 / 4.5）。
// GLSL 的 near/far 在 MSVC 是宏，这里改名 nearf。

#define D2D_INPUT_COUNT 4
#define D2D_INPUT0_COMPLEX
#define D2D_INPUT1_COMPLEX
#define D2D_INPUT2_COMPLEX
#define D2D_INPUT3_COMPLEX
#define D2D_REQUIRES_SCENE_POSITION
#include "d2d1effecthelpers.hlsli"

cbuffer Constants : register(b0) {
    float4 c_a;     // uRes.xy（场区 CSS px），uDpr，uSpan
    float4 c_b;     // uO.xy（点，相对场区左上 CSS px），uReach，uScale
    float4 c_c;     // uGather，uHaze，uFront，uWidth
    float4 c_d;     // uRing，uLean.x（pull），uLean.y（falloff），uSplit
    float4 c_wave;  // uWave：haze，crest，trough，wake（CSS px）
    float4 c_keep;  // uKeep：中心 xy、半尺寸 zw（CSS px；z = 0 表示没有）
    float4 c_e;     // uKeepR，场区像素宽，场区像素高，未用
    float4 c_out;   // 输出矩形 l t r b（场区像素，仅 C++ 侧使用）
};

static float2 g_scene;

#define LG_TAP(n, px) InputTexture##n.SampleLevel(InputSampler##n, \
    D2DGetInputCoordinate(n).xy + ((px) - g_scene) * D2DGetInputCoordinate(n).zw, 0.0)

// textureLod(uPage, clamp(p / uRes, 0, 1), lod)：lod 在四张预模糊图之间线性插值。
float4 Page(float2 p, float lod) {
    float2 px = clamp(p * c_a.z, float2(0.5, 0.5), c_e.yz - 0.5);
    float4 res = float4(0.0, 0.0, 0.0, 0.0);
    if (lod <= 0.001) res = LG_TAP(0, px);
    else if (lod < 2.0) res = lerp(LG_TAP(0, px), LG_TAP(1, px), lod * 0.5);
    else if (lod < 3.0) res = lerp(LG_TAP(1, px), LG_TAP(2, px), lod - 2.0);
    else if (lod < 4.5) res = lerp(LG_TAP(2, px), LG_TAP(3, px), (lod - 3.0) / 1.5);
    else res = LG_TAP(3, px);
    return res;
}

float4 Soft(float2 p, float r) {
    float4 acc = float4(0.0, 0.0, 0.0, 0.0);
    if (r < 0.4) {
        acc = Page(p, 0.0);
    } else {
        float lod = max(0.0, log2(r * c_a.z / 5.0));
        acc = Page(p, lod);
        [loop] for (int i = 1; i < 16; i++) {
            float fi = float(i);
            float a = fi * 2.39996;
            acc += Page(p + float2(cos(a), sin(a)) * sqrt(fi / 16.0) * r, lod);
        }
        acc /= 16.0;
    }
    return acc;
}

float Sq(float x) { return x * x; }

D2D_PS_ENTRY(main) {
    g_scene = D2DGetScenePosition().xy;
    float2 res = c_a.xy;
    float dpr = c_a.z;
    float span = c_a.w;
    float2 O = c_b.xy;
    float reach = c_b.z;
    float scale = c_b.w;
    float gather = c_c.x, haze = c_c.y, front = c_c.z, width = c_c.w;
    float ring = c_d.x;
    float2 lean = c_d.yz;
    float splitPx = c_d.w;

    float2 px = g_scene / dpr;
    float2 d = px - O;
    float dist = length(d);
    float2 dir = dist > 0.001 ? d / dist : float2(0.0, 0.0);
    // 场区到此为止：再往外不动，露出页面本身。
    float within = 1.0 - smoothstep(0.6 * reach, reach, dist);

    // 聚拢：近处读得更远，页面被吸向该点；模糊绕成一圈（该点将有东西立起来）。
    float nearf = exp(-dist / (lean.y * span));
    float2 move = d * gather * lean.x * nearf;
    float blur = haze * c_wave.x * scale * nearf * nearf * smoothstep(48.0, 48.0 + 0.22 * span, dist);

    // 波峰推、波谷拉，从点向外各向同性地跑。
    float u = (dist - front) / width;
    float crest = exp(-u * u);
    float trough = exp(-Sq((u + 2.6) / 1.4));
    move -= dir * (crest * c_wave.y - trough * c_wave.z) * ring * scale;
    // 波峰稍后最重，前方很快淡出，后方拖得更长。
    blur += c_wave.w * scale * ring * exp(-Sq((u * 0.5 + 0.2) / 0.9));

    move *= within;
    blur *= within;

    // 只在和下方页面不同的地方显示。
    float shown = smoothstep(0.2, 1.2, length(move) + blur);
    // 保留区（被按下的东西）原样露出，页面绕着它收。
    if (c_keep.z > 0.0) {
        float2 q = abs(px - c_keep.xy) - c_keep.zw + c_e.x;
        shown *= smoothstep(-0.5, 0.5, length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - c_e.x);
    }
    if (shown <= 0.0) return float4(0.0, 0.0, 0.0, 0.0);

    float2 sp = px + move;
    float4 col = Soft(sp, blur);

    // 波峰两侧一丝色边，和周围一样软。
    float split = crest * ring * splitPx * scale * within;
    if (split > 0.3) {
        float lod = max(0.0, log2(blur * dpr / 5.0));
        col.r = Page(sp + dir * split, lod).r;
        col.b = Page(sp - dir * split, lod).b;
    }

    return col * shown;
}
