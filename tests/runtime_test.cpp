// runtime_test.cpp —— 独立底层（第 3 阶段）的自动测试：不依赖 LUMEN、不开窗口。
// WARP（软件 D3D11）→ D2D 设备上下文 → 离屏位图；每项画完读回像素断言。
// 输出最后一行：RUNTIME ALL PASS (n checks) 或 RUNTIME FAIL k/n；失败时退出码 1。
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include "lg/runtime/Geometry.h"
#include "lg/runtime/Painter.h"
#include "lg/runtime/Text.h"
#include "lg/runtime/Panel.h"
#include "lg/runtime/Tree.h"
#include "lg/runtime/Window.h"
#include "lg/runtime/AppWindow.h"
#include "lg/runtime/ScrollViewer.h"
#include "lg/runtime/Dialogs.h"
#include "lg/runtime/Clipboard.h"
#include "lg/runtime/TextBox.h"
#include "lg/runtime/Shader.h"
#include "runtime/shader_effect.h"
#include <imm.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <shellapi.h>
#include <thread>
#include <atomic>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <memory>
#include <vector>

namespace rt = lg::rt;

using Microsoft::WRL::ComPtr;

namespace {

int g_checks = 0, g_fails = 0;

void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::printf("FAIL  %s\n", what);
    }
}

struct Px {
    float r, g, b, a;   // 非预乘 0..1
};

// 一块离屏画布：W×H 物理像素。
struct Canvas {
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID2D1Factory3> factory;
    ComPtr<ID2D1Device2> device;
    ComPtr<ID2D1DeviceContext2> dc;
    ComPtr<ID2D1Bitmap1> target, readback;
    UINT w = 0, h = 0;
    std::vector<uint8_t> pixels;

    bool Init(UINT width, UINT height) {
        w = width;
        h = height;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                     D3D11_SDK_VERSION, &d3d, nullptr, nullptr)))
            return false;
        ComPtr<IDXGIDevice> dxgi;
        if (FAILED(d3d.As(&dxgi))) return false;
        D2D1_FACTORY_OPTIONS fo{};
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory3), &fo,
                                     reinterpret_cast<void**>(factory.GetAddressOf()))))
            return false;
        if (FAILED(factory->CreateDevice(dxgi.Get(), &device))) return false;
        if (FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) return false;
        dc->SetDpi(96.0f, 96.0f);
        const D2D1_PIXEL_FORMAT pf = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        if (FAILED(dc->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0,
                                    D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, pf, 96, 96), &target)))
            return false;
        if (FAILED(dc->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0,
                                    D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, pf, 96, 96),
                                    &readback)))
            return false;
        dc->SetTarget(target.Get());
        return true;
    }

    // 画一帧：scale 为 DIP→像素；返回 EndDraw 是否成功与 EndFrame 是否配平。
    bool Frame(float scale, const std::function<void(rt::Painter&)>& draw, rt::Painter& painter, bool* balanced = nullptr) {
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        painter.BeginFrame(dc.Get(), scale);
        draw(painter);
        const bool bal = painter.EndFrame();
        if (balanced) *balanced = bal;
        const HRESULT hr = dc->EndDraw();
        if (FAILED(hr)) return false;
        const D2D1_POINT_2U origin{0, 0};
        const D2D1_RECT_U src{0, 0, w, h};
        if (FAILED(readback->CopyFromBitmap(&origin, target.Get(), &src))) return false;
        D2D1_MAPPED_RECT m{};
        if (FAILED(readback->Map(D2D1_MAP_OPTIONS_READ, &m))) return false;
        pixels.resize(static_cast<size_t>(w) * h * 4);
        for (UINT y = 0; y < h; ++y) memcpy(&pixels[static_cast<size_t>(y) * w * 4], m.bits + static_cast<size_t>(y) * m.pitch, w * 4);
        readback->Unmap();
        return true;
    }

    // 物理像素 (x, y)。
    Px At(int x, int y) const {
        const uint8_t* p = &pixels[(static_cast<size_t>(y) * w + static_cast<size_t>(x)) * 4];
        const float a = p[3] / 255.0f;
        if (a <= 0.0f) return {0, 0, 0, 0};
        return {p[2] / 255.0f / a, p[1] / 255.0f / a, p[0] / 255.0f / a, a};
    }
};

bool Near(float a, float b, float tol = 0.03f) { return std::fabs(a - b) <= tol; }

void GeometryTests() {
    using namespace lg::rt;
    constexpr Rect r{10, 20, 30, 40};
    static_assert(r.Right() == 40.0f && r.Bottom() == 60.0f, "Right/Bottom");
    Check(r.Contains(Point{10, 20}) && !r.Contains(Point{40, 30}) && !r.Contains(Point{20, 60}), "Rect::Contains 左上闭右下开");
    const Rect i = r.Intersect(Rect{100, 100, 5, 5});
    Check(i.w == 0.0f && i.h == 0.0f, "Rect::Intersect 不相交为 0");
    const Rect j = r.Intersect(Rect{30, 50, 100, 100});
    Check(j.x == 30 && j.y == 50 && j.w == 10 && j.h == 10, "Rect::Intersect 相交");
    Check(UnionRect(Rect{}, r).x == 10 && UnionRect(r, Rect{0, 0, 5, 5}).w == 40, "UnionRect 空矩形不参与");
    const Rect in = r.Inset(5, 5);
    Check(in.x == 15 && in.w == 20 && in.h == 30, "Rect::Inset");
    constexpr Color c = Color::Hex(0x3291FF);
    Check(Near(c.r, 0x32 / 255.0f, 1e-6f) && Near(c.g, 0x91 / 255.0f, 1e-6f) && c.b == 1.0f && c.a == 1.0f, "Color::Hex");
    Check(Near(Color::ARGB(0x80FF0000).a, 128 / 255.0f, 1e-6f) && Color::ARGB(0x80FF0000).r == 1.0f, "Color::ARGB");
    Check(Bounded(100.0f) && !Bounded(kUnbounded) && !Bounded(-1.0f), "Bounded");
    Check(TextRoleStyle(TextRole::Title).size == 20.0f && TextRoleStyle(TextRole::Title).strong, "TextRoleStyle");
    Check(Thickness::HV(3, 4).Horizontal() == 6 && Thickness::Uniform(2).Vertical() == 4, "Thickness");
}

void PainterTests() {
    Canvas cv;
    if (!cv.Init(200, 120)) {
        Check(false, "WARP / D2D 设备创建");
        return;
    }
    rt::Painter p;
    const rt::Color red{1, 0, 0, 1}, green{0, 1, 0, 1}, blue{0, 0, 1, 1};

    // 1. FillRect + DPI 缩放 2：DIP (10,10,20,10) → 像素 (20,20)-(60,40)
    Check(cv.Frame(2.0f, [&](rt::Painter& g) { g.FillRect({10, 10, 20, 10}, red); }, p), "帧 FillRect");
    Check(Near(cv.At(40, 30).r, 1) && Near(cv.At(40, 30).a, 1), "FillRect 内部为红");
    Check(cv.At(70, 30).a == 0.0f && cv.At(40, 45).a == 0.0f, "FillRect 外部透明（按 scale 2 换算）");

    // 2. 圆角：大半径的角是透明的
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.FillRoundedRect({10, 10, 80, 60}, 30, blue); }, p), "帧 FillRoundedRect");
    Check(Near(cv.At(50, 40).b, 1) && Near(cv.At(50, 40).a, 1), "圆角矩形中心不透明");
    Check(cv.At(11, 11).a < 0.05f, "圆角矩形角透明");
    Check(cv.At(11, 40).a > 0.9f, "圆角矩形边中点不透明");

    // 3. 轴对齐裁剪
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushClip({0, 0, 50, 120});
        g.FillRect({0, 0, 200, 120}, green);
        g.PopClip();
    }, p), "帧 PushClip");
    Check(Near(cv.At(40, 60).g, 1) && cv.At(60, 60).a == 0.0f, "PushClip 裁掉右侧");

    // 4. 圆角裁剪
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PrepareRoundedClip({20, 20, 100, 60}, 30);
        g.PushRoundedClip({20, 20, 100, 60}, 30);
        g.FillRect({0, 0, 200, 120}, green);
        g.PopRoundedClip();
    }, p), "帧 PushRoundedClip");
    Check(cv.At(70, 50).a > 0.99f && cv.At(21, 21).a < 0.05f && cv.At(150, 50).a == 0.0f, "圆角裁剪：中心留、角与外部裁掉");

    // 5. 透明度层
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushOpacity(0.5f);
        g.FillRect({0, 0, 100, 100}, red);
        g.PopOpacity();
    }, p), "帧 PushOpacity");
    Check(Near(cv.At(50, 50).a, 0.5f, 0.02f) && Near(cv.At(50, 50).r, 1.0f, 0.03f), "PushOpacity 0.5 → alpha ≈ 0.5");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushOpacity(1.0f);   // 短路，不压层
        g.FillRect({0, 0, 100, 100}, red);
        g.PopOpacity();
    }, p), "帧 PushOpacity(1)");
    Check(Near(cv.At(50, 50).a, 1.0f), "PushOpacity(1) 不改透明度");

    // 6. 变换：平移 + 缩放（叠在 DPI 上）
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushTranslate(100, 0);
        g.FillRect({0, 0, 20, 20}, red);
        g.PopTransform();
        g.FillRect({0, 50, 20, 20}, blue);   // Pop 后回到原点
    }, p), "帧 PushTranslate");
    Check(cv.At(110, 10).a > 0.99f && cv.At(10, 10).a == 0.0f && Near(cv.At(10, 60).b, 1), "PushTranslate 平移且 Pop 复原");
    Check(cv.Frame(2.0f, [&](rt::Painter& g) {
        g.PushScale({10, 10}, 2, 2);   // 绕 (10,10) 放大：DIP (10..20) → (10..30)，再 ×2 → 像素 20..60
        g.FillRect({10, 10, 10, 10}, red);
        g.PopTransform();
    }, p), "帧 PushScale");
    Check(cv.At(55, 55).a > 0.99f && cv.At(65, 30).a == 0.0f && cv.At(15, 30).a == 0.0f, "PushScale 绕原点 × DPI");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushRotate({50, 50}, 90);   // 横条绕 (50,50) 转 90° 变竖条
        g.FillRect({20, 45, 60, 10}, red);
        g.PopTransform();
    }, p), "帧 PushRotate");
    Check(cv.At(50, 25).a > 0.99f && cv.At(25, 50).a < 0.01f, "PushRotate 90°");

    // 7. 渐变
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.FillRoundedRectLinear({0, 0, 100, 100}, 0, red, blue); }, p), "帧 Linear");
    Check(cv.At(50, 1).r > 0.95f && cv.At(50, 98).b > 0.95f && Near(cv.At(50, 50).r, 0.5f, 0.06f), "线性渐变顶红底蓝中间各半");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.FillRoundedRectRadial({0, 0, 200, 120}, 0, {100, 60}, 50, {1, 1, 1, 1}, {0, 0, 0, 1}, 0.5f);
    }, p), "帧 Radial");
    Check(cv.At(100, 60).r > 0.95f && cv.At(100 + 30, 60).r < 0.05f && cv.At(5, 5).r < 0.05f, "径向：中心 inner，light_radius×stop 外为 outer");
    Check(cv.At(100 + 12, 60).r > cv.At(100 + 20, 60).r, "径向：由内向外单调变暗");

    // 8. 描边：内部空
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.StrokeRoundedRect({20, 20, 100, 60}, 8, green, 4); }, p), "帧 Stroke");
    Check(cv.At(70, 20).a > 0.9f && cv.At(70, 50).a == 0.0f, "StrokeRoundedRect 边不透明、内部透明");

    // 9. 弧：0° → 180° 顺时针（经过正下方），不经过正上方
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawArc({100, 60}, 40, 0, 180, red, 4); }, p), "帧 DrawArc");
    Check(cv.At(100, 100).a > 0.9f && cv.At(100, 20).a == 0.0f && cv.At(140, 60).a > 0.3f, "DrawArc 方向与端点");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawArc({100, 60}, 40, 0, 360, red, 4); }, p), "帧 满圈弧");
    Check(cv.At(100, 20).a > 0.9f && cv.At(100, 100).a > 0.9f && cv.At(60, 60).a > 0.9f, "DrawArc 满圈（拆两段）");

    // 10. 折线 / chevron
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        const rt::Point pts[3] = {{20, 20}, {60, 60}, {100, 20}};
        g.StrokeOpenPolyline(pts, 3, blue, 4);
    }, p), "帧 Polyline");
    Check(cv.At(60, 59).a > 0.8f && cv.At(40, 40).a > 0.8f && cv.At(60, 30).a == 0.0f, "StrokeOpenPolyline 折点与线段");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawChevron({100, 60}, 48, 0, blue, 3); }, p), "帧 Chevron");
    // 48 → s = 2：顶点 (100, 66)，两端 (88, 54) / (112, 54)
    Check(cv.At(100, 66).a > 0.6f && cv.At(88, 54).a > 0.4f && cv.At(100, 54).a == 0.0f, "DrawChevron 朝下");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawChevron({100, 60}, 48, 180, blue, 3); }, p), "帧 Chevron 180");
    Check(cv.At(100, 54).a > 0.6f && cv.At(100, 66).a == 0.0f, "DrawChevron 转 180° 朝上");

    // 11. 外发光：向外单调衰减，spread 1 ≈ 20 DIP 后消失，矩形内部不画
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawGlow({60, 40, 80, 40}, 10, {0, 0, 0, 1}); }, p), "帧 DrawGlow");
    const float g2 = cv.At(100, 40 - 2).a, g8 = cv.At(100, 40 - 8).a, g15 = cv.At(100, 40 - 15).a, g25 = cv.At(100, 40 - 25).a;
    Check(g2 > g8 && g8 > g15 && g15 >= 0.0f && g25 < 0.01f && g2 > 0.2f, "DrawGlow 向外单调衰减并收尾");

    // 12. 位图：2×2 上传、最近邻放大
    {
        const uint32_t px[4] = {0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu};   // BGRA 小端：红 绿 / 蓝 白
        Check(cv.Frame(1.0f, [&](rt::Painter& g) {
            ID2D1Bitmap1* bmp = g.CreateBitmapBgra(2, 2, px, 8);
            Check(bmp != nullptr, "CreateBitmapBgra");
            if (bmp) {
                g.DrawBitmap(bmp, {0, 0, 40, 40});
                bmp->Release();
            }
        }, p), "帧 DrawBitmap");
        Check(Near(cv.At(5, 5).r, 1) && Near(cv.At(35, 5).g, 1) && Near(cv.At(5, 35).b, 1) && Near(cv.At(35, 35).r, 1) &&
                  Near(cv.At(35, 35).b, 1),
              "DrawBitmap 最近邻四象限");
    }

    // 13. 栈不配平：EndFrame 报告并弹干净，EndDraw 仍成功
    bool balanced = true;
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushClip({0, 0, 50, 50});
        g.PushOpacity(0.5f);
        g.PushTranslate(5, 5);
        g.FillRect({0, 0, 10, 10}, red);
    }, p, &balanced), "不配平的帧 EndDraw 成功");
    Check(!balanced, "EndFrame 发现不配平");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        Check(g.ClipDepth() == 0, "下一帧裁剪深度归零");
        g.FillRect({150, 0, 10, 10}, red);
    }, p, &balanced), "不配平后的下一帧");
    Check(balanced && cv.At(155, 5).a > 0.99f, "下一帧正常（没有残留裁剪 / 透明度 / 平移）");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushClip({0, 0, 10, 10});
        g.PushOpacity(0.5f);
        g.PopClip();   // 种类不配对
        g.PopOpacity();
    }, p, &balanced), "种类错配的帧 EndDraw 成功");
    Check(!balanced, "EndFrame 发现种类错配");

    // 14. 换设备上下文（设备丢失重建）：缓存清空，照常画
    Canvas cv2;
    if (cv2.Init(64, 64)) {
        Check(cv2.Frame(1.0f, [&](rt::Painter& g) {
            g.FillRoundedRectLinear({0, 0, 64, 64}, 0, red, blue);
            g.PushRoundedClip({0, 0, 64, 64}, 10);
            g.FillRect({0, 0, 64, 64}, green);
            g.PopRoundedClip();
        }, p), "第二个设备上下文");
        // 角 (0,0) 在圆角裁剪外：只剩底下的渐变（顶部 ≈ 红），没有绿色。
        Check(Near(cv2.At(32, 32).g, 1) && cv2.At(0, 0).g < 0.1f && cv2.At(0, 0).r > 0.9f, "换设备后渐变与圆角裁剪资源重建");
    }
    // 回到第一个上下文也要正常
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.FillRoundedRect({0, 0, 50, 50}, 10, red); }, p), "切回第一个上下文");
    Check(Near(cv.At(25, 25).r, 1), "切回后照常画");
}


