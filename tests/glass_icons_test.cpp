// glass_icons_test.cpp —— 液态玻璃彩色图标的自动测试：WARP 离屏渲染，读回像素断言（无窗口）。
// 覆盖：每个图标的内嵌 SVG 都能被 Direct2D 解析并画出、名称 / 字形映射、文件夹强调色着色、
// opacity 与无效输入。输出最后一行：GLASS ICONS ALL PASS (n checks) 或 GLASS ICONS FAIL k/n。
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
#include <wincodec.h>
#include <wrl/client.h>

#include "lg/GlassIcons.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

static int checks = 0, failures = 0;
static void Check(bool ok, const char* what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

struct Px { float r, g, b, a; };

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
                                    D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                            pf, 96, 96),
                                    &readback)))
            return false;
        dc->SetTarget(target.Get());
        return true;
    }

    bool Frame(float scale, const std::function<void(lg::Painter&)>& draw, lg::Painter& painter) {
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        painter.BeginFrame(dc.Get(), scale);
        draw(painter);
        painter.EndFrame();
        if (FAILED(dc->EndDraw())) return false;
        const D2D1_POINT_2U origin{0, 0};
        const D2D1_RECT_U src{0, 0, w, h};
        if (FAILED(readback->CopyFromBitmap(&origin, target.Get(), &src))) return false;
        D2D1_MAPPED_RECT m{};
        if (FAILED(readback->Map(D2D1_MAP_OPTIONS_READ, &m))) return false;
        pixels.resize(static_cast<size_t>(w) * h * 4);
        for (UINT y = 0; y < h; ++y)
            std::memcpy(&pixels[static_cast<size_t>(y) * w * 4], m.bits + static_cast<size_t>(y) * m.pitch, w * 4);
        readback->Unmap();
        return true;
    }

    Px At(int x, int y) const {
        const uint8_t* p = &pixels[(static_cast<size_t>(y) * w + static_cast<size_t>(x)) * 4];
        const float a = p[3] / 255.0f;
        if (a <= 0.0f) return {0, 0, 0, 0};
        return {p[2] / 255.0f / a, p[1] / 255.0f / a, p[0] / 255.0f / a, a};
    }

    // 区域内不透明（a > 0.5）的像素数与平均颜色。
    int Covered(int x0, int y0, int x1, int y1, Px* mean = nullptr) const {
        int n = 0;
        Px sum{0, 0, 0, 0};
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const Px p = At(x, y);
                if (p.a > 0.5f) {
                    ++n;
                    sum.r += p.r; sum.g += p.g; sum.b += p.b; sum.a += p.a;
                }
            }
        if (mean && n) *mean = {sum.r / n, sum.g / n, sum.b / n, sum.a / n};
        return n;
    }

    // 当前像素写成 PNG（--dump 用：把 Direct2D 实际画出的结果留给人看）。
    bool SavePng(const wchar_t* path) const {
        ComPtr<IWICImagingFactory> wic;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
            return false;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> enc;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE)) ||
            FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
            FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
            FAILED(enc->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
            FAILED(frame->SetSize(w, h)))
            return false;
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppPBGRA;
        if (FAILED(frame->SetPixelFormat(&fmt))) return false;
        std::vector<uint8_t> copy(pixels);
        if (FAILED(frame->WritePixels(h, w * 4, static_cast<UINT>(copy.size()), copy.data()))) return false;
        return SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    }

    float MaxAlpha() const {
        float m = 0.0f;
        for (size_t i = 3; i < pixels.size(); i += 4) m = std::max(m, pixels[i] / 255.0f);
        return m;
    }
};

