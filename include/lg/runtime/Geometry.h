// lg/runtime/Geometry.h —— 独立底层（第 3 阶段）：几何、颜色、对齐、文字角色。
// 不依赖 LUMEN。接口与名字层现在指向的类型逐项对齐（字段名、方法名、默认值、语义），
// 名字层切换时调用方代码不用改。只用标准库，constexpr / noexcept，零开销。
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace lg::rt {

struct Point {
    float x = 0.0f, y = 0.0f;
};

struct Size {
    float w = 0.0f, h = 0.0f;
};

// 布局“无约束”约定：按内容测量的轴传 kUnbounded；判定一律用 Bounded()（≥ 1e4 DIP 视为无约束）。
inline constexpr float kUnbounded = 1.0e5f;
constexpr bool Bounded(float extent) noexcept { return extent >= 0.0f && extent < 1.0e4f; }

struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;

    constexpr float Right() const noexcept { return x + w; }
    constexpr float Bottom() const noexcept { return y + h; }
    constexpr bool IsEmpty() const noexcept { return w <= 0.0f || h <= 0.0f; }
    // 左上闭、右下开（与命中测试一致）。
    constexpr bool Contains(Point p) const noexcept { return p.x >= x && p.x < Right() && p.y >= y && p.y < Bottom(); }
    constexpr bool Contains(float px, float py) const noexcept { return Contains(Point{px, py}); }
    constexpr Rect Inset(float dx, float dy) const noexcept { return {x + dx, y + dy, w - dx * 2.0f, h - dy * 2.0f}; }
    constexpr Rect Offset(float dx, float dy) const noexcept { return {x + dx, y + dy, w, h}; }
    // 不相交时宽高为 0（位置取两者较大的左上角）。
    constexpr Rect Intersect(const Rect& o) const noexcept {
        const float nx = x > o.x ? x : o.x;
        const float ny = y > o.y ? y : o.y;
        const float nr = Right() < o.Right() ? Right() : o.Right();
        const float nb = Bottom() < o.Bottom() ? Bottom() : o.Bottom();
        return {nx, ny, nr > nx ? nr - nx : 0.0f, nb > ny ? nb - ny : 0.0f};
    }
};

// 并集；空矩形不参与。
constexpr Rect UnionRect(const Rect& a, const Rect& b) noexcept {
    if (a.IsEmpty()) return b;
    if (b.IsEmpty()) return a;
    const float x = a.x < b.x ? a.x : b.x;
    const float y = a.y < b.y ? a.y : b.y;
    const float r = a.Right() > b.Right() ? a.Right() : b.Right();
    const float bot = a.Bottom() > b.Bottom() ? a.Bottom() : b.Bottom();
    return {x, y, r - x, bot - y};
}

// 控件失效外扩（辉光、焦点环伸出控件矩形）与每帧脏矩形上限。
inline constexpr float kDirtyPadDip = 32.0f;
inline constexpr int kMaxDirtyRects = 8;

struct Thickness {
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;

    static constexpr Thickness Uniform(float v) noexcept { return {v, v, v, v}; }
    static constexpr Thickness HV(float horizontal, float vertical) noexcept {
        return {horizontal, vertical, horizontal, vertical};
    }
    constexpr float Horizontal() const noexcept { return left + right; }
    constexpr float Vertical() const noexcept { return top + bottom; }
};

// 非预乘 RGBA，0..1。
struct Color {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;

    // 0xRRGGBB
    static constexpr Color Hex(uint32_t rgb, float alpha = 1.0f) noexcept {
        return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                static_cast<float>(rgb & 0xFF) / 255.0f, alpha};
    }
    // 0xAARRGGBB
    static constexpr Color ARGB(uint32_t argb) noexcept {
        return Hex(argb & 0xFFFFFFu, static_cast<float>((argb >> 24) & 0xFF) / 255.0f);
    }
};

enum class Align { Leading, Center, Trailing };
enum class CrossAlign { Stretch, Start, Center, End };
enum class MainAlign { Start, Center, End, SpaceBetween };

// 文字语义角色（字号 DIP）。顺序与 kTextRoleSpecs 一一对应，不要重排。
enum class TextRole { Body, BodyStrong, Caption, CaptionStrong, Title, Icon, Mono, Display, Subtitle, Overline, Numeric };
inline constexpr size_t kTextRoleCount = 11;
struct TextRoleSpec {
    float size;
    bool strong;
    bool tracked;
};
inline constexpr std::array<TextRoleSpec, kTextRoleCount> kTextRoleSpecs{{
    {14.0f, false, false}, {14.0f, true, false}, {12.0f, false, true}, {12.0f, true, false},
    {20.0f, true, false},  {16.0f, false, false}, {12.0f, false, true}, {48.0f, true, false},
    {16.0f, true, false},  {11.0f, false, true},  {14.0f, false, false},
}};
constexpr TextRoleSpec TextRoleStyle(TextRole role) noexcept {
    const auto index = static_cast<size_t>(role);
    return index < kTextRoleSpecs.size() ? kTextRoleSpecs[index] : kTextRoleSpecs[0];
}
enum class SliderOrientation { Horizontal, Vertical };

inline float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }

template <typename T>
constexpr T Clamp(T v, T lo, T hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}


// 覆盖滚动条拇指：视口 / 内容长度 / 偏移 → 拇指矩形（悬停 expand 0..1 时加粗）。
struct ScrollThumb {
    Rect rect{};
    bool visible = false;
    float inset = 0.0f;    // 滑块起点距视口的距离
    float travel = 0.0f;   // 可拖动的行程
};

inline ScrollThumb MakeScrollThumb(const Rect& viewport, float content, float offset, float expand, bool vertical,
                                   float inset = 0, float corner = 0, float minimum = 20) noexcept {
    const float view = vertical ? viewport.h : viewport.w;
    if (!(content > view + 0.5f) || view < 1.0f) return {};
    const float t = Clamp(expand, 0.0f, 1.0f);
    const float thickness = 2.5f + 2.5f * t;
    const float span = view - 2 * inset - corner;
    if (span <= 0.0f) return {};
    const float thumb_extent = Clamp(span * view / content, Clamp(minimum, 0.0f, span), span);
    const float track = span - thumb_extent;
    const float range = content - view;
    const float pos = inset + (range > 0.0f ? offset / range * track : 0.0f);
    ScrollThumb thumb;
    thumb.visible = true;
    thumb.inset = inset;
    thumb.travel = track;
    if (vertical) {
        thumb.rect = {viewport.Right() - 2.5f - thickness, viewport.y + pos, thickness, thumb_extent};
    } else {
        thumb.rect = {viewport.x + pos, viewport.Bottom() - 2.5f - thickness, thumb_extent, thickness};
    }
    return thumb;
}

}  // namespace lg::rt
