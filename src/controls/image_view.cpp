#include "lg/ImageView.h"
#include "lg/GlassPaint.h"
#include <algorithm>

namespace lg {

bool ImageView::LoadMemory(std::span<const std::byte> encoded) {
    auto image = IconImage::FromMemory(encoded);
    if (image.Empty()) return false;
    Image(std::move(image));
    return true;
}

ImageView& ImageView::Image(IconImage image) {
    image_ = std::move(image);
    RelayoutParent();
    Invalidate();
    return *this;
}

ImageView& ImageView::Stretch(ImageStretch mode) {
    if (stretch_ != mode) {
        stretch_ = mode;
        RelayoutParent();
        Invalidate();
    }
    return *this;
}

ImageView& ImageView::CornerRadius(float radius) {
    radius_ = std::max(0.f, radius);
    Invalidate();
    return *this;
}

Size ImageView::Measure(Size available, const Theme&) {
    if (image_.Empty()) return {};
    const auto px = PixelSize();
    const float w = rt::Bounded(available.w) ? std::min(px.w, available.w) : px.w;
    const float h = rt::Bounded(available.h) ? std::min(px.h, available.h) : px.h;
    if (stretch_ != ImageStretch::Uniform) return {w, h};
    const float scale = std::min(w / px.w, h / px.h);
    return {px.w * scale, px.h * scale};
}

Rect ImageView::Destination() const {
    const auto b = AbsoluteBounds();
    if (stretch_ == ImageStretch::Fill || image_.Empty()) return b;
    const auto px = PixelSize();
    const float sx = b.w / px.w, sy = b.h / px.h;
    const float k = stretch_ == ImageStretch::Uniform ? std::min(sx, sy) : std::max(sx, sy);
    const float w = px.w * k, h = px.h * k;
    return {b.x + (b.w - w) / 2, b.y + (b.h - h) / 2, w, h};
}

Rect ImageView::ClipBox() const {
    return stretch_ == ImageStretch::Uniform ? Destination() : AbsoluteBounds();
}

void ImageView::Prepare(Painter& p, const Theme&) {
    const auto r = ClipBox();
    if (!image_.Empty() && r.w > 0 && r.h > 0 && radius_ > 0)
        p.PrepareRoundedClip(r, std::min(radius_, std::min(r.w, r.h) * 0.5f));
}

void ImageView::Draw(Painter& p, const Theme& theme) {
    const auto r = ClipBox();
    if (image_.Empty() || r.w <= 0 || r.h <= 0) return;
    const auto radius = std::min(radius_, std::min(r.w, r.h) * 0.5f);
    if (radius > 0) p.PushRoundedClip(r, radius);
    else p.PushClip(r);
    image_.Draw(p, Destination());
    if (radius > 0) {
        p.PopRoundedClip();
        p.StrokeRoundedRect(r, radius, PageOf(*this, theme).border);
    } else p.PopClip();
}

} // namespace lg
