// lg/runtime/Window.h —— 独立底层（第 3 阶段）：Win32 顶层窗口与消息循环。
// 渲染：D3D11（硬件，失败回退 WARP）→ DXGI 合成交换链（flip，预乘 alpha，帧延迟可等待对象）
//       → DirectComposition 视觉树；窗口 WS_EX_NOREDIRECTIONBITMAP，透明区域真正透明。
// 每帧只重画脏区（Present1 脏矩形，其余由 DXGI 保留上一帧）；设备丢失（D2DERR_RECREATE_TARGET /
// DXGI_ERROR_DEVICE_REMOVED）时整套重建并整窗重画。
// DPI：Per-Monitor v2；WM_DPICHANGED 按建议矩形重排，DIP 布局不变。
// 无边框（CaptionVisible(false)）：WM_NCCALCSIZE 去掉标题栏与边框但保留 WS_THICKFRAME
// （系统贴靠、阴影、最大化动画照常）；WM_NCHITTEST 给出 6 DIP 缩放边与调用方指定的标题区 / 窗口按钮
// （最大化按钮返回 HTMAXBUTTON，Win11 贴靠布局浮层可用；按钮区的非客户鼠标消息转回控件树）。
// 动画：消息循环在有脏区或动画时按帧延迟对象节拍渲染（≈ 垂直同步），空闲时阻塞等待消息（零开销）。
#pragma once
#include "Shader.h"
#include "Tree.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lg::rt {

// 无边框窗口里一个点属于什么区域（WM_NCHITTEST 映射）。
enum class HitZone : uint8_t { Client, Caption, Minimize, Maximize, Close };

struct WindowOptions {
    std::wstring title = L"LiquidGlass";
    int width = 1000;    // 客户区 DIP
    int height = 700;
    bool caption = true;     // false = 无边框（自绘标题栏）
    bool resizable = true;
    Color clear{0.0f, 0.0f, 0.0f, 0.0f};   // 每帧脏区底色（预乘前的直色；alpha 0 = 透明）
    // 弹出层（菜单 / 提示）：WS_POPUP + 不激活 + 置顶 + 不进任务栏；没有 DWM 边框与阴影（自绘），
    // 不注册拖放，关掉它不算"最后一个窗口"。owner 为宿主 HWND。
    bool popup = false;
    void* owner = nullptr;
    float corner_radius = 0.0f;   // > 0：Win11 圆角（DWMWCP_ROUND）；无边框小窗用
    void* parent = nullptr;
    void* frameTarget = nullptr;
};

// 投递结果：Accepted 仍可能在窗口关闭时被丢弃；Closed 的回调绝不执行。
enum class PostResult : uint8_t { Accepted, Closed };

// 可复制、跨线程的投递句柄：后台线程拿它把回调送回窗口所在的 UI 线程；窗口销毁后投递返回 Closed。
class UiDispatcher {
public:
    UiDispatcher() = default;
    PostResult Post(std::function<void()> fn) const;
    explicit operator bool() const noexcept { return !alive_.expired(); }

private:
    friend class Window;
    explicit UiDispatcher(std::weak_ptr<bool> alive) : alive_(std::move(alive)) {}
    std::weak_ptr<bool> alive_;
};

// 快捷键文本 "Ctrl+Shift+O" / "F5" / "Esc" / "Plus"：解析为虚拟键与修饰键；空串返回 true、vk = 0。
bool ParseChord(std::wstring_view text, uint32_t& vk, bool& ctrl, bool& shift, bool& alt);
// 当前按键（含实时修饰键状态）是否就是该组合。
bool ChordMatches(std::wstring_view text, uint32_t vk);

class Window : public Tree {
public:
    explicit Window(const WindowOptions& options = {});
    ~Window() override;

    bool Create();               // 建 HWND（不显示）；失败返回 false
    void Show(int show_command = 1 /* SW_SHOWNORMAL */);
    void Close();                // 发 WM_CLOSE（OnClosing 可否决）
    void* NativeHandle() const noexcept { return hwnd_; }
    void* FrameTarget() const noexcept { return hwnd_ && options_.frameTarget ? options_.frameTarget : hwnd_; }
    float Scale() const noexcept { return scale_; }
    uint32_t Dpi() const noexcept { return dpi_; }
    void Title(std::wstring_view title);
    void CaptionVisible(bool visible);
    bool CaptionVisible() const noexcept { return options_.caption; }
    void SetClearColor(Color c);
    // 无边框窗口的标题区判定（客户区 DIP → 区域）；不设时整窗为 Client。
    void SetCaptionHitTest(std::function<HitZone(Point)> fn) { caption_hit_ = std::move(fn); }
    bool Maximized() const noexcept;
    void Minimize();
    void ToggleMaximize();

