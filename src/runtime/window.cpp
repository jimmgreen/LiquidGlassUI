// window.cpp —— lg::rt::Window / App：Win32 窗口、合成交换链渲染、输入翻译、消息循环。
#include "lg/runtime/Window.h"
#include "lg/runtime/Painter.h"
#include "lg/runtime/Panel.h"
#include "lg/runtime/Text.h"
#include "shader_effect.h"
#include "hosted.h"

#include <windows.h>
#include <windowsx.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi1_3.h>
#include <imm.h>
#include <shellapi.h>
#include <shlobj.h>
#include <ole2.h>
#include <wrl/client.h>

#include <algorithm>
#include <functional>
#include <cstdio>
#include <cmath>
#include <deque>
#include <mutex>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace lg::rt {

// 窗口过程在 CreateWindowExW 返回前就会收到消息：WM_NCCREATE 时绑定句柄。
struct WindowAccess {
    static void Attach(Window& w, void* hwnd) { w.hwnd_ = hwnd; }
};

namespace {

constexpr wchar_t kClassName[] = L"LgRuntimeWindow";
constexpr UINT kMsgPost = WM_APP + 0x31;
constexpr UINT kMsgFrame = WM_APP + 0x32;
constexpr UINT_PTR kFrameTimer = 0x4C470001;
constexpr UINT_PTR kSizeMoveTimer = 0x4C47;

std::vector<Window*>& Windows() {
    static std::vector<Window*> list;
    return list;
}
std::atomic<DWORD> g_ui_thread{0};
std::atomic<bool> g_hosted{false};
std::atomic<unsigned> g_objects{0};
std::mutex g_post_mutex;
std::deque<std::function<void()>> g_posts;
HWND g_dispatcher = nullptr;
HINSTANCE g_class_module = nullptr;
bool g_closing = false;
bool g_cleanup_active = false;
bool g_quit = false;
int g_exit_code = 0;

int64_t Now() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
double TickSeconds(int64_t ticks) {
    static const double freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart);
    }();
    return static_cast<double>(ticks) / freq;
}

ComPtr<ID2D1Factory3> g_factory;
ID2D1Factory3* SharedFactory() {
    auto& factory = g_factory;
    if (!factory) {
        D2D1_FACTORY_OPTIONS fo{};
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory3), &fo,
                          reinterpret_cast<void**>(factory.GetAddressOf()));
    }
    return factory.Get();
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    detail::NativeCallback callback;
    if (msg == kMsgPost && hwnd == g_dispatcher) {
        // 消息本身不带函数地址。关闭时只需清掉本库的队列，不碰宿主线程消息。
        std::function<void()> fn;
        {
            std::lock_guard lock(g_post_mutex);
            if (g_posts.empty() || g_closing) return 0;
            fn = std::move(g_posts.front());
            g_posts.pop_front();
        }
        if (fn) fn();
        return 0;
    }
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        if (auto* w = static_cast<Window*>(cs->lpCreateParams)) WindowAccess::Attach(*w, hwnd);
    }
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCDESTROY) SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    if (!self || msg == WM_NCDESTROY) return DefWindowProcW(hwnd, msg, wp, lp);
    return static_cast<LRESULT>(self->HandleMessage(msg, static_cast<std::uintptr_t>(wp), static_cast<std::intptr_t>(lp)));
}

bool RegisterClassOnce() {
    if (g_class_module) return true;
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            kClassName, &wc.hInstance)) return false;
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.lpszClassName = kClassName;
    wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    if (!RegisterClassExW(&wc)) return false;
    g_class_module = wc.hInstance;
    return true;
}

uint32_t ButtonsOf(WPARAM wp) {
    uint32_t b = 0;
    if (wp & MK_LBUTTON) b |= kMouseLeft;
    if (wp & MK_RBUTTON) b |= kMouseRight;
    if (wp & MK_SHIFT) b |= kMouseShift;
    if (wp & MK_CONTROL) b |= kMouseControl;
    if (wp & MK_MBUTTON) b |= kMouseMiddle;
    return b;
}

LPCWSTR CursorId(CursorShape s) {
    switch (s) {
    case CursorShape::IBeam: return reinterpret_cast<LPCWSTR>(IDC_IBEAM);
    case CursorShape::Hand: return reinterpret_cast<LPCWSTR>(IDC_HAND);
    case CursorShape::SizeWE: return reinterpret_cast<LPCWSTR>(IDC_SIZEWE);
    case CursorShape::SizeNS: return reinterpret_cast<LPCWSTR>(IDC_SIZENS);
    case CursorShape::SizeNWSE: return reinterpret_cast<LPCWSTR>(IDC_SIZENWSE);
    case CursorShape::SizeNESW: return reinterpret_cast<LPCWSTR>(IDC_SIZENESW);
    case CursorShape::SizeAll: return reinterpret_cast<LPCWSTR>(IDC_SIZEALL);
    case CursorShape::Cross: return reinterpret_cast<LPCWSTR>(IDC_CROSS);
    default: return reinterpret_cast<LPCWSTR>(IDC_ARROW);
    }
}

}  // namespace

// ---- OLE 拖放目标：CF_HDROP 文件 / CF_UNICODETEXT 文本 → Tree；外壳拖动图像交给 IDropTargetHelper ----
namespace {

std::vector<std::wstring> FilesOf(IDataObject* data) {
    std::vector<std::wstring> out;
    if (!data) return out;
    FORMATETC fe{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM sm{};
    if (FAILED(data->GetData(&fe, &sm))) return out;
    if (auto drop = static_cast<HDROP>(GlobalLock(sm.hGlobal))) {
        const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n; ++i) {
            const UINT len = DragQueryFileW(drop, i, nullptr, 0);
            std::wstring path(len, L'\0');
            DragQueryFileW(drop, i, path.data(), len + 1);
            out.push_back(std::move(path));
        }
        GlobalUnlock(sm.hGlobal);
    }
    ReleaseStgMedium(&sm);
    return out;
}

bool TextOf(IDataObject* data, std::wstring* text) {
    if (!data) return false;
    FORMATETC fe{CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    if (!text) return data->QueryGetData(&fe) == S_OK;
    STGMEDIUM sm{};
    if (FAILED(data->GetData(&fe, &sm))) return false;
    if (auto p = static_cast<const wchar_t*>(GlobalLock(sm.hGlobal))) {
        *text = p;
        GlobalUnlock(sm.hGlobal);
    }
    ReleaseStgMedium(&sm);
    return true;
}

class DropTarget final : public IDropTarget {
public:
    DropTarget(Window* w, HWND hwnd) : window_(w), hwnd_(hwnd) {
        ++g_objects;
        CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper_));
    }
    ~DropTarget() { --g_objects; }
    void Detach() { window_ = nullptr; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *out = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        detail::NativeCallback callback;
        const LONG n = InterlockedDecrement(&refs_);
        if (n == 0) delete this;
        return static_cast<ULONG>(n);
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        detail::NativeCallback callback;
        files_ = FilesOf(data);
        has_text_ = files_.empty() && TextOf(data, nullptr);
        if (helper_) {
            POINT p{pt.x, pt.y};
            helper_->DragEnter(hwnd_, data, &p, *effect);
        }
        return Over(pt, effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD* effect) override {
        detail::NativeCallback callback;
        if (helper_) {
            POINT p{pt.x, pt.y};
            helper_->DragOver(&p, *effect);
        }
        return Over(pt, effect);
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        detail::NativeCallback callback;
        if (helper_) helper_->DragLeave();
        if (window_) window_->FileDragLeave();
        files_.clear();
        has_text_ = false;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        detail::NativeCallback callback;
        if (helper_) {
            POINT p{pt.x, pt.y};
            helper_->Drop(data, &p, *effect);
        }
        const DWORD allowed = *effect;
        *effect = DROPEFFECT_NONE;
        if (!window_) return S_OK;
        const Point at = Client(pt);
        std::vector<std::wstring> files = FilesOf(data);
        std::wstring text;
        if (!files.empty()) {
            if (window_->FileDrop(at, files)) *effect = allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : (allowed & DROPEFFECT_LINK);
        } else if (TextOf(data, &text)) {
            window_->FileDragLeave();
            if (window_->TextDrop(at, text)) *effect = allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : (allowed & DROPEFFECT_MOVE);
        }
        files_.clear();
        has_text_ = false;
        return S_OK;
    }

private:
    Point Client(POINTL pt) const {
        POINT p{pt.x, pt.y};
        ScreenToClient(hwnd_, &p);
        const float s = window_ ? window_->Scale() : 1.0f;
        return {p.x / s, p.y / s};
    }
    HRESULT Over(POINTL pt, DWORD* effect) {
        const DWORD allowed = *effect;
        *effect = DROPEFFECT_NONE;
        if (!window_) return S_OK;
        const Point at = Client(pt);
        if (!files_.empty()) {
            if (window_->FileDragOver(at, files_)) *effect = allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : (allowed & DROPEFFECT_LINK);
        } else if (has_text_ && window_->TextDragOver(at)) {
            *effect = allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : (allowed & DROPEFFECT_MOVE);
        }
        return S_OK;
    }

    LONG refs_ = 1;
    Window* window_;
    HWND hwnd_;
    ComPtr<IDropTargetHelper> helper_;
    std::vector<std::wstring> files_;
    bool has_text_ = false;
};

}  // namespace

// ---- GPU 资源 ----
struct Window::Gpu {
    // 同一宿主 UI 线程共用设备，绘制上下文、交换链和合成目标仍严格按窗口持有。
    struct Devices {
        ComPtr<ID3D11Device> d3d;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<ID2D1Device2> d2d;
        bool warp = false;
    } devices;

