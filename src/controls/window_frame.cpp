// window_frame.cpp —— lg::WindowFrame：透明标题区 + 三颗会融合的玻璃珠窗口按钮。
// windows.h 须在 LUMEN 头之前（其 win_undef.h 会清掉冲突宏）。
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include "lg/Type.h"
#include "lg/WindowFrame.h"
#include "runtime/hosted.h"
#include "lg/Glass.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

constexpr float kBead = 24.0f;          // 珠子直径
constexpr float kBeadGap = 9.0f;        // 珠子间距（静止时不融合）
constexpr float kRight = 14.0f;         // 右边距
constexpr float kLeftPad = 8.0f;
constexpr float kGrow = 0.18f;          // 悬停鼓起
constexpr float kFuseRest = 3.0f;       // smooth-min k：静止（不连）
constexpr float kFuseHot = 14.0f;       // 悬停时邻居与它融出液颈
constexpr float kLean = 3.5f;           // 悬停时邻居向它靠拢（DIP），颈部才连得上
constexpr float kTitlePad = 16.0f;
constexpr float kIcon = 16.0f;
const lg::Color kRed{0.898f, 0.282f, 0.302f, 1.0f};   // #E5484D

enum Btn { kMin = 0, kMax = 1, kClose = 2 };

// Content() 的行本身不接鼠标：空白处落回框（= 拖动区），子控件照常命中。
class PassRow final : public lg::Row {
protected:
    bool HitTransparent() const noexcept override { return true; }
};

// HitTransparent / CapturesOverlay 在 LUMEN 里是 protected：经派生类取成员指针调用，
// 判断与窗口自己的命中树（input_router HitTree）逐条一致。
struct HitPeek : lg::Control {
    static bool Transparent(const lg::Control& c) { return (c.*(&HitPeek::HitTransparent))(); }
    static bool Overlay(const lg::Control& c, lg::Point p) { return (c.*(&HitPeek::CapturesOverlay))(p); }
};

const lg::Control* HitTree(const lg::Control* c, lg::Point p) {
    if (!c || !c->Visible() || !c->Enabled() || !c->AbsoluteBounds().Contains(p)) return nullptr;
    if (HitPeek::Overlay(*c, p)) return HitPeek::Transparent(*c) ? nullptr : c;
    if (const lg::Panel* panel = c->AsPanel()) {
        if (!panel->ClipChildren() || panel->ChildrenClipBounds().Contains(p)) {
            const lg::Point q = panel->MapToChildren(p);
            for (size_t i = panel->ChildCount(); i-- > 0;) {
                if (const lg::Control* hit = HitTree(&panel->Child(i), q)) return hit;
            }
        }
    }
    return HitPeek::Transparent(*c) ? nullptr : c;
}

constexpr wchar_t kHookProp[] = L"lg.WindowFrame.hook";
struct FrameHook {
    WNDPROC prev = nullptr;
    WindowFrame* frame = nullptr;
};

}  // namespace

// 窗口过程钩子：只改 WM_NCHITTEST（HTCLIENT → HTCAPTION）与标题区双击，其余原样交回。
struct FrameHookAccess {
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        rt::detail::NativeCallback callback;
        auto* hook = static_cast<FrameHook*>(GetPropW(h, kHookProp));
        if (!hook) return DefWindowProcW(h, m, w, l);
        const WNDPROC prev = hook->prev;
        WindowFrame* frame = hook->frame;
        if (m == WM_NCDESTROY) {
            if (reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_WNDPROC)) == &Proc)
                SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(prev));
            RemovePropW(h, kHookProp);
            if (frame) frame->hook_ = nullptr;
            delete hook;
            return CallWindowProcW(prev, h, m, w, l);
        }
        if (frame && m == WM_NCHITTEST) {
            const LRESULT r = CallWindowProcW(prev, h, m, w, l);
            if (r != HTCLIENT) return r;   // 缩放边、透明圆角保持窗口自己的判断
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(h, &pt);
            const float s = static_cast<float>(GetDpiForWindow(h)) / 96.0f;
            return frame->DragAt({static_cast<float>(pt.x) / s, static_cast<float>(pt.y) / s}) ? HTCAPTION : r;
        }
        if (frame && m == WM_NCLBUTTONDBLCLK && w == HTCAPTION) {
            frame->ToggleMaximize();   // 尊重 ShowMaximize(false)
            return 0;
        }
        return CallWindowProcW(prev, h, m, w, l);
    }
};