    // 关闭前询问：返回 false 否决。关闭后通知。
    void OnClosing(std::function<bool()> fn) { closing_ = std::move(fn); }
    Connection BindClosed(std::function<void()> fn) { return closed_.Connect(std::move(fn)); }
    // 原始消息观察（不改变处理结果）。
    Connection BindNativeMessage(std::function<void(uint32_t, std::uintptr_t, std::intptr_t)> fn) {
        return native_.Connect(std::move(fn));
    }
    // 同上，订阅随窗口存活（不返回令牌）。
    void OnNativeMessage(std::function<void(uint32_t, std::uintptr_t, std::intptr_t)> fn) {
        native_keep_.push_back(native_.Connect(std::move(fn)));
    }
    // 激活 / 失活（WM_ACTIVATE）。
    Connection BindActivated(std::function<void(bool)> fn) { return activated_.Connect(std::move(fn)); }
    bool Active() const noexcept { return active_; }
    // 任意线程 → 本窗口的 UI 线程执行；窗口已销毁则丢弃。投递失败返回 false。
    bool Post(std::function<void()> fn);
    UiDispatcher Dispatcher() const { return UiDispatcher(alive_.load()); }

    // ---- 应用壳 ----
    void Hide();
    bool Visible() const noexcept;
    void OnShown(std::function<void()> fn) { shown_.Subscribe(std::move(fn)); }
    void MinSize(Size min_client_dip);   // 客户区最小尺寸（DIP）
    void Icon(int resource_id);          // 本 exe 的图标资源（大小两档）
    void ClearFocus() { HostSetFocus(nullptr); }
    void Invalidate() { HostInvalidate({}); }
    void GlowIntensity(float value) noexcept { glow_ = value; }   // 兼容旧壳的指针光晕强度（玻璃宿主自绘，窗口只记着）
    float GlowIntensity() const noexcept { return glow_; }
    const Theme& VisualTheme() const noexcept { return GetTheme(); }
    // 每帧回调（dt 秒）：返回 false 自动摘除；令牌析构 / 断开也摘除。有回调时窗口持续出帧。
    Connection OnFrame(std::function<bool(float)> fn);
    // 定时器（UI 线程，WM_TIMER）：返回非零 id；ClearTimer 后不再回调（回调里清自己也安全）。
    using TimerId = std::uintptr_t;
    TimerId SetTimeout(float seconds, std::function<void()> fn);
    TimerId SetInterval(float seconds, std::function<void()> fn);
    void ClearTimer(TimerId id);
    // 窗口快捷键：焦点控件没处理的键再匹配；Esc 先于焦点控件（组字中除外）。同一组合后绑定的覆盖前者，fn 为空即解绑。
    // 行内组字（输入法）期间不带 Ctrl / Alt 的组合不触发。
    void BindShortcut(std::wstring_view chord, std::function<void()> fn);
    // 测试 / 自动化：按 WM_KEYDOWN 同样的路径派发一个键（Esc 绑定 → 焦点控件 → 快捷键 → Tab）。
    bool DispatchKey(uint32_t vk);
    void LayoutNow() { Layout(); }

    // ---- 帧 ----
    bool NeedsFrame() const noexcept;   // 有脏区 / 待重排 / 动画
    bool RenderFrame();                 // 推进动画、重画脏区并呈现；设备丢失时重建
    void* FrameWaitable() const noexcept { return waitable_; }

