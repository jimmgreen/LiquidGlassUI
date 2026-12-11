// wave_model.cpp —— glass-wave-model.ts 逐行移植（Distortion Waves 0.1.0 by Jakub Antalik，MIT License，
// Copyright (c) 2026 Jakub Antalik；github.com/Jakubantalik/Libraries.dev packages/distortion-waves/src/model.ts）。
#include "engine/wave_model.h"
#include <algorithm>
#include <cmath>

namespace lg::engine::wave {

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kArcSquash = 1.4f;
constexpr float kRelease = 0.22f;
constexpr float kGatheredGlow = 0.5f;
constexpr float kOvershoot = 100.0f;
constexpr float kMaxTilt = 0.45f;
constexpr float kSettleStart = 0.2f, kSettleEnd = 0.55f;
constexpr float kFan = 0.22f, kBow = 0.3f;

float Smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
// CSS cubic-bezier()，按 Swift 的做法二分求解。
float Bezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    auto b = [](float s, float a, float c) {
        const float r = 1.0f - s;
        return 3.0f * r * r * s * a + 3.0f * r * s * s * c + s * s * s;
    };
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 24; ++i) {
        const float s = (lo + hi) * 0.5f;
        if (b(s, x1, x2) < x) lo = s;
        else hi = s;
    }
    return b((lo + hi) * 0.5f, y1, y2);
}
float Easing(float x) { return Bezier(0.22f, 1.0f, 0.36f, 1.0f, x); }
float RimEasing(float x) { return Bezier(0.42f, 0.0f, 0.58f, 1.0f, x); }
double Fract(double v) { return v - std::floor(v); }
float LumpHash(int i, double a, double b) { return static_cast<float>(Fract(std::sin(i * a + b) * 43758.5453)); }
float PHash(int i, int n, int salt) {
    return static_cast<float>(Fract(std::sin(i * 12.9898 + n * 78.233 + salt * 37.719) * 43758.5453));
}
}  // namespace

WaveStyle DefaultStyle(WaveType type) {
    WaveStyle s;
    s.type = type;
    // PALETTES.colorful
    s.palette.colors = {{255, 201, 21}, {126, 196, 255}, {180, 40, 230}, {235, 100, 160},
                        {255, 176, 122}, {154, 160, 255}, {127, 217, 238}};
    s.palette.ahead = {255, 122, 182};
    s.palette.behind = {90, 190, 255};
    if (type != WaveType::Center) return s;
    s.anticipation = 0.25f;
    s.travel = 3.43f;
    s.rim_fade = 2.51f;
    s.hairline_linger = 0.96f;
    s.strength = 0.6f;
    s.rim_strength = 0.6f;
    s.aberration = 0.0f;
    s.gather_glow = 0.0f;
    s.gather_dots = 0.0f;
    s.particle_count = 89.0f;
    s.particle_life = 3.93f;
    s.particle_spread = 0.64f;
    s.palette.colors = {{53, 186, 0}, {140, 235, 90}, {0, 196, 110}, {190, 250, 130}, {40, 160, 60}, {110, 225, 160}, {90, 210, 40}};
    s.palette.ahead = {196, 255, 120};
    s.palette.behind = {0, 150, 70};
    s.corner_radius = 48.0f;
    s.pull = 14.4f;
    s.inhale = 33.6f;
    s.amplitude = 20.4f;
    s.lens_width = 90.0f;
    s.swell = 13.2f;
    s.blur = 10.8f;
    s.blur_ahead = 54.0f;
    s.blur_behind = 144.0f;
    s.lead = 78.0f;
    s.tail = 180.0f;
    s.rim_softness = 205.8f;
    s.particle_reach = 90.0f;
    s.particle_flight = 18.0f;
    s.particle_gap = 11.0f;
    return s;
}

float Duration(const WaveStyle& s) {
    return s.anticipation + std::max({s.travel * 0.6f, s.linger + s.rim_fade, s.linger + s.hairline_linger + s.hairline_fade,
                                      s.particle_life});
}

