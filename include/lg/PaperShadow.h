#pragma once
#include "Draw.h"

namespace lg {
// Caller must clip to viewport and cover the complete page with an opaque fill.
void DrawPaperShadow(Painter& painter, const Rect& page, const Rect& viewport,
                     float radius, float dy, float blur, Color color);
}  // namespace lg
