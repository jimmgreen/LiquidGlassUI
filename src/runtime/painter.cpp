// painter.cpp —— lg::Painter（独立底层）：ID2D1DeviceContext2 上的立即模式绘制。
#include "lg/runtime/Painter.h"
#include "lg/runtime/Text.h"
#include "lg/runtime/Shader.h"
#include "shader_effect.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1_3.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace lg::rt {
namespace {

constexpr float kPi = 3.14159265358979f;

D2D1_COLOR_F ToD2D(Color c) noexcept { return D2D1::ColorF(c.r, c.g, c.b, c.a); }
D2D1_RECT_F ToD2D(const Rect& r) noexcept { return D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h); }
D2D1_POINT_2F ToD2D(Point p) noexcept { return D2D1::Point2F(p.x, p.y); }

// 8 位量化颜色（渐变画刷缓存键）。
uint32_t Pack(Color c) noexcept {
    auto q = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return (q(c.r) << 24) | (q(c.g) << 16) | (q(c.b) << 8) | q(c.a);
}

float ClampRadius(const Rect& r, float radius) noexcept {
    return std::max(0.0f, std::min(radius, std::min(r.w, r.h) * 0.5f));
}

}  // namespace

struct Painter::Impl {
    ID2D1DeviceContext2* dc = nullptr;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1SolidColorBrush> solid;
    ComPtr<ID2D1StrokeStyle> round, dash;
    std::unordered_map<uint64_t, ComPtr<ID2D1LinearGradientBrush>> linear;
    std::unordered_map<uint64_t, ComPtr<ID2D1RadialGradientBrush>> radial;
    struct RoundClip {
        Rect rect;
        float radius = 0.0f;
        ComPtr<ID2D1RoundedRectangleGeometry> geometry;
    };
    std::vector<RoundClip> round_clips;
    // 统一的压栈记录：帧尾按逆序弹干净，Pop 时检查种类是否配对。
    enum class Kind : uint8_t { Clip, Layer, NoLayer, Transform };
    struct Entry {
        Kind kind;
        D2D1_MATRIX_3X2_F saved;   // Transform：压栈前的矩阵
    };
    std::vector<Entry> stack;
    bool unbalanced = false;

    void Reset() {
        factory.Reset();
        solid.Reset();
        round.Reset();
        dash.Reset();
        linear.clear();
        radial.clear();
        round_clips.clear();
        stack.clear();
        shader.Reset();
        shader_failed = false;
    }
    ComPtr<ID2D1Effect> shader;   // 程序化着色器效果（按设备上下文缓存）
    bool shader_failed = false;

    ID2D1SolidColorBrush* Brush(Color c) {
        if (!solid) dc->CreateSolidColorBrush(ToD2D(c), &solid);
        else solid->SetColor(ToD2D(c));
        return solid.Get();
    }

    ID2D1StrokeStyle* Stroke(bool dashed) {
        ComPtr<ID2D1StrokeStyle>& slot = dashed ? dash : round;
        if (!slot && factory) {
            // 虚线：平头 4 实 3 空（以线宽为单位），细线也看得清节奏；实线圆头圆角。
            const D2D1_CAP_STYLE cap = dashed ? D2D1_CAP_STYLE_FLAT : D2D1_CAP_STYLE_ROUND;
            const D2D1_STROKE_STYLE_PROPERTIES p = D2D1::StrokeStyleProperties(
                cap, cap, cap, D2D1_LINE_JOIN_ROUND, 10.0f, dashed ? D2D1_DASH_STYLE_CUSTOM : D2D1_DASH_STYLE_SOLID, 0.0f);
            static const float kDash[] = {4.0f, 3.0f};
            factory->CreateStrokeStyle(p, dashed ? kDash : nullptr, dashed ? 2u : 0u, &slot);
        }
        return slot.Get();
    }

