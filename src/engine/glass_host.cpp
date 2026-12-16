// glass_host.cpp —— GlassHost（背景源）与 PaintGlass（玻璃绘制）实现。
// 折射路径：宿主背景（锐利/磨砂两张效果图，已在目标像素空间）→ 液态玻璃自定义效果 → DrawImage。
// 坐标约定参照 D:\pulse：玻璃效果在恒等变换、物理像素下绘制，绘制后恢复调用方变换。
#include "lg/GlassHost.h"
#include "lg/Window.h"
#include "runtime/hosted.h"
#include "engine/gather_effect.h"
#include "engine/glass_effect.h"
#include "engine/host_state.h"
#include "engine/icons.h"
#include "engine/typography.h"
#include "engine/shader_bridge.h"
#include "lg/Core.h"
#include <d2d1effects.h>
#include <wincodec.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

namespace {
// 叠层文字的区域名：用用户的区域（zh-CN 等），DirectWrite 才会给没有中文字形的叠层字体
// 回退到对应语言的界面字体（微软雅黑）；空区域名会回退成宋体一类的字体。
const wchar_t* OverlayLocale() {
    static wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    static const bool ok = GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0;
    return ok ? name : L"";
}
} // namespace

namespace lg {
namespace engine {

namespace {

bool AxisAligned(const D2D1_MATRIX_3X2_F& m) noexcept {
    return std::fabs(m._12) < 1e-4f && std::fabs(m._21) < 1e-4f && m._11 > 0.0f && m._22 > 0.0f;
}

D2D1_RECT_F ToPx(const D2D1_MATRIX_3X2_F& m, const lg::Rect& r) noexcept {
    return D2D1::RectF(r.x * m._11 + m._31, r.y * m._22 + m._32, r.Right() * m._11 + m._31,
                       r.Bottom() * m._22 + m._32);
}

// WIC 解码图片为 D2D 位图（预乘 BGRA）：文件路径或内存数据二选一；长边超过 kMaxImageSide 时先高质量缩小。
constexpr UINT kMaxImageSide = 4096;
ComPtr<ID2D1Bitmap1> LoadImageBitmap(lg::Painter& painter, const std::wstring& path,
                                     const std::vector<uint8_t>* data) {
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic)))) {
        return {};
    }
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICStream> stream;
    if (data) {
        if (data->empty() || data->size() > UINT32_MAX || FAILED(wic->CreateStream(&stream)) ||
            FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data->data()),
                                                static_cast<DWORD>(data->size()))) ||
            FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr,
                                                WICDecodeMetadataCacheOnDemand, &decoder))) {
            return {};
        }
    } else if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnDemand, &decoder))) {
        return {};
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return {};
    UINT fw = 0, fh = 0;
    if (FAILED(frame->GetSize(&fw, &fh)) || fw == 0 || fh == 0) return {};
    ComPtr<IWICBitmapSource> source = frame;
    if (std::max(fw, fh) > kMaxImageSide) {
        const double k = static_cast<double>(kMaxImageSide) / std::max(fw, fh);
        const UINT sw = std::max(1u, static_cast<UINT>(fw * k + 0.5));
        const UINT sh = std::max(1u, static_cast<UINT>(fh * k + 0.5));
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(wic->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(frame.Get(), sw, sh, WICBitmapInterpolationModeFant))) {
            return {};
        }
        source = scaler;
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(wic->CreateFormatConverter(&converter))) return {};
    if (FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeMedianCut))) {
        return {};
    }
    // 直接把 WIC 源交给 D2D 可能一直占用原文件。只上传缩放后的像素，离开本函数即释放解码器和文件。
    UINT w = 0, h = 0;
    if (FAILED(converter->GetSize(&w, &h)) || !w || !h || std::max(w, h) > kMaxImageSide) return {};
    const UINT stride = w * 4;
    const UINT bytes = stride * h;
    std::unique_ptr<BYTE[]> pixels(new (std::nothrow) BYTE[bytes]);
    if (!pixels || FAILED(converter->CopyPixels(nullptr, stride, bytes, pixels.get()))) return {};
    ComPtr<ID2D1Bitmap1> bitmap;
    bitmap.Attach(painter.CreateBitmapBgra(w, h, pixels.get(), stride));
    return bitmap;
}

// 与 lg::Painter::DrawShader 相同的常量映射（保持同参数同画面）。
void FillBackdropConstants(lg::engine::ShaderConstants& c, const lg::ShaderParams& params, float w,
                         float h, float dpi, float time) {
    c = {};
    c.size[0] = w;
    c.size[1] = h;
    constexpr float kTimeWrap = 3600.0f;
    const float t = std::fmod(time, kTimeWrap);
    c.time = t < 0.0f ? t + kTimeWrap : t;
    c.kind = static_cast<float>(params.kind);
    c.scale = std::max(0.05f, params.scale);
    c.intensity = std::clamp(params.intensity, 0.0f, 1.0f);
    c.grain = std::clamp(params.grain, 0.0f, 1.0f);
    c.seed = params.seed;
    c.center[0] = params.center.x;
    c.center[1] = params.center.y;
    c.dpi = std::max(0.25f, dpi);
    c.tint[0] = params.tint.r;
    c.tint[1] = params.tint.g;
    c.tint[2] = params.tint.b;
    c.tint[3] = params.tint.a;
    const lg::ShaderPalette& pal = params.palette;
    const uint8_t count = std::min<uint8_t>(pal.count, static_cast<uint8_t>(lg::kShaderMaxColors));
    c.color_count = static_cast<float>(count);
    for (uint8_t i = 0; i < count; ++i) {
        c.colors[i][0] = pal.colors[i].r;
        c.colors[i][1] = pal.colors[i].g;
        c.colors[i][2] = pal.colors[i].b;
        c.colors[i][3] = std::clamp(pal.colors[i].a, 0.0f, 1.0f);
    }
    c.back[0] = pal.back.r;
    c.back[1] = pal.back.g;
    c.back[2] = pal.back.b;
    c.back[3] = std::clamp(pal.back.a, 0.0f, 1.0f);
    const lg::ShaderShape& s = params.shape;
    c.distortion = std::clamp(s.distortion, 0.0f, 1.0f);
    c.swirl = std::clamp(s.swirl, 0.0f, 1.0f);
    c.repetition = std::clamp(s.repetition, 1.0f, 10.0f);
    c.softness = std::clamp(s.softness, 0.0f, 1.0f);
    c.shift_red = std::clamp(s.shift_red, -1.0f, 1.0f);
    c.shift_blue = std::clamp(s.shift_blue, -1.0f, 1.0f);
    c.metal_distortion = std::clamp(s.metal_distortion, 0.0f, 1.0f);
    c.contour = std::clamp(s.contour, 0.0f, 1.0f);
    c.angle = s.angle;
}

} // namespace

void HostState::ResetImage() {
    bitmap_source = {};
    image.Reset();
    image_failed = image_ready = false;
    backdrop_valid = false;   // a new image can reuse the old bitmap's address
}

void HostState::ResetDevice() {
    backdrop_valid = false;
    backdrop = {};
    shader.Reset();
    place.Reset();
    flood.Reset();
    blur.Reset();
    veil_flood.Reset();
    veil_comp.Reset();
    image.Reset();
    image_failed = image_ready = false;
    shader_failed = false;
    sharp.Reset();
    frost.Reset();
    slots.clear();
    cursor = 0;
    glass_failed = false;
    aux.Reset();
    aux_brush.Reset();
    round_stroke.Reset();
    aux_failed = false;
    spill_stops.clear();
    formats.clear();
    frame_ready = false;
    gather.field.Reset();
    gather.fw = gather.fh = 0;
    gather.fx.Reset();
    for (auto& e : gather.soft) e.Reset();
    gather.failed = false;
    // 换页中途丢了设备：页面图没了，直接放开（DrawSweepUnder 看到 Run 没图就结束）。
    for (auto& e : sweep.pages) e.Reset();
    for (auto& e : sweep.blurred) e.Reset();
    sweep.fx.Reset();
    sweep.dot.Reset();
    sweep.pw = sweep.ph = 0;
    sweep.failed = false;
}

void HostState::BeginFrame(ID2D1DeviceContext2* context, void* identity) {
    if (identity != device) {
        ResetDevice();
        device = identity;
    }
    dc = context;
    // 上一帧画过玻璃却没经过 DrawOverlay（宿主不走 GlassHost 的叠层）：在这里合并登记表，
    // 这一帧先画的邻居就能拿到上一帧后画的实色玻璃的颜色。一块玻璃都没画的空帧不合并
    // （同一帧里背景源被准备两次时，第二次不该把刚登记的发色玻璃当成“已消失”）。
    if (!spill_merged && cursor > 0) EndSpillFrame();
    spill_merged = false;
    cursor = 0;
    frame_ready = false;
    spill_now.clear();
}

HostState::Slot* HostState::AcquireSlot() {
    if (glass_failed || !dc) return nullptr;
    if (cursor < slots.size()) return &slots[cursor++];
    Slot slot;
    ID2D1Effect* raw = CreateGlassEffect(dc);
    if (!raw) {
        glass_failed = true;
        return nullptr;
    }
    slot.glass.Attach(raw);
    slots.push_back(std::move(slot));
    return &slots[cursor++];
}

namespace {

// FNV-1a，内容层缓存键。
struct Hasher {
    uint64_t h = 1469598103934665603ull;
    void Bytes(const void* p, size_t n) noexcept {
        const auto* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; ++i) {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    }
    void F(float v) noexcept {
        const int32_t q = static_cast<int32_t>(std::lround(v * 64.0f));
        Bytes(&q, sizeof(q));
    }
    void C(lg::Color c) noexcept {
        F(c.r);
        F(c.g);
        F(c.b);
        F(c.a);
    }
};

D2D1_COLOR_F ToD2D(lg::Color c) noexcept { return D2D1::ColorF(c.r, c.g, c.b, c.a); }

// Pulse ComputeGlassTint（liquid_glass_params.h，bg_luminance 未知）。
void PulseTint(bool dark_mode, float opacity_percent, float frost_percent, bool clear_mode, float out_rgb[3],
               float& out_op) noexcept {
    const float pct = std::clamp(opacity_percent, 0.0f, 100.0f);
    if (dark_mode) {
        out_rgb[0] = 0.08f, out_rgb[1] = 0.10f, out_rgb[2] = 0.15f;
    } else {
        out_rgb[0] = 0.97f, out_rgb[1] = 0.98f, out_rgb[2] = 1.00f;
    }
    if (pct <= 0.0f) {
        out_op = 0.0f;
        return;
    }
    const float frost_f = std::clamp(frost_percent / 100.0f, 0.0f, 1.0f);
    const float op_f = std::clamp((pct - 25.0f) / 75.0f, 0.0f, 1.0f);
    const float body = frost_f * (0.55f + 0.45f * op_f);
    out_op = clear_mode ? (0.02f + 0.06f * op_f)
                        : (dark_mode ? (0.04f + 0.06f * op_f + 0.24f * body)
                                     : (0.03f + 0.05f * op_f + 0.22f * body));
}

void Set4(float* d, float a, float b, float c, float e) noexcept {
    d[0] = a;
    d[1] = b;
    d[2] = c;
    d[3] = e;
}

} // namespace

