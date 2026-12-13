// lg/IconImage.h —— 彩色位图图标：应用图标、文件类型图标这类「品牌图」，不是单色线条 Icon。
//   来源     ICO 字节（含多个尺寸帧，PNG / BMP 帧都可）：FromIco；或 exe 内 RCDATA：FromIcoResource
//   绘制     按目标的设备像素挑「不小于它的最小一帧」（没有就取最大帧），线性插值画进 rect——
//            16 px 用 16 px 帧、高 DPI 用大帧，小尺寸简化过的帧不会被大图缩糊
//   缓存     帧像素解码一次；ID2D1Bitmap 按设备懒建，设备变化（重建）时自动换新；拷贝共享同一份
// 用于 WindowFrame::Icon、DocTabs::Add、ListItem::image。
#pragma once
#include "Core.h"
#include <cstddef>
#include <memory>
#include <span>

struct ID2D1Bitmap;
struct ID2D1Bitmap1;

namespace lg {

namespace detail {
struct IconImageData;
}

class IconImage {
public:
    IconImage() = default;
    // 解码 ICO 的全部帧（WIC；失败返回空）。
    static IconImage FromIco(std::span<const std::byte> ico);
    // 当前 exe 的 RT_RCDATA 资源（内容为 ICO 字节）。
    static IconImage FromIcoResource(int id);

    // 普通图片只取首帧，复用图标的 WIC 解码和设备重建逻辑。
    static IconImage FromMemory(std::span<const std::byte> encoded);
    lg::Size PixelSize() const noexcept;
    bool Empty() const noexcept;
    // 画进 rect（DIP）。
    void Draw(lg::Painter& painter, const lg::Rect& rect) const;
    // 本帧可用的位图（同一设备）：给透镜覆盖层（OverlayKind::Bitmap）用；size = rect 边长（DIP）。
    ID2D1Bitmap* BitmapFor(lg::Painter& painter, float size) const;

private:
    friend class GlassHost;
    // 背景跨窗口共享解码像素，设备位图只由发起上传的宿主持有。
    ID2D1Bitmap1* CreateBackdropBitmap(lg::Painter& painter) const;
    static IconImage Decode(std::span<const std::byte> encoded, bool all_frames);
    std::shared_ptr<detail::IconImageData> d_;
};

}  // namespace lg
