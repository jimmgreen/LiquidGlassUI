// lg/Scroll.h —— 玻璃滚动区：裁切视口 + 与 Slider 同一套滑块的滚动条。内容通常是一个 Column。
//   轨道     Slider 的灰轨道（浅 #c6c5c9 / 深 #34353b）变细贴在边上，滚动或靠近时浮现
//   滑块     Slider 的白色磨砂玻璃药丸（PressedLens，frost 1）；长度 = 可见比例
//   靠近     指针移到滚动条上：药丸像按钮悬停一样鼓起一圈（欠阻尼弹簧，带一点晃）
//   拖动     药丸变成清透透镜（与 Slider 按住同一组光学），弯折下面的轨道与进度填充
//   快滚     沿滚动方向拉长、横向变细（面积近似守恒），停下时弹回
//   到头     越过两端时被压扁（按超出量缩短，最多 40%），贴住撞到的那一端
//   进度     Progress(色) 时轨道上已滚过的部分用该色填充（Slider 的填充），适合阅读器
// 滚动、滚轮、触摸甩动、焦点滚入视野、锚点保持全部沿用 lg::ScrollViewer。
// 静止零开销：滚动条淡出后不画；只在滚动、悬停、拖动时请求动画时钟。
// Events: 无（读 OffsetY / ContentHeight）
// Keys: 无独立快捷键（焦点控件滚入视野）
#pragma once
#include "Control.h"
#include "Kit.h"

namespace lg {

class Scroll : public lg::ScrollViewer {
public:
    Scroll() = default;

    // 已滚过部分的填充色（Slider 的强调填充）；a = 0 关闭（默认）。
    Scroll& Progress(lg::Color accent);
    // 滚动条离视口边缘的距离（DIP，默认 2）。
    Scroll& ThumbInset(float inset);

protected:
    rt::ScrollThumb BarThumb(bool vertical, float expand) const noexcept override;
    void DrawOverlay(lg::Painter& painter, const lg::Theme& theme) override;
    bool CapturesOverlay(lg::Point p) const override;
    void OnMouseEnter() override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    bool OnAnimate(float dt_seconds) override;

private:
    // 一根轴上滑块的弹簧状态。
    struct Knob {
        kit::Spring swell{};       // 0 静止 → 1 指针靠近（鼓起）
        kit::Spring press{};       // 0 磨砂药丸 → 1 清透透镜（拖动）
        float stretch = 0.0f;      // 快滚拉长量（0..0.2）
        float last_offset = 0.0f;  // 上一拍的滚动量（求速度）
        float velocity = 0.0f;     // 滑块速度（DIP/s，平滑后）
    };
    bool StepKnob(Knob& k, bool vertical, float dt);
    // 指针所在的扩展命中带：0 无，1 纵向，2 横向（绝对坐标）。
    int BandAt(lg::Point p) const;
    void PaintAxis(lg::Painter& painter, const lg::Theme& theme, const Knob& k, bool vertical);

    Knob kv_{}, kh_{};
    lg::Color fill_{0.0f, 0.0f, 0.0f, 0.0f};
    float inset_ = 2.0f;
};

}  // namespace lg
