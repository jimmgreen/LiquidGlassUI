// lg::rt 液态玻璃弹出菜单：Host::HostPopupMenu 的窗口实现。
//
// 不用 TrackPopupMenu（系统菜单是实色 Win32 皮肤，和玻璃界面割裂）。做法：
//   · 建一个 WS_POPUP | WS_EX_NOACTIVATE 的透明 DComp 子窗（Window popup 选项），里面一块玻璃面板；
//   · 宿主窗口保留焦点与 IME，菜单在模态循环里跑：键盘消息经消息过滤器转给菜单，
//     菜单外任意点击 / 宿主失活 / Esc 取消；WM_QUIT 收到后重新投递；
//   · 高亮是一颗蓝色玻璃珠，弹簧在行间滑动，速度越快拉得越长（液态拖尾），停下回圆；
//   · 打开时从锚点一侧淡入并轻微下落；motion_scale=0 时全部直接到位。
#include "lg/runtime/Window.h"
#include "lg/runtime/Painter.h"
#include "lg/runtime/Text.h"
#include "lg/runtime/Animate.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

namespace lg::rt {

std::function<bool(void*)>*& MessageFilterSlot();   // window.cpp：PumpOnce 分发前的过滤器（返回 true = 吞掉）

namespace {

constexpr float kShadow = 18.0f;   // 面板四周留给阴影的透明边
constexpr float kPad = 6.0f;
constexpr float kRowH = 34.0f;
constexpr float kSepH = 11.0f;
constexpr float kRadius = 16.0f;

Color A(Color c, float a) { return Color{c.r, c.g, c.b, c.a * a}; }

class GlassMenu final : public ControlOf<GlassMenu> {
public:
    explicit GlassMenu(std::span<const PopupMenuItem> items) : items_(items.begin(), items.end()) {
        float label_w = 0.0f, key_w = 0.0f;
        for (const auto& it : items_) {
            if (it.label.empty()) continue;
            label_w = (std::max)(label_w, MeasureUiText(it.label, TextRole::Body).w);
            if (!it.shortcut.empty()) key_w = (std::max)(key_w, MeasureUiText(it.shortcut, TextRole::Caption).w);
        }
        panel_w_ = (std::max)(196.0f, std::ceil(16.0f + label_w + (key_w > 0 ? 36.0f + key_w : 0.0f) + 16.0f + kPad * 2));
        float y = kPad;
        for (const auto& it : items_) {
            tops_.push_back(y);
            y += it.label.empty() ? kSepH : kRowH;
        }
        panel_h_ = y + kPad;
    }

    Size PanelSize() const noexcept { return {panel_w_, panel_h_}; }
    Size Measure(Size, const Theme&) override { return {panel_w_ + kShadow * 2, panel_h_ + kShadow * 2}; }

    int result = 0;
    bool done = false;
    bool open_up = false;   // 锚点在下方（向上翻开）：入场从下往上

    void Start(const Theme& theme) {
        snap_ = theme.motion_scale <= 0.0f;
        if (snap_) open_.Snap(1.0f);
        Animate();
    }

    void Move(int dir) {
        const int n = static_cast<int>(items_.size());
        int i = hot_;
        for (int k = 0; k < n; ++k) {
            i = i < 0 ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
            if (Selectable(i)) {
                SetHot(i, true);
                return;
            }
        }
    }
    void Activate() {
        if (hot_ >= 0 && Selectable(hot_)) Finish(items_[static_cast<size_t>(hot_)].id);
    }
    void Cancel() { Finish(0); }

    // 读屏：菜单 + 菜单项（幽灵条目）。方向键移动高亮时发 ElementSelected，讲述人随之朗读。
    AutomationControlType AutomationType() const noexcept override { return AutomationControlType::Menu; }
    uint32_t AutomationPatterns() const noexcept override { return kPatternSelection; }
    std::wstring AutomationName() const override { return L"上下文菜单"; }
    int AutomationItemCount() const noexcept override { return static_cast<int>(items_.size()); }
    std::wstring AutomationItemName(int i) const override {
        if (i < 0 || i >= AutomationItemCount()) return {};
        const auto& it = items_[static_cast<size_t>(i)];
        return it.shortcut.empty() ? it.label : it.label + L"  " + it.shortcut;
    }
    int AutomationSelectedIndex() const noexcept override { return hot_; }
    bool AutomationSelectIndex(int i) override {
        if (!Selectable(i)) return false;
        Finish(items_[static_cast<size_t>(i)].id);
        return true;
    }
    Rect AutomationItemBounds(int i) const override {
        if (i < 0 || i >= AutomationItemCount()) return {};
        const Rect p = Panel();
        return {p.x + kPad, p.y + tops_[static_cast<size_t>(i)], p.w - kPad * 2, items_[static_cast<size_t>(i)].label.empty() ? kSepH : kRowH};
    }

