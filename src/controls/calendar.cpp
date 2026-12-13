// calendar.cpp —— 玻璃月历：选中的日子是一颗强调色液态玻璃珠，换日子时前头先走、尾巴被拉成液柱 / 断成水珠再融回；
//   区间模式两颗珠 + 每行一条淡强调色带，两端相邻时融成一颗胶囊。整张月历坐在一块磨砂面板玻璃上。
#include "lg/Calendar.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <utility>

namespace lg {

namespace {
constexpr uint32_t kVkEnter = 0x0D, kVkSpace = 0x20, kVkPrior = 0x21, kVkNext = 0x22, kVkEnd = 0x23, kVkHome = 0x24;
constexpr uint32_t kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr kit::SpringParam kHead{19.0f, 0.62f};   // 前头：先到，到了还晃一下
constexpr kit::SpringParam kTail{8.5f, 0.92f};    // 尾巴：留在原格，被拉细，再流过去融回前头
constexpr kit::SpringParam kSlide{16.0f, 0.9f};   // 翻月
constexpr float kSlideDip = 18.0f;
constexpr float kStretchPerSpeed = 0.0009f;
constexpr float kStretchMax = 0.3f;
constexpr float kCohesion = 0.62f;
constexpr float kPanelRadius = 22.0f;

const wchar_t* const kMonthsEn[12] = {L"January", L"February", L"March",     L"April",   L"May",      L"June",
                                      L"July",    L"August",   L"September", L"October", L"November", L"December"};
const wchar_t* const kWeekEn[7] = {L"Su", L"Mo", L"Tu", L"We", L"Th", L"Fr", L"Sa"};
const wchar_t* const kWeekZh[7] = {L"日", L"一", L"二", L"三", L"四", L"五", L"六"};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
}  // namespace

// ---- 日期工具（Howard Hinnant 的 days_from_civil / civil_from_days）----
int Calendar::DaysInMonth(int year, int month) noexcept {
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    month = std::clamp(month, 1, 12);
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : days[month - 1];
}

long Calendar::DayNumber(const DateTime& d) noexcept {
    const int m = std::clamp(d.month, 1, 12);
    const long y = d.year - (m <= 2 ? 1 : 0);
    const long era = (y >= 0 ? y : y - 399) / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d.day - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

DateTime Calendar::FromDayNumber(long n) noexcept {
    n += 719468;
    const long era = (n >= 0 ? n : n - 146096) / 146097;
    const long doe = n - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long mp = (5 * doy + 2) / 153;
    DateTime d;
    d.day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    d.month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    d.year = static_cast<int>(yoe + era * 400 + (d.month <= 2 ? 1 : 0));
    d.hour = d.minute = 0;
    return d;
}

int Calendar::Weekday(int year, int month, int day) noexcept {
    const long n = DayNumber({year, month, day});
    return static_cast<int>(((n % 7) + 7 + 4) % 7);   // 1970-01-01 是周四
}

// ---- 设置 ----
Calendar::Calendar() {
    today_ = DateTime::Now();
    year_ = today_.year;
    month_ = today_.month;
    cursor_ = DayNumber(today_);
}

Calendar& Calendar::Mode(CalendarMode mode) {
    if (mode_ == mode) return *this;
    mode_ = mode;
    has_a_ = has_b_ = false;   // 换模式：清空选择
    drop_a_.placed = drop_b_.placed = false;
    Invalidate();
    return *this;
}

Calendar& Calendar::Select(DateTime day) {
    a_ = {day.year, day.month, day.day};
    has_a_ = true;
    has_b_ = false;
    cursor_ = DayNumber(a_);
    year_ = a_.year;
    month_ = a_.month;
    drop_a_.placed = drop_b_.placed = false;
    Invalidate();
    return *this;
}

Calendar& Calendar::SelectRange(DateTime first, DateTime last) {
    long x = DayNumber(first), y = DayNumber(last);
    if (x > y) std::swap(x, y);
    mode_ = CalendarMode::Range;
    a_ = FromDayNumber(x);
    b_ = FromDayNumber(y);
    has_a_ = has_b_ = true;
    cursor_ = y;
    year_ = b_.year;
    month_ = b_.month;
    drop_a_.placed = drop_b_.placed = false;
    Invalidate();
    return *this;
}

Calendar& Calendar::ClearSelection() {
    has_a_ = has_b_ = false;
    drop_a_.placed = drop_b_.placed = false;
    Invalidate();
    return *this;
}

Calendar& Calendar::Month(int year, int month) {
    year_ = year;
    month_ = std::clamp(month, 1, 12);
    drop_a_.placed = drop_b_.placed = false;
    Invalidate();
    return *this;
}

Calendar& Calendar::Today(DateTime day) {
    today_ = day;
    Invalidate();
    return *this;
}

Calendar& Calendar::Bounds(DateTime min, DateTime max) {
    min_ = min;
    max_ = max;
    has_min_ = has_max_ = true;
    Invalidate();
    return *this;
}

Calendar& Calendar::FirstDayOfWeek(int weekday) {
    first_weekday_ = ((weekday % 7) + 7) % 7;
    drop_a_.placed = drop_b_.placed = false;
    Invalidate();
    return *this;
}

Calendar& Calendar::Chinese(bool on) {
    chinese_ = on;
    Invalidate();
    return *this;
}

Calendar& Calendar::SizeClass(GlassSize size) {
    size_ = size;
    drop_a_.placed = drop_b_.placed = false;
    RelayoutParent();
    return *this;
}

Calendar& Calendar::Bare(bool on) {
    bare_ = on;
    Invalidate();
    return *this;
}

Calendar& Calendar::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

std::wstring Calendar::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return chinese_ ? std::to_wstring(year_) + L"年" + std::to_wstring(month_) + L"月"
                    : std::wstring(kMonthsEn[month_ - 1]) + L" " + std::to_wstring(year_);
}

std::wstring Calendar::AutomationValue() const {
    auto iso = [](const DateTime& d) {
        wchar_t buf[16];
        swprintf(buf, 16, L"%04d-%02d-%02d", d.year, d.month, d.day);
        return std::wstring(buf);
    };
    if (!has_a_) return {};
    return has_b_ ? iso(a_) + L" \u2013 " + iso(b_) : iso(a_);
}

// ---- 几何 ----
float Calendar::Cell() const noexcept {
    return size_ == GlassSize::Small ? 32.0f : (size_ == GlassSize::Large || size_ == GlassSize::XLarge ? 40.0f : 36.0f);
}

lg::Size Calendar::Measure(lg::Size, const lg::Theme&) {
    const float c = Cell(), g = Gap();
    return {Pad() * 2.0f + c * 7.0f + g * 6.0f, Pad() * 2.0f + HeaderH() + WeekH() + c * 6.0f + g * 5.0f};
}

lg::Rect Calendar::GridRect() const {
    const float c = Cell(), g = Gap();
    return {absolute_.x + Pad(), absolute_.y + Pad() + HeaderH() + WeekH(), c * 7.0f + g * 6.0f, c * 6.0f + g * 5.0f};
}

long Calendar::FirstShown() const noexcept {
    const long first = DayNumber({year_, month_, 1});
    const int offset = (Weekday(year_, month_, 1) - first_weekday_ + 7) % 7;
    return first - offset;
}

int Calendar::IndexOf(long day) const noexcept {
    const long i = day - FirstShown();
    return i >= 0 && i < 42 ? static_cast<int>(i) : -1;
}

lg::Point Calendar::CellCenter(int index) const noexcept {
    const float c = Cell(), g = Gap();
    return {(index % 7) * (c + g) + c * 0.5f, (index / 7) * (c + g) + c * 0.5f};
}

int Calendar::CellAt(lg::Point local) const {
    const lg::Rect grid = GridRect();
    const float x = local.x + absolute_.x - grid.x, y = local.y + absolute_.y - grid.y;
    if (x < 0.0f || y < 0.0f || x >= grid.w || y >= grid.h) return -1;
    const float step = Cell() + Gap();
    const int col = std::min(6, static_cast<int>(x / step)), row = std::min(5, static_cast<int>(y / step));
    return row * 7 + col;
}

lg::Rect Calendar::ArrowRect(int dir) const {
    const float s = Cell() - 4.0f;
    const float y = absolute_.y + Pad() + (HeaderH() - s) * 0.5f;
    const float next_x = absolute_.Right() - Pad() - s + 2.0f;
    return {dir > 0 ? next_x : next_x - s - 2.0f, y, s, s};
}

int Calendar::ArrowAt(lg::Point local) const {
    const lg::Point p{local.x + absolute_.x, local.y + absolute_.y};
    for (int dir : {-1, 1}) {
        const lg::Rect r = ArrowRect(dir);
        if (p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom()) return dir;
    }
    return 0;
}

bool Calendar::Allowed(long day) const noexcept {
    if (has_min_ && day < DayNumber(min_)) return false;
    if (has_max_ && day > DayNumber(max_)) return false;
    return true;
}

lg::CursorShape Calendar::CursorAt(lg::Point local) const {
    if (ArrowAt(local) != 0) return lg::CursorShape::Hand;
    const int i = CellAt(local);
    return i >= 0 && Allowed(FirstShown() + i) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 行为 ----
void Calendar::ShowMonth(int year, int month, int dir) {
    while (month < 1) month += 12, --year;
    while (month > 12) month -= 12, ++year;
    if (year == year_ && month == month_) return;
    if (dir == 0) dir = (year * 12 + month) > (year_ * 12 + month_) ? 1 : -1;
    year_ = year;
    month_ = month;
    if (MotionScale() > 0.0f) slide_.Snap(static_cast<float>(dir));
    drop_a_.placed = drop_b_.placed = false;
    hot_ = -1;
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Name);
}

void Calendar::Pick(long day, bool notify) {
    if (!Allowed(day)) return;
    const DateTime d = FromDayNumber(day);
    cursor_ = day;
    if (mode_ == CalendarMode::Single) {
        if (has_a_ && DayNumber(a_) == day) return;
        a_ = d;
        has_a_ = true;
        if (notify && change_) change_(a_);
    } else if (!has_a_ || has_b_) {
        a_ = d;          // 开始新的区间：两颗珠一起流到这一天
        has_a_ = true;
        has_b_ = false;
    } else {
        const long first = DayNumber(a_);
        if (day < first) {
            b_ = a_;
            a_ = d;
        } else {
            b_ = d;
        }
        has_b_ = true;
        if (notify && range_change_) range_change_(a_, b_);
    }
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Value);
}

