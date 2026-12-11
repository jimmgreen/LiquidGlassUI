// rt_demo —— 独立底层（lg::rt）冒烟示例：无边框窗口 + 自绘标题栏珠子 + 悬停/按下动画的玻璃按钮。
// 不链接 LUMEN；只用 lg_runtime。用于目测合成交换链、DPI、非客户命中、动画时钟与局部重绘。
#include <windows.h>

#include "lg/runtime/Panel.h"
#include "lg/runtime/Painter.h"
#include "lg/runtime/Text.h"
#include "lg/runtime/Window.h"
#include "lg/runtime/Dialogs.h"
#include "lg/runtime/ScrollViewer.h"
#include "lg/runtime/TextBox.h"
#include "lg/runtime/Shader.h"

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string>

namespace rt = lg::rt;

namespace {

rt::Color Mix(rt::Color a, rt::Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

bool g_dark = false;
bool g_shader = true;   // 默认用窗口背景着色层（MeshGradient）；--static 回到静态渐变
rt::Window* g_win = nullptr;
// 诊断：LG_RT_TRACE=1 时把输入 / 帧事件追加到 %TEMP%\\lg_rt_demo.log
void Trace(const char* what) {
    static const bool on = GetEnvironmentVariableW(L"LG_RT_TRACE", nullptr, 0) > 0;
    if (!on) return;
    wchar_t path[MAX_PATH];
    GetTempPathW(MAX_PATH, path);
    wcscat_s(path, L"lg_rt_demo.log");
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"a") == 0 && f) {
        std::fprintf(f, "%lu %s frames=%d dirty=%d anim=%d\n", GetTickCount(), what, g_win ? g_win->FramesPresented() : -1,
                     g_win && g_win->HasDirty() ? 1 : 0, g_win && g_win->Animating() ? 1 : 0);
        std::fclose(f);
    }
}

// 彩色背景：默认由窗口背景着色层（独立合成层，MeshGradient 缓慢流动）提供，这里只铺一层薄纱压住饱和度；
// --static：渐变底 + 三团柔光（玻璃要有东西可折射）。
class Backdrop : public rt::PanelOf<Backdrop> {
public:
    void Draw(rt::Painter& p, const rt::Theme&) override {
        const rt::Rect r = absolute_;
        if (g_shader) {
            p.FillRect(r, g_dark ? rt::Color{0.03f, 0.04f, 0.10f, 0.38f} : rt::Color{1, 1, 1, 0.12f});
            rt::Panel::Draw(p, rt::Theme{});
            return;
        }
        const rt::Color top = g_dark ? rt::Color{0.07f, 0.08f, 0.16f, 1} : rt::Color{0.86f, 0.90f, 0.99f, 1};
        const rt::Color bottom = g_dark ? rt::Color{0.14f, 0.07f, 0.18f, 1} : rt::Color{0.99f, 0.89f, 0.93f, 1};
        p.FillRoundedRectLinear(r, 0.0f, top, bottom);
        p.FillRoundedRectRadial(r, 0.0f, {r.x + r.w * 0.18f, r.y + r.h * 0.30f}, r.w * 0.32f,
                                g_dark ? rt::Color{0.25f, 0.35f, 0.95f, 0.70f} : rt::Color{0.35f, 0.55f, 1.0f, 0.80f}, {0, 0, 0, 0}, 1.0f);
        p.FillRoundedRectRadial(r, 0.0f, {r.x + r.w * 0.82f, r.y + r.h * 0.72f}, r.w * 0.30f,
                                g_dark ? rt::Color{0.85f, 0.25f, 0.55f, 0.60f} : rt::Color{1.0f, 0.45f, 0.65f, 0.80f}, {0, 0, 0, 0}, 1.0f);
        p.FillRoundedRectRadial(r, 0.0f, {r.x + r.w * 0.55f, r.y + r.h * 0.15f}, r.w * 0.22f,
                                g_dark ? rt::Color{0.20f, 0.75f, 0.65f, 0.50f} : rt::Color{0.35f, 0.88f, 0.75f, 0.70f}, {0, 0, 0, 0}, 1.0f);
        rt::Panel::Draw(p, rt::Theme{});
    }
};

