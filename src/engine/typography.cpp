// typography.cpp —— lg::AddFont / 覆盖层字体集合 / lg::DrawIcon。
#include <cmath>
#include <algorithm>
#include "lg/Draw.h"
#include "engine/icons.h"
#include "engine/typography.h"
#include "lg/Window.h"
#include "runtime/hosted.h"
#include <d2d1_3.h>
#include <d2d1effects.h>
#include <dwrite_3.h>
#include "runtime/embedded_fonts.h"
#include <wrl/client.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace lg {

using Microsoft::WRL::ComPtr;

namespace {

constexpr const wchar_t* kFallbackFamily = L"Segoe UI Variable Text";

struct FontState {
    std::vector<std::wstring> files;
    std::wstring family = L"Geist";
    uint32_t generation = 1;
    // 按工厂缓存的集合（工厂为进程共享单例，实际只有一个）。
    IDWriteFactory* factory = nullptr;
    uint32_t built_generation = 0;
    ComPtr<IDWriteFontCollection> collection;
    bool family_in_collection = false;
    bool family_in_system = false;
    std::wstring resolved;
};

FontState& Fonts() {
    static rt::detail::UiCache<FontState> storage;
    return storage.Get();
}

bool HasFamily(IDWriteFontCollection* c, const std::wstring& family) {
    if (!c || family.empty()) return false;
    UINT32 index = 0;
    BOOL exists = FALSE;
    return SUCCEEDED(c->FindFamilyName(family.c_str(), &index, &exists)) && exists;
}

void Rebuild(FontState& f, IDWriteFactory* factory) {
    f.factory = factory;
    f.built_generation = f.generation;
    f.collection.Reset();
    f.family_in_collection = false;
    ComPtr<IDWriteFactory5> f5;
    if (SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(&f5)))) {
        ComPtr<IDWriteFontSetBuilder1> builder;
        if (SUCCEEDED(f5->CreateFontSetBuilder(&builder))) {
            rt::AppendEmbeddedFonts(*builder.Get());
            for (const std::wstring& path : f.files) {
                ComPtr<IDWriteFontFile> file;
                if (SUCCEEDED(f5->CreateFontFileReference(path.c_str(), nullptr, &file))) builder->AddFontFile(file.Get());
            }
            ComPtr<IDWriteFontSet> set;
            ComPtr<IDWriteFontCollection1> c1;
            if (SUCCEEDED(builder->CreateFontSet(&set)) && SUCCEEDED(f5->CreateFontCollectionFromFontSet(set.Get(), &c1))) {
                f.collection = c1;
            }
        }
    }
    f.family_in_collection = HasFamily(f.collection.Get(), f.family);
    ComPtr<IDWriteFontCollection> system;
    f.family_in_system = !f.family_in_collection && SUCCEEDED(factory->GetSystemFontCollection(&system, FALSE)) &&
                         HasFamily(system.Get(), f.family);
    f.resolved = (f.family_in_collection || f.family_in_system) ? f.family : std::wstring(kFallbackFamily);
}

// 读字体文件的首个族名（不依赖 LUMEN 的返回值，自己的工厂也能确认）。
std::wstring FirstFamily(const std::wstring& path) {
    ComPtr<IDWriteFactory5> f5;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                                   reinterpret_cast<IUnknown**>(f5.GetAddressOf())))) {
        return {};
    }
    ComPtr<IDWriteFontSetBuilder1> builder;
    ComPtr<IDWriteFontFile> file;
    ComPtr<IDWriteFontSet> set;
    ComPtr<IDWriteFontCollection1> c1;
    if (FAILED(f5->CreateFontSetBuilder(&builder)) || FAILED(f5->CreateFontFileReference(path.c_str(), nullptr, &file)) ||
        FAILED(builder->AddFontFile(file.Get())) || FAILED(builder->CreateFontSet(&set)) ||
        FAILED(f5->CreateFontCollectionFromFontSet(set.Get(), &c1)) || c1->GetFontFamilyCount() == 0) {
        return {};
    }
    ComPtr<IDWriteFontFamily1> fam;
    ComPtr<IDWriteLocalizedStrings> names;
    if (FAILED(c1->GetFontFamily(0, &fam)) || FAILED(fam->GetFamilyNames(&names))) return {};
    UINT32 idx = 0;
    BOOL exists = FALSE;
    if (FAILED(names->FindLocaleName(L"en-us", &idx, &exists)) || !exists) idx = 0;
    UINT32 len = 0;
    if (FAILED(names->GetStringLength(idx, &len))) return {};
    std::wstring out(len + 1, L'\0');
    if (FAILED(names->GetString(idx, out.data(), len + 1))) return {};
    out.resize(len);
    return out;
}

