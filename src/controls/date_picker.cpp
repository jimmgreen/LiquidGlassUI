// date_picker.cpp —— 日期选择：清透玻璃胶囊 + 从胶囊里流出来的磨砂面板（ModalSurface 的 morph），面板里是 Bare 的 Calendar。
#include "lg/DatePicker.h"
#include "lg/ContentDialog.h"
#include "lg/Glass.h"
#include "lg/Material.h"
#include "lg/Type.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr float kFieldH = 40.0f, kFieldW = 240.0f, kPadL = 14.0f, kPadR = 14.0f, kIcon = 18.0f, kGap = 10.0f;
constexpr float kPanePad = 4.0f;
constexpr float kCloseDelay = 0.2f;
constexpr kit::SpringParam kFlip{16.0f, 0.7f};
constexpr uint32_t kVkReturn = 0x0d, kVkSpace = 0x20, kVkDown = 0x28;
constexpr const wchar_t* kMonthShort[12] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun",
                                            L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

namespace detail {

// ---- 胶囊 ----
class DateField final : public GlassOf<DateField> {
public:
    explicit DateField(DatePicker& owner) : owner_(owner) {}
    void Refresh() {
        Invalidate();
        RelayoutParent();
    }
    void Flip() { Animate(); }
    float width_ = kFieldW;

protected:
    lg::Size Measure(lg::Size available, const lg::Theme&) override {
        float w = width_;
        if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, available.w);
        return {w, kFieldH};
    }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { PaintContent(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        const bool dark = IsDarkTheme(theme);
        const lg::Rect r = GlassRect();
        GlassPaint g;
        g.shape = {r, r.h * 0.5f};
        g.material = ResolveMaterial();
        g.rest_height = absolute_.h;
        g.press = press_.x;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = CanInteract() ? 1.0f : 0.4f;
        g.smooth_k = kit::CohesionSoftness(absolute_.h);
        FillLight(g, r, dark);
        PaintGlass(painter, *this, g);
        PaintContent(painter, theme, false);
        if (FocusVisible()) DrawFocusRing(painter, r, r.h * 0.5f, 2.0f, true);
    }
    void OnMouseDown(lg::Point local, uint32_t buttons) override {
        if (!(buttons & rt::kMouseLeft) || !CanInteract()) return;
        BeginPress(local, GlassRect(), true);
    }
    void OnMouseUp(lg::Point local, uint32_t) override {
        const bool was = pressed_;
        if (pressed_) EndPress();
        if (was && LocalInside(absolute_, local)) {
            if (owner_.IsOpen()) owner_.Close();
            else owner_.Open();
        }
    }
    bool OnKey(uint32_t vk) override {
        if (!CanInteract()) return false;
        if (vk == kVkReturn || vk == kVkSpace || vk == kVkDown) {
            owner_.Open();
            return true;
        }
        return false;
    }
    bool TickMotion(float dt) override {
        bool moving = GlassOf::TickMotion(dt);
        const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(absolute_.w, 1.0f);
        const float target = pressed_ ? std::min(kit::kPressScale, max_scale)
                                      : (hovered_ && CanInteract() ? std::min(kit::kHoverScale, max_scale) : 1.0f);
        const float open = owner_.IsOpen() ? 1.0f : 0.0f;
        if (MotionScale() <= 0.0f) {
            scale_.Snap(target);
            flip_.Snap(open);
            return moving;
        }
        moving = scale_.Step(target, kit::kPress, dt) || moving;
        moving = flip_.Step(open, kFlip, dt) || moving;
        return moving;
    }
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Button; }
    uint32_t AutomationPatterns() const noexcept override { return lg::rt::kPatternExpand; }
    int AutomationExpandState() const noexcept override { return owner_.IsOpen() ? 1 : 0; }
    bool AutomationExpand() override {
        owner_.Open();
        return owner_.IsOpen();
    }
    bool AutomationCollapse() override {
        owner_.Close();
        return !owner_.IsOpen();
    }
    std::wstring AutomationName() const override {
        const std::wstring t = owner_.Text();
        return t.empty() ? owner_.placeholder_ : t;
    }

private:
    lg::Rect GlassRect() const {
        const float w = absolute_.w, h = absolute_.h;
        const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(w, 1.0f);
        const float p = std::clamp(press_.x, -0.12f, 1.15f);
        const float k = kit::Lerp(1.0f, std::min(kit::kPressScale, max_scale), p);
        const float grow = h * kit::kHoverGrow;
        return CenterRect(absolute_.x + w * 0.5f, absolute_.y + h * 0.5f, w * 0.5f * k + grow * hover_x_.x,
                          h * 0.5f * k + grow * hover_y_.x);
    }
    // 内容随胶囊一起缩放（Prepare 与 Draw 压同样的变换）。
    void PaintContent(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const bool dark = IsDarkTheme(theme);
        const float alpha = CanInteract() ? 1.0f : 0.5f;
        const lg::Color ink = GlassInk(theme);
        const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.5f} : neutral::k500;
        const lg::Color back = Surface(theme);
        const lg::Point c{absolute_.x + absolute_.w * 0.5f, absolute_.y + absolute_.h * 0.5f};
        painter.PushScale(c, scale_.x, scale_.x);
        const std::wstring text = owner_.Text();
        const bool empty = text.empty();
        run_.Set(empty ? owner_.placeholder_ : text, 15.0f, type::kMedium);
        const float cy = absolute_.y + absolute_.h * 0.5f;
        const lg::Rect icon{absolute_.x + kPadL, cy - kIcon * 0.5f, kIcon, kIcon};
        const float tx = icon.Right() + kGap;
        const float room = absolute_.Right() - kPadR - kIcon - kGap - tx;
        const lg::Point at{tx, cy - run_.Size().h * 0.5f};
        const lg::Color tc = Fade(empty ? muted : ink, alpha);
        painter.PushClip({tx, absolute_.y, std::max(0.0f, room), absolute_.h});
        if (prepare) run_.Prepare(painter, at, tc, back);
        else run_.Draw(painter, at, tc, back);
        painter.PopClip();
        if (!prepare) {
            DrawIcon(painter, lg::Icon::Calendar03, icon, Fade(empty ? muted : ink, alpha));
            // chevron 打开时转过来朝上（带一点回弹）
            const float deg = 180.0f * flip_.x;
            painter.DrawChevron({absolute_.Right() - kPadR - kIcon * 0.5f, cy}, 16.0f, deg, Fade(ink, 0.6f * alpha), 1.6f);
        }
        painter.PopTransform();
    }

    DatePicker& owner_;
    kit::Spring scale_{1.0f}, flip_{};
    TextRun run_;
};