void Calendar::MoveCursor(long day) {
    if (has_min_) day = std::max(day, DayNumber(min_));
    if (has_max_) day = std::min(day, DayNumber(max_));
    const DateTime d = FromDayNumber(day);
    cursor_ = day;
    if (d.year != year_ || d.month != month_) ShowMonth(d.year, d.month, 0);
    if (mode_ == CalendarMode::Single) Pick(day, true);
    Invalidate();
}

void Calendar::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_arrow_ = ArrowAt(local);
    down_ = down_arrow_ != 0 ? -1 : CellAt(local);
    if (down_ >= 0 && has_a_ && down_ == IndexOf(DayNumber(a_))) {
        // 按住选中的那颗珠：原地膨胀成玻璃（按点亮起）。
        const lg::Rect grid = GridRect();
        const lg::Point c = CellCenter(down_);
        const float r = Cell() * 0.5f;
        BeginPress(local, {grid.x + c.x - r, grid.y + c.y - r, r * 2.0f, r * 2.0f}, false);
    }
    Animate();
    Invalidate();
}

void Calendar::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_, was_arrow = down_arrow_;
    down_ = -1;
    down_arrow_ = 0;
    if (pressed_) EndPress();
    if (was_arrow != 0 && ArrowAt(local) == was_arrow) {
        ShowMonth(year_, month_ + was_arrow, was_arrow);
        return;
    }
    if (was < 0 || CellAt(local) != was) {
        Invalidate();
        return;
    }
    const long day = FirstShown() + was;
    if (!Allowed(day)) return;
    const DateTime d = FromDayNumber(day);
    if (d.year != year_ || d.month != month_) ShowMonth(d.year, d.month, 0);
    Pick(day, true);
}