    static Devices& HostedDevices() {
        static detail::UiCache<Devices> cache;
        return cache.Get();
    }
    ComPtr<ID2D1DeviceContext2> dc;
    ComPtr<IDXGISwapChain2> swap;
    ComPtr<ID2D1Bitmap1> target;
    ComPtr<IDCompositionDevice> dcomp;
    ComPtr<IDCompositionTarget> dtarget;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<IDCompositionVisual> root;        // 容器：背景层在下，UI 层在上
    // 背景着色层（Window::Backdrop）
    ComPtr<IDCompositionVisual> back_visual;
    ComPtr<IDXGISwapChain1> back_swap;
    ComPtr<ID2D1Bitmap1> back_target;
    ComPtr<ID2D1Effect> back_effect;
    UINT back_w = 0, back_h = 0;
    float back_dpi = 0.0f;
};

namespace {
// 系统"在 Windows 中显示动画"（SPI_GETCLIENTAREAANIMATION）；WM_SETTINGCHANGE 时刷新。
bool g_system_motion = true;
bool g_system_motion_read = false;
bool SystemMotion() {
    if (!g_system_motion_read) {
        BOOL on = TRUE;
        if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) g_system_motion = on != FALSE;
        g_system_motion_read = true;
    }
    return g_system_motion;
}
}  // namespace

Window::Window(const WindowOptions& options) : options_(options), painter_(std::make_unique<Painter>()) {
    SetClientSize({static_cast<float>(options.width), static_cast<float>(options.height)});
    ++g_objects;
}

Window::~Window() {
    detail::NativeCallback callback;
    if (frame_alive_) frame_alive_->signal = nullptr;   // OnFrame 令牌之后断开成为 no-op
    alive_.store(nullptr);
    if (drop_target_) {
        static_cast<DropTarget*>(static_cast<IDropTarget*>(drop_target_))->Detach();
        RevokeDragDrop(static_cast<HWND>(hwnd_));
        drop_target_ = nullptr;
    }
    UiaShutdown();   // 析构路径先摘 GWLP_USERDATA，WM_DESTROY 到不了 HandleMessage：这里先断开 provider
    if (hwnd_) {
        SetWindowLongPtrW(static_cast<HWND>(hwnd_), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(hwnd_));
        hwnd_ = nullptr;
    }
    auto& list = Windows();
    list.erase(std::remove(list.begin(), list.end(), this), list.end());
    DiscardDevice(false);
    --g_objects;
}

bool Window::Create() {
    if (!App::Init()) return false;
    if (hwnd_) return true;
    const HWND parent = static_cast<HWND>(options_.parent);
    const HWND frame = static_cast<HWND>(options_.frameTarget);
    if ((parent && (options_.popup || GetWindowThreadProcessId(parent, nullptr) != GetCurrentThreadId())) ||
        (frame && (!parent || GetWindowThreadProcessId(frame, nullptr) != GetCurrentThreadId()))) return false;
    if (!RegisterClassOnce()) return false;
    if (!alive_.load()) alive_.store(std::make_shared<bool>(true));
    uia_shutting_down_ = false;
    DWORD style = options_.resizable ? WS_OVERLAPPEDWINDOW : (WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX));
    DWORD ex = WS_EX_NOREDIRECTIONBITMAP;
    if (parent) {
        style = WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
        options_.caption = false;
        if (!frame) options_.resizable = false;
    } else if (options_.popup) {
        style = WS_POPUP;
        ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE;
        options_.caption = false;
        options_.resizable = false;
    }
    // 先按 96 DPI 建，WM_CREATE 后按所在显示器 DPI 调整客户区。
    const int pos = parent ? 0 : CW_USEDEFAULT;
    HWND hwnd = CreateWindowExW(ex, kClassName, options_.title.c_str(), style, pos, pos, options_.width,
                                options_.height, parent ? parent : static_cast<HWND>(options_.owner), nullptr, g_class_module, this);
    if (!hwnd) {
        hwnd_ = nullptr;
        return false;
    }
    hwnd_ = hwnd;
    Windows().push_back(this);
    if (!options_.popup) {
        auto* target = new DropTarget(this, hwnd);
        if (SUCCEEDED(RegisterDragDrop(hwnd, target))) drop_target_ = target;
        target->Release();   // 注册成功时 OLE 持有引用
    }
    dpi_ = GetDpiForWindow(hwnd);
    scale_ = static_cast<float>(dpi_) / 96.0f;
    if (parent) {
        RECT rc{};
        GetClientRect(parent, &rc);
        SetWindowPos(hwnd, nullptr, 0, 0, rc.right, rc.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
        SetClientSize({px_w_ / scale_, px_h_ / scale_});
        return true;
    }
    if (options_.popup) {
        // 弹出层自绘圆角与阴影：关掉 Win11 的系统圆角裁剪与 DWM 过渡动画。
        const DWORD corner = 1;   // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
        const BOOL no_transition = TRUE;
        DwmSetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &no_transition, sizeof(no_transition));
        return true;
    }
    if (options_.corner_radius > 0.0f) {
        const DWORD corner = 2;   // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
    }
    ApplyFrameStyle();
    // 客户区 = options DIP × scale。
    RECT r{0, 0, static_cast<LONG>(std::lround(options_.width * scale_)), static_cast<LONG>(std::lround(options_.height * scale_))};
    if (options_.caption) AdjustWindowRectExForDpi(&r, style, FALSE, WS_EX_NOREDIRECTIONBITMAP, dpi_);
    SetWindowPos(hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    return true;
}

void Window::ApplyFrameStyle() {
    HWND hwnd = static_cast<HWND>(hwnd_);
    if (!hwnd || options_.parent) return;
    // 无边框：DWM 阴影靠 1px 外延维持（客户区仍全部可画）。
    const MARGINS m = options_.caption ? MARGINS{0, 0, 0, 0} : MARGINS{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &m);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void Window::Show(int cmd) {
    if (!hwnd_ && !Create()) return;
    ShowWindow(static_cast<HWND>(hwnd_), cmd);
    HostInvalidate({});
    shown_.Emit();
}

void Window::Hide() {
    if (hwnd_) ShowWindow(static_cast<HWND>(hwnd_), SW_HIDE);
}

bool Window::Visible() const noexcept { return hwnd_ && IsWindowVisible(static_cast<HWND>(hwnd_)); }

void Window::MinSize(Size min_client_dip) { min_size_ = min_client_dip; }

void Window::Icon(int resource_id) {
    if (!hwnd_ && !Create()) return;
    HWND hwnd = static_cast<HWND>(hwnd_);
    HINSTANCE inst = GetModuleHandleW(nullptr);
    const int big = GetSystemMetricsForDpi(SM_CXICON, dpi_);
    const int little = GetSystemMetricsForDpi(SM_CXSMICON, dpi_);
    if (HANDLE h = LoadImageW(inst, MAKEINTRESOURCEW(resource_id), IMAGE_ICON, big, big, LR_DEFAULTCOLOR | LR_SHARED))
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(h));
    if (HANDLE h = LoadImageW(inst, MAKEINTRESOURCEW(resource_id), IMAGE_ICON, little, little, LR_DEFAULTCOLOR | LR_SHARED))
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(h));
}

// ---- 每帧回调 / 定时器 / 快捷键 ----

Connection Window::OnFrame(std::function<bool(float)> fn) {
    if (!fn) return {};
    if (!frame_alive_) {
        frame_alive_ = std::make_shared<SignalAlive>();
        frame_alive_->signal = this;
    }
    const uint64_t id = next_frame_id_++;
    frame_fns_.push_back({id, std::make_shared<std::function<bool(float)>>(std::move(fn))});
    HostInvalidate({});   // 唤醒帧循环
    return Connection(&Window::EraseFrame, this, id, frame_alive_);
}

void Window::EraseFrame(void* self, uint64_t id) {
    auto& v = static_cast<Window*>(self)->frame_fns_;
    v.erase(std::remove_if(v.begin(), v.end(), [id](const FrameFn& f) { return f.id == id; }), v.end());
}

void Window::RunFrameCallbacks(float dt) {
    if (frame_fns_.empty()) return;
    const std::vector<FrameFn> snapshot = frame_fns_;
    for (const FrameFn& f : snapshot) {
        const bool present = std::any_of(frame_fns_.begin(), frame_fns_.end(), [&](const FrameFn& x) { return x.id == f.id; });
        if (!present) continue;   // 前一个回调摘掉了它
        if (!(*f.fn)(dt)) EraseFrame(this, f.id);
    }
}

Window::TimerId Window::SetTimeout(float seconds, std::function<void()> fn) {
    if (!fn || (!hwnd_ && !Create())) return 0;
    const std::uintptr_t id = next_timer_++;
    const UINT ms = static_cast<UINT>(std::max<long>(USER_TIMER_MINIMUM, std::lround(seconds * 1000.0f)));
    if (!SetTimer(static_cast<HWND>(hwnd_), id, ms, nullptr)) return 0;
    timers_.push_back({id, false, std::make_shared<std::function<void()>>(std::move(fn))});
    return id;
}

Window::TimerId Window::SetInterval(float seconds, std::function<void()> fn) {
    const TimerId id = SetTimeout(seconds, std::move(fn));
    if (id) timers_.back().repeat = true;
    return id;
}