namespace detail {

class CaptionButtons : public GlassOf<CaptionButtons> {
public:
    explicit CaptionButtons(WindowFrame& frame) : frame_(frame) {}

    bool show[3] = {true, true, true};
    void Repaint() { Invalidate(); }
    void Relayout() { RelayoutParent(); }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override {
        const int n = Count();
        return {kLeftPad + n * kBead + std::max(0, n - 1) * kBeadGap + kRight, WindowFrame::kHeight};
    }

    std::wstring AutomationName() const override { return L"Window controls"; }

    void OnMouseLeave() override {
        GlassOf::OnMouseLeave();
        Animate();
    }

    void OnMouseDown(lg::Point local, uint32_t) override {
        down_ = Hit(local);
        if (down_ < 0) return;
        BeginPress(local, BeadRect(down_, 0.0f), true);
    }

    void OnMouseUp(lg::Point local, uint32_t) override {
        const int was = down_;
        down_ = -1;
        if (pressed_) EndPress();
        if (was < 0 || Hit(local) != was) return;
        if (was == kMin) frame_.Minimize();
        else if (was == kMax) frame_.ToggleMaximize();
        else frame_.Close();
    }

    bool TickMotion(float dt) override {
        bool moving = GlassOf::TickMotion(dt);
        const bool still = MotionScale() <= 0.0f;
        const int hot = down_ >= 0 ? down_ : (hovered_ ? Hit(pointer_) : -1);
        for (int i = 0; i < 3; ++i) {
            const float to = hot == i ? 1.0f : 0.0f;
            if (still) grow_[i].Snap(to);
            else moving = grow_[i].Step(to, kit::kHoverX, dt) || moving;
        }
        const float r = hot == kClose ? 1.0f : 0.0f;
        if (still) red_.Snap(r);
        else moving = red_.Step(r, r > 0.5f ? kit::SpringParam{11.0f, 0.8f} : kit::SpringParam{16.0f, 1.0f}, dt) || moving;
        return moving;
    }

    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        const lg::PageColors p = Page(theme);
        const bool dark = p.dark;
        const float alpha = frame_.Active() ? 1.0f : 0.55f;
        // 先算三颗珠子的形状（鼓起的那颗变大），再逐颗画：邻居都传进去做 smooth-min 融合。
        GlassShape shapes[3];
        int ids[3];
        int n = 0;
        float hot_grow = 0.0f;
        float pull = 0.0f;   // 鼓起珠子的加权中心：邻居朝它靠
        float wsum = 0.0f;
        // 关闭是危险操作：它自己变红、单独成滴，不拉邻居、不融合（红色在颈部硬切很难看）。
        for (int i = 0; i < 2; ++i) {
            if (!show[i]) continue;
            const float gi = kit::Saturate(grow_[i].x);
            pull += CenterX(i) * gi;
            wsum += gi;
        }
        const float hot_x = wsum > 1e-3f ? pull / wsum : 0.0f;
        for (int i = 0; i < 3; ++i) {
            if (!show[i]) continue;
            lg::Rect r = BeadRect(i, std::max(0.0f, grow_[i].x));
            if (wsum > 1e-3f) {
                const float d = hot_x - CenterX(i);
                const float lean = std::clamp(d, -1.0f, 1.0f) * kLean * std::min(1.0f, wsum) * (1.0f - kit::Saturate(grow_[i].x));
                r.x += lean;
            }
            shapes[n] = {r, r.h * 0.5f};
            ids[n++] = i;
            if (i != kClose) hot_grow = std::max(hot_grow, kit::Saturate(grow_[i].x));
        }
        const float k = kit::Lerp(kFuseRest, kFuseHot, hot_grow);
        lg::Color ink = p.foreground;
        ink.a *= (dark ? 0.86f : 0.78f) * alpha;
        // 图形最后统一画：每颗珠子的玻璃都按融合场画（含邻居那一段），先画的珠子的图形会被后画的玻璃盖掉
        // （最小化 / 最大化曾经只剩空珠，只有最后画的关闭留下 ×）。
        lg::Rect glyph_rect[3];
        lg::Color glyph_ink[3];
        for (int j = 0; j < n; ++j) {
            const int i = ids[j];
            const lg::Rect r = shapes[j].rect;
            GlassShape others[2];
            int m = 0;
            for (int q = 0; q < n; ++q) {
                if (q != j) others[m++] = shapes[q];
            }
            // 关闭：红色从中心晕开，被玻璃一起弯折。
            GlassOverlay layers[1];
            int lc = 0;
            const float red = i == kClose ? kit::Saturate(red_.x) : 0.0f;
            if (red > 0.004f) {
                const float rr = r.h * 0.5f * (0.3f + 0.7f * red);
                lg::Color c = kRed;
                c.a *= std::min(1.0f, red * 1.5f) * alpha;
                layers[lc++] = {OverlayKind::Rect, CenterRect(r.x + r.w * 0.5f, r.y + r.h * 0.5f, rr, rr), rr, c};
            }
            GlassPaint g;
            g.shape = shapes[j];
            g.material = ResolveMaterial();
            if (dark) {
                // 暗页：宿主只采样近黑底，清透珠会消失——8% 白着色（与 List / StatusBar 一致）。
                g.material.tinted = true;
                g.material.color = {1.0f, 1.0f, 1.0f, 0.08f};
            }
            if (red > 0.004f) {
                // 关闭：玻璃本身也染上红，晕开的红不被清透玻璃冲淡。
                g.material.tinted = true;
                const lg::Color base = g.material.color;
                g.material.color = {kit::Lerp(dark ? 1.0f : base.r, kRed.r, red), kit::Lerp(dark ? 1.0f : base.g, kRed.g, red),
                                    kit::Lerp(dark ? 1.0f : base.b, kRed.b, red), kit::Lerp(dark ? 0.08f : 0.0f, 0.55f, red)};
            }
            g.rest_height = kBead;
            g.press = down_ == i ? press_.x : 0.0f;
            g.dark = dark;
            g.surface = p.stage;
            g.alpha = alpha;
            g.neighbors = others;
            g.neighbor_count = m;
            g.smooth_k = k;
            g.overlays = layers;
            g.overlay_count = lc;
            if (down_ == i || pressed_) FillLight(g, r, dark);
            if (!PaintGlass(painter, *this, g)) {
                painter.FillRoundedRect(r, r.h * 0.5f, dark ? lg::Color{1, 1, 1, 0.1f * alpha} : lg::Color{1, 1, 1, 0.65f * alpha});
                if (red > 0.004f) painter.FillRoundedRect(layers[0].rect, layers[0].radius, layers[0].color);
            }
            glyph_rect[j] = r;
            glyph_ink[j] = {ink.r + (1.0f - ink.r) * red, ink.g + (1.0f - ink.g) * red, ink.b + (1.0f - ink.b) * red,
                            std::max(ink.a, red * alpha)};
        }
        for (int j = 0; j < n; ++j) {
            const int i = ids[j];
            const lg::Rect r = glyph_rect[j];
            const lg::Color ic = glyph_ink[j];
            const float is = 12.0f * (r.h / kBead);
            const lg::Rect ir = CenterRect(r.x + r.w * 0.5f, r.y + r.h * 0.5f, is * 0.5f, is * 0.5f);
            if (i == kMax) {
                // 最大化：圆角方框；还原：后面再露出一角（两层窗口）。手画，线宽 1.25。
                const float sc = r.h / kBead, lw = 1.25f;
                const float side = (frame_.Maximized() ? 7.0f : 8.5f) * sc;
                const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
                const float off = frame_.Maximized() ? 1.25f * sc : 0.0f;
                const lg::Rect box{std::round(cx - side * 0.5f - off) + 0.5f, std::round(cy - side * 0.5f + off) + 0.5f, side, side};
                painter.StrokeRoundedRect(box, 1.8f * sc, ic, lw);
                if (frame_.Maximized()) {
                    // 后层：同样的圆角框右上偏移，只露出前框外面的部分（两段裁剪，圆角保留）。
                    const float g = 2.5f * sc;
                    const lg::Rect back{box.x + g, box.y - g, side, side};
                    const float pad = lw;
                    painter.PushClip({back.x - pad, back.y - pad, back.w + pad * 2.0f, box.y - lw - back.y + pad});
                    painter.StrokeRoundedRect(back, 1.8f * sc, ic, lw);
                    painter.PopClip();
                    painter.PushClip({box.x + side + lw, box.y - lw, back.x + back.w + pad - (box.x + side + lw), back.y + back.h + pad - (box.y - lw)});
                    painter.StrokeRoundedRect(back, 1.8f * sc, ic, lw);
                    painter.PopClip();
                }
            } else {
                DrawIcon(painter, i == kMin ? lg::Icon::KitMinus : lg::Icon::KitClose, ir, ic);
            }
        }
    }

private:
    int Count() const noexcept { return (show[0] ? 1 : 0) + (show[1] ? 1 : 0) + (show[2] ? 1 : 0); }