bool HostState::RenderUnder(Slot& slot, const GlassPaint& g, const D2D1_MATRIX_3X2_F& m, int ox, int oy,
                            uint32_t w, uint32_t h) {
    if (aux_failed || !dc) return false;
    const int count = std::clamp(g.overlay_count, 0, kMaxGlassOverlays);
    Hasher hs;
    hs.Bytes(&w, sizeof(w));
    hs.Bytes(&h, sizeof(h));
    hs.F(m._11);
    const uint32_t font_gen = engine::FontGeneration();
    hs.Bytes(&font_gen, sizeof(font_gen));
    for (int i = 0; i < count; ++i) {
        const GlassOverlay& o = g.overlays[i];
        const uint8_t k = static_cast<uint8_t>(o.kind);
        hs.Bytes(&k, 1);
        hs.F(o.rect.x * m._11 + m._31 - ox);
        hs.F(o.rect.y * m._22 + m._32 - oy);
        hs.F(o.rect.w);
        hs.F(o.rect.h);
        hs.F(o.radius);
        hs.F(o.angle);
        hs.C(o.color);
        hs.F(o.font_size);
        hs.Bytes(&o.font_weight, sizeof(o.font_weight));
        hs.F(o.progress);
        hs.F(o.stroke);
        const uint16_t ic = static_cast<uint16_t>(o.icon);
        hs.Bytes(&ic, sizeof(ic));
        hs.Bytes(&o.fill, sizeof(o.fill));
        if (!o.text.empty()) hs.Bytes(o.text.data(), o.text.size() * sizeof(wchar_t));
        if (o.kind == OverlayKind::Gradient && o.stops) {
            const int sn = std::clamp(o.stop_count, 0, 16);
            for (int j = 0; j < sn; ++j) hs.C(o.stops[j]);
            hs.Bytes(&o.vertical, sizeof(o.vertical));
        }
        if (o.kind == OverlayKind::Polygon && o.points) {
            for (int j = 0; j < o.point_count; ++j) {
                hs.F(o.points[j].x * m._11 + m._31 - ox);
                hs.F(o.points[j].y * m._22 + m._32 - oy);
            }
        }
        if (o.kind == OverlayKind::Bitmap) {
            // 位图对象换了（新的瓦片 / 内容）就是新指针；源矩形一并入键。
            const uintptr_t bp = reinterpret_cast<uintptr_t>(o.bitmap);
            hs.Bytes(&bp, sizeof(bp));
            hs.F(o.src.x);
            hs.F(o.src.y);
            hs.F(o.src.w);
            hs.F(o.src.h);
        }
        if (o.clip.w > 0.0f && o.clip.h > 0.0f) {
            hs.F(o.clip.x * m._11 + m._31 - ox);
            hs.F(o.clip.y * m._22 + m._32 - oy);
            hs.F(o.clip.w);
            hs.F(o.clip.h);
        }
        if (o.mask_x1 > o.mask_x0) {
            hs.F(o.mask_x0 * m._11 + m._31 - ox);
            hs.F(o.mask_x1 * m._11 + m._31 - ox);
        }
    }
    if (slot.under && slot.under_key == hs.h && slot.under_w == w && slot.under_h == h) return true;

    if (!aux) {
        ComPtr<ID2D1Device> device_obj;
        dc->GetDevice(&device_obj);
        if (!device_obj ||
            FAILED(device_obj->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &aux))) {
            aux_failed = true;
            return false;
        }
        aux->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
        aux->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        aux->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        ComPtr<ID2D1Factory> factory;
        aux->GetFactory(&factory);
        if (factory) {
            const D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            factory->CreateStrokeStyle(sp, nullptr, 0, &round_stroke);
        }
    }
    if (!aux_brush && FAILED(aux->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), &aux_brush))) {
        aux_failed = true;
        return false;
    }
    if (!slot.under || slot.under_w < w || slot.under_h < h || slot.under_w > w * 2 || slot.under_h > h * 2) {
        slot.under.Reset();
        const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        if (FAILED(aux->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, props, &slot.under))) return false;
    }
    slot.under_w = w;
    slot.under_h = h;
    // 位图可能比需要的大：用实际尺寸记录，平移后多余部分是透明的。
    const D2D1_SIZE_U real = slot.under->GetPixelSize();
    slot.under_w = real.width;
    slot.under_h = real.height;

    const float s = m._11;
    aux->SetTarget(slot.under.Get());
    aux->BeginDraw();
    aux->SetTransform(D2D1::Matrix3x2F::Identity());
    aux->Clear(D2D1::ColorF(0, 0, 0, 0));
    for (int i = 0; i < count; ++i) {
        const GlassOverlay& o = g.overlays[i];
        const float l = o.rect.x * m._11 + m._31 - ox;
        const float t = o.rect.y * m._22 + m._32 - oy;
        const float rw = o.rect.w * s, rh = o.rect.h * s;
        aux_brush->SetColor(ToD2D(o.color));
        // 裁剪 / 左右渐隐：包一层 Layer（contentBounds = 裁剪，opacityBrush = 透明→黑→透明 的水平渐变）。
        const bool clipped = o.clip.w > 0.0f && o.clip.h > 0.0f;
        const bool masked = o.mask_x1 > o.mask_x0;
        bool layered = false;
        if (clipped || masked) {
            D2D1_RECT_F bounds = D2D1::InfiniteRect();
            if (clipped) {
                const float cl = o.clip.x * m._11 + m._31 - ox, ct = o.clip.y * m._22 + m._32 - oy;
                bounds = D2D1::RectF(cl, ct, cl + o.clip.w * s, ct + o.clip.h * s);
            }
            ComPtr<ID2D1LinearGradientBrush> fade;
            if (masked) {
                const D2D1_GRADIENT_STOP gs[3] = {{0.0f, D2D1::ColorF(0, 0, 0, 0)}, {0.5f, D2D1::ColorF(0, 0, 0, 1)},
                                                  {1.0f, D2D1::ColorF(0, 0, 0, 0)}};
                ComPtr<ID2D1GradientStopCollection> coll;
                const float x0 = o.mask_x0 * m._11 + m._31 - ox, x1 = o.mask_x1 * m._11 + m._31 - ox;
                if (FAILED(aux->CreateGradientStopCollection(gs, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &coll)) ||
                    FAILED(aux->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(x0, 0.0f), D2D1::Point2F(x1, 0.0f)), coll.Get(),
                        &fade))) {
                    continue;
                }
            }
            aux->PushLayer(D2D1::LayerParameters1(bounds, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                  D2D1::IdentityMatrix(), 1.0f, fade.Get(), D2D1_LAYER_OPTIONS1_NONE),
                           nullptr);
            layered = true;
        }
        switch (o.kind) {
        case OverlayKind::Polygon: {
            if (!o.points || o.point_count < 3) break;
            ComPtr<ID2D1Factory> factory;
            aux->GetFactory(&factory);
            ComPtr<ID2D1PathGeometry> geo;
            ComPtr<ID2D1GeometrySink> sink;
            if (!factory || FAILED(factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) break;
            auto px = [&](const lg::Point& q) {
                return D2D1::Point2F(q.x * m._11 + m._31 - ox, q.y * m._22 + m._32 - oy);
            };
            sink->BeginFigure(px(o.points[0]), D2D1_FIGURE_BEGIN_FILLED);
            for (int j = 1; j < o.point_count; ++j) sink->AddLine(px(o.points[j]));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) aux->FillGeometry(geo.Get(), aux_brush.Get());
            break;
        }
        case OverlayKind::Bitmap: {
            if (!o.bitmap || rw <= 0.0f || rh <= 0.0f) break;
            const D2D1_RECT_F dst = D2D1::RectF(l, t, l + rw, t + rh);
            D2D1_RECT_F srect{};
            const bool part = o.src.w > 0.0f && o.src.h > 0.0f;
            if (part) srect = D2D1::RectF(o.src.x, o.src.y, o.src.x + o.src.w, o.src.y + o.src.h);
            aux->DrawBitmap(o.bitmap, dst, std::clamp(o.progress, 0.0f, 1.0f),
                            D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, part ? &srect : nullptr, nullptr);
            break;
        }
        case OverlayKind::Rect: {
            const float rad = std::clamp(o.radius * s, 0.0f, std::min(rw, rh) * 0.5f);
            if (o.angle != 0.0f) {
                aux->SetTransform(D2D1::Matrix3x2F::Rotation(o.angle, D2D1::Point2F(l + rw * 0.5f, t + rh * 0.5f)));
            }
            aux->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(l, t, l + rw, t + rh), rad, rad),
                                      aux_brush.Get());
            if (o.angle != 0.0f) aux->SetTransform(D2D1::Matrix3x2F::Identity());
            break;
        }
        case OverlayKind::Gradient: {
            const int sn = std::clamp(o.stop_count, 0, 16);
            if (!o.stops || sn < 2) break;
            D2D1_GRADIENT_STOP gs[16];
            for (int j = 0; j < sn; ++j) {
                gs[j].position = static_cast<float>(j) / static_cast<float>(sn - 1);
                gs[j].color = ToD2D(o.stops[j]);
            }
            ComPtr<ID2D1GradientStopCollection> coll;
            ComPtr<ID2D1LinearGradientBrush> lin;
            const D2D1_POINT_2F p0 = D2D1::Point2F(l, t);
            const D2D1_POINT_2F p1 = o.vertical ? D2D1::Point2F(l, t + rh) : D2D1::Point2F(l + rw, t);
            if (SUCCEEDED(aux->CreateGradientStopCollection(gs, static_cast<UINT32>(sn), D2D1_GAMMA_2_2,
                                                            D2D1_EXTEND_MODE_CLAMP, &coll)) &&
                SUCCEEDED(aux->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(p0, p1), coll.Get(), &lin))) {
                const float rad = std::clamp(o.radius * s, 0.0f, std::min(rw, rh) * 0.5f);
                aux->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(l, t, l + rw, t + rh), rad, rad), lin.Get());
            }
            break;
        }
        case OverlayKind::Ring: {
            const float sw = std::max(0.5f, (o.stroke > 0.0f ? o.stroke : 1.5f) * s);
            aux->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(l + rw * 0.5f, t + rh * 0.5f), rw * 0.5f - sw * 0.5f,
                                           rh * 0.5f - sw * 0.5f),
                             aux_brush.Get(), sw);
            break;
        }
        case OverlayKind::Check: {
            // Checkbox.tsx：三点折线，线宽 b × 0.13，圆头圆角，按 progress 描出。
            const float b = std::min(rw, rh);
            const float cx = l + rw * 0.5f, cy = t + rh * 0.5f;
            const D2D1_POINT_2F p0 = D2D1::Point2F(cx - 0.27f * b, cy + 0.02f * b);
            const D2D1_POINT_2F p1 = D2D1::Point2F(cx - 0.08f * b, cy + 0.20f * b);
            const D2D1_POINT_2F p2 = D2D1::Point2F(cx + 0.29f * b, cy - 0.20f * b);
            const float l1 = std::hypot(p1.x - p0.x, p1.y - p0.y);
            const float l2 = std::hypot(p2.x - p1.x, p2.y - p1.y);
            float left = std::clamp(o.progress, 0.0f, 1.0f) * (l1 + l2);
            const float sw = o.stroke > 0.0f ? o.stroke * s : b * 0.13f;
            if (left <= 0.01f) break;
            const float f1 = std::min(1.0f, left / std::max(l1, 1e-3f));
            aux->DrawLine(p0, D2D1::Point2F(p0.x + (p1.x - p0.x) * f1, p0.y + (p1.y - p0.y) * f1),
                          aux_brush.Get(), sw, round_stroke.Get());
            left -= l1;
            if (left > 0.0f) {
                const float f2 = std::min(1.0f, left / std::max(l2, 1e-3f));
                aux->DrawLine(p1, D2D1::Point2F(p1.x + (p2.x - p1.x) * f2, p1.y + (p2.y - p1.y) * f2),
                              aux_brush.Get(), sw, round_stroke.Get());
            }
            break;
        }
        case OverlayKind::Icon: {
            // aux 为像素单位、单位变换：rect 已换算成像素，描边宽按图标缩放随之变化。
            engine::DrawIconOn(aux.Get(), aux_brush.Get(), o.icon, D2D1::RectF(l, t, l + rw, t + rh), o.stroke,
                               o.fill);
            break;
        }
        case OverlayKind::Text: {
            if (o.text.empty()) break;
            if (!dwrite &&
                FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           reinterpret_cast<IUnknown**>(dwrite.GetAddressOf())))) {
                break;
            }
            // lg::AddFont / SetOverlayFontFamily 变化时丢弃格式缓存。
            if (formats_gen != font_gen) {
                formats.clear();
                formats_gen = font_gen;
            }
            const float size_px = std::max(1.0f, o.font_size * s);
            const uint32_t fkey = (static_cast<uint32_t>(std::lround(size_px * 4.0f)) << 12) ^ o.font_weight;
            IDWriteTextFormat* fmt = nullptr;
            if (auto it = formats.find(fkey); it != formats.end()) {
                fmt = it->second.Get();
            } else {
                if (formats.size() > 32) formats.clear();
                ComPtr<IDWriteTextFormat> created;
                IDWriteFontCollection* collection = nullptr;
                const wchar_t* family = engine::OverlayFont(dwrite.Get(), &collection);
                if (SUCCEEDED(dwrite->CreateTextFormat(family, collection,
                                                       static_cast<DWRITE_FONT_WEIGHT>(o.font_weight),
                                                       DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                       size_px, OverlayLocale(), &created))) {
                    created->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                    created->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    created->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                    fmt = created.Get();
                    formats.emplace(fkey, std::move(created));
                }
            }
            if (fmt) {
                // 用 DrawTextLayout：<windows.h> 的 DrawText 宏会把 ID2D1RenderTarget::DrawText 改名为
                // DrawTextW，而 LUMEN 的 win_undef.h 又会撤销该宏，直接调用 DrawText 在两种状态下都不可靠。
                ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(dwrite->CreateTextLayout(o.text.data(), static_cast<UINT32>(o.text.size()), fmt,
                                                       std::max(1.0f, rw), std::max(1.0f, rh), &layout))) {
                    aux->DrawTextLayout(D2D1::Point2F(l, t), layout.Get(), aux_brush.Get(),
                                        D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
                }
            }
            break;
        }
        }
        if (layered) aux->PopLayer();
    }
    const HRESULT hr = aux->EndDraw();
    aux->SetTarget(nullptr);
    if (FAILED(hr)) {
        slot.under.Reset();
        slot.under_key = 0;
        return false;
    }
    slot.under_key = hs.h;
    return true;
}