// DrawIcon 的画刷：按设备上下文缓存一支，每次改颜色。
struct IconBrush {
    // 持有 dc 引用：设备重建后新 dc 不会复用同一地址而误用旧设备的画刷。
    ComPtr<ID2D1DeviceContext2> dc;
    ComPtr<ID2D1SolidColorBrush> brush;
};

} // namespace

std::wstring AddFont(std::wstring_view path) {
    const std::wstring p(path);
    std::wstring family = lg::App::AddFont(path);
    const std::wstring own = FirstFamily(p);
    if (own.empty() && family.empty()) return {};
    FontState& f = Fonts();
    f.files.push_back(p);
    ++f.generation;
    return family.empty() ? own : family;
}

std::wstring AddFont(std::span<const std::byte> bytes) {
    auto family = lg::App::AddFont(bytes);
    if (!family.empty()) ++Fonts().generation;
    return family;
}

void SetOverlayFontFamily(std::wstring_view family) {
    FontState& f = Fonts();
    if (f.family == family) return;
    f.family.assign(family);
    ++f.generation;
}

std::wstring_view OverlayFontFamily() noexcept { return Fonts().family; }

void DrawIcon(lg::Painter& painter, Icon icon, const lg::Rect& rect, lg::Color color, float stroke, bool fill) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc || icon == Icon::None || color.a <= 0.0f) return;
    static rt::detail::UiCache<IconBrush> storage;
    auto& cache = storage.Get();
    if (cache.dc.Get() != dc || !cache.brush) {
        cache.brush.Reset();
        cache.dc.Reset();
        if (FAILED(dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), &cache.brush))) return;
        cache.dc = dc;
    }
    cache.brush->SetColor(D2D1::ColorF(color.r, color.g, color.b, color.a));
    engine::DrawIconOn(dc, cache.brush.Get(), icon, D2D1::RectF(rect.x, rect.y, rect.x + rect.w, rect.y + rect.h),
                       stroke, fill);
}

namespace {
ID2D1SolidColorBrush* PathBrush(ID2D1DeviceContext2* dc, lg::Color color) {
    static rt::detail::UiCache<IconBrush> storage;
    auto& cache = storage.Get();
    if (cache.dc.Get() != dc || !cache.brush) {
        cache.brush.Reset();
        cache.dc.Reset();
        if (FAILED(dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), &cache.brush))) return nullptr;
        cache.dc = dc;
    }
    cache.brush->SetColor(D2D1::ColorF(color.r, color.g, color.b, color.a));
    return cache.brush.Get();
}

ComPtr<ID2D1PathGeometry> BuildPath(ID2D1DeviceContext2* dc, const lg::Point* pts, int n, bool closed) {
    ComPtr<ID2D1Factory> factory;
    dc->GetFactory(&factory);
    ComPtr<ID2D1PathGeometry> geo;
    ComPtr<ID2D1GeometrySink> sink;
    if (!factory || FAILED(factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) return nullptr;
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    sink->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), closed ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
    for (int i = 1; i < n; ++i) sink->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
    sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) return nullptr;
    return geo;
}
}  // namespace

void FillPolygon(lg::Painter& painter, const lg::Point* pts, int n, lg::Color color) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc || !pts || n < 3 || color.a <= 0.0f) return;
    ID2D1SolidColorBrush* brush = PathBrush(dc, color);
    ComPtr<ID2D1PathGeometry> geo = BuildPath(dc, pts, n, true);
    if (brush && geo) dc->FillGeometry(geo.Get(), brush);
}