    // 第 i 颗（静止）中心 x（绝对 DIP）；隐藏的不占位。
    float CenterX(int i) const noexcept {
        const lg::Rect a = AbsoluteBounds();
        float x = a.x + kLeftPad + kBead * 0.5f;
        for (int q = 0; q < i; ++q) {
            if (show[q]) x += kBead + kBeadGap;
        }
        return x;
    }
    lg::Rect BeadRect(int i, float grow) const noexcept {
        const lg::Rect a = AbsoluteBounds();
        const float h = kBead * 0.5f * (1.0f + kGrow * grow);
        return CenterRect(CenterX(i), a.y + a.h * 0.5f, h, h);
    }
    int Hit(lg::Point local) const noexcept {
        const lg::Rect a = AbsoluteBounds();
        const lg::Point pt{a.x + local.x, a.y + local.y};
        for (int i = 0; i < 3; ++i) {
            if (!show[i]) continue;
            if (std::fabs(pt.x - CenterX(i)) <= (kBead + kBeadGap) * 0.5f && std::fabs(pt.y - (a.y + a.h * 0.5f)) <= a.h * 0.5f) return i;
        }
        return -1;
    }

    WindowFrame& frame_;
    int down_ = -1;
    kit::Spring grow_[3]{};
    kit::Spring red_{};
};

}  // namespace detail

