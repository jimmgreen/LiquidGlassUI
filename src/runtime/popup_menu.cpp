// lg::rt 液态玻璃弹出菜单：Host::HostPopupMenu 的窗口实现。
//
// 嵌入模式的编辑菜单直接画在原有树上，保留编辑焦点，不建立窗口或嵌套消息循环。
// 独立应用沿用原窗口实现：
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
    explicit GlassMenu(std::span<const PopupMenuItem> items, Size room = {}) : items_(items.begin(), items.end()) {
        float label_w = 0.0f, key_w = 0.0f;
        for (const auto& it : items_) {
            if (it.label.empty()) continue;
            label_w = (std::max)(label_w, MeasureUiText(it.label, TextRole::Body).w);
            if (!it.shortcut.empty()) key_w = (std::max)(key_w, MeasureUiText(it.shortcut, TextRole::Caption).w);
            if (it.checked) has_check_ = true;
        }
        panel_w_ = (std::max)(196.0f, std::ceil(16.0f + label_w + (key_w > 0 ? 36.0f + key_w : 0.0f) + (has_check_ ? 28.0f : 0.0f) + 16.0f + kPad * 2));
        if (room.w > 0) {
            panel_w_ = (std::min)(panel_w_, room.w);
            const auto lines = std::count_if(items_.begin(), items_.end(), [](const auto& it) { return !it.label.empty(); });
            const float rest = room.h - 2 * kPad - kSepH * static_cast<float>(items_.size() - static_cast<size_t>(lines));
            if (lines) row_h_ = std::clamp(std::floor(rest / static_cast<float>(lines)), 18.0f, kRowH);
        }
        key_w_ = std::ceil(key_w);
        show_keys_ = panel_w_ >= 2 * kPad + 24.0f + label_w + 20.0f + key_w;
        float y = kPad;
        for (const auto& it : items_) {
            tops_.push_back(y);
            y += it.label.empty() ? kSepH : row_h_;
        }
        panel_h_ = y + kPad;
    }

    Size PanelSize() const noexcept { return {panel_w_, panel_h_}; }
    Size Measure(Size, const Theme&) override { return {panel_w_ + kShadow * 2, panel_h_ + kShadow * 2}; }

    std::function<void(int)> on_finish;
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
        std::wstring name = it.shortcut.empty() ? it.label : it.label + L"  " + it.shortcut;
        if (it.checked) name += L"（已选中）";
        return name;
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
        return {p.x + kPad, p.y + tops_[static_cast<size_t>(i)], p.w - kPad * 2, items_[static_cast<size_t>(i)].label.empty() ? kSepH : row_h_};
    }

    bool OnKey(uint32_t vk) override {
        switch (vk) {
        case VK_HOME: hot_ = -1; [[fallthrough]];
        case VK_DOWN: Move(1); break;
        case VK_END: hot_ = -1; [[fallthrough]];
        case VK_UP: Move(-1); break;
        case VK_RETURN: Activate(); break;
        case VK_ESCAPE:
        case VK_MENU:
        case VK_F10:
        case VK_APPS:
        case VK_TAB: Cancel(); break;
        default:
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                for (int i = 0; i < AutomationItemCount(); ++i) {
                    const auto& key = items_[static_cast<size_t>(i)].shortcut;
                    if (Selectable(i) && !key.empty() && key.back() == vk) return AutomationSelectIndex(i);
                }
            }
        }
        return true;
    }

    void OnMouseDown(Point local, uint32_t buttons) override {
        if (on_finish) down_ = (buttons & kMouseLeft) ? RowAt(local) : -1;
    }
    void OnMouseMove(Point local, uint32_t) override { SetHot(RowAt(local), false); }
    void OnMouseLeave() override {
        ControlOf<GlassMenu>::OnMouseLeave();
        if (!keyboard_hot_) SetHot(-1, false);
    }
    void OnMouseUp(Point local, uint32_t) override {
        const int i = RowAt(local);
        if (on_finish && i != down_) { Cancel(); return; }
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
        // 嵌入菜单下面直接是表格文字。先垫主题底色压低透字，再叠镜面与边缘高光。
        if (on_finish) p.FillRoundedRect(panel, kRadius, A(th.bg, 0.92f));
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
            float h = row_h_ + stretch;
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
            Color ink = it.enabled ? th.text : A(th.text, 0.46f);
            if (hot && it.enabled && !dark) ink = Color{0.04f, 0.22f, 0.52f, 1.0f};
            Rect row{panel.x + kPad + 12, y, panel.w - kPad * 2 - 24, row_h_};
            if (show_keys_ && !it.shortcut.empty()) {
                const float h = (std::min)(21.0f, row_h_ - 3.0f);
                const Rect key{row.Right() - key_w_ - 12, y + (row_h_ - h) * 0.5f, key_w_ + 12, h};
                p.FillRoundedRect(key, 6, A(th.text, it.enabled ? 0.075f : 0.035f));
                p.StrokeRoundedRect(key, 6, A(th.text, it.enabled ? 0.12f : 0.055f), 1.0f);
                p.DrawText(it.shortcut, key, TextRole::Caption, A(th.text, it.enabled ? 0.75f : 0.42f), Align::Center);
                row.w -= key.w + 8;
            }
            if (it.checked) {
                // 勾：两笔圆头线（亮场深一点的蓝，暗场原色），不加底框。
                const float cx = row.Right() - 7.0f, cy = y + row_h_ * 0.5f;
                const Color c = it.enabled ? (dark ? th.accent : Color{0.10f, 0.42f, 0.95f, 1.0f}) : A(th.text, 0.42f);
                p.DrawLine({cx - 5.5f, cy + 0.2f}, {cx - 1.8f, cy + 3.8f}, c, 1.8f);
                p.DrawLine({cx - 1.8f, cy + 3.8f}, {cx + 5.0f, cy - 3.6f}, c, 1.8f);
                row.w -= 22.0f;
            }
            p.DrawText(it.label, row, TextRole::Body, ink);
        }
        p.PopTransform();
        p.PopTransform();
        p.PopOpacity();
    }

