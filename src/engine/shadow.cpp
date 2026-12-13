// shadow.cpp —— CSS box-shadow（0 dy blur color，spread 0）的真高斯实现。
// 旧做法（实心内框 + DrawGlow 线性外晕）在浅色页面上能看出台阶：外晕线性衰减到 0 有一道硬边，
// 直边条带与圆角块的接缝是两条竖线（卡片下面像长了两条腿）。现在：圆角矩形画进离屏位图，
// D2D 高斯模糊（σ = blur / 2，与 CSS 相同），按尺寸 / 圆角 / σ / 颜色缓存，之后每帧只贴一张位图。
// 离屏绘制用同一设备上的第二个设备上下文，不碰主 dc 的目标与裁剪栈。
#include "lg/Draw.h"
#include "lg/Core.h"
#include "runtime/hosted.h"
#include <d2d1_3.h>
#include <d2d1effects.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace lg {

namespace {

using Microsoft::WRL::ComPtr;

struct ShadowCache {
    void* device = nullptr;
    ComPtr<ID2D1DeviceContext> aux;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Effect> blur;
    bool failed = false;
    struct Entry {
        ComPtr<ID2D1Bitmap1> bitmap;
        int pad = 0;
        uint64_t used = 0;
    };
    std::unordered_map<uint64_t, Entry> entries;
    uint64_t tick = 0;

    void Reset(void* identity) {
        device = identity;
        aux.Reset();
        brush.Reset();
        blur.Reset();
        entries.clear();
        failed = false;
    }
};

ShadowCache& Cache() {
    static rt::detail::UiCache<ShadowCache> storage;
    return storage.Get();
}

uint64_t Mix(uint64_t h, uint64_t v) noexcept {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h;
}

bool Ensure(ShadowCache& c, ID2D1DeviceContext2* dc) {
    if (c.failed) return false;
    if (c.aux) return true;
    ComPtr<ID2D1Device> device;
    dc->GetDevice(&device);
    if (!device || FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &c.aux)) ||
        FAILED(c.aux->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &c.brush)) ||
        FAILED(c.aux->CreateEffect(CLSID_D2D1GaussianBlur, &c.blur))) {
        c.failed = true;
        c.aux.Reset();
        return false;
    }
    c.aux->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
    c.aux->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    c.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
    c.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, static_cast<UINT32>(2));   // D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY：不降采样
    return true;
}

// 设备像素里的一张模糊阴影（不含偏移）：尺寸 (w + 2pad) × (h + 2pad)。
ShadowCache::Entry* Shadow(ShadowCache& c, int w, int h, float r, float sigma, lg::Color color) {
    uint64_t key = 1469598103934665603ull;
    key = Mix(key, static_cast<uint64_t>(w));
    key = Mix(key, static_cast<uint64_t>(h));
    key = Mix(key, static_cast<uint64_t>(std::lround(r * 4.0f)));
    key = Mix(key, static_cast<uint64_t>(std::lround(sigma * 4.0f)));
    key = Mix(key, static_cast<uint64_t>(std::lround(color.r * 255.0f)) | (static_cast<uint64_t>(std::lround(color.g * 255.0f)) << 8) |
                       (static_cast<uint64_t>(std::lround(color.b * 255.0f)) << 16) |
                       (static_cast<uint64_t>(std::lround(color.a * 1023.0f)) << 24));
    ++c.tick;
    auto it = c.entries.find(key);
    if (it != c.entries.end()) {
        it->second.used = c.tick;
        return &it->second;
    }
    // 缓存满了丢掉最久没用的（悬停缩放时每帧尺寸都变）。
    if (c.entries.size() >= 96) {
        auto oldest = c.entries.begin();
        for (auto i = c.entries.begin(); i != c.entries.end(); ++i) {
            if (i->second.used < oldest->second.used) oldest = i;
        }
        c.entries.erase(oldest);
    }
    const int pad = static_cast<int>(std::ceil(sigma * 3.0f)) + 2;
    const UINT32 bw = static_cast<UINT32>(w + pad * 2), bh = static_cast<UINT32>(h + pad * 2);
    const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    ComPtr<ID2D1Bitmap1> shape, out;
    if (FAILED(c.aux->CreateBitmap(D2D1::SizeU(bw, bh), nullptr, 0, props, &shape)) ||
        FAILED(c.aux->CreateBitmap(D2D1::SizeU(bw, bh), nullptr, 0, props, &out))) {
        return nullptr;
    }
    c.brush->SetColor(D2D1::ColorF(color.r, color.g, color.b, color.a));
    c.aux->SetTarget(shape.Get());
    c.aux->BeginDraw();
    c.aux->SetTransform(D2D1::Matrix3x2F::Identity());
    c.aux->Clear(D2D1::ColorF(0, 0, 0, 0));
    const float rr = std::min(r, std::min(static_cast<float>(w), static_cast<float>(h)) * 0.5f);
    c.aux->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(static_cast<float>(pad), static_cast<float>(pad),
                                                              static_cast<float>(pad + w), static_cast<float>(pad + h)),
                                                  rr, rr),
                                c.brush.Get());
    HRESULT hr = c.aux->EndDraw();
    if (FAILED(hr)) {
        c.aux->SetTarget(nullptr);
        return nullptr;
    }
    c.blur->SetInput(0, shape.Get());
    c.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma);
    c.aux->SetTarget(out.Get());
    c.aux->BeginDraw();
    c.aux->Clear(D2D1::ColorF(0, 0, 0, 0));
    c.aux->DrawImage(c.blur.Get());
    hr = c.aux->EndDraw();
    c.aux->SetTarget(nullptr);
    c.blur->SetInput(0, nullptr);
    if (FAILED(hr)) return nullptr;
    ShadowCache::Entry e;
    e.bitmap = out;
    e.pad = pad;
    e.used = c.tick;
    return &(c.entries[key] = std::move(e));
}