bool HostState::DrawGlass(lg::Painter& painter, const GlassPaint& g) {
    ID2D1DeviceContext2* context = painter.DeviceContext();
    if (!frame_ready || !context || context != dc || !sharp) return false;
    D2D1_MATRIX_3X2_F m{};
    context->GetTransform(&m);
    if (!AxisAligned(m)) return false;
    const float s = m._11;
    const lg::Rect& r = g.shape.rect;
    if (r.w < 2.0f || r.h < 2.0f || g.alpha <= 0.001f) return true;

    Slot* slot = AcquireSlot();
    if (!slot) return false;

    const Material& mat = g.material;
    const D2D1_RECT_F px = ToPx(m, r);
    const float wpx = px.right - px.left, hpx = px.bottom - px.top;
    const float min_px = std::min(wpx, hpx);
    const float radius = std::clamp(g.shape.radius * s, 0.5f, min_px * 0.5f);
    const int nb = g.neighbors ? std::clamp(g.neighbor_count, 0, kMaxGlassNeighbors) : 0;
    const bool dark = g.dark;
    const lg::Color surface = g.surface.a > 0.0f ? g.surface : (dark ? tokens::kDarkBg : tokens::kLightBg);
    constexpr float kDeg = 0.01745329252f;

    GlassConstants c{};
    Set4(c.rect, px.left, px.top, wpx, hpx);
    c.tint[2] = std::clamp(g.alpha, 0.0f, 1.0f);

    // 邻居与融合输出区
    float* nbs[4] = {c.nb0, c.nb1, c.nb2, c.nb3};
    float bl = px.left, bt = px.top, br = px.right, bb = px.bottom;
    for (int i = 0; i < nb; ++i) {
        const D2D1_RECT_F q = ToPx(m, g.neighbors[i].rect);
        const float qw = q.right - q.left, qh = q.bottom - q.top;
        Set4(nbs[i], q.left + qw * 0.5f, q.top + qh * 0.5f, qw * 0.5f, qh * 0.5f);
        c.radii[i] = std::clamp(g.neighbors[i].radius * s, 0.5f, std::min(qw, qh) * 0.5f);
        bl = std::min(bl, q.left);
        bt = std::min(bt, q.top);
        br = std::max(br, q.right);
        bb = std::max(bb, q.bottom);
    }
    c.nb[0] = static_cast<float>(nb);

    // ---- Kit 透镜（Kit 光学本身；Pulse/Studio 也用它的投影）----
    kit::Lens lens;
    if (g.has_lens) {
        lens = g.lens;
    } else {
        kit::LayerLook look;
        look.tint = mat.tint;
        look.refraction = mat.refraction;
        look.dispersion = mat.dispersion;
        look.magnify = mat.magnify;
        look.light = mat.light;
        look.shadow = mat.shadow;
        look.rim = mat.rim;
        look.fresnel = mat.fresnel;
        look.inner = mat.inner;
        look.reflection = mat.reflection;
        look.caustic = mat.caustic;
        look.bevel = mat.bevel;
        look.clear_blur = mat.clear_blur;
        look.clear_blur_edge = mat.clear_blur_edge;
        lens = kit::LayerLens(g.rest_height > 0.0f ? g.rest_height : r.h, g.press, look);
    }
    const float u = std::max(0.02f, lens.unit * s);
    const bool pill = radius >= min_px * 0.5f - 0.75f;
    const float shadow_soft = lens.shadow_softness * u;
    const float shadow_off = lens.shadow_offset * u;
    Set4(c.k_shadow, std::max(0.0f, lens.shadow_opacity), std::max(1.0f, shadow_soft), shadow_off, 0.0f);
    c.k_geo[0] = u;
    c.shape[0] = radius;   // 所有光学共用的圆角（Kit 分支此前漏写，导致方角）

    float input_pad = 4.0f;
    bool emits = false;     // 实色玻璃：登记为映色光源
    lg::Color emit{};
    const float aim_mix = mat.cursor_light ? std::clamp(g.light.aim_mix, 0.0f, 1.0f) : 0.0f;

    if (mat.optics == GlassOptics::Kit) {
        KitMode mode = g.mode;
        if (mode == KitMode::Auto) mode = mat.tinted ? KitMode::Tinted : KitMode::Refract;
        const bool radial = mode == KitMode::Radial;
        float bevel_px = std::max(lens.bevel * u, 2.0f * u);
        if (!pill) bevel_px = std::min(bevel_px, radius * 1.2f);
        const float band_px = (!pill && lens.band > 0.0f) ? lens.band * u : 0.0f;
        const float bend_depth = lens.bend_depth > 0.0f ? lens.bend_depth : (radial ? 0.7f : 1.0f);
        const float bend_curve = lens.bend_curve > 0.0f ? lens.bend_curve : (radial ? 12.0f : 1.6f);
        Set4(c.k_geo, u, bevel_px, band_px, 0.35f * bend_depth);
        Set4(c.k_bend, lens.refract * u, std::max(0.0f, lens.mag), std::max(0.0f, lens.disp), bend_curve);
        Set4(c.k_blur, lens.blur_center, lens.blur_edge, 0.0f, std::max(0.5f, mat.frost_lod));
        const float mode_f = mode == KitMode::Tinted ? 0.0f : (radial ? 2.0f : 1.0f);
        Set4(c.k_cover, std::clamp(lens.frost, 0.0f, 1.0f), lens.edge_clear, mode_f,
             radial ? 1.5f * mat.saturation : mat.saturation);
        lg::Color cover = mat.color;
        if (mode == KitMode::Tinted) {
            // 网站：实色玻璃的颜色 = mixRgb(页面底色, 填充色, 填充 alpha)。
            const float ca = cover.a <= 0.0f ? 1.0f : std::clamp(cover.a, 0.0f, 1.0f);
            cover = {surface.r + (cover.r - surface.r) * ca, surface.g + (cover.g - surface.g) * ca,
                     surface.b + (cover.b - surface.b) * ca, 1.0f};
            emits = true;
            emit = cover;
        } else if ((mode == KitMode::Refract || radial) && cover.a <= 0.0f) {
            // 卡片（Radial）同样走自动覆盖色：此前只判 Refract，卡片在暗页仍是白色。
            // 网站：清透玻璃的覆盖色——亮页白、暗页黑（卡片暗色为 #282828）。
            cover = dark ? (radial ? lg::Color{0.157f, 0.157f, 0.157f, 1.0f} : lg::Color{0, 0, 0, 1})
                         : lg::Color{1, 1, 1, 1};
        }
        if (lens.runtime_palette && mode == KitMode::Refract) {
            Set4(c.k_fc, lens.frost_center.r, lens.frost_center.g, lens.frost_center.b, 1.0f);
            Set4(c.k_fe, lens.frost_edge.r, lens.frost_edge.g, lens.frost_edge.b, lens.top_base);
        } else {
            Set4(c.k_fc, cover.r, cover.g, cover.b, lens.runtime_palette ? 1.0f : 0.0f);
            Set4(c.k_fe, cover.r, cover.g, cover.b, lens.top_base);
        }
        Set4(c.k_light, lens.rim, lens.caustic, lens.inner, lens.top_refl);
        Set4(c.k_light2, lens.fresnel, 1.0f, aim_mix, g.light.aim);
        Set4(c.k_glow, g.light.glow.x * s, g.light.glow.y * s, std::max(1.0f, g.light.glow_radius * s),
             std::max(0.0f, g.light.glow_amount));
        Set4(c.k_plight, g.light.light.x * s, g.light.light.y * s, std::max(1.0f, g.light.light_radius * s),
             std::clamp(g.light.light_white, 0.0f, 1.0f));
        Set4(c.k_line, mat.line.r, mat.line.g, mat.line.b, std::clamp(mat.line.a, 0.0f, 1.0f));
        const float host_w = host_px.right - host_px.left, host_h = host_px.bottom - host_px.top;
        const float rad_x = radial ? g.radial * host_w : 0.0f, rad_y = radial ? g.radial * host_h : 0.0f;
        Set4(c.k_misc, std::max(1.0f, s), rad_x, rad_y, s);
        Set4(c.k_surface, surface.r, surface.g, surface.b, std::clamp(mat.outline, 0.0f, 1.0f));
        c.ranges[3] = std::max(0.0f, g.smooth_k * s);
        // Kit 不用 Pulse 的 c_disp：融合颈部（lg_glass.hlsl K.fuse）。
        if (nb > 0 && g.neck_w > 0.0f) Set4(c.disp, g.neck_x * m._11 + m._31, g.neck_w * s, 0.0f, 0.0f);
        c.engine[0] = 2.0f;
        const float half_max = std::max(wpx, hpx) * 0.5f;
        input_pad = lens.refract * u * (1.0f + lens.disp * 0.35f) + lens.mag * half_max + std::max(rad_x, rad_y) + 4.0f;
    } else {
        // ---- Pulse：MakeGlassDrawPlan 逐行移植（DIP → 像素，atlas_shift = 0）----
        const float min_dim_dip = std::min(r.w, r.h);
        const float max_bezel_dip = std::max(2.0f, min_dim_dip * 0.46f - 0.5f);
        const float base_bezel_dip = std::min(std::clamp(mat.thickness, 6.0f, 64.0f), max_bezel_dip);
        const float press = std::clamp(g.press, -0.35f, 1.0f);
        const float bezel_scale = std::clamp(1.0f + 0.16f * press, 0.82f, 1.25f);
        float bezel = std::clamp(base_bezel_dip * s * bezel_scale, 2.0f * s, std::max(2.0f * s, min_px * 0.48f));
        const float refr_scale = std::clamp(1.0f + 0.25f * press, 0.72f, 1.35f);
        float ior = std::clamp(mat.ior + 0.10f * press, 1.04f, 2.45f);
        const float hover = aim_mix;   // 指针在玻璃上 = elevated_hover
        const float lift = 1.0f + 0.15f * hover;
        float disp_gain = std::clamp(mat.pulse_dispersion, 0.0f, 35.0f);
        const float frost = std::clamp(mat.pulse_frost, 0.0f, 1.0f);
        float base_rad = (std::clamp(mat.glare_angle, -180.0f, 180.0f) - 90.0f) * kDeg;
        if (hover > 0.0f) {
            float delta = std::atan2(std::sin(g.light.aim - base_rad), std::cos(g.light.aim - base_rad));
            delta = std::clamp(delta, -0.56f, 0.56f);   // ±32° 指针吸引
            base_rad += delta * hover;
        }
        const bool clear_mode = mat.clear_interior && frost <= 0.06f;
        const float glare_base = std::clamp(mat.glare, 0.0f, 1.25f);
        float glare_f = glare_base * lift;
        float fresnel_f = std::clamp(0.20f + 0.16f * glare_base, 0.08f, 0.52f) * lift;
        float glare_range = std::clamp(bezel * 0.42f, 7.0f * s, 18.0f * s);
        float fresnel_range = std::clamp(bezel * 0.28f, 5.5f * s, 14.0f * s);
        float tint_rgb[3];
        float tint_op = 0.0f;
        PulseTint(dark, mat.opacity, frost * 100.0f, clear_mode, tint_rgb, tint_op);
        float rim_alpha = dark ? (0.30f + 0.12f * hover) : (0.28f + 0.10f * hover);
        float opposite = 0.80f;
        float frost_v = frost;
        float clear_v = clear_mode ? 1.0f : 0.0f;
        c.engine[0] = 0.0f;
        if (mat.optics == GlassOptics::Studio) {
            // reference_mode：工作室参数原样（range 为参考像素，着色器按 reference_dpi 换算）。
            c.engine[0] = 1.0f;
            Set4(c.reference, 1.0f, 1080.0f, s, std::clamp(mat.blur_radius, 1.0f, 200.0f));
            Set4(c.controls, mat.fresnel_hardness / 100.0f, mat.glare_hardness / 100.0f,
                 mat.glare_convergence / 100.0f, mat.blur_edge ? 1.0f : 0.0f);
            bezel = mat.studio_thickness * s;
            ior = mat.studio_ior;
            disp_gain = mat.studio_dispersion;
            base_rad = mat.studio_glare_angle * kDeg;
            glare_f = mat.glare_factor / 100.0f;
            fresnel_f = mat.fresnel_factor / 100.0f;
            glare_range = mat.glare_range;
            fresnel_range = mat.fresnel_range;
            opposite = mat.glare_opposite / 100.0f;
            tint_rgb[0] = mat.studio_tint.r;
            tint_rgb[1] = mat.studio_tint.g;
            tint_rgb[2] = mat.studio_tint.b;
            tint_op = mat.studio_tint.a;
            rim_alpha = 0.0f;
            clear_v = 0.0f;
            frost_v = 1.0f;
        }
        const float lens_scale = bezel * 2.35f * refr_scale;
        Set4(c.shape, radius, bezel, ior, lens_scale);
        const float theta_i_max = std::asin(0.996f);
        const float theta_t_max = std::asin(0.996f / std::max(ior, 1.01f));
        const float max_snell = std::max(0.0f, -std::tan(theta_t_max - theta_i_max));
        const float disp_k = std::clamp(disp_gain * 0.022f, 0.0f, 0.72f);
        const float refraction_pad = std::ceil(lens_scale * max_snell * (1.0f + disp_k)) + 6.0f;
        Set4(c.disp, disp_gain, frost_v, base_rad, refraction_pad);
        Set4(c.glare, glare_f, fresnel_f, clear_v, 5.0f * s);
        Set4(c.ranges, glare_range, fresnel_range, dark ? 1.0f : 0.0f, nb > 0 ? bezel * 1.45f : 0.0f);
        c.nb[1] = opposite;
        c.nb[2] = tint_rgb[0];
        c.nb[3] = tint_rgb[1];
        c.tint[0] = tint_rgb[2];
        c.tint[1] = tint_op;
        c.tint[3] = rim_alpha;
        if (nb > 0) {
            // Pulse：融合桥外扩 bezel × 1.2 + k × 0.55 + 4，不超出两块的并集。
            const float bridge = bezel * 1.20f + c.ranges[3] * 0.55f + 4.0f;
            bl = std::max(bl, px.left - bridge);
            bt = std::max(bt, px.top - bridge);
            br = std::min(br, px.right + bridge);
            bb = std::min(bb, px.bottom + bridge);
        }
        input_pad = refraction_pad;
    }
    c.engine[1] = std::min(input_pad, 384.0f);

    // 输出区：玻璃（含融合）+ 投影范围。
    const float side = c.k_shadow[0] > 1e-4f ? shadow_soft * 1.5f + 2.0f : 1.0f;
    const float below = c.k_shadow[0] > 1e-4f ? shadow_off * 1.6f + shadow_soft * 1.5f + 2.0f : 1.0f;
    Set4(c.bounds, std::floor(bl - side), std::floor(bt - side), std::ceil(br + side), std::ceil(bb + below));

    // 折射源：宿主背景 + 透镜下方内容层。
    ID2D1Image* src_sharp = sharp.Get();
    ID2D1Image* src_frost = frost ? frost.Get() : sharp.Get();
    ComPtr<ID2D1Image> composed_sharp, composed_frost;
    const int overlays = g.overlays ? std::clamp(g.overlay_count, 0, kMaxGlassOverlays) : 0;
    if (overlays > 0) {
        const float pad = c.engine[1] + 4.0f;
        const int ox = static_cast<int>(std::floor(c.bounds[0] - pad));
        const int oy = static_cast<int>(std::floor(c.bounds[1] - pad));
        const uint32_t uw = static_cast<uint32_t>(std::clamp(std::ceil(c.bounds[2] + pad) - ox, 1.0f, 4096.0f));
        const uint32_t uh = static_cast<uint32_t>(std::clamp(std::ceil(c.bounds[3] + pad) - oy, 1.0f, 4096.0f));
        if (RenderUnder(*slot, g, m, ox, oy, uw, uh)) {
            bool ok = true;
            if (!slot->under_place) ok = SUCCEEDED(context->CreateEffect(CLSID_D2D12DAffineTransform, &slot->under_place));
            if (ok && !slot->comp_sharp) ok = SUCCEEDED(context->CreateEffect(CLSID_D2D1Composite, &slot->comp_sharp));
            if (ok && !slot->under_blur) ok = SUCCEEDED(context->CreateEffect(CLSID_D2D1GaussianBlur, &slot->under_blur));
            if (ok && !slot->comp_frost) ok = SUCCEEDED(context->CreateEffect(CLSID_D2D1Composite, &slot->comp_frost));
            if (ok) {
                slot->under_place->SetInput(0, slot->under.Get());
                slot->under_place->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX,
                                            D2D1::Matrix3x2F::Translation(static_cast<float>(ox), static_cast<float>(oy)));
                slot->comp_sharp->SetInput(0, sharp.Get());
                slot->comp_sharp->SetInputEffect(1, slot->under_place.Get());
                slot->comp_sharp->GetOutput(&composed_sharp);
                slot->under_blur->SetInputEffect(0, slot->under_place.Get());
                slot->under_blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, std::max(0.5f, frost_sd_px));
                slot->under_blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
                slot->comp_frost->SetInput(0, src_frost);
                slot->comp_frost->SetInputEffect(1, slot->under_blur.Get());
                slot->comp_frost->GetOutput(&composed_frost);
                src_sharp = composed_sharp.Get();
                src_frost = composed_frost.Get();
            }
        }
    }
    slot->glass->SetInput(0, src_sharp);
    slot->glass->SetInput(1, src_frost);
    if (!SetGlassConstants(slot->glass.Get(), c)) return false;

    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->DrawImage(slot->glass.Get(), D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    DrawSpill(context, px, radius, g, m);
    context->SetTransform(m);
    if (emits) {
        // 色度门：灰 / 白 / 黑的实色玻璃不映色；暗页提亮一点，映在深色玻璃上才看得见。
        const float hi = std::max({emit.r, emit.g, emit.b}), lo = std::min({emit.r, emit.g, emit.b});
        const float chroma = hi > 1e-3f ? (hi - lo) / hi : 0.0f;
        float gate = std::clamp((chroma - 0.18f) / (0.55f - 0.18f), 0.0f, 1.0f);
        gate = gate * gate * (3.0f - 2.0f * gate);
        const float strength = gate * std::clamp(g.alpha, 0.0f, 1.0f) * (dark ? 0.92f : 0.90f);
        if (strength > 0.02f) {
            lg::Color c = emit;
            const float lift = dark ? 0.22f : 0.06f;
            c = {c.r + (1.0f - c.r) * lift, c.g + (1.0f - c.g) * lift, c.b + (1.0f - c.b) * lift, 1.0f};
            const float extent = std::min(1.75f * min_px, 72.0f * s) + 2.0f;
            spill_now.push_back({px, extent, c, strength});
        }
    }
    return true;
}