// 墨迹外接框（alpha > 阈值的像素），物理像素；无墨迹返回 w = 0。
struct Ink {
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
    double cx = 0, cy = 0, mass = 0;
    int W() const { return x1 >= x0 ? x1 - x0 + 1 : 0; }
};
Ink InkOf(const Canvas& cv, int rx = 0, int ry = 0, int rw = -1, int rh = -1, float thr = 0.25f) {
    Ink k;
    if (rw < 0) rw = static_cast<int>(cv.w);
    if (rh < 0) rh = static_cast<int>(cv.h);
    for (int y = ry; y < ry + rh; ++y)
        for (int x = rx; x < rx + rw; ++x) {
            const float a = cv.At(x, y).a;
            if (a <= thr) continue;
            k.x0 = std::min(k.x0, x); k.x1 = std::max(k.x1, x);
            k.y0 = std::min(k.y0, y); k.y1 = std::max(k.y1, y);
            k.cx += x * a; k.cy += y * a; k.mass += a;
        }
    if (k.mass > 0) { k.cx /= k.mass; k.cy /= k.mass; }
    return k;
}

void TextTests() {
    Canvas cv;
    if (!cv.Init(400, 160)) {
        Check(false, "文字：设备创建");
        return;
    }
    rt::Painter p;
    const rt::Color black{0, 0, 0, 1}, red{1, 0, 0, 1}, blue{0, 0, 1, 1};

    // 字体注册：Geist（库自带，OFL）
    const std::filesystem::path dir(LG_TEST_FONT_DIR);
    const std::wstring geist = rt::AddFont((dir / "Geist-Regular.ttf").wstring());
    rt::AddFont((dir / "Geist-SemiBold.ttf").wstring());
    Check(geist == L"Geist", "AddFont 返回族名 Geist");
    Check(rt::HasFontFamily(L"Geist"), "注册后族可用");
    Check(rt::AddFont((dir / "nope.ttf").wstring()).empty(), "AddFont 不存在的文件返回空");
    Check(!rt::DefaultFamily().empty(), "默认族解析到系统字体");

    // 测量
    const rt::Size hello = p.MeasureText(L"Hello", rt::TextRole::Body);
    Check(hello.w > 20 && hello.w < 60 && hello.h > 14 && hello.h < 24, "MeasureText 尺寸合理（14 DIP 正文）");
    Check(p.MeasureText(L"Hello", rt::TextRole::BodyStrong).w > hello.w, "粗体更宽");
    Check(p.MeasureText(L"Hello", rt::TextRole::Display).h > hello.h * 2.5f, "Display 48 远高于正文");
    Check(p.MeasureText(L"Hello world", rt::TextRole::Body, 30).w == 30.0f, "MeasureText max_width 封顶");
    Check(p.MeasureText(L"", rt::TextRole::Body).w == 0.0f && p.MeasureText(L"", rt::TextRole::Body).h > 10, "空串：宽 0、高为行高");
    const float ab = p.AdvanceText(L"ab", rt::TextRole::Body), a = p.AdvanceText(L"a", rt::TextRole::Body),
                b = p.AdvanceText(L"b", rt::TextRole::Body);
    Check(std::fabs(ab - (a + b)) < 0.6f, "AdvanceText 可分段累加");
    Check(p.AdvanceText(L"a ", rt::TextRole::Body) > a, "AdvanceText 含尾随空白");
    Check(std::fabs(p.AdvanceText(L"iiii", rt::TextRole::Mono) - p.AdvanceText(L"WWWW", rt::TextRole::Mono)) < 0.5f, "Mono 等宽");
    Check(std::fabs(p.AdvanceText(L"1111", rt::TextRole::Numeric) - p.AdvanceText(L"0000", rt::TextRole::Numeric)) < 0.5f,
          "Numeric 等宽数字（tnum）");
    float w_default = 0, w_geist = 0;
    w_default = p.AdvanceText(L"Liquid glass", rt::TextRole::Body);
    {
        rt::FontFamilyScope scope(L"Geist");
        w_geist = p.AdvanceText(L"Liquid glass", rt::TextRole::Body);
    }
    Check(std::fabs(w_default - w_geist) > 0.5f, "FontFamilyScope 改变字体");
    Check(std::fabs(p.AdvanceText(L"Liquid glass", rt::TextRole::Body) - w_default) < 0.01f, "作用域结束后复原");
    const float h1 = p.MeasureTextWrapped(L"one two three four five six seven eight", rt::TextRole::Body, 80);
    Check(h1 > hello.h * 2.5f, "MeasureTextWrapped 换成多行");

    // 单行绘制：垂直居中、三种对齐、裁剪在框内、省略号
    const rt::Rect box{20, 20, 300, 40};
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawText(L"Hello", box, rt::TextRole::Body, black); }, p), "帧 DrawText");
    Ink k = InkOf(cv);
    Check(k.W() > 15 && k.x0 >= 20 && k.x0 < 26, "Leading：墨迹从左边开始");
    Check(std::fabs(k.cy - 40.0) < 3.0, "垂直居中（墨迹重心 ≈ 框中线）");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawText(L"Hello", box, rt::TextRole::Body, black, rt::Align::Center); }, p),
          "帧 DrawText Center");
    k = InkOf(cv);
    Check(std::fabs((k.x0 + k.x1) * 0.5 - 170.0) < 3.0, "Center：墨迹居中");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { g.DrawText(L"Hello", box, rt::TextRole::Body, black, rt::Align::Trailing); }, p),
          "帧 DrawText Trailing");
    k = InkOf(cv);
    Check(k.x1 <= 320 && k.x1 > 312, "Trailing：墨迹贴右边");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.DrawText(L"An extremely long single line of text that cannot possibly fit", {20, 20, 120, 40}, rt::TextRole::Body, black);
    }, p), "帧 DrawText 省略");
    k = InkOf(cv);
    Check(k.x1 < 141 && k.x1 > 118, "超长：截断在框内，末尾有省略号");
    Check(InkOf(cv, 128, 30, 13, 20).W() > 0, "省略号在右端");
    Check(cv.Frame(2.0f, [&](rt::Painter& g) { g.DrawText(L"Hello", {10, 10, 150, 40}, rt::TextRole::Body, black); }, p),
          "帧 DrawText ×2");
    k = InkOf(cv);
    Check(k.W() > static_cast<int>(hello.w * 2 * 0.7f) && std::fabs(k.cy - 60.0) < 5.0, "DPI 2：墨迹放大一倍、仍居中");

    // 多行
    float used = 0;
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        used = g.DrawTextWrapped(L"one two three four five six seven eight", {20, 10, 80, 140}, rt::TextRole::Body, black);
    }, p), "帧 DrawTextWrapped");
    k = InkOf(cv);
    Check(std::fabs(used - h1) < 0.01f && k.x1 < 102 && k.y1 - k.y0 > hello.h * 2, "DrawTextWrapped 高度 = 测量、宽不越界");

    // TextLayout
    rt::TextTypography t;
    t.family = L"Geist";
    t.size = 16;
    rt::TextLayout lay;
    lay.Layout(L"alpha beta gamma delta epsilon zeta", t, 120);
    Check(lay.Lines().size() >= 2 && lay.ContentSize().w <= 121, "TextLayout 按宽换行");
    const uint64_t rev = lay.Revision();
    lay.Layout(L"alpha beta gamma delta epsilon zeta", t, 120);
    Check(lay.Revision() == rev, "输入不变不重排");
    lay.Layout(L"alpha beta gamma delta epsilon zeta", t, 400);
    Check(lay.Revision() == rev + 1 && lay.Lines().size() == 1, "宽度变化重排为一行");
    lay.Layout(L"a\nbc\r\nd", t, 0);
    auto lines = lay.Lines();
    Check(lines.size() == 3 && lines[0].length == 1 && lines[0].newline_length == 1 && lines[1].start == 2 && lines[1].length == 2 &&
              lines[1].newline_length == 2 && lines[2].start == 6,
          "Lines：显式换行与 \\r\\n");
    Check(lines.size() == 3 && lines[1].top > lines[0].top && lines[0].baseline > 0 && lines[0].baseline < lines[0].height,
          "Lines：top 递增、baseline 在行内");
    lay.Layout(L"Hello", t, 0);
    const rt::Size cs = lay.ContentSize();
    Check(lay.Caret(0).x < 0.5f && std::fabs(lay.Caret(5).x - cs.w) < 1.0f, "Caret：首尾位置");
    Check(lay.Caret(2).x > lay.Caret(1).x && lay.Caret(2).h > 10, "Caret：单调、有行高");
    rt::TextHit hh = lay.HitTest({cs.w + 30, 5});
    Check(hh.index == 5 && !hh.inside, "HitTest：右侧外 → 末尾");
    hh = lay.HitTest({-10, 5});
    Check(hh.index == 0, "HitTest：左侧外 → 开头");
    const float mid = (lay.Caret(1).x + lay.Caret(2).x) * 0.5f;
    hh = lay.HitTest({mid + 0.8f, 5});
    Check(hh.index == 2 && hh.inside && hh.cluster == 1 && hh.trailing, "HitTest：字符右半 → 尾随");
    hh = lay.HitTest({mid - 0.8f, 5});
    Check(hh.index == 1 && !hh.trailing, "HitTest：字符左半 → 前缘");
    std::vector<rt::Rect> boxes;
    lay.Selection(1, 3, boxes);
    Check(boxes.size() == 1 && std::fabs(boxes[0].x - lay.Caret(1).x) < 0.5f && std::fabs(boxes[0].Right() - lay.Caret(4).x) < 0.5f,
          "Selection：单行一盒，边界 = 光标");
    lay.Layout(L"alpha beta gamma delta epsilon zeta", t, 120);
    lay.Selection(0, lay.Text().size(), boxes);
    Check(boxes.size() >= lay.Lines().size(), "Selection：跨行每行至少一盒");
    const rt::Rect ink = lay.InkBounds();
    Check(ink.w > 40 && ink.w < 130 && ink.h > 30, "InkBounds 合理");
    lay.Layout(L"centered", [&] { rt::TextTypography c = t; c.alignment = rt::Align::Center; return c; }(), 300);
    Check(lay.Caret(0).x > 80, "段落居中对齐");
    // 区间样式：后半粗体更宽
    rt::TextLayout plain, bold;
    plain.Layout(L"Hello World", t, 0);
    const rt::TextSpanStyle sp[1] = {{6, 5, 700}};
    bold.Layout(L"Hello World", t, sp, 0);
    Check(bold.ContentSize().w > plain.ContentSize().w + 0.5f, "TextSpanStyle 粗体参与度量");
    // 族为空随作用域
    rt::TextTypography empty_family = t;
    empty_family.family.clear();
    rt::TextLayout scoped;
    scoped.Layout(L"Liquid glass", empty_family, 0);
    const float w0 = scoped.ContentSize().w;
    {
        rt::FontFamilyScope scope(L"Geist");
        scoped.Layout(L"Liquid glass", empty_family, 0);
    }
    Check(std::fabs(scoped.ContentSize().w - w0) > 0.5f, "空族的段落随 FontFamilyScope 重排");

    // 段落绘制 + 区间颜色（改色不重排）
    rt::TextLayout big;
    rt::TextTypography bt = t;
    bt.size = 40;
    bt.weight = 700;
    big.Layout(L"RRRRBBBB", bt, 0);
    const uint64_t br = big.Revision();
    const rt::TextColorSpan colors[1] = {{4, 4, blue}};
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { big.Draw(g, {10, 10}, red, {1, 1, 1, 1}, colors); }, p), "帧 彩色段落");
    const float split = 10 + big.Caret(4).x;
    auto dominant = [&](int x0, int x1) {
        double r = 0, bsum = 0;
        for (int y = 10; y < 70; ++y)
            for (int x = x0; x < x1; ++x) {
                const Px q = cv.At(x, y);
                if (q.a > 0.5f) { r += q.r; bsum += q.b; }
            }
        return r > bsum ? 'r' : (bsum > r ? 'b' : '-');
    };
    Check(dominant(10, static_cast<int>(split) - 2) == 'r' && dominant(static_cast<int>(split) + 2, 380) == 'b', "颜色区间：前红后蓝");
    Check(big.Revision() == br, "改色不重排");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { big.Draw(g, {10, 10}, red, {1, 1, 1, 1}); }, p), "帧 复位后单色");
    Check(dominant(static_cast<int>(split) + 2, 380) == 'r', "颜色区间画完复位");
}

// ---- 控件树 ----
std::vector<std::string> g_log;
std::string Joined() {
    std::string out;
    for (const std::string& e : g_log) out += (out.empty() ? "" : ",") + e;
    return out;
}

struct Box : rt::ControlOf<Box> {
    std::string name;
    rt::Size natural{40, 20};
    bool focusable = false, transparent = false, shrink = false, wheel = false, menu = false;
    rt::Color fill{0, 0, 0, 0};
    int frames = 0, frame_limit = 0, dbl = 0, draws = 0;
    float eased = 0.0f;
    rt::Point last_local{};
    explicit Box(std::string n = "", rt::Size s = {40, 20}) : name(std::move(n)), natural(s) {}
    void Log(const char* what) { g_log.push_back(name + ":" + what); }
    rt::Size Measure(rt::Size av, const rt::Theme&) override {
        float w = natural.w;
        if (shrink && av.w < w) w = std::max(av.w, 10.0f);
        return {w, natural.h};
    }
    void Draw(rt::Painter& p, const rt::Theme&) override {
        ++draws;
        if (fill.a > 0) p.FillRect(absolute_, fill);
    }
    bool Focusable() const noexcept override { return focusable; }
    bool HitTransparent() const noexcept override { return transparent; }
    void OnMouseEnter() override { Log("enter"); rt::Control::OnMouseEnter(); }
    void OnMouseLeave() override { Log("leave"); rt::Control::OnMouseLeave(); }
    void OnMouseDown(rt::Point l, uint32_t) override { last_local = l; Log("down"); }
    void OnMouseUp(rt::Point l, uint32_t) override { last_local = l; Log("up"); }
    void OnMouseMove(rt::Point l, uint32_t) override { last_local = l; }
    void OnMouseDoubleClick(rt::Point) override { ++dbl; Log("dbl"); }
    bool OnWheel(float) override { Log("wheel"); return wheel; }
    bool ShowContextMenu(rt::Point) override { Log("menu"); return menu; }
    bool OnKey(uint32_t vk) override { Log("key"); return vk == 'A'; }
    bool OnChar(wchar_t) override { Log("char"); return true; }
    void OnFocusChanged(bool f) override { Log(f ? "focus" : "blur"); rt::Control::OnFocusChanged(f); }
    bool OnAnimate(float dt) override {
        ++frames;
        EaseTo(eased, 1.0f, dt, 12.0f);
        return frames < frame_limit;
    }
    void Poke() { Invalidate(); }
    void StartAnim() { Animate(); }
    bool Hovered() const { return hovered_; }
    bool Listed() const { return AnimationListed(); }
    rt::Rect Dirty() const { return DirtyBounds(); }
};