// 旧的近似（设备不可用时的退路）：实心内部 + 向外衰减的边。
void FallbackShadow(lg::Painter& painter, const lg::Rect& r, float radius, float dy, float blur, lg::Color color) {
    const float in = blur * 0.25f;
    const lg::Rect s{r.x + in, r.y + dy + in, r.w - 2.0f * in, r.h - 2.0f * in};
    if (s.w <= 0.0f || s.h <= 0.0f) return;
    const float rr = radius > in ? radius - in : 0.0f;
    painter.FillRoundedRect(s, rr, color);
    painter.DrawGlow(s, rr, color, blur * 0.75f / 20.0f);
}

}  // namespace

void DrawBoxShadow(lg::Painter& painter, const lg::Rect& r, float radius, float dy, float blur, lg::Color color) {
    if (color.a <= 0.0f || r.w <= 0.0f || r.h <= 0.0f) return;
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    ShadowCache& c = Cache();
    if (dc && painter.DeviceIdentity() != c.device) c.Reset(painter.DeviceIdentity());
    D2D1_MATRIX_3X2_F m{};
    if (dc) dc->GetTransform(&m);
    const bool axis = dc && std::fabs(m._12) < 1e-4f && std::fabs(m._21) < 1e-4f && m._11 > 0.0f && m._22 > 0.0f;
    if (!axis || !Ensure(c, dc)) {
        FallbackShadow(painter, r, radius, dy, blur, color);
        return;
    }
    // 设备像素：阴影形状 = 原矩形下移 dy，σ = blur / 2（CSS）。
    const float x0 = r.x * m._11 + m._31, y0 = (r.y + dy) * m._22 + m._32;
    const float wpx = r.w * m._11, hpx = r.h * m._22;
    const int w = std::max(1, static_cast<int>(std::lround(wpx)));
    const int h = std::max(1, static_cast<int>(std::lround(hpx)));
    const float sigma = std::max(0.5f, blur * 0.5f * m._11);
    ShadowCache::Entry* e = Shadow(c, w, h, radius * m._11, sigma, color);
    if (!e || !e->bitmap) {
        FallbackShadow(painter, r, radius, dy, blur, color);
        return;
    }
    const float pad = static_cast<float>(e->pad);
    const float cx = x0 + wpx * 0.5f, cy = y0 + hpx * 0.5f;
    const float hw = static_cast<float>(w) * 0.5f + pad, hh = static_cast<float>(h) * 0.5f + pad;
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->DrawBitmap(e->bitmap.Get(), D2D1::RectF(cx - hw, cy - hh, cx + hw, cy + hh), 1.0f,
                   D2D1_INTERPOLATION_MODE_LINEAR);
    dc->SetTransform(m);
}

}  // namespace lg
