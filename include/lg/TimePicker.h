// lg/TimePicker.h —— 液态玻璃表盘时间选择器：一块磨砂面板，上面是数字读数，下面是一只表盘。
//   读数     “08 : 55”两组大数字；正在编辑的一组底下是一颗清透玻璃珠，切换时滑过去（欠阻尼）
//   上下午   右侧两枚小胶囊，选中的是一颗强调色实色玻璃珠，上下滑动（12 小时制才有）
//   表盘     微凹的圆盘（DrawInnerLight 给出深度），数字绕一圈；选中的数字是一颗强调色液珠：
//            前头（ω19 ζ0.62）沿圆周先走，尾巴（ω8.5 ζ0.92）落在后面，两滴按 smooth-min 融合——
//            转得快时拉成一段沿圆周的液柱，停下融回一颗（与 Calendar / Toolbar 同一套液体语言）
//   换盘     选完小时自动换到分钟：小时数字向外散开淡出，分钟数字从内收拢淡入，液珠顺着圆周流到分钟
//   24 小时  外圈 0–11，内圈 12–23；液珠在两圈之间换半径（同一根弹簧）
//   不在 5 的倍数上的分钟：液珠里直接写出这一分钟
// 尺寸 296 × 356。静止零开销。
// Events: OnChange(hour 0–23, minute)
// Keys: ↑ ↓ 调当前一组（分钟按步长），← → 在时 / 分之间切换，Enter 时→分，A / P 上下午
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <array>
#include <functional>
#include <string>

namespace lg {

class TimePicker : public GlassOf<TimePicker> {
public:
    explicit TimePicker(int hour = 9, int minute = 0);
    TimePicker& Time(int hour, int minute);          // 不触发回调
    TimePicker& HourCycle(int cycle);                // 12（默认）/ 24
    TimePicker& MinuteStep(int step);                // 1（默认）/ 5 / 10 / 15 / 30
    TimePicker& AutoAdvance(bool on) { auto_advance_ = on; return *this; }   // 选完小时自动换分钟（默认开）
    TimePicker& AccentColor(lg::Color color);
    TimePicker& OnChange(std::function<void(int, int)> fn) { change_ = std::move(fn); return *this; }
    int Hour() const noexcept { return hour_; }
    int Minute() const noexcept { return minute_; }
    bool EditingMinutes() const noexcept { return field_ == 1; }
    TimePicker& EditMinutes(bool minutes);

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return Enabled(); }
    bool PrefersDragOverPan() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Group; }
    std::wstring AutomationName() const override;
    std::wstring AutomationValue() const override;

private:
    enum class Zone : uint8_t { None, Hour, Minute, Am, Pm, Dial };
    Zone ZoneAt(lg::Point local) const;
    lg::Rect HourBox() const;
    lg::Rect MinuteBox() const;
    lg::Rect PeriodBox(bool pm) const;
    lg::Point DialCenter() const;       // 相对控件
    float OuterR() const noexcept { return 96.0f; }
    float InnerR() const noexcept { return 60.0f; }
    float TargetAngle() const;          // 当前一组的值对应的角度（度，0 = 12 点，顺时针）
    float TargetRadius() const;
    void Commit(int hour, int minute, bool notify);
    void PickAt(lg::Point local, bool final_pick);
    void AimHead(bool snap);
    void Label(int face, int i, std::wstring& out, float& radius) const;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    int hour_ = 9, minute_ = 0;
    int cycle_ = 12, step_ = 1;
    int field_ = 0;                     // 0 时、1 分
    bool auto_advance_ = true;
    bool dragging_ = false;
    float drag_angle_ = 0.0f;           // 拖动中指针的连续角度
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    Zone hot_ = Zone::None, down_ = Zone::None;
    std::function<void(int, int)> change_;

    kit::Spring head_{}, tail_{}, radius_{}, face_{}, box_x_{}, period_{};
    bool placed_ = false;
    std::array<TextRun, 24> hour_runs_{};
    std::array<TextRun, 12> minute_runs_{};
    TextRun hh_run_, mm_run_, colon_run_, am_run_, pm_run_, bead_run_;
};

}  // namespace lg