void Calendar::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = CellAt(local), a = ArrowAt(local);
    if (h != hot_ || a != hot_arrow_) {
        hot_ = h;
        hot_arrow_ = a;
        Invalidate();
    }
}

void Calendar::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = -1;
    hot_arrow_ = 0;
    down_ = -1;
    down_arrow_ = 0;
    if (pressed_) EndPress();
    Invalidate();
}

bool Calendar::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    const DateTime c = FromDayNumber(cursor_);
    switch (vk) {
    case kVkLeft: MoveCursor(cursor_ - 1); return true;
    case kVkRight: MoveCursor(cursor_ + 1); return true;
    case kVkUp: MoveCursor(cursor_ - 7); return true;
    case kVkDown: MoveCursor(cursor_ + 7); return true;
    case kVkPrior:
    case kVkNext: {
        int y = c.year, m = c.month + (vk == kVkNext ? 1 : -1);
        if (m < 1) m = 12, --y;
        if (m > 12) m = 1, ++y;
        MoveCursor(DayNumber({y, m, std::min(c.day, DaysInMonth(y, m))}));
        return true;
    }
    case kVkHome: MoveCursor(DayNumber({c.year, c.month, 1})); return true;
    case kVkEnd: MoveCursor(DayNumber({c.year, c.month, DaysInMonth(c.year, c.month)})); return true;
    case kVkEnter:
    case kVkSpace: Pick(cursor_, true); return true;
    default: return false;
    }
}