// 标题栏珠子：关闭 / 最大化 / 最小化。悬停放大、显符号。
class Bead : public rt::ControlOf<Bead> {
public:
    enum Kind { Close, Max, Min };
    explicit Bead(Kind k) : kind_(k) {}
    // 读屏：标题栏三颗珠子是按钮，Invoke 执行对应窗口命令。
    rt::AutomationControlType AutomationType() const noexcept override { return rt::AutomationControlType::Button; }
    uint32_t AutomationPatterns() const noexcept override { return rt::kPatternInvoke; }
    std::wstring AutomationName() const override { return kind_ == Close ? L"关闭" : (kind_ == Max ? L"最大化" : L"最小化"); }
    bool AutomationInvoke() override {
        rt::Window* w = WindowOf();
        if (!w) return false;
        if (kind_ == Close) w->Close();
        else if (kind_ == Max) w->ToggleMaximize();
        else w->Minimize();
        return true;
    }
    rt::Size Measure(rt::Size, const rt::Theme&) override { return {24, 24}; }
    void Draw(rt::Painter& p, const rt::Theme&) override {
        const rt::Color base = kind_ == Close ? rt::Color{0.898f, 0.282f, 0.302f, 1} : (kind_ == Max ? rt::Color{0.30f, 0.78f, 0.45f, 1} : rt::Color{0.98f, 0.72f, 0.20f, 1});
        const float s = 1.0f + 0.12f * hover_ - 0.08f * press_;
        const rt::Point c{absolute_.x + 12, absolute_.y + 12};
        const float rad = 7.0f * s;
        const rt::Rect d{c.x - rad, c.y - rad, rad * 2, rad * 2};
        if (hover_ > 0.01f) p.DrawGlow(d, rad, rt::Color{base.r, base.g, base.b, 0.40f * hover_}, 0.5f);
        p.FillRoundedRectRadial(d, rad, {c.x - rad * 0.3f, c.y - rad * 0.4f}, rad * 1.6f, Mix(base, {1, 1, 1, 1}, 0.35f), base, 1.0f);
        p.FillRoundedRectLinear({d.x + rad * 0.35f, d.y + rad * 0.12f, rad * 1.3f, rad * 0.8f}, rad * 0.4f, {1, 1, 1, 0.55f}, {1, 1, 1, 0.0f});
        p.StrokeRoundedRect(d, rad, {0, 0, 0, 0.18f}, 0.8f);
        if (hover_ > 0.05f) {
            const rt::Color ink{0.25f, 0.05f, 0.05f, 0.75f * hover_};
            const float k = 3.0f;
            if (kind_ == Close) {
                p.DrawLine({c.x - k, c.y - k}, {c.x + k, c.y + k}, ink, 1.4f);
                p.DrawLine({c.x - k, c.y + k}, {c.x + k, c.y - k}, ink, 1.4f);
            } else if (kind_ == Max) {
                p.StrokeRoundedRect({c.x - k, c.y - k, 2 * k, 2 * k}, 1.0f, ink, 1.3f);
            } else {
                p.DrawLine({c.x - k, c.y}, {c.x + k, c.y}, ink, 1.4f);
            }
        }
    }
    void OnMouseEnter() override { Kick(); }
    void OnMouseLeave() override { Kick(); }
    void OnMouseDown(rt::Point, uint32_t) override { Kick(); }
    void OnMouseUp(rt::Point l, uint32_t) override {
        Kick();
        if (l.x < 0 || l.y < 0 || l.x > 24 || l.y > 24) return;
        if (auto* w = WindowOf()) {
            if (kind_ == Close) w->Close();
            else if (kind_ == Max) w->ToggleMaximize();
            else w->Minimize();
        }
    }
    bool OnAnimate(float dt) override {
        bool more = EaseTo(hover_, hovered_ ? 1.0f : 0.0f, dt, 16.0f);
        more |= EaseTo(press_, pressed_ ? 1.0f : 0.0f, dt, 22.0f);
        Invalidate();
        return more;
    }

private:
    void Kick() { Animate(); Invalidate(); }
    Kind kind_;
    float hover_ = 0.0f, press_ = 0.0f;
};