    ID2D1LinearGradientBrush* Linear(Color a, Color b) {
        const uint64_t key = (static_cast<uint64_t>(Pack(a)) << 32) | Pack(b);
        auto it = linear.find(key);
        if (it != linear.end()) return it->second.Get();
        if (linear.size() > 256) linear.clear();
        const D2D1_GRADIENT_STOP stops[2] = {{0.0f, ToD2D(a)}, {1.0f, ToD2D(b)}};
        ComPtr<ID2D1GradientStopCollection> coll;
        if (FAILED(dc->CreateGradientStopCollection(stops, 2, &coll))) return nullptr;
        ComPtr<ID2D1LinearGradientBrush> brush;
        if (FAILED(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}), coll.Get(), &brush)))
            return nullptr;
        return (linear[key] = brush).Get();
    }

    ID2D1RadialGradientBrush* Radial(Color inner, Color outer, float inner_stop) {
        const float stop = std::clamp(inner_stop, 0.001f, 1.0f);
        const uint64_t q = static_cast<uint64_t>(std::lround(stop * 255.0f));
        const uint64_t key = (static_cast<uint64_t>(Pack(inner)) << 32) ^ (static_cast<uint64_t>(Pack(outer)) << 8) ^ q;
        auto it = radial.find(key);
        if (it != radial.end()) return it->second.Get();
        if (radial.size() > 256) radial.clear();
        const D2D1_GRADIENT_STOP stops[3] = {{0.0f, ToD2D(inner)}, {stop, ToD2D(outer)}, {1.0f, ToD2D(outer)}};
        ComPtr<ID2D1GradientStopCollection> coll;
        if (FAILED(dc->CreateGradientStopCollection(stops, 3, &coll))) return nullptr;
        ComPtr<ID2D1RadialGradientBrush> brush;
        if (FAILED(dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({0, 0}, {0, 0}, 1, 1), coll.Get(), &brush)))
            return nullptr;
        return (radial[key] = brush).Get();
    }

    ID2D1RoundedRectangleGeometry* RoundGeometry(const Rect& r, float radius) {
        for (RoundClip& c : round_clips) {
            if (c.rect.x == r.x && c.rect.y == r.y && c.rect.w == r.w && c.rect.h == r.h && c.radius == radius)
                return c.geometry.Get();
        }
        if (!factory) return nullptr;
        if (round_clips.size() > 64) round_clips.clear();
        RoundClip c{r, radius, nullptr};
        const float rr = ClampRadius(r, radius);
        if (FAILED(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ToD2D(r), rr, rr), &c.geometry))) return nullptr;
        round_clips.push_back(c);
        return round_clips.back().geometry.Get();
    }

    // 弹出最近一条；种类不符记为不配平（仍按实际种类弹，保证 D2D 自己的栈不乱）。
    void Pop(Kind want) {
        if (stack.empty()) {
            unbalanced = true;
            return;
        }
        const Entry e = stack.back();
        stack.pop_back();
        const bool layer_like = want == Kind::Layer;
        if (!(e.kind == want || (layer_like && e.kind == Kind::NoLayer))) unbalanced = true;
        Undo(e);
    }

    void Undo(const Entry& e) {
        switch (e.kind) {
        case Kind::Clip: dc->PopAxisAlignedClip(); break;
        case Kind::Layer: dc->PopLayer(); break;
        case Kind::NoLayer: break;
        case Kind::Transform: dc->SetTransform(e.saved); break;
        }
    }

    void PushTransform(const D2D1_MATRIX_3X2_F& local) {
        D2D1_MATRIX_3X2_F cur;
        dc->GetTransform(&cur);
        stack.push_back({Kind::Transform, cur});
        // 局部变换先作用，再叠当前（含 DPI 缩放）。
        const D2D1::Matrix3x2F a(local._11, local._12, local._21, local._22, local._31, local._32);
        const D2D1::Matrix3x2F b(cur._11, cur._12, cur._21, cur._22, cur._31, cur._32);
        const D2D1::Matrix3x2F m = a * b;
        dc->SetTransform(m);
    }
};

Painter::Painter() : impl_(std::make_unique<Impl>()) {}
Painter::~Painter() = default;

void Painter::BeginFrame(ID2D1DeviceContext2* dc, float scale) {
    if (dc != dc_) {
        impl_->Reset();
        dc_ = dc;
        impl_->dc = dc;
        if (dc) dc->GetFactory(&impl_->factory);
    }
    impl_->stack.clear();
    impl_->unbalanced = false;
    clip_depth_ = 0;
    frame_clip_ = {};
    scale_ = scale > 0.0f ? scale : 1.0f;
    if (dc_) {
        dc_->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_));
        dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   // 透明目标：ClearType 不可用
    }
}