bool Calendar::OnWheel(float delta) {
    if (!Enabled() || delta == 0.0f) return false;
    ShowMonth(year_, month_ + (delta > 0.0f ? -1 : 1), delta > 0.0f ? -1 : 1);
    return true;
}

// ---- 绘制 ----
float Calendar::Cover(lg::Point p) const noexcept {
    // 前头或尾巴盖住多少，字就多白（尾巴细了，盖得就少）。
    const float c = Cell();
    float best = 0.0f;
    for (const Drop* d : {&drop_a_, &drop_b_}) {
        if (!d->placed) continue;
        const float gap = std::hypot(d->hx.x - d->tx.x, d->hy.x - d->ty.x);
        const float tail_k = 1.0f - 0.45f * kit::Smooth(0.0f, c * 3.0f, gap);
        const float dh = std::hypot(p.x - d->hx.x, p.y - d->hy.x);
        const float dt = std::hypot(p.x - d->tx.x, p.y - d->ty.x);
        best = std::max(best, std::clamp(1.0f - dh / (c * 0.6f), 0.0f, 1.0f));
        best = std::max(best, std::clamp(1.0f - dt / (c * 0.6f * tail_k), 0.0f, 1.0f) * tail_k);
    }
    return best;
}

void Calendar::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const float slide = std::clamp(slide_.x, -1.0f, 1.0f);
    const float page_a = alpha * (1.0f - 0.85f * std::fabs(slide));
    const float dx = slide * kSlideDip;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.9f} : neutral::k900;
    const lg::Color body = dark ? lg::Color{1, 1, 1, 0.86f} : neutral::k700;
    const lg::Color muted = dark ? neutral::k500 : neutral::k400;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color back = Surface(theme);
    const float c = Cell();

    // 标题：随翻月滑一半、淡入。
    title_ = chinese_ ? std::to_wstring(year_) + L"年" + std::to_wstring(month_) + L"月"
                      : std::wstring(kMonthsEn[month_ - 1]) + L" " + std::to_wstring(year_);
    title_run_.Set(title_, c >= 40.0f ? 17.0f : type::kSubtitle, type::kSemibold);
    {
        const lg::Point at{absolute_.x + Pad() + 6.0f + dx * 0.5f,
                           absolute_.y + Pad() + (HeaderH() - title_run_.Size().h) * 0.5f};
        const lg::Color col = Fade(ink, page_a);
        if (prepare) title_run_.Prepare(painter, at, col, back);
        else title_run_.Draw(painter, at, col, back);
    }
    // 星期。
    const lg::Rect grid = GridRect();
    const float step = c + Gap();
    for (int i = 0; i < 7; ++i) {
        const int wd = (first_weekday_ + i) % 7;
        TextRun& run = week_runs_[static_cast<size_t>(i)];
        run.Set(chinese_ ? kWeekZh[wd] : kWeekEn[wd], type::kCaption, type::kMedium);
        const lg::Rect cell{grid.x + i * step, grid.y - WeekH(), c, WeekH() - 4.0f};
        const lg::Point at = run.CenterIn(cell);
        const lg::Color col = Fade(neutral::k500, alpha);
        if (prepare) run.Prepare(painter, at, col, back);
        else run.Draw(painter, at, col, back);
    }
    // 日子。
    const long first = FirstShown();
    const long today = DayNumber(today_);
    const float font = c >= 40.0f ? type::kSubtitle : (c <= 32.0f ? 13.0f : type::kBody);
    for (int i = 0; i < 42; ++i) {
        const long day = first + i;
        const DateTime d = FromDayNumber(day);
        const bool inside = d.month == month_;
        const bool ok = Allowed(day);
        TextRun& run = day_runs_[static_cast<size_t>(i)];
        run.Set(std::to_wstring(d.day), font, inside ? type::kMedium : type::kRegular);
        const lg::Point center = CellCenter(i);
        const float cover = ok ? Cover(center) : 0.0f;
        lg::Color base = inside ? (day == today ? accent : body) : muted;
        if (!ok) base = Fade(base, 0.35f);
        const lg::Color col = Fade(Mix(base, {1, 1, 1, 1}, cover), page_a);
        const lg::Rect cell{grid.x + center.x - c * 0.5f + dx, grid.y + center.y - c * 0.5f, c, c};
        const lg::Point at = run.CenterIn(cell);
        if (prepare) run.Prepare(painter, at, col, back);
        else run.Draw(painter, at, col, cover > 0.5f ? accent : back);
        if (!prepare && day == today) {
            // 今天：数字下方一个小点（被珠子盖住时变白）。
            const float r = c >= 40.0f ? 2.25f : 2.0f;
            const lg::Point p{cell.x + c * 0.5f, cell.y + c * 0.5f + c * 0.3f};
            painter.FillRoundedRect({p.x - r, p.y - r, r * 2.0f, r * 2.0f}, r, Fade(Mix(accent, {1, 1, 1, 1}, cover), page_a));
        }
    }
}

