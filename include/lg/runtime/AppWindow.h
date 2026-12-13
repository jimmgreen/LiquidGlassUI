// lg/runtime/AppWindow.h —— 独立底层：应用窗口（lg::Window 在独立构建下就是它）。
// 在 Window（HWND + 合成 + 控件树）之上补应用壳：WindowSpec 建窗、竖排根面板 Root()、
// 激活 / 不激活地显示、模态弹出窗口（ShowPopup：内容借调用方的控件，跑嵌套消息循环直到关上）。
// Events: OnShown / OnClosing / BindActivated / OnNativeMessage（见 Window）
// Keys: 弹出窗口里 Esc 关闭
// Layout: Root() 为竖排 StackPanel，铺满客户区；子项横向拉伸，Grow 吃剩余高度
#pragma once
#include "Panel.h"
#include "Window.h"

#include <functional>
#include <memory>
#include <string>

namespace lg::rt {

// 旧壳兼容：背景装饰（独立构建由玻璃宿主自绘，窗口不画）与边框模式。
enum class Backdrop { None, Grid, Vignette, All };
enum class Frame { System, Client };

struct WindowSpec {
    std::wstring title;
    Size size{960.0f, 640.0f};     // 客户区 DIP
    Frame frame = Frame::Client;
    Backdrop backdrop = Backdrop::All;
    bool titleBar = true;          // false = 无边框（自绘或无标题栏）
    bool resizable = true;
    void* owner = nullptr;         // 所属窗口（HWND）：随它最小化、总在它上面、不进任务栏
    void* matchDpiHwnd = nullptr;  // 兼容字段（Per-Monitor v2 下各窗口自取 DPI）
    float cornerRadius = 0.0f;     // > 0：Win11 圆角
    void* parent = nullptr;        // 非空时创建 WS_CHILD，客户区由父窗排布
    void* frameTarget = nullptr;   // 标题栏操作发往这个外壳 HWND，默认操作自身
};

class AppWindow : public Window {
public:
    explicit AppWindow(std::wstring_view title);
    explicit AppWindow(WindowSpec spec);
    ~AppWindow() override;

    StackPanel& Root() { return *root_; }
    void Show(bool activate = true);
    using Window::Hide;

    // 模态弹出窗口：content 借用（不接管），挂在 anchor 下方（放不下翻到上方），宽 width DIP、高按内容。
    // 在里面按 Esc、点到外面（失活）或调 ClosePopup 关闭；返回前 closed 回调。嵌套调用直接返回。
    void ShowPopup(Control& content, const Control* anchor, float width = 260.0f, std::function<void()> closed = {});
    void ClosePopup() noexcept { popup_open_ = false; }
    bool PopupActive() const noexcept { return popup_open_; }

private:
    static WindowOptions OptionsOf(const WindowSpec& spec);
    StackPanel* root_ = nullptr;
    bool popup_open_ = false;
    bool in_popup_ = false;
};

}  // namespace lg::rt