WindowFrame::WindowFrame(lg::Window& window) : win_(window) {
    win_.CaptionVisible(false);
    content_ = &Add<PassRow>();
    content_->Spacing(8.0f).AlignCross(lg::Row::CrossAlign::Center);
    buttons_ = &Add<detail::CaptionButtons>(*this);
    HWND h = static_cast<HWND>(win_.NativeHandle());
    maximized_ = win_.Maximized();
    if (h) {
        auto* hook = static_cast<FrameHook*>(GetPropW(h, kHookProp));
        if (!hook) {
            hook = new FrameHook;
            hook->prev = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_WNDPROC));
            SetPropW(h, kHookProp, hook);
            SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&FrameHookAccess::Proc));
        }
        hook->frame = this;
        hook_ = hook;
    }
    activated_ = win_.BindActivated([this](bool on) {
        active_ = on;
        Invalidate();
        buttons_->Repaint();
    });
    native_ = win_.BindNativeMessage([this](uint32_t msg, std::uintptr_t wp, std::intptr_t) {
        if (msg != WM_SIZE) return;
        const bool m = win_.FrameTarget() != win_.NativeHandle() ? win_.Maximized() : wp == SIZE_MAXIMIZED;
        if (m != maximized_) {
            maximized_ = m;
            buttons_->Repaint();
        }
    });
}

WindowFrame::~WindowFrame() {
    // 窗口还在：钩子留着（别人可能已在其后再挂过程），只断开到本框的指针，之后原样转发。
    if (auto* hook = static_cast<FrameHook*>(hook_); hook && hook->frame == this) hook->frame = nullptr;
}

bool WindowFrame::DragAt(lg::Point p) const {
    if (win_.ModalRoot()) return false;
    const lg::Control* root = this;
    for (const lg::Control* c = this; c; c = c->Parent()) {
        if (!c->Visible() || !c->Enabled()) return false;   // 全屏收起框等
        root = c;
    }
    if (!AbsoluteBounds().Contains(p)) return false;
    const lg::Control* hit = HitTree(root, p);
    if (hit == this) return true;   // 框自身：图标、标题、边距、Content 的空白
    bool inside = false;
    for (const lg::Control* c = hit; c; c = c->Parent()) {
        if (c == this) {
            inside = true;
            break;
        }
    }
    if (!inside) return false;      // 盖在框上的浮层 / 顶层（菜单、弹出面）
    const auto* src = dynamic_cast<const CaptionDragSource*>(hit);
    return src && src->DragsWindowAt(p);
}

WindowFrame& WindowFrame::Title(std::wstring_view text) {
    title_ = std::wstring(text);
    title_run_.Set(title_, type::kCaption, type::kSemibold);
    RelayoutParent();
    Invalidate();
    return *this;
}

WindowFrame& WindowFrame::Icon(lg::Icon icon) {
    icon_ = icon;
    RelayoutParent();
    return *this;
}