    // ---- 背景着色层（独立 DirectComposition 层，位于 UI 之下）----
    // UI 交换链透明处透出它；玻璃 / 半透明控件叠在上面。播放时只重画这一层（低分辨率，合成器放大），
    // 控件树不重画；停住时没有定时器、没有渲染。enabled = false 释放整层。
    void Backdrop(const ShaderBackdrop& backdrop);
    const ShaderBackdrop& Backdrop() const noexcept { return backdrop_; }
    bool BackdropPlaying() const noexcept;          // 此刻是否按 max_fps 播放
    uint32_t BackdropWaitMs() const noexcept;       // 距下一帧背景的毫秒数；不需要渲染 = 0xFFFFFFFF
    bool RenderBackdrop();                          // 到期 / 需要补画时画一帧（消息循环调用）
    int BackdropFrames() const noexcept { return backdrop_frames_; }
    float BackdropTime() const noexcept { return backdrop_time_; }   // 已播放的着色器秒数（不含 params.time）
    // 测试：读回背景层当前画面中心附近一个像素（直色 0..1；没有该层返回 false）。
    bool BackdropProbe(float u, float v, Color* out);

    // ---- 测试 / 诊断 ----
    void SimulateDeviceLoss();          // 丢弃整套设备（下一帧重建）
    int DeviceGeneration() const noexcept { return device_generation_; }
    int FramesPresented() const noexcept { return frames_; }
    Rect LastPresentedDirty() const noexcept { return last_dirty_; }   // 物理像素
    bool UsingWarp() const noexcept { return warp_; }
    void* NativeDropTarget() const noexcept { return drop_target_; }   // IDropTarget*（测试直接驱动拖放）

    // ---- Host ----
    void* HostNativeHandle() const noexcept override { return hwnd_; }
    void HostInvalidate(const Rect& dirty) override;
    void HostAnimate(Control* control) override;
    Window* HostWindow() noexcept override { return this; }
    void HostImeCaretChanged() override { SyncImeCaret(); }
    uint32_t HostDragText(std::wstring_view text) override;
    int HostPopupMenu(std::span<const PopupMenuItem> items, Point window_dip, int tone = 0) override;

    // ---- IME（IMM32）----
    // 焦点控件 ImeInline() 时行内组字（隐藏系统组字窗，拼音交给 OnImeCompose）；否则用系统组字窗。
    // 候选窗跟随焦点控件的 ImeCaret；ImeEnabled() 为假（密码框）时摘掉输入法上下文。
    void SyncImeCaret();
    bool ImeDetached() const noexcept { return ime_detached_; }
    // 测试：用 ImeCaret 计算出的候选窗位置（客户区物理像素）。
    bool ImeCaretPixels(int* x, int* y, int* line_h) const;

    // ---- UI Automation（读屏 / 自动化）----
    // 讲述人等客户端发 WM_GETOBJECT 时才建节点；控件销毁 / 窗口销毁时断开。
    const std::wstring& TitleText() const noexcept { return options_.title; }
    void* AutomationRoot();                          // 测试：根 IRawElementProviderSimple*（已 AddRef，调用方 Release）
    static unsigned AutomationLiveProviders() noexcept;   // 测试：存活 provider 数（泄漏检查）
    void HostAutomationChanged(Control* control, AutomationChange what) override;
    void HostSetFocus(Control* control) override;
    void HostForget(Control* subtree) override;

    // 消息处理（窗口过程转发；测试可直接 SendMessage 到 NativeHandle）。
    std::intptr_t HandleMessage(uint32_t msg, std::uintptr_t wparam, std::intptr_t lparam);

private:
    friend struct WindowAccess;
    friend struct UiaNode;
    std::intptr_t UiaGetObject(std::uintptr_t wparam, std::intptr_t lparam);
    void UiaShutdown();
    void UiaForget(const Control* control);
    void UiaOnFocus();
    void* uia_state_ = nullptr;
    bool uia_shutting_down_ = false;
    struct Gpu;
    bool EnsureDevice();
    bool EnsureBackdropLayer();
    void ReleaseBackdropLayer();
    void DiscardDevice(bool lost = true);
    bool ResizeBuffers();
    void ApplyFrameStyle();
    void ScheduleHostedFrame();
    void RenderHostedFrame();
    bool hosted_rendering_ = false;
    bool hosted_pending_ = false;
    bool hosted_timer_ = false;
    Point ClientDip(std::intptr_t lparam) const;
    int NcHitTest(std::intptr_t lparam);
    void ForwardNcMouse(uint32_t msg, std::intptr_t lparam);
    void HandleImeComposition(std::intptr_t lparam);
    bool OnImeRequest(std::uintptr_t wparam, std::intptr_t lparam, std::intptr_t* result);
    bool ImeComposingFor(const Control* c) const noexcept { return c && (c->ImeComposing() || ime_native_target_.Get() == c); }