// ---- 弹出面：从胶囊长出来的磨砂玻璃，里面一张不带面板的月历 ----
class DatePanel final : public ModalSurface {
public:
    explicit DatePanel(DatePicker& owner) : ModalSurface(296.0f), owner_(owner), calendar_(stack_.Add<Calendar>()) {
        stack_.Padding(kPanePad, 0.0f).Spacing(0.0f);
        morph_ = true;
        dim_ = 0.0f;
        dismiss_outside_ = true;
        calendar_.Bare(true);
        initial_ = &calendar_;
    }
    bool Show(lg::Control& anchor) {
        anchor_ = &anchor;
        return Present();
    }
    void Hide() { Dismiss(); }
    Calendar& calendar_;

private:
    void Cancel() override { owner_.Close(); }
    DatePicker& owner_;
};

}  // namespace detail

// ---- DatePicker ----
DatePicker::DatePicker()
    : field_(Add<detail::DateField>(*this)),
      panel_(Add<detail::DatePanel>(*this)),
      calendar_(panel_.calendar_) {
    placeholder_ = L"Pick a date";
    calendar_.OnChange([this](DateTime) {
        if (mode_ == CalendarMode::Single) Picked();
    });
    calendar_.OnRangeChange([this](DateTime, DateTime) {
        if (mode_ == CalendarMode::Range) Picked();
    });
}

DatePicker::~DatePicker() = default;

void DatePicker::Picked() {
    if (mode_ == CalendarMode::Single) {
        first_ = last_ = calendar_.Selected();
    } else {
        first_ = calendar_.RangeFirst();
        last_ = calendar_.RangeLast();
    }
    has_ = true;
    field_.Refresh();
    NotifyAutomation(rt::AutomationChange::Value);
    if (mode_ == CalendarMode::Single && change_) change_(first_);
    if (mode_ == CalendarMode::Range && range_change_) range_change_(first_, last_);
    // 让液珠先流到位，再把面板收回胶囊。
    if (MotionScale() <= 0.0f) {
        Close();
    } else {
        close_in_ = kCloseDelay;
        Animate();
    }
}

