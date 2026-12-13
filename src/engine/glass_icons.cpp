// glass_icons.cpp —— lg::DrawGlassIcon：液态玻璃彩色图标。
// 内嵌 SVG（tools/genglassicons.py 生成）→ ID2D1SvgDocument，按「设备上下文 + 图标 + 着色」缓存；
// 每帧只改根节点 opacity 与变换，静止时不做任何解析或分配。
#include "lg/GlassIcons.h"
#include "runtime/hosted.h"
#include <d2d1_3.h>
#include <d2d1svg.h>
#include <objbase.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <unordered_map>

namespace lg {

using Microsoft::WRL::ComPtr;

namespace {

struct Entry {
    const char* name;
    const char* svg;
    uint16_t glyphs[4];   // Segoe Fluent 字形，0 结尾
};

constexpr Entry kIcons[] = {
#include "engine/glass_icons_data.inc"
};
static_assert(std::size(kIcons) == static_cast<size_t>(GlassIcon::Count), "glass_icons_data.inc 与 GlassIcon 不一致");

// 文件夹强调色占位（亮, 中, 深）：tint 时整体替换。
constexpr const char* kAccent[3] = {
#include "engine/glass_icons_accent.inc"
};

const Entry* Find(GlassIcon icon) noexcept {
    const auto i = static_cast<size_t>(icon);
    if (i == 0 || i >= std::size(kIcons)) return nullptr;
    return &kIcons[i];
}

uint8_t Channel(float v) noexcept {
    return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

void Hex(char out[8], float r, float g, float b) noexcept {
    std::snprintf(out, 8, "#%02X%02X%02X", Channel(r), Channel(g), Channel(b));
}

// 强调色 → 亮（向白混 55%）/ 中（原色）/ 深（向黑混 30%），与默认蓝的三档比例一致。
std::string TintSvg(const char* svg, Color tint) {
    std::string out(svg);
    char hex[3][8];
    Hex(hex[0], tint.r + (1.0f - tint.r) * 0.55f, tint.g + (1.0f - tint.g) * 0.55f, tint.b + (1.0f - tint.b) * 0.55f);
    Hex(hex[1], tint.r, tint.g, tint.b);
    Hex(hex[2], tint.r * 0.70f, tint.g * 0.70f, tint.b * 0.70f);
    for (int k = 0; k < 3; ++k) {
        const size_t n = std::strlen(kAccent[k]);
        for (size_t at = out.find(kAccent[k]); at != std::string::npos; at = out.find(kAccent[k], at + 7))
            out.replace(at, n, hex[k]);
    }
    return out;
}

bool HasAccent(const char* svg) noexcept { return std::strstr(svg, kAccent[1]) != nullptr; }

ComPtr<ID2D1SvgDocument> Parse(ID2D1DeviceContext5* dc, const std::string& markup) {
    ComPtr<IStream> stream;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, markup.size());
    if (!mem) return nullptr;
    if (void* p = GlobalLock(mem)) {
        std::memcpy(p, markup.data(), markup.size());
        GlobalUnlock(mem);
    }
    if (FAILED(CreateStreamOnHGlobal(mem, TRUE, &stream))) {
        GlobalFree(mem);
        return nullptr;
    }
    ULARGE_INTEGER size{};
    size.QuadPart = markup.size();
    stream->SetSize(size);
    ComPtr<ID2D1SvgDocument> doc;
    if (FAILED(dc->CreateSvgDocument(stream.Get(), D2D1::SizeF(24.0f, 24.0f), &doc))) return nullptr;
    return doc;
}

struct SvgCache {
    // 持有 dc 引用：设备重建后新 dc 不会因地址复用而拿到旧设备的文档。
    ComPtr<ID2D1DeviceContext2> dc;
    ComPtr<ID2D1DeviceContext5> dc5;
    bool unsupported = false;
    std::unordered_map<uint64_t, ComPtr<ID2D1SvgDocument>> docs;
};

bool Draw(Painter& painter, GlassIcon icon, const Rect& rect, float opacity, const Color* tint) {
    const Entry* e = Find(icon);
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    const float art = std::min(rect.w, rect.h);
    if (!e || !dc || art <= 1.0f || opacity <= 0.0f) return false;

    static rt::detail::UiCache<SvgCache> storage;
    SvgCache& cache = storage.Get();
    if (cache.dc.Get() != dc) {
        cache.docs.clear();
        cache.dc5.Reset();
        cache.dc = dc;
        cache.unsupported = FAILED(dc->QueryInterface(IID_PPV_ARGS(&cache.dc5)));
    }
    if (cache.unsupported || !cache.dc5) return false;

    const bool tinted = tint && HasAccent(e->svg);
    uint64_t key = static_cast<uint64_t>(icon) << 32;
    if (tinted) key |= (1ull << 24) | (uint64_t{Channel(tint->r)} << 16) | (uint64_t{Channel(tint->g)} << 8) |
                       uint64_t{Channel(tint->b)};
    auto it = cache.docs.find(key);
    if (it == cache.docs.end()) {
        if (cache.docs.size() >= 256) cache.docs.clear();   // 强调色反复变化时不无限增长
        ComPtr<ID2D1SvgDocument> doc = Parse(cache.dc5.Get(), tinted ? TintSvg(e->svg, *tint) : std::string(e->svg));
        it = cache.docs.emplace(key, std::move(doc)).first;
    }
    ID2D1SvgDocument* doc = it->second.Get();
    if (!doc) return false;

    ComPtr<ID2D1SvgElement> root;
    doc->GetRoot(&root);
    if (root) root->SetAttributeValue(L"opacity", std::clamp(opacity, 0.0f, 1.0f));

    // 居中；左上角对齐到设备像素，16 / 20 px 下边缘不糊。
    const float s = std::max(painter.Scale(), 0.01f);
    const float left = std::round((rect.x + (rect.w - art) * 0.5f) * s) / s;
    const float top = std::round((rect.y + (rect.h - art) * 0.5f) * s) / s;
    D2D1_MATRIX_3X2_F previous{};
    dc->GetTransform(&previous);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(art / 24.0f, art / 24.0f) * D2D1::Matrix3x2F::Translation(left, top) *
                     previous);
    cache.dc5->DrawSvgDocument(doc);
    dc->SetTransform(previous);
    return true;
}

} // namespace