void Calendar::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintText(painter, theme, true); }

void Calendar::DrawDrop(lg::Painter& painter, const lg::Theme& theme, const Drop& d, const Drop* other, float alpha) {
    if (!d.placed) return;
    const bool dark = IsDarkTheme(theme);
    const float c = Cell();
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Rect grid = GridRect();
    const float ox = grid.x + std::clamp(slide_.x, -1.0f, 1.0f) * kSlideDip, oy = grid.y;
    auto blobs = [&](const Drop& q, lg::Rect& head, lg::Rect& tail) {
        const float gap = std::hypot(q.hx.x - q.tx.x, q.hy.x - q.ty.x);
        const float sep = kit::Smooth(0.0f, c * 3.0f, gap);
        const float press = &q == &d ? std::clamp(press_.x, 0.0f, 1.0f) : 0.0f;
        const float swell = 1.0f + 0.08f * press;
        const float sx = std::min(kStretchMax, std::fabs(q.hx.v) * kStretchPerSpeed);
        const float sy = std::min(kStretchMax, std::fabs(q.hy.v) * kStretchPerSpeed);
        const float dh = c * (1.0f - 0.1f * sep) * swell;
        const float dt = c * (1.0f - 0.45f * sep) * swell;
        // 按速度拉长、横向收窄，面积守恒：斜着走（sx≈sy）时不会两向一起胀大。
        const float area_k = std::sqrt((1.0f + sx) * (1.0f + sy));
        head = CenterRect(ox + q.hx.x, oy + q.hy.x, dh * (1.0f + sx) / area_k * 0.5f, dh * (1.0f + sy) / area_k * 0.5f);
        tail = CenterRect(ox + q.tx.x, oy + q.ty.x, dt * 0.5f, dt * 0.5f);
        return gap > 0.75f;
    };
    lg::Rect head, tail, oh, ot;
    const bool two = blobs(d, head, tail);
    bool other_two = false;
    bool nearby = false;
    if (other && other->placed) {
        other_two = blobs(*other, oh, ot);
        nearby = std::hypot(oh.x - head.x, oh.y - head.y) < c * 1.6f;
    }
    // 无折射时的样子 + 白字的底：实色画一遍（被玻璃盖住）。
    painter.FillRoundedRect(head, std::min(head.w, head.h) * 0.5f, Fade(accent, alpha));
    if (two) painter.FillRoundedRect(tail, std::min(tail.w, tail.h) * 0.5f, Fade(accent, alpha));

    // 折射源：面板的颜色（珠子边缘薄处透出的是面板，不是面板后面的页面）。
    const lg::Rect panel = absolute_;
    const GlassOverlay under{OverlayKind::Rect, panel, kPanelRadius,
                             dark ? lg::Color{0.06f, 0.06f, 0.07f, 0.72f} : lg::Color{1.0f, 1.0f, 1.0f, 0.72f}};
    lg::Material m = ResolveMaterial();
    m.tinted = true;
    m.color = accent;
    const lg::Rect mine[2] = {head, tail};
    for (int i = 0; i < (two ? 2 : 1); ++i) {
        GlassShape nb[3];
        int n = 0;
        if (two) nb[n++] = {mine[1 - i], std::min(mine[1 - i].w, mine[1 - i].h) * 0.5f};
        if (nearby) {
            nb[n++] = {oh, std::min(oh.w, oh.h) * 0.5f};
            if (other_two) nb[n++] = {ot, std::min(ot.w, ot.h) * 0.5f};
        }
        GlassPaint g;
        g.shape = {mine[i], std::min(mine[i].w, mine[i].h) * 0.5f};
        g.material = m;
        g.rest_height = c;
        g.press = i == 0 && &d == &drop_a_ ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = alpha;
        g.overlays = &under;
        g.overlay_count = 1;
        if (n > 0) {
            g.neighbors = nb;
            g.neighbor_count = n;
        }
        // 前头和尾巴刚分开时几乎重合：满融合半径会把两颗吹胖成一大团（起步那一下格外显眼），
        // 所以按两滴的距离渐变——贴着时只留很小的融合，拉开到快一格时才是完整的液颈。
        const float own_gap = two ? std::hypot(head.x + head.w * 0.5f - tail.x - tail.w * 0.5f,
                                               head.y + head.h * 0.5f - tail.y - tail.h * 0.5f)
                                  : c;
        const float full = c * kCohesion;
        const float k_own = kit::Lerp(kit::CohesionSoftness(c), full, kit::Smooth(0.0f, c * 0.9f, own_gap));
        g.smooth_k = n > 0 ? (nearby ? full : k_own) : kit::CohesionSoftness(c);
        if (i == 0) FillLight(g, mine[i], dark);
        PaintGlass(painter, *this, g);
    }
}

