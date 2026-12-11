// property_test.cpp —— 性质测试：把修过的 bug 和隐含不变式写成「对随机输入都成立」的断言。
// 纯 CPU、无窗口、无 GPU、无 LUMEN：光学核心（lg_optics.hlsli 的 C++ 路径，与 GPU 着色器同一份源码）
// 与 lg/Kit.h（弹簧、橡皮筋、拉拽）。固定种子 xorshift，失败时打印最小复现参数，可重放。
// 不变式的证明 / 反例记录见 docs/invariants.md（编号 I1… 与这里一致）。
#include "lg_optics.hlsli"
#include "lg/Kit.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

using namespace lg::engine::optics;
namespace kit = lg::kit;

namespace {

int g_fail = 0;
int g_props = 0;

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ull) {}
    uint64_t Next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    float U(float lo, float hi) { return lo + (hi - lo) * static_cast<float>((Next() >> 40) * (1.0 / 16777216.0)); }
};

bool Finite(float v) { return std::isfinite(v); }
bool Finite4(float4 c) { return Finite(c.x) && Finite(c.y) && Finite(c.z) && Finite(c.w); }

// 一条性质：cases 个随机样例里第一个反例记下来并打印。
struct Prop {
    const char* name;
    int cases = 0, bad = 0;
    char first[200] = {0};
    explicit Prop(const char* n) : name(n) {}
    void Fail(const char* fmt, double a = 0, double b = 0, double c = 0, double d = 0, double e = 0) {
        if (bad++ == 0) std::snprintf(first, sizeof(first), fmt, a, b, c, d, e);
    }
    ~Prop() {
        ++g_props;
        std::printf("%s  %-58s  %d cases%s%s\n", bad ? "FAIL" : "PASS", name, cases, bad ? "  first: " : "", first);
        if (bad) ++g_fail;
    }
};

struct Geo {
    float w, h, r, bezel;
};
Geo RandomGeo(Rng& g) {
    Geo o{};
    o.w = g.U(24.0f, 420.0f);
    o.h = g.U(20.0f, 220.0f);
    o.r = g.U(0.0f, 0.5f * std::fmin(o.w, o.h));
    o.bezel = g.U(1.0f, std::fmax(1.5f, 0.5f * std::fmin(o.w, o.h)));
    return o;
}

float4 ShadeGeo(const Geo& q, float x, float y, float dark, float frost, float disp, float2& off, int& taps) {
    off = float2(0.0f, 0.0f);
    taps = 0;
    auto sample = [&](float2 o, float) {
        off = o;
        ++taps;
        return float4(0.5f, 0.45f, 0.4f, 1.0f);
    };
    return LgShadePixel(float2(x, y), float4(0.0f, 0.0f, q.w, q.h), float4(q.r, q.bezel, 1.5f, 44.0f),
                        float4(disp, frost, -2.356f, 48.0f), float4(0.85f, 0.9f, 0.0f, 1.5f),
                        float4(26.0f, 18.0f, dark, 24.0f), float4(0.0f, 0.55f, 1.0f, 1.0f),
                        float4(1.0f, 0.05f, 1.0f, 0.65f), float4(q.r, 0.0f, 0.0f, 0.0f), float4(0.0f), float4(0.0f),
                        float4(0.0f), float4(0.0f), sample);
}

// 独立实现：超椭圆（n=4 角）圆角矩形的「在内部」判定，用来核对 SDF 的符号。
bool InsideSquircle(float px, float py, float hw, float hh, float r) {
    r = std::fmin(std::fmax(r, 0.5f), std::fmax(std::fmin(hw, hh), 0.5f));
    const float qx = std::fabs(px) - (hw - r), qy = std::fabs(py) - (hh - r);
    if (qx > 0.0f && qy > 0.0f) {
        const float a = qx / r, b = qy / r;
        return a * a * a * a + b * b * b * b < 1.0f;
    }
    return std::fabs(px) < hw && std::fabs(py) < hh;
}

}  // namespace

