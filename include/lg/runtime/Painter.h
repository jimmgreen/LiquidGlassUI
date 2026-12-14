// lg/runtime/Painter.h —— 独立底层（第 3 阶段）：立即模式绘制，基于 ID2D1DeviceContext2。
// 坐标一律 DIP；BeginFrame 的 scale 把 DIP 变成物理像素（设备上下文自身 DPI 固定 96）。
// 覆盖 LiquidGlassUI 实际用到的全部绘制方法，签名与名字层现在指向的 Painter 一致：
//   填充 / 描边（矩形、圆角、渐变、径向）、线、折线、弧、chevron、外发光；
//   轴对齐裁剪、圆角裁剪（Prepare 阶段建几何，Push 只提交）、局部变换栈、透明度层；
//   位图（像素缓存 blit、BGRA 上传）、设备上下文直通（玻璃引擎的 D2D 效果用）。
// 文字：单行（省略号截断、垂直居中、像素对齐）、多行换行、测量；段落见 Text.h 的 TextLayout。
// 资源：一把纯色画刷复用 SetColor；渐变画刷按颜色键缓存；几何按需建、圆角裁剪按矩形缓存。
// 设备上下文换了（设备丢失重建）时自动丢掉所有缓存。线程：只在 UI 线程用。
#pragma once
#include "Geometry.h"
#include <cstdint>
#include <memory>
#include <string_view>

// <windows.h> 的 DrawText 宏会把成员名改成 DrawTextW：先包含再清掉，包含顺序无关。
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef DrawText
#undef DrawText
#endif

struct ID2D1DeviceContext2;
struct ID2D1Bitmap;
struct ID2D1Bitmap1;

namespace lg::rt {

struct ShaderParams;

class Painter {
public:
    Painter();
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // 每帧先调。dc 变化时内部缓存清空。scale = 物理像素 / DIP。
    void BeginFrame(ID2D1DeviceContext2* dc, float scale);
    // 帧尾检查：裁剪 / 变换 / 透明度栈必须配平（不配平时自动弹干净并返回 false）。
    bool EndFrame();

    // 文字底色估计（文字抗锯齿按明暗选曲线）。
    void SetBackdrop(Color backdrop) noexcept { backdrop_ = backdrop; }
    Color Backdrop() const noexcept { return backdrop_; }
    float Scale() const noexcept { return scale_; }
    ID2D1DeviceContext2* DeviceContext() const noexcept { return dc_; }
    // 设备身份（缓存失效判定用）：设备上下文指针。
    void* DeviceIdentity() const noexcept { return dc_; }

    // ---- 填充 / 描边 ----
    void FillRect(const Rect& r, Color color);
    void FillRoundedRect(const Rect& r, float radius, Color color);
    // 垂直线性渐变（顶 → 底）。
    void FillRoundedRectLinear(const Rect& r, float radius, Color top, Color bottom);
    // 径向渐变：center / light_radius 为 DIP；inner 在中心，到 light_radius × inner_stop 处变成 outer，之外保持 outer。
    void FillRoundedRectRadial(const Rect& r, float radius, Point center, float light_radius, Color inner, Color outer,
                               float inner_stop = 0.45f);
    void StrokeRoundedRect(const Rect& r, float radius, Color color, float width = 1.0f);
    void DrawLine(Point a, Point b, Color color, float width = 1.0f);
    // 虚线（平头，4 实 3 空，按线宽缩放）：拖放落点、选框、签名基线。
    void StrokeDashedRoundedRect(const Rect& r, float radius, Color color, float width = 1.5f);
    void DrawDashedLine(Point a, Point b, Color color, float width = 1.0f);
    void DrawScrollThumb(const ScrollThumb& thumb, Color color);
    // 顶部内凹高光 + 底部暗边：圆角矩形减去下 / 上移 1px 的自身，只留贴边月牙（等效 inset 0 ±1px）。
    void DrawInnerLight(const Rect& r, float radius, Color specular, Color shade);
    void PrepareColor(Color color);   // 预热纯色画刷（无副作用）
    // 图标字形（Segoe Fluent Icons / MDL2 回退），size 为字号 DIP；在 r 内按 align 水平、垂直居中。
    void DrawIcon(std::wstring_view glyph, const Rect& r, float size, Color color, Align align = Align::Center, float weight = -1.0f);   // 胶囊拇指（不可见时空操作）
    // 开口折线：一条 path，圆头只在两端、折点圆角连接。
    void StrokeOpenPolyline(const Point* pts, int n, Color color, float width = 1.4f, bool dashed = false);
    // 闭合多边形，竖向线性渐变：y_top 处为 top 色、y_bottom 处为 bottom 色（面积图的液面）。
    void FillPolygonLinear(const Point* pts, int n, Color top, Color bottom, float y_top, float y_bottom);
    // 圆弧：角度制，0° 指向右，正值顺时针；圆头。
    void DrawArc(Point center, float radius, float start_degrees, float sweep_degrees, Color color, float width = 2.0f);
    // 线型 chevron（viewBox 24 的 6,9 → 12,15 → 18,9）：size = 外接正方形边长，degrees 0 朝下、正值顺时针。
    void DrawChevron(Point center, float size, float degrees, Color color, float width = 1.6f);
    // 外发光：沿圆角矩形法线向外衰减。spread 1 ≈ 20 DIP。wrap_corners 保留参数（不透明底与透明窗同一画法）。
    // 外发光：外延 = 20 DIP × spread（spread 是倍数，不是距离）。
    // 控件局部重绘只外扩 kDirtyPadDip（32）：在控件 Draw 里用时 spread ≤ 1.6，否则光晕外圈不会被重画。
    void DrawGlow(const Rect& r, float radius, Color glow);
    void DrawGlow(const Rect& r, float radius, Color glow, float spread);
    void DrawGlow(const Rect& r, float radius, Color glow, float spread, bool wrap_corners);

