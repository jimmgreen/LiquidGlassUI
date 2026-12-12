#pragma once
#include "GlassPaint.h"
#include "runtime/Painter.h"
#include <algorithm>

namespace lg {

// Post-composition chrome for a frosted surface. It does not sample or replace
// the compositor's backdrop; use it above an existing optical pass.
inline Color DefaultFrostedTint(bool dark) noexcept {
    return Color::Hex(dark ? 0x111b2cu : 0xf2f7ffu, dark ? 0.76f : 0.72f);
}

inline void PaintFrostedOverlay(Painter& painter, GlassShape shape, bool dark, Color tint) {
    const Rect& bounds = shape.rect;
    if (!(bounds.w > 0 && bounds.h > 0)) return;
    const float radius = std::clamp(shape.radius, 0.0f, std::min(bounds.w, bounds.h) * 0.5f);
    const auto highlight = Color::Hex(0xffffff, dark ? 0.20f : 0.52f);
    const auto shade = Color::Hex(0x182b45, dark ? 0.20f : 0.12f);
    auto lower = tint;
    lower.a *= 0.96f;
    painter.FillRoundedRectLinear(bounds, radius, tint, lower);
    painter.StrokeRoundedRect(bounds, radius, highlight, 1.0f);
    painter.DrawInnerLight(bounds, radius, highlight, shade);
}
} // namespace lg