// 玻璃按钮：透光体 + 顶部高光 + 边缘折射环；悬停发光、按下压缩。
class GlassButton : public rt::ControlOf<GlassButton> {
public:
    GlassButton(std::wstring text, rt::Color tint) : text_(std::move(text)), tint_(tint) {}
    rt::Size Measure(rt::Size, const rt::Theme&) override {
        return {rt::MeasureUiText(text_, rt::TextRole::BodyStrong).w + 44.0f, 40.0f};
    }
    void Draw(rt::Painter& p, const rt::Theme&) override {
        const rt::Rect r = absolute_;
        const float rad = r.h * 0.5f;
        const rt::Point mid{r.x + r.w * 0.5f, r.y + r.h * 0.5f};
        p.PushScale(mid, 1.0f + 0.04f * hover_ - 0.06f * press_, 1.0f + 0.04f * hover_ - 0.08f * press_);
        if (hover_ > 0.01f) p.DrawGlow(r, rad, rt::Color{tint_.r, tint_.g, tint_.b, 0.45f * hover_}, 0.7f);
        const rt::Color body = g_dark ? rt::Color{1, 1, 1, 0.10f} : rt::Color{1, 1, 1, 0.42f};
        p.FillRoundedRectRadial(r, rad, {mid.x, r.y + r.h * 1.1f}, r.w * 0.6f, Mix(body, rt::Color{tint_.r, tint_.g, tint_.b, 0.35f}, 0.6f), body, 1.0f);
        p.FillRoundedRectLinear({r.x + 6, r.y + 2, r.w - 12, r.h * 0.48f}, rad - 4, {1, 1, 1, g_dark ? 0.22f : 0.65f}, {1, 1, 1, 0.0f});
        p.StrokeRoundedRect(r, rad, {1, 1, 1, g_dark ? 0.30f : 0.85f}, 1.2f);
        p.StrokeRoundedRect({r.x + 1.5f, r.y + 1.5f, r.w - 3, r.h - 3}, rad - 1.5f, rt::Color{tint_.r, tint_.g, tint_.b, 0.35f}, 1.0f);
        const rt::Color ink = g_dark ? rt::Color{0.95f, 0.96f, 1.0f, 1} : Mix(tint_, {0.05f, 0.06f, 0.12f, 1}, 0.55f);
        p.DrawText(text_, r, rt::TextRole::BodyStrong, ink, rt::Align::Center);
        if (FocusVisible()) {   // 键盘焦点：同色光环外扩一圈（:focus-visible，鼠标点击不出现）
            p.DrawGlow(r, rad, rt::Color{tint_.r, tint_.g, tint_.b, 0.55f}, 0.45f);
            p.StrokeRoundedRect(r.Inset(-3, -3), rad + 3, rt::Color{tint_.r, tint_.g, tint_.b, 0.85f}, 1.5f);
        }
        p.PopTransform();
    }
    void OnMouseEnter() override { Trace("btn enter"); Kick(); }
    void OnMouseLeave() override { Trace("btn leave"); Kick(); }
    void OnMouseDown(rt::Point, uint32_t) override { Trace("btn down"); Kick(); }
    void OnMouseUp(rt::Point, uint32_t) override {
        Trace(hovered_ ? "btn up hovered" : "btn up NOT hovered");
        Kick();
        if (hovered_ && on_click_) on_click_();
    }
    rt::CursorShape CursorAt(rt::Point) const override { return rt::CursorShape::Hand; }
    bool OnAnimate(float dt) override {
        bool more = EaseTo(hover_, hovered_ ? 1.0f : 0.0f, dt, 14.0f);
        more |= EaseTo(press_, pressed_ ? 1.0f : 0.0f, dt, 24.0f);
        Invalidate();
        return more;
    }
    GlassButton& OnClick(std::function<void()> fn) { on_click_ = std::move(fn); return *this; }
    // 键盘 + 读屏：Tab 可达，Enter / 空格按下；UIA 暴露为按钮（Invoke = 点击）。
    bool Focusable() const noexcept override { return true; }
    bool OnKey(uint32_t vk) override {
        if (vk != VK_RETURN && vk != VK_SPACE) return false;
        if (on_click_) on_click_();
        return true;
    }
    rt::AutomationControlType AutomationType() const noexcept override { return rt::AutomationControlType::Button; }
    uint32_t AutomationPatterns() const noexcept override { return rt::kPatternInvoke; }
    std::wstring AutomationName() const override { return AccessibleName().empty() ? text_ : AccessibleName(); }
    bool AutomationInvoke() override {
        if (!on_click_) return false;
        on_click_();
        return true;
    }

private:
    void Kick() { Animate(); Invalidate(); }
    std::wstring text_;
    rt::Color tint_;
    float hover_ = 0.0f, press_ = 0.0f;
    std::function<void()> on_click_;
};