    void OnMouseMove(Point local, uint32_t) override { SetHot(RowAt(local), false); }
    void OnMouseLeave() override {
        ControlOf<GlassMenu>::OnMouseLeave();
        if (!keyboard_hot_) SetHot(-1, false);
    }
    void OnMouseUp(Point local, uint32_t) override {
        const int i = RowAt(local);
        if (i >= 0 && Selectable(i)) Finish(items_[static_cast<size_t>(i)].id);
        else if (!Panel().Contains({absolute_.x + local.x, absolute_.y + local.y})) Cancel();   // 阴影边上松开 = 菜单外
    }

    bool OnAnimate(float dt) override {
        bool more = ControlOf<GlassMenu>::OnAnimate(dt);
        if (snap_) {
            if (hot_ >= 0) bead_y_.Snap(tops_[static_cast<size_t>(hot_)]);
            bead_a_.Snap(hot_ >= 0 ? 1.0f : 0.0f);
            Invalidate();
            return more;
        }
        more |= open_.Tick(1.0f, dt, Spring{260.0f, 24.0f, 1.0f});
        if (hot_ >= 0) more |= bead_y_.Tick(tops_[static_cast<size_t>(hot_)], dt, Spring{420.0f, 30.0f, 1.0f});
        more |= bead_a_.Tick(hot_ >= 0 ? 1.0f : 0.0f, dt, Spring{300.0f, 30.0f, 1.0f});
        Invalidate();
        return more;
    }