void Window::ClearTimer(TimerId id) {
    if (!id) return;
    auto it = std::find_if(timers_.begin(), timers_.end(), [id](const Timer& t) { return t.id == id; });
    if (it == timers_.end()) return;
    if (hwnd_) KillTimer(static_cast<HWND>(hwnd_), id);
    timers_.erase(it);
}

void Window::FireTimer(std::uintptr_t id) {
    auto it = std::find_if(timers_.begin(), timers_.end(), [id](const Timer& t) { return t.id == id; });
    if (it == timers_.end()) {
        KillTimer(static_cast<HWND>(hwnd_), id);
        return;
    }
    std::shared_ptr<std::function<void()>> fn = it->fn;   // 回调里清掉 / 再设定时器都安全
    if (!it->repeat) {
        KillTimer(static_cast<HWND>(hwnd_), id);
        timers_.erase(it);
    }
    if (fn && *fn) (*fn)();
}

void Window::BindShortcut(std::wstring_view chord, std::function<void()> fn) {
    uint32_t vk = 0;
    bool c = false, s = false, a = false;
    if (!ParseChord(chord, vk, c, s, a) || vk == 0) return;
    // 同一组合（写法可能不同）后绑定的覆盖前者。
    shortcuts_.erase(std::remove_if(shortcuts_.begin(), shortcuts_.end(),
                                    [&](const Shortcut& x) {
                                        uint32_t v2 = 0;
                                        bool c2 = false, s2 = false, a2 = false;
                                        return ParseChord(x.chord, v2, c2, s2, a2) && v2 == vk && c2 == c && s2 == s && a2 == a;
                                    }),
                     shortcuts_.end());
    if (fn) shortcuts_.push_back({std::wstring(chord), std::move(fn)});
}

bool Window::RunShortcut(uint32_t vk, bool esc_only) {
    if (esc_only && vk != VK_ESCAPE) return false;
    const bool ime_inline = Focused() && Focused()->ImeInline();
    for (const Shortcut& s : shortcuts_) {
        if (ime_inline) {
            uint32_t want = 0;
            bool c = false, sh = false, a = false;
            if (!ParseChord(s.chord, want, c, sh, a) || (!c && !a && want != VK_ESCAPE)) continue;   // 打字的键留给输入框
        }
        if (ChordMatches(s.chord, vk) && s.fn) {
            const std::function<void()> fn = s.fn;   // 回调可能改绑快捷键
            fn();
            return true;
        }
    }
    return false;
}

bool Window::TreeShortcut(uint32_t vk) { return RunShortcut(vk, false); }

bool Window::DispatchKey(uint32_t vk) {
    if (ModalRoot() || (vk == VK_ESCAPE && Focused() && Focused()->CanInteract() && Focused()->HandlesEscape())) {
        if ((vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_TAB) && ImeComposingFor(Focused())) return false;
    } else if (vk == VK_ESCAPE && !ImeComposingFor(Focused()) && RunShortcut(VK_ESCAPE, true)) return true;
    return KeyDown(vk, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
}

void Window::Close() {
    if (auto hwnd = static_cast<HWND>(FrameTarget())) PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

void Window::Title(std::wstring_view title) {
    options_.title.assign(title);
    if (hwnd_) SetWindowTextW(static_cast<HWND>(hwnd_), options_.title.c_str());
}

void Window::CaptionVisible(bool visible) {
    if (options_.caption == visible) return;
    options_.caption = visible;
    ApplyFrameStyle();
}

void Window::SetClearColor(Color c) {
    options_.clear = c;
    HostInvalidate({});
}

bool Window::Maximized() const noexcept { return hwnd_ && IsZoomed(static_cast<HWND>(FrameTarget())); }
void Window::Minimize() {
    if (hwnd_) ShowWindow(static_cast<HWND>(FrameTarget()), SW_MINIMIZE);
}
void Window::ToggleMaximize() {
    if (hwnd_) ShowWindow(static_cast<HWND>(FrameTarget()), Maximized() ? SW_RESTORE : SW_MAXIMIZE);
}

// ---- 设备 ----

bool Window::EnsureDevice() {
    if (gpu_ && gpu_->target) return true;
    if (!hwnd_ || px_w_ == 0 || px_h_ == 0) return false;
    if (!gpu_) {
        auto g = std::make_unique<Gpu>();
        auto& devices = g->devices;
        auto* cache = App::Hosted() ? &Gpu::HostedDevices() : nullptr;
        if (cache && cache->d3d && SUCCEEDED(cache->d3d->GetDeviceRemovedReason())) {
            devices = *cache;
            if (FAILED(devices.d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &g->dc)))
                g->dc.Reset();
        }
        if (!g->dc) {
            // 驱动重置或共享设备无法创建上下文时，当前窗口立即尝试新设备。
            if (cache) *cache = {};
            devices = {};
            const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
            HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                           D3D11_SDK_VERSION, &devices.d3d, nullptr, nullptr);
            if (FAILED(hr)) {
                devices.warp = true;
                hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0,
                                       D3D11_SDK_VERSION, &devices.d3d, nullptr, nullptr);
            }
            if (FAILED(hr) || FAILED(devices.d3d.As(&devices.dxgi))) return false;
            ID2D1Factory3* f = SharedFactory();
            if (!f || FAILED(f->CreateDevice(devices.dxgi.Get(), &devices.d2d)) ||
                FAILED(devices.d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &g->dc)))
                return false;
        }
        g->dc->SetDpi(96.0f, 96.0f);   // 坐标换算由 Painter 的 scale 负责
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(devices.dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = px_w_;
        sd.Height = px_h_;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        ComPtr<IDXGISwapChain1> sc1;
        if (FAILED(factory->CreateSwapChainForComposition(devices.d3d.Get(), &sd, nullptr, &sc1)) || FAILED(sc1.As(&g->swap))) return false;
        g->swap->SetMaximumFrameLatency(1);
        waitable_ = g->swap->GetFrameLatencyWaitableObject();
        if (FAILED(DCompositionCreateDevice(devices.dxgi.Get(), IID_PPV_ARGS(&g->dcomp))) ||
            FAILED(g->dcomp->CreateTargetForHwnd(static_cast<HWND>(hwnd_), TRUE, &g->dtarget)) ||
            FAILED(g->dcomp->CreateVisual(&g->visual)) || FAILED(g->visual->SetContent(g->swap.Get())) ||
            FAILED(g->dcomp->CreateVisual(&g->root)) || FAILED(g->root->AddVisual(g->visual.Get(), FALSE, nullptr)) ||
            FAILED(g->dtarget->SetRoot(g->root.Get())) || FAILED(g->dcomp->Commit())) {
            if (waitable_) CloseHandle(static_cast<HANDLE>(waitable_));
            waitable_ = nullptr;
            return false;
        }
        warp_ = devices.warp;
        if (cache && !cache->d3d) *cache = devices;
        gpu_ = std::move(g);
        ++device_generation_;
        backdrop_dirty_ = backdrop_.enabled;   // 新设备：背景层重建并补画
        full_present_ = true;
        HostInvalidate({});
    }
    ComPtr<IDXGISurface> surface;
    if (FAILED(gpu_->swap->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;
    const D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    if (FAILED(gpu_->dc->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &gpu_->target))) return false;
    gpu_->dc->SetTarget(gpu_->target.Get());
    return true;
}

void Window::DiscardDevice(bool lost) {
    if (lost && gpu_ && App::Hosted()) {
        auto& cache = Gpu::HostedDevices();
        // 其他窗口可能已换成新设备，不能被旧窗口迟到的丢失通知清空。
        if (cache.d3d.Get() == gpu_->devices.d3d.Get()) cache = {};
    }
    if (gpu_ && gpu_->dc) gpu_->dc->SetTarget(nullptr);
    if (waitable_) {
        CloseHandle(static_cast<HANDLE>(waitable_));
        waitable_ = nullptr;
    }
    gpu_.reset();
    full_present_ = true;
}

void Window::SimulateDeviceLoss() {
    DiscardDevice();
    HostInvalidate({});
}

