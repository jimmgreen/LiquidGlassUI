// host_state.h —— GlassHost 的设备侧状态：背景源效果图、磨砂模糊、每帧玻璃效果池、
// 透镜下方内容层（第二个设备上下文离屏绘制，按内容哈希缓存）。
#pragma once
#include "lg/GlassPaint.h"
#include "lg/IconImage.h"
#include "engine/wave_model.h"
#include "engine/shader_bridge.h"
#include <d2d1_3.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace lg::engine {

using Microsoft::WRL::ComPtr;

struct HostState {
    // 设备身份（Painter::DeviceIdentity）。变化时清空全部设备资源。
    void* device = nullptr;
    ID2D1DeviceContext2* dc = nullptr;   // 当前帧 dc（非拥有）

    // 背景源
    ComPtr<ID2D1Effect> shader;     // LUMEN 程序化着色器（生成器）
    ComPtr<ID2D1Effect> place;      // 2D 仿射：背景源 → 目标像素空间
    ComPtr<ID2D1Effect> flood;      // 纯色
    ComPtr<ID2D1Effect> blur;       // 磨砂
    ComPtr<ID2D1Effect> veil_flood; // 图片背景的明暗面纱（纯色）
    ComPtr<ID2D1Effect> veil_comp;  // 面纱叠到图片上（source-over）
    ComPtr<ID2D1Bitmap1> image;     // 已解码图片（按设备）
    IconImage bitmap_source;      // CPU 像素，设备重建后仍可上传
    bool image_ready = false;     // 图片的变换、面纱和磨砂图均已设置
    bool image_failed = false;
    bool shader_failed = false;
    // Direct2D invalidates cached outputs on SetInput/SetValue, even when identical.
    struct BackdropKey {
        ShaderConstants constants{};
        D2D1_RECT_F bounds{};
        D2D1_VECTOR_4F tint{};
        ID2D1Bitmap1* image = nullptr; // place holds a reference until replaced
        float scale = 0.f, sigma = 0.f;
        int kind = -1;
    } backdrop;
    bool backdrop_valid = false;

    ComPtr<ID2D1Image> sharp;       // 当前帧锐利背景（目标像素空间）
    ComPtr<ID2D1Image> frost;       // 当前帧磨砂背景
    D2D1_RECT_F host_px{};          // 宿主在目标上的像素矩形
    float scale = 1.0f;             // DIP → 像素
    float frost_sd_px = 6.0f;       // 磨砂高斯标准差（像素）
    bool frame_ready = false;       // 本帧背景已就绪

    // 玻璃效果池：同一批 BeginDraw/EndDraw 内多块玻璃不能共用一个效果实例（常量会被覆盖）。
    struct Slot {
        ComPtr<ID2D1Effect> glass;
        // 透镜下方内容层：离屏位图 → 平移 → 叠到锐利背景；模糊后叠到磨砂背景。
        ComPtr<ID2D1Bitmap1> under;
        uint32_t under_w = 0, under_h = 0;
        uint64_t under_key = 0;
        ComPtr<ID2D1Effect> under_place;
        ComPtr<ID2D1Effect> under_blur;
        ComPtr<ID2D1Effect> comp_sharp;
        ComPtr<ID2D1Effect> comp_frost;
    };
    std::vector<Slot> slots;
    size_t cursor = 0;
    bool glass_failed = false;

    // 第二个设备上下文（同一 ID2D1Device）：离屏绘制内容层，不触碰主 dc 的目标/裁剪栈。
    ComPtr<ID2D1DeviceContext> aux;
    ComPtr<ID2D1SolidColorBrush> aux_brush;
    ComPtr<ID2D1StrokeStyle> round_stroke;
    bool aux_failed = false;
    ComPtr<IDWriteFactory> dwrite;
    std::unordered_map<uint32_t, ComPtr<IDWriteTextFormat>> formats;
    uint32_t formats_gen = 0;   // 格式缓存对应的字体代数（engine::FontGeneration）

    // 页面聚拢 / 波纹（GlassHost::Gather，glass-gather.ts 的 gatherPage）。
    // 每帧在顶层之前把场区从目标拷进 field（网站：取一张页面图、有东西在动就重取），
    // 三张预模糊图代替纹理 mip，自定义效果只画页面被挪动 / 变软的地方。
    struct Gather {
        bool active = false;
        float x = 0.0f, y = 0.0f;   // 点（窗口 DIP）
        float span = 420.0f, haze = 16.0f;
        double began_ms = 0.0;
        float from = 0.0f, top0 = 1.0f, now = 0.0f;
        ComPtr<ID2D1Bitmap1> field;
        uint32_t fw = 0, fh = 0;
        ComPtr<ID2D1Effect> fx;
        ComPtr<ID2D1Effect> soft[3];
        bool failed = false;
        // Sweep 驱动：深度 / 模糊由换页每帧给出（leanPage.lean），不走自己的时间线、不自己结束。
        bool driven = false;
        float drive_gather = 0.0f, drive_haze = 0.0f;
    } gather;