bool DrawGlassIcon(Painter& painter, GlassIcon icon, const Rect& rect, float opacity) {
    return Draw(painter, icon, rect, opacity, nullptr);
}

bool DrawGlassIcon(Painter& painter, GlassIcon icon, const Rect& rect, Color tint, float opacity) {
    return Draw(painter, icon, rect, opacity, tint.a > 0.0f ? &tint : nullptr);
}

std::string_view GlassIconName(GlassIcon icon) noexcept {
    const Entry* e = Find(icon);
    return e ? std::string_view(e->name) : std::string_view();
}

std::string_view GlassIconSvg(GlassIcon icon) noexcept {
    const Entry* e = Find(icon);
    return e ? std::string_view(e->svg) : std::string_view();
}

GlassIcon GlassIconFromName(std::string_view name) noexcept {
    for (size_t i = 1; i < std::size(kIcons); ++i)
        if (name == kIcons[i].name) return static_cast<GlassIcon>(i);
    return GlassIcon::None;
}

GlassIcon GlassIconForGlyph(wchar_t glyph) noexcept {
    if (!glyph) return GlassIcon::None;
    for (size_t i = 1; i < std::size(kIcons); ++i)
        for (const uint16_t g : kIcons[i].glyphs) {
            if (!g) break;
            if (g == static_cast<uint16_t>(glyph)) return static_cast<GlassIcon>(i);
        }
    return GlassIcon::None;
}

} // namespace lg