WindowFrame& WindowFrame::Icon(lg::IconImage image) {
    image_ = std::move(image);
    RelayoutParent();
    Invalidate();
    return *this;
}

WindowFrame& WindowFrame::ShowMinimize(bool on) {
    buttons_->show[kMin] = on;
    buttons_->Relayout();
    return *this;
}

WindowFrame& WindowFrame::ShowMaximize(bool on) {
    buttons_->show[kMax] = on;
    buttons_->Relayout();
    return *this;
}

WindowFrame& WindowFrame::OnClose(std::function<bool()> fn) {
    on_close_ = std::move(fn);
    return *this;
}

void WindowFrame::Minimize() {
    win_.Minimize();
}

void WindowFrame::ToggleMaximize() {
    if (!buttons_->show[kMax]) return;
    win_.ToggleMaximize();
}

void WindowFrame::Close() {
    if (on_close_ && !on_close_()) return;
    win_.Close();
}

float WindowFrame::TitleRight() const noexcept {
    float x = kTitlePad;
    if (HasIcon()) x += IconW() + 8.0f;
    if (!title_.empty()) x += std::ceil(title_run_.Size().w);
    return x;
}

lg::Size WindowFrame::Measure(lg::Size available, const lg::Theme& theme) {
    const float w = available.w < 1e5f ? available.w : 800.0f;
    const lg::Size b = MeasureChildAt(1, {w, kHeight}, theme);
    MeasureChildAt(0, {std::max(0.0f, w - TitleRight() - 16.0f - b.w), kHeight}, theme);
    return {w, kHeight};
}

void WindowFrame::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    const float bw = ChildDesired(1).w;
    const float left = TitleRight() + 16.0f;
    Child(0).SetBounds({left, 0.0f, std::max(0.0f, absolute.w - left - bw), kHeight});
    Child(1).SetBounds({absolute.w - bw, 0.0f, bw, kHeight});
    ArrangeChildAt(0);
    ArrangeChildAt(1);
}

void WindowFrame::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    lg::PanelOf<WindowFrame>::Prepare(painter, theme);
    if (title_.empty()) return;
    const lg::PageColors p = PageOf(*this, theme);
    const lg::Rect a = AbsoluteBounds();
    lg::Color ink = p.foreground;
    ink.a *= active_ ? 0.9f : 0.45f;
    const float x = a.x + kTitlePad + (HasIcon() ? IconW() + 8.0f : 0.0f);
    title_run_.Prepare(painter, {std::round(x), std::round(a.y + (kHeight - title_run_.Size().h) * 0.5f)}, ink, p.stage);
}

void WindowFrame::Draw(lg::Painter& painter, const lg::Theme& theme) {
    lg::PanelOf<WindowFrame>::Draw(painter, theme);
    const lg::PageColors p = PageOf(*this, theme);
    const lg::Rect a = AbsoluteBounds();
    lg::Color ink = p.foreground;
    ink.a *= active_ ? 0.9f : 0.45f;
    float x = a.x + kTitlePad;
    if (!image_.Empty()) {
        const float s = IconW();
        image_.Draw(painter, {x, std::round(a.y + (kHeight - s) * 0.5f), s, s});
        x += s + 8.0f;
    } else if (icon_ != lg::Icon::None) {
        lg::Color ic = ink;
        ic.a *= 0.8f;
        DrawIcon(painter, icon_, {x, std::round(a.y + (kHeight - kIcon) * 0.5f), kIcon, kIcon}, ic);
        x += kIcon + 8.0f;
    }
    if (!title_.empty()) title_run_.Draw(painter, {std::round(x), std::round(a.y + (kHeight - title_run_.Size().h) * 0.5f)}, ink, p.stage);
}

void WindowFrame::OnMouseDown(lg::Point, uint32_t) {
    // 空白处按下：交给系统的标题栏拖动（移动、贴边分屏、拖离最大化都由系统完成）。
    HWND h = static_cast<HWND>(win_.FrameTarget());
    if (!h) return;
    // 正常情况下空白处已被 WM_NCHITTEST 报成标题栏、走不到这里；兜底时带上真实屏幕坐标。
    const DWORD pos = GetMessagePos();
    ReleaseCapture();
    SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, static_cast<LPARAM>(pos));
}

void WindowFrame::OnMouseDoubleClick(lg::Point) { ToggleMaximize(); }

}  // namespace lg