class Label : public rt::ControlOf<Label> {
public:
    Label(std::wstring t, rt::TextRole role, float alpha = 1.0f) : text_(std::move(t)), role_(role), alpha_(alpha) {}
    rt::Size Measure(rt::Size av, const rt::Theme&) override {
        const float w = std::isfinite(av.w) ? av.w : 600.0f;
        return {w, rt::MeasureWrappedHeight(text_, role_, w)};
    }
    void Draw(rt::Painter& p, const rt::Theme&) override {
        const rt::Color ink = g_dark ? rt::Color{0.94f, 0.95f, 1.0f, alpha_} : rt::Color{0.08f, 0.09f, 0.16f, alpha_};
        p.DrawTextWrapped(text_, absolute_, role_, ink);
    }
    void SetText(std::wstring t) {
        if (t == text_) return;
        text_ = std::move(t);
        Invalidate();
        Trace("label set");
        NotifyAutomation(rt::AutomationChange::Name);
        if (live_) NotifyAutomation(rt::AutomationChange::LiveRegion);   // 状态行：讲述人自动播报
    }
    Label& Live(bool v = true) { live_ = v; return *this; }
    rt::AutomationControlType AutomationType() const noexcept override { return rt::AutomationControlType::Text; }
    std::wstring AutomationName() const override { return text_; }
    int AutomationLiveSetting() const noexcept override { return live_ ? 1 : 0; }

private:
    std::wstring text_;
    bool live_ = false;
    rt::TextRole role_;
    float alpha_;
};

// 最近文档行：悬停时浮起一条玻璃高光。
class DocRow : public rt::ControlOf<DocRow> {
public:
    const std::wstring& Name() const noexcept { return name_; }
    rt::AutomationControlType AutomationType() const noexcept override { return rt::AutomationControlType::ListItem; }
    std::wstring AutomationName() const override { return name_ + L"，" + meta_; }
    DocRow(std::wstring name, std::wstring meta) : name_(std::move(name)), meta_(std::move(meta)) {}
    rt::Size Measure(rt::Size av, const rt::Theme&) override { return {std::isfinite(av.w) ? av.w : 400.0f, 40.0f}; }
    void Draw(rt::Painter& p, const rt::Theme&) override {
        const rt::Rect r = absolute_;
        if (hover_ > 0.01f) {
            p.FillRoundedRect(r, 12, rt::Color{1, 1, 1, (g_dark ? 0.08f : 0.45f) * hover_});
            p.StrokeRoundedRect(r, 12, rt::Color{1, 1, 1, (g_dark ? 0.18f : 0.9f) * hover_}, 1.0f);
        }
        const rt::Color ink = g_dark ? rt::Color{0.94f, 0.95f, 1.0f, 1} : rt::Color{0.08f, 0.09f, 0.16f, 1};
        p.FillRoundedRectLinear({r.x + 10, r.y + 9, 18, 22}, 4, {0.95f, 0.36f, 0.40f, 0.95f}, {0.85f, 0.20f, 0.30f, 0.95f});
        p.FillRoundedRect({r.x + 14, r.y + 20, 10, 1.6f}, 0.8f, {1, 1, 1, 0.9f});
        p.FillRoundedRect({r.x + 14, r.y + 24, 7, 1.6f}, 0.8f, {1, 1, 1, 0.75f});
        p.DrawText(name_, {r.x + 40, r.y, r.w - 180, r.h}, rt::TextRole::Body, ink);
        p.DrawText(meta_, {r.Right() - 140, r.y, 130, r.h}, rt::TextRole::Caption, rt::Color{ink.r, ink.g, ink.b, 0.55f}, rt::Align::Trailing);
    }
    void OnMouseEnter() override { Animate(); }
    void OnMouseLeave() override { Animate(); }
    bool OnAnimate(float dt) override {
        const bool more = EaseTo(hover_, hovered_ ? 1.0f : 0.0f, dt, 18.0f);
        Invalidate();
        return more;
    }

private:
    std::wstring name_, meta_;
    float hover_ = 0.0f;
};