bool Window::ResizeBuffers() {
    if (!gpu_) return true;   // 下次 EnsureDevice 按新尺寸建
    gpu_->dc->SetTarget(nullptr);
    gpu_->target.Reset();
    const HRESULT hr = gpu_->swap->ResizeBuffers(0, px_w_, px_h_, DXGI_FORMAT_UNKNOWN,
                                                 DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
    if (FAILED(hr)) {
        DiscardDevice();
        return false;
    }
    full_present_ = true;
    return true;
}

// ---- 背景着色层 ----

void Window::Backdrop(const ShaderBackdrop& backdrop) {
    const bool was = backdrop_.enabled;
    backdrop_ = backdrop;
    backdrop_.max_fps = std::clamp(backdrop_.max_fps, 1.0f, 60.0f);
    backdrop_.resolution = std::clamp(backdrop_.resolution, 0.25f, 1.0f);
    if (!backdrop_.enabled) {
        if (was) ReleaseBackdropLayer();
        backdrop_dirty_ = false;
        backdrop_last_ = 0;
        return;
    }
    backdrop_dirty_ = true;
    if (App::Hosted()) ScheduleHostedFrame();
    else if (hwnd_) PostMessageW(static_cast<HWND>(hwnd_), WM_NULL, 0, 0);
}

bool Window::BackdropPlaying() const noexcept {
    if (!backdrop_.enabled || backdrop_.speed <= 0.0f || !hwnd_ || px_w_ == 0 || px_h_ == 0) return false;
    if (IsIconic(static_cast<HWND>(hwnd_)) || !IsWindowVisible(static_cast<HWND>(hwnd_))) return false;
    if (backdrop_.pause_inactive && !active_) return false;
    if (backdrop_.follow_system_motion && !SystemMotion()) return false;
    return true;
}

uint32_t Window::BackdropWaitMs() const noexcept {
    if (!backdrop_.enabled || !hwnd_ || px_w_ == 0 || px_h_ == 0) return INFINITE;
    if (backdrop_dirty_) return 0;
    if (!BackdropPlaying()) return INFINITE;
    if (!backdrop_last_) return 0;
    const double interval = 1.0 / backdrop_.max_fps;
    const double left = interval - backdrop_lag_ - TickSeconds(Now() - backdrop_last_);
    return left <= 0.0005 ? 0u : static_cast<uint32_t>(std::ceil(left * 1000.0 - 0.5));
}

bool Window::EnsureBackdropLayer() {
    if (!EnsureDevice()) return false;
    Gpu& g = *gpu_;
    const float res = backdrop_.resolution;
    const UINT bw = std::max<UINT>(1, static_cast<UINT>(std::ceil(px_w_ * res)));
    const UINT bh = std::max<UINT>(1, static_cast<UINT>(std::ceil(px_h_ * res)));
    if (!g.back_effect) {
        g.back_effect.Attach(CreateShaderEffect(g.dc.Get()));
        if (!g.back_effect) return false;   // 设备跑不了着色器：不建层（UI 照常）
    }
    if (!g.back_swap) {
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(g.devices.dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = bw;
        sd.Height = bh;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        if (FAILED(factory->CreateSwapChainForComposition(g.devices.d3d.Get(), &sd, nullptr, &g.back_swap))) return false;
        if (FAILED(g.dcomp->CreateVisual(&g.back_visual)) || FAILED(g.back_visual->SetContent(g.back_swap.Get())) ||
            FAILED(g.back_visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR)) ||
            FAILED(g.root->AddVisual(g.back_visual.Get(), FALSE, g.visual.Get()))) {   // 插在 UI 层之下
            g.back_visual.Reset();
            g.back_swap.Reset();
            return false;
        }
        g.back_w = bw;
        g.back_h = bh;
        g.back_dpi = 0.0f;
    } else if (g.back_w != bw || g.back_h != bh) {
        g.back_target.Reset();
        if (FAILED(g.back_swap->ResizeBuffers(0, bw, bh, DXGI_FORMAT_UNKNOWN, 0))) {
            ReleaseBackdropLayer();
            return false;
        }
        g.back_w = bw;
        g.back_h = bh;
        g.back_dpi = 0.0f;
    }
    if (g.back_dpi != scale_ * res) {
        // 合成器把低分辨率层线性放大到整窗。
        g.back_visual->SetTransform(D2D1::Matrix3x2F::Scale(static_cast<float>(px_w_) / bw, static_cast<float>(px_h_) / bh));
        g.dcomp->Commit();
        g.back_dpi = scale_ * res;
    }
    if (!g.back_target) {
        ComPtr<IDXGISurface> surface;
        if (FAILED(g.back_swap->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;
        const D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        if (FAILED(g.dc->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &g.back_target))) return false;
    }
    return true;
}

void Window::ReleaseBackdropLayer() {
    if (!gpu_) return;
    Gpu& g = *gpu_;
    if (g.back_visual && g.root) {
        g.root->RemoveVisual(g.back_visual.Get());
        g.dcomp->Commit();
    }
    g.back_target.Reset();
    g.back_visual.Reset();
    g.back_swap.Reset();
    g.back_effect.Reset();
    g.back_w = g.back_h = 0;
    g.back_dpi = 0.0f;
}

bool Window::RenderBackdrop() {
    if (!backdrop_.enabled || !hwnd_ || px_w_ == 0 || px_h_ == 0) return true;
    const bool playing = BackdropPlaying();
    if (!playing) backdrop_last_ = 0;   // 停住：恢复时不跳时间
    const int64_t now = Now();
    const double elapsed = backdrop_last_ ? TickSeconds(now - backdrop_last_) : 0.0;
    const double interval = 1.0 / backdrop_.max_fps;
    const double lag = elapsed + backdrop_lag_ - interval;
    if (!backdrop_dirty_ && (!playing || (backdrop_last_ && lag < -0.0005))) return true;
    if (!EnsureBackdropLayer()) {
        backdrop_dirty_ = false;   // 建不起来（设备不支持 / 暂时失败）：不空转，等下次参数 / 尺寸 / 设备变化再试
        backdrop_last_ = 0;
        return false;
    }
    if (playing) {
        backdrop_time_ += static_cast<float>(std::min(elapsed, 0.1)) * backdrop_.speed;
        // 定时器晚醒时只缩短下次等待，不累计漂移。卡顿超过一帧直接丢掉欠帧，不连发补帧。
        backdrop_lag_ = backdrop_last_ && !backdrop_dirty_ && lag < interval ? std::min(lag, interval * 0.5) : 0.0;
        backdrop_last_ = now;
    }
    Gpu& g = *gpu_;
    ID2D1DeviceContext2* dc = g.dc.Get();
    ComPtr<ID2D1Image> ui_target;
    dc->GetTarget(&ui_target);
    dc->SetTarget(g.back_target.Get());
    dc->BeginDraw();
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    const Color b = backdrop_.base;
    dc->Clear(D2D1::ColorF(b.r * b.a, b.g * b.a, b.b * b.a, b.a));
    ShaderConstants c{};
    FillShaderConstants(c, backdrop_.params, static_cast<float>(g.back_w), static_cast<float>(g.back_h), scale_ * backdrop_.resolution,
                        backdrop_.params.time + backdrop_time_);
    SetShaderConstants(g.back_effect.Get(), c);
    dc->DrawImage(g.back_effect.Get(), D2D1_INTERPOLATION_MODE_LINEAR);
    HRESULT hr = dc->EndDraw();
    dc->SetTarget(ui_target.Get());
    if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
        DiscardDevice();
        HostInvalidate({});
        return false;
    }
    hr = g.back_swap->Present(0, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        DiscardDevice();
        HostInvalidate({});
        return false;
    }
    backdrop_dirty_ = false;
    ++backdrop_frames_;
    return SUCCEEDED(hr);
}

bool Window::BackdropProbe(float u, float v, Color* out) {
    if (!out || !gpu_ || !gpu_->back_swap || !gpu_->back_target) return false;
    Gpu& g = *gpu_;
    // 重画一帧到 CPU 可读位图（同参数同时间），不动交换链。
    ComPtr<ID2D1Bitmap1> tmp, rb;
    const D2D1_PIXEL_FORMAT pf = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    if (FAILED(g.dc->CreateBitmap(D2D1::SizeU(g.back_w, g.back_h), nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, pf), &tmp)) ||
        FAILED(g.dc->CreateBitmap(D2D1::SizeU(g.back_w, g.back_h), nullptr, 0,
                                  D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, pf), &rb)))
        return false;
    ComPtr<ID2D1Image> ui_target;
    g.dc->GetTarget(&ui_target);
    g.dc->SetTarget(tmp.Get());
    g.dc->BeginDraw();
    g.dc->SetTransform(D2D1::Matrix3x2F::Identity());
    const Color b = backdrop_.base;
    g.dc->Clear(D2D1::ColorF(b.r * b.a, b.g * b.a, b.b * b.a, b.a));
    g.dc->DrawImage(g.back_effect.Get(), D2D1_INTERPOLATION_MODE_LINEAR);
    const HRESULT hr = g.dc->EndDraw();
    g.dc->SetTarget(ui_target.Get());
    if (FAILED(hr)) return false;
    const D2D1_POINT_2U o{0, 0};
    const D2D1_RECT_U src{0, 0, g.back_w, g.back_h};
    if (FAILED(rb->CopyFromBitmap(&o, tmp.Get(), &src))) return false;
    D2D1_MAPPED_RECT m{};
    if (FAILED(rb->Map(D2D1_MAP_OPTIONS_READ, &m))) return false;
    const UINT x = std::min(g.back_w - 1, static_cast<UINT>(std::clamp(u, 0.0f, 1.0f) * g.back_w));
    const UINT y = std::min(g.back_h - 1, static_cast<UINT>(std::clamp(v, 0.0f, 1.0f) * g.back_h));
    const BYTE* p = m.bits + static_cast<size_t>(y) * m.pitch + static_cast<size_t>(x) * 4;
    const float a = p[3] / 255.0f;
    *out = a > 0.0f ? Color{p[2] / 255.0f / a, p[1] / 255.0f / a, p[0] / 255.0f / a, a} : Color{0, 0, 0, 0};
    rb->Unmap();
    return true;
}

// ---- 帧 ----

void Window::HostInvalidate(const Rect& dirty) {
    Tree::HostInvalidate(dirty);
    ScheduleHostedFrame();
}

void Window::HostAnimate(Control* control) {
    Tree::HostAnimate(control);
    ScheduleHostedFrame();
}

void Window::ScheduleHostedFrame() {
    if (!App::Hosted() || !hwnd_ || hosted_rendering_ || hosted_pending_) return;
    hosted_pending_ = PostMessageW(static_cast<HWND>(hwnd_), kMsgFrame, 0, 0) != FALSE;
    if (!hosted_pending_) InvalidateRect(static_cast<HWND>(hwnd_), nullptr, FALSE);
}

