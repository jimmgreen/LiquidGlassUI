// lg/Draw.h —— 图标与字体：网站的 Hugeicons / Kit 图标与 Geist 字体。
#pragma once
#include "Icons.h"
#include "Core.h"
#include <algorithm>
#include <string>
#include <string_view>

namespace lg {

// 注册字体文件或内存资源，供普通文字和玻璃覆盖层共用。函数返回后可释放原始数据。
// 返回族名，失败返回空。须在 UI 线程调用，最好在创建窗口前。
std::wstring AddFont(std::wstring_view path);
std::wstring AddFont(std::span<const std::byte> bytes);

// 覆盖层文字（Tabs/徽章/按钮组标签等透镜下的文字）的字体族。默认 "Geist"；
// 该族未注册且系统未安装时回退 "Segoe UI Variable Text"。
void SetOverlayFontFamily(std::wstring_view family);
std::wstring_view OverlayFontFamily() noexcept;

// 画图标：rect 为 DIP，图标按短边缩放并居中（24 视口）。stroke 为视口单位，≤0 用默认
// （Hugeicons 1.5，Kit 2）；fill = 同时填充（网站 fill-current 的图标）。
// 网站焦点环（focus-visible）：2px #3291FF。offset = 与控件边缘的间隙（ring-offset / outline-offset）；
// offset_fill = true 时间隙画成白色带（Tailwind ring-offset-color 默认白，按钮用），否则透明（outline）。
inline void DrawFocusRing(lg::Painter& painter, const lg::Rect& r, float radius, float offset = 0.0f,
                          bool offset_fill = false) {
    if (offset_fill && offset > 0.0f) {
        const float h = offset * 0.5f;
        painter.StrokeRoundedRect(r.Inset(-h, -h), radius + h, lg::Color{1.0f, 1.0f, 1.0f, 1.0f}, offset);
    }
    const float o = offset + 1.0f;   // 2px 线的中线
    painter.StrokeRoundedRect(r.Inset(-o, -o), radius + o, lg::Color::Hex(0x3291FF), 2.0f);
}

// CSS box-shadow（0 dy blur color，spread 0）：圆角矩形下移 dy，高斯 σ = blur / 2（与浏览器相同）。
// 离屏模糊一次后按尺寸 / 圆角 / σ / 颜色缓存（src/engine/shadow.cpp）；设备不可用时退回近似画法。
void DrawBoxShadow(lg::Painter& painter, const lg::Rect& r, float radius, float dy, float blur,
                   lg::Color color);

void DrawIcon(lg::Painter& painter, Icon icon, const lg::Rect& rect, lg::Color color, float stroke = 0.0f,
              bool fill = false);

// 任意闭合多边形（DIP，抗锯齿）：滑动确认的“膜”轨道、拖出的填充与它的细颈。
void FillPolygon(lg::Painter& painter, const lg::Point* pts, int n, lg::Color color);
// 线性渐变填满圆角矩形：stops 沿 vertical（上→下）或水平（左→右）等距分布（n ≥ 2，最多 16），
// 按 sRGB 插值（与 CSS linear-gradient 相同）。颜色选择器的色相条 / 饱和度明度平面 / 透明度条。
void FillGradient(lg::Painter& painter, const lg::Rect& r, float radius, const lg::Color* stops, int n,
                  bool vertical = false);
// 开放折线，圆头圆角（SVG stroke-linecap/linejoin round）：可变形的箭头 / 勾。
void StrokeRoundPolyline(lg::Painter& painter, const lg::Point* pts, int n, lg::Color color, float width);
// 水平渐隐遮罩：x0 透明 → 中点不透明 → x1 透明（CSS mask linear-gradient(90deg, transparent, #000, transparent)）。
// Push 与 Pop 必须成对，其间的绘制都被遮罩；只在 Draw 阶段用。返回 false 时没有压栈（不要 Pop）。
bool PushFadeMask(lg::Painter& painter, float x0, float x1, const lg::Rect& bounds);
void PopFadeMask(lg::Painter& painter);

// 一段单行文字，按网站字号/字重精确排版（TextRole 只有固定字号，网站用 12/13/15/18px 等）。
// 字体族默认取 OverlayFontFamily()（Geist）。Set 只在参数变化时重排；Prepare 与 Draw 须同一 origin。
class TextRun {
public:
    // 返回 true 表示重排了（尺寸可能变化，调用方据此 RelayoutParent）。
    bool Set(std::wstring_view text, float size, uint16_t weight, std::wstring_view family = {});
    const std::wstring& Text() const noexcept { return text_; }
    const lg::TextTypography& Typography() const noexcept { return typography_; }
    // 首行基线距行盒顶（DIP）；没排过版时为 0。
    float Baseline() const noexcept;
    bool Empty() const noexcept { return text_.empty(); }
    // 行盒宽高（DIP）。
    lg::Size Size() const noexcept;
    // 让行盒在 r 中居中的左上角。
    lg::Point CenterIn(const lg::Rect& r) const noexcept;
    // backdrop：文字底色（LumaText 按明暗选覆盖率曲线）；a = 0 用 painter.Backdrop()。
    void Prepare(lg::Painter& painter, lg::Point origin, lg::Color color, lg::Color backdrop = {0, 0, 0, 0});
    void Draw(lg::Painter& painter, lg::Point origin, lg::Color color, lg::Color backdrop = {0, 0, 0, 0});

private:
    std::wstring text_;
    lg::TextTypography typography_{};
    lg::TextLayout layout_;
    bool laid_ = false;
};

// CSS filter: blur(b)（σ = b）：内容按设备像素画进离屏位图（按内容缓存），再经 D2D 高斯模糊贴回，
// 颜色 / 透明度只在贴回时一次性施加，不会因多次叠画而出现重影或局部过浓。设备不可用或变换带旋转时
// 退回 13 点叠画近似。只用于短暂的进出场（叉、错误胶囊）；b < 0.25 时与普通绘制相同。
// prepare = true 时只做 Prepare。
void DrawRunBlurred(lg::Painter& painter, TextRun& run, lg::Point origin, lg::Color color, float blur,
                    bool prepare, lg::Color backdrop = {0, 0, 0, 0});
void DrawIconBlurred(lg::Painter& painter, Icon icon, const lg::Rect& rect, lg::Color color, float blur,
                     float stroke = 0.0f);

// 开关/复选框旁的标签（Switch.tsx / Checkbox.tsx）：13px medium 标题 + 12px 描述（neutral-500），
// 按 CSS 行盒排列（标题行高 label_line，描述行高 18 = 12 × 1.5）。Prepare 与 Draw 用同一 Paint 参数。
class LabelBlock {
public:
    // 返回 true 表示尺寸可能变化。
    bool Set(std::wstring_view label, std::wstring_view description, float label_line = 19.5f) {
        line_ = label_line;
        has_desc_ = !description.empty();
        bool changed = label_.Set(label, 13.0f, 500);
        if (has_desc_) changed = desc_.Set(description, 12.0f, 400) || changed;
        return changed;
    }
    bool Empty() const noexcept { return label_.Empty(); }
    lg::Size Size() const noexcept {
        if (label_.Empty()) return {0.0f, 0.0f};
        const float w = has_desc_ ? std::max(label_.Size().w, desc_.Size().w) : label_.Size().w;
        return {w, line_ + (has_desc_ ? 18.0f : 0.0f)};
    }
    // top：块的上沿；prepare = true 时只做准备。
    void Paint(lg::Painter& painter, float x, float top, lg::Color ink, lg::Color muted, lg::Color backdrop,
               bool prepare) {
        if (label_.Empty()) return;
        const lg::Point a{x, top + (line_ - label_.Size().h) * 0.5f};
        if (prepare) label_.Prepare(painter, a, ink, backdrop);
        else label_.Draw(painter, a, ink, backdrop);
        if (!has_desc_) return;
        const lg::Point b{x, top + line_ + (18.0f - desc_.Size().h) * 0.5f};
        if (prepare) desc_.Prepare(painter, b, muted, backdrop);
        else desc_.Draw(painter, b, muted, backdrop);
    }

private:
    TextRun label_, desc_;
    float line_ = 19.5f;
    bool has_desc_ = false;
};

} // namespace lg
