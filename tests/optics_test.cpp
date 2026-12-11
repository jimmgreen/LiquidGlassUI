// optics_test.cpp —— 光学核心（lg_optics.hlsli 的 C++ 路径）确定性断言。
// 覆盖：内部不位移、边缘带向内采样、边缘带内侧边界 C1 无缝、外部透明、融合桥归属。
#include "lg_optics.hlsli"
#include <cmath>
#include <cstdio>

using namespace lg::engine::optics;

namespace {

int g_fail = 0;

void Check(bool ok, const char* what, float value) {
    std::printf("%s  %-46s  %.4f\n", ok ? "PASS" : "FAIL", what, value);
    if (!ok) ++g_fail;
}

struct Probe {
    float2 last_off{0.0f, 0.0f};
    int samples = 0;
};

float4 Shade(float x, float y, Probe& probe, float nb_count = 0.0f, float4 nb0 = float4(0.0f)) {
    probe = Probe{};
    auto sample = [&probe](float2 off, float) {
        probe.last_off = off;
        ++probe.samples;
        return float4(0.5f, 0.5f, 0.5f, 1.0f);
    };
    // 卡片 200x100，圆角 30，边缘带 18，IOR 1.5，透镜 44，无色散/磨砂
    return LgShadePixel(float2(x, y), float4(0.0f, 0.0f, 200.0f, 100.0f),
                        float4(30.0f, 18.0f, 1.5f, 44.0f), float4(0.0f, 0.0f, -2.356f, 48.0f),
                        float4(0.85f, 0.9f, 0.0f, 1.5f), float4(26.0f, 18.0f, 1.0f, 24.0f),
                        float4(nb_count, 0.55f, 1.0f, 1.0f), float4(1.0f, 0.05f, 1.0f, 0.65f),
                        float4(30.0f, 0.0f, 0.0f, 0.0f), nb0, float4(0.0f), float4(0.0f),
                        float4(0.0f), sample);
}

// 网站 Kit：按钮 240x60（unit 0.5 px/单位），clear 玻璃，无着色、无阴影
LgKitParams KitButton(float frost, float shadow) {
    LgKitParams K{};
    const float u = 60.0f / 120.0f;
    K.geo = float4(u, 50.4f * u, 0.0f, 0.35f);
    K.bend = float4(44.0f * u, 0.0f, 0.12f, 1.6f);
    K.blur = float4(0.35f, 2.2f, 0.0f, 4.0f);
    K.cover = float4(frost, 0.2f, 1.0f, 1.0f);
    K.fc = float4(0.98f, 0.98f, 0.99f, 0.0f);
    K.fe = float4(0.89f, 0.89f, 0.91f, 0.02f);
    K.light = float4(0.55f, 0.08f, 0.1f, 0.3f);
    K.light2 = float4(0.02f, 1.0f, 0.0f, -0.785f);
    K.shadow = float4(shadow, 34.0f * u, 22.0f * u, 0.0f);
    K.surface = float4(0.87f, 0.87f, 0.89f, 0.0f);
    K.misc = float4(1.0f, 0.0f, 0.0f, 1.0f);
    return K;
}

float4 ShadeKit(float x, float y, Probe& probe, const LgKitParams& K) {
    probe = Probe{};
    auto sample = [&probe](float2 off, float frost) {
        probe.last_off = off;
        ++probe.samples;
        // 竖条纹背景：让色散/折射能被检测到
        return float4(0.5f + 0.0f * frost, 0.5f, 0.5f, 1.0f);
    };
    return LgShadeKit(float2(x, y), float4(0.0f, 0.0f, 240.0f, 60.0f), 30.0f, 0, 12.0f, float4(0.0f),
                      float4(0.0f), float4(0.0f), float4(0.0f), float4(0.0f), 1.0f, K, sample);
}

float4 ShadeStudio(float x, float y, Probe& probe) {
    probe = Probe{};
    auto sample = [&probe](float2 off, float) {
        probe.last_off = off;
        ++probe.samples;
        return float4(0.5f, 0.5f, 0.5f, 1.0f);
    };
    return LgShadeStudio(float2(x, y), float4(0.0f, 0.0f, 200.0f, 100.0f),
                         float4(30.0f, 28.0f, 1.52f, 65.8f), float4(9.0f, 0.0f, -0.785f, 80.0f),
                         float4(0.85f, 0.9f, 0.0f, 1.5f), float4(12.0f, 8.0f, 0.0f, 40.0f),
                         float4(1.0f, 100.0f, 96.0f, 0.0f), float4(1.0f, 1.0f, 1.0f, 1.0f),
                         float4(0.0f, 0.55f, 1.0f, 1.0f), float4(1.0f, 0.05f, 1.0f, 0.65f),
                         float4(30.0f, 0.0f, 0.0f, 0.0f), float4(0.0f), float4(0.0f), float4(0.0f),
                         float4(0.0f), sample);
}

} // namespace