void Window::RenderHostedFrame() {
    if (!hwnd_ || hosted_rendering_) return;
    HWND hwnd = static_cast<HWND>(hwnd_);
    if (hosted_timer_) {
        KillTimer(hwnd, kFrameTimer);
        hosted_timer_ = false;
    }
    if (!Visible() || IsIconic(static_cast<HWND>(FrameTarget())) || !px_w_ || !px_h_) {
        backdrop_last_ = 0;
        return;
    }
    // 首帧由脏区唤醒，后续帧用窗口定时器限速。宿主线程不等待帧对象或自行取消息。
    const int64_t start = Now();
    hosted_rendering_ = true;
    const bool rendered = RenderFrame();
    const bool backdrop = hwnd_ && RenderBackdrop();
    hosted_rendering_ = false;
    if (!hwnd_ || !Visible()) return;
    DWORD next = backdrop ? BackdropWaitMs() : INFINITE;
    if (NeedsFrame()) {
        // 绘制与 Present 已占用本帧时间，交给宿主的定时器只等待剩余部分。
        const double remaining = 1000.0 / 60.0 - TickSeconds(Now() - start) * 1000.0;
        const auto delay = static_cast<DWORD>(std::max(0.0, std::round(remaining)));
        next = std::min<DWORD>(next, rendered ? delay : 250);
    }
    if (next != INFINITE) hosted_timer_ = SetTimer(hwnd, kFrameTimer, std::max<UINT>(USER_TIMER_MINIMUM, next), nullptr) != 0;
}

bool Window::NeedsFrame() const noexcept {
    if (!hwnd_ || px_w_ == 0 || px_h_ == 0 || IsIconic(static_cast<HWND>(hwnd_))) return false;
    return HasDirty() || NeedsLayout() || Animating() || full_present_ || !frame_fns_.empty();
}

bool Window::RenderFrame() {
    if (!NeedsFrame()) return true;
    if (!EnsureDevice()) return false;
    const int64_t now = Now();
    const float dt = last_tick_ ? static_cast<float>(std::clamp(TickSeconds(now - last_tick_), 0.0, 0.05)) : 1.0f / 60.0f;
    last_tick_ = (Animating() || !frame_fns_.empty()) ? now : 0;
    const bool layoutPending = NeedsLayout();
    RunFrameCallbacks(dt);
    if (!hwnd_ || !gpu_) return false;
    if (Animating()) Tick(dt);
    if (!hwnd_ || !gpu_) return false;
    const bool relayout = layoutPending || NeedsLayout();
    Layout();
    std::vector<Rect> dirty = TakeDirty();
    if (full_present_) dirty.assign(1, Rect{0.0f, 0.0f, ClientSize().w, ClientSize().h});
    if (dirty.empty()) return true;
    // 脏区并成一块（像素对齐、外扩 1px 吃掉抗锯齿边），整块重画并按块呈现。
    Rect u{};
    for (const Rect& d : dirty) u = UnionRect(u, d);
    const LONG l = std::max<LONG>(0, static_cast<LONG>(std::floor(u.x * scale_)) - 1);
    const LONG t = std::max<LONG>(0, static_cast<LONG>(std::floor(u.y * scale_)) - 1);
    const LONG r = std::min<LONG>(static_cast<LONG>(px_w_), static_cast<LONG>(std::ceil(u.Right() * scale_)) + 1);
    const LONG b = std::min<LONG>(static_cast<LONG>(px_h_), static_cast<LONG>(std::ceil(u.Bottom() * scale_)) + 1);
    if (r <= l || b <= t) return true;
    const Rect clip{l / scale_, t / scale_, (r - l) / scale_, (b - t) / scale_};

    static const bool tracePaint = GetEnvironmentVariableW(L"LPDF_GLASS_TRACE", nullptr, 0) != 0;
    LARGE_INTEGER begin{}, painted{};
    if (tracePaint) QueryPerformanceCounter(&begin);
    ID2D1DeviceContext2* dc = gpu_->dc.Get();
    dc->BeginDraw();
    painter_->BeginFrame(dc, scale_);
    painter_->PushClip(clip, false);
    const Color c = options_.clear;
    dc->Clear(D2D1::ColorF(c.r * c.a, c.g * c.a, c.b * c.a, c.a));
    Paint(*painter_, clip);
    painter_->PopClip();
    painter_->EndFrame();
    HRESULT hr = dc->EndDraw();
    if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
        DiscardDevice();
        HostInvalidate({});
        return false;
    }
    RECT rect{l, t, r, b};
    DXGI_PRESENT_PARAMETERS pp{};
    const bool full = full_present_ || (l == 0 && t == 0 && r == static_cast<LONG>(px_w_) && b == static_cast<LONG>(px_h_));
    if (!full) {
        pp.DirtyRectsCount = 1;
        pp.pDirtyRects = &rect;
    }
    // WM_ENTERSIZEMOVE runs a nested modal loop. Do not make it wait for v-sync:
    // a blocking present here starves incoming pointer/move messages on slower GPUs.
    if (tracePaint) QueryPerformanceCounter(&painted);
    hr = gpu_->swap->Present1(interactive_move_ ? 0u : 1u, 0, &pp);
    if (tracePaint && SUCCEEDED(hr) && !options_.popup) {
        LARGE_INTEGER end{}; QueryPerformanceCounter(&end);
        // CPU submission and Present wall time, not GPU timestamps. Flush only at exit.
        struct Trace {
            struct Row { LONGLONG start, draw, present; double area; const char* cause; } rows[4096];
            unsigned size = 0;
            ~Trace() {
                FILE* f = nullptr;
                if (fopen_s(&f, "window-paint.csv", "w")) return;
                LARGE_INTEGER freq{}; QueryPerformanceFrequency(&freq);
                const double ms = 1000.0 / freq.QuadPart;
                fprintf(f, "qpc,drawMs,presentMs,dirtyPct,cause\n");
                for (unsigned i = 0; i < size; ++i) {
                    const auto& v = rows[i];
                    fprintf(f, "%lld,%.4f,%.4f,%.2f,%s\n", v.start, v.draw * ms, v.present * ms, v.area, v.cause);
                }
                fclose(f);
            }
        };
        static Trace trace;
        const char* cause = full_present_ ? "swap" : relayout ? "layout" : !full ? "partial" :
                            dirty.size() > 1 ? "union" : "whole";
        if (trace.size < 4096) trace.rows[trace.size++] = {begin.QuadPart, painted.QuadPart - begin.QuadPart,
            end.QuadPart - painted.QuadPart, 100.0 * (r-l) * (b-t) / (double(px_w_) * px_h_), cause};
    }
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        DiscardDevice();
        HostInvalidate({});
        return false;
    }
    full_present_ = false;
    last_dirty_ = {static_cast<float>(l), static_cast<float>(t), static_cast<float>(r - l), static_cast<float>(b - t)};
    ++frames_;
    return SUCCEEDED(hr);
}

// ---- 输入 / 非客户区 ----

Point Window::ClientDip(std::intptr_t lp) const {
    return {static_cast<float>(GET_X_LPARAM(lp)) / scale_, static_cast<float>(GET_Y_LPARAM(lp)) / scale_};
}

int Window::NcHitTest(std::intptr_t lp) {
    if (ModalRoot()) return HTCLIENT;
    HWND hwnd = static_cast<HWND>(hwnd_);
    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    ScreenToClient(hwnd, &pt);
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (!PtInRect(&rc, pt)) return HTNOWHERE;
    const Point p{pt.x / scale_, pt.y / scale_};
    if (options_.resizable && !Maximized()) {
        const float edge = 6.0f;
        const float w = rc.right / scale_, h = rc.bottom / scale_;
        const bool L = p.x < edge, R = p.x >= w - edge, T = p.y < edge, B = p.y >= h - edge;
        if (T && L) return HTTOPLEFT;
        if (T && R) return HTTOPRIGHT;
        if (B && L) return HTBOTTOMLEFT;
        if (B && R) return HTBOTTOMRIGHT;
        if (L) return HTLEFT;
        if (R) return HTRIGHT;
        if (T) return HTTOP;
        if (B) return HTBOTTOM;
    }
    if (!caption_hit_) return HTCLIENT;
    switch (caption_hit_(p)) {
    case HitZone::Caption: return HTCAPTION;
    case HitZone::Maximize: return HTMAXBUTTON;
    case HitZone::Minimize:
    case HitZone::Close:
    case HitZone::Client:
    default: return HTCLIENT;
    }
}

// 最大化按钮返回 HTMAXBUTTON（贴靠布局浮层），它上面的鼠标消息是非客户消息：转回控件树。
void Window::ForwardNcMouse(uint32_t msg, std::intptr_t lp) {
    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    ScreenToClient(static_cast<HWND>(hwnd_), &pt);
    const Point p{pt.x / scale_, pt.y / scale_};
    const uint32_t left = (GetKeyState(VK_LBUTTON) & 0x8000) ? kMouseLeft : 0;
    switch (msg) {
    case WM_NCMOUSEMOVE: MouseMove(p, left); break;
    case WM_NCLBUTTONDOWN: MouseDown(p, kMouseLeft, kMouseLeft); break;
    case WM_NCLBUTTONUP: MouseUp(p, 0, kMouseLeft); break;
    default: break;
    }
}