namespace {

bool Overlaps(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

bool NearRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b, float tol) noexcept {
    return std::fabs(a.left - b.left) <= tol && std::fabs(a.top - b.top) <= tol &&
           std::fabs(a.right - b.right) <= tol && std::fabs(a.bottom - b.bottom) <= tol;
}

bool SameSpill(const HostState::Spill& a, const HostState::Spill& b) noexcept {
    return NearRect(a.px, b.px, 0.75f) && std::fabs(a.color.r - b.color.r) < 0.02f &&
           std::fabs(a.color.g - b.color.g) < 0.02f && std::fabs(a.color.b - b.color.b) < 0.02f &&
           std::fabs(a.strength - b.strength) < 0.03f;
}

} // namespace

void HostState::DrawSpill(ID2D1DeviceContext2* context, const D2D1_RECT_F& px, float radius, const GlassPaint& g,
                          const D2D1_MATRIX_3X2_F& m) {
    if (spill_reg.empty() && spill_now.empty()) return;
    const float s = std::max(0.01f, m._11);
    const float w = px.right - px.left, h = px.bottom - px.top;
    const float mind = std::min(w, h);
    if (mind < 6.0f * s) return;
    // 自己也是实色玻璃时只映三成（颜色叠颜色会脏）
    const float self = (g.material.tinted ? 0.3f : 1.0f) * std::clamp(g.alpha, 0.0f, 1.0f);
    D2D1_RECT_F fused[kMaxGlassNeighbors];
    int nf = 0;
    if (g.neighbors) {
        const int n = std::clamp(g.neighbor_count, 0, kMaxGlassNeighbors);
        for (int i = 0; i < n; ++i) fused[nf++] = ToPx(m, g.neighbors[i].rect);
    }
    const float cx = (px.left + px.right) * 0.5f, cy = (px.top + px.bottom) * 0.5f;
    auto paint = [&](const Spill& e) {
        // 相交 / 贴着：同一块、融合或叠在上面的玻璃，不映
        const float dx = std::max({0.0f, e.px.left - px.right, px.left - e.px.right});
        const float dy = std::max({0.0f, e.px.top - px.bottom, px.top - e.px.bottom});
        if (dx < 0.5f && dy < 0.5f) return;
        for (int i = 0; i < nf; ++i)
            if (NearRect(fused[i], e.px, 1.5f)) return;
        const float emind = std::min(e.px.right - e.px.left, e.px.bottom - e.px.top);
        // 只映贴得近的邻居（并排的按钮、分段）：间距 ≤ full 全强，到 reach 衰减为 0；
        // 上下两排之间（≈ 18 DIP）基本不映，免得一圈杂色。
        const float reach = std::min(20.0f * s, 0.7f * std::min(mind, emind));
        const float full = reach * 0.45f;
        const float d = std::sqrt(dx * dx + dy * dy);
        if (d >= reach) return;
        float t = std::clamp((d - full) / std::max(1.0f, reach - full), 0.0f, 1.0f);
        const float f = 1.0f - t * t * (3.0f - 2.0f * t);
        const float a = e.strength * f * self;
        if (a < 0.02f) return;
        // 光源：邻居外沿上离本块中心最近的点；半径不超出登记的范围（补画区靠它算）
        const float ex = std::clamp(cx, e.px.left, e.px.right), ey = std::clamp(cy, e.px.top, e.px.bottom);
        const float rr = std::max(2.0f, std::min(mind * 0.9f + d, e.extent - 2.0f));
        const uint32_t key = (static_cast<uint32_t>(std::lround(std::clamp(e.color.r, 0.0f, 1.0f) * 255.0f)) << 16) |
                             (static_cast<uint32_t>(std::lround(std::clamp(e.color.g, 0.0f, 1.0f) * 255.0f)) << 8) |
                             static_cast<uint32_t>(std::lround(std::clamp(e.color.b, 0.0f, 1.0f) * 255.0f));
        ID2D1GradientStopCollection* stops = nullptr;
        for (const SpillStops& k : spill_stops)
            if (k.key == key) stops = k.stops.Get();
        if (!stops) {
            if (spill_stops.size() >= 24) spill_stops.clear();
            // 径向衰减按平滑曲线取 9 个色标（(1-t²)² 再收尾），折线色标在放大后会看出一圈圈的阶。
            constexpr int kStops = 9;
            D2D1_GRADIENT_STOP gs[kStops];
            for (int i = 0; i < kStops; ++i) {
                const float t = static_cast<float>(i) / (kStops - 1);
                const float q = 1.0f - t * t;
                gs[i] = {t, D2D1::ColorF(e.color.r, e.color.g, e.color.b, q * q)};
            }
            SpillStops k;
            k.key = key;
            if (FAILED(context->CreateGradientStopCollection(gs, kStops, &k.stops))) return;
            stops = k.stops.Get();
            spill_stops.push_back(std::move(k));
        }
        ComPtr<ID2D1RadialGradientBrush> brush;
        if (FAILED(context->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(ex, ey), D2D1::Point2F(0.0f, 0.0f), rr, rr), stops,
                &brush)))
            return;
        // 沿圆角边缘的一圈：外沿一道清楚的色边，往里平滑淡出（像玻璃厚边把邻色折进来）。
        // 目标浓度 T(x)（x = 离外沿的距离，DIP）：一道锐边 + 一段长尾，尾巴末端平滑收到 0。
        // 用一组从外沿起、每层宽一个像素左右的叠套描边逼近：第 k 层盖住 [0, W_k]，
        // 叠在一起后 [W_(k-1), W_k) 处的浓度 = 1 - Π_(j≥k)(1 - o_j)，反解出每层的不透明度 o_k。
        // 以前是 4 道宽窄不一的描边，层与层之间的落差放大后就是一圈圈色阶。
        auto target = [](float x) {
            const float v = std::min(0.97f, 0.6f * std::exp(-x / 1.3f) + 0.45f * std::exp(-x / 4.2f));
            const float u = std::clamp((x - 7.0f) / 5.0f, 0.0f, 1.0f);
            return v * (1.0f - u * u * (3.0f - 2.0f * u));
        };
        constexpr float kReachDip = 12.0f;
        const float step = std::max(0.75f, std::min(1.0f, s)) / s;   // 每层约一个像素（DIP）
        const int layers = std::min(32, static_cast<int>(std::ceil(kReachDip / step)));
        float keep = 1.0f;   // Π_(j>k)(1 - o_j)：从最里层往外累
        for (int k = layers; k >= 1; --k) {
            const float w_dip = k * step;
            const float bw = w_dip * s, in = bw * 0.5f;
            if (bw >= mind * 0.5f) continue;   // 小玻璃：比半宽还宽的层不画
            const float tk = std::min(0.999f, a * target((k - 0.5f) * step));
            // (1 - o_k) = (1 - T_k) / Π_(j>k)(1 - o_j)
            const float o = std::clamp(1.0f - (1.0f - tk) / std::max(1e-4f, keep), 0.0f, 1.0f);
            keep *= (1.0f - o);
            if (o < 0.002f) continue;
            brush->SetOpacity(o);
            const float rad = std::max(0.0f, radius - in);
            context->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(px.left + in, px.top + in, px.right - in, px.bottom - in), rad, rad),
                brush.Get(), bw);
        }
    };
    for (const Spill& e : spill_now) paint(e);
    for (const Spill& e : spill_reg) {
        bool redrawn = false;   // 本帧已重画过的同一块：用新的
        for (const Spill& n : spill_now)
            if (Overlaps(n.px, e.px)) {
                redrawn = true;
                break;
            }
        if (!redrawn) paint(e);
    }
}