bool Painter::EndFrame() {
    bool ok = !impl_->unbalanced && impl_->stack.empty();
    while (!impl_->stack.empty()) {
        const Impl::Entry e = impl_->stack.back();
        impl_->stack.pop_back();
        if (dc_) impl_->Undo(e);
    }
    clip_depth_ = 0;
    return ok;
}

// ---- 填充 / 描边 ----

void Painter::FillRect(const Rect& r, Color color) {
    if (!dc_ || r.IsEmpty() || color.a <= 0.0f) return;
    dc_->FillRectangle(ToD2D(r), impl_->Brush(color));
}

void Painter::FillRoundedRect(const Rect& r, float radius, Color color) {
    if (!dc_ || r.IsEmpty() || color.a <= 0.0f) return;
    const float rr = ClampRadius(r, radius);
    if (rr <= 0.0f) dc_->FillRectangle(ToD2D(r), impl_->Brush(color));
    else dc_->FillRoundedRectangle(D2D1::RoundedRect(ToD2D(r), rr, rr), impl_->Brush(color));
}

void Painter::FillRoundedRectLinear(const Rect& r, float radius, Color top, Color bottom) {
    if (!dc_ || r.IsEmpty()) return;
    ID2D1LinearGradientBrush* b = impl_->Linear(top, bottom);
    if (!b) return;
    b->SetStartPoint({r.x, r.y});
    b->SetEndPoint({r.x, r.y + r.h});
    const float rr = ClampRadius(r, radius);
    dc_->FillRoundedRectangle(D2D1::RoundedRect(ToD2D(r), rr, rr), b);
}

void Painter::FillRoundedRectRadial(const Rect& r, float radius, Point center, float light_radius, Color inner, Color outer,
                                    float inner_stop) {
    if (!dc_ || r.IsEmpty() || light_radius <= 0.0f) return;
    ID2D1RadialGradientBrush* b = impl_->Radial(inner, outer, inner_stop);
    if (!b) return;
    b->SetCenter(ToD2D(center));
    b->SetGradientOriginOffset({0, 0});
    b->SetRadiusX(light_radius);
    b->SetRadiusY(light_radius);
    const float rr = ClampRadius(r, radius);
    dc_->FillRoundedRectangle(D2D1::RoundedRect(ToD2D(r), rr, rr), b);
}

void Painter::StrokeRoundedRect(const Rect& r, float radius, Color color, float width) {
    if (!dc_ || r.IsEmpty() || color.a <= 0.0f || width <= 0.0f) return;
    const float rr = ClampRadius(r, radius);
    dc_->DrawRoundedRectangle(D2D1::RoundedRect(ToD2D(r), rr, rr), impl_->Brush(color), width);
}

void Painter::StrokeDashedRoundedRect(const Rect& r, float radius, Color color, float width) {
    if (!dc_ || r.IsEmpty() || color.a <= 0.0f || width <= 0.0f) return;
    const float rr = ClampRadius(r, radius);
    dc_->DrawRoundedRectangle(D2D1::RoundedRect(ToD2D(r), rr, rr), impl_->Brush(color), width, impl_->Stroke(true));
}

void Painter::DrawDashedLine(Point a, Point b, Color color, float width) {
    if (!dc_ || color.a <= 0.0f || width <= 0.0f) return;
    dc_->DrawLine(ToD2D(a), ToD2D(b), impl_->Brush(color), width, impl_->Stroke(true));
}

void Painter::DrawInnerLight(const Rect& r, float radius, Color specular, Color shade) {
    if (!dc_ || !impl_->factory || r.IsEmpty()) return;
    const float rr = ClampRadius(r, radius);
    auto crescent = [&](float dy, Color c) {
        if (c.a <= 0.0f) return;
        ComPtr<ID2D1RoundedRectangleGeometry> body, moved;
        if (FAILED(impl_->factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ToD2D(r), rr, rr), &body))) return;
        const Rect m{r.x, r.y + dy, r.w, r.h};
        if (FAILED(impl_->factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ToD2D(m), rr, rr), &moved))) return;
        ComPtr<ID2D1PathGeometry> path;
        if (FAILED(impl_->factory->CreatePathGeometry(&path))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(path->Open(&sink))) return;
        body->CombineWithGeometry(moved.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, sink.Get());
        sink->Close();
        dc_->FillGeometry(path.Get(), impl_->Brush(c));
    };
    crescent(1.0f, specular);              // 顶缘：减去下移 1px 的自身
    crescent(-1.0f, Color{shade.r, shade.g, shade.b, shade.a * 0.35f});   // 底缘暗边更轻
}