    // ---- 文字（DirectWrite，灰阶抗锯齿：透明目标上 ClearType 不可用） ----
    // 单行；超出宽度（max_width > 0 时取较小者）省略号截断；在 r 内垂直居中并对齐物理像素。
    void DrawText(std::wstring_view text, const Rect& r, TextRole role, Color color, Align align = Align::Leading,
                  float max_width = 0.0f);
    // 旧接口对齐：DirectWrite 不需要预备字形（空操作）。
    void PrepareText(std::wstring_view text, const Rect& r, TextRole role, Color color, Align align = Align::Leading,
                     float max_width = 0.0f);
    // 单行尺寸：宽 = 步进宽（含尾随空白，max_width > 0 时封顶），高 = 行高。
    Size MeasureText(std::wstring_view text, TextRole role, float max_width = 0.0f);
    // 字形步进宽（混排分段累加用）。
    float AdvanceText(std::wstring_view text, TextRole role);
    // 多行换行；返回实际占用高度。
    float DrawTextWrapped(std::wstring_view text, const Rect& r, TextRole role, Color color, Align align = Align::Leading);
    float MeasureTextWrapped(std::wstring_view text, TextRole role, float wrap_width);

    // ---- 位图 ----
    // dest 为 DIP；smooth = false 时最近邻（像素缓存 1:1）。
    void DrawBitmap(ID2D1Bitmap* bitmap, const Rect& dest, bool smooth = false);
    // 上传 BGRA（预乘）像素；调用方 Release。
    ID2D1Bitmap1* CreateBitmapBgra(uint32_t width, uint32_t height, const void* pixels, uint32_t stride);

    // ---- 程序化着色器（lg_backdrop.hlsl；同参数与 Window::Backdrop、GlassHost 背景源同画面）----
    // 在 r（DIP，按当前变换）内画一帧：按物理像素出图，r 外不画。设备跑不了时返回 false（不画）。
    bool DrawShader(const Rect& r, const ShaderParams& params);

    // ---- 裁剪 ----
    // 轴对齐裁剪（在当前变换下）。antialias = false：硬边（脏区用，避免半像素混进透明）。
    void PushClip(const Rect& r, bool antialias = true);
    void PopClip();
    int ClipDepth() const noexcept { return clip_depth_; }
    // 本帧最外层裁剪（窗口 DIP；窗口按脏区压的那一层）。空 = 本帧未压裁剪（整窗）。
    Rect FrameClip() const noexcept { return frame_clip_; }
    // 圆角裁剪：Prepare 阶段建几何（可省略，Push 时补建），Push / Pop 成对。
    void PrepareRoundedClip(const Rect& r, float radius);
    void PushRoundedClip(const Rect& r, float radius);
    void PopRoundedClip();

    // ---- 局部变换（叠在 DPI 缩放上，原点 DIP；成对 PopTransform） ----
    void PushRotate(Point origin, float degrees);
    void PushScale(Point origin, float sx, float sy);   // |sx−1|、|sy−1| 都 < 1e-4 时不改矩阵
    void PushTranslate(float dx, float dy);
    void PopTransform();

    // ---- 透明度层（成对；alpha ≥ 0.999 短路，不压层） ----
    void PushOpacity(float alpha);
    void PopOpacity();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    ID2D1DeviceContext2* dc_ = nullptr;
    Color backdrop_{0.0f, 0.0f, 0.0f, 1.0f};
    float scale_ = 1.0f;
    int clip_depth_ = 0;
    Rect frame_clip_{};
};

}  // namespace lg::rt