int main() {
    Probe p;
    float4 c = Shade(100.0f, 50.0f, p);
    Check(std::fabs(p.last_off.x) < 1e-4f && std::fabs(p.last_off.y) < 1e-4f,
          "center: no displacement", p.last_off.x);
    Check(c.w > 0.99f, "center: fully covered", c.w);

    c = Shade(2.0f, 50.0f, p);
    Check(p.last_off.x > 8.0f, "left rim: samples inward (+x)", p.last_off.x);
    Check(std::fabs(p.last_off.y) < 1.0f, "left rim: no vertical drift", p.last_off.y);

    c = Shade(100.0f, 2.0f, p);
    Check(p.last_off.y > 8.0f, "top rim: samples inward (+y)", p.last_off.y);

    Shade(17.9f, 50.0f, p);
    Check(std::hypot(p.last_off.x, p.last_off.y) < 0.5f, "inner bezel edge: seamless (C1)",
          std::hypot(p.last_off.x, p.last_off.y));

    c = Shade(-4.0f, 50.0f, p);
    Check(c.w < 1e-4f, "outside: transparent", c.w);

    // 融合：右侧邻居（中心 260,50，半宽 50，半高 50）；缝隙 200..210 里靠近自身的一半归自身
    const float4 nb(260.0f, 50.0f, 50.0f, 50.0f);
    c = Shade(203.0f, 50.0f, p, 1.0f, nb);
    Check(c.w > 0.5f, "fusion: bridge pixel owned by self", c.w);
    c = Shade(207.0f, 50.0f, p, 1.0f, nb);
    Check(c.w < 1e-4f, "fusion: far half owned by neighbor", c.w);

    // ---- 网站 Kit（engine.ts 光照）----
    const LgKitParams kb = KitButton(0.0f, 0.0f);
    c = ShadeKit(120.0f, 30.0f, p, kb);
    Check(std::hypot(p.last_off.x, p.last_off.y) < 0.05f, "kit center: no bend", std::hypot(p.last_off.x, p.last_off.y));
    Check(c.w > 0.99f && p.samples == 3, "kit center: covered, 3 dispersion taps", (float)p.samples);
    c = ShadeKit(1.5f, 30.0f, p, kb);
    Check(p.last_off.x > 5.0f, "kit left rim: bends inward (+x)", p.last_off.x);
    c = ShadeKit(120.0f, 1.5f, p, kb);
    Check(p.last_off.y > 5.0f, "kit top rim: bends inward (+y)", p.last_off.y);
    {
        Probe q;
        const float4 rim = ShadeKit(239.0f, 30.0f, q, kb);   // 右侧：studio 光最亮
        const float4 mid = ShadeKit(120.0f, 40.0f, q, kb);
        Check(rim.x > mid.x, "kit right rim brighter than body", rim.x - mid.x);
        const float4 top = ShadeKit(120.0f, 8.0f, q, kb);    // 顶部反射压暗
        Check(top.x < mid.x, "kit top reflection darkens top", mid.x - top.x);
    }
    c = ShadeKit(120.0f, -20.0f, p, kb);
    Check(c.w < 1e-4f, "kit outside, no shadow: transparent", c.w);
    {
        const LgKitParams ks = KitButton(0.6f, 0.12f);
        Probe q;
        const float4 below = ShadeKit(120.0f, 66.0f, q, ks);
        Check(below.w > 0.01f && below.x == 0.0f, "kit shadow below glass", below.w);
        const float4 above = ShadeKit(120.0f, -6.0f, q, ks);
        Check(below.w > above.w, "kit shadow heavier below than above", below.w - above.w);
        const float4 tinted = ShadeKit(120.0f, 30.0f, q, ks);
        Check(tinted.x > 0.75f, "kit tint 0.6 whitens body", tinted.x);
    }
    {
        // 输入区外的采样是透明的（窗口边 / 内容层边 / 分块边）：缺的那一路不能读成黑——只缺红会闪青色。
        auto edge = [](float2 off, float) {
            const bool out = std::hypot(off.x, off.y) > 19.8f;   // 绿 19.4、红 20.2：只有偏得最远的红一路出界
            return out ? float4(0.0f) : float4(0.5f, 0.5f, 0.5f, 1.0f);
        };
        const float4 z(0.0f);
        const float4 rim = LgShadeKit(float2(1.5f, 30.0f), float4(0.0f, 0.0f, 240.0f, 60.0f), 30.0f, 0, 12.0f, z, z, z, z, z,
                                      1.0f, kb, edge);
        Check(std::fabs(rim.x - rim.y) < 0.02f && std::fabs(rim.z - rim.y) < 0.05f, "kit taps outside input: no cyan",
              rim.y - rim.x);
    }
    {
        // 融合颈部（GlassPopup 的桥）：触发器 240x60 在上，面板中心 (120, 110) 半宽 120 半高 30，缝隙 60..80。
        // 融合半径 50（> 2 × 缝隙）时缝隙中线被桥连上；颈部在 x = 120、宽 48 时，中间仍连着，两侧的桥收细到断开。
        const float4 panel(120.0f, 110.0f, 120.0f, 30.0f);
        const float2 c0(120.0f, 30.0f), h0(120.0f, 30.0f);
        const float4 z(0.0f);
        const float flat_mid = LgKitShape(float2(30.0f, 70.0f), c0, h0, 30.0f, 1, 50.0f, panel, z, z, z, float4(30.0f, 0, 0, 0), float2(0.0f, 0.0f));
        const float neck_mid = LgKitShape(float2(120.0f, 70.0f), c0, h0, 30.0f, 1, 50.0f, panel, z, z, z, float4(30.0f, 0, 0, 0), float2(120.0f, 48.0f));
        const float neck_side = LgKitShape(float2(30.0f, 70.0f), c0, h0, 30.0f, 1, 50.0f, panel, z, z, z, float4(30.0f, 0, 0, 0), float2(120.0f, 48.0f));
        Check(flat_mid < 0.0f, "kit fuse: flat softness bridges the gap", flat_mid);
        Check(neck_mid < 0.0f, "kit neck: joined at the neck", neck_mid);
        Check(neck_side > 0.0f, "kit neck: thins apart beside the neck", neck_side);
    }
    // ---- Pulse 工作室 ----
    c = ShadeStudio(100.0f, 50.0f, p);
    Check(c.w > 0.99f, "studio center: covered", c.w);
    c = ShadeStudio(-6.0f, 50.0f, p);
    Check(c.w < 1e-4f, "studio outside: transparent", c.w);

    std::printf(g_fail == 0 ? "ALL PASS\n" : "FAILED %d\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
