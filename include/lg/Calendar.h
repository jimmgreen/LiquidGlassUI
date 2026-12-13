// lg/Calendar.h —— 液态玻璃月历（网站没有，按 Pagination 的强调色液珠语法设计）：
//   ┌ December 2026            ‹  › ┐   标题 16px semibold；‹ › 是细箭头，悬停淡底圆
//   │ Mo Tu We Th Fr Sa Su            │   星期 12px medium，neutral-500
//   │  30  1  2  3  4  5  6           │   6 × 7 格，每格 36（Small 32 / Large 40），数字 14px
//   └ …                               ┘   上 / 下月的日子变淡，点它翻过去
//   选中的日子是一颗强调色实色玻璃珠（中部颜色、边缘变薄透光、有边光），白字。
//   换日子时它是液体：前头（ω19 ζ0.62）先走，尾巴（ω8.5 ζ0.92）留在原格，两滴按 smooth-min 融合——
//   相邻的日子被拉成一条液柱，远处的颈部拉断、尾巴缩成小水珠追过去再融回；字随覆盖程度变白。
//   区间模式：起止两颗珠，中间每行一条淡强调色带；两端相邻时两颗珠融成一颗胶囊；选终点时带子跟着指针走。
//   今天：强调色数字 + 下方一个小点。翻月：新的一页从翻动方向滑入 18 DIP 并淡入（ω16 ζ0.9），零成本静止。
//   Bounds(min, max) 之外的日子变淡、不可选。
// Events: OnChange(DateTime)（单选）、OnRangeChange(DateTime first, DateTime last)（区间选完）
// Keys: ← → 一天、↑ ↓ 一周、PageUp/PageDown 一月、Home/End 月初 / 月末、Enter/Space 选中光标所在日
#pragma once
#include "DateReel.h"
#include "Draw.h"
#include "Glass.h"
#include <array>
#include <functional>
#include <string>

namespace lg {

enum class CalendarMode : uint8_t { Single, Range };

class Calendar : public GlassOf<Calendar> {
public:
    Calendar();
    Calendar& Mode(CalendarMode mode);
    Calendar& Select(DateTime day);                  // 单选；同时翻到那个月
    Calendar& SelectRange(DateTime first, DateTime last);
    Calendar& ClearSelection();
    Calendar& Month(int year, int month);            // 显示哪个月（month 1..12）
    Calendar& Today(DateTime day);                   // 默认 DateTime::Now()
    Calendar& Bounds(DateTime min, DateTime max);    // 可选范围（含两端）
    Calendar& FirstDayOfWeek(int weekday);           // 0 = 周日 … 6 = 周六（默认 1 = 周一）
    Calendar& Chinese(bool on);                      // “2026年12月”与“一 二 … 日”
    Calendar& SizeClass(GlassSize size);             // Small 32 / Medium 36 / Large 40
    Calendar& AccentColor(lg::Color color);
    Calendar& Bare(bool on);                         // 不画自己的磨砂面板（嵌进弹出面 / 卡片时用）
    Calendar& OnChange(std::function<void(DateTime)> fn) {
        change_ = std::move(fn);
        return *this;
    }
    Calendar& OnRangeChange(std::function<void(DateTime, DateTime)> fn) {
        range_change_ = std::move(fn);
        return *this;
    }
    bool HasSelection() const noexcept { return has_a_; }
    DateTime Selected() const noexcept { return a_; }
    DateTime RangeFirst() const noexcept { return a_; }
    DateTime RangeLast() const noexcept { return has_b_ ? b_ : a_; }
    int ShownYear() const noexcept { return year_; }
    int ShownMonth() const noexcept { return month_; }

    // 日期工具（公历）。
    static int DaysInMonth(int year, int month) noexcept;
    static int Weekday(int year, int month, int day) noexcept;   // 0 = 周日
    static long DayNumber(const DateTime& d) noexcept;           // 连续日序号（比较 / 加减用）
    static DateTime FromDayNumber(long n) noexcept;

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool OnWheel(float delta) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::DataGrid;
    }
    std::wstring AutomationName() const override;
    std::wstring AutomationValue() const override;

private:
    struct Drop {              // 一颗液珠：前头 + 尾巴（相对网格左上角，DIP）
        kit::Spring hx{}, hy{}, tx{}, ty{};
        bool placed = false;
    };
    float Cell() const noexcept;
    float Gap() const noexcept { return 2.0f; }
    float Pad() const noexcept { return 12.0f; }
    float HeaderH() const noexcept { return Cell() + 4.0f; }
    float WeekH() const noexcept { return 26.0f; }
    lg::Rect GridRect() const;                    // 网格（绝对）
    long FirstShown() const noexcept;             // 网格第一格的日序号
    int IndexOf(long day) const noexcept;         // 日序号 → 格（-1 = 不在网格里）
    lg::Point CellCenter(int index) const noexcept;   // 相对网格
    int CellAt(lg::Point local) const;            // -1 = 不在格子上
    int ArrowAt(lg::Point local) const;           // -1 上月，+1 下月，0 无
    lg::Rect ArrowRect(int dir) const;            // 绝对
    bool Allowed(long day) const noexcept;
    void ShowMonth(int year, int month, int dir);
    void Pick(long day, bool notify);
    void MoveCursor(long day);
    void PlaceDrop(Drop& d, long day, bool snap);
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    float Cover(lg::Point center_in_grid) const noexcept;   // 被液珠覆盖的程度（字变白）
    void DrawDrop(lg::Painter& painter, const lg::Theme& theme, const Drop& d, const Drop* other, float alpha);

    int year_ = 2026, month_ = 1, first_weekday_ = 1;
    bool chinese_ = false;
    bool bare_ = false;
    CalendarMode mode_ = CalendarMode::Single;
    GlassSize size_ = GlassSize::Medium;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    DateTime today_{}, a_{}, b_{}, min_{1, 1, 1}, max_{9999, 12, 31};
    bool has_a_ = false, has_b_ = false, has_min_ = false, has_max_ = false;
    long cursor_ = 0;              // 键盘光标（日序号）
    int hot_ = -1, down_ = -1, hot_arrow_ = 0, down_arrow_ = 0;
    Drop drop_a_, drop_b_;
    kit::Spring slide_{};          // 翻月：±1 → 0
    TextRun title_run_;
    std::array<TextRun, 7> week_runs_;
    std::array<TextRun, 42> day_runs_;
    std::wstring title_;
    std::function<void(DateTime)> change_;
    std::function<void(DateTime, DateTime)> range_change_;
};

}  // namespace lg