private:
    bool has_check_ = false;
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
            if (y >= tops_[i] && y < tops_[i] + row_h_) return static_cast<int>(i);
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
        if (auto finish = std::move(on_finish)) finish(id);   // 可同步销毁菜单与原编辑器
    }

    std::vector<PopupMenuItem> items_;
    std::vector<float> tops_;
    float panel_w_ = 0, panel_h_ = 0, key_w_ = 0, row_h_ = kRowH;
    bool show_keys_ = true;
    int hot_ = -1, down_ = -1;
    bool keyboard_hot_ = false;
    bool snap_ = false;
    SpringMotion open_{};
    SpringMotion bead_y_{};
    SpringMotion bead_a_{};
};

}  // namespace

void Tree::ShowEditMenu(std::span<const PopupMenuItem> items, Point point, std::function<void(int)> pick) {
    constexpr float gap = 4.0f;
    if (!focused_ || !focused_->CanInteract() || edit_menu_ || client_.w < 72 || client_.h < 104) return;
    auto menu = std::make_unique<GlassMenu>(items, Size{client_.w - gap * 2, client_.h - gap * 2});
    const Size s = menu->PanelSize();
    menu->open_up = point.y + s.h + gap > client_.h && point.y > client_.h * 0.5f;
    const float x = std::clamp(point.x, gap, (std::max)(gap, client_.w - gap - s.w));
    const float y = std::clamp(menu->open_up ? point.y - s.h : point.y, gap, (std::max)(gap, client_.h - gap - s.h));
    menu->on_finish = [this, pick = std::move(pick)](int id) {
        const bool valid = id && focused_ && focused_->CanInteract();
        DismissEditMenu();
        if (valid) pick(id);
    };
    auto* view = menu.get();
    edit_menu_ = std::move(menu);
    Control::BindHostRecursive(view, this);
    edit_menu_->Arrange({x - kShadow, y - kShadow, s.w + 2 * kShadow, s.h + 2 * kShadow});
    // PushModal 可能触发鼠标离开回调，并导致表格移除编辑器。
    if (!PushModal(*view)) { DismissEditMenu(); return; }
    if (edit_menu_.get() != view) return;
    view->Start(theme_);
    HostInvalidate({});
}

int Window::HostPopupMenu(std::span<const PopupMenuItem> items, Point window_dip, int tone) {
    if (App::Hosted()) return 0;   // 不能在外部消息泵中另起同步菜单循环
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
    // 页面明暗由控件指定时按它取玻璃主题（动效开关 / 光强沿用窗口）。
    Theme menu_theme = GetTheme();
    if (tone == 1 || tone == 2) {
        const Theme base = menu_theme;
        menu_theme = MakeGlassTheme(tone == 2, base.glow_intensity, base.light_tone);
        menu_theme.motion_scale = base.motion_scale;
    }
    menu_window->SetTheme(menu_theme);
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
    menu.Start(menu_theme);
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
