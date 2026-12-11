// lg/Material.h —— 液态玻璃材质。三套光学，同一组件可切换：
//   Kit    —— 网站组件库 liquidglass.onemorethink.dev（engine.ts / runtime.ts 光照，组件默认）
//   Pulse  —— D:\pulse 桌面玻璃（Snell 斜面折射、三带色散、双瓣眩光、菲涅耳；MakeGlassDrawPlan 映射）
//   Studio —— Pulse 参考/工作室模式（Liquid Glass Studio STEP 9，LCH 眩光）
// 长度一律 DIP（Studio 的 range 类参数与原工作室一致，为“参考像素”，由 DPI 换算）。
#pragma once
#include "Core.h"
#include <cstdint>

namespace lg {

enum class GlassOptics : uint8_t { Kit, Pulse, Studio };

// 参考库 material：clear（折射 + tint 覆盖）/ tinted（实色玻璃）；
// Regular/Frosted 是 clear 的覆盖率预设（徽章 0.82、滑块静止药丸 1.0）。
enum class MaterialKind : uint8_t { Clear, Regular, Frosted, Tinted, Pulse, Studio };

struct Material {
    GlassOptics optics = GlassOptics::Kit;

    // ---- Kit：网站 GlassButton/GlassLayer 的 props 与 GlassOptics（默认值逐个照抄）----
    float tint = 0.6f;              // clear：覆盖色盖住背景的比例（GlassButton tint 默认 0.6）
    bool tinted = false;            // material="tinted"：实色玻璃，中部是 color，向边缘变薄
    lg::Color color{1.0f, 1.0f, 1.0f, 0.0f};   // 覆盖色/实色；a = 0 → 自动（亮页白、暗页黑）
    float refraction = 1.0f;        // × 边缘弯折（按钮 lerp(44, 37, press) 设计单位）
    float dispersion = 0.12f;       // 色散
    float magnify = 0.0f;           // 中部放大
    float light = 1.0f;             // 边缘光/内阴影/顶部反射/焦散总强度（0..3）
    float shadow = 1.0f;            // × 投影
    float saturation = 1.0f;        // 透过玻璃的饱和度
    float rim = 1.0f, fresnel = 1.0f, inner = 1.0f, reflection = 1.0f, caustic = 1.0f;
    float bevel = 1.0f;             // × 斜面宽度
    float clear_blur = 0.35f;       // 清透玻璃中部模糊（mip 级）
    float clear_blur_edge = 2.2f;   // 清透玻璃边缘模糊（mip 级）
    float frost_lod = 4.0f;         // 宿主磨砂层相当的 mip 级（frostBlur）
    bool cursor_light = true;       // 边缘光向指针倾斜
    lg::Color line{1.0f, 1.0f, 1.0f, 0.0f};    // 可选内描边（a = 强度）
    float outline = 0.0f;   // 外缘黑色细描边强度（网站 outlineAlpha，宽 0.1 CSS px；暗色卡片 0.17；仅 Kit）

    // ---- 宿主磨砂层（所有光学共用）：高斯标准差 = frost_sigma × 0.5 DIP ≈ mip 4 ----
    float frost_sigma = 12.0f;

    // ---- Pulse：GlassCardRequest 默认值 ----
    float thickness = 28.0f;        // 斜面厚度 6..64 DIP
    float ior = 1.52f;              // 折射率
    float pulse_dispersion = 9.0f;  // 色散增益 0..35
    float glare = 0.92f;            // 双瓣眩光 0..1.2
    float glare_angle = -45.0f;     // 主高光方位（度，-45 = 左上）
    float pulse_frost = 0.04f;      // 内部磨砂混合
    float opacity = 60.0f;          // 整卡不透明度百分比（<30 渐隐）
    bool clear_interior = false;    // 内部直通

    // ---- Studio：liquid-glass-studio 默认值（Pulse reference_mode 原样使用）----
    float studio_thickness = 20.0f;
    float studio_ior = 1.4f;        // refFactor
    float studio_dispersion = 7.0f;
    float fresnel_range = 30.0f;
    float fresnel_hardness = 20.0f;
    float fresnel_factor = 20.0f;
    float glare_range = 30.0f;
    float glare_hardness = 20.0f;
    float glare_factor = 90.0f;
    float glare_convergence = 50.0f;
    float glare_opposite = 80.0f;
    float studio_glare_angle = -45.0f;
    float blur_radius = 1.0f;
    bool blur_edge = true;
    lg::Color studio_tint{1.0f, 1.0f, 1.0f, 0.0f};

