// lg/DatePicker.h —— 液态玻璃日期选择（网站没有，按 ColorPicker / Calendar 的语言设计）：
//   收着   一颗清透玻璃胶囊（h 40，默认宽 240）：左边日历图标，中间日期（15px medium；没选时淡色占位），
//          右边细 chevron；悬停 1.04、按住 1.08（与 Button 同一组弹簧），打开时 chevron 转过来朝上
//   打开   磨砂面板从胶囊里流出来：远边领先（ω19 ζ0.82，略回弹）、近边跟着（平方缓入），像从触发器里倒出来，
//          离开胶囊时脱开；面板里是 Calendar（Bare，不再叠第二层磨砂），后半程淡入并裁在玻璃里
//   选中   日子上的强调色液珠流过去，约 0.2 s 后面板沿原路流回胶囊；胶囊上的日期换成新值
//   区间   Mode(CalendarMode::Range)：点起点、再点终点，选完才收回；胶囊显示“Dec 3 – Dec 9, 2026”
//   关闭   Esc、点面板外面、再点胶囊；焦点回到胶囊。放不下时面板翻到胶囊上方
// Events: OnChange(DateTime)（单选）、OnRangeChange(DateTime first, DateTime last)
// Keys: 胶囊上 Enter / Space / ↓ 打开；打开后焦点在月历里（← → ↑ ↓ PageUp/PageDown Home/End，Enter 选中），Esc 关
#pragma once
#include "Calendar.h"
#include "Control.h"
#include <functional>
#include <string>

namespace lg {

namespace detail {
class DateField;
class DatePanel;
}  // namespace detail

class DatePicker : public lg::Panel {
public:
    DatePicker();
    ~DatePicker() override;

    DatePicker& Value(DateTime day);                    // 单选；不触发回调
    DatePicker& Range(DateTime first, DateTime last);   // 区间；不触发回调
    DatePicker& Clear();
    DatePicker& Mode(CalendarMode mode);
    DatePicker& Placeholder(std::wstring_view text);    // 默认 “Pick a date” / “选择日期”
    DatePicker& Bounds(DateTime min, DateTime max);
    DatePicker& FirstDayOfWeek(int weekday);
    DatePicker& Chinese(bool on);                       // 胶囊与月历都用中文
    DatePicker& Width(float width);                     // 胶囊宽（默认 240；Bounded 时不超过可用宽）
    DatePicker& AccentColor(lg::Color color);
    DatePicker& OnChange(std::function<void(DateTime)> fn) { change_ = std::move(fn); return *this; }
    DatePicker& OnRangeChange(std::function<void(DateTime, DateTime)> fn) { range_change_ = std::move(fn); return *this; }

    bool HasValue() const noexcept { return has_; }
    DateTime Value() const noexcept { return first_; }
    DateTime RangeFirst() const noexcept { return first_; }
    DateTime RangeLast() const noexcept { return last_; }
    std::wstring Text() const;                          // 胶囊上显示的文字（没选时为空）

    void Open();
    void Close();
    bool IsOpen() const noexcept;

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    bool OnAnimate(float dt) override;

private:
    friend class detail::DateField;
    friend class detail::DatePanel;
    using lg::Panel::Add;
    using lg::Panel::Remove;
    void Picked();                    // 月历选完：更新、回调、稍后收回
    std::wstring Format(const DateTime& d, bool with_year) const;

    detail::DateField& field_;
    detail::DatePanel& panel_;
    Calendar& calendar_;
    CalendarMode mode_ = CalendarMode::Single;
    DateTime first_{}, last_{};
    bool has_ = false, chinese_ = false;
    std::wstring placeholder_;
    float close_in_ = 0.0f;           // 选中后多久收回（让液珠先流到位）
    std::function<void(DateTime)> change_;
    std::function<void(DateTime, DateTime)> range_change_;
};

}  // namespace lg