void Painter::PrepareColor(Color color) {
    if (dc_) (void)impl_->Brush(color);
}

void Painter::DrawIcon(std::wstring_view glyph, const Rect& r, float size, Color color, Align align, float weight) {
    (void)weight;
    if (!dc_ || glyph.empty() || r.IsEmpty() || color.a <= 0.0f) return;
    TextTypography typo = RoleTypography(TextRole::Icon);
    typo.size = size > 0.0f ? size : 16.0f;
    TextLayout layout;
    layout.Layout(glyph, typo, 1.0e5f, false);
    const Size s = layout.ContentSize();
    float x = r.x;
    if (align == Align::Center) x = r.x + (r.w - s.w) * 0.5f;
    else if (align == Align::Trailing) x = r.Right() - s.w;
    layout.Draw(*this, {x, r.y + (r.h - s.h) * 0.5f}, color, Color{0, 0, 0, 0});
}

void Painter::DrawScrollThumb(const ScrollThumb& thumb, Color color) {
    if (!thumb.visible || thumb.rect.IsEmpty()) return;
    const float r = (std::min)(thumb.rect.w, thumb.rect.h) * 0.5f;
    FillRoundedRect(thumb.rect, r, color);
}

void Painter::DrawLine(Point a, Point b, Color color, float width) {
    if (!dc_ || color.a <= 0.0f || width <= 0.0f) return;
    dc_->DrawLine(ToD2D(a), ToD2D(b), impl_->Brush(color), width, impl_->Stroke(false));
}

void Painter::StrokeOpenPolyline(const Point* pts, int n, Color color, float width, bool dashed) {
    if (!dc_ || !pts || n < 2 || color.a <= 0.0f || width <= 0.0f || !impl_->factory) return;
    ComPtr<ID2D1PathGeometry> path;
    if (FAILED(impl_->factory->CreatePathGeometry(&path))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(&sink))) return;
    sink->BeginFigure(ToD2D(pts[0]), D2D1_FIGURE_BEGIN_HOLLOW);
    for (int i = 1; i < n; ++i) sink->AddLine(ToD2D(pts[i]));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) return;
    dc_->DrawGeometry(path.Get(), impl_->Brush(color), width, impl_->Stroke(dashed));
}

void Painter::FillPolygonLinear(const Point* pts, int n, Color top, Color bottom, float y_top, float y_bottom) {
    if (!dc_ || !pts || n < 3 || (top.a <= 0.0f && bottom.a <= 0.0f) || !impl_->factory) return;
    ID2D1LinearGradientBrush* b = impl_->Linear(top, bottom);
    if (!b) return;
    ComPtr<ID2D1PathGeometry> path;
    if (FAILED(impl_->factory->CreatePathGeometry(&path))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(&sink))) return;
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    sink->BeginFigure(ToD2D(pts[0]), D2D1_FIGURE_BEGIN_FILLED);
    for (int i = 1; i < n; ++i) sink->AddLine(ToD2D(pts[i]));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return;
    b->SetStartPoint({pts[0].x, y_top});
    b->SetEndPoint({pts[0].x, y_bottom > y_top + 0.5f ? y_bottom : y_top + 0.5f});
    dc_->FillGeometry(path.Get(), b);
}

void Painter::DrawArc(Point center, float radius, float start_degrees, float sweep_degrees, Color color, float width) {
    if (!dc_ || radius <= 0.0f || color.a <= 0.0f || width <= 0.0f || !impl_->factory) return;
    float sweep = std::clamp(sweep_degrees, -360.0f, 360.0f);
    if (std::fabs(sweep) < 0.01f) return;
    auto at = [&](float deg) {
        const float a = deg * kPi / 180.0f;
        return D2D1::Point2F(center.x + radius * std::cos(a), center.y + radius * std::sin(a));
    };
    ComPtr<ID2D1PathGeometry> path;
    if (FAILED(impl_->factory->CreatePathGeometry(&path))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(&sink))) return;
    sink->BeginFigure(at(start_degrees), D2D1_FIGURE_BEGIN_HOLLOW);
    // 满圈（或接近）拆成两段：单段弧起点终点重合时 D2D 画不出来。
    const int parts = std::fabs(sweep) > 359.0f ? 2 : 1;
    const float step = sweep / static_cast<float>(parts);
    for (int i = 1; i <= parts; ++i) {
        D2D1_ARC_SEGMENT seg{};
        seg.point = at(start_degrees + step * static_cast<float>(i));
        seg.size = D2D1::SizeF(radius, radius);
        seg.rotationAngle = 0.0f;
        seg.sweepDirection = step > 0.0f ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
        seg.arcSize = std::fabs(step) > 180.0f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
        sink->AddArc(seg);
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) return;
    dc_->DrawGeometry(path.Get(), impl_->Brush(color), width, impl_->Stroke(false));
}

