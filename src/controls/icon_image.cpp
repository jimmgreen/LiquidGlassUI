// icon_image.cpp —— lg::IconImage：WIC 解码 ICO 全部帧，按设备像素挑帧绘制。
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1_1.h>
#include <wincodec.h>
#include <wrl/client.h>
#include "lg/IconImage.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace lg {
namespace detail {

struct IconFrame {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> pbgra;                       // 预乘 BGRA，自上而下，stride = w*4
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;      // 懒建
    void* device = nullptr;                           // bitmap 所属设备

    ID2D1Bitmap1* Upload(lg::Painter& painter) const {
        return painter.CreateBitmapBgra(w, h, pbgra.data(), w * 4);
    }
};

struct IconImageData {
    std::vector<IconFrame> frames;                    // 按边长升序
};

}  // namespace detail

namespace {

using Microsoft::WRL::ComPtr;

ComPtr<IWICImagingFactory> Factory() {
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) {
        // 线程还没初始化 COM：就地初始化一次（STA；与已有初始化冲突时保持原状）。
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return {};
    }
    return f;
}

}  // namespace

IconImage IconImage::FromIco(std::span<const std::byte> ico) {
    return Decode(ico, true);
}

IconImage IconImage::FromMemory(std::span<const std::byte> encoded) {
    return Decode(encoded, false);
}

lg::Size IconImage::PixelSize() const noexcept {
    if (Empty()) return {};
    const auto& f = d_->frames.back();
    return {static_cast<float>(f.w), static_cast<float>(f.h)};
}

IconImage IconImage::Decode(std::span<const std::byte> ico, bool all_frames) {
    IconImage out;
    if (ico.size() < 6 || ico.size() > UINT32_MAX) return out;
    ComPtr<IWICImagingFactory> f = Factory();
    if (!f) return out;
    ComPtr<IWICStream> stream;
    if (FAILED(f->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<std::byte*>(ico.data())),
                                            static_cast<DWORD>(ico.size()))))
        return out;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &dec))) return out;
    UINT count = 0;
    dec->GetFrameCount(&count);
    if (!all_frames && count > 1) count = 1;
    auto data = std::make_shared<detail::IconImageData>();
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(dec->GetFrame(i, &frame))) continue;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(f->CreateFormatConverter(&conv)) ||
            FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                    WICBitmapPaletteTypeCustom)))
            continue;
        UINT w = 0, h = 0;
        conv->GetSize(&w, &h);
        // 普通图片限制为 3200 万像素，图标仍遵循原来的单帧尺寸上限。
        if (w == 0 || h == 0 || w > 16384 || h > 16384 || uint64_t(w) * h > 32000000) continue;
        if (all_frames && (w > 1024 || h > 1024)) continue;
        detail::IconFrame fr;
        fr.w = w;
        fr.h = h;
        fr.pbgra.resize(static_cast<size_t>(w) * h * 4);
        if (FAILED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(fr.pbgra.size()), fr.pbgra.data()))) continue;
        // 同尺寸只留一帧（ICO 里可能有不同色深的同尺寸帧，WIC 都转成 32 位了）。
        auto same = std::find_if(data->frames.begin(), data->frames.end(), [&](const auto& x) { return x.w == w; });
        if (same != data->frames.end()) continue;
        data->frames.push_back(std::move(fr));
    }
    if (data->frames.empty()) return out;
    std::sort(data->frames.begin(), data->frames.end(), [](const auto& a, const auto& b) { return a.w < b.w; });
    out.d_ = std::move(data);
    return out;
}

IconImage IconImage::FromIcoResource(int id) {
    const HMODULE module = GetModuleHandleW(nullptr);
    if (HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */))
        if (HGLOBAL mem = LoadResource(module, res))
            if (const void* bytes = LockResource(mem))
                return FromIco({static_cast<const std::byte*>(bytes), static_cast<size_t>(SizeofResource(module, res))});
    return {};
}

bool IconImage::Empty() const noexcept { return !d_ || d_->frames.empty(); }

ID2D1Bitmap1* IconImage::CreateBackdropBitmap(lg::Painter& painter) const {
    return Empty() ? nullptr : d_->frames.back().Upload(painter);
}

ID2D1Bitmap* IconImage::BitmapFor(lg::Painter& painter, float size) const {
    if (Empty()) return nullptr;
    const float px = size * std::max(painter.Scale(), 0.5f);
    auto& frames = d_->frames;
    detail::IconFrame* pick = &frames.back();
    for (auto& fr : frames)
        if (static_cast<float>(fr.w) + 0.5f >= px) { pick = &fr; break; }
    void* dev = painter.DeviceIdentity();
    if (!pick->bitmap || pick->device != dev) {
        pick->bitmap.Reset();
        pick->bitmap.Attach(pick->Upload(painter));
        pick->device = dev;
    }
    return pick->bitmap.Get();
}

void IconImage::Draw(lg::Painter& painter, const lg::Rect& rect) const {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    if (ID2D1Bitmap* b = BitmapFor(painter, std::max(rect.w, rect.h))) painter.DrawBitmap(b, rect, true);
}

}  // namespace lg