std::intptr_t Window::HandleMessage(uint32_t msg, std::uintptr_t wparam, std::intptr_t lparam) {
    HWND hwnd = static_cast<HWND>(hwnd_);
    if (!hwnd) return 0;
    const WPARAM wp = static_cast<WPARAM>(wparam);
    const LPARAM lp = static_cast<LPARAM>(lparam);
    if (!native_.Empty()) native_.Emit(msg, wparam, lparam);
    if (!hwnd_) return 0;
    switch (msg) {
    case kMsgFrame:
        if (App::Hosted()) {
            hosted_pending_ = false;
            RenderHostedFrame();
            return 0;
        }
        break;
    case WM_SHOWWINDOW:
        if (!wp) backdrop_last_ = 0;
        if (App::Hosted() && wp) ScheduleHostedFrame();
        break;
    case WM_NCCALCSIZE:
        if (wp && !options_.caption) {
            // 无边框：客户区 = 整窗。最大化时系统把窗口放大到“工作区 + 一圈边框”，客户区直接取所在显示器的
            // 工作区——不按 DPI 算边框宽度：两块缩放不同的屏（2K 本 + 1080p 外接），系统用的边框和本窗口当前
            // DPI 算出的不一致，内缩不够就会溢出到另一块屏上（LumenPDF #11）。工作区也避开了任务栏。
            if (IsZoomed(hwnd)) {
                auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                MONITORINFO mi{sizeof(mi)};
                if (HMONITOR mon = MonitorFromRect(&p->rgrc[0], MONITOR_DEFAULTTONEAREST); mon && GetMonitorInfoW(mon, &mi)) {
                    p->rgrc[0] = mi.rcWork;
                } else {
                    const int fx = GetSystemMetricsForDpi(SM_CXFRAME, dpi_) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi_);
                    const int fy = GetSystemMetricsForDpi(SM_CYFRAME, dpi_) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi_);
                    p->rgrc[0].left += fx;
                    p->rgrc[0].right -= fx;
                    p->rgrc[0].top += fy;
                    p->rgrc[0].bottom -= fy;
                }
            }
            return 0;
        }
        break;
    case WM_NCHITTEST:
        if (options_.popup) return HTCLIENT;
        // 外壳可能正在向本子窗询问命中结果，不反向询问父窗。
        if (options_.parent || !options_.caption) return NcHitTest(lparam);
        break;
    case WM_GETOBJECT:
        return UiaGetObject(wparam, lparam);
    case WM_MOUSEACTIVATE:
        if (options_.popup) return MA_NOACTIVATE;
        break;
    case WM_NCLBUTTONDBLCLK:
    case WM_NCRBUTTONUP:
    case WM_NCMOUSEMOVE:
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONUP:
        if (options_.frameTarget && (wp == HTCAPTION || (wp >= HTLEFT && wp <= HTBOTTOMRIGHT)) &&
            msg != WM_NCMOUSEMOVE && msg != WM_NCLBUTTONUP)
            return SendMessageW(static_cast<HWND>(options_.frameTarget), msg, wp, lp);
        if (msg == WM_NCLBUTTONDBLCLK || msg == WM_NCRBUTTONUP) break;
        if (!options_.caption && wp == HTMAXBUTTON) {
            ForwardNcMouse(msg, lparam);
            if (msg == WM_NCMOUSEMOVE && !nc_tracking_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
                nc_tracking_ = TrackMouseEvent(&tme) != FALSE;
            }
            return 0;   // 点击由控件树里的按钮处理（它调用 ToggleMaximize）   // 不交给系统（否则系统画旧式按钮 / 自行最大化）
        }
        if (msg == WM_NCMOUSEMOVE && !tracking_leave_) MouseLeave();   // 移到标题区：控件树失去悬停
        break;
    case WM_NCMOUSELEAVE:
        nc_tracking_ = false;
        MouseLeave();
        break;
    case WM_SIZE: {
        if (wp == SIZE_MINIMIZED) {
            backdrop_last_ = 0;
            return 0;
        }
        px_w_ = LOWORD(lp);
        px_h_ = HIWORD(lp);
        SetClientSize({px_w_ / scale_, px_h_ / scale_});
        full_present_ = true;
        // Creation can send several WM_SIZE messages before the root has any content.
        // Preserve the final pixel size and let the first visible paint allocate the swap chain.
        if (!gpu_ && !options_.popup && !IsWindowVisible(hwnd)) return 0;
        ResizeBuffers();
        if (App::Hosted()) {
            backdrop_dirty_ = backdrop_.enabled;
            ScheduleHostedFrame();
            return 0;
        }
        RenderFrame();   // 拖动缩放时同步出帧，边缘不露底
        if (backdrop_.enabled) {
            backdrop_dirty_ = true;
            RenderBackdrop();
        }
        return 0;
    }
    case WM_ACTIVATE:
        active_ = LOWORD(wp) != WA_INACTIVE;
        activated_.Emit(active_);
        if (App::Hosted()) {
            ScheduleHostedFrame();
            if (options_.parent) return 0;
        }
        break;
    case WM_SETTINGCHANGE:
        g_system_motion_read = false;   // 动画开关可能变了：下次重读
        if (App::Hosted() && backdrop_.enabled && backdrop_.follow_system_motion) ScheduleHostedFrame();
        break;
    case WM_DPICHANGED_AFTERPARENT:
    case WM_DPICHANGED: {
        if (msg == WM_DPICHANGED_AFTERPARENT && !options_.parent) break;
        dpi_ = msg == WM_DPICHANGED ? HIWORD(wp) : GetDpiForWindow(hwnd);
        if (!dpi_) dpi_ = 96;
        scale_ = static_cast<float>(dpi_) / 96.0f;
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        if (!options_.parent && r)
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        SetClientSize({px_w_ / scale_, px_h_ / scale_});
        full_present_ = true;
        HostRelayout();
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        full_present_ = full_present_ || frames_ == 0;
        if (App::Hosted()) RenderHostedFrame();
        else RenderFrame();
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        interactive_move_ = true;
        if (!App::Hosted()) SetTimer(hwnd, kSizeMoveTimer, 16, nullptr);   // 模态拖动循环里继续推动画
        return 0;
    case WM_EXITSIZEMOVE:
        KillTimer(hwnd, kSizeMoveTimer);
        interactive_move_ = false;
        return 0;
    case WM_TIMER:
        if (wp == kFrameTimer && App::Hosted()) {
            if (hosted_timer_) RenderHostedFrame();
            return 0;
        }
        if (wp == kSizeMoveTimer) {
            RenderFrame();
            RenderBackdrop();   // 模态拖动循环里背景层照常播放
            return 0;
        }
        FireTimer(static_cast<std::uintptr_t>(wp));
        return 0;
    case WM_GETMINMAXINFO:
        if (min_size_.w > 0.0f || min_size_.h > 0.0f) {
            // 客户区最小尺寸（DIP）→ 窗口外框（含系统边框；无边框时客户区即整窗）。
            RECT r{0, 0, static_cast<LONG>(std::lround(min_size_.w * scale_)), static_cast<LONG>(std::lround(min_size_.h * scale_))};
            if (options_.caption) AdjustWindowRectExForDpi(&r, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)), FALSE, 0, dpi_);
            auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
            mm->ptMinTrackSize.x = std::max<LONG>(mm->ptMinTrackSize.x, r.right - r.left);
            mm->ptMinTrackSize.y = std::max<LONG>(mm->ptMinTrackSize.y, r.bottom - r.top);
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        if (!tracking_leave_) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            tracking_leave_ = TrackMouseEvent(&tme) != FALSE;
        }
        MouseMove(ClientDip(lparam), ButtonsOf(wp));
        return 0;
    case WM_MOUSELEAVE:
        tracking_leave_ = false;
        MouseLeave();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: {
        SetFocus(hwnd);
        SetCapture(hwnd);
        const uint32_t changed = msg == WM_LBUTTONDOWN ? kMouseLeft : (msg == WM_RBUTTONDOWN ? kMouseRight : kMouseMiddle);
        MouseDown(ClientDip(lparam), ButtonsOf(wp), changed);
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
        const uint32_t changed = msg == WM_LBUTTONUP ? kMouseLeft : (msg == WM_RBUTTONUP ? kMouseRight : kMouseMiddle);
        if (!(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON))) ReleaseCapture();
        MouseUp(ClientDip(lparam), ButtonsOf(wp), changed);
        return 0;
    }
    case WM_LBUTTONDBLCLK:
        SetCapture(hwnd);
        MouseDoubleClick(ClientDip(lparam), ButtonsOf(wp));
        return 0;
    case WM_CAPTURECHANGED:
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &pt);
        const float delta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA;
        const Point p{pt.x / scale_, pt.y / scale_};
        if (msg == WM_MOUSEWHEEL) Wheel(p, delta);
        else HWheel(p, delta);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            SetCursor(LoadCursorW(nullptr, CursorId(CursorAt({pt.x / scale_, pt.y / scale_}))));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        // 显式 Esc 绑定（关面板 / 退出模式）先于焦点控件；组字中的 Esc 归输入法。
        if (DispatchKey(static_cast<uint32_t>(wp))) return 0;
        break;
    case WM_CHAR:
        // 行内组字期间拼音由 WM_IME_COMPOSITION 更新；再走 OnChar 会把拉丁字母写进文本。
        if (ImeComposingFor(Focused())) return 0;
        if (wp >= 0x20 && wp != 0x7F) {
            Char(static_cast<wchar_t>(wp));
            return 0;
        }
        if (wp == 0x08 || wp == 0x09 || wp == 0x0D || wp == 0x1B) return 0;   // 已由 WM_KEYDOWN 处理
        break;
    case WM_IME_CHAR:
        if (Focused() && Focused()->ImeInline()) return 0;
        break;
    case WM_IME_SETCONTEXT: {
        LPARAM l = lp;
        if (Focused() && Focused()->ImeInline()) l &= ~ISC_SHOWUICOMPOSITIONWINDOW;
        const LRESULT r = DefWindowProcW(hwnd, msg, wp, l);
        SyncImeCaret();
        return r;
    }
    case WM_IME_STARTCOMPOSITION:
        // 先记住会话归属，再同步候选窗；首个 GCS_COMPSTR 到达前也不能写入拼音字母。
        if (Focused() && Focused()->ImeInline()) {
            ime_native_target_ = Focused();
            SyncImeCaret();
            return 0;
        }
        SyncImeCaret();
        break;
    case WM_IME_COMPOSITION:
        if (Focused() && Focused()->ImeInline()) {
            HandleImeComposition(lparam);
            return 0;
        }
        SyncImeCaret();
        break;
    case WM_IME_ENDCOMPOSITION: {
        WeakRef<Control> target(ime_native_target_ ? ime_native_target_.Get() : Focused());
        ime_native_target_.Reset();
        if (target && target->ImeInline()) {
            target->OnImeEnd();
            SyncImeCaret();
            return 0;
        }
        break;
    }
    case WM_IME_NOTIFY:
        if (wp == IMN_OPENCANDIDATE || wp == IMN_CHANGECANDIDATE) SyncImeCaret();
        break;
    case WM_IME_REQUEST: {
        std::intptr_t result = 0;
        if (OnImeRequest(wparam, lparam, &result)) return result;
        break;
    }
    case WM_SETFOCUS:
        GainedFocus();
        SyncImeCaret();
        return 0;
    case WM_KILLFOCUS:
        LostFocus();
        return 0;
    case WM_CLOSE:
        if (closing_ && !closing_()) return 0;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY: {
        if (App::Hosted()) {
            if (hosted_timer_) KillTimer(hwnd, kFrameTimer);
            hosted_pending_ = hosted_timer_ = false;
            alive_.store(nullptr);
            timers_.clear();
            frame_fns_.clear();
        }
        if (drop_target_) {
            static_cast<DropTarget*>(static_cast<IDropTarget*>(drop_target_))->Detach();
            RevokeDragDrop(hwnd);
            drop_target_ = nullptr;
        }
        UiaShutdown();
        DiscardDevice(false);
        auto& list = Windows();
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
        hwnd_ = nullptr;
        closed_.Emit();
        // 只剩弹出层（或没有窗口）时才退出：菜单关掉不算"最后一个窗口"。
        const bool any_main = std::any_of(list.begin(), list.end(), [](const Window* w) { return !w->options_.popup; });
        if (!App::Hosted() && !options_.popup && !any_main) PostQuitMessage(g_exit_code);
        return 0;
    }
    default:
        break;
    }
    return static_cast<std::intptr_t>(DefWindowProcW(hwnd, msg, wp, lp));
}

