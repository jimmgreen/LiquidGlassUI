// lg/WindowFrame.h —— 玻璃窗口框：代替系统 / LUMEN 的标题栏（高 40，与原标题栏同高）。
//   底       透明：GlassHost 的背景一直铺到窗口顶，没有黑色标题条
//   标题     左侧可选图标（线条 Icon 或彩色 IconImage）+ 标题（13/600）；窗口失去焦点时淡到 50%
//   中间     Content() 一行放应用自己的东西（文档标签、搜索……）；空白处就是拖动区
//   按钮     最小化 / 最大化（还原）/ 关闭是三颗清透玻璃珠：悬停的那颗鼓起，邻居与它 smooth-min
//            融出一道液颈（液态 + 玻璃）；关闭珠悬停时红色从中心晕开、× 变白；按下进光（GLOW）
// 拖动空白处移动窗口（含贴边分屏），双击最大化 / 还原；边缘缩放仍由窗口负责。
// 构造时收起窗口自带的标题栏（CaptionVisible(false)），并接管窗口的 WM_NCHITTEST：
// 命中树落在框自身、Content() 的空白或 CaptionDragSource 报告的空白处时返回 HTCAPTION，
// 拖动交给系统（与原生标题栏同一条路：贴边分屏、拖离最大化、右键系统菜单都在）。
// Events: OnClose（返回 false 取消关闭）
// Keys: 无（按钮在 UIA 里是三个 Button）
#pragma once
#include "Control.h"
#include "Draw.h"
#include "Icons.h"
#include "IconImage.h"
#include "Window.h"
#include <functional>
#include <string>
#include <string_view>

namespace lg {

namespace detail {
class CaptionButtons;
}

class WindowFrame : public lg::PanelOf<WindowFrame> {
public:
    explicit WindowFrame(lg::Window& window);
    ~WindowFrame() override;

    static constexpr float kHeight = 40.0f;

    WindowFrame& Title(std::wstring_view text);
    WindowFrame& Icon(lg::Icon icon);
    // 彩色应用图标（优先于线条 Icon）：18 DIP，不随失焦变淡。
    WindowFrame& Icon(lg::IconImage image);
    // 中间的应用区（横向，空白处可拖动窗口）。
    lg::Row& Content() { return *content_; }
    WindowFrame& ShowMinimize(bool on);
    WindowFrame& ShowMaximize(bool on);
    // 点关闭时先问：返回 false 不关。
    WindowFrame& OnClose(std::function<bool()> fn);

    bool Active() const noexcept { return active_; }
    bool Maximized() const noexcept { return maximized_; }
    void Minimize();
    void ToggleMaximize();
    void Close();

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseDoubleClick(lg::Point local) override;
    // 窗口 DIP 点是否是拖动区（命中树的最上层是框自身 / 穿透的 Content / 报告空白的控件）。
    bool DragAt(lg::Point window_dip) const;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Header; }
    std::wstring AutomationName() const override { return title_; }

private:
    friend class detail::CaptionButtons;
    float TitleRight() const noexcept;

    lg::Window& win_;
    lg::Row* content_ = nullptr;
    detail::CaptionButtons* buttons_ = nullptr;
    std::wstring title_;
    lg::Icon icon_ = lg::Icon::None;
    lg::IconImage image_;
    bool HasIcon() const noexcept { return icon_ != lg::Icon::None || !image_.Empty(); }
    float IconW() const noexcept { return image_.Empty() ? 16.0f : 18.0f; }
    TextRun title_run_;
    bool active_ = true;
    bool maximized_ = false;
    std::function<bool()> on_close_;
    lg::Connection activated_, native_;
    void* hook_ = nullptr;   // 窗口过程钩子（WM_NCHITTEST）；窗口先销毁时由钩子清空
    friend struct FrameHookAccess;
};

}  // namespace lg
