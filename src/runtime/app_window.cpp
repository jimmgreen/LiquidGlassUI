// app_window.cpp —— 应用窗口：WindowSpec → WindowOptions、竖排根面板、模态弹出窗口。
#include "lg/runtime/AppWindow.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace lg::rt {

WindowOptions AppWindow::OptionsOf(const WindowSpec& spec) {
    WindowOptions o;
    o.title = spec.title;
    o.width = static_cast<int>(std::lround(spec.size.w));
    o.height = static_cast<int>(std::lround(spec.size.h));
    o.caption = spec.titleBar;
    o.resizable = spec.resizable;
    o.owner = spec.owner;
    o.corner_radius = spec.cornerRadius;
    o.parent = spec.parent;
    o.frameTarget = spec.frameTarget;
    return o;
}

AppWindow::AppWindow(std::wstring_view title) : AppWindow(WindowSpec{.title = std::wstring(title)}) {}

AppWindow::AppWindow(WindowSpec spec) : Window(OptionsOf(spec)) {
    root_ = &EmplaceRoot<StackPanel>();
    Create();   // 句柄立刻可用：窗口框挂钩子、定时器、图标都在 Show 之前
}

AppWindow::~AppWindow() { popup_open_ = false; }

void AppWindow::Show(bool activate) { Window::Show(activate ? SW_SHOWNORMAL : SW_SHOWNOACTIVATE); }

void AppWindow::ShowPopup(Control& content, const Control* anchor, float width, std::function<void()> closed) {
    if (App::Hosted() || in_popup_ || !NativeHandle()) return;
    in_popup_ = true;
    popup_open_ = true;

    WindowOptions o;
    o.title = TitleText();
    o.caption = false;
    o.resizable = false;
    o.owner = NativeHandle();
    o.corner_radius = 18.0f;
    o.width = static_cast<int>(std::lround(width));
    auto pop = std::make_unique<Window>(o);
    pop->SetTheme(GetTheme());
    pop->SetBorrowedRoot(&content);
    const float h = std::clamp(pop->MeasureRoot(width).h, 40.0f, 900.0f);
    pop->SetClientSize({width, h});

    // 位置：锚点下方左对齐（屏幕像素）；下方放不下翻到上方，再夹进工作区。
    HWND owner = static_cast<HWND>(NativeHandle());
    const float s = Scale();
    const Rect a = anchor ? anchor->AbsoluteBounds() : Rect{0.0f, 0.0f, ClientSize().w, 0.0f};
    POINT tl{static_cast<LONG>(std::lround(a.x * s)), static_cast<LONG>(std::lround(a.y * s))};
    POINT br{static_cast<LONG>(std::lround(a.Right() * s)), static_cast<LONG>(std::lround(a.Bottom() * s))};
    ClientToScreen(owner, &tl);
    ClientToScreen(owner, &br);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(tl, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT work = mi.rcWork;
    if (!pop->Create()) {
        in_popup_ = popup_open_ = false;
        return;
    }
    const float ps = pop->Scale();
    const LONG pw = static_cast<LONG>(std::lround(width * ps));
    const LONG ph = static_cast<LONG>(std::lround(h * ps));
    const LONG gap = static_cast<LONG>(std::lround(6.0f * ps));
    LONG x = tl.x;
    LONG y = br.y + gap;
    if (y + ph > work.bottom && tl.y - gap - ph >= work.top) y = tl.y - gap - ph;
    x = std::clamp<LONG>(x, work.left, std::max<LONG>(work.left, work.right - pw));
    y = std::clamp<LONG>(y, work.top, std::max<LONG>(work.top, work.bottom - ph));
    SetWindowPos(static_cast<HWND>(pop->NativeHandle()), HWND_TOP, x, y, pw, ph, SWP_NOACTIVATE);

    pop->BindShortcut(L"Esc", [this] { popup_open_ = false; });
    Connection deactivate = pop->BindActivated([this](bool on) {
        if (!on) popup_open_ = false;   // 点到外面 / 切走
    });
    pop->Show(SW_SHOWNORMAL);
    while (popup_open_ && Visible()) {
        if (!App::PumpOnce(true)) {
            PostQuitMessage(0);   // 退出请求留给外层循环
            break;
        }
    }
    popup_open_ = false;
    deactivate.Disconnect();
    pop->SetBorrowedRoot(nullptr);   // 先还内容，再销毁窗口
    pop.reset();
    if (owner) SetForegroundWindow(owner);
    in_popup_ = false;
    if (closed) closed();
}

}  // namespace lg::rt