void Painter::DrawChevron(Point center, float size, float degrees, Color color, float width) {
    const float s = size / 24.0f;
    const float a = degrees * kPi / 180.0f, c = std::cos(a), sn = std::sin(a);
    const Point base[3] = {{-6.0f * s, -3.0f * s}, {0.0f, 3.0f * s}, {6.0f * s, -3.0f * s}};
    Point pts[3];
    for (int i = 0; i < 3; ++i) pts[i] = {center.x + base[i].x * c - base[i].y * sn, center.y + base[i].x * sn + base[i].y * c};
    StrokeOpenPolyline(pts, 3, color, width, false);
}

void Painter::DrawGlow(const Rect& r, float radius, Color glow) { DrawGlow(r, radius, glow, 1.0f, true); }
void Painter::DrawGlow(const Rect& r, float radius, Color glow, float spread) { DrawGlow(r, radius, glow, spread, true); }

void Painter::DrawGlow(const Rect& r, float radius, Color glow, float spread, bool wrap_corners) {
    (void)wrap_corners;
    if (!dc_ || r.IsEmpty() || glow.a <= 0.0f || spread <= 0.0f) return;
    // 同心圆角环带：每环宽 extent/n，透明度按 (1−t)² 衰减（≈ box-shadow 0 0 20px 的高斯尾巴）。
    // 环带略加宽互相压住，抗锯齿接缝不露底。圆角随外扩同步长大，角上自然成径向。
    const float extent = 20.0f * spread;
    const int n = std::clamp(static_cast<int>(extent / 1.5f), 6, 16);
    const float band = extent / static_cast<float>(n);
    ID2D1SolidColorBrush* brush = impl_->Brush(glow);
    for (int i = 0; i < n; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
        const float d = t * extent;
        const float fall = (1.0f - t) * (1.0f - t);
        Color c = glow;
        c.a = glow.a * fall * 0.55f;
        if (c.a < 0.002f) continue;
        brush->SetColor(ToD2D(c));
        const Rect g = r.Inset(-d, -d);
        const float rr = ClampRadius(g, radius + d);
        dc_->DrawRoundedRectangle(D2D1::RoundedRect(ToD2D(g), rr, rr), brush, band * 1.15f);
    }
}

// ---- 位图 ----

void Painter::DrawBitmap(ID2D1Bitmap* bitmap, const Rect& dest, bool smooth) {
    if (!dc_ || !bitmap || dest.IsEmpty()) return;
    const D2D1_RECT_F d = ToD2D(dest);
    dc_->DrawBitmap(bitmap, &d, 1.0f, smooth ? D2D1_INTERPOLATION_MODE_LINEAR : D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                    nullptr, nullptr);
}

ID2D1Bitmap1* Painter::CreateBitmapBgra(uint32_t width, uint32_t height, const void* pixels, uint32_t stride) {
    if (!dc_ || width == 0 || height == 0) return nullptr;
    const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    ID2D1Bitmap1* bmp = nullptr;
    if (FAILED(dc_->CreateBitmap(D2D1::SizeU(width, height), pixels, stride, props, &bmp))) return nullptr;
    return bmp;
}

// ---- 程序化着色器 ----