    static Material Clear() noexcept { return Material{}; }
    static Material Regular() noexcept {
        Material m;
        m.tint = 0.82f;   // GlassBadge 默认
        return m;
    }
    static Material Frosted() noexcept {
        Material m;
        m.tint = 1.0f;    // 全磨砂白药丸（Switch/Slider 静止）
        return m;
    }
    static Material Tinted(lg::Color color) noexcept {
        Material m;
        m.tinted = true;
        m.color = color;
        return m;
    }
    static Material PulseGlass() noexcept {
        Material m;
        m.optics = GlassOptics::Pulse;
        return m;
    }
    static Material StudioGlass() noexcept {
        Material m;
        m.optics = GlassOptics::Studio;
        return m;
    }
    static Material Of(MaterialKind kind) noexcept {
        switch (kind) {
        case MaterialKind::Regular: return Regular();
        case MaterialKind::Frosted: return Frosted();
        case MaterialKind::Tinted: return Tinted(lg::Color{0.196f, 0.569f, 1.0f, 1.0f});
        case MaterialKind::Pulse: return PulseGlass();
        case MaterialKind::Studio: return StudioGlass();
        default: return Clear();
        }
    }
    // 实色玻璃（material="tinted"）。
    Material WithColor(lg::Color c) const noexcept {
        Material m = *this;
        m.tinted = true;
        m.color = c;
        return m;
    }
    Material WithOptics(GlassOptics o) const noexcept {
        Material m = *this;
        m.optics = o;
        return m;
    }
};

// 尺寸档：参考库 size: sm / md / lg / xl = 32 / 40 / 48 / 64 px。
enum class GlassSize : uint8_t { Small, Medium, Large, XLarge };

constexpr float GlassHeight(GlassSize size) noexcept {
    switch (size) {
    case GlassSize::Small: return 32.0f;
    case GlassSize::Large: return 48.0f;
    case GlassSize::XLarge: return 64.0f;
    default: return 40.0f;
    }
}

// 页面配色（tokens.ts）。
namespace tokens {
inline constexpr lg::Color kLightBg{0.871f, 0.875f, 0.886f, 1.0f};     // #dedfe2
inline constexpr lg::Color kLightTrack{0.776f, 0.773f, 0.788f, 1.0f};  // #c6c5c9
inline constexpr lg::Color kDarkBg{0.090f, 0.094f, 0.110f, 1.0f};      // #17181c
inline constexpr lg::Color kDarkTrack{0.204f, 0.208f, 0.231f, 1.0f};   // #34353b
inline constexpr lg::Color kAccent{0.196f, 0.569f, 1.0f, 1.0f};        // #3291FF
inline constexpr lg::Color kKnob{1.0f, 1.0f, 1.0f, 1.0f};
inline constexpr lg::Color kKnobRest{0.914f, 0.922f, 0.937f, 1.0f};    // #e9ebef
}

// 文档站配色（styles.css :root / [data-theme='dark']）。玻璃从最近的不透明底色读页面色，
// 预览都放在 stage 上，所以 surface 取 stage。
enum class Scheme : uint8_t {
    Theme,   // 跟随 LUMEN 主题（默认；主题背景亮度决定明暗）
    Light,
    Dark,
};

struct PageColors {
    bool dark = false;
    lg::Color background;      // 页面底色
    lg::Color foreground;      // 正文
    lg::Color muted;           // 次级底色
    lg::Color muted_fg;        // 次级文字
    lg::Color faint;           // 三级文字
    lg::Color border;          // 细边
    lg::Color border_strong;
    lg::Color stage;           // 预览台（玻璃的页面色）
    lg::Color code;            // 代码底
    lg::Color surface;         // 卡片
    lg::Color ring;            // 焦点环
};

inline constexpr PageColors kLightPage{
    false,
    lg::Color::Hex(0xFBFBFC), lg::Color::Hex(0x0B0B0C), lg::Color::Hex(0xF3F3F5),
    lg::Color::Hex(0x66666E), lg::Color::Hex(0x6E6E75), lg::Color{0.0f, 0.0f, 0.0f, 0.08f},
    lg::Color{0.0f, 0.0f, 0.0f, 0.14f}, lg::Color::Hex(0xECECEE), lg::Color::Hex(0xF6F6F7),
    lg::Color::Hex(0xFFFFFF), lg::Color::Hex(0x2788F5),
};
inline constexpr PageColors kDarkPage{
    true,
    lg::Color::Hex(0x08090A), lg::Color::Hex(0xF4F4F5), lg::Color::Hex(0x131416),
    lg::Color::Hex(0x8E8F98), lg::Color::Hex(0x7C7D85), lg::Color{1.0f, 1.0f, 1.0f, 0.075f},
    lg::Color{1.0f, 1.0f, 1.0f, 0.14f}, lg::Color::Hex(0x121315), lg::Color::Hex(0x0D0E10),
    lg::Color::Hex(0x0D0E10), lg::Color::Hex(0x3291FF),
};

// Tailwind neutral（组件文字用色）。
namespace neutral {
inline constexpr lg::Color k400 = lg::Color::Hex(0xA3A3A3);
inline constexpr lg::Color k500 = lg::Color::Hex(0x737373);
inline constexpr lg::Color k700 = lg::Color::Hex(0x404040);
inline constexpr lg::Color k900 = lg::Color::Hex(0x171717);
}

} // namespace lg