D2D1_RECT_F HostState::EndSpillFrame() {
    // 合并时去重：同一块玻璃一帧可能画两次（只留一份）；脏区外的旧条目若本帧其实重画过
    // （控件的绘制范围含阴影外扩，玻璃本身不在脏区里也会被画到）就用新的，不再并存——
    // 否则登记表里同一块发色玻璃越攒越多，邻居补画时被叠映好几遍，映色越来越浓、还带出脏区的直边。
    spill_next.clear();
    for (const Spill& n : spill_now) {
        bool dup = false;
        for (const Spill& x : spill_next)
            if (NearRect(x.px, n.px, 0.75f)) {
                dup = true;
                break;
            }
        if (!dup) spill_next.push_back(n);
    }
    for (const Spill& e : spill_reg) {
        if (Overlaps(e.px, frame_clip_px)) continue;   // 脏区内：本帧该画的都画了，以本帧为准
        bool redrawn = false;                          // 脏区外：没被重画就照旧
        for (const Spill& n : spill_now)
            if (Overlaps(n.px, e.px)) {
                redrawn = true;
                break;
            }
        if (!redrawn) spill_next.push_back(e);
    }
    D2D1_RECT_F dirty{};
    bool any = false;
    auto grow = [&](const Spill& e) {
        const D2D1_RECT_F r{e.px.left - e.extent, e.px.top - e.extent, e.px.right + e.extent, e.px.bottom + e.extent};
        if (!any) {
            dirty = r;
            any = true;
        } else {
            dirty = {std::min(dirty.left, r.left), std::min(dirty.top, r.top), std::max(dirty.right, r.right),
                     std::max(dirty.bottom, r.bottom)};
        }
    };
    auto has = [](const std::vector<Spill>& list, const Spill& e) {
        for (const Spill& x : list)
            if (SameSpill(x, e)) return true;
        return false;
    };
    for (const Spill& e : spill_next)
        if (!has(spill_reg, e)) grow(e);
    for (const Spill& e : spill_reg)
        if (!has(spill_next, e)) grow(e);
    spill_reg.swap(spill_next);
    return any ? dirty : D2D1_RECT_F{};
}

} // namespace engine

// ---------------------------------------------------------------------------------------------
// GlassHost

GlassHost::GlassHost() : state_(std::make_unique<engine::HostState>()) {
    shader_.kind = lg::ShaderKind::MeshGradient;
    shader_.palette = lg::ShaderPalette::Aurora();
    shader_.palette.back = lg::Color::Hex(0x0B0D1A);
    shader_.intensity = 1.0f;
    shader_.scale = 1.0f;
    shader_.grain = 0.04f;
    shader_.time = 7.0f;
    shader_.shape.distortion = 0.8f;
    shader_.shape.swirl = 0.25f;
}

GlassHost::~GlassHost() {
    if (alive_) *alive_ = false;
    for (TopLayer* t : tops_) t->TopDetached();
    tops_.clear();
}

// ---- 帧耗时探针（LG_PERF=1 时启用；关闭时每帧只多一次已缓存的布尔判断）----
// 量的是宿主子树每帧的 CPU 录制时间：Prepare 开始 → DrawOverlay 结束（不含 GPU 执行与 Present）。
// 每 600 帧往 %TEMP%\lg_perf.txt 追加一行：平均 / 中位 / p95 / 最大（ms）与这段时间的帧率。
namespace {
struct PerfProbe {
    bool on = false;
    double t0 = 0.0, span0 = 0.0;
    std::vector<float> ms;
    PerfProbe() {
        wchar_t buf[8]{};
        on = GetEnvironmentVariableW(L"LG_PERF", buf, 8) > 0;
        if (on) ms.reserve(600);
    }
    static double Now() {
        using namespace std::chrono;
        return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
    }
    void Begin() {
        t0 = Now();
        if (ms.empty()) span0 = t0;
    }
    void End() {
        const double t = Now();
        ms.push_back(static_cast<float>(t - t0));
        if (ms.size() < 600) return;
        std::vector<float> v = ms;
        std::sort(v.begin(), v.end());
        double sum = 0.0;
        for (float x : v) sum += x;
        wchar_t path[MAX_PATH]{};
        GetTempPathW(MAX_PATH, path);
        wcscat_s(path, L"lg_perf.txt");
        FILE* f = nullptr;
        if (_wfopen_s(&f, path, L"a") == 0 && f) {
            std::fprintf(f, "frames %zu avg %.3f p50 %.3f p95 %.3f max %.3f fps %.1f\n", v.size(), sum / v.size(),
                         v[v.size() / 2], v[v.size() * 95 / 100], v.back(), v.size() * 1000.0 / std::max(1.0, t - span0));
            std::fclose(f);
        }
        ms.clear();
    }
};
PerfProbe& Perf() {
    static PerfProbe probe;
    return probe;
}
// 背景与磨砂每帧只算一次：D2D 效果图默认每次被取用都重算（底图一次 + 每块玻璃的锐利源 / 磨砂源各一次），
// 打开 D2D1_PROPERTY_CACHED 后同一帧（以及参数未变的后续帧，如静态图片背景）复用同一份结果，像素不变。
// LG_NOCACHE=1 关掉，用于对照测量。
bool CacheBackdrop() {
    static const bool on = [] {
        wchar_t buf[8]{};
        return GetEnvironmentVariableW(L"LG_NOCACHE", buf, 8) == 0;
    }();
    return on;
}
void Cache(ID2D1Effect* fx) {
    if (!fx) return;
    const bool on = CacheBackdrop();
    fx->SetValue(D2D1_PROPERTY_CACHED, on ? TRUE : FALSE);
}
}  // namespace