void WaveFrontAt(float progress, const Rect& source, float width, float height, const WaveStyle& style, Front& f) {
    const float dur = Duration(style);
    const float t = std::clamp(progress, 0.0f, 1.0f) * dur;
    const float since_launch = t - style.anticipation;
    const float gathered = Smooth(0.0f, std::max(style.anticipation, 0.001f), t);
    const float x = std::clamp(since_launch / style.travel, 0.0f, 1.0f);
    const float moved = Easing(x);

    const bool ring = style.type == WaveType::Center;
    const bool sideways = style.type == WaveType::Horizontal;
    const float full_squash = ring ? 1.0f : kArcSquash;
    const float mid_x = source.x + source.w / 2.0f;
    const float mid_y = source.y + source.h / 2.0f;
    const float start_radius = std::min(source.w, source.h) / 2.0f;
    const float length = sideways ? source.h : source.w;
    const float start_spine = ring ? 0.0f : std::max(0.0f, length / 2.0f - start_radius);
    const float turned = sideways ? kPi / 2.0f : 0.0f;
    const float ax = std::cos(turned), ay = std::sin(turned);
    const float lean = 0.0f;   // Sweep 不给 focus
    const float full_shift = lean * length / 2.0f * style.orientation;
    const float full_lean = lean * style.orientation * kMaxTilt;
    const float full_tilt = turned + full_lean;
    const float opening = Smooth(0.0f, 0.45f, moved);

    const float cs = std::cos(full_tilt), sn = std::sin(full_tilt);
    float reach = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const float dx = ((i & 1) ? width : 0.0f) - mid_x - full_shift * ax;
        const float dy = ((i & 2) ? height : 0.0f) - mid_y - full_shift * ay;
        reach = std::max(reach, std::hypot((cs * dx + sn * dy) * full_squash, -sn * dx + cs * dy));
    }
    const float crossed = reach + (style.swell + kCoverZone) * full_squash;
    const float settling = 1.0f - Smooth(kSettleStart, kSettleEnd, x);
    const float launch_radius = start_radius + std::max(style.launch_gap, 0.0f);
    const float radius = since_launch < 0.0f ? launch_radius + style.inhale * (1.0f - gathered)
                                             : launch_radius + (crossed + kOvershoot - launch_radius) * moved;
    const float gathered_glow = std::min(kGatheredGlow * std::max(style.gather_glow, 0.0f), 1.0f);
    const float clear_start = start_radius - style.rim_softness;
    const float clear_end = reach + (style.rim_softness + style.swell) * full_squash;
    const float facing = Smooth(0.0f, 0.1f, moved);
    f.ox = mid_x + full_shift * facing * ax;
    f.oy = mid_y + full_shift * facing * ay;
    f.tilt = turned + full_lean * facing;
    f.spine = start_spine * (1.0f - opening);
    f.radius = radius;
    f.moved = moved;
    f.squash = 1.0f + (full_squash - 1.0f) * Smooth(0.0f, 0.5f, moved);
    f.time = t;
    f.energy = Smooth(0.0f, 0.05f, x) * settling;
    f.swell = style.swell * Smooth(0.0f, 0.3f, moved);
    f.width = width;
    f.height = height;
    f.gravity = style.pull * gathered * (1.0f - Smooth(0.0f, kRelease, since_launch));
    f.glow = since_launch < 0.0f ? gathered_glow * gathered
                                 : (gathered_glow + (1.0f - gathered_glow) * Smooth(0.0f, 0.07f, x)) * settling;
    f.clear_radius = clear_start + (clear_end - clear_start) *
                                       RimEasing((since_launch - style.linger) / std::max(style.rim_fade, 0.01f));
    f.hair_clear_radius =
        clear_start + (clear_end - clear_start) *
                          RimEasing((since_launch - style.linger - style.hairline_linger) / std::max(style.hairline_fade, 0.01f));
    f.rim = style.rim_strength * Smooth(0.0f, 0.1f, x) * (1.0f - Smooth(0.9f, 1.0f, t / dur));
    f.sparkle = Smooth(0.0f, std::max(style.anticipation, 0.001f) * 0.35f, t);
    f.flying = std::max(since_launch, 0.0f);
    f.launched = since_launch > 0.0f;
    f.has_cleared = radius > crossed;
    f.ring = ring;
    f.sideways = sideways;
    f.hold = ring ? start_radius : 0.0f;
}

void RimLumps(float time, float width, float height, float corner_radius, float pulse, float out[kLumps * 3]) {
    const float ex = std::max(width / 2.0f - corner_radius, 0.0f);
    const float ey = std::max(height / 2.0f - corner_radius, 0.0f);
    const float perimeter = 4.0f * (ex + ey + 0.5f * kPi * corner_radius);
    for (int i = 0; i < kLumps; ++i) {
        const float a = LumpHash(i, 12.9898, 1.3), b = LumpHash(i, 78.233, 4.1), c = LumpHash(i, 39.425, 2.7);
        const float centre = perimeter * (i + 0.35f * a) / kLumps + time * (-22.0f + 44.0f * b) * (1.0f + 2.0f * pulse);
        const float len = perimeter / kLumps * (0.2f + 0.25f * c);
        const float breath = (0.25f + 0.3f * pulse) * std::sin(time * (1.1f + 1.2f * a) * (1.0f + pulse) + i * 2.4f);
        out[i * 3] = centre;
        out[i * 3 + 1] = len;
        out[i * 3 + 2] = (0.2f + 2.6f * b) * (1.0f + breath);
    }
}