struct Bubbler : rt::PanelOf<Bubbler> {
    bool wheel = false, menu = false;
    bool OnWheel(float) override { g_log.push_back("panel:wheel"); return wheel; }
    bool ShowContextMenu(rt::Point) override { g_log.push_back("panel:menu"); return menu; }
};

bool RectIs(const rt::Rect& r, float x, float y, float w, float h, float tol = 0.01f) {
    return std::fabs(r.x - x) <= tol && std::fabs(r.y - y) <= tol && std::fabs(r.w - w) <= tol && std::fabs(r.h - h) <= tol;
}

void LayoutTests() {
    rt::Theme th = rt::MakeTheme();
    // Column：padding 8、spacing 10；默认交叉轴 Stretch
    {
        rt::Tree tree;
        auto& col = tree.EmplaceRoot<rt::Column>();
        col.Spacing(10).Padding(8);
        auto& a = col.Add<Box>("a", rt::Size{100, 20});
        auto& b = col.Add<Box>("b", rt::Size{50, 30});
        auto& hidden = col.Add<Box>("h", rt::Size{50, 30});
        hidden.Visible(false);
        auto& c = col.Add<Box>("c", rt::Size{60, 10});
        tree.SetClientSize({300, 200});
        tree.Layout();
        Check(RectIs(a.AbsoluteBounds(), 8, 8, 284, 20) && RectIs(b.AbsoluteBounds(), 8, 38, 284, 30) &&
                  RectIs(c.AbsoluteBounds(), 8, 78, 284, 10),
              "Column：padding / spacing / Stretch / 隐藏子级不占位");
        col.AlignCross(rt::CrossAlign::Center);
        tree.Layout();
        Check(RectIs(b.AbsoluteBounds(), 125, 38, 50, 30), "Column AlignCross Center");
        col.AlignCross(rt::CrossAlign::End);
        tree.Layout();
        Check(RectIs(b.AbsoluteBounds(), 242, 38, 50, 30), "Column AlignCross End");
        col.AlignCross(rt::CrossAlign::Start).AlignMain(rt::MainAlign::End);
        tree.Layout();
        Check(std::fabs(c.AbsoluteBounds().Bottom() - 192) < 0.01f && a.AbsoluteBounds().x == 8, "Column AlignMain End");
        b.FillCross();
        tree.Layout();
        Check(b.AbsoluteBounds().w == 284 && a.AbsoluteBounds().w == 100, "FillCross 在 Start 下仍拉满");
    }
    // Row：Grow 分剩余、权重比例、Margin、Min / Max
    {
        rt::Tree tree;
        auto& row = tree.EmplaceRoot<rt::Row>();
        row.Spacing(10);
        auto& fixed = row.Add<Box>("f", rt::Size{40, 20});
        auto& g1 = row.Add<Box>("g1", rt::Size{10, 20});
        auto& g2 = row.Add<Box>("g2", rt::Size{10, 20});
        g1.Grow(1);
        g2.Grow(3);
        tree.SetClientSize({300, 50});
        tree.Layout();
        // 剩余 300 − 40 − 20 = 240 → 60 / 180
        Check(RectIs(fixed.AbsoluteBounds(), 0, 0, 40, 50) && RectIs(g1.AbsoluteBounds(), 50, 0, 60, 50) &&
                  RectIs(g2.AbsoluteBounds(), 120, 0, 180, 50),
              "Row Grow 1:3 分剩余");
        fixed.Margin(5, 4);
        tree.Layout();
        Check(RectIs(fixed.AbsoluteBounds(), 5, 4, 40, 42) && g1.AbsoluteBounds().x == 60, "Margin 外缩并占位");
        g2.MaxSize({100, 0});
        tree.Layout();
        Check(g2.DesiredSize().w <= 100.01f, "MaxSize 封顶测量尺寸（Grow 份额不受限，与旧容器一致）");
        fixed.MinSize({70, 0});
        tree.Layout();
        Check(fixed.AbsoluteBounds().w == 70, "MinSize 托底");
    }
    // Row 横向收缩：放不下时按自然宽比例给可收缩子级
    {
        rt::Tree tree;
        auto& row = tree.EmplaceRoot<rt::Row>();
        auto& a = row.Add<Box>("a", rt::Size{200, 20});
        auto& b = row.Add<Box>("b", rt::Size{100, 20});
        auto& stiff = row.Add<Box>("s", rt::Size{60, 20});
        a.shrink = b.shrink = true;
        tree.SetClientSize({210, 30});
        tree.Layout();
        // 60 锁定；余 150 按 2:1 → 100 / 50
        Check(RectIs(a.AbsoluteBounds(), 0, 0, 100, 30, 0.6f) && RectIs(b.AbsoluteBounds(), 100, 0, 50, 30, 0.6f) &&
                  stiff.AbsoluteBounds().w == 60,
              "Row 横向收缩：按自然宽比例、不可收缩者锁定");
    }
    // ZStack 居中 / FillCross；Panel 手动定位；Grid 等分
    {
        rt::Tree tree;
        auto& z = tree.EmplaceRoot<rt::ZStack>();
        auto& mid = z.Add<Box>("m", rt::Size{40, 20});
        auto& full = z.Add<Box>("f", rt::Size{10, 10});
        full.FillCross();
        tree.SetClientSize({200, 100});
        tree.Layout();
        Check(RectIs(mid.AbsoluteBounds(), 80, 40, 40, 20) && RectIs(full.AbsoluteBounds(), 0, 0, 200, 100), "ZStack 居中与 FillCross");
    }
    {
        rt::Tree tree;
        auto& p = tree.EmplaceRoot<rt::Panel>();
        auto& a = p.Add<Box>("a", rt::Size{30, 30});
        a.SetBounds({20, 30, 0, 0});
        auto& b = p.Add<Box>("b", rt::Size{30, 30});
        b.SetBounds({50, 60, 70, 10});
        tree.SetClientSize({200, 200});
        tree.Layout();
        Check(RectIs(a.AbsoluteBounds(), 20, 30, 30, 30) && RectIs(b.AbsoluteBounds(), 50, 60, 70, 10), "Panel 手动定位（0 = 随内容）");
    }
    {
        rt::Tree tree;
        auto& g = tree.EmplaceRoot<rt::Grid>(3);
        g.Gap(10);
        std::vector<Box*> cells;
        for (int i = 0; i < 5; ++i) cells.push_back(&g.Add<Box>("c", rt::Size{10, 20}));
        tree.SetClientSize({320, 200});
        tree.Layout();
        // 行高平分排布高度：(200 − 10) / 2 = 95
        Check(RectIs(cells[0]->AbsoluteBounds(), 0, 0, 100, 95) && RectIs(cells[2]->AbsoluteBounds(), 220, 0, 100, 95) &&
                  RectIs(cells[3]->AbsoluteBounds(), 0, 105, 100, 95),
              "Grid(3) 等分列、行主序、gap、行高平分");
    }
    (void)th;
}

void InputTests() {
    rt::Tree tree;
    auto& root = tree.EmplaceRoot<Bubbler>();
    auto& col = root.Add<rt::Column>();
    col.SetBounds({0, 0, 200, 200});
    auto& a = col.Add<Box>("a", rt::Size{200, 40});
    auto& b = col.Add<Box>("b", rt::Size{200, 40});
    auto& glass = col.Add<Box>("t", rt::Size{200, 40});   // 命中穿透
    glass.transparent = true;
    auto& off = col.Add<Box>("x", rt::Size{200, 40});
    off.Enabled(false);
    a.focusable = b.focusable = true;
    tree.SetClientSize({200, 200});
    tree.Layout();

    Check(tree.HitTest({10, 10}) == &a && tree.HitTest({10, 50}) == &b, "HitTest 命中最深子级");
    Check(tree.HitTest({10, 90}) == &col, "HitTransparent 穿到父级");
    Check(tree.HitTest({10, 130}) == &col, "禁用控件不命中");
    Check(tree.HitTest({500, 10}) == nullptr, "窗口外不命中");

    g_log.clear();
    tree.MouseMove({10, 10}, 0);
    tree.MouseMove({12, 12}, 0);
    tree.MouseMove({10, 50}, 0);
    Check(Joined() == "a:enter,a:leave,b:enter" && b.Hovered() && !a.Hovered(), "悬停进出只发一次");
    Check(std::fabs(b.last_local.y - 10) < 0.01f, "OnMouseMove 本地坐标");

    // 按下捕获：拖出 b 仍发给 b；抬起后重判悬停
    g_log.clear();
    tree.MouseDown({10, 50}, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseMove({10, 10}, rt::kMouseLeft);
    Check(tree.Captured() == &b && tree.Hovered() == &b && b.last_local.y < 0, "捕获期间移动仍归按下者（本地坐标可为负）");
    tree.MouseUp({10, 10}, 0, rt::kMouseLeft);
    Check(Joined() == "b:focus,b:down,b:up,b:leave,a:enter" && tree.Captured() == nullptr && tree.Hovered() == &a,
          "抬起：先 up 再按位置重判悬停");
    Check(tree.Focused() == &b && b.HasFocus() && !b.FocusVisible(), "鼠标点击聚焦，focus-visible 为假");

    // 点不可聚焦处清焦点
    g_log.clear();
    tree.MouseDown({10, 90}, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseUp({10, 90}, 0, rt::kMouseLeft);
    Check(tree.Focused() == nullptr && g_log.size() >= 1 && g_log[0] == "b:blur", "点到不可聚焦处清除焦点");

    // 键盘：Tab / Shift+Tab 循环，按键先给焦点控件
    tree.KeyDown(0x09);
    Check(tree.Focused() == &a && a.FocusVisible(), "Tab 从头开始、focus-visible 为真");
    tree.KeyDown(0x09);
    Check(tree.Focused() == &b, "Tab 下一个");
    tree.KeyDown(0x09);
    Check(tree.Focused() == &a, "Tab 循环回首个");
    tree.KeyDown(0x09, true);
    Check(tree.Focused() == &b, "Shift+Tab 上一个（循环）");
    g_log.clear();
    Check(tree.KeyDown('A') && !tree.KeyDown('B') && Joined() == "b:key,b:key", "按键先给焦点控件，未处理返回 false");
    Check(tree.Char(L'x') && g_log.back() == "b:char", "字符给焦点控件");
    b.Visible(false);
    tree.Layout();
    g_log.clear();
    Check(!tree.KeyDown('A') && g_log.empty(), "焦点链不可用（隐藏）时不派发按键");
    b.Visible(true);
    tree.Layout();
    int focus_events = 0;
    a.OnFocused([&](bool) { ++focus_events; });
    a.Focus();
    b.Focus();
    Check(focus_events == 2 && tree.Focused() == &b, "OnFocused 获得 / 失去都发");
    tree.LostFocus();
    Check(tree.Focused() == nullptr, "窗口失焦清焦点");
    tree.GainedFocus();
    Check(tree.Focused() == &b, "窗口回焦恢复焦点");
    b.Blur();
    Check(tree.Focused() == nullptr, "Blur 清焦点");

    // 滚轮冒泡、右键菜单沿祖先链
    g_log.clear();
    root.wheel = true;
    Check(tree.Wheel({10, 10}, 1.0f) && Joined().rfind("a:wheel,panel:wheel", 0) == 0, "滚轮从叶子冒泡到处理者（之后按指针刷新悬停）");
    a.wheel = true;
    g_log.clear();
    tree.Wheel({10, 10}, 1.0f);
    Check(Joined() == "a:wheel", "叶子处理后不再冒泡");
    g_log.clear();
    root.menu = true;
    tree.MouseDown({10, 10}, rt::kMouseRight, rt::kMouseRight);
    tree.MouseUp({10, 10}, 0, rt::kMouseRight);
    {
        const std::string j = Joined(), tail = "a:down,a:up,a:menu,panel:menu";
        Check(j.size() >= tail.size() && j.compare(j.size() - tail.size(), tail.size(), tail) == 0 && j.find("a:focus") == 0,
              "右键：先聚焦，抬起后菜单沿祖先链直到处理");
    }
    g_log.clear();
    tree.MouseDown({10, 10}, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseUp({10, 10}, 0, rt::kMouseLeft);
    Check(Joined().find("menu") == std::string::npos, "左键不弹菜单");
    // 双击：按 Win32 序列代替第二次按下
    g_log.clear();
    tree.MouseDoubleClick({10, 10}, rt::kMouseLeft);
    tree.MouseUp({10, 10}, 0, rt::kMouseLeft);
    Check(Joined() == "a:down,a:dbl,a:up" && a.dbl == 1, "双击：down → dbl → up");

    // 删除正在悬停 / 聚焦 / 捕获 / 动画的子树：宿主指针清空，不崩
    a.frame_limit = 100;
    a.StartAnim();
    a.Focus();
    tree.MouseMove({10, 10}, 0);
    tree.MouseDown({10, 10}, rt::kMouseLeft, rt::kMouseLeft);
    Check(tree.Hovered() == &a && tree.Captured() == &a && tree.Focused() == &a && tree.Animating(), "删除前：a 悬停 / 捕获 / 聚焦 / 动画");
    col.Remove(a);
    Check(tree.Hovered() == nullptr && tree.Captured() == nullptr && tree.Focused() == nullptr && !tree.Animating(),
          "Remove 后宿主不留悬垂指针");
    tree.MouseUp({10, 10}, 0, rt::kMouseLeft);
    tree.Tick(0.016f);
    tree.Layout();
    Check(tree.HitTest({10, 10}) == &b, "删除后重排：b 上移到顶");
    col.Clear();
    Check(col.ChildCount() == 0 && tree.Hovered() == nullptr, "Clear 清空并清宿主状态");
}

void ClockAndDirtyTests() {
    rt::Tree tree;
    auto& col = tree.EmplaceRoot<rt::Column>();
    auto& a = col.Add<Box>("a", rt::Size{100, 20});
    auto& b = col.Add<Box>("b", rt::Size{100, 20});
    tree.SetClientSize({400, 300});
    tree.Layout();
    Check(tree.FullDirty(), "首帧整窗脏");
    auto d = tree.TakeDirty();
    Check(d.size() == 1 && RectIs(d[0], 0, 0, 400, 300) && !tree.HasDirty(), "TakeDirty 取走整窗");
    a.Poke();
    d = tree.TakeDirty();
    const rt::Rect ad = a.Dirty();
    Check(d.size() == 1 && RectIs(d[0], ad.x < 0 ? 0 : ad.x, ad.y < 0 ? 0 : ad.y, d[0].w, d[0].h) &&
              std::fabs(ad.w - (a.AbsoluteBounds().w + 2 * rt::kDirtyPadDip)) < 0.01f,
          "Invalidate：控件矩形外扩 kDirtyPadDip（裁到客户区）");
    a.Poke();
    a.Poke();
    d = tree.TakeDirty();
    Check(d.size() == 1, "重复脏区去重");
    a.Poke();
    b.Poke();   // b 外扩 32 后包含 a 的块：替换为一块
    d = tree.TakeDirty();
    Check(d.size() == 1 && d[0].y <= a.Dirty().y + 32 && d[0].Bottom() >= b.AbsoluteBounds().Bottom(), "被包含的脏区并入大块");
    b.SetBounds({0, 0, 0, 0});
    a.Grow(1);
    Check(tree.FullDirty() && tree.NeedsLayout(), "影响布局的属性 → 重排 + 整窗脏");
    tree.Layout();
    tree.TakeDirty();
    // 超过 kMaxDirtyRects 合并为外接矩形
    auto& wide = tree.EmplaceRoot<rt::Panel>();
    std::vector<Box*> many;
    for (size_t i = 0; i < rt::kMaxDirtyRects + 3; ++i) {
        Box& x = wide.Add<Box>("m", rt::Size{10, 10});
        x.SetBounds({static_cast<float>(i) * 30.0f, 100, 10, 10});
        many.push_back(&x);
    }
    tree.Layout();
    tree.TakeDirty();
    for (Box* x : many) x->Poke();
    d = tree.TakeDirty();
    Check(d.size() <= rt::kMaxDirtyRects && d.size() >= 1, "脏区超上限时合并");

    // 动画时钟（显式打开动效：测试机的系统动画设置不影响结果）
    rt::Theme moving = tree.GetTheme();
    moving.motion_scale = 1.0f;
    tree.SetTheme(moving);
    auto& col2 = tree.EmplaceRoot<rt::Column>();
    auto& anim = col2.Add<Box>("n", rt::Size{10, 10});
    tree.Layout();
    anim.frame_limit = 3;
    anim.StartAnim();
    anim.StartAnim();   // 重复登记只算一次
    Check(tree.AnimationCount() == 1 && anim.Listed(), "Animate 登记（去重）");
    int ticks = 0;
    while (tree.Tick(0.016f) && ticks < 10) ++ticks;
    Check(anim.frames == 3 && !tree.Animating() && !anim.Listed(), "OnAnimate 返回 false 后摘除");
    Check(anim.eased > 0.1f && anim.eased < 1.0f, "EaseTo 逐帧逼近");
    // 隐藏：动画暂停不推进、不请求重画，窗口空闲；重新显示后接着走
    {
        auto& hidden = col2.Add<Box>("h", rt::Size{10, 10});
        tree.Layout();
        tree.TakeDirty();
        hidden.frame_limit = 1000;
        hidden.StartAnim();
        col2.Visible(false);
        tree.TakeDirty();
        const int before = hidden.frames;
        const bool idle = !tree.Tick(0.016f);
        Check(idle && hidden.frames == before && hidden.Listed(), "隐藏子树：动画暂停（窗口空闲，仍算已登记）");
        hidden.Poke();
        Check(!tree.HasDirty(), "隐藏子树：Invalidate 不请求重画");
        col2.Visible(true);
        tree.Tick(0.016f);
        Check(hidden.frames == before + 1 && tree.Animating(), "重新显示：动画接着推进");
        hidden.frame_limit = hidden.frames;
        tree.Tick(0.016f);
    }
    rt::Theme still = tree.GetTheme();
    still.motion_scale = 0.0f;
    tree.SetTheme(still);
    anim.frames = 0;
    anim.frame_limit = 1;
    anim.StartAnim();
    tree.Tick(0.016f);
    Check(anim.eased == 1.0f, "motion_scale 0：EaseTo 直接到位");
}

void TreePaintTests() {
    Canvas cv;
    if (!cv.Init(200, 120)) {
        Check(false, "控件树绘制：设备");
        return;
    }
    rt::Painter p;
    rt::Tree tree;
    auto& root = tree.EmplaceRoot<rt::Panel>();
    root.Background({0, 0, 1, 1});
    auto& card = root.Add<rt::Panel>();
    card.SetBounds({20, 20, 100, 60});
    card.Card({0, 1, 0, 1}, {0, 0, 0, 0}, 0);
    card.Clip(true);
    auto& over = card.Add<Box>("o", rt::Size{200, 20});
    over.SetBounds({50, 10, 200, 20});
    over.fill = {1, 0, 0, 1};
    tree.SetClientSize({200, 120});
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { tree.Paint(g); }, p), "帧 控件树");
    Check(Near(cv.At(5, 5).b, 1) && Near(cv.At(30, 70).g, 1) && Near(cv.At(80, 35).r, 1), "绘制顺序：背景 → 卡片 → 子级");
    Check(Near(cv.At(150, 35).b, 1), "Clip：子级超出卡片的部分被裁掉");
    over.Visible(false);
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { tree.Paint(g); }, p), "帧 隐藏子级");
    Check(Near(cv.At(80, 35).g, 1), "隐藏子级不画");
    // 只画与 clip 相交的子树
    over.Visible(true);
    const int before = over.draws;
    Check(cv.Frame(1.0f, [&](rt::Painter& g) {
        g.PushClip({150, 100, 20, 10}, false);
        tree.Paint(g, {150, 100, 20, 10});
        g.PopClip();
    }, p), "帧 局部重绘");
    Check(over.draws == before && cv.At(80, 35).a == 0.0f && Near(cv.At(160, 105).b, 1), "局部重绘：不相交子树不画");
    Check(cv.Frame(1.0f, [&](rt::Painter& g) { tree.Paint(g); }, p) && over.draws == before + 1, "整帧重绘子级照画");
}

}  // namespace

