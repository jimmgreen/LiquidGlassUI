// lg/ImageView.h —— 图片保持原色，裁切与玻璃卡片的圆角一致。
#pragma once
#include "Control.h"
#include "IconImage.h"

namespace lg {

enum class ImageStretch { Uniform, UniformToFill, Fill };

class ImageView : public ControlOf<ImageView> {
public:
    explicit ImageView(IconImage image = {}) : image_(std::move(image)) {}
    // 解码失败保留现有图片；显式传 Image({}) 清空。
    bool LoadMemory(std::span<const std::byte> encoded);
    ImageView& Image(IconImage image);
    ImageView& Stretch(ImageStretch mode);
    ImageView& CornerRadius(float radius);
    Size PixelSize() const noexcept { return image_.PixelSize(); }
protected:
    Size Measure(Size available, const Theme&) override;
    void Prepare(Painter&, const Theme&) override;
    void Draw(Painter&, const Theme&) override;
    bool HitTransparent() const noexcept override { return !HasToolTip(); }
private:
    Rect Destination() const;
    Rect ClipBox() const;
    IconImage image_;
    ImageStretch stretch_ = ImageStretch::Uniform;
    float radius_ = 12;
};

} // namespace lg