// 对照图：浅色 / 深色底各一份，每个图标 48 / 24 / 20 / 16 DIP，末行为文件夹强调色。
static int Dump(const wchar_t* path) {
    const int count = static_cast<int>(lg::GlassIcon::Count) - 1;
    const int cols = 9, cw = 132, ch = 66;
    const int rows = (count + cols - 1) / cols;
    const int half = (rows + 1) * ch;
    Canvas cv;
    if (!cv.Init(static_cast<UINT>(cols * cw), static_cast<UINT>(half * 2))) return 1;
    lg::Painter painter;
    cv.Frame(1.0f, [&](lg::Painter& p) {
        for (int pass = 0; pass < 2; ++pass) {
            const float y0 = static_cast<float>(pass * half);
            p.FillRect({0, y0, static_cast<float>(cols * cw), static_cast<float>(half)},
                       pass ? lg::Color{0.11f, 0.125f, 0.157f, 1.0f} : lg::Color{0.933f, 0.949f, 0.973f, 1.0f});
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>((i % cols) * cw) + 8.0f;
                const float y = y0 + static_cast<float>((i / cols) * ch) + 9.0f;
                const auto icon = static_cast<lg::GlassIcon>(i + 1);
                lg::DrawGlassIcon(p, icon, {x, y, 48, 48});
                lg::DrawGlassIcon(p, icon, {x + 54, y + 12, 24, 24});
                lg::DrawGlassIcon(p, icon, {x + 82, y + 14, 20, 20});
                lg::DrawGlassIcon(p, icon, {x + 106, y + 16, 16, 16});
            }
            const uint32_t accents[] = {0x0067C0u, 0xFF8A1Fu, 0x34C759u, 0xA25BFFu, 0xFF4F9Au, 0x8A96A8u, 0xE81123u};
            float x = 8.0f;
            for (uint32_t a : accents) {
                lg::DrawGlassIcon(p, lg::GlassIcon::Folder, {x, y0 + rows * ch + 9.0f, 48, 48}, lg::Color::Hex(a));
                x += 60.0f;
            }
        }
    }, painter);
    return cv.SavePng(path) ? 0 : 1;
}