// 覆盖进出回调但不调基类：标志仍由树维护。
struct Bare : rt::ControlOf<Bare> {
    int clicks = 0;
    bool saw_pressed = false;
    rt::Size Measure(rt::Size, const rt::Theme&) override { return {50, 20}; }
    void Draw(rt::Painter&, const rt::Theme&) override {}
    void OnMouseEnter() override {}
    void OnMouseLeave() override {}
    void OnMouseDown(rt::Point, uint32_t) override { saw_pressed = pressed_; }
    void OnMouseUp(rt::Point, uint32_t) override { if (hovered_) ++clicks; }
    bool H() const { return hovered_; }
    bool P() const { return pressed_; }
};

void FlagTests() {
    rt::Tree tree;
    auto& row = tree.EmplaceRoot<rt::Row>();
    auto& x = row.Add<Bare>();
    row.Add<Bare>();
    tree.SetClientSize({200, 40});
    tree.Layout();
    tree.MouseMove({10, 10}, 0);
    Check(x.H() && !x.P(), "树维护 hovered_（子类不调基类）");
    tree.MouseDown({10, 10}, rt::kMouseLeft, rt::kMouseLeft);
    Check(x.saw_pressed && x.P(), "按下时 pressed_ 已置位");
    tree.MouseMove({120, 10}, rt::kMouseLeft);
    Check(!x.H() && x.P(), "捕获中移出：hovered_ 假、仍 pressed_");
    tree.MouseMove({12, 10}, rt::kMouseLeft);
    Check(x.H(), "捕获中移回：hovered_ 真");
    tree.MouseUp({12, 10}, 0, rt::kMouseLeft);
    Check(x.clicks == 1 && !x.P() && x.H(), "在内松开算一次点击");
    tree.MouseDown({10, 10}, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseMove({120, 10}, rt::kMouseLeft);
    tree.MouseUp({120, 10}, 0, rt::kMouseLeft);
    Check(x.clicks == 1 && !x.H() && !x.P(), "移出后松开不算点击，悬停转给邻居");
}

// ---- ScrollViewer：滚轮、钳制、命中映射、焦点滚入、拇指拖动、橡皮筋回弹 ----
void Settle(rt::Tree& tree, int frames = 240) {
    for (int i = 0; i < frames && tree.Animating(); ++i) tree.Tick(1.0f / 60.0f);
}

void ScrollTests() {
    rt::Tree tree;
    rt::Theme th = tree.GetTheme();
    th.motion_scale = 1.0f;
    tree.SetTheme(th);
    auto& sv = tree.EmplaceRoot<rt::ScrollViewer>();
    auto& col = sv.Add<rt::Column>();
    std::vector<Box*> rows;
    for (int i = 0; i < 20; ++i) {
        auto& b = col.Add<Box>("r" + std::to_string(i), rt::Size{100, 30});
        b.focusable = (i == 0 || i == 17);
        rows.push_back(&b);
    }
    tree.SetClientSize({200, 200});
    tree.Layout();
    Check(Near(sv.ContentHeight(), 600, 0.5f) && Near(sv.OffsetY(), 0), "内容高 600，初始偏移 0");
    Check(tree.HitTest({50, 45}) == rows[1], "未滚动：y45 命中第 2 行");
    tree.Wheel({50, 100}, -1.0f);
    Settle(tree);
    Check(Near(sv.OffsetY(), 48, 0.6f), "滚轮一格 = 48 DIP（弹簧到位）");
    Check(tree.HitTest({50, 45}) == rows[3] && Near(rows[3]->AbsoluteBounds().y, 42, 0.6f), "滚动后命中与绝对坐标随偏移");
    sv.ScrollToY(5000, false);
    tree.Layout();
    Check(Near(sv.OffsetY(), 400, 0.5f), "ScrollToY 钳到最大 400");
    sv.ScrollToY(0, false);
    tree.Layout();
    // 顶端继续上滚：橡皮筋越界后弹回 0
    tree.Wheel({50, 100}, 2.0f);
    float overshoot = 0.0f;
    for (int i = 0; i < 6; ++i) {
        tree.Tick(1.0f / 60.0f);
        overshoot = (std::min)(overshoot, sv.OffsetY());
    }
    Settle(tree);
    Check(Near(sv.OffsetY(), 0, 0.6f) && overshoot <= 0.0f, "顶端继续滚轮：停在 0（滚轮不进橡皮筋区）");
    // Tab 切焦点到第 18 行：自动滚入视野
    tree.KeyDown(VK_TAB);   // r0
    tree.KeyDown(VK_TAB);   // r17
    Settle(tree);
    tree.Layout();
    const rt::Rect fb = rows[17]->AbsoluteBounds();
    Check(tree.Focused() == rows[17] && fb.y >= -0.5f && fb.Bottom() <= 200.5f, "键盘焦点自动滚入视野");
    // 拇指拖动：右缘按下拖 50 → 内容按比例滚动
    sv.ScrollToY(0, false);
    tree.Layout();
    tree.MouseMove({196, 20}, 0);
    Settle(tree);
    tree.MouseDown({196, 20}, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseMove({196, 70}, rt::kMouseLeft);
    tree.MouseUp({196, 70}, 0, rt::kMouseLeft);
    Settle(tree);
    tree.Layout();
    std::printf("thumb drag offset %.1f\n", sv.OffsetY());
    Check(sv.OffsetY() > 100.0f && sv.OffsetY() < 200.0f, "拇指拖 50 DIP ≈ 内容 50×(400/133) ≈ 150");
}

// 嵌套：Column[头部 50, ScrollViewer.Grow()] —— 视口应取剩余高度，内容超出时可滚。
void NestedScrollTests() {
    rt::Tree tree;
    auto& col = tree.EmplaceRoot<rt::Column>();
    col.Add<Box>("head", rt::Size{100, 50});
    auto& sv = col.Add<rt::ScrollViewer>();
    sv.Grow();
    auto& list = sv.Add<rt::Column>();
    for (int i = 0; i < 20; ++i) list.Add<Box>("n" + std::to_string(i), rt::Size{100, 30});
    tree.SetClientSize({300, 200});
    tree.Layout();
    const rt::Rect b = sv.AbsoluteBounds();
    std::printf("nested sv: %.1f %.1f %.1f %.1f content %.1f\n", b.x, b.y, b.w, b.h, sv.ContentHeight());
    Check(RectIs(b, 0, 50, 300, 150, 0.5f) && Near(sv.ContentHeight(), 600, 0.5f), "Grow 的 ScrollViewer 取剩余高度");
    tree.SetClientSize({300, 720});
    tree.Layout();
    Check(Near(list.AbsoluteBounds().h, 600, 0.5f), "默认保留内容自然高度");
    sv.FillViewport();
    tree.Layout();
    Check(Near(list.AbsoluteBounds().h, 670, 0.5f), "FillViewport 将单个面板撑满剩余空间");
    tree.SetClientSize({300, 200});
    tree.Layout();
    Check(Near(list.AbsoluteBounds().h, 600, 0.5f), "缩小视口后仍保留完整内容");
    tree.Wheel({50, 120}, -1.0f);
    Settle(tree);
    Check(sv.OffsetY() > 40.0f, "嵌套视口滚轮可滚");
    // 系统关闭动效（motion_scale 0）：一帧内吸附到位，内容与脏区同步
    rt::Theme still = tree.GetTheme();
    still.motion_scale = 0.0f;
    tree.SetTheme(still);
    tree.Layout();
    tree.TakeDirty();
    const float y0 = sv.OffsetY();
    auto* first = static_cast<Box*>(&list.Child(0));
    const float top0 = first->AbsoluteBounds().y;
    tree.Wheel({50, 120}, -1.0f);
    tree.Tick(1.0f / 60.0f);
    tree.Layout();
    Check(Near(sv.OffsetY(), y0 + 48, 0.6f) && Near(first->AbsoluteBounds().y, top0 - 48, 0.6f) && tree.HasDirty(),
          "动效关闭：滚轮一帧到位，内容移动并请求重绘");
    tree.MouseMove({50, 60}, 0);
    rt::Control* before = tree.Hovered();
    tree.Wheel({50, 60}, -1.0f);
    tree.Tick(1.0f / 60.0f);
    Check(tree.Hovered() && tree.Hovered() != before && tree.Hovered() == tree.HitTest({50, 60}), "滚动后静止指针下的悬停随内容更新");
}

// ---- 拖放路由（无窗口）----
struct DropZone : rt::ControlOf<DropZone> {
    std::vector<std::string>* log;
    std::vector<std::wstring> got;
    explicit DropZone(std::vector<std::string>* l) : log(l) {}
    rt::Size Measure(rt::Size, const rt::Theme&) override { return {100, 50}; }
    void Draw(rt::Painter&, const rt::Theme&) override {}
    bool AcceptsFileDrop() const noexcept override { return true; }
    std::vector<std::wstring> FilterFileDrop(std::vector<std::wstring> paths) const override {
        std::vector<std::wstring> ok;
        for (auto& p : paths) {
            if (p.size() >= 4 && _wcsicmp(p.c_str() + p.size() - 4, L".pdf") == 0) ok.push_back(p);
        }
        return ok;
    }
    void OnFileDrag(bool over) override { log->push_back(over ? "drag:1" : "drag:0"); }
    void OnFileDrop(std::vector<std::wstring> paths) override {
        log->push_back("drop:" + std::to_string(paths.size()));
        got = std::move(paths);
    }
    bool AcceptsTextDrop() const noexcept override { return true; }
    void OnTextDrop(std::wstring_view text, rt::Point) override { got.assign(1, std::wstring(text)); log->push_back("text"); }
};

void DropTests() {
    std::vector<std::string> log;
    rt::Tree tree;
    auto& col = tree.EmplaceRoot<rt::Column>();
    auto& zone = col.Add<DropZone>(&log);
    auto& child = col.Add<Box>("plain", rt::Size{100, 50});
    (void)child;
    tree.SetClientSize({200, 200});
    tree.Layout();
    Check(!tree.FileDragOver({10, 10}, {L"C:\\a.txt"}) && log.empty(), "过滤后为空：不接受、不进悬停态");
    Check(tree.FileDragOver({10, 10}, {L"C:\\a.txt", L"C:\\b.PDF"}) && tree.FileDragTarget() == &zone, "含 PDF：接受");
    Check(!tree.FileDragOver({10, 80}, {L"C:\\b.pdf"}), "移出接收区：不接受");
    tree.FileDragOver({10, 10}, {L"C:\\b.pdf"});
    Check(tree.FileDrop({10, 10}, {L"C:\\a.txt", L"C:\\b.pdf"}) && zone.got.size() == 1 && zone.got[0] == L"C:\\b.pdf",
          "松手只投递过滤后的路径");
    std::string j;
    for (auto& e : log) j += (j.empty() ? "" : ",") + e;
    Check(j == "drag:1,drag:0,drag:1,drag:0,drop:1", "悬停进出与投递顺序（先复位再投递）");
    Check(tree.TextDragOver({10, 10}) && !tree.TextDragOver({10, 80}) && tree.TextDrop({10, 10}, L"你好") && zone.got[0] == L"你好",
          "文本拖放沿祖先找接收者");
}

// 找主线程上可见的系统对话框（#32770）并按下按钮。
struct DlgFind {
    HWND owner;
    HWND dlg;
};
BOOL CALLBACK FindDlg(HWND h, LPARAM lp) {
    auto* f = reinterpret_cast<DlgFind*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || h == f->owner) return TRUE;
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    if (IsWindowVisible(h) && std::wcscmp(cls, L"#32770") == 0) {
        f->dlg = h;
        return FALSE;
    }
    return TRUE;
}
BOOL CALLBACK ListOwn(HWND h, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    std::printf("  own window cls=%ls vis=%d\n", cls, IsWindowVisible(h) ? 1 : 0);
    return TRUE;
}
DWORD g_main_thread = 0;
void PressDialogButton(HWND owner, int id, std::atomic<bool>* found) {
    for (int i = 0; i < 80; ++i) {
        Sleep(150);
        DlgFind f{owner, nullptr};
        EnumWindows(FindDlg, reinterpret_cast<LPARAM>(&f));
        if (!f.dlg) {
            if (i == 79) EnumWindows(ListOwn, 0);
            continue;
        }
        *found = GetWindow(f.dlg, GW_OWNER) == owner;
        std::printf("dialog found, owner ok %d\n", *found ? 1 : 0);
        Sleep(400);
        PostMessageW(f.dlg, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0);
        Sleep(500);
        DlgFind again{owner, nullptr};
        EnumWindows(FindDlg, reinterpret_cast<LPARAM>(&again));
        if (again.dlg) {   // 没关掉：再发 Esc 兜底，避免测试挂住
            std::printf("dialog still open after button %d\n", id);
            PostMessageW(again.dlg, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
        }
        return;
    }
    std::printf("dialog not found\n");
}

void PlatformTests(rt::Window& win, DropZone& zone) {
    HWND hwnd = static_cast<HWND>(win.NativeHandle());
    // 系统对话框需要无人值守地按按钮：装了第三方替换（如 pulse 在独立进程弹选择器）时进程内找不到 #32770。
    // 默认跳过，LG_RT_DIALOG_TEST=1 时才跑。
    if (GetEnvironmentVariableW(L"LG_RT_DIALOG_TEST", nullptr, 0) > 0) {
    // 系统对话框：模态归属本窗口；取消返回空，保存返回带默认扩展名的完整路径
    std::atomic<bool> found{false};
    std::thread cancel(PressDialogButton, hwnd, IDCANCEL, &found);
    const auto picked = rt::dialogs::PickFile(win, L"PDF 文档|*.pdf|全部|*.*");
    cancel.join();
    Check(found && !picked, "PickFile：模态归属窗口，取消返回空");
    found = false;
    const std::wstring name = L"lg-rt-test-" + std::to_wstring(GetTickCount());
    std::thread save(PressDialogButton, hwnd, IDOK, &found);
    const auto saved_path = rt::dialogs::SaveFile(win, name, L"PDF 文档|*.pdf");
    save.join();
    const bool ends = saved_path && saved_path->size() > name.size() + 4 &&
                      saved_path->compare(saved_path->size() - name.size() - 4, std::wstring::npos, name + L".pdf") == 0;
    Check(found && ends, "SaveFile：确定后返回 默认名 + .pdf 的完整路径");
    if (saved_path) std::printf("save path len %zu\n", saved_path->size());
    } else {
        std::printf("dialogs: skipped (set LG_RT_DIALOG_TEST=1)\n");
    }
    // 剪贴板：保存用户原文本，测完还原
    const bool had_text = rt::clipboard::HasText();
    const std::wstring saved = rt::clipboard::Text();
    Check(rt::clipboard::Text(L"液态玻璃 ✓ clipboard") && rt::clipboard::Text() == L"液态玻璃 ✓ clipboard", "剪贴板文本往返（含中文）");
    const std::vector<std::wstring> files{L"C:\\Docs\\报告.pdf", L"C:\\Docs\\notes.txt"};
    Check(rt::clipboard::Files(files) && rt::clipboard::Files() == files, "剪贴板文件列表往返");
    // OLE 拖放：用剪贴板上的 CF_HDROP 数据对象直接驱动窗口的 IDropTarget
    auto* target = static_cast<IDropTarget*>(win.NativeDropTarget());
    IDataObject* data = nullptr;
    Check(target && SUCCEEDED(OleGetClipboard(&data)) && data, "窗口已注册 IDropTarget");
    if (target && data) {
        const rt::Rect zb = zone.AbsoluteBounds();
        POINT pt{static_cast<LONG>((zb.x + 10) * win.Scale()), static_cast<LONG>((zb.y + 10) * win.Scale())};
        ClientToScreen(hwnd, &pt);
        DWORD effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
        target->DragEnter(data, MK_LBUTTON, {pt.x, pt.y}, &effect);
        Check(effect == DROPEFFECT_COPY && win.FileDragTarget() == &zone, "OLE DragEnter：接收区给出复制光标");
        POINT out{static_cast<LONG>(5 * win.Scale()), static_cast<LONG>(190 * win.Scale())};
        ClientToScreen(hwnd, &out);
        effect = DROPEFFECT_COPY;
        target->DragOver(MK_LBUTTON, {out.x, out.y}, &effect);
        Check(effect == DROPEFFECT_NONE && win.FileDragTarget() == nullptr, "OLE DragOver 移出：禁止光标");
        effect = DROPEFFECT_COPY;
        target->DragOver(MK_LBUTTON, {pt.x, pt.y}, &effect);
        effect = DROPEFFECT_COPY;
        target->Drop(data, MK_LBUTTON, {pt.x, pt.y}, &effect);
        Check(effect == DROPEFFECT_COPY && zone.got.size() == 1 && zone.got[0] == L"C:\\Docs\\报告.pdf", "OLE Drop：接收区收到过滤后的路径");
        data->Release();
    }
    const unsigned char px[8] = {0, 0, 255, 255, 255, 0, 0, 128};
    Check(rt::clipboard::Image(std::as_bytes(std::span(px)), 2, 1) && rt::clipboard::HasImage(), "剪贴板写 BGRA 位图");
    if (had_text) rt::clipboard::Text(saved);
    else if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        CloseClipboard();
    }
}

// ---- 真窗口：合成交换链出帧、局部呈现、设备丢失重建、非客户区命中、空闲零帧、关闭 ----
void PumpFor(int ms) {
    const DWORD end = GetTickCount() + static_cast<DWORD>(ms);
    while (GetTickCount() < end) {
        rt::App::PumpOnce(false);
        Sleep(5);
    }
}

// ---- 文本编辑（无窗口：Tree 直接喂键 / 字符 / IME 回调）----

// 线程键盘状态：TextBox 用 GetKeyState 读 Ctrl / Shift，测试用 SetKeyboardState 模拟按住。
void HoldKeys(bool ctrl, bool shift) {
    BYTE ks[256]{};
    GetKeyboardState(ks);
    ks[VK_CONTROL] = ks[VK_LCONTROL] = ctrl ? 0x80 : 0;
    ks[VK_SHIFT] = ks[VK_LSHIFT] = shift ? 0x80 : 0;
    SetKeyboardState(ks);
}

void Chord(rt::Tree& tree, uint32_t vk, bool ctrl, bool shift = false) {
    HoldKeys(ctrl, shift);
    tree.KeyDown(vk, shift);
    HoldKeys(false, false);
}

// IME 回调在 Control 里是 protected（只给宿主调）：测试用派生类把它们公开出来扮演窗口。
struct ImeBox : rt::TextBox {
    using rt::TextBox::TextBox;
    using rt::TextBox::ImeCaret;
    using rt::TextBox::OnImeCompose;
    using rt::TextBox::OnImeCommit;
    using rt::TextBox::OnImeEnd;
    using rt::TextBox::ImeInline;
};

struct MenuTree : rt::Tree {
    std::vector<rt::PopupMenuItem> shown;
    int pick = 0;
    int calls = 0;
    int HostPopupMenu(std::span<const rt::PopupMenuItem> items, rt::Point, int) override {
        ++calls;
        shown.assign(items.begin(), items.end());
        for (const auto& it : items) {
            if (it.id == pick) return it.enabled ? pick : 0;   // 灰项点不中
        }
        return 0;
    }
    int ime_syncs = 0;
    void HostImeCaretChanged() override { ++ime_syncs; }
};

// 窗口默认暗色，玻璃页可以单独切换为浅色。用实际字形验证两种方向及重新启用。
void DisabledParagraphInkTests() {
    Canvas cv;
    if (!cv.Init(180, 48)) {
        Check(false, "禁用文字绘制设备");
        return;
    }
    rt::Painter painter;
    rt::Tree tree;
    auto& field = tree.EmplaceRoot<rt::TextBox>();
    field.WordWrap(false).Chrome(false).Text(L"888888");
    tree.SetClientSize({180, 48});
    for (const bool dark : {false, true}) {
        const float bg = dark ? 0.0f : 1.0f;
        const float ink = 1.0f - bg;
        field.Foreground({ink, ink, ink, 1}).TextBackdrop({bg, bg, bg, 1});
        float dim = 0;
        for (const bool enabled : {false, true}) {
            field.Enabled(enabled);
            Check(cv.Frame(1, [&](rt::Painter& p) {
                p.FillRect({0, 0, 180, 48}, {bg, bg, bg, 1});
                tree.Paint(p);
            }, painter), "禁用与重新启用文字帧");
            float peak = 0;
            for (UINT y = 0; y < cv.h; ++y)
                for (UINT x = 0; x < cv.w; ++x)
                    peak = (std::max)(peak, std::abs(cv.At(x, y).r - bg));
            if (!enabled) {
                dim = peak;
                Check(dim > 0.36f, "禁用文字在局部明暗背景上仍可读");
            } else {
                Check(peak > dim + 0.12f, "重新启用时恢复文字对比度");
            }
        }
    }
}

void TextBoxTests() {
    MenuTree tree;
    auto& col = tree.EmplaceRoot<rt::Column>();
    auto& tb = col.Add<ImeBox>();
    auto& ro = col.Add<ImeBox>(L"只读内容");
    ro.ReadOnly(true);
    tree.SetClientSize({300, 200});
    tree.Layout();
    Check(tb.AbsoluteBounds().h >= 24.0f && tb.AbsoluteBounds().w > 200.0f, "TextBox 按主题输入框高度排版");
    tree.HostSetFocus(&tb);
    Check(tb.HasFocus() && tree.ime_syncs >= 1, "聚焦 TextBox 并通知宿主同步候选窗");

    tree.Char(L'a');
    tree.Char(L'b');
    tree.Char(L'c');
    Check(tb.Text() == L"abc" && tb.SelectionStart() == 3 && !tb.HasSelection(), "WM_CHAR 逐字插入，插入符随行");
    Chord(tree, VK_LEFT, false, true);
    Check(tb.SelectionStart() == 2 && tb.SelectionEnd() == 3, "Shift+← 扩展选区");
    Chord(tree, VK_HOME, false);
    tree.Char(L'>');
    Check(tb.Text() == L">abc" && tb.SelectionStart() == 1, "Home 回行首后插入");
    Chord(tree, VK_BACK, false);
    Chord(tree, VK_END, false);
    Check(tb.Text() == L"abc" && tb.SelectionStart() == 3, "Backspace 删除、End 到行尾");
    Chord(tree, 'Z', true);
    Check(tb.Text() == L">abc", "Ctrl+Z 撤销删除");
    Chord(tree, 'Y', true);
    Check(tb.Text() == L"abc", "Ctrl+Y 重做");

    // 全选 / 复制 / 替换输入 / 粘贴
    Chord(tree, 'A', true);
    Check(tb.SelectionStart() == 0 && tb.SelectionEnd() == 3, "Ctrl+A 全选");
    Chord(tree, 'C', true);
    Check(rt::clipboard::Text() == L"abc", "Ctrl+C 写入剪贴板");
    tree.Char(L'x');
    Check(tb.Text() == L"x" && tb.SelectionStart() == 1, "选区上输入即替换");
    rt::clipboard::Text(L"粘贴🙂");
    Chord(tree, 'V', true);
    Check(tb.Text() == L"x粘贴🙂" && tb.SelectionStart() == tb.Text().size(), "Ctrl+V 粘贴（含代理对）");
    Chord(tree, VK_LEFT, false);
    Check(tb.SelectionStart() == tb.Text().size() - 2, "← 跨代理对整体移动");
    Chord(tree, VK_END, false);

    // IME 行内组字：拼音不入正文，WM_CHAR 被挡，提交后一次写入，可整体撤销
    const std::wstring before = tb.Text();
    bool composing_event = false;
    tb.OnComposingChanged([&](bool v) { composing_event = v; });
    tb.OnImeCompose(L"ni", 2, std::string("\0\0", 2));
    Check(tb.Composing() && composing_event && tb.Text() == before, "组字中：拼音只在预编辑层");
    Check(!tree.Char(L'n') && tb.Text() == before, "组字中 OnChar 不写入拉丁字母");
    rt::Point ip{};
    float ih = 0;
    Check(tb.ImeCaret(ip, ih) && ip.x > tb.AbsoluteBounds().x + 20.0f && ih > 8.0f, "ImeCaret 跟到预编辑串末尾");
    tb.OnImeCompose(L"你好", 2, std::string("\1\1", 2));
    tb.OnImeCommit(L"你好");
    Check(tb.Text() == before + L"你好" && !tb.Composing() && !composing_event, "提交：一次写入并结束组字");
    Chord(tree, 'Z', true);
    Check(tb.Text() == before, "IME 提交整体撤销");
    tb.OnImeCompose(L"zh", 2, std::string("\0\0", 2));
    tb.OnImeEnd();
    Check(tb.Text() == before && !tb.Composing(), "取消组字：正文不变");

    // 右键菜单：剪切 / 复制 / 粘贴 / 分隔 / 全选；右键落在选区内保留选区
    Chord(tree, 'A', true);
    tree.pick = 1;   // 剪切
    const rt::Rect b = tb.AbsoluteBounds();
    const rt::Point at{b.x + 12, b.y + b.h * 0.5f};
    tree.MouseDown(at, rt::kMouseRight, rt::kMouseRight);
    tree.MouseUp(at, 0, rt::kMouseRight);
    Check(tree.calls == 1 && tree.shown.size() == 5 && tree.shown[3].label.empty() && tree.shown[0].shortcut == L"Ctrl+X",
          "右键弹出编辑菜单（5 项含分隔）");
    Check(tree.shown[0].enabled && tree.shown[1].enabled && tree.shown[2].enabled && tree.shown[4].enabled, "有选区：剪切 / 复制可用");
    Check(tb.Text().empty() && rt::clipboard::Text() == before, "菜单剪切：选区进剪贴板");
    tree.pick = 3;   // 粘贴
    tree.MouseDown(at, rt::kMouseRight, rt::kMouseRight);
    tree.MouseUp(at, 0, rt::kMouseRight);
    Check(tb.Text() == before && !tree.shown[0].enabled && !tree.shown[4].enabled, "菜单粘贴；无选区时剪切置灰");

    // 只读：菜单里剪切 / 粘贴置灰，输入无效，IME 不行内
    tree.HostSetFocus(&ro);
    ro.SelectAll();
    tree.Char(L'q');
    Check(ro.Text() == L"只读内容" && !ro.ImeInline(), "只读框：字符不写入、不行内组字");
    tree.pick = 0;
    tree.MouseDown({ro.AbsoluteBounds().x + 10, ro.AbsoluteBounds().y + 10}, rt::kMouseRight, rt::kMouseRight);
    tree.MouseUp({ro.AbsoluteBounds().x + 10, ro.AbsoluteBounds().y + 10}, 0, rt::kMouseRight);
    Check(tree.shown.size() == 5 && !tree.shown[0].enabled && tree.shown[1].enabled && !tree.shown[2].enabled, "只读：剪切 / 粘贴置灰，复制可用");

    // 密码框：不行内也不允许 IME，复制禁用
    auto& pw = col.Add<ImeBox>();
    pw.Password(true);
    tree.Layout();
    tree.HostSetFocus(&pw);
    tree.Char(L'p');
    tree.Char(L'w');
    Check(pw.Text() == L"pw" && !pw.ImeEnabled(), "密码框输入且关闭输入法");
}

// ---- IME（真窗口：IMM32 上下文、候选窗位置、WM_* 路由）----
void ImeWindowTests() {
    rt::WindowOptions o;
    o.title = L"lg ime test";
    o.width = 360;
    o.height = 160;
    o.caption = false;
    rt::Window win(o);
    auto& col = win.EmplaceRoot<rt::Column>();
    auto& pad = col.Add<Box>("pad", rt::Size{360, 40});
    (void)pad;
    auto& tb = col.Add<ImeBox>(L"中文输入");
    auto& pw = col.Add<ImeBox>();
    pw.Password(true);
    Check(win.Create(), "IME 测试窗创建");
    HWND hwnd = static_cast<HWND>(win.NativeHandle());
    SetWindowPos(hwnd, HWND_TOPMOST, 60, 300, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    win.Show(SW_SHOWNOACTIVATE);
    PumpFor(200);
    const float sc = win.Scale();
    win.HostSetFocus(&tb);
    tb.Select(4, 4);
    PumpFor(30);
    int x = 0, y = 0, lh = 0;
    rt::Point dip{};
    float h = 0;
    Check(win.ImeCaretPixels(&x, &y, &lh) && tb.ImeCaret(dip, h) && std::abs(x - std::lround(dip.x * sc)) <= 1 &&
              y >= std::lround(tb.AbsoluteBounds().y * sc) - 1,
          "候选窗锚点 = 焦点控件 ImeCaret × DPI");
    Check(dip.x > tb.AbsoluteBounds().x + 40.0f, "锚点在 4 个汉字之后");

    HIMC himc = ImmGetContext(hwnd);
    if (himc) {
        COMPOSITIONFORM cf{};
        CANDIDATEFORM cand{};
        cand.dwIndex = 0;
        const bool got = ImmGetCompositionWindow(himc, &cf) && ImmGetCandidateWindow(himc, 0, &cand);
        Check(got && cf.ptCurrentPos.x == x && cf.ptCurrentPos.y == y, "IMM 组字窗位置已同步");
        Check(got && cand.dwStyle == CFS_EXCLUDE && cand.ptCurrentPos.y == y + lh && cand.rcArea.right > cand.rcArea.left,
              "候选窗排除区 = 输入框、落在插入符下方");
        ImmReleaseContext(hwnd, himc);
    } else {
        std::printf("ime: thread has no default HIMC (IMM disabled) - context checks skipped\n");
    }

    // WM_IME_REQUEST / IMR_QUERYCHARPOSITION：TSF 输入法（微软拼音）用它定位
    IMECHARPOSITION pos{};
    pos.dwSize = sizeof(pos);
    const LRESULT qr = SendMessageW(hwnd, WM_IME_REQUEST, IMR_QUERYCHARPOSITION, reinterpret_cast<LPARAM>(&pos));
    POINT expect{x, y};
    ClientToScreen(hwnd, &expect);
    Check(qr == TRUE && pos.pt.x == expect.x && pos.pt.y == expect.y && pos.cLineHeight == static_cast<UINT>(lh),
          "IMR_QUERYCHARPOSITION 回报屏幕坐标与行高");

    // 组字期间 WM_CHAR 被挡；lParam=0 的 WM_IME_COMPOSITION = 取消
    tb.OnImeCompose(L"zhong", 5, std::string(5, '\0'));
    SendMessageW(hwnd, WM_CHAR, L'z', 0);
    Check(tb.Text() == L"中文输入" && tb.Composing(), "组字中 WM_CHAR 不写入");
    SendMessageW(hwnd, WM_IME_COMPOSITION, 0, 0);
    Check(!tb.Composing() && tb.Text() == L"中文输入", "WM_IME_COMPOSITION(0) 取消组字");
    SendMessageW(hwnd, WM_CHAR, L'!', 0);
    Check(tb.Text() == L"中文输入!", "组字结束后 WM_CHAR 恢复");
    SendMessageW(hwnd, WM_IME_STARTCOMPOSITION, 0, 0);
    tb.OnImeCompose(L"wen", 3, std::string(3, '\0'));
    SendMessageW(hwnd, WM_IME_ENDCOMPOSITION, 0, 0);
    Check(!tb.Composing() && tb.Text() == L"中文输入!", "WM_IME_ENDCOMPOSITION 收尾预编辑");

    // 玻璃右键菜单：真弹出窗 + 模态循环。键盘消息投给宿主，由菜单的消息过滤器接走。
    {
        struct Seen {
            HWND popup = nullptr;
            RECT rc{};
        };
        auto scan = [](Seen* s) {
            EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM lp) -> BOOL {
                auto* seen = reinterpret_cast<Seen*>(lp);
                if (IsWindowVisible(h) && (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
                    seen->popup = h;
                    GetWindowRect(h, &seen->rc);
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(s));
        };
        const rt::Rect b = tb.AbsoluteBounds();
        const LPARAM rat = MAKELPARAM(static_cast<int>((b.x + 20) * sc), static_cast<int>((b.y + b.h * 0.5f) * sc));
        auto right_click = [&] {
            SendMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, rat);
            SendMessageW(hwnd, WM_RBUTTONUP, 0, rat);
        };
        tb.SelectAll();
        const std::wstring all = tb.Text();
        rt::clipboard::Text(L"-");
        Seen seen;
        rt::App::Post([&] {
            scan(&seen);
            PostMessageW(hwnd, WM_KEYDOWN, VK_DOWN, 0);
            PostMessageW(hwnd, WM_KEYDOWN, VK_DOWN, 0);
            PostMessageW(hwnd, WM_CHAR, L'q', 0);
            PostMessageW(hwnd, WM_KEYDOWN, VK_RETURN, 0);
        });
        right_click();
        Check(seen.popup != nullptr && seen.rc.right - seen.rc.left > static_cast<LONG>(150 * sc), "右键弹出玻璃菜单窗（不激活的弹出层）");
        Check(rt::clipboard::Text() == all && tb.Text() == all, "菜单里 ↓↓ Enter = 复制；按键 / 字符不漏进文本框");
        Check(seen.popup && !IsWindow(seen.popup), "选中后弹出窗销毁");
        Check(tb.HasFocus() && tb.SelectionStart() == 0 && tb.SelectionEnd() == all.size(), "菜单关闭：焦点与选区保持");

        Seen esc;
        rt::App::Post([&] {
            scan(&esc);
            PostMessageW(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        });
        right_click();
        Check(esc.popup != nullptr && !IsWindow(esc.popup) && tb.Text() == all, "Esc 关闭菜单不执行");

        Seen out;
        rt::App::Post([&] {
            scan(&out);
            PostMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
        });
        right_click();
        Check(out.popup != nullptr && !IsWindow(out.popup) && tb.HasSelection(), "菜单外点击：关闭并吃掉这一下（选区不被点掉）");
        PumpFor(30);
        Check(IsWindow(hwnd), "关掉弹出层不触发应用退出");
        std::printf("menu: %ldx%ld px\n", seen.rc.right - seen.rc.left, seen.rc.bottom - seen.rc.top);
    }

    // 密码框：摘掉输入法上下文；切回恢复
    win.HostSetFocus(&pw);
    PumpFor(20);
    const bool had_ctx = himc != nullptr;
    HIMC none = ImmGetContext(hwnd);
    Check(win.ImeDetached() && (!had_ctx || none == nullptr), "密码框聚焦：输入法上下文摘除");
    if (none) ImmReleaseContext(hwnd, none);
    win.HostSetFocus(&tb);
    PumpFor(20);
    HIMC back = ImmGetContext(hwnd);
    Check(!win.ImeDetached() && (!had_ctx || back != nullptr), "切回文本框：上下文恢复");
    if (back) ImmReleaseContext(hwnd, back);
    std::printf("ime: caret px %d,%d line %d ctx %d\n", x, y, lh, had_ctx ? 1 : 0);
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {}   // 最后一个窗口发出的 WM_QUIT
}

// ---- UI Automation：provider 直测 + 跨线程真实客户端（读屏视角）----
struct UiaButton : rt::ControlOf<UiaButton> {
    std::wstring label;
    int invoked = 0;
    explicit UiaButton(std::wstring l) : label(std::move(l)) {}
    rt::Size Measure(rt::Size, const rt::Theme&) override { return {120, 32}; }
    void Draw(rt::Painter&, const rt::Theme&) override {}
    bool Focusable() const noexcept override { return true; }
    rt::AutomationControlType AutomationType() const noexcept override { return rt::AutomationControlType::Button; }
    uint32_t AutomationPatterns() const noexcept override { return rt::kPatternInvoke; }
    std::wstring AutomationName() const override { return label; }
    bool AutomationInvoke() override {
        ++invoked;
        return true;
    }
};

std::wstring BstrProp(IRawElementProviderSimple* p, PROPERTYID id) {
    VARIANT v;
    VariantInit(&v);
    std::wstring out;
    if (SUCCEEDED(p->GetPropertyValue(id, &v)) && v.vt == VT_BSTR && v.bstrVal) out.assign(v.bstrVal, SysStringLen(v.bstrVal));
    VariantClear(&v);
    return out;
}
LONG I4Prop(IRawElementProviderSimple* p, PROPERTYID id) {
    VARIANT v;
    VariantInit(&v);
    LONG out = -1;
    if (SUCCEEDED(p->GetPropertyValue(id, &v)) && v.vt == VT_I4) out = v.lVal;
    VariantClear(&v);
    return out;
}
// Navigate 并换成 Simple 接口（返回已 AddRef，调用方 Release）
IRawElementProviderSimple* Nav(IUnknown* from, NavigateDirection dir) {
    ComPtr<IRawElementProviderFragment> f;
    if (FAILED(from->QueryInterface(IID_PPV_ARGS(&f)))) return nullptr;
    ComPtr<IRawElementProviderFragment> to;
    if (FAILED(f->Navigate(dir, &to)) || !to) return nullptr;
    IRawElementProviderSimple* s = nullptr;
    to->QueryInterface(IID_PPV_ARGS(&s));
    return s;
}

void UiaTests() {
    const unsigned live0 = rt::Window::AutomationLiveProviders();
    rt::WindowOptions o;
    o.title = L"lg uia test";
    o.width = 320;
    o.height = 200;
    o.caption = false;
    auto win = std::make_unique<rt::Window>(o);
    auto& col = win->EmplaceRoot<rt::Column>();
    auto& btn = col.Add<UiaButton>(L"保存文档");
    btn.AccessibleId(L"save");
    auto& tb = col.Add<rt::TextBox>(L"初始");
    tb.AccessibleName(L"文件名");
    int uia_changes = 0;
    tb.OnTextChanged([&](std::wstring_view) { ++uia_changes; });
    auto& pw = col.Add<rt::TextBox>();
    pw.Password(true).AccessibleName(L"密码");
    auto& extra = col.Add<UiaButton>(L"临时");
    Check(win->Create(), "UIA 测试窗创建");
    HWND hwnd = static_cast<HWND>(win->NativeHandle());
    SetWindowPos(hwnd, HWND_TOPMOST, 420, 60, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    win->Show(SW_SHOWNOACTIVATE);
    PumpFor(150);
    const float sc = win->Scale();

    auto* root = static_cast<IRawElementProviderSimple*>(win->AutomationRoot());
    Check(root && I4Prop(root, UIA_ControlTypePropertyId) == UIA_WindowControlTypeId && BstrProp(root, UIA_NamePropertyId) == L"lg uia test",
          "UIA 根：Window 类型，名称 = 窗口标题");
    ComPtr<IRawElementProviderSimple> host;
    Check(root && SUCCEEDED(root->get_HostRawElementProvider(&host)) && host, "根节点挂到 HWND 宿主 provider");
    IRawElementProviderSimple* pane = root ? Nav(root, NavigateDirection_FirstChild) : nullptr;
    IRawElementProviderSimple* b = pane ? Nav(pane, NavigateDirection_FirstChild) : nullptr;
    Check(pane && I4Prop(pane, UIA_ControlTypePropertyId) == UIA_PaneControlTypeId, "根 → 布局面板（Pane）");
    Check(b && I4Prop(b, UIA_ControlTypePropertyId) == UIA_ButtonControlTypeId && BstrProp(b, UIA_NamePropertyId) == L"保存文档" &&
              BstrProp(b, UIA_AutomationIdPropertyId) == L"save",
          "按钮：类型 / 名称 / AutomationId");
    IRawElementProviderSimple* e = b ? Nav(b, NavigateDirection_NextSibling) : nullptr;
    Check(e && I4Prop(e, UIA_ControlTypePropertyId) == UIA_EditControlTypeId && BstrProp(e, UIA_NamePropertyId) == L"文件名" &&
              BstrProp(e, UIA_ValueValuePropertyId) == L"初始",
          "文本框：Edit 类型、名称、Value 属性");
    IRawElementProviderSimple* back = e ? Nav(e, NavigateDirection_PreviousSibling) : nullptr;
    IRawElementProviderSimple* up = e ? Nav(e, NavigateDirection_Parent) : nullptr;
    Check(back && BstrProp(back, UIA_NamePropertyId) == L"保存文档" && up && I4Prop(up, UIA_ControlTypePropertyId) == UIA_PaneControlTypeId,
          "兄弟 / 父导航往返一致");

    // 模式
    ComPtr<IInvokeProvider> inv;
    Check(b && SUCCEEDED(b->QueryInterface(IID_PPV_ARGS(&inv))) && SUCCEEDED(inv->Invoke()) && btn.invoked == 1, "Invoke 模式触发按钮");
    ComPtr<IValueProvider> val;
    Check(e && SUCCEEDED(e->QueryInterface(IID_PPV_ARGS(&val))) && SUCCEEDED(val->SetValue(L"报告.pdf")) && tb.Text() == L"报告.pdf" && uia_changes == 1,
          "Value 模式写入文本框（按用户编辑触发 OnTextChanged）");
    ComPtr<IInvokeProvider> no_inv;
    Check(e && FAILED(e->QueryInterface(IID_PPV_ARGS(&no_inv))), "未声明的模式不暴露（文本框无 Invoke）");
    tb.ReadOnly(true);
    Check(val && val->SetValue(L"x") == UIA_E_ELEMENTNOTENABLED && tb.Text() == L"报告.pdf", "只读时 SetValue 被拒");
    tb.ReadOnly(false);
    IRawElementProviderSimple* p = e ? Nav(e, NavigateDirection_NextSibling) : nullptr;
    VARIANT pv;
    VariantInit(&pv);
    Check(p && SUCCEEDED(p->GetPropertyValue(UIA_IsPasswordPropertyId, &pv)) && pv.vt == VT_BOOL && pv.boolVal == VARIANT_TRUE,
          "密码框 IsPassword");

    // 坐标：边框与命中
    ComPtr<IRawElementProviderFragment> bf;
    UiaRect br{};
    if (b) b->QueryInterface(IID_PPV_ARGS(&bf));
    POINT org{0, 0};
    ClientToScreen(hwnd, &org);
    const rt::Rect ab = btn.AbsoluteBounds();
    Check(bf && SUCCEEDED(bf->get_BoundingRectangle(&br)) && std::abs(br.left - (org.x + ab.x * sc)) <= 1.0 &&
              std::abs(br.top - (org.y + ab.y * sc)) <= 1.0 && std::abs(br.width - ab.w * sc) <= 1.0,
          "BoundingRectangle = 屏幕物理像素");
    ComPtr<IRawElementProviderFragmentRoot> fr;
    ComPtr<IRawElementProviderFragment> hit;
    root->QueryInterface(IID_PPV_ARGS(&fr));
    const rt::Rect et = tb.AbsoluteBounds();
    ComPtr<IRawElementProviderSimple> hit_s;
    Check(fr && SUCCEEDED(fr->ElementProviderFromPoint(org.x + (et.x + 20) * sc, org.y + (et.y + et.h * 0.5) * sc, &hit)) && hit &&
              SUCCEEDED(hit.As(&hit_s)) && BstrProp(hit_s.Get(), UIA_NamePropertyId) == L"文件名",
          "ElementProviderFromPoint 命中文本框");
    win->HostSetFocus(&tb);
    ComPtr<IRawElementProviderFragment> foc;
    ComPtr<IRawElementProviderSimple> foc_s;
    Check(fr && SUCCEEDED(fr->GetFocus(&foc)) && foc && SUCCEEDED(foc.As(&foc_s)) && BstrProp(foc_s.Get(), UIA_NamePropertyId) == L"文件名",
          "GetFocus 指向焦点控件");
    ComPtr<IRawElementProviderFragment> bsf;
    if (b) b->QueryInterface(IID_PPV_ARGS(&bsf));
    Check(bsf && SUCCEEDED(bsf->SetFocus()) && win->Focused() == &btn, "UIA SetFocus 移动键盘焦点");

    // 控件销毁：已发出的节点失效
    IRawElementProviderSimple* x = p ? Nav(p, NavigateDirection_NextSibling) : nullptr;
    Check(x && BstrProp(x, UIA_NamePropertyId) == L"临时", "末尾按钮节点");
    col.Remove(extra);
    VARIANT xv;
    VariantInit(&xv);
    Check(x && x->GetPropertyValue(UIA_NamePropertyId, &xv) == UIA_E_ELEMENTNOTAVAILABLE, "控件移除后旧节点返回 ELEMENTNOTAVAILABLE");
    IRawElementProviderSimple* last = pane ? Nav(pane, NavigateDirection_LastChild) : nullptr;
    Check(last && BstrProp(last, UIA_NamePropertyId) == L"密码", "移除后树结构即时更新");
    for (IRawElementProviderSimple* n : {pane, b, e, back, up, p, x, last}) if (n) n->Release();
    hit_s.Reset(); hit.Reset(); foc_s.Reset(); foc.Reset(); fr.Reset(); bf.Reset(); bsf.Reset(); inv.Reset(); val.Reset(); host.Reset();

    // 真实客户端：另起 MTA 线程用 IUIAutomation 走一遍（与讲述人同一路径：WM_GETOBJECT → 跨线程 COM）
    struct ClientResult {
        bool ok = false;
        int count = 0;
        bool saw_button = false, saw_edit = false, invoked = false;
        std::wstring edit_value;
    } cr;
    std::atomic<bool> done{false};
    std::thread client([&] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            ComPtr<IUIAutomation> uia;
            if (SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia)))) {
                ComPtr<IUIAutomationElement> top;
                ComPtr<IUIAutomationCondition> all;
                ComPtr<IUIAutomationElementArray> found;
                if (SUCCEEDED(uia->ElementFromHandle(hwnd, &top)) && top && SUCCEEDED(uia->CreateTrueCondition(&all)) &&
                    SUCCEEDED(top->FindAll(TreeScope_Descendants, all.Get(), &found)) && found) {
                    cr.ok = true;
                    found->get_Length(&cr.count);
                    for (int i = 0; i < cr.count; ++i) {
                        ComPtr<IUIAutomationElement> el;
                        if (FAILED(found->GetElement(i, &el)) || !el) continue;
                        BSTR name = nullptr;
                        CONTROLTYPEID type = 0;
                        el->get_CurrentName(&name);
                        el->get_CurrentControlType(&type);
                        const std::wstring n = name ? std::wstring(name, SysStringLen(name)) : std::wstring();
                        SysFreeString(name);
                        if (type == UIA_ButtonControlTypeId && n == L"保存文档") {
                            cr.saw_button = true;
                            ComPtr<IUIAutomationInvokePattern> ip;
                            if (SUCCEEDED(el->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&ip))) && ip) cr.invoked = SUCCEEDED(ip->Invoke());
                        }
                        if (type == UIA_EditControlTypeId && n == L"文件名") {
                            cr.saw_edit = true;
                            ComPtr<IUIAutomationValuePattern> vp;
                            BSTR v = nullptr;
                            if (SUCCEEDED(el->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&vp))) && vp && SUCCEEDED(vp->get_CurrentValue(&v)) && v)
                                cr.edit_value.assign(v, SysStringLen(v));
                            SysFreeString(v);
                        }
                    }
                }
            }
        }
        CoUninitialize();
        done = true;
    });
    const DWORD until = GetTickCount() + 8000;
    while (!done && GetTickCount() < until) {
        rt::App::PumpOnce(false);
        Sleep(5);
    }
    if (done) client.join();
    else client.detach();
    Check(done && cr.ok && cr.count >= 3, "IUIAutomation 客户端（跨线程）枚举到控件树");
    Check(cr.saw_button && cr.saw_edit && cr.edit_value == L"报告.pdf", "客户端读到按钮名称与文本框值");
    Check(cr.invoked && btn.invoked == 2, "客户端 InvokePattern 触发按钮（经 UI 线程）");
    std::printf("uia: client saw %d elements\n", cr.count);

    root->Release();
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {}
    win.reset();
    PumpFor(50);
    Check(rt::Window::AutomationLiveProviders() <= live0, "窗口销毁后 provider 全部释放（无泄漏）");
}