void FillGradient(lg::Painter& painter, const lg::Rect& r, float radius, const lg::Color* stops, int n,
                  bool vertical) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc || !stops || n < 2 || r.w <= 0.0f || r.h <= 0.0f) return;
    n = std::min(n, 16);
    // 停靠点集合按颜色缓存（换设备上下文清空）；画刷每次只改起止点。
    struct Entry {
        std::vector<float> key;
        ComPtr<ID2D1LinearGradientBrush> brush;
    };
    static ID2D1DeviceContext2* owner = nullptr;
    static rt::detail::UiCache<std::vector<Entry>> storage;
    auto& cache = storage.Get();
    if (owner != dc) {
        cache.clear();
        owner = dc;
    }
    std::vector<float> key;
    key.reserve(static_cast<size_t>(n) * 4);
    for (int i = 0; i < n; ++i) {
        key.push_back(stops[i].r);
        key.push_back(stops[i].g);
        key.push_back(stops[i].b);
        key.push_back(stops[i].a);
    }
    ID2D1LinearGradientBrush* brush = nullptr;
    for (Entry& e : cache) {
        if (e.key == key) {
            brush = e.brush.Get();
            break;
        }
    }
    if (!brush) {
        D2D1_GRADIENT_STOP gs[16];
        for (int i = 0; i < n; ++i) {
            gs[i].position = static_cast<float>(i) / static_cast<float>(n - 1);
            gs[i].color = D2D1::ColorF(stops[i].r, stops[i].g, stops[i].b, stops[i].a);
        }
        ComPtr<ID2D1GradientStopCollection> coll;
        ComPtr<ID2D1LinearGradientBrush> made;
        if (FAILED(dc->CreateGradientStopCollection(gs, static_cast<UINT32>(n), D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP,
                                                    &coll)) ||
            FAILED(dc->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(1, 0)), coll.Get(), &made))) {
            return;
        }
        if (cache.size() >= 48) cache.erase(cache.begin());
        cache.push_back({std::move(key), made});
        brush = made.Get();
    }
    brush->SetStartPoint(D2D1::Point2F(r.x, r.y));
    brush->SetEndPoint(vertical ? D2D1::Point2F(r.x, r.y + r.h) : D2D1::Point2F(r.x + r.w, r.y));
    const float rad = std::clamp(radius, 0.0f, std::min(r.w, r.h) * 0.5f);
    dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), rad, rad), brush);
}

void StrokeRoundPolyline(lg::Painter& painter, const lg::Point* pts, int n, lg::Color color, float width) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc || !pts || n < 2 || color.a <= 0.0f) return;
    ID2D1SolidColorBrush* brush = PathBrush(dc, color);
    ComPtr<ID2D1PathGeometry> geo = BuildPath(dc, pts, n, false);
    ComPtr<ID2D1Factory> factory;
    dc->GetFactory(&factory);
    if (brush && geo) dc->DrawGeometry(geo.Get(), brush, width, engine::IconStrokeStyle(factory.Get()));
}

bool TextRun::Set(std::wstring_view text, float size, uint16_t weight, std::wstring_view family) {
    const std::wstring_view fam = family.empty() ? OverlayFontFamily() : family;
    if (laid_ && text == text_ && typography_.size == size && typography_.weight == weight && typography_.family == fam) {
        return false;
    }
    text_.assign(text);
    typography_.family.assign(fam);
    typography_.size = size;
    typography_.weight = weight;
    typography_.alignment = lg::Align::Leading;
    layout_.Layout(text_, typography_, 100000.0f, false);
    laid_ = true;
    return true;
}

lg::Size TextRun::Size() const noexcept {
    if (!laid_ || text_.empty()) return {0.0f, typography_.size * 1.25f};
    const lg::Size s = layout_.ContentSize();
    return {s.w, s.h};
}

lg::Point TextRun::CenterIn(const lg::Rect& r) const noexcept {
    const lg::Size s = Size();
    return {r.x + (r.w - s.w) * 0.5f, r.y + (r.h - s.h) * 0.5f};
}

void TextRun::Prepare(lg::Painter& painter, lg::Point origin, lg::Color color, lg::Color backdrop) {
    if (laid_ && !text_.empty()) layout_.Prepare(painter, origin, color, backdrop.a > 0.0f ? backdrop : painter.Backdrop());
}

void TextRun::Draw(lg::Painter& painter, lg::Point origin, lg::Color color, lg::Color backdrop) {
    if (laid_ && !text_.empty() && color.a > 0.0f) {
        layout_.Draw(painter, origin, color, backdrop.a > 0.0f ? backdrop : painter.Backdrop());
    }
}