std::vector<Particle> MakeParticles(const WaveStyle& style) {
    std::vector<Particle> out;
    const int n = static_cast<int>(std::lround(style.particle_count));
    for (int k = 0; k < n; ++k) {
        const int i = k + 1;
        auto scatter = [i](double step) { return static_cast<float>(std::fmod(i * step, 1.0)); };
        const float small = scatter(0.5497004779);
        Particle p;
        p.index = i;
        p.column = (scatter(0.7548776662) * 2.0f - 1.0f) * 0.92f;
        p.heading = scatter(0.7548776662) * 2.0f * kPi;
        p.pace = 0.35f + 0.72f * std::sqrt(scatter(0.8191725134));
        p.drift = 15.0f + 50.0f * scatter(0.6710436067);
        p.sway = 3.0f + 11.0f * scatter(0.4142135624);
        p.sway_rate = 2.5f + 3.5f * scatter(0.7320508076);
        p.twinkle_rate = 8.0f + 12.0f * scatter(0.2360679775);
        p.phase = scatter(0.6180339887) * 2.0f * kPi;
        p.life = style.particle_life * (0.4f + 0.6f * scatter(0.6457513111));
        p.size = style.particle_size * (0.55f + 0.45f * small * small);
        p.brightness = 0.3f + 0.7f * scatter(0.6055512755);
        p.hop = 0.16f + 0.14f * scatter(0.1231056256);
        p.hop_offset = scatter(0.472135955);
        out.push_back(p);
    }
    return out;
}

Spot ParticleAt(const Particle& p, const Front& front, const Rect& source, const WaveStyle& style) {
    Spot out;
    const float twinkle = 0.5f + 0.5f * std::sin(front.time * p.twinkle_rate + p.phase);
    const float glint = p.brightness * (0.7f + 0.3f * twinkle);
    const float spread = std::clamp(style.particle_spread, 0.0f, 1.0f);
    const float mid_x = source.x + source.w / 2.0f, mid_y = source.y + source.h / 2.0f;
    if (!front.launched) {
        const float hops = front.time / p.hop + p.hop_offset;
        const int count = static_cast<int>(std::floor(hops));
        const float along = hops - count;
        const float hopping = Smooth(0.0f, 0.25f, along) * (1.0f - Smooth(0.55f, 1.0f, along));
        const float ending = 1.0f - Smooth(style.anticipation * 0.75f, style.anticipation, front.time);
        const float a = front.sparkle * hopping * ending * glint * style.gather_dots;
        if (front.ring) {
            const float angle = PHash(p.index, count, 1) * 2.0f * kPi;
            const float nearest = std::min(source.w, source.h) / 2.0f + style.particle_gap + style.particle_flight;
            const float away = nearest + std::max(style.particle_reach - nearest, 0.0f) * PHash(p.index, count, 2);
            const float d = away - style.particle_flight * along * along;
            out = {mid_x + std::cos(angle) * d, mid_y + std::sin(angle) * d, a};
            return out;
        }
        const float half = (front.sideways ? source.h : source.w) / 2.0f;
        const float face = (front.sideways ? source.w : source.h) / 2.0f;
        const float x = (PHash(p.index, count, 1) * 2.0f - 1.0f) * (half + 24.0f);
        const float nearest = style.particle_gap + style.particle_flight;
        const float away = nearest + std::max(style.particle_reach - nearest, 0.0f) * PHash(p.index, count, 2);
        const float corner = std::min(source.w, source.h) / 2.0f;
        const float far = face + away;
        const float landing = std::clamp(x, -half + corner, half - corner);
        const float sx = front.sideways ? mid_x + far : mid_x + x;
        const float sy = front.sideways ? mid_y + x : mid_y - far;
        const float dx = (front.sideways ? mid_x + face : mid_x + landing) - sx;
        const float dy = (front.sideways ? mid_y + landing : mid_y - face) - sy;
        const float len = std::max(std::hypot(dx, dy), 1.0f);
        const float travelled = style.particle_flight * along * along;
        out = {sx + dx / len * travelled, sy + dy / len * travelled, a};
        return out;
    }
    const float burning = 1.0f - Smooth(p.life * 0.55f, p.life, front.flying);
    const float a = burning * glint;
    const float swaying = p.sway * std::sin(p.sway_rate * front.flying + p.phase) * std::min(front.flying / 0.25f, 1.0f);
    if (front.ring) {
        const float edge = std::min(source.w, source.h) / 2.0f;
        const float d = edge + ((front.radius - edge) * p.pace + p.drift * front.flying) * spread;
        const float dx = std::cos(p.heading), dy = std::sin(p.heading);
        out = {front.ox + dx * d - dy * swaying, front.oy + dy * d + dx * swaying, a};
        return out;
    }
    const float start = std::min(source.w, source.h) / 2.0f;
    const float widening = 1.0f + kFan * front.moved * p.pace * spread;
    const float xx = p.column * (front.sideways ? source.h : source.w) / 2.0f * widening + swaying;
    const float h = (start + (front.radius - start) * p.pace * spread) * (1.0f - kBow * p.column * p.column) +
                    p.drift * front.flying * spread;
    const float cs = std::cos(front.tilt), sn = std::sin(front.tilt);
    out = {front.ox + cs * xx + sn * h, front.oy + sn * xx - cs * h, a};
    return out;
}

std::array<float, 3> Oklab(const Rgb& c) {
    auto lin = [](float v) {
        const float x = v / 255.0f;
        return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
    };
    const float r = lin(c[0]), g = lin(c[1]), b = lin(c[2]);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return {0.2104542553f * l + 0.793617785f * m - 0.0040720468f * s, 1.9779984951f * l - 2.428592205f * m + 0.4505937099f * s,
            0.0259040371f * l + 0.7827717662f * m - 0.808675766f * s};
}

}  // namespace lg::engine::wave
