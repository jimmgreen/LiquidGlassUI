// text.cpp —— lg::rt 文字：字体集合、按角色的格式缓存、单行 / 多行绘制与测量、TextLayout 段落。
#include "lg/runtime/Text.h"
#include "hosted.h"
#include "lg/runtime/Painter.h"

#include <d2d1_3.h>
#include <dwrite_3.h>
#include "embedded_fonts.h"
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace lg::rt {
namespace {

constexpr float kHuge = 1.0e6f;
constexpr const wchar_t* kUiFallbacks[] = {L"Segoe UI Variable Text", L"Segoe UI"};
constexpr const wchar_t* kMonoFallbacks[] = {L"Cascadia Mono", L"Consolas"};
constexpr const wchar_t* kIconFallbacks[] = {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"};

D2D1_COLOR_F ToD2D(Color c) noexcept { return D2D1::ColorF(c.r, c.g, c.b, c.a); }

// ---- 字体状态（进程单例，UI 线程） ----
struct FontState {
    ComPtr<IDWriteFactory5> factory;
    struct MemoryFont {
        std::vector<std::byte> bytes;
        ComPtr<IDWriteFontFile> file;
        std::wstring family;
    };
    std::vector<MemoryFont> memory;
    ComPtr<IDWriteInMemoryFontFileLoader> loader;
    ~FontState() {
        collection.Reset();
        memory.clear();
        if (loader) factory->UnregisterFontFileLoader(loader.Get());
    }
    std::vector<std::wstring> files;
    std::wstring default_family;
    uint32_t generation = 1;         // 文件 / 默认族变化 +1：格式与布局缓存据此失效
    uint32_t built_generation = 0;
    ComPtr<IDWriteFontCollection1> collection;   // 系统字体 + 注册文件
    std::wstring ui, mono, icon;                 // 解析后的族
    std::wstring_view scope;                     // FontFamilyScope 当前族（空 = 默认）
};

FontState& State() {
    static detail::UiCache<FontState> storage;
    auto& s = storage.Get();
    if (!s.factory) {
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                            reinterpret_cast<IUnknown**>(s.factory.GetAddressOf()));
    }
    return s;
}

bool Has(IDWriteFontCollection* c, std::wstring_view family) {
    if (!c || family.empty()) return false;
    const std::wstring f(family);
    UINT32 index = 0;
    BOOL exists = FALSE;
    return SUCCEEDED(c->FindFamilyName(f.c_str(), &index, &exists)) && exists;
}

template <size_t N>
std::wstring Pick(IDWriteFontCollection* c, std::wstring_view preferred, const wchar_t* const (&fallbacks)[N]) {
    if (Has(c, preferred)) return std::wstring(preferred);
    for (const wchar_t* f : fallbacks) {
        if (Has(c, f)) return f;
    }
    return fallbacks[N - 1];
}

// 集合按需重建：系统字体集 + 注册文件，一个集合里按族名查找。
IDWriteFontCollection1* Collection() {
    FontState& s = State();
    if (s.built_generation == s.generation && s.collection) return s.collection.Get();
    s.built_generation = s.generation;
    s.collection.Reset();
    if (!s.factory) return nullptr;
    ComPtr<IDWriteFontSetBuilder1> builder;
    ComPtr<IDWriteFontSet> system, set;
    // With no private fonts, wrap the system set directly instead of copying every face.
    const bool have_system = SUCCEEDED(s.factory->GetSystemFontSet(&system));
    if (have_system && s.files.empty()) s.factory->CreateFontCollectionFromFontSet(system.Get(), &s.collection);
    if (!s.collection && have_system && SUCCEEDED(s.factory->CreateFontSetBuilder(&builder))) {
        builder->AddFontSet(system.Get());
        AppendEmbeddedFonts(*builder.Get());
        for (const std::wstring& path : s.files) {
            ComPtr<IDWriteFontFile> file;
            if (SUCCEEDED(s.factory->CreateFontFileReference(path.c_str(), nullptr, &file))) builder->AddFontFile(file.Get());
        }
        if (SUCCEEDED(builder->CreateFontSet(&set))) s.factory->CreateFontCollectionFromFontSet(set.Get(), &s.collection);
    }
    if (!s.collection) {
        ComPtr<IDWriteFontCollection1> sys;
        if (SUCCEEDED(s.factory->GetSystemFontCollection(FALSE, &sys, FALSE))) s.collection = sys;
    }
    s.ui = Pick(s.collection.Get(), s.default_family, kUiFallbacks);
    s.mono = Pick(s.collection.Get(), L"", kMonoFallbacks);
    s.icon = Pick(s.collection.Get(), L"", kIconFallbacks);
    return s.collection.Get();
}

std::wstring FamilyNameOf(IDWriteFontFile* file) {
    FontState& s = State();
    if (!s.factory) return {};
    ComPtr<IDWriteFontSetBuilder1> builder;
    ComPtr<IDWriteFontSet> set;
    ComPtr<IDWriteFontCollection1> c1;
    if (FAILED(s.factory->CreateFontSetBuilder(&builder)) ||
        FAILED(builder->AddFontFile(file)) || FAILED(builder->CreateFontSet(&set)) ||
        FAILED(s.factory->CreateFontCollectionFromFontSet(set.Get(), &c1)) || c1->GetFontFamilyCount() == 0)
        return {};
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

// ---- 格式缓存：(族, 字号, 字重, 斜体, 对齐) → IDWriteTextFormat ----
struct FormatKey {
    std::wstring family;
    float size;
    uint16_t weight;
    bool italic;
    bool operator==(const FormatKey&) const = default;
};
struct FormatKeyHash {
    size_t operator()(const FormatKey& k) const noexcept {
        size_t h = std::hash<std::wstring>{}(k.family);
        h ^= std::hash<float>{}(k.size) + 0x9e3779b9 + (h << 6) + (h >> 2);
        h ^= (static_cast<size_t>(k.weight) << 1) | (k.italic ? 1u : 0u);
        return h;
    }
};
struct FormatCache {
    uint32_t generation = 0;
    std::unordered_map<FormatKey, ComPtr<IDWriteTextFormat>, FormatKeyHash> formats;
    std::unordered_map<IDWriteTextFormat*, ComPtr<IDWriteInlineObject>> ellipsis;
};
FormatCache& Formats() {
    static detail::UiCache<FormatCache> storage;
    return storage.Get();
}

IDWriteTextFormat* Format(const std::wstring& family, float size, uint16_t weight, bool italic) {
    FontState& s = State();
    IDWriteFontCollection1* coll = Collection();
    FormatCache& c = Formats();
    if (c.generation != s.generation) {
        c.formats.clear();
        c.ellipsis.clear();
        c.generation = s.generation;
    }
    FormatKey key{family, size, weight, italic};
    auto it = c.formats.find(key);
    if (it != c.formats.end()) return it->second.Get();
    if (c.formats.size() > 128) {
        c.formats.clear();
        c.ellipsis.clear();
    }
    ComPtr<IDWriteTextFormat> fmt;
    if (!s.factory || FAILED(s.factory->CreateTextFormat(family.c_str(), coll, static_cast<DWRITE_FONT_WEIGHT>(weight),
                                                          italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                                          DWRITE_FONT_STRETCH_NORMAL, std::max(1.0f, size), L"", &fmt)))
        return nullptr;
    return (c.formats[key] = fmt).Get();
}

IDWriteInlineObject* Ellipsis(IDWriteTextFormat* fmt) {
    FormatCache& c = Formats();
    auto it = c.ellipsis.find(fmt);
    if (it != c.ellipsis.end()) return it->second.Get();
    ComPtr<IDWriteInlineObject> sign;
    if (FAILED(State().factory->CreateEllipsisTrimmingSign(fmt, &sign))) return nullptr;
    return (c.ellipsis[fmt] = sign).Get();
}

std::wstring ResolveFamily(const std::wstring& family) {
    Collection();
    FontState& s = State();
    if (!family.empty()) return family;
    if (!s.scope.empty()) return std::wstring(s.scope);
    return s.ui;
}

DWRITE_TEXT_ALIGNMENT ToDW(Align a) noexcept {
    switch (a) {
    case Align::Center: return DWRITE_TEXT_ALIGNMENT_CENTER;
    case Align::Trailing: return DWRITE_TEXT_ALIGNMENT_TRAILING;
    default: return DWRITE_TEXT_ALIGNMENT_LEADING;
    }
}

// 角色附加样式：tracked → 字距；Numeric → 等宽数字（tnum）。
void ApplyRole(IDWriteTextLayout* layout, TextRole role, UINT32 length) {
    const TextRoleSpec spec = TextRoleStyle(role);
    const DWRITE_TEXT_RANGE all{0, length};
    if (spec.tracked) {
        ComPtr<IDWriteTextLayout1> l1;
        if (SUCCEEDED(layout->QueryInterface(IID_PPV_ARGS(&l1)))) l1->SetCharacterSpacing(0.0f, spec.size * 0.02f, 0.0f, all);
    }
    if (role == TextRole::Numeric) {
        ComPtr<IDWriteTypography> typo;
        if (SUCCEEDED(State().factory->CreateTypography(&typo))) {
            typo->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
            layout->SetTypography(typo.Get(), all);
        }
    }
}

// 单行 / 换行的角色布局。width ≤ 0 = 不限宽。
ComPtr<IDWriteTextLayout> RoleLayout(std::wstring_view text, TextRole role, float width, bool wrap, Align align, bool ellipsis) {
    const TextTypography t = RoleTypography(role);
    IDWriteTextFormat* fmt = Format(ResolveFamily(t.family), t.size, t.weight, t.italic);
    if (!fmt) return nullptr;
    ComPtr<IDWriteTextLayout> layout;
    const float w = width > 0.0f ? width : kHuge;
    if (FAILED(State().factory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), fmt, w, kHuge, &layout)))
        return nullptr;
    layout->SetWordWrapping(wrap && width > 0.0f ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    layout->SetTextAlignment(width > 0.0f ? ToDW(align) : DWRITE_TEXT_ALIGNMENT_LEADING);
    ApplyRole(layout.Get(), role, static_cast<UINT32>(text.size()));
    if (ellipsis && width > 0.0f) {
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        layout->SetTrimming(&trim, Ellipsis(fmt));
    }
    return layout;
}

// ---- 画刷：按设备上下文缓存一支（持有 dc 引用，设备重建不会误用旧画刷） ----
struct TextBrush {
    ComPtr<ID2D1DeviceContext2> dc;
    ComPtr<ID2D1SolidColorBrush> brush;
};
ID2D1SolidColorBrush* Brush(ID2D1DeviceContext2* dc, Color c) {
    static detail::UiCache<TextBrush> storage;
    auto& cache = storage.Get();
    if (cache.dc.Get() != dc || !cache.brush) {
        cache.dc = dc;
        cache.brush.Reset();
        dc->CreateSolidColorBrush(ToD2D(c), &cache.brush);
    } else {
        cache.brush->SetColor(ToD2D(c));
    }
    return cache.brush.Get();
}

float Snap(float v, float scale) noexcept { return std::round(v * scale) / scale; }

}  // namespace

// ---- 字体 API ----

std::wstring AddFont(std::wstring_view path) {
    const std::wstring p(path);
    FontState& s = State();
    ComPtr<IDWriteFontFile> file;
    if (!s.factory || FAILED(s.factory->CreateFontFileReference(p.c_str(), nullptr, &file))) return {};
    std::wstring family = FamilyNameOf(file.Get());
    if (family.empty()) return {};
    if (std::find(s.files.begin(), s.files.end(), p) == s.files.end()) {
        s.files.push_back(p);
        ++s.generation;
    }
    return family;
}

void AppendEmbeddedFonts(IDWriteFontSetBuilder1& builder) {
    for (const auto& m : State().memory) builder.AddFontFile(m.file.Get());
}

std::wstring AddFont(std::span<const std::byte> bytes) {
    auto& s = State();
    if (!s.factory || bytes.empty() || bytes.size() > UINT32_MAX) return {};
    for (const auto& entry : s.memory)
        if (std::equal(bytes.begin(), bytes.end(), entry.bytes.begin(), entry.bytes.end())) return entry.family;
    if (!s.loader) {
        ComPtr<IDWriteInMemoryFontFileLoader> loader;
        if (FAILED(s.factory->CreateInMemoryFontFileLoader(&loader)) ||
            FAILED(s.factory->RegisterFontFileLoader(loader.Get()))) return {};
        s.loader = std::move(loader);
    }
    // DWrite 自持资源副本。保留原字节用于精确去重，避免相同字体在重复开窗时持续注册。
    ComPtr<IDWriteFontFile> file;
    if (FAILED(s.loader->CreateInMemoryFontFileReference(s.factory.Get(), bytes.data(),
            static_cast<UINT32>(bytes.size()), nullptr, &file))) return {};
    auto family = FamilyNameOf(file.Get());
    if (family.empty()) return {};
    s.memory.push_back({{bytes.begin(), bytes.end()}, std::move(file), family});
    ++s.generation;
    return family;
}

void SetDefaultFamily(std::wstring_view family) {
    FontState& s = State();
    if (s.default_family == family) return;
    s.default_family.assign(family);
    ++s.generation;
}

std::wstring_view DefaultFamily() noexcept {
    Collection();
    return State().ui;
}

bool HasFontFamily(std::wstring_view family) { return Has(Collection(), family); }

FontFamilyScope::FontFamilyScope(std::wstring_view family) noexcept {
    if (family.empty()) return;
    FontState& s = State();
    previous_ = s.scope;
    s.scope = family;
    active_ = true;
}

FontFamilyScope::~FontFamilyScope() {
    if (active_) State().scope = previous_;
}

TextTypography RoleTypography(TextRole role) {
    Collection();
    const FontState& s = State();
    const TextRoleSpec spec = TextRoleStyle(role);
    TextTypography t;
    t.size = spec.size;
    t.weight = spec.strong ? 600 : 400;
    if (role == TextRole::Mono) t.family = s.mono;
    else if (role == TextRole::Icon) t.family = s.icon;
    else t.family = s.scope.empty() ? s.ui : std::wstring(s.scope);
    return t;
}

// ---- Painter 文字 ----

void Painter::DrawText(std::wstring_view text, const Rect& r, TextRole role, Color color, Align align, float max_width) {
    if (!dc_ || text.empty() || color.a <= 0.0f || r.w <= 0.0f) return;
    const float width = max_width > 0.0f ? std::min(max_width, r.w) : r.w;
    ComPtr<IDWriteTextLayout> layout = RoleLayout(text, role, width, false, align, true);
    if (!layout) return;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    float x = r.x;
    if (max_width > 0.0f && max_width < r.w) {   // 封顶宽度在 r 内按对齐摆放
        if (align == Align::Center) x += (r.w - width) * 0.5f;
        else if (align == Align::Trailing) x += r.w - width;
    }
    const float y = Snap(r.y + (r.h - m.height) * 0.5f, scale_);
    dc_->DrawTextLayout(D2D1::Point2F(Snap(x, scale_), y), layout.Get(), Brush(dc_, color),
                        D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT | D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Painter::PrepareText(std::wstring_view, const Rect&, TextRole, Color, Align, float) {}

Size MeasureUiText(std::wstring_view text, TextRole role, float max_width) {
    ComPtr<IDWriteTextLayout> layout = RoleLayout(text.empty() ? std::wstring_view(L" ") : text, role, 0.0f, false,
                                                  Align::Leading, false);
    if (!layout) return {};
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    float w = text.empty() ? 0.0f : m.widthIncludingTrailingWhitespace;
    if (max_width > 0.0f) w = std::min(w, max_width);
    return {w, m.height};
}

float AdvanceUiText(std::wstring_view text, TextRole role) {
    if (text.empty()) return 0.0f;
    ComPtr<IDWriteTextLayout> layout = RoleLayout(text, role, 0.0f, false, Align::Leading, false);
    if (!layout) return 0.0f;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

float MeasureWrappedHeight(std::wstring_view text, TextRole role, float width) {
    if (text.empty() || width <= 0.0f) return 0.0f;
    ComPtr<IDWriteTextLayout> layout = RoleLayout(text, role, width, true, Align::Leading, false);
    if (!layout) return 0.0f;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.height;
}

Size Painter::MeasureText(std::wstring_view text, TextRole role, float max_width) { return MeasureUiText(text, role, max_width); }
float Painter::AdvanceText(std::wstring_view text, TextRole role) { return AdvanceUiText(text, role); }

float Painter::DrawTextWrapped(std::wstring_view text, const Rect& r, TextRole role, Color color, Align align) {
    if (text.empty() || r.w <= 0.0f) return 0.0f;
    ComPtr<IDWriteTextLayout> layout = RoleLayout(text, role, r.w, true, align, false);
    if (!layout) return 0.0f;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    if (dc_ && color.a > 0.0f) {
        dc_->DrawTextLayout(D2D1::Point2F(Snap(r.x, scale_), Snap(r.y, scale_)), layout.Get(), Brush(dc_, color),
                            D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
    return m.height;
}

float Painter::MeasureTextWrapped(std::wstring_view text, TextRole role, float wrap_width) {
    return MeasureWrappedHeight(text, role, wrap_width);
}

// ---- TextLayout ----

struct TextLayout::Impl {
    std::wstring text;
    TextTypography typography;
    std::vector<TextSpanStyle> spans;
    float width = -1.0f;
    bool wrap = true;
    uint32_t generation = 0;
    uint64_t revision = 0;
    ComPtr<IDWriteTextLayout> layout;
    std::vector<TextLine> lines;
    Size content{};
    Rect ink{};
    bool valid = false;

    void Build() {
        layout.Reset();
        lines.clear();
        content = {};
        ink = {};
        FontState& s = State();
        IDWriteTextFormat* fmt = Format(ResolveFamily(typography.family), typography.size, typography.weight, typography.italic);
        if (!fmt || !s.factory) return;
        const bool bounded = width > 0.0f && Bounded(width);
        const float w = bounded ? width : kHuge;
        if (FAILED(s.factory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), fmt, w, kHuge, &layout))) return;
        layout->SetWordWrapping(wrap && bounded ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        layout->SetTextAlignment(ToDW(typography.alignment));
        const DWRITE_TEXT_RANGE all{0, static_cast<UINT32>(text.size())};
        if (typography.underline) layout->SetUnderline(TRUE, all);
        for (const TextSpanStyle& sp : spans) {
            if (sp.start >= text.size() || sp.length == 0) continue;
            const DWRITE_TEXT_RANGE r{static_cast<UINT32>(sp.start),
                                      static_cast<UINT32>(std::min(sp.length, text.size() - sp.start))};
            if (sp.weight) layout->SetFontWeight(static_cast<DWRITE_FONT_WEIGHT>(sp.weight), r);
            if (sp.size > 0.0f) layout->SetFontSize(sp.size, r);
            if (!sp.family.empty()) layout->SetFontFamilyName(sp.family.c_str(), r);
            if (sp.italic) layout->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, r);
            if (sp.underline) layout->SetUnderline(TRUE, r);
            if (sp.strikethrough) layout->SetStrikethrough(TRUE, r);
        }
        if (typography.line_height > 0.0f) {
            layout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, typography.line_height, typography.line_height * 0.8f);
        }
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        content = {m.widthIncludingTrailingWhitespace, m.height};
        // 不限宽时把盒宽收到内容宽：对齐、墨迹外扩都相对真实宽度（不换行，收窄不影响断行）。
        if (!bounded) layout->SetMaxWidth(std::max(1.0f, std::ceil(m.widthIncludingTrailingWhitespace)));
        layout->SetMaxHeight(std::max(1.0f, m.height));
        DWRITE_OVERHANG_METRICS o{};
        layout->GetOverhangMetrics(&o);
        const float bw = layout->GetMaxWidth(), bh = layout->GetMaxHeight();
        ink = {-o.left, -o.top, bw + o.left + o.right, bh + o.top + o.bottom};
        UINT32 count = 0;
        layout->GetLineMetrics(nullptr, 0, &count);
        std::vector<DWRITE_LINE_METRICS> lm(count);
        if (count && SUCCEEDED(layout->GetLineMetrics(lm.data(), count, &count))) {
            size_t start = 0;
            float top = 0.0f;
            for (const DWRITE_LINE_METRICS& l : lm) {
                lines.push_back({start, l.length - l.newlineLength, l.newlineLength, top, l.height, l.baseline});
                start += l.length;
                top += l.height;
            }
        }
    }
};

TextLayout::TextLayout() : impl_(std::make_unique<Impl>()) {}
TextLayout::~TextLayout() = default;
TextLayout::TextLayout(TextLayout&&) noexcept = default;
TextLayout& TextLayout::operator=(TextLayout&&) noexcept = default;

void TextLayout::Layout(std::wstring_view text, const TextTypography& typography, float width, bool wrap) {
    Layout(text, typography, {}, width, wrap);
}

void TextLayout::Layout(std::wstring_view text, const TextTypography& typography, std::span<const TextSpanStyle> spans, float width,
                        bool wrap) {
    Impl& d = *impl_;
    const uint32_t gen = State().generation;
    // 族为空时实际族随 FontFamilyScope 变化，解析后的族也要参与比较。
    TextTypography t = typography;
    t.family = ResolveFamily(typography.family);
    const bool same = d.valid && d.generation == gen && d.wrap == wrap && d.width == width && d.typography == t &&
                      d.text == text && std::equal(d.spans.begin(), d.spans.end(), spans.begin(), spans.end());
    if (same) return;
    d.text.assign(text);
    d.typography = t;
    d.spans.assign(spans.begin(), spans.end());
    d.width = width;
    d.wrap = wrap;
    d.generation = gen;
    d.valid = true;
    ++d.revision;
    d.Build();
}

Size TextLayout::ContentSize() const noexcept { return impl_->content; }
Rect TextLayout::InkBounds() const noexcept { return impl_->ink; }
std::span<const TextLine> TextLayout::Lines() const noexcept { return impl_->lines; }
const std::wstring& TextLayout::Text() const noexcept { return impl_->text; }
uint64_t TextLayout::Revision() const noexcept { return impl_->revision; }

TextHit TextLayout::HitTest(Point point) const {
    TextHit hit;
    if (!impl_->layout) return hit;
    BOOL trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    if (FAILED(impl_->layout->HitTestPoint(point.x, point.y, &trailing, &inside, &m))) return hit;
    hit.cluster = m.textPosition;
    hit.trailing = trailing != FALSE;
    hit.inside = inside != FALSE;
    hit.index = std::min<size_t>(m.textPosition + (trailing ? m.length : 0), impl_->text.size());
    hit.rect = {m.left, m.top, m.width, m.height};
    return hit;
}

Rect TextLayout::Caret(size_t index, bool trailing) const {
    if (!impl_->layout) return {0.0f, 0.0f, 1.0f, impl_->typography.size * 1.33f};
    const size_t n = impl_->text.size();
    // 末尾位置：取最后一个字符的尾边。
    UINT32 pos = static_cast<UINT32>(std::min(index, n));
    BOOL tr = trailing ? TRUE : FALSE;
    if (pos == n && n > 0 && impl_->text[n - 1] != L'\n') {
        pos = static_cast<UINT32>(n - 1);
        tr = TRUE;
    }
    float x = 0.0f, y = 0.0f;
    DWRITE_HIT_TEST_METRICS m{};
    if (FAILED(impl_->layout->HitTestTextPosition(pos, tr, &x, &y, &m))) return {};
    return {x, m.top, 1.0f, m.height};
}

void TextLayout::Selection(size_t start, size_t length, std::vector<Rect>& boxes) const {
    boxes.clear();
    if (!impl_->layout || length == 0) return;
    UINT32 count = 0;
    impl_->layout->HitTestTextRange(static_cast<UINT32>(start), static_cast<UINT32>(length), 0, 0, nullptr, 0, &count);
    if (count == 0) return;
    std::vector<DWRITE_HIT_TEST_METRICS> ms(count);
    if (FAILED(impl_->layout->HitTestTextRange(static_cast<UINT32>(start), static_cast<UINT32>(length), 0, 0, ms.data(), count,
                                               &count)))
        return;
    for (UINT32 i = 0; i < count; ++i) boxes.push_back({ms[i].left, ms[i].top, ms[i].width, ms[i].height});
}

void TextLayout::Prepare(Painter&, Point, Color, Color) {}
void TextLayout::Prepare(Painter&, Point, Color, Color, std::span<const TextColorSpan>) {}

void TextLayout::Draw(Painter& painter, Point origin, Color foreground, Color backdrop) {
    Draw(painter, origin, foreground, backdrop, {});
}

void TextLayout::Draw(Painter& painter, Point origin, Color foreground, Color, std::span<const TextColorSpan> colors) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    IDWriteTextLayout* layout = impl_->layout.Get();
    if (!dc || !layout) return;
    const float s = painter.Scale();
    const D2D1_POINT_2F at = D2D1::Point2F(Snap(origin.x, s), Snap(origin.y, s));
    if (colors.empty()) {
        dc->DrawTextLayout(at, layout, Brush(dc, foreground), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        return;
    }
    // 绘制效果只影响着色、不触发重排；画完把区间复位，布局保持干净。
    std::vector<ComPtr<ID2D1SolidColorBrush>> brushes;
    brushes.reserve(colors.size());
    for (const TextColorSpan& c : colors) {
        if (c.start >= impl_->text.size() || c.length == 0) continue;
        ComPtr<ID2D1SolidColorBrush> b;
        if (FAILED(dc->CreateSolidColorBrush(ToD2D(c.color), &b))) continue;
        layout->SetDrawingEffect(b.Get(), {static_cast<UINT32>(c.start), static_cast<UINT32>(c.length)});
        brushes.push_back(b);
    }
    dc->DrawTextLayout(at, layout, Brush(dc, foreground), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    layout->SetDrawingEffect(nullptr, {0, static_cast<UINT32>(impl_->text.size())});
}

// ---- 单行插入符 / 命中（TextBox 单行模式）----

namespace {
TextLayout& SingleLine(std::wstring_view text, TextRole role) {
    // 同一文本连续查询（移动光标、拖选）复用排版：按文本 + 角色 + 字体族缓存最近一次。
    static detail::UiCache<TextLayout> storage;
    auto& layout = storage.Get();
    static std::wstring last_text;
    static TextTypography last_typo;
    TextTypography typo = RoleTypography(role);
    if (layout.Text().empty() || last_text != text || !(last_typo == typo)) {
        layout.Layout(text, typo, 1.0e6f, false);
        last_text.assign(text);
        last_typo = typo;
    }
    return layout;
}
}  // namespace

bool CaretXUiText(std::wstring_view text, size_t index, TextRole role, float* x) {
    if (!x) return false;
    if (text.empty() || index == 0) {
        *x = 0.0f;
        return true;
    }
    TextLayout& layout = SingleLine(text, role);
    *x = layout.Caret((std::min)(index, text.size())).x;
    return true;
}

bool HitTestUiText(std::wstring_view text, float x, TextRole role, size_t* index) {
    if (!index) return false;
    if (text.empty()) {
        *index = 0;
        return true;
    }
    TextLayout& layout = SingleLine(text, role);
    const float mid = layout.ContentSize().h * 0.5f;
    *index = (std::min)(layout.HitTest({x, mid}).index, text.size());
    return true;
}

}  // namespace lg::rt