bool Painter::DrawShader(const Rect& r, const ShaderParams& params) {
    if (!dc_ || r.IsEmpty()) return false;
    if (!impl_->shader && !impl_->shader_failed) {
        impl_->shader.Attach(CreateShaderEffect(dc_));
        impl_->shader_failed = !impl_->shader;
    }
    if (!impl_->shader) return false;
    D2D1_MATRIX_3X2_F cur;
    dc_->GetTransform(&cur);
    // 效果按"输出像素"出图：1 输出像素 = 1/d DIP（d = 当前变换的缩放，含 DPI），保证物理像素级清晰。
    const float d = std::max(0.05f, std::sqrt(cur._11 * cur._11 + cur._12 * cur._12));
    ShaderConstants c{};
    FillShaderConstants(c, params, r.w * d, r.h * d, d, params.time);
    if (!SetShaderConstants(impl_->shader.Get(), c)) return false;
    dc_->PushAxisAlignedClip(ToD2D(r), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const D2D1::Matrix3x2F local = D2D1::Matrix3x2F::Scale(1.0f / d, 1.0f / d) * D2D1::Matrix3x2F::Translation(r.x, r.y);
    const D2D1::Matrix3x2F base(cur._11, cur._12, cur._21, cur._22, cur._31, cur._32);
    dc_->SetTransform(local * base);
    dc_->DrawImage(impl_->shader.Get(), D2D1_INTERPOLATION_MODE_LINEAR);
    dc_->SetTransform(cur);
    dc_->PopAxisAlignedClip();
    return true;
}

// ---- 裁剪 ----

void Painter::PushClip(const Rect& r, bool antialias) {
    if (!dc_) return;
    dc_->PushAxisAlignedClip(ToD2D(r), antialias ? D2D1_ANTIALIAS_MODE_PER_PRIMITIVE : D2D1_ANTIALIAS_MODE_ALIASED);
    impl_->stack.push_back({Impl::Kind::Clip, {}});
    if (clip_depth_ == 0) frame_clip_ = r;
    ++clip_depth_;
}

void Painter::PopClip() {
    if (!dc_) return;
    impl_->Pop(Impl::Kind::Clip);
    clip_depth_ = std::max(0, clip_depth_ - 1);
}

void Painter::PrepareRoundedClip(const Rect& r, float radius) {
    if (dc_) impl_->RoundGeometry(r, radius);
}

void Painter::PushRoundedClip(const Rect& r, float radius) {
    if (!dc_) return;
    ID2D1RoundedRectangleGeometry* g = impl_->RoundGeometry(r, radius);
    if (!g) {
        impl_->stack.push_back({Impl::Kind::NoLayer, {}});
        return;
    }
    const D2D1_LAYER_PARAMETERS1 p = D2D1::LayerParameters1(D2D1::InfiniteRect(), g, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                            D2D1::IdentityMatrix(), 1.0f, nullptr, D2D1_LAYER_OPTIONS1_NONE);
    dc_->PushLayer(p, nullptr);
    impl_->stack.push_back({Impl::Kind::Layer, {}});
}

void Painter::PopRoundedClip() {
    if (dc_) impl_->Pop(Impl::Kind::Layer);
}

// ---- 变换 ----

void Painter::PushRotate(Point origin, float degrees) {
    if (!dc_) return;
    impl_->PushTransform(D2D1::Matrix3x2F::Rotation(degrees, ToD2D(origin)));
}

void Painter::PushScale(Point origin, float sx, float sy) {
    if (!dc_) return;
    if (std::fabs(sx - 1.0f) < 1e-4f && std::fabs(sy - 1.0f) < 1e-4f) {
        impl_->PushTransform(D2D1::Matrix3x2F::Identity());   // 仍要压一条，保证与 PopTransform 配对
        return;
    }
    impl_->PushTransform(D2D1::Matrix3x2F::Scale(sx, sy, ToD2D(origin)));
}

void Painter::PushTranslate(float dx, float dy) {
    if (!dc_) return;
    impl_->PushTransform(D2D1::Matrix3x2F::Translation(dx, dy));
}

void Painter::PopTransform() {
    if (dc_) impl_->Pop(Impl::Kind::Transform);
}

// ---- 透明度 ----

void Painter::PushOpacity(float alpha) {
    if (!dc_) return;
    if (alpha >= 0.999f) {
        impl_->stack.push_back({Impl::Kind::NoLayer, {}});
        return;
    }
    const D2D1_LAYER_PARAMETERS1 p = D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                            D2D1::IdentityMatrix(), std::max(0.0f, alpha), nullptr,
                                                            D2D1_LAYER_OPTIONS1_NONE);
    dc_->PushLayer(p, nullptr);
    impl_->stack.push_back({Impl::Kind::Layer, {}});
}

void Painter::PopOpacity() {
    if (dc_) impl_->Pop(Impl::Kind::Layer);
}

}  // namespace lg::rt
