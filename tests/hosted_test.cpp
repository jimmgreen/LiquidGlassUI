// 外部 Win32 泵直接驱动宿主模式，窗口放在屏幕外，无须安装 CAD。
#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include "lg/WindowFrame.h"
#include "lg/GlassHost.h"
#include "lg/Later.h"
#include "lg/ComboBox.h"
#include "lg/Select.h"
#include <cstdio>
#include <thread>

namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { ++failures; std::printf("FAIL %d: %s\n", __LINE__, #test); } } while (false)
HWND child = nullptr;
int closes = 0, drags = 0, quits = 0;

LRESULT CALLBACK Shell(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) { ++closes; return 0; }
    if (msg == WM_NCLBUTTONDOWN && wp == HTCAPTION) { ++drags; return 0; }
    if (msg == WM_NCHITTEST && child) return SendMessageW(child, msg, wp, lp);
    if (msg == WM_WINDOWPOSCHANGING) {
        auto* pos = reinterpret_cast<WINDOWPOS*>(lp);
        pos->x = pos->y = -16000;
        pos->flags |= SWP_NOACTIVATE;
    }
    if (msg == WM_SIZE && child && wp != SIZE_MINIMIZED)
        MoveWindow(child, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void Pump(DWORD ms) {
    const ULONGLONG until = GetTickCount64() + ms;
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { ++quits; continue; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(1);
    } while (GetTickCount64() < until);
}
}

extern "C" __declspec(dllexport) int __cdecl RunHostedTest() {
    using lg::App;
    const auto dpi = GetThreadDpiAwarenessContext();
    CHECK(!App::Hosted());
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"LiquidGlassHostedTestShell";
    wc.lpfnWndProc = Shell;
    CHECK(RegisterClassW(&wc));
    HWND shell = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP | WS_CLIPCHILDREN,
        -16000, -16000, 540, 340, nullptr, nullptr, wc.hInstance, nullptr);
    CHECK(shell);
    ShowWindow(shell, SW_SHOWNOACTIVATE);
    CHECK(App::InitHosted() && App::InitHosted());
    CHECK(AreDpiAwarenessContextsEqual(dpi, GetThreadDpiAwarenessContext()));
    CHECK(!App::HasActiveCallbacks() && App::CanShutdownHosted());
    IRawElementProviderSimple* provider = nullptr;
    IDropTarget* drop = nullptr;
    HINSTANCE module = nullptr;
    bool stale = false;
    {
        lg::WindowSpec spec;
        spec.parent = shell;
        spec.frameTarget = shell;
        lg::Window window(spec);
        child = static_cast<HWND>(window.NativeHandle());
        module = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(child, GWLP_HINSTANCE));
        CHECK(child && GetParent(child) == shell && (GetWindowLongPtrW(child, GWL_STYLE) & WS_CHILD));
        CHECK(!App::CanShutdownHosted() && !App::ShutdownHosted());
        auto& host = window.Root().Add<lg::GlassHost>();
        host.Grow();
        auto& frame = host.Add<lg::WindowFrame>(window);
        frame.Title(L"Hosted");
        window.Show(false);
        Pump(180);
        CHECK(window.FramesPresented() > 0);
        const int initial = window.FramesPresented();
        int ticks = 0;
        auto animate = window.OnFrame([&](float) {
            CHECK(App::HasActiveCallbacks());
            window.Invalidate();
            return ++ticks < 3;
        });
        Pump(220);
        CHECK(ticks == 3 && window.FramesPresented() > initial);
        const auto stopped = window.FramesPresented();
        Pump(100);
        CHECK(window.FramesPresented() == stopped);
        // 慢速播放时隐藏再显示：立即补首帧，不把隐藏时间计入动画，也不补发多帧。
        lg::rt::ShaderBackdrop background;
        background.enabled = true;
        background.pause_inactive = background.follow_system_motion = false;
        background.max_fps = 1;
        window.Backdrop(background);
        Pump(80);
        const auto shown = window.BackdropFrames();
        const auto time = window.BackdropTime();
        CHECK(shown > 0 && window.BackdropPlaying());
        ShowWindow(child, SW_HIDE);
        Pump(40);
        CHECK(window.BackdropWaitMs() == INFINITE && window.BackdropFrames() == shown);
        ShowWindow(child, SW_SHOWNOACTIVATE);
        Pump(100);
        CHECK(window.BackdropFrames() == shown + 1 && window.BackdropTime() == time);
        window.Backdrop({});
        CHECK(window.BackdropWaitMs() == INFINITE);
        // 同线程弹窗丢失设备或销毁后，仍在使用的侧栏需能继续提交帧。
        const int generation = window.DeviceGeneration();
        {
            lg::WindowSpec popup;
            popup.parent = shell;
            lg::Window sibling(popup);
            sibling.Root().Add<lg::GlassHost>().Grow();
            sibling.SetClientSize({320, 240});
            sibling.Layout();
            CHECK(sibling.RenderFrame());
            const int previous = sibling.DeviceGeneration();
            sibling.SimulateDeviceLoss();
            CHECK(sibling.RenderFrame() && sibling.DeviceGeneration() == previous + 1);
        }
        window.Invalidate();
        CHECK(window.RenderFrame() && window.DeviceGeneration() == generation);
        POINT pt{80, 20};
        ClientToScreen(child, &pt);
        const LPARAM at = MAKELPARAM(pt.x, pt.y);
        CHECK(SendMessageW(shell, WM_NCHITTEST, 0, at) == HTCAPTION);
        SendMessageW(child, WM_NCLBUTTONDOWN, HTCAPTION, at);
        CHECK(drags == 1);
        frame.Close();
        Pump(25);
        CHECK(closes == 1 && IsWindow(child));
        frame.ToggleMaximize();
        CHECK(IsZoomed(shell) && window.Maximized() && !IsZoomed(child));
        frame.ToggleMaximize();
        CHECK(!IsZoomed(shell));
        RECT before{}, after{}, unrelated{100, 100, 170, 150};
        GetWindowRect(child, &before);
        SendMessageW(child, WM_DPICHANGED, MAKELONG(144, 144), reinterpret_cast<LPARAM>(&unrelated));
        GetWindowRect(child, &after);
        CHECK(EqualRect(&before, &after) && window.Dpi() == 144);
        bool posted = false, ran_timer = false, wrong_thread = true;
        auto dispatch = window.Dispatcher();
        std::thread worker([&] {
            wrong_thread = App::InitHosted() || App::ShutdownHosted();
            dispatch.Post([&] { posted = App::HasActiveCallbacks() && !App::ShutdownHosted(); });
        });
        worker.join();
        CHECK(!wrong_thread && !posted);
        lg::Later(window, 0.01f, [&] { ran_timer = App::HasActiveCallbacks(); });
        Pump(100);
        CHECK(posted && ran_timer && !App::HasActiveCallbacks());
        provider = static_cast<IRawElementProviderSimple*>(window.AutomationRoot());
        drop = static_cast<IDropTarget*>(window.NativeDropTarget());
        if (drop) drop->AddRef();
        CHECK(provider && drop);
        lg::Later(window, 0.02f, [&] { stale = true; });
        CHECK(window.Post([&] { stale = true; }));
        CHECK(DestroyWindow(child));
        child = nullptr;
        CHECK(dispatch.Post([] {}) == lg::PostResult::Closed);
        Pump(60);
        CHECK(!stale && !window.NativeHandle() && quits == 0);
    }
    CHECK(!App::ShutdownHosted());
    if (drop) drop->Release();
    CHECK(!App::CanShutdownHosted());
    if (provider) provider->Release();
    CHECK(App::CanShutdownHosted());
    App::Post([&] { stale = true; });
    // 同类测试窗口还在时注销失败。释放占用后必须允许重试，不能继续接收旧投递。
    HWND blocker = CreateWindowExW(0, L"LgRuntimeWindow", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, module, nullptr);
    CHECK(blocker && !App::ShutdownHosted() && !App::InitHosted());
    if (blocker) DestroyWindow(blocker);
    CHECK(App::ShutdownHosted() && App::ShutdownHosted());
    CHECK(App::InitHosted());
    bool ran = false;
    App::Post([&] { ran = App::HasActiveCallbacks() && !App::ShutdownHosted(); });
    Pump(40);
    CHECK(!stale && ran);
    {
        lg::Window window(L"Destructor");
        CHECK(window.NativeHandle());
        // 不访问系统剪贴板。校验宿主内的右键选区、键盘分发与销毁顺序。
        window.SetClientSize({160, 120});
        auto& surface = window.Root().Add<lg::GlassHost>();
        surface.Grow();
        auto& edit = surface.Add<lg::Input>();
        edit.Text(L"梁标注");
        auto& list = surface.Add<lg::Select>();
        list.Option(L"1", L"一").Option(L"2", L"二").Value(L"1");
        auto& box = surface.Add<lg::ComboBox>();
        box.Editable(false).Options({L"甲", L"乙"}).Value(L"甲");
        window.Layout();
        int escaped = 0;
        window.BindShortcut(L"Esc", [&] { ++escaped; });
        const lg::Point at{edit.AbsoluteBounds().x + 20, edit.AbsoluteBounds().y + 12};
        edit.Select(0, 1);
        window.MouseDown(at, lg::rt::kMouseRight, lg::rt::kMouseRight);
        window.MouseUp(at, 0, lg::rt::kMouseRight);
        auto* menu = window.ModalRoot();
        CHECK(menu && menu->AutomationType() == lg::AutomationControlType::Menu && edit.HasFocus());
        CHECK(edit.SelectionStart() == 0 && edit.SelectionEnd() == 1);
        if (menu) {
            const auto last = menu->AutomationItemBounds(4);
            CHECK(last.Right() <= 160 && last.Bottom() <= 120);
            CHECK(!menu->AutomationSelectIndex(3));
            CHECK(window.Char(L'X') && edit.Text() == L"梁标注");
            CHECK(window.DispatchKey(VK_END) && menu->AutomationSelectedIndex() == 4);
            CHECK(window.DispatchKey(VK_RETURN) && !window.ModalRoot() && edit.HasFocus());
            CHECK(edit.SelectionEnd() == 3);
        }
        edit.ReadOnly(true);
        CHECK(window.DispatchKey(VK_APPS) && window.ModalRoot());
        if (auto* readonly = window.ModalRoot()) {
            CHECK(!readonly->AutomationSelectIndex(0) && !readonly->AutomationSelectIndex(2));
            CHECK(window.DispatchKey(VK_DOWN) && readonly->AutomationSelectedIndex() == 1);
        }
        CHECK(window.DispatchKey(VK_ESCAPE) && !window.ModalRoot() && edit.HasFocus() && !escaped);
        list.Focus();
        CHECK(window.DispatchKey(VK_DOWN) && list.IsOpen());
        CHECK(window.DispatchKey(VK_ESCAPE) && !list.IsOpen() && !escaped);
        box.Focus();
        CHECK(window.DispatchKey(VK_DOWN) && box.IsOpen());
        CHECK(window.DispatchKey(VK_ESCAPE) && !box.IsOpen() && !escaped);
        CHECK(window.DispatchKey(VK_ESCAPE) && escaped == 1);
        edit.Focus();
        CHECK(window.DispatchKey(VK_APPS) && window.ModalRoot());
        window.LostFocus();
        CHECK(!window.ModalRoot() && !window.Focused());
        window.GainedFocus();
        CHECK(edit.HasFocus() && window.DispatchKey(VK_APPS));
        window.SetClientSize({320, 220});
        CHECK(!window.ModalRoot() && edit.HasFocus());
        edit.ReadOnly(false);
        edit.Select(0, 1);
        CHECK(window.DispatchKey(VK_APPS) && window.ModalRoot());
        edit.Text(L"新选区").Select(1, 1);
        CHECK(window.DispatchKey(VK_END) && window.DispatchKey(VK_RETURN));
        CHECK(!window.ModalRoot() && !edit.HasSelection());
        CHECK(window.DispatchKey(VK_APPS) && window.ModalRoot());
        surface.Clear();
        CHECK(!window.ModalRoot() && !window.Focused());
        window.Tick(0.016f);
    }
    CHECK(App::ShutdownHosted());
    DestroyWindow(shell);
    CHECK(UnregisterClassW(wc.lpszClassName, wc.hInstance));
    Pump(20);
    CHECK(quits == 0);
    CHECK(!App::Hosted());
    if (!failures) std::printf("HOSTED ALL PASS\n");
    return failures;
}