int main(int argc, char** argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (argc == 3 && std::strcmp(argv[1], "--dump") == 0) {
        std::wstring path(argv[2], argv[2] + std::strlen(argv[2]));
        const int rc = Dump(path.c_str());
        std::printf(rc ? "DUMP FAIL\n" : "DUMP OK\n");
        return rc;
    }
    Canvas cv;
    if (!cv.Init(96, 96)) {
        std::printf("GLASS ICONS FAIL 1/1 (WARP / D2D 设备创建失败)\n");
        return 1;
    }
    lg::Painter painter;
    const int count = static_cast<int>(lg::GlassIcon::Count);
    Check(count > 20, "图标数量");

    // 1. 每个图标：名称、SVG、往返查找、能画出且覆盖面积合理（48 DIP 内 15%–90%）。
    for (int i = 1; i < count; ++i) {
        const auto icon = static_cast<lg::GlassIcon>(i);
        const std::string name(lg::GlassIconName(icon));
        char what[160];
        std::snprintf(what, sizeof what, "%s: 名称与 SVG", name.c_str());
        Check(!name.empty() && lg::GlassIconSvg(icon).find("<svg") == 0, what);
        std::snprintf(what, sizeof what, "%s: 按名称查找往返", name.c_str());
        Check(lg::GlassIconFromName(name) == icon, what);
        bool drawn = false;
        const bool ok = cv.Frame(1.0f, [&](lg::Painter& p) { drawn = lg::DrawGlassIcon(p, icon, {24, 24, 48, 48}); },
                                 painter);
        std::snprintf(what, sizeof what, "%s: Direct2D 解析并画出", name.c_str());
        Check(ok && drawn, what);
        const int covered = cv.Covered(24, 24, 72, 72);
        std::snprintf(what, sizeof what, "%s: 覆盖面积 %d/2304", name.c_str(), covered);
        Check(covered > 2304 * 15 / 100 && covered < 2304 * 90 / 100, what);
        std::snprintf(what, sizeof what, "%s: 不画出 rect 之外", name.c_str());
        Check(cv.Covered(0, 0, 96, 22) == 0 && cv.Covered(0, 75, 96, 96) == 0, what);
    }

    // 2. 字形映射：Pulse 侧栏用的 Segoe Fluent 字形。
    Check(lg::GlassIconForGlyph(L'\xE8B7') == lg::GlassIcon::Folder, "E8B7 → Folder");
    Check(lg::GlassIconForGlyph(L'\xE7F4') == lg::GlassIcon::Desktop, "E7F4 → Desktop");
    Check(lg::GlassIconForGlyph(L'\xE896') == lg::GlassIcon::Downloads, "E896 → Downloads");
    Check(lg::GlassIconForGlyph(L'\xE75C') == lg::GlassIcon::RecycleBin, "E75C → RecycleBin");
    Check(lg::GlassIconForGlyph(L'\xE977') == lg::GlassIcon::Pc, "E977 → Pc");
    Check(lg::GlassIconForGlyph(L'\xE8A0') == lg::GlassIcon::PanelRight, "E8A0 → PanelRight");
    Check(lg::GlassIconForGlyph(L'A') == lg::GlassIcon::None && lg::GlassIconForGlyph(0) == lg::GlassIcon::None,
          "无对应字形 → None");
    Check(lg::GlassIconFromName("no-such-icon") == lg::GlassIcon::None && lg::GlassIconName(lg::GlassIcon::None).empty(),
          "无效名称");

    // 3. 文件夹强调色：默认偏蓝；传红色后主体变红，其它图标忽略 tint。
    Px base{}, red{}, star_plain{}, star_tint{};
    cv.Frame(1.0f, [](lg::Painter& p) { lg::DrawGlassIcon(p, lg::GlassIcon::Folder, {0, 0, 96, 96}); }, painter);
    cv.Covered(14, 20, 82, 34, &base);   // 文件夹后片（未被玻璃片盖住的上沿）
    cv.Frame(1.0f, [](lg::Painter& p) {
        lg::DrawGlassIcon(p, lg::GlassIcon::Folder, {0, 0, 96, 96}, lg::Color{0.90f, 0.20f, 0.20f, 1.0f});
    }, painter);
    cv.Covered(14, 20, 82, 34, &red);
    Check(base.b > base.r + 0.2f, "文件夹默认为蓝");
    Check(red.r > red.b + 0.2f, "文件夹按强调色变红");
    cv.Frame(1.0f, [](lg::Painter& p) { lg::DrawGlassIcon(p, lg::GlassIcon::Star, {0, 0, 96, 96}); }, painter);
    cv.Covered(0, 0, 96, 96, &star_plain);
    cv.Frame(1.0f, [](lg::Painter& p) {
        lg::DrawGlassIcon(p, lg::GlassIcon::Star, {0, 0, 96, 96}, lg::Color{0.1f, 0.2f, 0.9f, 1.0f});
    }, painter);
    cv.Covered(0, 0, 96, 96, &star_tint);
    Check(std::fabs(star_plain.r - star_tint.r) < 0.01f && std::fabs(star_plain.b - star_tint.b) < 0.01f,
          "非文件夹图标忽略 tint");

    // 4. opacity：半透明时最大不透明度明显下降；0 不画。
    cv.Frame(1.0f, [](lg::Painter& p) { lg::DrawGlassIcon(p, lg::GlassIcon::AddCircle, {0, 0, 96, 96}, 0.4f); }, painter);
    const float half = cv.MaxAlpha();
    Check(half > 0.2f && half < 0.6f, "opacity 0.4 生效");
    bool drawn = true;
    cv.Frame(1.0f, [&](lg::Painter& p) { drawn = lg::DrawGlassIcon(p, lg::GlassIcon::AddCircle, {0, 0, 96, 96}, 0.0f); },
             painter);
    Check(!drawn && cv.MaxAlpha() == 0.0f, "opacity 0 不画");
    cv.Frame(1.0f, [](lg::Painter& p) { lg::DrawGlassIcon(p, lg::GlassIcon::AddCircle, {0, 0, 96, 96}); }, painter);
    Check(cv.MaxAlpha() > 0.99f, "opacity 恢复为 1（缓存文档不残留上一帧的透明度）");

    // 5. 无效输入：None、空 rect 返回 false 且不画。
    cv.Frame(1.0f, [&](lg::Painter& p) {
        drawn = lg::DrawGlassIcon(p, lg::GlassIcon::None, {0, 0, 96, 96}) ||
                lg::DrawGlassIcon(p, lg::GlassIcon::Folder, {10, 10, 0, 40}) ||
                lg::DrawGlassIcon(p, lg::GlassIcon::Count, {0, 0, 96, 96});
    }, painter);
    Check(!drawn && cv.MaxAlpha() == 0.0f, "无效输入不画");

    // 6. DPI 缩放 2：16 DIP 的图标占 32 像素，且居中于 rect。
    Canvas hi;
    if (hi.Init(64, 64)) {
        lg::Painter p2;
        hi.Frame(2.0f, [](lg::Painter& p) { lg::DrawGlassIcon(p, lg::GlassIcon::AddCircle, {8, 8, 16, 16}); }, p2);
        Check(hi.Covered(16, 16, 48, 48) > 500 && hi.Covered(0, 0, 64, 14) == 0 && hi.Covered(0, 50, 64, 64) == 0,
              "scale 2 下 16 DIP 占 32 像素并居中");
        // 设备变化（新的设备上下文）后自动重建文档。
        Check(hi.Covered(16, 16, 48, 48) > 0, "换设备上下文后仍能画出");
    }

    if (failures) {
        std::printf("GLASS ICONS FAIL %d/%d\n", failures, checks);
        return 1;
    }
    std::printf("GLASS ICONS ALL PASS (%d checks)\n", checks);
    return 0;
}