    void Draw(Painter& p, const Theme& th) override {
        const bool dark = th.dark;
        const float t = std::clamp(open_.value, 0.0f, 1.0f);
        if (t <= 0.001f) return;
        const Rect panel = Panel();
        const float lift = (1.0f - t) * (open_up ? 6.0f : -6.0f);
        p.PushOpacity(t);
        p.PushTranslate(0.0f, lift);
        p.PushScale({panel.x + panel.w * 0.5f, open_up ? panel.Bottom() : panel.y}, 0.97f + 0.03f * t, 0.97f + 0.03f * t);

        // 阴影：两层（贴身的接触影 + 远处的柔影）
        p.DrawGlow(panel.Inset(4, 6).Inset(0, -2), kRadius, Color{0.05f, 0.07f, 0.15f, dark ? 0.55f : 0.20f}, 0.9f);
        p.DrawGlow(panel.Inset(2, 2), kRadius, Color{0, 0, 0, dark ? 0.35f : 0.10f}, 0.35f);

        // 玻璃体：上亮下透 + 底缘焦散 + 顶部镜面带 + 内缘月牙 + 白边
        const Color top = dark ? Color{0.20f, 0.22f, 0.28f, 0.90f} : Color{0.99f, 0.995f, 1.0f, 0.86f};
        const Color bottom = dark ? Color{0.12f, 0.13f, 0.17f, 0.92f} : Color{0.94f, 0.95f, 0.98f, 0.80f};
        p.FillRoundedRectLinear(panel, kRadius, top, bottom);
        p.FillRoundedRectRadial(panel, kRadius, {panel.x + panel.w * 0.5f, panel.Bottom() + 20.0f}, panel.w * 0.55f,
                                Color{1, 1, 1, dark ? 0.07f : 0.40f}, Color{1, 1, 1, 0}, 1.0f);
        p.FillRoundedRectRadial(panel, kRadius, {panel.x + panel.w * 0.18f, panel.y - 10.0f}, panel.w * 0.5f,
                                A(th.accent, dark ? 0.10f : 0.07f), A(th.accent, 0.0f), 1.0f);
        p.FillRoundedRectLinear({panel.x + 10, panel.y + 1.5f, panel.w - 20, 26.0f}, 12.0f, Color{1, 1, 1, dark ? 0.10f : 0.60f},
                                Color{1, 1, 1, 0});
        p.DrawInnerLight(panel, kRadius, th.edge_light, Color{0, 0, 0, dark ? 0.5f : 0.10f});
        p.StrokeRoundedRect(panel, kRadius, dark ? Color{1, 1, 1, 0.16f} : Color{1, 1, 1, 0.95f}, 1.0f);

        // 高亮珠：速度拉长（拖尾朝来向），静止回到行高
        if (bead_a_.value > 0.01f && hot_ >= 0) {
            const float v = bead_y_.velocity;
            const float stretch = (std::min)(std::fabs(v) * 0.018f, 14.0f);
            float y = panel.y + bead_y_.value;
            float h = kRowH + stretch;
            if (v > 0) y -= stretch;   // 向下走：尾巴留在上面
            const Rect bead{panel.x + kPad, y, panel.w - kPad * 2, h};
            const float br = (std::min)(12.0f, bead.h * 0.5f);
            const float a = std::clamp(bead_a_.value, 0.0f, 1.0f);
            p.DrawGlow(bead, br, A(th.accent, (dark ? 0.30f : 0.22f) * a), 0.55f);
            p.FillRoundedRectLinear(bead, br, A(th.accent, (dark ? 0.42f : 0.20f) * a), A(th.accent, (dark ? 0.30f : 0.12f) * a));
            p.FillRoundedRectLinear({bead.x + 6, bead.y + 1.5f, bead.w - 12, bead.h * 0.45f}, br - 2,
                                    Color{1, 1, 1, (dark ? 0.16f : 0.55f) * a}, Color{1, 1, 1, 0});
            p.StrokeRoundedRect(bead, br, A(th.accent, (dark ? 0.65f : 0.45f) * a), 1.0f);
        }

        // 行
        for (size_t i = 0; i < items_.size(); ++i) {
            const auto& it = items_[i];
            const float y = panel.y + tops_[i];
            if (it.label.empty()) {   // 刻在玻璃上的细槽：上暗下亮
                const float sy = std::floor(y + kSepH * 0.5f);
                p.FillRect({panel.x + 14, sy, panel.w - 28, 1.0f}, dark ? Color{0, 0, 0, 0.35f} : Color{0.1f, 0.12f, 0.2f, 0.10f});
                p.FillRect({panel.x + 14, sy + 1, panel.w - 28, 1.0f}, dark ? Color{1, 1, 1, 0.07f} : Color{1, 1, 1, 0.9f});
                continue;
            }
            const bool hot = static_cast<int>(i) == hot_;
            Color ink = it.enabled ? th.text : th.text_disabled;
            if (hot && it.enabled && !dark) ink = Color{0.04f, 0.22f, 0.52f, 1.0f};
            const Rect row{panel.x + kPad + 12, y, panel.w - kPad * 2 - 24, kRowH};
            p.DrawText(it.label, row, TextRole::Body, ink);
            if (!it.shortcut.empty()) {
                p.DrawText(it.shortcut, row, TextRole::Caption, it.enabled ? th.text_secondary : th.text_disabled, Align::Trailing);
            }
        }
        p.PopTransform();
        p.PopTransform();
        p.PopOpacity();
    }

private:
    Rect Panel() const { return {absolute_.x + kShadow, absolute_.y + kShadow, panel_w_, panel_h_}; }
    bool Selectable(int i) const {
        return i >= 0 && i < static_cast<int>(items_.size()) && !items_[static_cast<size_t>(i)].label.empty() &&
               items_[static_cast<size_t>(i)].enabled;
    }
    int RowAt(Point local) const {
        const float x = local.x - kShadow, y = local.y - kShadow;
        if (x < kPad || x >= panel_w_ - kPad) return -1;
        for (size_t i = 0; i < items_.size(); ++i) {
            if (items_[i].label.empty()) continue;
            if (y >= tops_[i] && y < tops_[i] + kRowH) return static_cast<int>(i);
        }
        return -1;
    }
    void SetHot(int i, bool keyboard) {
        if (i >= 0 && !Selectable(i)) i = -1;   // 灰项、分隔：不亮
        keyboard_hot_ = keyboard && i >= 0;
        if (i == hot_) return;
        if (hot_ < 0 && i >= 0) bead_y_.Snap(tops_[static_cast<size_t>(i)]);   // 从无到有：珠子就地浮现，不从顶上飞来
        hot_ = i;
        if (hot_ >= 0) NotifyAutomation(AutomationChange::Selection);
        Animate();
        Invalidate();
    }
    void Finish(int id) {
        if (done) return;
        result = id;
        done = true;
    }

