// lg/Chart.h —— 液态玻璃图表：面积（Area）/ 柱（Bars）两种。
//   Area   一条平滑曲线（单调三次插值，不会冲出数据范围），下方是从液面往下渐隐的强调色液体，线下一层柔光
//   Bars   每列一根淡凹槽（玻璃管），强调色液体从底升到值，液面圆头、内沿一圈光
//   数据   Values(...) 换数据时液体从左到右一波一波流过去（每点错开 35 ms，ω12 ζ0.70 带一点晃荡）；
//          第一次显示时从底涨上来。静止零开销
//   悬停   最近的点：Area 是一颗实色玻璃珠沿曲线滑过去 + 一条淡竖线，Bars 是那一列亮起、其它列退淡；
//          上方一枚玻璃读数气泡跟着滑（标签 + 值 + 单位），放不下时翻到点下方
//   选择   点击 / Enter 选中（指针离开后气泡停在选中处），← → / Home / End 移动
// 尺寸：宽 = Width(...)，否则可用宽（Bounded），再否则 480；高 = Height(...)（默认 220）。
// Events: OnSelect(index)
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

enum class ChartKind : uint8_t { Area, Bars };

class Chart : public GlassOf<Chart> {
public:
    Chart() = default;
    Chart& Kind(ChartKind kind);
    Chart& Values(std::vector<double> values);           // 带波浪动画
    Chart& Labels(std::vector<std::wstring> labels);     // x 轴标签（与值一一对应；放不下时隔几个画一个）
    Chart& Range(double min, double max);                // max <= min：自动（0 .. 取整后的上限）
    Chart& Unit(std::wstring_view unit);
    Chart& Decimals(int decimals);
    Chart& AccentColor(lg::Color color);
    Chart& Width(float width);                           // 0 = 可用宽（Bounded），否则 480
    Chart& Height(float height);
    Chart& OnSelect(std::function<void(int)> fn) { select_ = std::move(fn); return *this; }
    int Count() const noexcept { return static_cast<int>(points_.size()); }
    int Hot() const noexcept { return hot_; }
    int Selected() const noexcept { return selected_; }
    double ValueAt(int i) const noexcept;
    double AxisMin() const noexcept;
    double AxisMax() const noexcept;

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return Count() > 0; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::List; }
    std::wstring AutomationName() const override;
    int AutomationItemCount() const noexcept override { return Count(); }
    std::wstring AutomationItemName(int i) const override;
    int AutomationSelectedIndex() const noexcept override { return selected_; }
    bool AutomationSelectIndex(int i) override;

private:
    struct Pt {
        double to = 0.0;
        kit::Spring y{};      // 显示值（数据单位）
        TextRun label_run;
    };
    lg::Rect Plot() const noexcept;                 // 绝对坐标
    float XAt(float u) const noexcept;              // 绝对 x；u 为点序号（可带小数）
    float YOf(double v) const noexcept;             // 绝对 y
    float CurveY(float u) const noexcept;           // Area：曲线在 u 处的绝对 y（与绘制同一插值）
    int IndexAt(lg::Point local) const noexcept;
    int Shown() const noexcept { return hot_ >= 0 ? hot_ : selected_; }   // 气泡所在的点
    void Pick(int index, bool notify);
    std::wstring Format(double v, bool unit) const;
    void Slopes() const;                            // 曲线切线（单调三次，按当前显示值）
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    lg::Rect TipRect(float u) const noexcept;       // 读数气泡（绝对坐标）
    float AnchorY(float u) const noexcept;          // 气泡 / 珠子挂靠的绝对 y（Area：曲线；Bars：柱顶插值）
    double TargetMax() const noexcept;              // 坐标轴上限的目标值（自动时按数据取整）
    void LayoutTicks();                             // 刻度文字 + 左侧轴宽（Prepare / Draw 开头各调一次）

    ChartKind kind_ = ChartKind::Area;
    std::vector<Pt> points_;
    std::vector<std::wstring> labels_;
    double min_ = 0.0, max_ = 0.0;                  // max <= min：自动
    std::wstring unit_;
    int decimals_ = 0;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    float width_ = 0.0f, height_ = 220.0f;
    int hot_ = -1, selected_ = -1, down_ = -1;
    bool placed_ = false, by_key_ = false;
    float wave_ = 1e3f;                             // 换数据后的时间（错开起步用）
    kit::Spring hx_{}, ha_{};                       // 气泡 / 珠子位置（点序号）与显隐
    kit::Spring axis_{};                            // 坐标轴上限（换数据时一起流过去，不跳）
    float axis_w_ = 28.0f;
    mutable std::vector<float> slope_;
    std::vector<TextRun> tick_runs_;
    TextRun tip_value_, tip_label_;
    std::function<void(int)> select_;
};

}  // namespace lg