void GlassHost::AttachTop(TopLayer& layer) {
    if (std::find(tops_.begin(), tops_.end(), &layer) != tops_.end()) return;
    tops_.push_back(&layer);
    Invalidate();
}

void GlassHost::DetachTop(TopLayer& layer) {
    const auto it = std::find(tops_.begin(), tops_.end(), &layer);
    if (it == tops_.end()) return;
    tops_.erase(it);
    if (grab_ == &layer) grab_ = nullptr;
    Invalidate();
}

TopLayer* GlassHost::TopAt(lg::Point p) const {
    for (size_t i = tops_.size(); i-- > 0;) {
        if (tops_[i]->CapturesTop(p)) return tops_[i];
    }
    return nullptr;
}

void GlassHost::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (Perf().on) Perf().Begin();
    lg::StackPanel::Prepare(painter, theme);
    // 顶层在子控件之后才画，但文字须在本帧任何 Draw 之前排好。
    const std::vector<TopLayer*> tops = tops_;
    for (TopLayer* t : tops) t->PrepareTop(painter, theme);
}

void GlassHost::DrawOverlay(lg::Painter& painter, const lg::Theme& theme) {
    lg::StackPanel::DrawOverlay(painter, theme);
    // 换页：旧页（裁在波前前方）先盖上，聚拢场在它之上，波与光点再在上面。
    // 聚拢场在页面之上、一切顶层之下（网站 z-index 2147482999，弹出面 / 通知都在它上面，也不进它的图）。
    DrawSweepUnder(painter);
    DrawGather(painter);
    DrawSweepOver(painter);
    const std::vector<TopLayer*> tops = tops_;
    for (TopLayer* t : tops) t->DrawTop(painter, theme);
    // 邻色映边：登记表有变化时，下一拍补画受影响的一圈（帧内先画的邻居拿的是上一帧的表）
    if (state_) {
        const D2D1_RECT_F d = state_->EndSpillFrame();
        state_->spill_merged = true;
        if (d.right > d.left && d.bottom > d.top) {
            const float sc = std::max(0.01f, state_->scale);
            const lg::Rect r{(d.left - state_->origin_x) / sc, (d.top - state_->origin_y) / sc, (d.right - d.left) / sc,
                             (d.bottom - d.top) / sc};
            if (state_->spill_pending && !state_->spill_dirty.IsEmpty()) {
                const lg::Rect& o = state_->spill_dirty;
                const float x0 = std::min(o.x, r.x), y0 = std::min(o.y, r.y);
                state_->spill_dirty = {x0, y0, std::max(o.Right(), r.Right()) - x0, std::max(o.Bottom(), r.Bottom()) - y0};
            } else {
                state_->spill_dirty = r;
            }
            state_->spill_pending = true;
            Animate();
        }
    }
    if (Perf().on) Perf().End();
}

bool GlassHost::CapturesOverlay(lg::Point p) const {
    if (grab_) return true;
    return TopAt(p) != nullptr || lg::StackPanel::CapturesOverlay(p);
}

void GlassHost::OnMouseDown(lg::Point local, uint32_t buttons) {
    const lg::Point p{AbsoluteBounds().x + local.x, AbsoluteBounds().y + local.y};
    grab_ = TopAt(p);
    if (grab_) grab_->TopMouseDown(p, buttons);
    else lg::StackPanel::OnMouseDown(local, buttons);
}

void GlassHost::OnMouseMove(lg::Point local, uint32_t buttons) {
    const lg::Point p{AbsoluteBounds().x + local.x, AbsoluteBounds().y + local.y};
    if (grab_) {
        grab_->TopMouseMove(p, buttons);
        return;
    }
    const std::vector<TopLayer*> tops = tops_;
    for (TopLayer* t : tops) t->TopMouseMove(p, buttons);
    lg::StackPanel::OnMouseMove(local, buttons);
}

void GlassHost::OnMouseUp(lg::Point local, uint32_t buttons) {
    const lg::Point p{AbsoluteBounds().x + local.x, AbsoluteBounds().y + local.y};
    TopLayer* t = grab_;
    grab_ = nullptr;
    if (t) t->TopMouseUp(p, buttons);
    else lg::StackPanel::OnMouseUp(local, buttons);
}

bool GlassHost::OnWheelAt(lg::Point p, float delta) {
    if (TopLayer* t = grab_ ? grab_ : TopAt(p)) return t->TopWheel(p, delta);
    return lg::StackPanel::OnWheelAt(p, delta);
}

void GlassHost::OnMouseLeave() {
    lg::StackPanel::OnMouseLeave();
    const std::vector<TopLayer*> tops = tops_;
    for (TopLayer* t : tops) t->TopMouseLeave();
}

lg::CursorShape GlassHost::CursorAt(lg::Point local) const {
    const lg::Point p{AbsoluteBounds().x + local.x, AbsoluteBounds().y + local.y};
    if (TopLayer* t = grab_ ? grab_ : TopAt(p)) return t->TopCursor(p);
    return lg::StackPanel::CursorAt(local);
}
GlassHost::GlassHost(GlassHost&& other) noexcept = default;
GlassHost& GlassHost::operator=(GlassHost&& other) noexcept = default;

GlassHost& GlassHost::BackdropColor(lg::Color color) {
    kind_ = BackdropKind::Color;
    color_ = color;
    Invalidate();
    return *this;
}

GlassHost& GlassHost::BackdropShader(const lg::ShaderParams& params) {
    kind_ = BackdropKind::Shader;
    shader_ = params;
    time_ = params.time;
    Invalidate();
    return *this;
}

GlassHost& GlassHost::BackdropImage(std::wstring_view path) {
    if (state_) state_->backdrop_valid = false;
    kind_ = BackdropKind::Image;
    image_path_ = std::wstring(path);
    image_data_.reset();
    state_->ResetImage();
    Invalidate();
    return *this;
}

bool PaintShader(lg::Painter& painter, const lg::Rect& r, const lg::ShaderParams& params) {
    using namespace engine;
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc || r.w <= 0.0f || r.h <= 0.0f) return false;
    // 每个线程一份：绘制只发生在 UI 线程；设备换了（设备丢失 / 换显卡）就重建。
    struct ShaderCache { ComPtr<ID2D1Effect> effect; void* owner = nullptr; };
    auto& [effect, owner] = []() -> ShaderCache& {
        if (App::Hosted()) {
            static rt::detail::UiCache<ShaderCache> storage;
            return storage.Get();
        }
        static thread_local ShaderCache local;
        return local;
    }();
    if (!effect || owner != painter.DeviceIdentity()) {
        effect.Reset();
        if (ID2D1Effect* raw = lg::engine::CreateShaderEffect(dc)) effect.Attach(raw);
        owner = painter.DeviceIdentity();
    }
    if (!effect) return false;
    D2D1_MATRIX_3X2_F m{};
    dc->GetTransform(&m);
    const D2D1_RECT_F px = ToPx(m, r);
    const float w = std::ceil(px.right - px.left), h = std::ceil(px.bottom - px.top);
    if (w < 1.0f || h < 1.0f) return false;
    lg::engine::ShaderConstants c{};
    FillBackdropConstants(c, params, w, h, m._11, params.time);
    lg::engine::SetShaderConstants(effect.Get(), c);
    const D2D1_POINT_2F offset = D2D1::Point2F(std::floor(px.left), std::floor(px.top));
    const D2D1_RECT_F src = D2D1::RectF(0.0f, 0.0f, w, h);
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->DrawImage(effect.Get(), &offset, &src, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    dc->SetTransform(m);
    return true;
}

GlassHost& GlassHost::BackdropImageData(std::shared_ptr<const std::vector<uint8_t>> encoded) {
    if (state_) state_->backdrop_valid = false;
    kind_ = BackdropKind::Image;
    image_path_.clear();
    image_data_ = std::move(encoded);
    state_->ResetImage();
    Invalidate();
    return *this;
}

GlassHost& GlassHost::BackdropBitmap(const IconImage& image) {
    kind_ = BackdropKind::Image;
    image_path_.clear();
    image_data_.reset();
    state_->ResetImage();
    const auto size = image.PixelSize();
    if (image.Empty() || std::max(size.w, size.h) > engine::kMaxImageSide)
        state_->image_failed = true;
    else
        state_->bitmap_source = image;
    Invalidate();
    return *this;
}

GlassHost& GlassHost::BackdropVeil(lg::Color veil) {
    veil_ = veil;
    state_->image_ready = false;
    Invalidate();
    return *this;
}

bool GlassHost::BackdropImageFailed() const noexcept {
    return kind_ == BackdropKind::Image && state_ && state_->image_failed;
}

GlassHost& GlassHost::BackdropMotion(bool enabled) {
    motion_ = enabled;
    if (motion_) Animate();
    return *this;
}

GlassHost& GlassHost::BackdropPointer(bool enabled) {
    pointer_ = enabled;
    Spotlight(enabled);   // 窗口把指针位置写进 mouse_local_（含指针在子控件上时），并重绘本宿主
    if (!enabled) {
        ptr_ = ptr_target_ = {0.5f, 0.5f};
        ptr_vel_ = {};
        gust_ = 0.0f;
    }
    Invalidate();
    return *this;
}

// 绘制时读一次指针（窗口在鼠标消息里写 mouse_local_ 并重绘）：换了位置就定新目标、按位移起风。
void GlassHost::NotePointer() {
    if (!pointer_ || !spotlight_inside_ || spotlight_deferred_) return;
    const lg::Rect& a = AbsoluteBounds();
    if (a.w < 1.0f || a.h < 1.0f) return;
    if (mouse_local_.x == ptr_seen_.x && mouse_local_.y == ptr_seen_.y) return;
    if (ptr_seen_.x >= 0.0f) {
        const float moved = std::hypot(mouse_local_.x - ptr_seen_.x, mouse_local_.y - ptr_seen_.y);
        gust_ = std::min(1.0f, gust_ + moved / 420.0f);
    }
    ptr_seen_ = mouse_local_;
    ptr_target_ = {std::clamp(mouse_local_.x / a.w, 0.0f, 1.0f), std::clamp(mouse_local_.y / a.h, 0.0f, 1.0f)};
    if (!AnimationListed()) Animate();
}