int main() {
    Rng g(0x4C47u);   // 'LG'

    // ---------------- 光学核心 ----------------
    {   // B1：pow(负数) 出 NaN（lg_pow 夹底之前，边缘带外侧出现黑点 / 整块玻璃消失）。
        Prop p("B1 optics: every pixel finite, alpha in [0,1]");
        for (int i = 0; i < 20000; ++i) {
            const Geo q = RandomGeo(g);
            const float x = g.U(-40.0f, q.w + 40.0f), y = g.U(-40.0f, q.h + 40.0f);
            float2 off;
            int taps;
            const float4 c = ShadeGeo(q, x, y, g.U(0, 1) < 0.5f ? 0.0f : 1.0f, g.U(0, 1), g.U(0, 2), off, taps);
            ++p.cases;
            if (!Finite4(c) || c.w < -1e-5f || c.w > 1.0f + 1e-4f || !Finite(off.x) || !Finite(off.y))
                p.Fail("w=%.1f h=%.1f r=%.1f x=%.2f y=%.2f", q.w, q.h, q.r, x, y);
        }
    }
    {   // B2：外部透明（无投影参数时，形状外 2px 以上不出任何像素）。
        Prop p("B2 optics: outside the shape (sd > 2px) is transparent");
        for (int i = 0; i < 20000; ++i) {
            const Geo q = RandomGeo(g);
            const float x = g.U(-40.0f, q.w + 40.0f), y = g.U(-40.0f, q.h + 40.0f);
            const float sd = LgSdSuperRoundRect(float2(x - q.w * 0.5f, y - q.h * 0.5f), float2(q.w * 0.5f, q.h * 0.5f), q.r);
            if (sd <= 2.0f) continue;
            float2 off;
            int taps;
            const float4 c = ShadeGeo(q, x, y, 0.0f, 0.5f, 1.0f, off, taps);
            ++p.cases;
            if (c.w > 1e-4f) p.Fail("w=%.1f h=%.1f r=%.1f x=%.2f y=%.2f", q.w, q.h, q.r, x, y);
        }
    }
    {   // B3：边缘带内侧接缝（C1）——折射系数在内边界处为 0 且斜率为 0；内部恒为 0；非负、单调。
        Prop p("B3 snell: f>=0, f=0 inside, C1 at inner edge, monotone");
        for (int i = 0; i < 20000; ++i) {
            const float bezel = g.U(1.0f, 60.0f), ior = g.U(1.0f, 2.4f);
            const float a = g.U(-10.0f, bezel * 1.5f), b = a + g.U(0.0f, 5.0f);
            const float fa = LgSnellRefractionFactor(a, bezel, ior), fb = LgSnellRefractionFactor(b, bezel, ior);
            ++p.cases;
            if (!Finite(fa) || fa < 0.0f) p.Fail("negative/NaN bezel=%.2f ior=%.3f inner=%.3f", bezel, ior, a);
            if (b >= bezel && fb != 0.0f) p.Fail("inside not zero bezel=%.2f inner=%.3f f=%.6f", bezel, b, fb);
            if (fb > fa + 1e-6f) p.Fail("not monotone bezel=%.2f a=%.3f b=%.3f", bezel, a, b);
            const float eps = bezel * 1e-3f;   // 内边界一侧：f(bezel-eps)/eps → 0
            const float slope = LgSnellRefractionFactor(bezel - eps, bezel, ior) / eps;
            if (slope > 0.02f / std::fmax(bezel, 1.0f) + 1e-4f) p.Fail("kink at inner edge bezel=%.2f slope=%.6f", bezel, slope);
        }
    }
    {   // I1：SDF 符号与独立的超椭圆判定一致。
        Prop p("I1 sdf: sign matches an independent squircle inside-test");
        for (int i = 0; i < 40000; ++i) {
            const Geo q = RandomGeo(g);
            const float x = g.U(-q.w, q.w), y = g.U(-q.h, q.h);
            const float sd = LgSdSuperRoundRect(float2(x, y), float2(q.w * 0.5f, q.h * 0.5f), q.r);
            if (std::fabs(sd) < 1e-3f) continue;   // 边界上不判
            ++p.cases;
            if ((sd < 0.0f) != InsideSquircle(x, y, q.w * 0.5f, q.h * 0.5f, q.r))
                p.Fail("w=%.1f h=%.1f r=%.2f x=%.3f y=%.3f", q.w, q.h, q.r, x, y);
        }
    }
    {   // I2：SDF 1-Lipschitz（|sd(p)-sd(q)| <= |p-q|）⇒ |sd| 不超过到边界的真实距离（保守，不会把外面算成里面）。
        Prop p("I2 sdf: 1-Lipschitz (conservative distance bound)");
        for (int i = 0; i < 40000; ++i) {
            const Geo q = RandomGeo(g);
            const float2 h(q.w * 0.5f, q.h * 0.5f);
            const float x = g.U(-q.w, q.w), y = g.U(-q.h, q.h);
            const float dx = g.U(-3.0f, 3.0f), dy = g.U(-3.0f, 3.0f);
            const float a = LgSdSuperRoundRect(float2(x, y), h, q.r), b = LgSdSuperRoundRect(float2(x + dx, y + dy), h, q.r);
            ++p.cases;
            if (std::fabs(a - b) > std::hypot(dx, dy) * 1.001f + 1e-3f)
                p.Fail("w=%.1f h=%.1f r=%.2f x=%.3f y=%.3f", q.w, q.h, q.r, x, y);
        }
    }
    {   // I3（反例记录）：注释曾称「精确」SDF——角区沿对角线外侧只有真实距离的 2^(1/4)/2^(1/2) ≈ 0.84 倍。
        Prop p("I3 sdf: NOT exact in corners (documented counterexample)");
        const float r = 40.0f, t = 200.0f;   // 宽高 400x400，角半径 40，对角线外 t
        const float2 h(200.0f, 200.0f);
        const float c = 200.0f - r;
        const float sd = LgSdSuperRoundRect(float2(c + t, c + t), h, r);
        const float exact = std::sqrt(2.0f) * (t - r * std::pow(0.5f, 0.25f));   // 到 L4 圆弧的欧氏距离（对角线对称）
        ++p.cases;
        if (!(sd < exact * 0.9f && sd > 0.0f)) p.Fail("sd=%.3f exact=%.3f", sd, exact);
        std::printf("INFO  corner diagonal: sd=%.2f exact=%.2f ratio=%.3f\n", sd, exact, sd / exact);
    }
    {   // I4：smooth-min：<= min，>= min-k/4，对称，|a-b|>=k 时等于 min。
        Prop p("I4 smooth-min: bounds, symmetry, exact when far apart");
        for (int i = 0; i < 40000; ++i) {
            const float a = g.U(-100, 100), b = g.U(-100, 100), k = g.U(0.0f, 40.0f);
            const float m = LgSmoothMin(a, b, k), n = LgSmoothMin(b, a, k), mn = std::fmin(a, b);
            ++p.cases;
            if (m > mn + 1e-5f || m < mn - k * 0.25f - 1e-4f || std::fabs(m - n) > 1e-5f ||
                (std::fabs(a - b) >= k && std::fabs(m - mn) > 1e-5f))
                p.Fail("a=%.3f b=%.3f k=%.3f m=%.4f", a, b, k, m);
        }
    }
    {   // B4：融合桥不双重混合——两块玻璃互为邻居时，任一点恰好一块拥有。
        //     含退化情形：两块完全重合（修复前两块都放弃 → 整块消失）。
        Prop p("B4 fusion: every pixel owned by exactly one glass");
        for (int i = 0; i < 40000; ++i) {
            const bool same = (i % 50) == 0;
            const float2 ca(g.U(0, 300), g.U(0, 200)), ha(g.U(10, 120), g.U(10, 60));
            const float2 cb = same ? ca : float2(ca.x + g.U(-150, 150), ca.y + g.U(-80, 80));
            const float2 hb = same ? ha : float2(g.U(10, 120), g.U(10, 60));
            const float ra = g.U(0, std::fmin(ha.x, ha.y)), rb = same ? ra : g.U(0, std::fmin(hb.x, hb.y));
            const float2 pt(g.U(-100, 400), g.U(-100, 300));
            float sa, sb;
            bool oa, ob;
            LgEvalFusedSdf(pt, ca, ha, ra, 1, 12.0f, float4(cb.x, cb.y, hb.x, hb.y), float4(0), float4(0), float4(0),
                           float4(rb, 0, 0, 0), sa, oa);
            LgEvalFusedSdf(pt, cb, hb, rb, 1, 12.0f, float4(ca.x, ca.y, ha.x, ha.y), float4(0), float4(0), float4(0),
                           float4(ra, 0, 0, 0), sb, ob);
            ++p.cases;
            if (same ? !(oa && ob) : (oa == ob)) p.Fail("same=%.0f ax=%.2f ay=%.2f px=%.2f py=%.2f", same, ca.x, ca.y, pt.x, pt.y);
        }
    }
    {   // I5：法线单位长度、有限（任意点，含正中心与角心）。
        Prop p("I5 normal: unit length and finite everywhere");
        for (int i = 0; i < 40000; ++i) {
            const Geo q = RandomGeo(g);
            const float x = (i % 97 == 0) ? 0.0f : g.U(-q.w, q.w), y = (i % 97 == 0) ? 0.0f : g.U(-q.h, q.h);
            const float2 n = LgGradSuperRoundRectSmooth(float2(x, y), float2(q.w * 0.5f, q.h * 0.5f), q.r, q.bezel);
            ++p.cases;
            if (!Finite(n.x) || !Finite(n.y) || std::fabs(std::hypot(n.x, n.y) - 1.0f) > 1e-3f)
                p.Fail("w=%.1f h=%.1f r=%.2f x=%.3f y=%.3f", q.w, q.h, q.r, x, y);
        }
    }

    // ---------------- 弹簧 / 拉拽（lg/Kit.h）----------------
    const kit::SpringParam used[] = {kit::kPress, kit::kHoverX, kit::kHoverY, kit::kSlide, kit::kDrag,
                                     kit::kLight.rise, kit::kLight.fade, kit::kPull.release};
    {   // I6：解析解 ⇒ 半群：Step(dt) 与两次 Step(dt/2) 相同（帧率无关）。
        Prop p("I6 spring: Step(dt) == Step(dt/2)^2 (frame-rate independent)");
        for (int i = 0; i < 40000; ++i) {
            const kit::SpringParam sp{g.U(2.0f, 60.0f), g.U(0.05f, 1.6f)};
            const float target = g.U(-500, 500), dt = g.U(0.001f, 0.1f);
            kit::Spring a{target + g.U(-300, 300), g.U(-2000, 2000)};
            if (std::fabs(a.x - target) < 2.0f) continue;   // 远离吸附阈值
            kit::Spring b = a;
            a.Step(target, sp, dt);
            b.Step(target, sp, dt * 0.5f);
            b.Step(target, sp, dt * 0.5f);
            const float scale = std::fmax(1.0f, std::fabs(target)) + std::fabs(a.v) * dt;
            ++p.cases;
            if (std::fabs(a.x - b.x) > 2e-3f * scale) p.Fail("w=%.2f z=%.3f dt=%.4f dx=%.5f", sp.omega, sp.zeta, dt, a.x - b.x);
        }
    }
    {   // I7：零静止开销——库里用到的每组弹簧，从任意状态出发都在有限帧内停下（60/144 Hz、卡顿 250ms 都算），
        //     停下后 Step 永远返回 false 且不再改变 x。
        Prop p("I7 spring: every used spring settles, then stays at rest");
        for (int i = 0; i < 4000; ++i) {
            const kit::SpringParam sp = used[i % (sizeof(used) / sizeof(used[0]))];
            const float dts[] = {1.0f / 60.0f, 1.0f / 144.0f, 0.25f};
            const float dt = dts[(i / 8) % 3];
            const float target = g.U(-800, 800);
            kit::Spring s{target + g.U(-800, 800), g.U(-4000, 4000)};
            int frames = 0;
            while (s.Step(target, sp, dt) && frames < 20000) ++frames;
            bool rest = frames < 20000;
            for (int k = 0; k < 100 && rest; ++k) rest = !s.Step(target, sp, dt) && s.x == target && s.v == 0.0f;
            ++p.cases;
            if (!rest || frames * dt > 6.0f) p.Fail("w=%.2f z=%.3f dt=%.4f frames=%.0f", sp.omega, sp.zeta, dt, frames);
        }
    }
    {   // I8：弹簧不发散——衰减包络：|x-target| 不超过初始能量对应的振幅。
        Prop p("I8 spring: displacement stays inside the decay envelope");
        for (int i = 0; i < 20000; ++i) {
            const kit::SpringParam sp{g.U(2.0f, 60.0f), g.U(0.05f, 0.99f)};
            const float target = g.U(-100, 100), d0 = g.U(-300, 300), v0 = g.U(-3000, 3000);
            kit::Spring s{target + d0, v0};
            const float wd = sp.omega * std::sqrt(1.0f - sp.zeta * sp.zeta);
            const float amp = std::hypot(d0, (v0 + sp.zeta * sp.omega * d0) / wd);
            float t = 0.0f;
            bool ok = true;
            for (int k = 0; k < 600 && ok; ++k) {
                s.Step(target, sp, 1.0f / 120.0f);
                t += 1.0f / 120.0f;
                ok = Finite(s.x) && std::fabs(s.x - target) <= amp * std::exp(-sp.zeta * sp.omega * t) * 1.001f + 1e-3f;
            }
            ++p.cases;
            if (!ok) p.Fail("w=%.2f z=%.3f d0=%.2f v0=%.2f t=%.3f", sp.omega, sp.zeta, d0, v0, t);
        }
    }
    {   // I9：橡皮筋：奇函数、严格有界（|f| < limit）、单调、0 处斜率 = resistance 且 |f| <= resistance·|x|。
        Prop p("I9 rubber-band: odd, bounded, monotone, sub-linear");
        for (int i = 0; i < 40000; ++i) {
            const float limit = g.U(0.5f, 50.0f), res = g.U(0.05f, 1.0f);
            const float a = g.U(-500, 500), b = a + g.U(0.0f, 20.0f);
            const float fa = kit::RubberBand(a, limit, res), fb = kit::RubberBand(b, limit, res);
            ++p.cases;
            if (std::fabs(fa + kit::RubberBand(-a, limit, res)) > 1e-4f || std::fabs(fa) >= limit || fb < fa - 1e-5f ||
                std::fabs(fa) > res * std::fabs(a) + 1e-4f)
                p.Fail("limit=%.3f res=%.3f a=%.3f fa=%.4f", limit, res, a, fa);
        }
        ++p.cases;
        if (kit::RubberBand(5.0f, 0.0f) != 0.0f || kit::RubberBand(5.0f, -1.0f) != 0.0f) p.Fail("limit<=0 not zero");
    }
    {   // B5：Smooth(e0 == e1) 曾是 0/0 = NaN（透明度 / 位置被 NaN 污染后整块不画）。现在退化为阶跃。
        Prop p("B5 smoothstep: finite, in [0,1], monotone, step when e0==e1");
        for (int i = 0; i < 40000; ++i) {
            const float e0 = g.U(-50, 50), e1 = (i % 10 == 0) ? e0 : e0 + g.U(0.001f, 80.0f);
            const float x = g.U(-100, 100), y = x + g.U(0.0f, 10.0f);
            const float a = kit::Smooth(e0, e1, x), b = kit::Smooth(e0, e1, y);
            ++p.cases;
            if (!Finite(a) || a < 0.0f || a > 1.0f || b < a - 1e-6f) p.Fail("e0=%.3f e1=%.3f x=%.3f a=%.4f", e0, e1, x, a);
        }
        for (float e : {-3.0f, 0.0f, 0.5f, 12.0f}) {   // 恰好落在重合的端点上：原来 0/0
            const float v = kit::Smooth(e, e, e);
            ++p.cases;
            if (!Finite(v) || v < 0.0f || v > 1.0f) p.Fail("e0=e1=x=%.3f -> %.4f", e, v);
        }
    }
    {   // I10：拉拽：伸缩比有限、为正、受 stretch_max 限制；面积 sx·sy >= 1（注释原称「面积守恒」，见 I11）。
        Prop p("I10 pull: scale finite, positive, bounded; area >= 1");
        float worst_area = 1.0f;
        for (int i = 0; i < 4000; ++i) {
            kit::PullState ps;
            const float w = g.U(16, 400), h = g.U(16, 120);
            const float ax = g.U(-w / 2, w / 2), ay = g.U(-h / 2, h / 2);
            bool ok = true;
            for (int k = 0; k < 120 && ok; ++k) {
                const bool held = k < 80;
                ps.Step(held, ax + g.U(-300, 300), ay + g.U(-300, 300), ax, ay, w, h, 1.0f / 60.0f);
                const float most = 1.0f + std::fmax(kit::kPull.small_stretch_max, kit::kPull.stretch_max);
                ok = Finite(ps.sx) && Finite(ps.sy) && ps.sx > 0.0f && ps.sy > 0.0f && ps.sx <= most + 1e-4f &&
                     ps.sy <= most + 1e-4f && ps.sx * ps.sy >= 1.0f - 1e-5f;
                worst_area = std::fmax(worst_area, ps.sx * ps.sy);
            }
            ++p.cases;
            if (!ok) p.Fail("w=%.1f h=%.1f sx=%.4f sy=%.4f", w, h, ps.sx, ps.sy);
        }
        std::printf("INFO  pull: max area sx*sy = %.4f (I11: not area-preserving)\n", worst_area);
    }
    {   // I12：库内实际使用的弹簧都欠阻尼但有阻尼（zeta in [0.2, 1]）——FromDuration(s, bounce>=1) 会给出 zeta<=0、永不停（反例记录）。
        Prop p("I12 spring params in use: 0.2 <= zeta <= 1, omega > 0");
        for (const auto& sp : used) {
            ++p.cases;
            if (!(sp.zeta >= 0.2f && sp.zeta <= 1.0f && sp.omega > 0.0f)) p.Fail("w=%.3f z=%.3f", sp.omega, sp.zeta);
        }
        const kit::SpringParam undamped = kit::FromDuration(0.3f, 1.0f);
        kit::Spring s{1.0f, 0.0f};
        int frames = 0;
        while (s.Step(0.0f, undamped, 1.0f / 60.0f) && frames < 100000) ++frames;
        std::printf("INFO  FromDuration(0.3, bounce=1): zeta=%.2f, still moving after %d frames (counterexample)\n",
                    undamped.zeta, frames);
    }

    std::printf("%s (%d properties)\n", g_fail ? "SOME FAILED" : "PROPERTY ALL PASS", g_props);
    return g_fail ? 1 : 0;
}