float TextRun::Baseline() const noexcept {
    if (!laid_) return 0.0f;
    const auto lines = layout_.Lines();
    return lines.empty() ? 0.0f : lines.front().baseline;
}

namespace {
// 13 个采样：中心 + 半径 0.5 的 6 个 + 半径 1 的 6 个（错开 30°）。只作真高斯不可用时的退路。
template <class F>
void EachBlurTap(float blur, float alpha, F&& f) {
    if (blur < 0.25f) {
        f(0.0f, 0.0f, alpha);
        return;
    }
    // 13 层叠在一起时中心不透明度回到 alpha：1 − (1 − a)^13 = alpha。
    const float a = 1.0f - std::pow(1.0f - std::min(alpha, 0.999f), 1.0f / 13.0f);
    // 半径越大越淡（整体更像高斯而不是一圈重影）。
    const float fade = 1.0f / (1.0f + blur * 0.08f);
    f(0.0f, 0.0f, a);
    for (int i = 0; i < 6; ++i) {
        const float t = 1.0471976f * static_cast<float>(i);
        f(std::cos(t) * blur * 0.5f, std::sin(t) * blur * 0.5f, a);
        f(std::cos(t + 0.5235988f) * blur, std::sin(t + 0.5235988f) * blur, a * fade);
    }
}

// ---- 真高斯：离屏白色蒙版（按内容缓存）→ 颜色矩阵上色 → 高斯模糊 → 贴回主 dc ----
// 蒙版用同一设备上的第二个设备上下文画，不碰主 dc 的目标与裁剪栈；上色和模糊在主 dc 上做，
// 所以位图内容与颜色、透明度、模糊半径、位置都无关：进出场动画里只有第一帧要画位图。
struct BlurCache {
    void* device = nullptr;
    ComPtr<ID2D1DeviceContext> aux;
    ComPtr<ID2D1SolidColorBrush> white;
    ComPtr<ID2D1Effect> tint, blur;
    ComPtr<IDWriteFactory> dwrite;
    bool failed = false;
    struct Entry {
        ComPtr<ID2D1Bitmap1> bitmap;
        float pad = 0.0f;   // 内容原点在位图里的偏移（设备像素）
        uint64_t used = 0;
    };
    std::unordered_map<uint64_t, Entry> entries;
    uint64_t tick = 0;

    void Reset(void* identity) {
        device = identity;
        aux.Reset();
        white.Reset();
        tint.Reset();
        blur.Reset();
        entries.clear();
        failed = false;
    }
};

BlurCache& Blurs() {
    static rt::detail::UiCache<BlurCache> storage;
    return storage.Get();
}

uint64_t HashMix(uint64_t h, uint64_t v) noexcept {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h;
}

// 主 dc 当前可用真高斯：轴对齐正缩放、96 DPI（DIP = 设备像素 / m._11）。
bool BlurReady(lg::Painter& painter, D2D1_MATRIX_3X2_F& m) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc) return false;
    BlurCache& c = Blurs();
    if (painter.DeviceIdentity() != c.device) c.Reset(painter.DeviceIdentity());
    if (c.failed) return false;
    dc->GetTransform(&m);
    // 允许不等比缩放（Popover 的内容随玻璃宽高各自放大），不允许旋转 / 斜切。
    if (std::fabs(m._12) > 1e-4f || std::fabs(m._21) > 1e-4f || m._11 <= 0.0f || m._22 <= 0.0f) return false;
    float dx = 96.0f, dy = 96.0f;
    dc->GetDpi(&dx, &dy);
    if (std::fabs(dx - 96.0f) > 0.5f || std::fabs(dy - 96.0f) > 0.5f) return false;
    if (c.aux) return true;
    ComPtr<ID2D1Device> device;
    dc->GetDevice(&device);
    if (!device || FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &c.aux)) ||
        FAILED(c.aux->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &c.white)) ||
        FAILED(dc->CreateEffect(CLSID_D2D1ColorMatrix, &c.tint)) || FAILED(dc->CreateEffect(CLSID_D2D1GaussianBlur, &c.blur))) {
        c.Reset(painter.DeviceIdentity());
        c.failed = true;
        return false;
    }
    c.aux->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
    c.aux->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    c.aux->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    c.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
    c.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, static_cast<UINT32>(2));   // QUALITY：不降采样
    c.tint->SetValue(D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, TRUE);
    c.blur->SetInputEffect(0, c.tint.Get());
    return true;
}