// 玻璃卡片：半透体 + 顶缘高光。
class GlassCard : public rt::PanelOf<GlassCard> {
public:
    void Draw(rt::Painter& p, const rt::Theme& th) override {
        const rt::Rect r = absolute_;
        p.FillRoundedRect(r, 22, g_dark ? rt::Color{1, 1, 1, 0.07f} : rt::Color{1, 1, 1, 0.38f});
        p.FillRoundedRectLinear({r.x + 1, r.y + 1, r.w - 2, 60}, 21, {1, 1, 1, g_dark ? 0.10f : 0.45f}, {1, 1, 1, 0});
        p.StrokeRoundedRect(r, 22, {1, 1, 1, g_dark ? 0.22f : 0.80f}, 1.0f);
        rt::Panel::Draw(p, th);
    }
};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmd, int) {
    g_dark = cmd && std::wstring(cmd).find(L"dark") != std::wstring::npos;
    g_shader = !(cmd && std::wstring(cmd).find(L"static") != std::wstring::npos);
    rt::App::Init();
    rt::WindowOptions o;
    o.title = L"LiquidGlass runtime";
    o.width = 720;
    o.height = 440;
    o.caption = false;
    rt::Window win(o);
    g_win = &win;
    auto trace_conn = win.BindNativeMessage([](uint32_t m, std::uintptr_t, std::intptr_t) {
        if (m == WM_LBUTTONDOWN) Trace("WM_LBUTTONDOWN");
        else if (m == WM_LBUTTONUP) Trace("WM_LBUTTONUP");
        else if (m == WM_MOUSELEAVE) Trace("WM_MOUSELEAVE");
        else if (m == WM_PAINT) Trace("WM_PAINT");
        else if (m == WM_MOUSEWHEEL) Trace("WM_MOUSEWHEEL");
    });

    win.SetTheme(rt::MakeGlassTheme(g_dark));
    if (g_shader) {
        // 背景着色层：网格渐变色斑缓慢漂移；窗口失焦 / 最小化 / 系统关闭动画时停帧，零开销。
        rt::ShaderBackdrop bd;
        bd.enabled = true;
        bd.params.kind = rt::ShaderKind::MeshGradient;
        bd.params.palette = g_dark ? rt::ShaderPalette::Of({rt::Color::Hex(0x1E1B4B), rt::Color::Hex(0x4338CA), rt::Color::Hex(0x9D174D),
                                                            rt::Color::Hex(0x0F766E), rt::Color::Hex(0x312E81)})
                                   : rt::ShaderPalette::Of({rt::Color::Hex(0x9DBBFF), rt::Color::Hex(0x5B8CFF), rt::Color::Hex(0xFF8FBF),
                                                            rt::Color::Hex(0x6FDCC2), rt::Color::Hex(0xC4A8FF)});
        bd.params.shape.distortion = 0.75f;
        bd.params.shape.swirl = 0.25f;
        bd.params.time = 12.0f;
        bd.speed = 0.35f;
        bd.max_fps = 30.0f;
        bd.resolution = 0.5f;
        bd.pause_inactive = !(cmd && std::wstring(cmd).find(L"keep-playing") != std::wstring::npos);   // 诊断：失焦也播放
        bd.base = g_dark ? rt::Color{0.05f, 0.06f, 0.12f, 1} : rt::Color{0.93f, 0.94f, 0.99f, 1};
        win.Backdrop(bd);
    }
    auto& root = win.EmplaceRoot<Backdrop>();
    auto& col = root.Add<rt::Column>();
    col.Padding(18, 8).Spacing(14);
    auto& caption = col.Add<rt::Row>();
    caption.Spacing(9).AlignCross(rt::CrossAlign::Center).MinSize({0, 40});
    caption.Add<Label>(L"LiquidGlass · 独立底层", rt::TextRole::CaptionStrong, 0.75f).Grow();
    caption.Add<Bead>(Bead::Min);
    caption.Add<Bead>(Bead::Max);
    caption.Add<Bead>(Bead::Close);

    auto& card = col.Add<GlassCard>();
    card.Grow();
    auto& inner = card.Add<rt::Column>();
    inner.Padding(28, 24).Spacing(12);
    inner.Add<Label>(L"Win32 + 合成交换链", rt::TextRole::Title);
    inner.Add<Label>(L"无边框窗口、Per-Monitor v2 DPI、DirectComposition flip 交换链、脏矩形局部呈现、设备丢失重建——"
                     L"全部来自 lg::rt，不再经过旧框架。把鼠标移到按钮和标题栏珠子上看动画。",
                     rt::TextRole::Body, 0.72f);
    auto& status = inner.Add<Label>(L"点击次数：0", rt::TextRole::Caption, 0.6f);
    status.Live();
    auto& row = inner.Add<rt::Row>();
    row.Spacing(12).Margin(0, 8);
    int clicks = 0;
    auto bump = [&] { status.SetText(L"点击次数：" + std::to_wstring(++clicks)); };
    row.Add<GlassButton>(L"打开文档", rt::Color{0.25f, 0.50f, 1.0f, 1}).OnClick([&] {
        Trace("pick begin");
        const auto path = rt::dialogs::PickFile(win, L"PDF 文档|*.pdf|全部|*.*");
        Trace(path ? "pick ok" : "pick none");
        status.SetText(path ? L"已选择：" + *path : L"未选择文件");
    });
    row.Add<GlassButton>(L"批注", rt::Color{0.95f, 0.35f, 0.60f, 1}).OnClick(bump);
    row.Add<GlassButton>(L"导出 PDF", rt::Color{0.20f, 0.75f, 0.60f, 1}).OnClick(bump);
    auto& head = inner.Add<rt::Row>();
    head.Spacing(12);
    head.Add<Label>(L"最近文档", rt::TextRole::CaptionStrong, 0.6f).Grow();
    // 文本编辑 + IME：lg::rt::TextBox（行内组字、候选窗跟随、右键编辑菜单、撤销）
    auto& search = inner.Add<rt::TextBox>();
    search.Placeholder(L"搜索最近文档（支持中文输入法）");
    search.AccessibleName(L"搜索最近文档").AccessibleId(L"search");
    auto& sv = inner.Add<rt::ScrollViewer>();
    sv.Grow();
    auto& list = sv.Add<rt::Column>();
    list.Spacing(2);
    const wchar_t* names[] = {L"年度报告 2026", L"合同扫描件", L"产品手册 v3", L"论文终稿", L"发票合集", L"会议纪要 11 月",
                              L"建筑图纸 A1", L"旅行行程", L"体检报告", L"设计规范", L"用户调研", L"季度财报"};
    for (int i = 0; i < 24; ++i) {
        list.Add<DocRow>(std::wstring(names[i % 12]) + L".pdf", std::to_wstring(2 + (i * 7) % 40) + L" 页 · " + std::to_wstring(1 + i % 28) + L" 天前");
    }
    search.OnTextChanged([&](std::wstring_view q) {
        int shown = 0;
        for (size_t i = 0; i < list.ChildCount(); ++i) {
            auto& row = static_cast<DocRow&>(list.Child(i));
            const bool hit = q.empty() || row.Name().find(q) != std::wstring::npos;
            row.Visible(hit);
            shown += hit ? 1 : 0;
        }
        sv.ScrollToY(0, false);
        status.SetText(q.empty() ? L"点击次数：" + std::to_wstring(clicks) : L"搜索「" + std::wstring(q) + L"」：" + std::to_wstring(shown) + L" 个结果");
    });

    // 标题栏命中：右侧三颗珠子之外的顶部 48 DIP 都是可拖动标题区。
    win.SetCaptionHitTest([&](rt::Point p) {
        if (p.y >= 48) return rt::HitZone::Client;
        auto in = [&](const rt::Control& c) {
            const rt::Rect b = c.AbsoluteBounds();
            return p.x >= b.x && p.x < b.Right() && p.y >= b.y && p.y < b.Bottom();
        };
        for (size_t i = 1; i < caption.ChildCount(); ++i) {
            if (!in(caption.Child(i))) continue;
            return i == 1 ? rt::HitZone::Minimize : (i == 2 ? rt::HitZone::Maximize : rt::HitZone::Close);
        }
        return rt::HitZone::Caption;
    });
    win.Show();
    return rt::App::Run();
}