// ---- 焦点 / 子树销毁：同步 UIA ----

void Window::HostSetFocus(Control* control) {
    Tree::HostSetFocus(control);
    UiaOnFocus();
}

void Window::HostForget(Control* subtree) {
    Tree::HostForget(subtree);
    if (!uia_state_ || !subtree) return;
    std::vector<Control*> stack{subtree};
    while (!stack.empty()) {
        Control* c = stack.back();
        stack.pop_back();
        UiaForget(c);
        if (Panel* p = c->AsPanel()) {
            for (size_t i = 0; i < p->ChildCount(); ++i) stack.push_back(&p->Child(i));
        }
    }
}

// ---- IME ----

bool Window::ImeCaretPixels(int* x, int* y, int* line_h) const {
    Control* target = Focused();
    Point dip{};
    float h = 0.0f;
    if (!target || !target->ImeCaret(dip, h)) return false;
    if (x) *x = static_cast<int>(dip.x * scale_ + 0.5f);
    if (y) *y = static_cast<int>(dip.y * scale_ + 0.5f);
    if (line_h) *line_h = (std::max)(1, static_cast<int>(h * scale_ + 0.5f));
    return true;
}

void Window::SyncImeCaret() {
    HWND hwnd = static_cast<HWND>(hwnd_);
    if (!hwnd || ime_syncing_) return;
    ime_syncing_ = true;
    Control* target = Focused();
    // ImeInline(false) 只是改用系统组字窗，不等于关闭输入法；ImeEnabled(false) 才摘上下文。
    const bool disable = target && !target->ImeEnabled();
    if (disable && !ime_detached_) {
        ime_native_target_.Reset();
        saved_ime_context_ = ImmAssociateContext(hwnd, nullptr);
        ime_detached_ = true;
    } else if (!disable && ime_detached_) {
        ImmAssociateContext(hwnd, static_cast<HIMC>(saved_ime_context_));
        saved_ime_context_ = nullptr;
        ime_detached_ = false;
    }
    int x = 0, y = 0, line_h = 0;
    if (!disable && ImeCaretPixels(&x, &y, &line_h)) {
        const Rect box = target->AbsoluteBounds();
        const RECT doc{static_cast<LONG>(box.x * scale_), static_cast<LONG>(box.y * scale_), static_cast<LONG>(box.Right() * scale_),
                       static_cast<LONG>(box.Bottom() * scale_)};
        // ImmSet* 会再投递 WM_IME_NOTIFY / SETCONTEXT：ime_syncing_ 挡住重入。
        // 不用 CreateCaret：WS_EX_NOREDIRECTIONBITMAP 没有 GDI 表面。
        if (HIMC himc = ImmGetContext(hwnd)) {
            COMPOSITIONFORM composition{};
            composition.dwStyle = CFS_POINT;
            composition.ptCurrentPos = {x, y};
            ImmSetCompositionWindow(himc, &composition);
            CANDIDATEFORM candidate{};
            candidate.dwIndex = 0;
            candidate.dwStyle = CFS_EXCLUDE;
            candidate.ptCurrentPos = {x, y + line_h};
            candidate.rcArea = doc;
            ImmSetCandidateWindow(himc, &candidate);
            ImmReleaseContext(hwnd, himc);
        }
    }
    ime_syncing_ = false;
}

