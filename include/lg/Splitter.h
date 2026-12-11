// lg/Splitter.h —— 玻璃分隔：两个窗格之间刻进玻璃的一道接缝，中间一颗 Slider 式玻璃握柄。
//   接缝     Divider 的暗线 + 高光线（两端各 20% 渐隐），贯穿整个高度 / 宽度
//   握柄     白色磨砂玻璃药丸（Slider 静止滑块，6 × 40 DIP）立在接缝正中；指针靠近接缝时欠阻尼鼓起
//   拖动     药丸变成清透透镜（Slider 按住同一组光学），弯折下面的接缝；快拖沿拖动方向变粗、长度变短
//   吸附     Collapsible 时拖过最小尺寸的一半，窗格收起，接缝像水滴一样弹到边上（欠阻尼）；双击接缝复位
// 子控件：先 Add 的是第一个窗格（左 / 上），后 Add 的是第二个（右 / 下）。
// 静止零开销：只在悬停、拖动、吸附时请求动画时钟。
// Events: OnMoved(第一个窗格的尺寸 DIP)
// Keys: 焦点在接缝上时 ← → / ↑ ↓ 移动 16 DIP，Home / End 收起（Collapsible），Enter 复位
#pragma once
#include "Control.h"
#include "Kit.h"
#include <functional>

namespace lg {

class Splitter : public lg::PanelOf<Splitter> {
public:
    Splitter() = default;

    // true = 上下堆叠（横接缝）；默认 false = 左右并排（竖接缝）。
    Splitter& Vertical(bool stacked);
    // 第一个窗格的尺寸（DIP）；有窗口时弹簧过去。
    Splitter& Position(float dip, bool animate = true);
    float Position() const noexcept;
    // 未设 Position 时按比例（默认 0.5）；双击 / Enter 复位到这里。
    Splitter& Ratio(float ratio);
    Splitter& MinSizes(float first, float second);
    // 拖过最小尺寸一半时收起该窗格。
    Splitter& Collapsible(bool first, bool second);
    Splitter& OnMoved(std::function<void(float)> fn);

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void DrawOverlay(lg::Painter& painter, const lg::Theme& theme) override;
    bool CapturesOverlay(lg::Point p) const override;
    lg::CursorShape CursorAt(lg::Point local) const override;
    void OnMouseLeave() override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseDoubleClick(lg::Point local) override;
    bool OnAnimate(float dt_seconds) override;
    bool Focusable() const noexcept override { return true; }
    bool OnKey(uint32_t vk) override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Separator; }

private:
    float Length() const noexcept;          // 主轴总长
    float Clamp(float raw) const noexcept;  // 最小尺寸 + 吸附
    float SeamAt() const noexcept;          // 接缝中线（主轴，相对起点）
    bool NearSeam(lg::Point abs) const noexcept;
    void MoveTo(float target, bool animate);
    void PlaceChildren();

    bool stacked_ = false;
    float ratio_ = 0.5f;
    float min_first_ = 80.0f, min_second_ = 80.0f;
    bool collapse_first_ = false, collapse_second_ = false;
    bool placed_ = false;          // 已按比例初始化
    float target_ = 0.0f;          // 第一个窗格目标尺寸
    kit::Spring pos_{};            // 显示位置（弹簧）
    kit::Spring swell_{}, press_{};
    float stretch_ = 0.0f;
    bool hover_ = false, dragging_ = false;
    float grab_ = 0.0f;            // 按下点相对接缝的偏移
    bool moving_ = false;
    std::function<void(float)> moved_;
};

}  // namespace lg