// 光：欠阻尼弹簧追指针（略带液体的回弹）；风：gust_ 推进 time 并指数衰减。落定返回 false。
bool GlassHost::AnimatePointer(float dt) {
    if (!pointer_) return false;
    const float ms = std::max(0.0f, MotionScale());
    if (ms <= 0.001f) {
        ptr_ = ptr_target_;
        ptr_vel_ = {};
        gust_ = 0.0f;
        return false;
    }
    const float h = std::min(dt, 1.0f / 30.0f);
    constexpr float kStiff = 26.0f, kDamp = 7.5f;
    ptr_vel_.x += ((ptr_target_.x - ptr_.x) * kStiff - ptr_vel_.x * kDamp) * h;
    ptr_vel_.y += ((ptr_target_.y - ptr_.y) * kStiff - ptr_vel_.y * kDamp) * h;
    ptr_.x += ptr_vel_.x * h;
    ptr_.y += ptr_vel_.y * h;
    time_ += h * gust_ * 1.6f * ms;
    gust_ *= std::exp(-h * 1.4f);
    const bool settled = std::fabs(ptr_target_.x - ptr_.x) < 0.0008f && std::fabs(ptr_target_.y - ptr_.y) < 0.0008f &&
                         std::fabs(ptr_vel_.x) + std::fabs(ptr_vel_.y) < 0.002f && gust_ < 0.004f;
    if (settled) {
        ptr_ = ptr_target_;
        ptr_vel_ = {};
        gust_ = 0.0f;
        return false;
    }
    return true;
}

GlassHost& GlassHost::Material(const lg::Material& material) {
    material_ = material;
    Invalidate();
    return *this;
}

bool GlassHost::GlassAvailable() const noexcept {
    return state_ && !state_->glass_failed && state_->frame_ready;
}

// ---- 页面聚拢 / 波纹 ----

namespace {
double NowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
}  // namespace

bool GlassHost::CanGather() const noexcept {
    return state_ && !state_->gather.failed && MotionScale() > 0.0f;
}

bool GlassHost::Gather(lg::Point point, const GatherOptions& options) {
    if (!CanGather()) return false;
    auto& g = state_->gather;
    // 一次只有一个：新的从上一个把页面收到的深度接着来。
    g.from = g.active ? g.now : 0.0f;
    g.active = true;
    g.x = point.x;
    g.y = point.y;
    g.span = std::max(120.0f, options.span);
    g.haze = options.haze;
    g.began_ms = NowMs();
    g.top0 = 1.0f;
    g.driven = false;
    g.now = g.from;
    if (!AnimationListed()) Animate();
    Invalidate();
    return true;
}

void GlassHost::EndGather() {
    if (!state_ || !state_->gather.active) return;
    state_->gather.active = false;
    state_->gather.driven = false;
    state_->gather.now = 0.0f;
    Invalidate();
}

bool GlassHost::Gathering() const noexcept { return state_ && state_->gather.active; }

void GlassHost::DrawGather(lg::Painter& painter) {
    using namespace engine;
    if (!state_) return;
    auto& g = state_->gather;
    if (!g.active || g.failed) return;
    const GatherTune& T = kGather;
    const float reach = g.span * T.reach;
    GatherFrame f;
    if (g.driven) {
        f = {g.drive_gather, g.drive_haze, 0.0f, 0.0f};
    } else if (!GatherAt(static_cast<float>(NowMs() - g.began_ms), g.from, reach, g.top0, f)) {
        g.active = false;
        g.now = 0.0f;
        return;
    }
    g.now = f.gather;
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc) return;
    D2D1_MATRIX_3X2_F m{};
    dc->GetTransform(&m);
    if (!AxisAligned(m)) return;
    const float dpr = m._11;
    // 场区：点 ± reach，裁到视口（宿主）与目标。
    const lg::Rect& a = AbsoluteBounds();
    const D2D1_SIZE_U tp = dc->GetPixelSize();
    auto px_x = [&](float x) { return x * m._11 + m._31; };
    auto px_y = [&](float y) { return y * m._22 + m._32; };
    const long L = std::max(0L, static_cast<long>(std::floor(px_x(std::max(a.x, g.x - reach)))));
    const long Tt = std::max(0L, static_cast<long>(std::floor(px_y(std::max(a.y, g.y - reach)))));
    const long R = std::min(static_cast<long>(tp.width), static_cast<long>(std::ceil(px_x(std::min(a.Right(), g.x + reach)))));
    const long B = std::min(static_cast<long>(tp.height), static_cast<long>(std::ceil(px_y(std::min(a.Bottom(), g.y + reach)))));
    const long W = R - L, H = B - Tt;
    if (W < 8 || H < 8) return;
    const float scale = std::clamp(g.span / 600.0f, 0.25f, 1.0f);
    const float pull = T.pull, fades = T.falloff * g.span, haze_px = g.haze * scale;
    // 这一帧离点多远之内有东西显示：波纹在跑时是整个场区。
    const float far_dip = f.ring > 0.0f ? reach
                                        : GatherShownWithin(std::fabs(f.gather) * pull, std::fabs(f.haze) * haze_px, fades, reach);
    if (far_dip <= 0.0f) return;

    // 设备资源：场区位图（尺寸变了才重建）、三张预模糊、自定义效果。
    if (!g.fx) {
        ID2D1Effect* fx = CreateGatherEffect(dc);
        if (!fx) {
            g.failed = true;
            g.active = false;
            return;
        }
        g.fx.Attach(fx);
    }
    static constexpr float kSoftSigma[3] = {1.44f, 2.9f, 8.1f};   // ≈ mip lod 2 / 3 / 4.5
    if (!g.field || g.fw != static_cast<uint32_t>(W) || g.fh != static_cast<uint32_t>(H)) {
        g.field.Reset();
        float dx = 96.0f, dy = 96.0f;
        dc->GetDpi(&dx, &dy);
        D2D1_BITMAP_PROPERTIES1 props{};
        props.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
        props.dpiX = dx;
        props.dpiY = dy;
        props.bitmapOptions = D2D1_BITMAP_OPTIONS_NONE;
        if (FAILED(dc->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(W), static_cast<UINT32>(H)), nullptr, 0, &props,
                                    g.field.ReleaseAndGetAddressOf())) || !g.field) {
            g.field.Reset();
            return;
        }
        g.fw = static_cast<uint32_t>(W);
        g.fh = static_cast<uint32_t>(H);
        for (int i = 0; i < 3; ++i) {
            if (!g.soft[i] && FAILED(dc->CreateEffect(CLSID_D2D1GaussianBlur, g.soft[i].ReleaseAndGetAddressOf()))) {
                g.failed = true;
                g.active = false;
                return;
            }
            g.soft[i]->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
            g.soft[i]->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
            g.soft[i]->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, kSoftSigma[i]);
            g.soft[i]->SetInput(0, g.field.Get());
        }
        g.fx->SetInput(0, g.field.Get());
        for (int i = 0; i < 3; ++i) g.fx->SetInputEffect(static_cast<UINT32>(i + 1), g.soft[i].Get());
    }
    // 页面此刻的样子（还没画任何顶层：通知、弹出面都不在图里）。
    const D2D1_POINT_2U dst{0, 0};
    const D2D1_RECT_U src{static_cast<UINT32>(L), static_cast<UINT32>(Tt), static_cast<UINT32>(R), static_cast<UINT32>(B)};
    (void)dst;
    if (!CopyTarget(painter, g.field.Get(), src, AbsoluteBounds())) return;

    const float ox = (px_x(g.x) - static_cast<float>(L)) / dpr;
    const float oy = (px_y(g.y) - static_cast<float>(Tt)) / dpr;
    GatherConstants c{};
    c.a[0] = static_cast<float>(W) / dpr;
    c.a[1] = static_cast<float>(H) / dpr;
    c.a[2] = dpr;
    c.a[3] = g.span;
    c.b[0] = ox;
    c.b[1] = oy;
    c.b[2] = reach;
    c.b[3] = scale;
    c.c[0] = f.gather;
    c.c[1] = f.haze;
    c.c[2] = f.front;
    c.c[3] = 0.5f * reach / std::sqrt(T.tight);
    c.d[0] = f.ring;
    c.d[1] = pull;
    c.d[2] = T.falloff;
    c.d[3] = T.split;
    c.wave[0] = g.haze;
    c.wave[1] = T.crest;
    c.wave[2] = T.trough;
    c.wave[3] = T.wake;
    c.e[1] = static_cast<float>(W);
    c.e[2] = static_cast<float>(H);
    // 只画显示得到的范围（多 1 px）。
    c.out[0] = std::max(0.0f, std::floor((ox - far_dip - 1.0f) * dpr));
    c.out[1] = std::max(0.0f, std::floor((oy - far_dip - 1.0f) * dpr));
    c.out[2] = std::min(static_cast<float>(W), std::ceil((ox + far_dip + 1.0f) * dpr));
    c.out[3] = std::min(static_cast<float>(H), std::ceil((oy + far_dip + 1.0f) * dpr));
    if (c.out[2] <= c.out[0] || c.out[3] <= c.out[1]) return;
    if (!SetGatherConstants(g.fx.Get(), c)) return;
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    const D2D1_POINT_2F off{static_cast<float>(L), static_cast<float>(Tt)};
    dc->DrawImage(g.fx.Get(), &off, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    dc->SetTransform(m);
}

bool GlassHost::OnAnimate(float dt_seconds) {
    if (state_ && state_->spill_pending) {
        state_->spill_pending = false;
        if (auto* host = HostOf(); host && !state_->spill_dirty.IsEmpty()) host->HostInvalidate(state_->spill_dirty);
    }
    const bool base = lg::StackPanel::OnAnimate(dt_seconds);
    if (state_ && state_->sweep.phase != engine::HostState::Sweep::Idle) {
        // 换页按墙钟走；旧页拍下后的下一拍在这里换上新页（不在绘制中途改控件）。
        AnimateSweep();
        Invalidate();
        if (!motion_ || kind_ != BackdropKind::Shader) return true;
    }
    if (state_ && state_->gather.active) {
        // 时间线按墙钟走（网站：不按引擎帧数），结束判定在 DrawGather。
        Invalidate();
        if (!motion_ || kind_ != BackdropKind::Shader) return true;
    }
    const bool wind = !spotlight_deferred_ && kind_ == BackdropKind::Shader && AnimatePointer(dt_seconds);
    if (wind) Invalidate();
    if (!motion_ || kind_ != BackdropKind::Shader) return base || wind;
    time_ += dt_seconds * std::max(0.0f, MotionScale());
    Invalidate();
    return true;
}