bool DatePicker::OnAnimate(float dt) {
    const bool base = lg::Panel::OnAnimate(dt);
    if (close_in_ <= 0.0f) return base;
    close_in_ -= std::min(dt, 0.05f);
    if (close_in_ > 0.0f) return true;
    close_in_ = 0.0f;
    Close();
    return base;
}

DatePicker& DatePicker::Value(DateTime day) {
    first_ = last_ = day;
    has_ = true;
    if (mode_ == CalendarMode::Single) calendar_.Select(day);
    else calendar_.SelectRange(day, day);
    field_.Refresh();
    return *this;
}

DatePicker& DatePicker::Range(DateTime first, DateTime last) {
    if (Calendar::DayNumber(last) < Calendar::DayNumber(first)) std::swap(first, last);
    Mode(CalendarMode::Range);
    first_ = first;
    last_ = last;
    has_ = true;
    calendar_.SelectRange(first, last);
    field_.Refresh();
    return *this;
}

DatePicker& DatePicker::Clear() {
    has_ = false;
    calendar_.ClearSelection();
    field_.Refresh();
    return *this;
}

DatePicker& DatePicker::Mode(CalendarMode mode) {
    if (mode_ == mode) return *this;
    mode_ = mode;
    calendar_.Mode(mode);
    return *this;
}

DatePicker& DatePicker::Placeholder(std::wstring_view text) {
    placeholder_ = std::wstring(text);
    field_.Refresh();
    return *this;
}

DatePicker& DatePicker::Bounds(DateTime min, DateTime max) {
    calendar_.Bounds(min, max);
    return *this;
}

DatePicker& DatePicker::FirstDayOfWeek(int weekday) {
    calendar_.FirstDayOfWeek(weekday);
    return *this;
}

DatePicker& DatePicker::Chinese(bool on) {
    if (on && placeholder_ == L"Pick a date") placeholder_ = L"选择日期";
    if (!on && placeholder_ == L"选择日期") placeholder_ = L"Pick a date";
    chinese_ = on;
    calendar_.Chinese(on);
    field_.Refresh();
    return *this;
}

DatePicker& DatePicker::Width(float width) {
    field_.width_ = std::max(120.0f, width);
    field_.Refresh();
    return *this;
}

DatePicker& DatePicker::AccentColor(lg::Color color) {
    calendar_.AccentColor(color);
    return *this;
}

std::wstring DatePicker::Format(const DateTime& d, bool with_year) const {
    if (chinese_) {
        std::wstring s = with_year ? std::to_wstring(d.year) + L"年" : std::wstring();
        return s + std::to_wstring(d.month) + L"月" + std::to_wstring(d.day) + L"日";
    }
    std::wstring s = std::wstring(kMonthShort[std::clamp(d.month, 1, 12) - 1]) + L" " + std::to_wstring(d.day);
    return with_year ? s + L", " + std::to_wstring(d.year) : s;
}

std::wstring DatePicker::Text() const {
    if (!has_) return {};
    if (mode_ == CalendarMode::Single || first_ == last_) return Format(first_, true);
    const bool same_year = first_.year == last_.year;
    if (chinese_) return Format(first_, true) + L" – " + Format(last_, !same_year);
    return Format(first_, !same_year) + L" – " + Format(last_, true);
}

void DatePicker::Open() {
    if (IsOpen() || !Enabled()) return;
    close_in_ = 0.0f;
    // 打开时翻到选中的那个月（没选时翻到今天）。
    if (has_) {
        if (mode_ == CalendarMode::Single) calendar_.Select(first_);
        else calendar_.SelectRange(first_, last_);
    } else {
        const DateTime now = DateTime::Now();
        calendar_.Month(now.year, now.month);
    }
    panel_.Show(field_);
    field_.Flip();
}

void DatePicker::Close() {
    close_in_ = 0.0f;
    panel_.Hide();
    field_.Flip();
}

bool DatePicker::IsOpen() const noexcept { return panel_.IsOpen(); }

lg::Size DatePicker::Measure(lg::Size available, const lg::Theme& theme) {
    const lg::Size s = MeasureChildAt(0, available, theme);
    MeasureChildAt(1, available, theme);
    return s;
}

void DatePicker::Arrange(const lg::Rect& absolute) {
    SetChildBounds(field_, {0.0f, 0.0f, absolute.w, absolute.h});
    lg::Panel::Arrange(absolute);
}

}  // namespace lg