// ---- 程序化着色器：常量映射、Painter::DrawShader、窗口背景层 ----
rt::ShaderParams SolidMesh(rt::Color c) {
    rt::ShaderParams p;
    p.kind = rt::ShaderKind::MeshGradient;
    p.palette = rt::ShaderPalette::Of({c});
    p.time = 3.0f;
    return p;
}

void ShaderTests() {
    using namespace lg::rt;
    // 常量映射：夹取与回绕
    {
        ShaderParams p;
        p.kind = ShaderKind::Rays;
        p.intensity = 2.0f;
        p.grain = -1.0f;
        p.scale = 0.0f;
        p.shape.repetition = 50.0f;
        p.palette = ShaderPalette::Aurora();
        ShaderConstants c{};
        FillShaderConstants(c, p, 200, 100, 1.5f, 3700.0f);
        Check(c.intensity == 1.0f && c.grain == 0.0f && c.scale >= 0.05f && c.repetition == 10.0f, "着色器常量夹取");
        Check(Near(c.time, 100.0f, 1e-3f) && c.kind == 3.0f && c.color_count == 4.0f && c.dpi == 1.5f && c.size[0] == 200.0f,
              "着色器常量：时间回绕 / 种类 / 调色板 / 尺寸");
        FillShaderConstants(c, p, 10, 10, 1, -5.0f);
        Check(Near(c.time, 3595.0f, 1e-2f), "负时间回绕到 [0, 3600)");
    }
    Canvas cv;
    const bool canvas_ok = cv.Init(160, 100);
    Check(canvas_ok, "着色器画布");
    if (!canvas_ok) return;
    Painter painter;
    bool drawn = false;
    // 单色网格渐变：色斑颜色 = 调色板
    auto mesh_center = [&](Color col) {
        cv.Frame(1.0f, [&](Painter& p) { drawn = p.DrawShader({0, 0, 160, 100}, SolidMesh(col)); }, painter);
        return cv.At(80, 50);
    };
    const Px red = mesh_center(Color{1, 0, 0, 1});
    Check(drawn && red.a > 0.95f && red.r > 0.85f && red.g < 0.15f && red.b < 0.15f, "MeshGradient 单色：画出调色板颜色（红）");
    const Px blue = mesh_center(Color{0, 0, 1, 1});
    Check(blue.b > 0.85f && blue.r < 0.15f, "MeshGradient 单色：换色即变（蓝）");
    // 确定性 + 随时间流动
    ShaderParams mp;
    mp.kind = ShaderKind::MeshGradient;
    mp.palette = ShaderPalette::Ember();
    mp.time = 4.0f;
    cv.Frame(1.0f, [&](Painter& p) { p.DrawShader({0, 0, 160, 100}, mp); }, painter);
    const std::vector<uint8_t> a = cv.pixels;
    cv.Frame(1.0f, [&](Painter& p) { p.DrawShader({0, 0, 160, 100}, mp); }, painter);
    Check(a == cv.pixels, "同参数同时间：逐像素一致（确定性）");
    mp.time = 9.0f;
    cv.Frame(1.0f, [&](Painter& p) { p.DrawShader({0, 0, 160, 100}, mp); }, painter);
    int diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff = std::max(diff, std::abs(static_cast<int>(a[i]) - static_cast<int>(cv.pixels[i])));
    Check(diff > 20, "时间推进：画面流动");
    // 多色调色板：画面里同时出现多种色相
    int warm = 0, cool = 0;
    for (int y = 0; y < 100; y += 5) {
        for (int x = 0; x < 160; x += 5) {
            const Px q = cv.At(x, y);
            if (q.r > q.b + 0.15f) ++warm;
            if (q.b > q.r + 0.05f) ++cool;
        }
    }
    Check(warm > 10 && cool > 10, "Ember 调色板：暖色斑与紫色斑同时出现");
    // 裁剪到 r，变换栈配平，后续绘制位置不受影响
    bool bal = false;
    cv.Frame(1.0f, [&](Painter& p) {
        p.DrawShader({40, 20, 40, 30}, SolidMesh(Color{0, 1, 0, 1}));
        p.FillRect({120, 70, 10, 10}, Color{1, 0, 1, 1});
    }, painter, &bal);
    Check(cv.At(10, 10).a == 0.0f && cv.At(100, 50).a == 0.0f && cv.At(60, 35).g > 0.85f, "DrawShader 只画在 r 内");
    Check(bal && cv.At(125, 75).r > 0.95f && cv.At(125, 75).b > 0.95f && cv.At(118, 75).a == 0.0f, "DrawShader 后变换复原、栈配平");
    // DPI：同一 DIP 位置在 1× 与 2× 下颜色一致（按 DIP 出图，物理像素清晰）
    mp.time = 4.0f;
    cv.Frame(1.0f, [&](Painter& p) { p.DrawShader({0, 0, 80, 50}, mp); }, painter);
    const Px s1 = cv.At(30, 20);
    cv.Frame(2.0f, [&](Painter& p) { p.DrawShader({0, 0, 80, 50}, mp); }, painter);
    const Px s2 = cv.At(60, 40);
    Check(Near(s1.r, s2.r, 0.06f) && Near(s1.g, s2.g, 0.06f) && Near(s1.b, s2.b, 0.06f), "1× / 2× 同一 DIP 位置同色");
    // 平移局部变换跟随
    cv.Frame(1.0f, [&](Painter& p) {
        p.PushTranslate(50, 0);
        p.DrawShader({0, 0, 30, 30}, SolidMesh(Color{1, 0, 0, 1}));
        p.PopTransform();
    }, painter, &bal);
    Check(bal && cv.At(10, 10).a == 0.0f && cv.At(65, 15).r > 0.85f, "DrawShader 跟随局部平移");
    // 全部 8 种都能出图
    int kinds_ok = 0;
    for (int k = 0; k <= static_cast<int>(ShaderKind::LiquidMetal); ++k) {
        ShaderParams kp;
        kp.kind = static_cast<ShaderKind>(k);
        kp.time = 2.5f;
        kp.palette = k == static_cast<int>(ShaderKind::LiquidMetal) ? ShaderPalette::Of({Color::Hex(0x6366F1, 0.55f)}, Color::Hex(0x0B1020))
                                                                     : ShaderPalette::Aurora();
        bool ok = false;
        cv.Frame(1.0f, [&](Painter& p) { ok = p.DrawShader({0, 0, 160, 100}, kp); }, painter);
        float alpha = 0.0f;
        for (int y = 0; y < 100; y += 4)
            for (int x = 0; x < 160; x += 4) alpha += cv.At(x, y).a;
        if (ok && alpha > 1.0f) ++kinds_ok;
        else std::printf("shader kind %d: ok=%d alpha=%.2f\n", k, ok ? 1 : 0, alpha);
    }
    Check(kinds_ok == 8, "8 种着色器全部出图");
    // 设备换了（新 dc）：效果按 dc 重建
    Canvas cv2;
    if (cv2.Init(40, 40)) {
        bool ok2 = false;
        cv2.Frame(1.0f, [&](Painter& p) { ok2 = p.DrawShader({0, 0, 40, 40}, SolidMesh(Color{1, 0, 0, 1})); }, painter);
        Check(ok2 && cv2.At(20, 20).r > 0.85f, "换设备上下文后效果自动重建");
    }
}