void Window::HandleImeComposition(std::intptr_t lparam) {
    HWND hwnd = static_cast<HWND>(hwnd_);
    WeakRef<Control> target(Focused());
    if (!hwnd || !target) return;
    // lParam == 0 是取消组字：没有 HIMC 也必须去掉行内临时串。
    if (lparam == 0) {
        ime_native_target_.Reset();
        target->OnImeEnd();
        SyncImeCaret();
        return;
    }
    HIMC himc = ImmGetContext(hwnd);
    if (!himc) return;
    auto take = [&](DWORD type) -> std::wstring {
        const LONG bytes = ImmGetCompositionStringW(himc, type, nullptr, 0);
        if (bytes <= 0) return {};
        std::wstring text(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
        ImmGetCompositionStringW(himc, type, text.data(), static_cast<DWORD>(bytes));
        while (!text.empty() && text.back() == L'\0') text.pop_back();
        return text;
    };
    const std::wstring result = (lparam & GCS_RESULTSTR) ? take(GCS_RESULTSTR) : std::wstring{};
    std::wstring comp;
    std::string attr;
    LONG cursor = 0;
    if (lparam & GCS_COMPSTR) {
        comp = take(GCS_COMPSTR);
        cursor = ImmGetCompositionStringW(himc, GCS_CURSORPOS, nullptr, 0);
        if (cursor < 0) cursor = static_cast<LONG>(comp.size());
        if (lparam & GCS_COMPATTR) {
            const LONG n = ImmGetCompositionStringW(himc, GCS_COMPATTR, nullptr, 0);
            if (n > 0) {
                attr.resize(static_cast<size_t>(n));
                ImmGetCompositionStringW(himc, GCS_COMPATTR, attr.data(), static_cast<DWORD>(n));
            }
        }
    }
    ImmReleaseContext(hwnd, himc);
    if (lparam & GCS_RESULTSTR) target->OnImeCommit(result);
    if (target && (lparam & GCS_COMPSTR)) target->OnImeCompose(comp, static_cast<size_t>(cursor), attr);
    SyncImeCaret();
}

bool Window::OnImeRequest(std::uintptr_t wparam, std::intptr_t lparam, std::intptr_t* result) {
    HWND hwnd = static_cast<HWND>(hwnd_);
    if (!lparam || !result || !hwnd) return false;
    int x = 0, y = 0, line_h = 0;
    if (!ImeCaretPixels(&x, &y, &line_h)) return false;
    const Rect box = Focused()->AbsoluteBounds();
    RECT doc{static_cast<LONG>(box.x * scale_), static_cast<LONG>(box.y * scale_), static_cast<LONG>(box.Right() * scale_),
             static_cast<LONG>(box.Bottom() * scale_)};
    switch (wparam) {
    case IMR_QUERYCHARPOSITION: {
        auto* info = reinterpret_cast<IMECHARPOSITION*>(lparam);
        POINT pt{x, y};
        ClientToScreen(hwnd, &pt);
        POINT tl{doc.left, doc.top}, br{doc.right, doc.bottom};
        ClientToScreen(hwnd, &tl);
        ClientToScreen(hwnd, &br);
        info->pt = pt;
        info->cLineHeight = static_cast<UINT>(line_h);
        info->rcDocument = {tl.x, tl.y, br.x, br.y};
        *result = TRUE;
        return true;
    }
    case IMR_COMPOSITIONWINDOW: {
        auto* form = reinterpret_cast<COMPOSITIONFORM*>(lparam);
        form->dwStyle = CFS_POINT;
        form->ptCurrentPos = {x, y};
        *result = TRUE;
        return true;
    }
    case IMR_CANDIDATEWINDOW: {
        auto* form = reinterpret_cast<CANDIDATEFORM*>(lparam);
        form->dwStyle = CFS_EXCLUDE;
        form->ptCurrentPos = {x, y + line_h};
        form->rcArea = doc;
        *result = TRUE;
        return true;
    }
    default:
        return false;
    }
}

// ---- 拖出文本 ----（弹出菜单见 popup_menu.cpp）

namespace {
class DropSource final : public IDropSource {
public:
    DropSource() { ++g_objects; }
    ~DropSource() { --g_objects; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (riid == IID_IUnknown || riid == IID_IDropSource) {
            *out = static_cast<IDropSource*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        detail::NativeCallback callback;
        const LONG n = InterlockedDecrement(&refs_);
        if (n == 0) delete this;
        return static_cast<ULONG>(n);
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override {
        if (escape) return DRAGDROP_S_CANCEL;
        if (!(keys & MK_LBUTTON)) return DRAGDROP_S_DROP;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

private:
    LONG refs_ = 1;
};
}  // namespace

uint32_t Window::HostDragText(std::wstring_view text) {
    detail::NativeCallback callback;
    if (text.empty()) return 0;
    ComPtr<IDataObject> data;
    if (FAILED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data)))) return 0;
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) return 0;
    auto* dst = static_cast<wchar_t*>(GlobalLock(h));
    std::copy(text.begin(), text.end(), dst);
    dst[text.size()] = L'\0';
    GlobalUnlock(h);
    FORMATETC fe{CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM sm{};
    sm.tymed = TYMED_HGLOBAL;
    sm.hGlobal = h;
    if (FAILED(data->SetData(&fe, &sm, TRUE))) {
        GlobalFree(h);
        return 0;
    }
    auto* source = new DropSource();
    DWORD effect = DROPEFFECT_NONE;
    ReleaseCapture();
    const HRESULT hr = DoDragDrop(data.Get(), source, DROPEFFECT_COPY | DROPEFFECT_MOVE, &effect);
    source->Release();
    return hr == DRAGDROP_S_DROP ? static_cast<uint32_t>(effect) : 0u;
}


// ---- App ----

bool App::Init() {
    if (Hosted()) return g_ui_thread == GetCurrentThreadId() && !g_closing;
    if (g_ui_thread) return true;
    g_ui_thread = GetCurrentThreadId();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    OleInitialize(nullptr);   // STA + OLE（拖放、文件对话框）
    return true;
}

bool App::Hosted() noexcept { return g_hosted.load(); }

bool App::InitHosted() {
    const DWORD tid = GetCurrentThreadId();
    if (g_ui_thread) return Hosted() && g_ui_thread == tid && !g_closing;
    if (g_cleanup_active || !RegisterClassOnce()) return false;
    // 使用相同的模块私有窗口类和空 user data。由已有消息循环派发，不用 PostThreadMessage。
    HWND sink = CreateWindowExW(0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_class_module, nullptr);
    if (!sink) {
        if (UnregisterClassW(kClassName, g_class_module)) {
            g_class_module = nullptr;
        } else {
            // 类注册尚在，保留原线程与清理责任，禁止独立初始化并允许重试注销。
            std::lock_guard lock(g_post_mutex);
            g_closing = g_hosted = true;
            g_ui_thread = tid;
        }
        return false;
    }
    std::lock_guard lock(g_post_mutex);
    g_dispatcher = sink;
    g_closing = false;
    g_hosted = true;
    g_ui_thread = tid;
    return true;
}

bool App::HasActiveCallbacks() { return detail::NativeCallback::Active(); }

bool App::CanShutdownHosted() {
    if (!Hosted()) return !g_ui_thread && !g_class_module;
    if (g_ui_thread != GetCurrentThreadId() || g_cleanup_active) return false;
    return Windows().empty() && !g_objects.load() && Window::AutomationLiveProviders() == 0 && !HasActiveCallbacks();
}

bool App::ShutdownHosted() {
    if (!CanShutdownHosted()) return false;
    if (!Hosted()) return true;
    g_cleanup_active = true;
    std::deque<std::function<void()>> cancelled;
    {
        std::lock_guard lock(g_post_mutex);
        g_closing = true;
        cancelled.swap(g_posts);
    }
    // 析构用户捕获对象时允许再次投递，关停门禁会拒绝，不在锁内析构。
    cancelled.clear();
    if (g_dispatcher && DestroyWindow(g_dispatcher)) g_dispatcher = nullptr;
    if (!g_dispatcher && g_class_module && UnregisterClassW(kClassName, g_class_module)) g_class_module = nullptr;
    if (g_dispatcher || g_class_module) {
        g_cleanup_active = false;
        return false;
    }
    detail::CacheEntry::ResetAll();
    g_factory.Reset();
    g_system_motion_read = false;
    std::lock_guard lock(g_post_mutex);
    g_ui_thread = 0;
    g_hosted = false;
    g_closing = g_cleanup_active = false;
    return true;
}

void App::Quit(int code) {
    if (Hosted()) return;
    g_exit_code = code;
    g_quit = true;
    PostThreadMessageW(g_ui_thread, WM_NULL, 0, 0);
}

namespace {
bool QueuePost(std::function<void()> fn) {
    if (!fn) return false;
    std::unique_lock lock(g_post_mutex);
    if (!g_ui_thread || g_closing) return false;
    if (App::Hosted()) {
        if (!g_dispatcher) return false;
        g_posts.push_back(std::move(fn));
        if (PostMessageW(g_dispatcher, kMsgPost, 0, 0)) return true;
        fn = std::move(g_posts.back());
        g_posts.pop_back();
        return false;
    }
    lock.unlock();
    auto heap = std::make_unique<std::function<void()>>(std::move(fn));
    if (!PostThreadMessageW(g_ui_thread, kMsgPost, 0, reinterpret_cast<LPARAM>(heap.get()))) return false;
    heap.release();
    return true;
}
}  // namespace

bool Window::Post(std::function<void()> fn) { return Dispatcher().Post(std::move(fn)) == PostResult::Accepted; }

std::wstring App::AddFont(std::span<const std::byte> bytes) { return ::lg::rt::AddFont(bytes); }
std::wstring App::AddFont(std::wstring_view path) { return ::lg::rt::AddFont(path); }

PostResult UiDispatcher::Post(std::function<void()> fn) const {
    if (alive_.expired() || !g_ui_thread || !fn) return PostResult::Closed;
    const bool queued = QueuePost([alive = alive_, fn = std::move(fn)] {
        if (alive.lock()) fn();
    });
    return queued ? PostResult::Accepted : PostResult::Closed;
}

void App::Post(std::function<void()> fn) {
    QueuePost(std::move(fn));
}

std::function<bool(void*)>*& MessageFilterSlot() {
    static std::function<bool(void*)>* slot = nullptr;
    return slot;
}

bool App::PumpOnce(bool block) {
    if (Hosted()) return false;
    MSG msg;
    bool any_frame = false;
    DWORD wait = INFINITE;   // 背景层播放时：最多睡到下一帧背景
    for (Window* w : Windows()) {
        any_frame |= w->NeedsFrame();
        wait = std::min<DWORD>(wait, w->BackdropWaitMs());
    }
    if (block && !any_frame) {
        if (wait == INFINITE) {
            WaitMessage();
        } else if (wait > 0) {
            // 高精度可等待定时器：普通超时按 15.6 ms 系统节拍取整，30 fps 会掉到 ~21 fps。
            static HANDLE timer = [] {
                HANDLE h = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
                return h ? h : CreateWaitableTimerW(nullptr, TRUE, nullptr);
            }();
            LARGE_INTEGER due;
            due.QuadPart = -static_cast<LONGLONG>(wait) * 10000;   // 相对时间，100 ns
            if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
                MsgWaitForMultipleObjectsEx(1, &timer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            else
                MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
    }
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            g_quit = true;
            g_exit_code = static_cast<int>(msg.wParam);
            return false;
        }
        if (msg.message == kMsgPost && msg.hwnd == nullptr) {
            std::unique_ptr<std::function<void()>> fn(reinterpret_cast<std::function<void()>*>(msg.lParam));
            if (fn && *fn) (*fn)();
            continue;
        }
        if (MessageFilterSlot() && (*MessageFilterSlot())(&msg)) continue;   // 模态弹出层（菜单）拦截
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // 按帧延迟对象节拍出帧（≈ 垂直同步）；空闲窗口不渲染。
    const std::vector<Window*> snapshot = Windows();
    for (Window* w : snapshot) {
        if (std::find(Windows().begin(), Windows().end(), w) == Windows().end()) continue;
        if (!w->NeedsFrame()) continue;
        const bool drawing = w->HasDirty() || w->NeedsLayout() || w->Animating();
        if (!drawing) DwmFlush();   // 只有每帧回调：按合成节拍（≈ 垂直同步）推进
        else if (HANDLE h = static_cast<HANDLE>(w->FrameWaitable())) WaitForSingleObjectEx(h, 50, TRUE);
        w->RenderFrame();
    }
    for (Window* w : snapshot) {
        if (std::find(Windows().begin(), Windows().end(), w) == Windows().end()) continue;
        w->RenderBackdrop();   // 到期才画（停住 / 未启用时立即返回）
    }
    return !Windows().empty() && !g_quit;
}

int App::Run() {
    if (Hosted()) return 0;
    Init();
    g_quit = false;
    while (!g_quit && !Windows().empty()) {
        if (!PumpOnce(true)) break;
    }
    return g_exit_code;
}

}  // namespace lg::rt