// 找到或画出一张白色蒙版：draw(aux, pad) 在 (pad, pad) 处画内容（设备像素）。
template <class F>
BlurCache::Entry* Mask(BlurCache& c, uint64_t key, int w, int h, int pad, F&& draw) {
    ++c.tick;
    if (auto it = c.entries.find(key); it != c.entries.end()) {
        it->second.used = c.tick;
        return &it->second;
    }
    if (c.entries.size() >= 32) {
        auto oldest = c.entries.begin();
        for (auto i = c.entries.begin(); i != c.entries.end(); ++i) {
            if (i->second.used < oldest->second.used) oldest = i;
        }
        c.entries.erase(oldest);
    }
    const UINT32 bw = static_cast<UINT32>(std::max(1, w + pad * 2)), bh = static_cast<UINT32>(std::max(1, h + pad * 2));
    const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    ComPtr<ID2D1Bitmap1> bmp;
    if (FAILED(c.aux->CreateBitmap(D2D1::SizeU(bw, bh), nullptr, 0, props, &bmp))) return nullptr;
    c.aux->SetTarget(bmp.Get());
    c.aux->BeginDraw();
    c.aux->SetTransform(D2D1::Matrix3x2F::Identity());
    c.aux->Clear(D2D1::ColorF(0, 0, 0, 0));
    draw(c.aux.Get(), static_cast<float>(pad));
    const HRESULT hr = c.aux->EndDraw();
    c.aux->SetTarget(nullptr);
    if (FAILED(hr)) return nullptr;
    BlurCache::Entry e;
    e.bitmap = bmp;
    e.pad = static_cast<float>(pad);
    e.used = c.tick;
    return &(c.entries[key] = std::move(e));
}

// 蒙版的栅格比例：设备比例按 1/4 取整，缩放动画（错误胶囊 0.9 → 1）里蒙版不必每帧重画，余量由贴图变换补上。
float RasterScale(const D2D1_MATRIX_3X2_F& m) noexcept { return std::max(0.25f, std::round(m._11 * 4.0f) * 0.25f); }

// 把蒙版上色、模糊后贴到主 dc：at = 内容原点（DIP），sigma = DIP，rs = 蒙版的栅格比例。
void Compose(lg::Painter& painter, const D2D1_MATRIX_3X2_F& m, BlurCache::Entry& e, lg::Point at, lg::Color color,
             float sigma, float rs) {
    BlurCache& c = Blurs();
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    // 直通 alpha 的白色蒙版 (1,1,1,a) → (r,g,b, a × alpha)。
    D2D1_MATRIX_5X4_F cm{};
    cm._44 = std::clamp(color.a, 0.0f, 1.0f);
    cm._51 = color.r;
    cm._52 = color.g;
    cm._53 = color.b;
    c.tint->SetInput(0, e.bitmap.Get());
    c.tint->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, cm);
    c.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, std::max(0.0f, sigma * rs));
    const float kx = m._11 / rs, ky = m._22 / rs;
    const float x = at.x * m._11 + m._31 - e.pad * kx, y = at.y * m._22 + m._32 - e.pad * ky;
    dc->SetTransform(D2D1::Matrix3x2F::Scale(kx, ky) * D2D1::Matrix3x2F::Translation(x, y));
    dc->DrawImage(c.blur.Get(), D2D1_INTERPOLATION_MODE_LINEAR);
    dc->SetTransform(m);
}