    std::vector<PopupMenuItem> items_;
    std::vector<float> tops_;
    float panel_w_ = 0, panel_h_ = 0;
    int hot_ = -1;
    bool keyboard_hot_ = false;
    bool snap_ = false;
    SpringMotion open_{};
    SpringMotion bead_y_{};
    SpringMotion bead_a_{};
};

}  // namespace

int Window::HostPopupMenu(std::span<const PopupMenuItem> items, Point window_dip) {
    HWND owner = static_cast<HWND>(hwnd_);
    if (!owner || items.empty() || popup_open_) return 0;
    popup_open_ = true;

    WindowOptions o;
    o.title = L"menu";
    o.caption = false;
    o.resizable = false;
    o.popup = true;
    o.owner = owner;
    auto menu_window = std::make_unique<Window>(o);
    menu_window->SetTheme(GetTheme());
    auto& menu = menu_window->EmplaceRoot<GlassMenu>(items);
    const Size panel = menu.PanelSize();
    const float s = scale_;
    const int w = static_cast<int>(std::lround((panel.w + kShadow * 2) * s));
    const int h = static_cast<int>(std::lround((panel.h + kShadow * 2) * s));

    // 面板左上角对准指针；放不下就向左 / 向上翻（贴着工作区边）。
    POINT anchor{static_cast<LONG>(window_dip.x * s), static_cast<LONG>(window_dip.y * s)};
    ClientToScreen(owner, &anchor);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT wa = mi.rcWork;
    const int shadow = static_cast<int>(std::lround(kShadow * s));
    int x = anchor.x - shadow, y = anchor.y - shadow;
    if (x + w - shadow > wa.right) x = anchor.x - w + shadow;
    if (y + h - shadow > wa.bottom) {
        y = anchor.y - h + shadow;
        menu.open_up = true;
    }
    x = (std::max)(x, static_cast<int>(wa.left) - shadow);
    y = (std::max)(y, static_cast<int>(wa.top) - shadow);

    if (!menu_window->Create()) {
        popup_open_ = false;
        return 0;
    }
    HWND popup = static_cast<HWND>(menu_window->NativeHandle());
    SetWindowPos(popup, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    menu.Start(GetTheme());
    menu_window->Show(SW_SHOWNOACTIVATE);
    // 宿主上残留的悬停 / 按下：菜单期间不再收鼠标，先清掉。
    MouseLeave();

    WeakRef<Control> keep_focus(Focused());
    bool quit = false;   // 循环里收到 WM_QUIT：PumpOnce 已置退出标志，App::Run 随后自然结束
    std::function<bool(void*)> filter = [&](void* raw) -> bool {
        MSG& m = *static_cast<MSG*>(raw);
        switch (m.message) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (m.wParam == VK_ESCAPE || m.wParam == VK_MENU || m.wParam == VK_F10) menu.Cancel();
            else if (m.wParam == VK_DOWN || (m.wParam == VK_TAB && !(GetKeyState(VK_SHIFT) & 0x8000))) menu.Move(1);
            else if (m.wParam == VK_UP || m.wParam == VK_TAB) menu.Move(-1);
            else if (m.wParam == VK_RETURN || m.wParam == VK_SPACE) menu.Activate();
            return true;   // 菜单打开时键盘不落到宿主
        case WM_CHAR:
        case WM_SYSCHAR:
        case WM_KEYUP:
        case WM_SYSKEYUP:
            return true;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_NCLBUTTONDOWN:
        case WM_NCRBUTTONDOWN:
            if (m.hwnd != popup) {   // 菜单外点击：关菜单并吃掉这一下（与系统菜单一致）
                menu.Cancel();
                return true;
            }
            return false;
        case WM_MOUSEWHEEL:
            return true;
        default:
            return false;
        }
    };
    const HWND fg0 = GetForegroundWindow();   // 只在前台"换走"时取消（无人值守测试时宿主本就不在前台）
    std::function<bool(void*)>* previous = MessageFilterSlot();
    MessageFilterSlot() = &filter;
    while (!menu.done) {
        if (!IsWindow(owner) || !IsWindow(popup)) {
            menu.Cancel();
            break;
        }
        // 宿主失活（Alt+Tab、点到别的程序）：取消。
        const HWND fg = GetForegroundWindow();
        if (fg != fg0 && fg != owner && fg != popup && GetAncestor(fg, GA_ROOTOWNER) != owner) {
            menu.Cancel();
            break;
        }
        if (!App::PumpOnce(true)) {
            quit = true;
            menu.Cancel();
            break;
        }
    }
    MessageFilterSlot() = previous;
    const int picked = menu.result;
    menu_window.reset();
    popup_open_ = false;
    (void)quit;
    if (keep_focus && Focused() != keep_focus.Get()) HostSetFocus(keep_focus.Get());
    return picked;
}

}  // namespace lg::rt