    WindowOptions options_;
    void* hwnd_ = nullptr;
    void* waitable_ = nullptr;
    void* drop_target_ = nullptr;   // IDropTarget（RegisterDragDrop，销毁时 Revoke）
    std::unique_ptr<Gpu> gpu_;
    std::unique_ptr<Painter> painter_;
    float scale_ = 1.0f;
    uint32_t dpi_ = 96;
    uint32_t px_w_ = 0, px_h_ = 0;
    bool full_present_ = true;       // 下一帧整屏呈现（新缓冲 / 重建后）
    bool interactive_move_ = false;  // WM_ENTERSIZEMOVE 到 WM_EXITSIZEMOVE：避免同步呈现阻塞拖动
    bool tracking_leave_ = false;
    bool nc_tracking_ = false;
    bool warp_ = false;
    int device_generation_ = 0;
    int frames_ = 0;
    Rect last_dirty_{};
    bool popup_open_ = false;            // HostPopupMenu 模态循环中（防重入）
    WeakRef<Control> ime_native_target_;   // 行内组字会话所属控件（STARTCOMPOSITION 到 END）
    bool ime_syncing_ = false;            // ImmSet* 会回投 IME 消息：防重入
    bool ime_detached_ = false;
    void* saved_ime_context_ = nullptr;
    int64_t last_tick_ = 0;
    ShaderBackdrop backdrop_{};
    bool backdrop_dirty_ = false;       // 需要补画一帧（参数 / 尺寸 / 设备变化）
    bool active_ = false;               // WM_ACTIVATE
    int64_t backdrop_last_ = 0;         // 上一帧背景时刻（0 = 未在播放）
    double backdrop_lag_ = 0.0;        // 定时唤醒相对目标帧时刻的误差（秒），不参与着色器计时
    float backdrop_time_ = 0.0f;
    int backdrop_frames_ = 0;
    std::function<HitZone(Point)> caption_hit_;
    std::function<bool()> closing_;
    Signal<> closed_;
    Signal<uint32_t, std::uintptr_t, std::intptr_t> native_;
    std::vector<Connection> native_keep_;
    Signal<bool> activated_;
    std::atomic<std::shared_ptr<bool>> alive_{std::make_shared<bool>(true)};

    // 应用壳
    bool TreeShortcut(uint32_t vk) override;
    bool RunShortcut(uint32_t vk, bool esc_only);
    void FireTimer(std::uintptr_t id);
    void RunFrameCallbacks(float dt);
    static void EraseFrame(void* self, uint64_t id);
    struct Shortcut {
        std::wstring chord;
        std::function<void()> fn;
    };
    struct Timer {
        std::uintptr_t id;
        bool repeat;
        std::shared_ptr<std::function<void()>> fn;
    };
    struct FrameFn {
        uint64_t id;
        std::shared_ptr<std::function<bool(float)>> fn;
    };
    std::vector<Shortcut> shortcuts_;
    std::vector<Timer> timers_;
    std::vector<FrameFn> frame_fns_;
    uint64_t next_frame_id_ = 1;
    std::uintptr_t next_timer_ = 0x100;
    std::shared_ptr<SignalAlive> frame_alive_;
    Size min_size_{};
    float glow_ = 0.0f;
    Signal<> shown_;
};

// 进程级：DPI 感知、COM、消息循环、跨线程投递。
class App {
public:
    static bool Init();                          // 幂等；Per-Monitor v2 DPI + COM STA
    // 宿主管理 DPI、OLE 与消息循环。在其 UI 线程初始化、预检及清理；失败可重试。
    static bool InitHosted();
    static bool CanShutdownHosted();
    static bool ShutdownHosted();
    static bool HasActiveCallbacks();
    static bool Hosted() noexcept;
    static bool Ensure() { return Init(); }      // 测试里没有 lg_main 时手动初始化
    static int Run();                            // 直到 Quit 或最后一个窗口关闭
    static void Quit(int code = 0);
    static void Post(std::function<void()> fn);  // 任意线程 → UI 线程执行
    static std::wstring AddFont(std::span<const std::byte> bytes);
    static std::wstring AddFont(std::wstring_view path);   // 注册字体文件，返回族名（失败为空）
    static bool PumpOnce(bool block);            // 处理一轮消息并渲染需要的帧；无窗口时返回 false（测试用）
};

}  // namespace lg::rt