void Calendar::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const float c = Cell();
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const float slide = std::clamp(slide_.x, -1.0f, 1.0f);
    const float page_a = alpha * (1.0f - 0.85f * std::fabs(slide));
    const float dx = slide * kSlideDip;
    const lg::Rect grid = GridRect();

    // 面板：磨砂玻璃（Dialog / 弹出面同一组值）。
    if (!bare_) pane::Paint(painter, *this, absolute_, kPanelRadius, alpha, dark, Surface(theme), ResolveMaterial(), 48.0f);

    // 液珠就位（第一次 / 翻月后直接落在新位置，随网格一起滑入）。
    const int ia = has_a_ ? IndexOf(DayNumber(a_)) : -1;
    const int ib = has_a_ && mode_ == CalendarMode::Range ? IndexOf(DayNumber(has_b_ ? b_ : a_)) : -1;
    for (auto [drop, idx] : {std::pair<Drop*, int>{&drop_a_, ia}, std::pair<Drop*, int>{&drop_b_, ib}}) {
        if (idx < 0) {
            drop->placed = false;
            continue;
        }
        const lg::Point p = CellCenter(idx);
        if (!drop->placed) {
            drop->hx.Snap(p.x);
            drop->hy.Snap(p.y);
            drop->tx.Snap(p.x);
            drop->ty.Snap(p.y);
            drop->placed = true;
        } else if (std::fabs(drop->hx.x - p.x) > 0.5f || std::fabs(drop->hy.x - p.y) > 0.5f ||
                   std::fabs(drop->tx.x - p.x) > 0.5f || std::fabs(drop->ty.x - p.y) > 0.5f) {
            Animate();
        }
    }

    // 翻月箭头：细 ‹ ›，悬停 / 按住淡底圆。
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.86f} : neutral::k700;
    for (int dir : {-1, 1}) {
        const lg::Rect r = ArrowRect(dir);
        if (hot_arrow_ == dir) {
            const float k = down_arrow_ == dir ? 1.8f : 1.0f;
            painter.FillRoundedRect(r, r.h * 0.5f, dark ? lg::Color{1, 1, 1, 0.08f * k} : lg::Color{0, 0, 0, 0.05f * k});
        }
        const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f, s = c / 36.0f;
        const float d = dir < 0 ? 1.0f : -1.0f;
        const lg::Point pts[3] = {{cx + 2.5f * s * d, cy - 5.5f * s}, {cx - 2.5f * s * d, cy}, {cx + 2.5f * s * d, cy + 5.5f * s}};
        StrokeRoundPolyline(painter, pts, 3, Fade(ink, alpha), 1.75f);
    }

    // 区间色带：每行一条，从起点格到终点格（选终点时跟着指针 / 光标走）。
    if (mode_ == CalendarMode::Range && has_a_) {
        long x = DayNumber(a_), y = x;
        if (has_b_) y = DayNumber(b_);
        else if (hot_ >= 0) y = FirstShown() + hot_;
        else if (FocusVisible()) y = cursor_;
        if (y < x) std::swap(x, y);
        if (y > x) {
            const long first = FirstShown();
            const lg::Color band = Fade(accent, (dark ? 0.24f : 0.13f) * page_a);
            for (int row = 0; row < 6; ++row) {
                const long r0 = std::max(x, first + row * 7), r1 = std::min(y, first + row * 7 + 6);
                if (r0 > r1) continue;
                const lg::Point p0 = CellCenter(static_cast<int>(r0 - first)), p1 = CellCenter(static_cast<int>(r1 - first));
                const lg::Rect b{grid.x + p0.x - c * 0.5f + dx, grid.y + p0.y - c * 0.5f, p1.x - p0.x + c, c};
                painter.FillRoundedRect(b, c * 0.5f, band);
            }
        }
    }

    // 悬停 / 按住的格子：淡底圆（选中的那格不画）。
    if (hot_ >= 0 && hot_ != ia && hot_ != ib && Allowed(FirstShown() + hot_)) {
        const lg::Point p = CellCenter(hot_);
        const float k = down_ == hot_ ? 1.8f : 1.0f;
        painter.FillRoundedRect({grid.x + p.x - c * 0.5f + dx, grid.y + p.y - c * 0.5f, c, c}, c * 0.5f,
                                dark ? lg::Color{1, 1, 1, 0.08f * k} : lg::Color{0, 0, 0, 0.05f * k});
    }

    // 液珠：区间模式两颗，互相靠近时融合；两颗完全重合时只画一颗。
    const bool same = drop_b_.placed && drop_a_.placed && std::fabs(drop_a_.hx.x - drop_b_.hx.x) < 0.75f &&
                      std::fabs(drop_a_.hy.x - drop_b_.hy.x) < 0.75f && std::fabs(drop_a_.tx.x - drop_b_.tx.x) < 0.75f &&
                      std::fabs(drop_a_.ty.x - drop_b_.ty.x) < 0.75f;
    const float drop_a = page_a;
    if (drop_b_.placed && !same) DrawDrop(painter, theme, drop_b_, &drop_a_, drop_a);
    DrawDrop(painter, theme, drop_a_, same ? nullptr : &drop_b_, drop_a);

    PaintText(painter, theme, false);

    if (FocusVisible()) {
        const int i = IndexOf(cursor_);
        if (i >= 0) {
            const lg::Point p = CellCenter(i);
            DrawFocusRing(painter, {grid.x + p.x - c * 0.5f + dx, grid.y + p.y - c * 0.5f, c, c}, c * 0.5f, 2.0f);
        }
    }
}

bool Calendar::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    if (still) slide_.Snap(0.0f);
    else moving = slide_.Step(0.0f, kSlide, dt) || moving;
    const int ia = has_a_ ? IndexOf(DayNumber(a_)) : -1;
    const int ib = has_a_ && mode_ == CalendarMode::Range ? IndexOf(DayNumber(has_b_ ? b_ : a_)) : -1;
    for (auto [drop, idx] : {std::pair<Drop*, int>{&drop_a_, ia}, std::pair<Drop*, int>{&drop_b_, ib}}) {
        if (idx < 0 || !drop->placed) continue;
        const lg::Point p = CellCenter(idx);
        if (still) {
            drop->hx.Snap(p.x);
            drop->hy.Snap(p.y);
            drop->tx.Snap(p.x);
            drop->ty.Snap(p.y);
            continue;
        }
        moving = drop->hx.Step(p.x, kHead, dt) || moving;
        moving = drop->hy.Step(p.y, kHead, dt) || moving;
        moving = drop->tx.Step(p.x, kTail, dt) || moving;
        moving = drop->ty.Step(p.y, kTail, dt) || moving;
    }
    return moving;
}

}  // namespace lg
