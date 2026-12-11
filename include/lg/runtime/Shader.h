// lg/runtime/Shader.h —— 独立底层（第 3 阶段第 8 步）：程序化背景着色器（GPU 像素着色器）。
// 使用方：Painter::DrawShader（立即模式）、Window::Backdrop（窗口背景层，独立合成层）。
// 种类、调色板、形态参数与 LUMEN 的 Shader.h 一一对应，同参数同画面（迁移零改动）。
#pragma once
#include "Geometry.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace lg::rt {

enum class ShaderKind : uint8_t {
    Mist,          // 域扭曲噪声云雾，漂移翻涌
    Glow,          // 径向光晕，呼吸 + 轻微绕行
    DotGrid,       // 点阵，噪声波与自光心扩散的环
    Rays,          // 自 center 扇出的光束
    Flow,          // 流体：大尺度丝绸光带缓慢折叠
    Liquid,        // 液态金属单色版：铬色高光条纹随流场扭动
    MeshGradient,  // 网格渐变：调色板各色斑沿各自轨迹漂移、有机扭曲 + 涡旋混合（Paper Shaders）
    LiquidMetal,   // 液态金属材质：铬条纹 + RGB 色散 + 调色板首色加深叠色（Paper Shaders 全幅模式）
    Saplings,      // 树苗（LiquidGlassUI 自有）：失焦的风中小树苗——奶油花云、天蓝竖带、斜枝小叶、小白花；time = 风，center = 指针光
};

inline constexpr size_t kShaderMaxColors = 8;

// 调色板。count = 0 为单色（tint 光）；count > 0 时：
//   Mist/Glow/DotGrid/Rays/Flow/Liquid 按亮度在 colors[0..count) 间取色（暗 → 亮）；
//   MeshGradient 每个颜色是一个漂移色斑（alpha = 色斑不透明度）；
//   LiquidMetal 取 colors[0] 作颜色加深叠色（alpha = 叠色强度），back 为底色；
//   Saplings：0 天光奶油 1 远景绿 2 天蓝 3 受光叶 4 背光叶 5 花与光（alpha = 强度），center = 指针光（静止 0.5,0.5）。
struct ShaderPalette {
    std::array<Color, kShaderMaxColors> colors{};
    uint8_t count = 0;
    Color back{0.0f, 0.0f, 0.0f, 0.0f};   // LiquidMetal 底色（a = 0 透明）

    static ShaderPalette Of(std::initializer_list<Color> list, Color back = {0.0f, 0.0f, 0.0f, 0.0f}) {
        ShaderPalette p;
        for (const Color& c : list) {
            if (p.count >= kShaderMaxColors) break;
            p.colors[p.count++] = c;
        }
        p.back = back;
        return p;
    }
    // 冷色极光：cyan / indigo / violet / 淡品红。
    static ShaderPalette Aurora() {
        return Of({Color::Hex(0x22D3EE), Color::Hex(0x6366F1), Color::Hex(0xA78BFA), Color::Hex(0xF0ABFC)});
    }
    // 暖色余烬：深紫 / 粉 / 橙 / 淡杏。
    static ShaderPalette Ember() {
        return Of({Color::Hex(0x7C3AED), Color::Hex(0xF472B6), Color::Hex(0xFB923C), Color::Hex(0xFED7AA)});
    }
    bool operator==(const ShaderPalette& o) const noexcept {
        if (count != o.count || !Same(back, o.back)) return false;
        for (uint8_t i = 0; i < count; ++i) {
            if (!Same(colors[i], o.colors[i])) return false;
        }
        return true;
    }

private:
    static bool Same(const Color& a, const Color& b) noexcept { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
};

// Paper 风格形态参数（默认值与 Paper 一致）。仅对应种类读取。
struct ShaderShape {
    float distortion = 0.8f;         // MeshGradient 有机扭曲 0..1
    float swirl = 0.1f;              // MeshGradient 涡旋 0..1
    float repetition = 2.0f;         // LiquidMetal 条纹密度 1..10
    float softness = 0.1f;           // LiquidMetal 过渡柔和度 0..1
    float shift_red = 0.3f;          // LiquidMetal R 通道色散 -1..1（彩色调色板才生效）
    float shift_blue = 0.3f;         // LiquidMetal B 通道色散 -1..1
    float metal_distortion = 0.07f;  // LiquidMetal 条纹噪声扭曲 0..1
    float contour = 0.4f;            // LiquidMetal 边缘扭曲 0..1
    float angle = 70.0f;             // LiquidMetal 条纹方向（度）
    bool operator==(const ShaderShape&) const = default;
};

struct ShaderParams {
    ShaderKind kind = ShaderKind::Mist;
    float time = 0.0f;         // 秒；调用方推进，内部按 3600 s 回绕
    float scale = 1.0f;        // 图案尺度
    float intensity = 1.0f;    // 0..1
    float grain = 0.0f;        // 0..1 胶片颗粒
    float seed = 0.0f;         // 图案偏移
    Point center{0.5f, 0.5f};  // 光心，相对目标矩形 0..1
    Color tint{1.0f, 1.0f, 1.0f, 1.0f};   // 直通色（非预乘）
    ShaderPalette palette{};   // count = 0：单色（tint）
    ShaderShape shape{};
};

// 窗口背景着色层（Window::Backdrop）。独立 DirectComposition 层位于 UI 之下：
// 每帧只重绘这一层，控件树不重绘；按 resolution 缩小渲染，由合成器线性放大。
// 播放：窗口激活时按 max_fps；失去激活（pause_inactive）、最小化、系统"关闭动画"时停在当前帧——
// 停住后没有任何定时器与渲染（零开销），尺寸 / DPI / 参数变化时只补画一帧。
struct ShaderBackdrop {
    bool enabled = false;
    ShaderParams params{};      // 图案（time 为起始时间；播放时在其上累加）
    float speed = 1.0f;         // 时间倍率；0 = 静帧
    float max_fps = 30.0f;      // 1..60
    float resolution = 0.5f;    // 渲染分辨率（相对窗口物理像素）0.25..1
    bool pause_inactive = true; // 窗口失去激活时暂停
    Color base{0.0f, 0.0f, 0.0f, 0.0f};   // 着色层底色（直色；光效类着色器是加在它上面的光）
    bool follow_system_motion = true;     // 系统"显示动画"关闭时停帧（无障碍）；false 仅供测试 / 演示
};

}  // namespace lg::rt