bool RunBlurredGpu(lg::Painter& painter, TextRun& run, lg::Point origin, lg::Color color, float blur) {
    D2D1_MATRIX_3X2_F m{};
    if (!BlurReady(painter, m)) return false;
    BlurCache& c = Blurs();
    const lg::TextTypography& ty = run.Typography();
    const float s = RasterScale(m);
    const float size_px = std::max(1.0f, ty.size * s);
    uint64_t key = 0x7465787400000000ull;
    for (wchar_t ch : run.Text()) key = HashMix(key, static_cast<uint64_t>(ch));
    for (wchar_t ch : ty.family) key = HashMix(key, static_cast<uint64_t>(ch) << 20);
    key = HashMix(key, static_cast<uint64_t>(std::lround(size_px * 16.0f)));
    key = HashMix(key, ty.weight);
    key = HashMix(key, engine::FontGeneration());
    if (!c.dwrite && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                reinterpret_cast<IUnknown**>(c.dwrite.GetAddressOf())))) {
        return false;
    }
    const lg::Size box = run.Size();
    const int w = static_cast<int>(std::ceil(box.w * s)) + 2, h = static_cast<int>(std::ceil(box.h * s)) + 2;
    const int pad = static_cast<int>(std::ceil(size_px * 0.3f)) + 2;
    const float run_base = run.Baseline() * s;
    bool ok = true;
    BlurCache::Entry* e = Mask(c, key, w, h, pad, [&](ID2D1DeviceContext* aux, float p) {
        IDWriteFontCollection* coll = nullptr;
        std::wstring family = ty.family;
        if (family == OverlayFontFamily()) family = engine::OverlayFont(c.dwrite.Get(), &coll);
        ComPtr<IDWriteTextFormat> fmt;
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(c.dwrite->CreateTextFormat(family.c_str(), coll, static_cast<DWRITE_FONT_WEIGHT>(ty.weight),
                                              DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size_px, L"", &fmt)) ||
            FAILED(fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) ||
            FAILED(c.dwrite->CreateTextLayout(run.Text().data(), static_cast<UINT32>(run.Text().size()), fmt.Get(),
                                              100000.0f, 100000.0f, &layout))) {
            ok = false;
            return;
        }
        // 基线对齐 LUMEN 的排版：模糊收尾切回清晰文字时不跳。
        DWRITE_LINE_METRICS lm{};
        UINT32 lines = 0;
        float dy = 0.0f;
        if (SUCCEEDED(layout->GetLineMetrics(&lm, 1, &lines)) && lines > 0 && run_base > 0.0f) dy = run_base - lm.baseline;
        aux->DrawTextLayout(D2D1::Point2F(p, p + dy), layout.Get(), c.white.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    });
    if (!ok || !e) {
        c.entries.erase(key);
        return false;
    }
    Compose(painter, m, *e, origin, color, blur, s);
    return true;
}

bool IconBlurredGpu(lg::Painter& painter, Icon icon, const lg::Rect& rect, lg::Color color, float blur, float stroke) {
    D2D1_MATRIX_3X2_F m{};
    if (!BlurReady(painter, m)) return false;
    BlurCache& c = Blurs();
    const float s = RasterScale(m);
    const float wpx = rect.w * s, hpx = rect.h * s;
    uint64_t key = 0x69636f6e00000000ull;
    key = HashMix(key, static_cast<uint64_t>(icon));
    key = HashMix(key, static_cast<uint64_t>(std::lround(wpx * 8.0f)));
    key = HashMix(key, static_cast<uint64_t>(std::lround(hpx * 8.0f)));
    key = HashMix(key, static_cast<uint64_t>(std::lround(stroke * 100.0f)));
    const int pad = static_cast<int>(std::ceil(std::max(wpx, hpx) * 0.15f)) + 2;
    BlurCache::Entry* e = Mask(c, key, static_cast<int>(std::ceil(wpx)), static_cast<int>(std::ceil(hpx)), pad,
                               [&](ID2D1DeviceContext* aux, float p) {
                                   engine::DrawIconOn(aux, c.white.Get(), icon, D2D1::RectF(p, p, p + wpx, p + hpx), stroke, false);
                               });
    if (!e) return false;
    Compose(painter, m, *e, {rect.x, rect.y}, color, blur, s);
    return true;
}
}  // namespace

namespace engine {
bool DrawBlurredCustom(lg::Painter& painter, const lg::Rect& box, lg::Color color, float blur, uint64_t key,
                       const BlurDrawFn& draw) {
    if (!draw || box.w <= 0.0f || box.h <= 0.0f) return false;
    D2D1_MATRIX_3X2_F m{};
    if (!BlurReady(painter, m)) return false;
    BlurCache& c = Blurs();
    const float s = RasterScale(m);
    const float wpx = box.w * s, hpx = box.h * s;
    uint64_t k = HashMix(0x6375737400000000ull, key);
    k = HashMix(k, static_cast<uint64_t>(std::lround(wpx * 8.0f)));
    k = HashMix(k, static_cast<uint64_t>(std::lround(hpx * 8.0f)));
    const int pad = static_cast<int>(std::ceil(std::max(wpx, hpx) * 0.15f)) + 2;
    BlurCache::Entry* e = Mask(c, k, static_cast<int>(std::ceil(wpx)), static_cast<int>(std::ceil(hpx)), pad,
                               [&](ID2D1DeviceContext* aux, float p) {
                                   c.white->SetColor(D2D1::ColorF(1, 1, 1, 1));
                                   draw(aux, c.white.Get(), p, p, s);
                                   c.white->SetColor(D2D1::ColorF(1, 1, 1, 1));
                               });
    if (!e) return false;
    Compose(painter, m, *e, {box.x, box.y}, color, blur, s);
    return true;
}
}  // namespace engine

