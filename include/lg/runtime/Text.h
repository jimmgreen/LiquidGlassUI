// lg/runtime/Text.h —— 独立底层（第 3 阶段）：DirectWrite 文字。
// 字体：AddFont 注册文件（与系统字体合成一个集合）；默认族按顺序回退（SetDefaultFamily 可改）；
//       FontFamilyScope 在作用域内覆盖按 TextRole 取格式的族（Label 等的 family 覆盖）。
// TextLayout：一份排好的段落同时用于显示、换行、命中、光标与选区（编辑框直接用），
//       输入不变时 Layout 不重排；改色不重排（颜色区间是绘制期参数）。
// 单位：字号、宽度、度量、命中坐标全部 DIP；下标为 UTF-16 偏移。线程：只在 UI 线程用。
#pragma once
#include "Geometry.h"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lg::rt {

class Painter;

struct TextTypography {
    std::wstring family;   // 空 = 默认族（或 FontFamilyScope）
    float size = 14.0f;
    uint16_t weight = 400;
    bool italic = false;
    bool underline = false;
    Align alignment = Align::Leading;
    float line_height = 0.0f;   // 0 = 字体自然行高
    bool operator==(const TextTypography&) const = default;
};

// 区间排版样式（参与换行与度量）。0 / 空 / false = 继承段落。区间可重叠，后者覆盖前者。
struct TextSpanStyle {
    size_t start = 0;
    size_t length = 0;
    uint16_t weight = 0;
    float size = 0.0f;
    std::wstring family;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    bool operator==(const TextSpanStyle&) const = default;
};

// 区间文字颜色：按 start 升序、互不重叠；未覆盖的用 foreground。
struct TextColorSpan {
    size_t start = 0;
    size_t length = 0;
    Color color{};
};

struct TextHit {
    size_t index = 0;     // 插入位置
    size_t cluster = 0;   // 命中的簇起点（尾随光标亲和用）
    bool trailing = false;
    bool inside = false;
    Rect rect{};
};

struct TextLine {
    size_t start = 0;
    size_t length = 0;           // 不含换行符
    size_t newline_length = 0;   // 0 / 1（\n）/ 2（\r\n）
    float top = 0.0f;
    float height = 0.0f;
    float baseline = 0.0f;       // 相对 top
};

// 注册字体文件，返回族名（失败为空）。注册后所有新排版都能用该族。
std::wstring AddFont(std::wstring_view path);
std::wstring AddFont(std::span<const std::byte> bytes);
// 默认 UI 族（空 = 系统回退：Segoe UI Variable Text → Segoe UI）。
void SetDefaultFamily(std::wstring_view family);
std::wstring_view DefaultFamily() noexcept;
// 该族当前是否可用（已注册或系统已装）。
bool HasFontFamily(std::wstring_view family);

class FontFamilyScope {
public:
    explicit FontFamilyScope(std::wstring_view family) noexcept;
    ~FontFamilyScope();
    FontFamilyScope(const FontFamilyScope&) = delete;
    FontFamilyScope& operator=(const FontFamilyScope&) = delete;

private:
    std::wstring_view previous_;
    bool active_ = false;
};

// 与 Painter::MeasureText / AdvanceText / MeasureTextWrapped 同一套测量（不需要设备上下文）。
Size MeasureUiText(std::wstring_view text, TextRole role, float max_width = 0.0f);
float AdvanceUiText(std::wstring_view text, TextRole role);
float MeasureWrappedHeight(std::wstring_view text, TextRole role, float width);
// 单行插入符 x（DirectWrite 排版，含字距 / 连字 / 代理对；index 为 UTF-16 下标）。
bool CaretXUiText(std::wstring_view text, size_t index, TextRole role, float* x);
// 单行命中：x（DIP，相对文本起点）→ 最近的插入位置。
bool HitTestUiText(std::wstring_view text, float x, TextRole role, size_t* index);

// 按角色给出排版参数（族 = 当前作用域族；Mono / Icon 用各自的族）。
TextTypography RoleTypography(TextRole role);

class TextLayout {
public:
    TextLayout();
    ~TextLayout();
    TextLayout(TextLayout&&) noexcept;
    TextLayout& operator=(TextLayout&&) noexcept;
    TextLayout(const TextLayout&) = delete;
    TextLayout& operator=(const TextLayout&) = delete;

    // width ≤ 0 或不受限（kUnbounded）= 不按宽换行（显式换行仍生效）。
    void Layout(std::wstring_view text, const TextTypography& typography, float width, bool wrap = true);
    void Layout(std::wstring_view text, const TextTypography& typography, std::span<const TextSpanStyle> spans, float width,
                bool wrap = true);

    Size ContentSize() const noexcept;   // 宽含行尾空白；高 = 各行之和
    Rect InkBounds() const noexcept;     // 墨迹外接矩形（相对原点）
    std::span<const TextLine> Lines() const noexcept;
    TextHit HitTest(Point point) const;
    Rect Caret(size_t index, bool trailing = false) const;
    void Selection(size_t start, size_t length, std::vector<Rect>& boxes) const;
    const std::wstring& Text() const noexcept;
    uint64_t Revision() const noexcept;   // 每次真正重排 +1

    // Prepare 保留与旧接口对齐（DirectWrite 不需要预备字形，空操作）。
    void Prepare(Painter& painter, Point origin, Color foreground, Color backdrop);
    void Draw(Painter& painter, Point origin, Color foreground, Color backdrop);
    void Prepare(Painter& painter, Point origin, Color foreground, Color backdrop, std::span<const TextColorSpan> colors);
    void Draw(Painter& painter, Point origin, Color foreground, Color backdrop, std::span<const TextColorSpan> colors);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace lg::rt