void BackdropTests() {
    using namespace lg::rt;
    WindowOptions o;
    o.title = L"lg backdrop test";
    o.width = 320;
    o.height = 200;
    o.caption = false;
    auto win = std::make_unique<Window>(o);
    win->EmplaceRoot<Column>();
    const bool created = win->Create();
    Check(created, "背景层测试窗创建");
    if (!created) return;
    HWND hwnd = static_cast<HWND>(win->NativeHandle());
    SetWindowPos(hwnd, HWND_TOPMOST, 760, 60, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    win->Show(SW_SHOWNOACTIVATE);
    PumpFor(120);
    Color px{};
    Check(!win->BackdropProbe(0.5f, 0.5f, &px) && win->BackdropFrames() == 0, "未启用：没有背景层、不渲染");

    ShaderBackdrop bd;
    bd.enabled = true;
    bd.params = SolidMesh(Color{1, 0, 0, 1});
    bd.speed = 0.0f;   // 静帧
    bd.base = Color{0, 0, 0, 1};
    win->Backdrop(bd);
    PumpFor(150);
    Check(win->BackdropFrames() == 1, "启用（静帧）：只补画一帧");
    Check(win->BackdropProbe(0.5f, 0.5f, &px) && px.r > 0.85f && px.g < 0.15f && px.a > 0.95f, "背景层画面 = 着色器输出（红）");
    const int ui_frames = win->FramesPresented();
    PumpFor(250);
    Check(win->BackdropFrames() == 1 && win->BackdropWaitMs() == 0xFFFFFFFFu, "静帧：之后零渲染、消息循环可无限等待");

    // 播放：按 max_fps 只重画背景层，控件树不重画
    bd.speed = 1.0f;
    bd.max_fps = 30.0f;
    bd.pause_inactive = false;
    bd.follow_system_motion = false;
    win->Backdrop(bd);
    PumpFor(60);
    const int f0 = win->BackdropFrames();
    {   // 与 App::Run 相同的阻塞式消息循环：靠背景层定时唤醒
        const DWORD end = GetTickCount() + 500;
        while (GetTickCount() < end) rt::App::PumpOnce(true);
    }
    const int played = win->BackdropFrames() - f0;
    Check(win->BackdropPlaying() && played >= 12 && played <= 18 && win->BackdropTime() > 0.3f,
          "播放：阻塞式消息循环按 max_fps（30）定时唤醒出帧，时间推进");
    Check(win->FramesPresented() == ui_frames, "播放时 UI 交换链零重画");
    std::printf("backdrop: %d frames / 500ms, t=%.2f\n", played, win->BackdropTime());

    // 失去激活暂停（仅当测试窗确实未激活时断言）
    bd.pause_inactive = true;
    win->Backdrop(bd);
    PumpFor(80);
    if (GetForegroundWindow() != hwnd) {
        const int f1 = win->BackdropFrames();
        const float t1 = win->BackdropTime();
        PumpFor(300);
        Check(!win->BackdropPlaying() && win->BackdropFrames() == f1 && win->BackdropTime() == t1, "未激活：停在当前帧、零渲染");
    }
    // 尺寸变化：补画一帧，按新尺寸
    bd.pause_inactive = false;
    bd.speed = 0.0f;
    win->Backdrop(bd);
    PumpFor(80);
    const int f2 = win->BackdropFrames();
    SetWindowPos(hwnd, nullptr, 0, 0, 480, 260, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    PumpFor(120);
    Check(win->BackdropFrames() > f2 && win->BackdropProbe(0.9f, 0.9f, &px) && px.r > 0.85f, "改尺寸：背景层重建并补画");
    // 设备丢失：整套重建后背景层自动回来
    const int f3 = win->BackdropFrames();
    win->SimulateDeviceLoss();
    PumpFor(200);
    Check(win->BackdropFrames() > f3 && win->BackdropProbe(0.5f, 0.5f, &px) && px.r > 0.85f, "设备丢失：背景层随设备重建");
    // 关闭：释放整层
    win->Backdrop(ShaderBackdrop{});
    PumpFor(60);
    Check(!win->BackdropProbe(0.5f, 0.5f, &px) && win->BackdropWaitMs() == 0xFFFFFFFFu, "关闭背景层：释放、不再计时");
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {}
    win.reset();
}

// ---- 应用壳（AppWindow：定时器、每帧回调、快捷键、投递、最小尺寸、借用根、聚光）----
struct KeySink : rt::ControlOf<KeySink> {
    int keys = 0;
    rt::Size Measure(rt::Size, const rt::Theme&) override { return {40, 20}; }
    void Draw(rt::Painter&, const rt::Theme&) override {}
    bool Focusable() const noexcept override { return true; }
    bool OnKey(uint32_t vk) override {
        if (vk != VK_RETURN && vk != VK_ESCAPE) return false;
        ++keys;
        return true;   // Enter / Esc 自己吃掉
    }
};

void AppShellTests() {
    uint32_t vk = 0;
    bool c = false, sh = false, a = false;
    Check(rt::ParseChord(L"Ctrl+Shift+O", vk, c, sh, a) && vk == 'O' && c && sh && !a, "ParseChord Ctrl+Shift+O");
    Check(rt::ParseChord(L"F11", vk, c, sh, a) && vk == VK_F11 && !c, "ParseChord F11");
    Check(rt::ParseChord(L"Ctrl+Plus", vk, c, sh, a) && vk == VK_OEM_PLUS && c, "ParseChord Ctrl+Plus");
    Check(rt::ParseChord(L"Ctrl++", vk, c, sh, a) && vk == VK_OEM_PLUS && c, "ParseChord Ctrl++（末尾 + 为键）");
    Check(!rt::ParseChord(L"Ctrl+Nope", vk, c, sh, a), "ParseChord 拒绝未知键");

    rt::WindowSpec spec;
    spec.title = L"lg app shell test";
    spec.size = {300, 200};
    rt::AppWindow win(spec);
    Check(win.NativeHandle() != nullptr, "AppWindow 构造即建 HWND");
    auto& top = win.Root().Add<Box>("top", rt::Size{10, 30});
    auto& sink = win.Root().Add<KeySink>();
    auto& grow = win.Root().Add<Box>("grow", rt::Size{10, 10});
    grow.Grow(1.0f);
    HWND hwnd = static_cast<HWND>(win.NativeHandle());
    SetWindowPos(hwnd, HWND_TOPMOST, 60, 60, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    int shown = 0;
    win.OnShown([&] { ++shown; });
    win.Show(false);
    PumpFor(150);
    Check(shown == 1 && win.Visible(), "Show(false) 显示且 OnShown");
    Check(RectIs(top.AbsoluteBounds(), 0, 0, 300, 30) && std::abs(grow.AbsoluteBounds().Bottom() - win.ClientSize().h) < 0.5f,
          "Root 竖排：横向拉满、Grow 吃剩余高度");

    // 定时器
    int once = 0, cleared = 0, rep = 0;
    win.SetTimeout(0.02f, [&] { ++once; });
    const auto dead = win.SetTimeout(0.02f, [&] { ++cleared; });
    win.ClearTimer(dead);
    rt::Window::TimerId iv = 0;
    iv = win.SetInterval(0.02f, [&] {
        if (++rep == 3) win.ClearTimer(iv);   // 回调里清自己
    });
    PumpFor(250);
    Check(once == 1 && cleared == 0, "SetTimeout 只触发一次，ClearTimer 后不触发");
    Check(rep == 3, "SetInterval 重复，回调里 ClearTimer 生效");

    // 每帧回调
    int frames_a = 0, frames_b = 0;
    float dt_sum = 0.0f;
    rt::Connection keep = win.OnFrame([&](float dt) {
        dt_sum += dt;
        return ++frames_a < 4;   // 第 4 帧返回 false 自动摘除
    });
    {
        rt::Connection gone = win.OnFrame([&](float) { ++frames_b; return true; });
        PumpFor(40);
    }   // 令牌析构即摘除
    const int b_after = frames_b;
    PumpFor(200);
    Check(frames_a == 4 && dt_sum > 0.0f, "OnFrame 返回 false 自动摘除");
    Check(b_after >= 1 && frames_b == b_after, "OnFrame 令牌析构后不再回调");
    PumpFor(60);
    Check(!win.NeedsFrame(), "回调都摘掉后回到零帧");

    // 快捷键：焦点控件优先，没吃掉的再匹配；Esc 先于焦点控件
    int f5 = 0, enter = 0, esc = 0;
    win.BindShortcut(L"F5", [&] { ++f5; });
    win.BindShortcut(L"Enter", [&] { ++enter; });
    sink.Focus();
    SendMessageW(hwnd, WM_KEYDOWN, VK_F5, 0);
    SendMessageW(hwnd, WM_KEYDOWN, VK_RETURN, 0);
    Check(f5 == 1 && enter == 0 && sink.keys == 1, "快捷键：焦点控件吃掉的键不触发，没吃的触发");
    SendMessageW(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    Check(sink.keys == 2, "没绑 Esc 时 Esc 交给焦点控件");
    win.BindShortcut(L"Esc", [&] { ++esc; });
    SendMessageW(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    Check(esc == 1 && sink.keys == 2, "绑了 Esc：先于焦点控件");
    win.BindShortcut(L"F5", {});
    SendMessageW(hwnd, WM_KEYDOWN, VK_F5, 0);
    Check(f5 == 1, "BindShortcut 空函数解绑");

    // 跨线程投递
    std::atomic<int> posted{0};
    auto post = win.Dispatcher();
    std::thread([post, &posted] { post.Post([&posted] { posted = GetCurrentThreadId() == g_main_thread ? 1 : 2; }); }).join();
    PumpFor(60);
    Check(posted == 1, "Dispatcher：后台线程投递回 UI 线程执行");

    // 最小尺寸
    win.MinSize({200, 150});
    MINMAXINFO mm{};
    SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&mm));
    Check(mm.ptMinTrackSize.x >= std::lround(200 * win.Scale()) && mm.ptMinTrackSize.y >= std::lround(150 * win.Scale()),
          "MinSize → WM_GETMINMAXINFO 最小外框");

    // 借用根：树不接管，还回去后调用方的控件仍然有效
    {
        rt::Column borrowed;
        borrowed.Add<Box>("b", rt::Size{50, 70});
        rt::Tree tree;
        tree.SetBorrowedRoot(&borrowed);
        Check(tree.Root() == &borrowed && std::abs(tree.MeasureRoot(120).h - 70) < 0.5f, "SetBorrowedRoot / MeasureRoot");
        tree.SetBorrowedRoot(nullptr);
        Check(tree.Root() == nullptr && borrowed.ChildCount() == 1, "还回借用根不销毁内容");
    }

    // 聚光：开了 Spotlight 的祖先在指针落在子控件上时也拿到位置
    {
        rt::Tree tree;
        auto& outer = tree.EmplaceRoot<rt::Column>();
        outer.Padding(10, 10);
        auto& inner = outer.Add<Box>("in", rt::Size{40, 20});
        outer.Spotlight(true);
        tree.SetClientSize({100, 100});
        tree.Layout();
        tree.MouseMove({20, 15}, 0);
        Check(tree.Hovered() == &inner && outer.SpotlightInside() && std::abs(outer.MouseLocal().x - 20) < 0.5f,
              "Spotlight：指针在子控件上，祖先拿到位置");
        tree.MouseLeave();
        Check(!outer.SpotlightInside(), "Spotlight：离开窗口清掉");
    }
}

void WindowTests() {
    rt::App::Init();
    rt::WindowOptions o;
    o.title = L"lg runtime test";
    o.width = 320;
    o.height = 200;
    o.caption = false;
    o.clear = {0.1f, 0.2f, 0.3f, 1.0f};
    rt::Window win(o);
    auto& col = win.EmplaceRoot<rt::Column>();
    auto& top = col.Add<Box>("top", rt::Size{320, 40});
    top.fill = {1, 0, 0, 1};
    auto& mid = col.Add<Box>("mid", rt::Size{60, 20});
    mid.fill = {0, 1, 0, 1};
    std::vector<std::string> drop_log;
    auto& zone = col.Add<DropZone>(&drop_log);
    win.SetCaptionHitTest([](rt::Point p) {
        if (p.y >= 40) return rt::HitZone::Client;
        if (p.x >= 280) return rt::HitZone::Close;
        if (p.x >= 250) return rt::HitZone::Maximize;
        return rt::HitZone::Caption;
    });
    Check(win.Create() && win.NativeHandle() != nullptr, "Window::Create 建 HWND");
    HWND hwnd = static_cast<HWND>(win.NativeHandle());
    SetWindowPos(hwnd, HWND_TOPMOST, 40, 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    win.Show(SW_SHOWNOACTIVATE);
    PumpFor(300);
    const float sc = win.Scale();
    RECT rc;
    GetClientRect(hwnd, &rc);
    Check(std::abs(rc.right - std::lround(320 * sc)) <= 1 && std::abs(rc.bottom - std::lround(200 * sc)) <= 1,
          "无边框：客户区 = 选项 DIP × DPI 缩放");
    Check(win.FramesPresented() >= 1 && win.DeviceGeneration() == 1, "首帧呈现，设备一次建成");
    Check(RectIs(top.AbsoluteBounds(), 0, 0, 320, 40), "窗口按 DIP 客户区排版");
    std::printf("window: scale %.2f warp %d frames %d\n", sc, win.UsingWarp() ? 1 : 0, win.FramesPresented());

    // 空闲：没有脏区就不出帧
    const int idle0 = win.FramesPresented();
    PumpFor(150);
    Check(win.FramesPresented() == idle0 && !win.NeedsFrame(), "空闲零帧");

    // 局部失效：只呈现脏块（物理像素）
    mid.Poke();
    PumpFor(80);
    const rt::Rect pd = win.LastPresentedDirty();
    // mid 在 y 40..60（Column 交叉轴拉满宽）；外扩 32 DIP → y 8..92，宽为整窗
    Check(win.FramesPresented() == idle0 + 1 && pd.y > 0 && pd.h < rc.bottom * 0.6f && pd.h > 20 * sc,
          "局部失效只呈现脏矩形");
    std::printf("partial: %.0f %.0f %.0f %.0f of %ld x %ld\n", pd.x, pd.y, pd.w, pd.h, rc.right, rc.bottom);

    // 设备丢失：整套重建并整窗重画
    win.SimulateDeviceLoss();
    PumpFor(120);
    Check(win.DeviceGeneration() == 2 && RectIs(win.LastPresentedDirty(), 0, 0, static_cast<float>(rc.right), static_cast<float>(rc.bottom), 0.5f),
          "设备丢失后重建并整窗呈现");

    // 非客户命中（屏幕坐标）
    auto hit = [&](float x, float y) {
        POINT pt{static_cast<LONG>(x * sc), static_cast<LONG>(y * sc)};
        ClientToScreen(hwnd, &pt);
        return static_cast<int>(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y)));
    };
    Check(hit(100, 20) == HTCAPTION && hit(260, 20) == HTMAXBUTTON && hit(300, 20) == HTCLIENT && hit(100, 100) == HTCLIENT,
          "NCHITTEST：标题区 / 最大化按钮 / 关闭按钮 / 客户区");
    Check(hit(2, 100) == HTLEFT && hit(318, 198) == HTBOTTOMRIGHT && hit(160, 2) == HTTOP, "NCHITTEST：6 DIP 缩放边");

    // 鼠标消息 → 控件树（客户坐标 DIP）
    g_log.clear();
    const LPARAM at = MAKELPARAM(static_cast<int>(30 * sc), static_cast<int>(50 * sc));
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, at);
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at);
    SendMessageW(hwnd, WM_LBUTTONUP, 0, at);
    Check(Joined() == "mid:enter,mid:down,mid:up" && Near(mid.last_local.x, 30, 1.0f) && Near(mid.last_local.y, 10, 1.0f),
          "WM_* 鼠标消息按 DIP 送达命中控件");

    PlatformTests(win, zone);

    // 关闭：OnClosing 可否决
    bool closed = false, veto = true;
    win.OnClosing([&] { return !veto; });
    auto conn = win.BindClosed([&] { closed = true; });
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    Check(IsWindow(hwnd) && !closed, "OnClosing 否决关闭");
    veto = false;
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    Check(!IsWindow(hwnd) && closed && win.NativeHandle() == nullptr, "关闭：销毁 HWND 并通知");
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {}   // 吃掉最后一个窗口发出的 WM_QUIT
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    g_main_thread = GetCurrentThreadId();
    std::thread([] {   // 看门狗：任何一步挂住都不拖死同步脚本
        Sleep(30000);
        std::printf("RUNTIME FAIL watchdog timeout\n");
        std::fflush(stdout);
        ExitProcess(3);
    }).detach();
    GeometryTests();
    PainterTests();
    TextTests();
    LayoutTests();
    InputTests();
    ClockAndDirtyTests();
    TreePaintTests();
    FlagTests();
    ScrollTests();
    NestedScrollTests();
    DropTests();
    DisabledParagraphInkTests();
    TextBoxTests();
    WindowTests();
    AppShellTests();
    ImeWindowTests();
    UiaTests();
    ShaderTests();
    BackdropTests();
    if (g_fails == 0) {
        std::printf("RUNTIME ALL PASS (%d checks)\n", g_checks);
        return 0;
    }
    std::printf("RUNTIME FAIL %d/%d\n", g_fails, g_checks);
    return 1;
}