    // 整页换页（GlassHost::Sweep，glass-sweep.ts 的 turnBehindWave）。
    // waiting / snap：页面收向点（借 gather 的场）；turn：拍下旧页、等 change 换上新页；
    // run：旧页裁在波前前方，波（lg_wave.hlsl）透过鼓起读两张页面图、叠上颜色与光点。
    struct Sweep {
        enum Phase : uint8_t { Idle, Waiting, Snap, Turn, Run };
        Phase phase = Idle;
        uint64_t id = 0;
        double began = 0.0, ready_at = -1.0, snap_at = 0.0, run_at = 0.0;
        float lean_from = 0.0f, snap_from = 0.0f, break_from = 1.0f, gather = 0.0f, haze = 0.0f;
        bool change_due = false, changed = false;
        std::function<void()> change;
        // 屏幕（宿主，窗口 DIP）与按下的控件（不进旧页图，成功态在换页时就显示）
        float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f;
        float kx = 0.0f, ky = 0.0f, kw = 0.0f, kh = 0.0f;
        // 波
        wave::WaveStyle style;
        std::vector<wave::Particle> particles;
        wave::Rect src;
        wave::Front front;
        float k = 1.0f, vw = 1.0f, vh = 1.0f, total = 1.0f, release = 0.0f;
        bool flip_x = false, flip_y = false;
        // 两张页面图（目标像素）与它们的近 / 远模糊
        ComPtr<ID2D1Bitmap1> pages[2];
        uint32_t pw = 0, ph = 0;
        long L = 0, T = 0;
        ComPtr<ID2D1Bitmap1> blurred[4];   // 旧页近、旧页远、新页近、新页远
        ComPtr<ID2D1Effect> fx;
        ComPtr<ID2D1SolidColorBrush> dot;
        bool failed = false;
        bool cut_hooked = false;   // 已在窗口上订阅“按下 / 滚轮 / 按键提前收尾”
    } sweep;

    void ResetImage();
    void ResetDevice();
    void BeginFrame(ID2D1DeviceContext2* context, void* identity);
    Slot* AcquireSlot();
    // 把 overlays 画进 slot.under（目标像素，原点 = origin_px）。返回 false 表示不可用。
    bool RenderUnder(Slot& slot, const GlassPaint& g, const D2D1_MATRIX_3X2_F& m, int origin_x,
                     int origin_y, uint32_t w, uint32_t h);
    bool DrawGlass(lg::Painter& painter, const GlassPaint& glass);

    // ---- 邻色映边：实色（Tinted）玻璃把自己的颜色映到相邻玻璃朝向它的那段边缘上 ----
    // 登记表跨帧保留：局部重绘只画脏区内的控件，帧末 reg = 本帧画到的 ∪ 脏区外的旧条目；
    // 表有变化（出现 / 消失 / 移动 / 换色）时补画受影响的一圈，先画的邻居下一帧拿到新颜色。
    struct Spill {
        D2D1_RECT_F px{};        // 发色玻璃（目标像素）
        float extent = 0.0f;     // 映色最远伸到玻璃外多远（像素）
        lg::Color color{};
        float strength = 0.0f;
    };
    std::vector<Spill> spill_reg, spill_now, spill_next;
    D2D1_RECT_F frame_clip_px{};   // 本帧脏区（目标像素）
    float origin_x = 0.0f, origin_y = 0.0f;   // 宿主变换的平移（像素 → 窗口 DIP）
    bool spill_pending = false;
    // 本帧的登记是否已在 DrawOverlay 合并。只用 GlassHost 做背景源、不走 DrawOverlay 的宿主
    // （例如把控件逐个画进自己窗口的应用）由下一帧的 BeginFrame 补合并，否则 spill_reg 永远
    // 是空的：先画的邻居拿不到后画的实色玻璃映来的颜色（并排按钮里的红色按钮映不到左边）。
    bool spill_merged = true;
    lg::Rect spill_dirty{};        // 待补画（窗口 DIP）
    struct SpillStops {
        uint32_t key = 0;
        ComPtr<ID2D1GradientStopCollection> stops;
    };
    std::vector<SpillStops> spill_stops;
    // 在刚画好的玻璃（px，恒等变换下）上叠邻居映来的颜色。
    void DrawSpill(ID2D1DeviceContext2* context, const D2D1_RECT_F& px, float radius, const GlassPaint& g,
                   const D2D1_MATRIX_3X2_F& m);
    // 帧末合并登记表；返回需补画的像素矩形（宽 0 = 无变化）。
    D2D1_RECT_F EndSpillFrame();
};

// 把目标的一块拷进 bmp（左上角对齐）。LUMEN 画这一帧时压着脏区裁剪（PushClip），
// CopyFromRenderTarget 在有裁剪 / 图层时失败：只压着这一层时先弹出、拷完再按 clip（窗口 DIP，宿主自己）压回。
bool CopyTarget(lg::Painter& painter, ID2D1Bitmap1* bmp, const D2D1_RECT_U& src, const lg::Rect& clip);

} // namespace lg::engine