void DrawRunBlurred(lg::Painter& painter, TextRun& run, lg::Point origin, lg::Color color, float blur,
                    bool prepare, lg::Color backdrop) {
    // Prepare 仍按叠画准备：Draw 时真高斯不可用也能退回。
    if (!prepare && blur >= 0.25f && color.a > 0.0f && !run.Empty() && RunBlurredGpu(painter, run, origin, color, blur)) return;
    EachBlurTap(blur, color.a, [&](float dx, float dy, float a) {
        lg::Color c = color;
        c.a = a;
        const lg::Point o{origin.x + dx, origin.y + dy};
        if (prepare) run.Prepare(painter, o, c, backdrop);
        else run.Draw(painter, o, c, backdrop);
    });
}

void DrawIconBlurred(lg::Painter& painter, Icon icon, const lg::Rect& rect, lg::Color color, float blur,
                     float stroke) {
    if (blur >= 0.25f && color.a > 0.0f && icon != Icon::None && IconBlurredGpu(painter, icon, rect, color, blur, stroke)) return;
    EachBlurTap(blur, color.a, [&](float dx, float dy, float a) {
        lg::Color c = color;
        c.a = a;
        DrawIcon(painter, icon, {rect.x + dx, rect.y + dy, rect.w, rect.h}, c, stroke);
    });
}

namespace {
struct FadeBrush {
    ID2D1DeviceContext2* dc = nullptr;
    ComPtr<ID2D1LinearGradientBrush> brush;
};
}  // namespace

bool PushFadeMask(lg::Painter& painter, float x0, float x1, const lg::Rect& bounds) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc || x1 <= x0) return false;
    static rt::detail::UiCache<FadeBrush> storage;
    auto& cache = storage.Get();
    if (cache.dc != dc || !cache.brush) {
        cache.brush.Reset();
        cache.dc = nullptr;
        const D2D1_GRADIENT_STOP gs[3] = {{0.0f, D2D1::ColorF(0, 0, 0, 0)}, {0.5f, D2D1::ColorF(0, 0, 0, 1)},
                                          {1.0f, D2D1::ColorF(0, 0, 0, 0)}};
        ComPtr<ID2D1GradientStopCollection> coll;
        if (FAILED(dc->CreateGradientStopCollection(gs, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &coll)) ||
            FAILED(dc->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(1, 0)), coll.Get(), &cache.brush))) {
            return false;
        }
        cache.dc = dc;
    }
    cache.brush->SetStartPoint(D2D1::Point2F(x0, bounds.y));
    cache.brush->SetEndPoint(D2D1::Point2F(x1, bounds.y));
    dc->PushLayer(D2D1::LayerParameters1(D2D1::RectF(bounds.x, bounds.y, bounds.x + bounds.w, bounds.y + bounds.h), nullptr,
                                         D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1.0f, cache.brush.Get(),
                                         D2D1_LAYER_OPTIONS1_NONE),
                  nullptr);
    return true;
}

void PopFadeMask(lg::Painter& painter) {
    if (ID2D1DeviceContext2* dc = painter.DeviceContext()) dc->PopLayer();
}

namespace engine {

const wchar_t* OverlayFont(IDWriteFactory* factory, IDWriteFontCollection** collection) {
    FontState& f = Fonts();
    if (collection) *collection = nullptr;
    if (!factory) return kFallbackFamily;
    if (f.factory != factory || f.built_generation != f.generation) Rebuild(f, factory);
    if (collection && f.family_in_collection) *collection = f.collection.Get();
    return f.resolved.c_str();
}

uint32_t FontGeneration() noexcept { return Fonts().generation; }

} // namespace engine
} // namespace lg
