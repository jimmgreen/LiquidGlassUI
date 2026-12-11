// lg/DateReel.h —— 日期时间滚轮（网站 GlassDateReel）：几个滚筒穿过同一条横带转动。
//        Sep   24   2026    8   55   AM
//      ( Oct   25   2027    9   00   PM )      ← 横带：所有滚筒共用的一条安静的底色（不是玻璃）
//        Nov   26   2028   10   05
// 滚筒的几何与运动照抄网站 DATE_REEL（它量自 Arc UI 的 Date reel）：一行转 20°，半径 3.36 行，视点在 4 个半径外
// （行转开时按透视变窄），透明度 cos^1.5；手指每移 42 px 转一行；甩动按 e^-3t 滑行并恰好落在一项上；
// 松手 / 按键落位弹簧 ω17.5 ζ1.04，外部设值（Value）用更软的 ω12.75 ζ1.04，一个接一个（相隔 70 ms）；
// 越过年份两端时 rubberBand(3 行, 0.5) 拉长再弹回；点横带上下的一行把它转进来；滚轮每 60 px 一行（ω52.5 ζ1.18）。
// 月、日、时、分循环；年和 AM/PM 有两端。第一次出现时每个滚筒从 6 行之前转进来并淡入（每个晚 70 ms）。
// 键盘：← → 换滚筒，↑ ↓ 转一项，PageUp/PageDown（年 5 项，分钟有步长时 3 项），Home/End（年的两端）。
// 默认 en-US：月 日 年 时 分 AM/PM（12 小时制）。
// Events: OnValueChange(DateTime)（滚筒停在新的一项上、按键、Value 设值时）
#pragma once
#include "Draw.h"
#include "Kit.h"
#include "Control.h"
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace lg {

struct DateTime {
    int year = 2026, month = 1, day = 1;   // month 1..12
    int hour = 0, minute = 0;              // 24 小时制
    bool operator==(const DateTime& o) const noexcept {
        return year == o.year && month == o.month && day == o.day && hour == o.hour && minute == o.minute;
    }
    static DateTime Now() noexcept;
};

enum class DateReelMode : uint8_t { DateTime, Date, Time };

class DateReel : public lg::ControlOf<DateReel> {
public:
    DateReel();

    DateReel& Mode(DateReelMode mode);
    // 设值：滚筒转到它（外部设值的软弹簧，一个接一个）。
    DateReel& Value(const DateTime& value);
    const DateTime& Value() const noexcept { return value_; }
    // 初始值（不动画，不触发事件）。不设则取现在（按分钟步长取整）。
    DateReel& DefaultValue(const DateTime& value);
    DateReel& MinuteStep(int step);       // 1 / 5 / 10 / 15 / 30
    DateReel& HourCycle(int cycle);       // 12（默认）/ 24
    DateReel& Years(int first, int last); // 年份滚筒的两端（默认今年 −100 … +20）
    DateReel& Intro(bool on) {
        intro_ = on;
        return *this;
    }
    DateReel& OnValueChange(std::function<void(const DateTime&)> fn) {
        change_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool OnAnimate(float dt) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnWheel(float delta) override;
    bool OnKey(uint32_t vk) override;
    bool Focusable() const noexcept override { return Enabled(); }
    bool PrefersDragOverPan() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }

private:
    enum class Type : uint8_t { Month, Day, Year, Hour, Minute, DayPeriod };
    enum class Motion : uint8_t { Rest, Drag, Glide, Spring, Wheel };
    static constexpr int kSide = 5;
    static constexpr int kNodes = kSide * 2 + 1;
    struct Spec {
        Type type;
        int min = 0, count = 1, step = 1;
        bool cyclic = true;
    };
    struct Sample {
        double t;
        float y;
    };
    struct Reel {
        Spec spec;
        float pos = 0.0f;
        int target = 0;
        int value = 0;
        Motion motion = Motion::Rest;
        float sx = 0.0f, sv = 0.0f;   // 弹簧
        float omega = 17.5f, zeta = 1.04f;
        float rate = 3.0f, wait = 0.0f;
        bool commit = false;
        float wheel_target = 0.0f, wheel_idle = 0.0f;
        // 拖动
        float y0 = 0.0f, pos0 = 0.0f, moved = 0.0f;
        std::vector<Sample> samples;
        float x = 0.0f, w = 0.0f;     // 列（局部 x，含 px-2）
        std::array<TextRun, kNodes> drum, lens;
    };

    void Build();                       // 按模式建滚筒
    Spec SpecOf(Type type) const;
    std::wstring LabelOf(const Spec& spec, int value) const;
    static int Index(const Spec& s, int value) { return static_cast<int>(std::lround(static_cast<float>(value - s.min) / s.step)); }
    static int ValueAt(const Spec& s, int i);
    int FieldOf(Type type) const;       // value_ 中这个滚筒的值
    DateTime Compose(Type type, int v) const;
    void Apply(const DateTime& next, bool fast, bool notify);   // 设值并把其余滚筒转过去
    void Settle(Reel& r, int target, bool commit, float wait, bool fast);
    int Land(const Reel& r, float at) const;
    bool Step(Reel& r, float dt);
    bool Rest(Reel& r);
    int ReelAt(float x) const;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    static double Now();

    DateReelMode mode_ = DateReelMode::DateTime;
    DateTime value_;
    int minute_step_ = 1, hour_cycle_ = 12;
    int year_first_ = 0, year_last_ = 0;
    bool intro_ = true;
    int intro_state_ = 0;               // 0 等待、1 播放、2 完成
    float intro_t_ = 0.0f;
    std::vector<Reel> reels_;
    int drag_ = -1, hover_ = -1, focus_reel_ = 0;
    double key_at_ = -1.0e9;
    std::function<void(const DateTime&)> change_;
    float width_ = 0.0f;
    TextRun probe_;
};

}  // namespace lg