void GlassHost::Draw(lg::Painter& painter, const lg::Theme& theme) {
    using namespace engine;
    HostState& st = *state_;
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc) return;
    st.BeginFrame(dc, painter.DeviceIdentity());
    if (motion_ && !AnimationListed()) Animate();
    NotePointer();

    D2D1_MATRIX_3X2_F m{};
    dc->GetTransform(&m);
    const lg::Rect& a = AbsoluteBounds();
    if (!AxisAligned(m) || a.IsEmpty()) {
        painter.FillRect(a, color_);
        lg::StackPanel::Draw(painter, theme);
        return;
    }
    const float left = std::floor(a.x * m._11 + m._31);
    const float top = std::floor(a.y * m._22 + m._32);
    const float right = std::ceil(a.Right() * m._11 + m._31);
    const float bottom = std::ceil(a.Bottom() * m._22 + m._32);
    const float w = right - left, h = bottom - top;
    st.host_px = D2D1::RectF(left, top, right, bottom);
    st.scale = m._11;
    st.origin_x = m._31;
    st.origin_y = m._32;
    {
        // 本帧脏区（窗口 DIP → 目标像素）；窗口没压裁剪时按整个宿主
        const lg::Rect fc = painter.FrameClip();
        const float ps = painter.Scale();
        st.frame_clip_px = fc.IsEmpty() ? st.host_px
                                        : D2D1::RectF(std::floor(fc.x * ps), std::floor(fc.y * ps),
                                                      std::ceil(fc.Right() * ps), std::ceil(fc.Bottom() * ps));
    }

    BackdropKind kind = kind_;
    // 背景源 → 目标像素空间
    if (kind == BackdropKind::Image) {
        if (!st.image && !st.image_failed) {
            if (!st.bitmap_source.Empty())
                st.image.Attach(st.bitmap_source.CreateBackdropBitmap(painter));
            else if (image_data_ || !image_path_.empty())
                st.image = LoadImageBitmap(painter, image_path_, image_data_.get());
            st.image_failed = !st.image;
        }
        if (!st.image) kind = BackdropKind::Color;
    }
    if (kind == BackdropKind::Shader && !st.shader && !st.shader_failed) {
        ID2D1Effect* raw = lg::engine::CreateShaderEffect(dc);
        if (raw) st.shader.Attach(raw);
        st.shader_failed = !st.shader;
    }
    if (kind == BackdropKind::Shader && !st.shader) kind = BackdropKind::Color;
    if (kind != BackdropKind::Color && !st.place &&
        FAILED(dc->CreateEffect(CLSID_D2D12DAffineTransform, &st.place))) {
        kind = BackdropKind::Color;
    }

    HostState::BackdropKey key{};
    key.kind = static_cast<int>(kind);
    key.bounds = st.host_px;
    key.scale = m._11;
    key.sigma = std::max(0.5f, material_.frost_sigma * m._11 * 0.5f);
    if (kind == BackdropKind::Shader) {
        lg::ShaderParams sp = shader_;
        if (pointer_) sp.center = ptr_;
        FillBackdropConstants(key.constants, sp, w, h, m._11, (motion_ || pointer_) ? time_ : shader_.time);
    } else if (kind == BackdropKind::Image) {
        key.image = st.image.Get();
        key.tint = D2D1::Vector4F(veil_.r, veil_.g, veil_.b, veil_.a);
    } else {
        key.tint = D2D1::Vector4F(color_.r, color_.g, color_.b, color_.a);
    }
    const auto& prev = st.backdrop;
    const bool reuse = CacheBackdrop() && st.backdrop_valid && st.sharp && st.frost &&
        key.kind == prev.kind && key.image == prev.image && key.scale == prev.scale && key.sigma == prev.sigma &&
        std::memcmp(&key.bounds, &prev.bounds, sizeof key.bounds) == 0 &&
        std::memcmp(&key.tint, &prev.tint, sizeof key.tint) == 0 &&
        (kind != BackdropKind::Shader || std::memcmp(&key.constants, &prev.constants, sizeof key.constants) == 0);
    const bool pointerMotion = kind == BackdropKind::Shader && st.backdrop_valid &&
        (key.constants.time != prev.constants.time || key.constants.center[0] != prev.constants.center[0] ||
         key.constants.center[1] != prev.constants.center[1]);
    if (!reuse) {
        st.sharp.Reset();
        st.frost.Reset();
        st.backdrop_valid = false;
        bool configured = true;
        if (kind == BackdropKind::Shader) {
            configured = lg::engine::SetShaderConstants(st.shader.Get(), key.constants);
            st.place->SetInputEffect(0, st.shader.Get());
            st.place->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX,
                               D2D1::Matrix3x2F::Translation(left, top));
            Cache(st.place.Get());
            st.place->GetOutput(&st.sharp);
        } else if (kind == BackdropKind::Image) {
            const D2D1_SIZE_U is = st.image->GetPixelSize();
            const float sc = std::max(w / std::max(1u, is.width), h / std::max(1u, is.height));
            const float ox = left + (w - is.width * sc) * 0.5f;
            const float oy = top + (h - is.height * sc) * 0.5f;
            st.place->SetInput(0, st.image.Get());
            st.place->SetValue(D2D1_2DAFFINETRANSFORM_PROP_INTERPOLATION_MODE,
                               D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            st.place->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX,
                               D2D1::Matrix3x2F::Scale(sc, sc) * D2D1::Matrix3x2F::Translation(ox, oy));
            Cache(st.place.Get());
            st.place->GetOutput(&st.sharp);
            // 明暗面纱：叠在图片上、玻璃采样之前——折射 / 磨砂看到的与背景本身一致。
            if (veil_.a > 0.001f) {
                if (!st.veil_flood) dc->CreateEffect(CLSID_D2D1Flood, &st.veil_flood);
                if (!st.veil_comp) dc->CreateEffect(CLSID_D2D1Composite, &st.veil_comp);
                configured = st.veil_flood && st.veil_comp;
                if (configured) {
                    // 效果图管线是预乘 alpha：直接给 (1,1,1,.5) 会让 source-over 溢出成纯白。
                    st.veil_flood->SetValue(D2D1_FLOOD_PROP_COLOR, D2D1::Vector4F(veil_.r * veil_.a, veil_.g * veil_.a,
                                                                                   veil_.b * veil_.a, veil_.a));
                    st.veil_comp->SetInput(0, st.sharp.Get());
                    st.veil_comp->SetInputEffect(1, st.veil_flood.Get());
                    st.veil_comp->SetValue(D2D1_COMPOSITE_PROP_MODE, D2D1_COMPOSITE_MODE_SOURCE_OVER);
                    Cache(st.veil_comp.Get());
                    st.sharp.Reset();
                    st.veil_comp->GetOutput(&st.sharp);
                }
            }
        } else {
            if (!st.flood) dc->CreateEffect(CLSID_D2D1Flood, &st.flood);
            if (st.flood) {
                st.flood->SetValue(D2D1_FLOOD_PROP_COLOR,
                                   D2D1::Vector4F(color_.r, color_.g, color_.b, color_.a));
                st.flood->GetOutput(&st.sharp);
            }
        }

        // 磨砂：对锐利背景做高斯模糊（D2D 只计算玻璃实际请求的区域）。
        if (st.sharp) {
            if (!st.blur) dc->CreateEffect(CLSID_D2D1GaussianBlur, &st.blur);
            if (st.blur) {
                st.blur->SetInput(0, st.sharp.Get());
                st.frost_sd_px = key.sigma;
                st.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, st.frost_sd_px);
                st.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
                st.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION,
                                  D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
                // Large hosts would retain an additional window-sized blurred surface.
                // Let Direct2D evaluate the regions sampled by glass controls instead.
                if (w * h > 4.f * 1024 * 1024) st.blur->SetValue(D2D1_PROPERTY_CACHED, FALSE);
                else Cache(st.blur.Get());
                st.blur->GetOutput(&st.frost);
            }
        }
        st.backdrop = key;
        st.backdrop_valid = configured && st.sharp && st.frost;
    }
    static const bool traceBackdrop = GetEnvironmentVariableW(L"LPDF_GLASS_TRACE", nullptr, 0) != 0;
    if (traceBackdrop) {
        struct Stats {
            struct Frame { LONGLONG qpc; bool motion; } frames[4096];
            unsigned hits = 0, misses = 0;
            ~Stats() {
                FILE* f = nullptr;
                if (!fopen_s(&f, "glass-reuse.txt", "w")) { fprintf(f, "%u %u\n", hits, misses); fclose(f); }
                if (!fopen_s(&f, "glass-frames.csv", "w")) {
                    fprintf(f, "qpc,motion\n");
                    for (unsigned i=0; i<4096 && i<hits+misses; ++i)
                        fprintf(f, "%lld,%d\n", frames[i].qpc, int(frames[i].motion));
                    fclose(f);
                }
            }
        };
        static Stats stats;
        const unsigned index = stats.hits + stats.misses;
        if (index < 4096) {
            LARGE_INTEGER qpc{}; QueryPerformanceCounter(&qpc);
            stats.frames[index] = {qpc.QuadPart, pointerMotion};
        }
        if (reuse) ++stats.hits; else ++stats.misses;
    }

    if (!st.sharp || !st.frost) st.image_ready = false;

    // 画背景本身
    if (kind == BackdropKind::Color || !st.sharp) {
        painter.FillRect(a, color_);
    } else {
        painter.FillRect(a, shader_.palette.back.a > 0.0f ? shader_.palette.back : theme.bg);
        const D2D1_POINT_2F offset = D2D1::Point2F(left, top);
        const D2D1_RECT_F src = D2D1::RectF(left, top, right, bottom);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->DrawImage(st.sharp.Get(), &offset, &src, D2D1_INTERPOLATION_MODE_LINEAR,
                      D2D1_COMPOSITE_MODE_SOURCE_OVER);
        dc->SetTransform(m);
    }
    st.frame_ready = st.sharp != nullptr;
    lg::StackPanel::Draw(painter, theme);
}

// ---------------------------------------------------------------------------------------------
// PaintGlass

GlassHost* FindGlassHost(const lg::Control& owner) noexcept {
    for (lg::Panel* p = owner.Parent(); p; p = p->Parent()) {
        if (auto* host = dynamic_cast<GlassHost*>(p)) return host;
    }
    return nullptr;
}

PageColors PageOf(const lg::Control& owner, const lg::Theme& theme) noexcept {
    for (const lg::Control* c = owner.Parent(); c; c = c->Parent()) {
        if (const auto* host = dynamic_cast<const GlassHost*>(c)) {
            if (host->PageScheme() == Scheme::Light) return kLightPage;
            if (host->PageScheme() == Scheme::Dark) return kDarkPage;
        }
    }
    PageColors p = IsDarkTheme(theme) ? kDarkPage : kLightPage;
    p.background = theme.bg;
    p.stage = theme.bg;
    p.foreground = theme.text;
    return p;
}

GlassHost& GlassHost::Scheme(lg::Scheme scheme) {
    if (scheme_ == scheme) return *this;
    scheme_ = scheme;
    // 子树文字色/页面色全部依赖它：整棵重绘。
    Invalidate();
    return *this;
}

Material HostMaterial(const lg::Control& owner) noexcept {
    if (const GlassHost* host = FindGlassHost(owner)) return host->DefaultMaterial();
    return Material::Clear();
}

namespace {

// 无宿主/设备不支持：网站的“纯 CSS 外观”兜底——半透明覆盖色 + 顶部高光 + 细描边。
void PaintGlassFallback(lg::Painter& painter, const GlassPaint& g) {
    const lg::Rect& r = g.shape.rect;
    const float radius = std::min(g.shape.radius, std::min(r.w, r.h) * 0.5f);
    const float a = std::clamp(g.alpha, 0.0f, 1.0f);
    if (a <= 0.001f) return;
    const Material& m = g.material;
    lg::Color c = m.tinted ? m.color : (g.dark ? lg::Color{0, 0, 0, 1} : lg::Color{1, 1, 1, 1});
    const float cover = m.tinted ? 1.0f : std::clamp(0.25f + 0.6f * m.tint, 0.0f, 1.0f);
    painter.FillRoundedRectLinear(r, radius, lg::Color{c.r, c.g, c.b, cover * a},
                                  lg::Color{c.r, c.g, c.b, cover * 0.8f * a});
    painter.StrokeRoundedRect(r, radius, lg::Color{1.0f, 1.0f, 1.0f, 0.45f * a}, 1.0f);
}

} // namespace

bool PaintGlass(lg::Painter& painter, const lg::Control& owner, const GlassPaint& glass) {
    GlassHost* host = FindGlassHost(owner);
    if (host && host->State() && host->State()->DrawGlass(painter, glass)) return true;
    PaintGlassFallback(painter, glass);
    return false;
}

} // namespace lg
