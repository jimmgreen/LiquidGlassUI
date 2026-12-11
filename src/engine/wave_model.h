// wave_model.h —— Sweep 的波（glass-wave-model.ts，取自 Jakub Antalik 的 Distortion Waves 0.1.0，MIT）：
// 波前、颜色、四边、光点在每一时刻的位置，全是一个进度数的纯函数。逐行移植，数值不要改。
// 长度单位是“点”（网站 CSS px ÷ k，k 按屏幕面积相对 393×852 的手机缩放），时间单位秒。库内部使用。
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace lg::engine::wave {

using Rgb = std::array<float, 3>;   // 0..255

enum class WaveType : uint8_t { Vertical, Horizontal, Center };

struct Palette {
    std::vector<Rgb> colors;
    Rgb ahead{}, behind{};
};

struct WaveStyle {
    WaveType type = WaveType::Vertical;
    // 时间
    float anticipation = 0.5f, travel = 2.28f, launch_gap = 0.0f, linger = -0.35f, rim_fade = 3.03f, return_speed = 1.45f;
    // 引力
    float pull = 24.0f, inhale = 56.0f, gather_glow = 0.33f, gather_dots = 1.0f;
    // 鼓起
    float amplitude = 34.0f, lens_width = 150.0f, aberration = 0.78f, swell = 22.0f;
    // 渐进模糊
    float blur = 18.0f, blur_ahead = 90.0f, blur_behind = 240.0f;
    // 波前的颜色
    float lead = 130.0f, tail = 300.0f, strength = 0.92f;
    // 四边的颜色
    float rim_width = 14.0f, rim_unevenness = 1.0f, rim_strength = 0.82f, rim_softness = 343.0f, corner_radius = 62.0f,
          rim_pulse = 0.6f, hairline_width = 1.5f, hairline_opacity = 0.9f, hairline_white = 0.95f,
          hairline_linger = 0.47f, hairline_fade = 3.0f;
    float orientation = 0.5f;
    // 光点
    float particle_count = 64.0f, particle_size = 1.8f, particle_reach = 150.0f, particle_flight = 30.0f,
          particle_gap = 24.0f, particle_life = 2.19f, particle_spread = 1.0f;
    Palette palette;
};

WaveStyle DefaultStyle(WaveType type);
float Duration(const WaveStyle& s);

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};

struct Front {
    float ox = 0, oy = 0, tilt = 0, spine = 0, radius = 0, moved = 0, squash = 1, time = 0, energy = 0, swell = 0;
    float width = 0, height = 0, gravity = 0, glow = 0, clear_radius = 0, hair_clear_radius = 0, rim = 0, sparkle = 0;
    float flying = 0, hold = 0;
    bool launched = false, has_cleared = false, ring = false, sideways = false;
};

constexpr float kCoverZone = 60.0f;
constexpr int kLumps = 7;

// 波在 progress（0..1，占全程）处：WaveFront.init。focus 可空。
void WaveFrontAt(float progress, const Rect& source, float width, float height, const WaveStyle& style, Front& out);
// 四边颜色的起伏块：每块 (中心, 长度, 强度)。
void RimLumps(float time, float width, float height, float corner_radius, float pulse, float out[kLumps * 3]);

struct Particle {
    int index = 0;
    float column = 0, heading = 0, pace = 0, drift = 0, sway = 0, sway_rate = 0, twinkle_rate = 0, phase = 0, life = 0,
          size = 0, brightness = 0, hop = 0, hop_offset = 0;
};
struct Spot {
    float x = 0, y = 0, a = 0;
};
std::vector<Particle> MakeParticles(const WaveStyle& style);
Spot ParticleAt(const Particle& p, const Front& front, const Rect& source, const WaveStyle& style);

std::array<float, 3> Oklab(const Rgb& c);

}  // namespace lg::engine::wave
