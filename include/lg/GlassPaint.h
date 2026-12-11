// lg/GlassPaint.h —— 立即模式玻璃绘制。控件在 Draw 中调用 PaintGlass；
// 背景（被折射的画面）由祖先 GlassHost 提供，透镜下方的控件内容（轨道、填充、文字、勾）
// 通过 overlays 合成进折射源——与网站一样，玻璃弯折的是“它下面真实的东西”。
// 没有宿主或设备不支持时退化为半透明描边外观（网站的 CSS 兜底）。
#pragma once
#include "Icons.h"
#include "Kit.h"
#include "Material.h"
#include "Control.h"
#include "Core.h"
#include <functional>
#include <string_view>
#include <vector>

struct ID2D1Bitmap;   // Bitmap 覆盖层：调用方在同一 D2D 设备上创建的位图

namespace lg {

class GlassHost;

// 玻璃形状：窗口客户区绝对 DIP 矩形 + 圆角（自动夹到半短边）。
struct GlassShape {
    lg::Rect rect;
    float radius = 0.0f;
};

// 透镜下方的内容：合成进折射源（玻璃外由控件自己正常绘制）。
enum class OverlayKind : uint8_t {
    Rect,    // 圆角色块（轨道、填充）
    Text,    // 居中文字（Tabs 标签、徽章文字）
    Check,   // 勾（Checkbox：按 progress 描出，b = rect 短边）
    Ring,    // 圆环描边（stroke 宽）
    Icon,    // 图标（icon；rect 短边缩放居中；stroke 为 24 视口单位，0 = 默认）
    Gradient,   // 线性渐变圆角色块（stops / stop_count 等距，vertical = 上→下，否则左→右）
    Polygon,    // 任意闭合多边形（points / point_count，绝对 DIP）：鼓起的膜轨道、带细颈的填充
    Bitmap,     // 位图（bitmap 画进 rect；src w、h > 0 时只取位图的这一块像素；progress = 不透明度）：
                //   放大镜、预览窗——让玻璃弯折任意画面（PDF 页面、图片），不只是色块
};

struct GlassOverlay {
    OverlayKind kind = OverlayKind::Rect;
    lg::Rect rect;
    float radius = 0.0f;
    lg::Color color;
    std::wstring_view text;          // Text：须在本帧内有效
    float font_size = 14.0f;         // Text：DIP
    uint16_t font_weight = 600;      // Text：DWRITE_FONT_WEIGHT
    float progress = 1.0f;           // Check：0..1 描出比例
    float stroke = 0.0f;             // Check/Ring：线宽 DIP（0 = 自动）；Icon：视口单位
    lg::Icon icon = lg::Icon::None;  // Icon
    bool fill = false;               // Icon：同时填充（fill-current）
    float angle = 0.0f;              // Rect：绕自身中心旋转（度，顺时针），用于斜向色带
    const lg::Color* stops = nullptr;   // Gradient：须在本帧内有效（2..16 个）
    int stop_count = 0;
    bool vertical = false;
    const lg::Point* points = nullptr;  // Polygon：须在本帧内有效（≥ 3 个）
    int point_count = 0;
    ID2D1Bitmap* bitmap = nullptr;      // Bitmap：须在本帧内有效（同一 D2D 设备）
    lg::Rect src{};                     // Bitmap：源像素矩形（w、h = 0 → 整张）
    lg::Rect clip{};              // w、h > 0 时只画在这个矩形里（任意种类）
    float mask_x0 = 0.0f, mask_x1 = 0.0f;  // x1 > x0 时左右渐隐：x0 透明 → 中点不透明 → x1 透明（CSS mask 光带）
};

// 透镜下方页面内容的提供者：area = 玻璃（含折射余量）所在的绝对 DIP 区域，往 out 里追加覆盖层。
// 宿主只采样自身背景，页面上的普通控件（色块、网格线）要被玻璃弯折，就由它们的主人这样交出来。
using UnderFn = std::function<void(const lg::Rect& area, std::vector<GlassOverlay>& out)>;

inline constexpr int kMaxGlassNeighbors = 4;
inline constexpr int kMaxGlassOverlays = 24;

// Kit 透镜的着色方式。
enum class KitMode : uint8_t {
    Auto,      // material.tinted ? Tinted : Refract
    Tinted,    // 实色：中部 color，向边缘变薄（tinted 按钮、开关轨道等）
    Refract,   // 清透：折射 + 色散 + tint 覆盖
    Radial,    // 卡片：边缘每点看向中心（Glisse 的 SVG 卡片），再磨砂、增饱和
};

// 网站 GLOW（按钮按下时光从按点进入）/ LIGHT（任何玻璃按住时的白光）/ 指针光向。
// 位置相对玻璃中心（DIP）。
struct GlassLight {
    lg::Point glow{};
    float glow_radius = 0.0f;
    float glow_amount = 0.0f;
    lg::Point light{};
    float light_radius = 0.0f;
    float light_white = 0.0f;
    float aim = -1.5707963f;    // 光来的方向（rad，y 向下；默认正上方）
    float aim_mix = 0.0f;       // 边缘光向指针倾斜的程度（网站只倾斜 0.4 × mix）
};

struct GlassPaint {
    GlassShape shape;
    Material material;
    float alpha = 1.0f;              // 整体不透明度
    // Kit：组件算好的透镜（设计单位，lens.unit = DIP/单位）。has_lens = false 时宿主按
    // kit::LayerLens(rest_height, press, material) 生成（按钮/徽章/按钮组的默认透镜）。
    bool has_lens = false;
    kit::Lens lens;
    float rest_height = 0.0f;        // 设计单位基准（静止高度 DIP）；0 = shape 高度
    float press = 0.0f;              // 按压弹簧值（Kit 透镜 / Pulse press_amount）
    KitMode mode = KitMode::Auto;
    float radial = 0.0f;             // Radial：弯折 = radial × 宿主尺寸（卡片 0.065）
    GlassLight light;
    bool dark = false;               // 页面是否暗色
    lg::Color surface{0.0f, 0.0f, 0.0f, 0.0f};   // 页面底色（a = 0 → 主题背景）
    // 融合：与最多 4 个邻居做 smooth-min（按钮组“一整块玻璃”、液滴）。
    const GlassShape* neighbors = nullptr;
    int neighbor_count = 0;
    float smooth_k = 0.0f;           // 融合半径（DIP）
    // 融合颈部（网站 GlassPopup 的 blob.neck，仅 Kit）：融合半径从 neck_x 向两侧按尖峰衰减，
    // 宽 neck_w。neck_w = 0 时半径处处相同。两块互为邻居的玻璃须给同样的值。
    float neck_x = 0.0f;             // 绝对 DIP
    float neck_w = 0.0f;             // DIP
    const GlassOverlay* overlays = nullptr;
    int overlay_count = 0;
};

// 绘制一块玻璃。owner 用于查找祖先 GlassHost。返回 true 表示走了真折射路径。
bool PaintGlass(lg::Painter& painter, const lg::Control& owner, const GlassPaint& glass);

// 查找 owner 的最近祖先宿主（可能为 nullptr）。
GlassHost* FindGlassHost(const lg::Control& owner) noexcept;

// 控件未单独设置材质时使用的材质：最近宿主的默认材质，否则 Clear。
Material HostMaterial(const lg::Control& owner) noexcept;

// owner 所在页面的配色：最近一个设置了 Scheme 的宿主；都没设置时按 LUMEN 主题推出
// （暗主题取 kDarkPage，但 background/stage/foreground 用主题自己的颜色）。
PageColors PageOf(const lg::Control& owner, const lg::Theme& theme) noexcept;

// 主题是否为暗色（背景亮度 < 0.5）。
inline bool IsDarkTheme(const lg::Theme& theme) noexcept {
    return theme.bg.r * 0.2126f + theme.bg.g * 0.7152f + theme.bg.b * 0.0722f < 0.5f;
}

// 以中心缩放矩形（按压/悬停膨胀）。
inline lg::Rect ScaleRect(const lg::Rect& r, float sx, float sy) noexcept {
    const float w = r.w * sx, h = r.h * sy;
    return {r.x + (r.w - w) * 0.5f, r.y + (r.h - h) * 0.5f, w, h};
}

// 以中心设定半宽/半高。
inline lg::Rect CenterRect(float cx, float cy, float hx, float hy) noexcept {
    return {cx - hx, cy - hy, hx * 2.0f, hy * 2.0f};
}

} // namespace lg
