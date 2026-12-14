// LiquidGlassUI 示例：左侧按分组列出全部组件，右侧一次只显示一个组件的演示页（标题、说明、若干示例框）。
// 所有页都在同一块液态玻璃宿主上；顶栏切换明暗、背景（Stage / Metal / Mesh / Dots / Rays）与光学（Kit / Pulse / Studio）。
// 示例框只描边不填色：玻璃取样的是宿主背景，框里填色会跟玻璃折射出来的颜色对不上。
// 用法：lg_gallery.exe [--image 背景图片路径] [--motion] [--optics kit|pulse|studio] [--scheme light|dark] [--backdrop 0-5] [--page 组件键，如 tooltip]
#include <windows.h>   // GetModuleFileNameW（须在 LUMEN 头之前：其 win_undef.h 会清掉宏）
#include <lg/lg.h>
#include <lg/Main.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace {

// 网站字体（exe 旁 fonts/，CMake 复制）：Geist / Geist Mono / Cal Sans。
void RegisterFonts() {
    wchar_t buf[1024] = {};
    GetModuleFileNameW(nullptr, buf, 1024);
    const std::filesystem::path dir = std::filesystem::path(buf).parent_path() / L"fonts";
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.path().extension() == L".ttf") lg::AddFont(e.path().wstring());
    }
}

// 跟随宿主明暗的文字（网站字号/字重精确；LUMEN Label 只有暗色主题与固定字号）。
class PageText : public lg::ControlOf<PageText> {
public:
    enum class Tone : uint8_t { Fg, Muted, Faint };
    explicit PageText(std::wstring_view text, float size = 14.0f, uint16_t weight = 400, Tone tone = Tone::Fg,
                      std::wstring_view family = {})
        : text_(text), size_(size), weight_(weight), tone_(tone), family_(family) {}

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override {
        run_.Set(text_, size_, weight_, family_);
        return run_.Size();
    }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override {
        run_.Prepare(painter, {AbsoluteBounds().x, AbsoluteBounds().y}, Ink(theme), lg::PageOf(*this, theme).stage);
    }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        run_.Draw(painter, {AbsoluteBounds().x, AbsoluteBounds().y}, Ink(theme), lg::PageOf(*this, theme).stage);
    }

private:
    lg::Color Ink(const lg::Theme& theme) const {
        const lg::PageColors p = lg::PageOf(*this, theme);
        return tone_ == Tone::Fg ? p.foreground : (tone_ == Tone::Muted ? p.muted_fg : p.faint);
    }
    std::wstring text_;
    float size_;
    uint16_t weight_;
    Tone tone_;
    std::wstring family_;
    lg::TextRun run_;
};

// 会变的一行说明（Date reel 演示下面的 aria-live 行）：text-sm neutral-500（暗色 400），h-5，居中。
class LiveText : public lg::ControlOf<LiveText> {
public:
    explicit LiveText(float width) : width_(width) {}
    void SetText(std::wstring text) {
        text_ = std::move(text);
        Invalidate();
    }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {width_, 20.0f}; }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }

private:
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        if (text_.empty()) return;
        run_.Set(text_, 14.0f, 400);
        const lg::PageColors p = lg::PageOf(*this, theme);
        const lg::Color ink = p.dark ? lg::neutral::k400 : lg::neutral::k500;
        const lg::Point o = run_.CenterIn(AbsoluteBounds());
        if (prepare) run_.Prepare(painter, o, ink, p.stage);
        else run_.Draw(painter, o, ink, p.stage);
    }
    float width_;
    std::wstring text_;
    lg::TextRun run_;
};

// 公历日期 ↔ 天数（Howard Hinnant days_from_civil），给 Date reel 演示算“明天”“下周一”。
int64_t DaysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
lg::DateTime CivilFromDays(int64_t z, int hour, int minute) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    const int m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    const int y = static_cast<int>(yoe + era * 400 + (m <= 2));
    return {y, m, d, hour, minute};
}
// 今天往后 days 天的 9:00
lg::DateTime NineAfter(int days) {
    const lg::DateTime now = lg::DateTime::Now();
    return CivilFromDays(DaysFromCivil(now.year, now.month, now.day) + days, 9, 0);
}
int WeekdayOf(const lg::DateTime& d) {   // 0 = 周日
    const int64_t z = DaysFromCivil(d.year, d.month, d.day);
    return static_cast<int>(((z + 4) % 7 + 7) % 7);
}
// en-US toLocaleString({weekday:long, month:long, day, hour:numeric, minute:2-digit})
std::wstring LongWhen(const lg::DateTime& d) {
    static const wchar_t* days[7] = {L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"};
    static const wchar_t* months[12] = {L"January", L"February", L"March", L"April", L"May", L"June", L"July",
                                        L"August", L"September", L"October", L"November", L"December"};
    wchar_t buf[96];
    const int h12 = d.hour % 12 == 0 ? 12 : d.hour % 12;
    swprintf(buf, 96, L"%ls, %ls %d at %d:%02d %ls", days[WeekdayOf(d)], months[d.month - 1], d.day, h12, d.minute,
             d.hour >= 12 ? L"PM" : L"AM");
    return buf;
}

// 文字按钮（Action Button 演示的 Start over：图标 14 + gap 6 + text-sm，neutral-600 → 悬停 neutral-900；暗色 400 → 白）。
// 会换的一段居中文字（Sweep 演示的 $48.00 → Paid、Page one → Page two）：字号 / 字重 / 色调可选。
class StageText : public lg::ControlOf<StageText> {
public:
    StageText(std::wstring_view text, float size, uint16_t weight, float width, float height, bool muted = false)
        : text_(text), size_(size), weight_(weight), width_(width), height_(height), muted_(muted) {}
    void SetText(std::wstring text) {
        text_ = std::move(text);
        Invalidate();
    }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {width_, height_}; }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }

private:
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        if (text_.empty()) return;
        run_.Set(text_, size_, weight_);
        const lg::PageColors p = lg::PageOf(*this, theme);
        const lg::Color ink = muted_ ? (p.dark ? lg::neutral::k400 : lg::Color::Hex(0x525252))
                                        : (p.dark ? lg::Color{1, 1, 1, 1} : lg::neutral::k900);
        const lg::Point o = run_.CenterIn(AbsoluteBounds());
        if (prepare) run_.Prepare(painter, o, ink, p.stage);
        else run_.Draw(painter, o, ink, p.stage);
    }
    std::wstring text_;
    float size_;
    uint16_t weight_;
    float width_, height_;
    bool muted_;
    lg::TextRun run_;
};

// 一行说明，换页后变成带下划线的链接（Sweep 基础演示：Two tickets… → Back to the order）。
class OrderLine : public lg::ControlOf<OrderLine> {
public:
    OrderLine(std::wstring_view plain, std::wstring_view link, std::function<void()> fn)
        : plain_(plain), link_(link), fn_(std::move(fn)) {}
    void Linked(bool on) {
        linked_ = on;
        Invalidate();
    }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {360.0f, 40.0f}; }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }
    void OnMouseEnter() override {
        lg::ControlOf<OrderLine>::OnMouseEnter();
        hot_ = true;
        Invalidate();
    }
    void OnMouseLeave() override {
        lg::ControlOf<OrderLine>::OnMouseLeave();
        hot_ = false;
        Invalidate();
    }
    void OnMouseUp(lg::Point local, uint32_t) override {
        if (linked_ && Over(local) && fn_) fn_();
    }
    lg::CursorShape CursorAt(lg::Point local) const override {
        return linked_ && Over(local) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
    }

private:
    bool Over(lg::Point local) const {
        const lg::Rect& a = AbsoluteBounds();
        const float w = run_.Size().w;
        return local.x >= (a.w - w) * 0.5f && local.x <= (a.w + w) * 0.5f && local.y >= 0 && local.y <= 22.0f;
    }
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors p = lg::PageOf(*this, theme);
        const bool hot = linked_ && hot_;
        const lg::Color c = p.dark ? (hot ? lg::Color{1, 1, 1, 1} : lg::neutral::k400)
                                      : (hot ? lg::neutral::k900 : lg::Color::Hex(0x525252));
        run_.Set(linked_ ? link_ : plain_, 14.0f, 400);
        const lg::Rect& a = AbsoluteBounds();
        const lg::Point at{a.x + (a.w - run_.Size().w) * 0.5f, a.y};
        if (prepare) {
            run_.Prepare(painter, at, c, p.stage);
            return;
        }
        run_.Draw(painter, at, c, p.stage);
        // underline underline-offset-4
        if (linked_) painter.FillRect({at.x, at.y + run_.Size().h + 1.0f, run_.Size().w, 1.0f}, c);
    }
    std::wstring plain_, link_;
    std::function<void()> fn_;
    bool linked_ = false, hot_ = false;
    lg::TextRun run_;
};

// 平的小胶囊开关（Sweep 选项演示的调色板组：h-7 rounded-full px-3 text-xs medium，按下的那个实色）。
class SetChip : public lg::ControlOf<SetChip> {
public:
    SetChip(std::wstring_view text, std::function<void()> fn) : text_(text), fn_(std::move(fn)) {}
    void On(bool on) {
        on_ = on;
        Invalidate();
    }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override {
        run_.Set(text_, 12.0f, 500);
        return {run_.Size().w + 24.0f, 28.0f};
    }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }
    void OnMouseEnter() override {
        lg::ControlOf<SetChip>::OnMouseEnter();
        hot_ = true;
        Invalidate();
    }
    void OnMouseLeave() override {
        lg::ControlOf<SetChip>::OnMouseLeave();
        hot_ = false;
        Invalidate();
    }
    void OnMouseUp(lg::Point local, uint32_t) override {
        if (local.x >= 0 && local.y >= 0 && local.x <= AbsoluteBounds().w && local.y <= AbsoluteBounds().h && fn_) fn_();
    }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }

private:
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors p = lg::PageOf(*this, theme);
        const lg::Rect& a = AbsoluteBounds();
        lg::Color bg, ink;
        if (on_) {
            bg = p.dark ? lg::Color{1, 1, 1, 1} : lg::neutral::k900;
            ink = p.dark ? lg::neutral::k900 : lg::Color{1, 1, 1, 1};
        } else {
            bg = p.dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{0, 0, 0, 0.05f};
            ink = p.dark ? (hot_ ? lg::Color{1, 1, 1, 1} : lg::neutral::k400) : (hot_ ? lg::neutral::k900 : lg::Color::Hex(0x525252));
        }
        run_.Set(text_, 12.0f, 500);
        const lg::Point o = run_.CenterIn(a);
        if (prepare) {
            run_.Prepare(painter, o, ink, bg);
            return;
        }
        painter.FillRoundedRect(a, a.h * 0.5f, bg);
        run_.Draw(painter, o, ink, bg);
    }
    std::wstring text_;
    std::function<void()> fn_;
    bool on_ = false, hot_ = false;
    lg::TextRun run_;
};

// 两行等宽小字（Sweep 选项演示下面那行“当前的调用”）。
class CodeLines : public lg::ControlOf<CodeLines> {
public:
    void SetText(std::wstring a, std::wstring b) {
        a_ = std::move(a);
        b_ = std::move(b);
        Invalidate();
    }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {560.0f, 36.0f}; }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }

private:
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors p = lg::PageOf(*this, theme);
        const lg::Color ink = p.dark ? lg::neutral::k400 : lg::Color::Hex(0x525252);
        const lg::Rect& a = AbsoluteBounds();
        ra_.Set(a_, 12.0f, 400, L"Consolas");
        rb_.Set(b_, 12.0f, 400, L"Consolas");
        const lg::Point oa{a.x + (a.w - ra_.Size().w) * 0.5f, a.y};
        const lg::Point ob{a.x + (a.w - rb_.Size().w) * 0.5f, a.y + 18.0f};
        if (prepare) {
            ra_.Prepare(painter, oa, ink, p.stage);
            rb_.Prepare(painter, ob, ink, p.stage);
        } else {
            ra_.Draw(painter, oa, ink, p.stage);
            rb_.Draw(painter, ob, ink, p.stage);
        }
    }
    std::wstring a_, b_;
    lg::TextRun ra_, rb_;
};

class LinkText : public lg::ControlOf<LinkText> {
public:
    LinkText(std::wstring_view text, lg::Icon icon, std::function<void()> fn)
        : text_(text), icon_(icon), fn_(std::move(fn)) {}

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override {
        run_.Set(text_, 14.0f, 400);
        return {14.0f + 6.0f + run_.Size().w, std::max(20.0f, run_.Size().h)};
    }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }
    void OnMouseEnter() override {
        lg::ControlOf<LinkText>::OnMouseEnter();
        hot_ = true;
        Invalidate();
    }
    void OnMouseLeave() override {
        lg::ControlOf<LinkText>::OnMouseLeave();
        hot_ = false;
        Invalidate();
    }
    void OnMouseUp(lg::Point local, uint32_t) override {
        if (local.x >= 0 && local.y >= 0 && local.x <= AbsoluteBounds().w && local.y <= AbsoluteBounds().h && fn_) fn_();
    }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }

private:
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors p = lg::PageOf(*this, theme);
        const lg::Color c = p.dark ? (hot_ ? lg::Color{1, 1, 1, 1} : lg::Color::Hex(0xA3A3A3))
                                      : (hot_ ? lg::Color::Hex(0x171717) : lg::Color::Hex(0x525252));
        const lg::Rect& a = AbsoluteBounds();
        const lg::Point at{a.x + 20.0f, a.y + (a.h - run_.Size().h) * 0.5f};
        if (prepare) {
            run_.Prepare(painter, at, c, p.stage);
            return;
        }
        lg::DrawIcon(painter, icon_, {a.x, a.y + (a.h - 14.0f) * 0.5f, 14.0f, 14.0f}, c);
        run_.Draw(painter, at, c, p.stage);
    }
    std::wstring text_;
    lg::Icon icon_;
    std::function<void()> fn_;
    bool hot_ = false;
    lg::TextRun run_;
};

// 实色圆角瓦片（徽章演示 glass-badge-colors：size-28 rounded-[30px] 的应用图标）。
class Tile : public lg::ControlOf<Tile> {
public:
    Tile(lg::Color color, float size, float radius) : color_(color), size_(size), radius_(radius) {}

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {size_, size_}; }
    void Draw(lg::Painter& painter, const lg::Theme&) override {
        painter.FillRoundedRect(AbsoluteBounds(), radius_, color_);
    }

private:
    lg::Color color_;
    float size_;
    float radius_;
};

// 描边卡片（徽章演示 glass-badge-basic：rounded-[28px] border border-neutral-950/15，暗色 white/20）。
class OutlineBox : public lg::Column {
protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        lg::Column::Draw(painter, theme);
        const bool dark = lg::PageOf(*this, theme).dark;
        const lg::Rect& a = AbsoluteBounds();
        const lg::Color line = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.20f} : lg::Color{0.039f, 0.039f, 0.039f, 0.15f};
        painter.StrokeRoundedRect({a.x + 0.5f, a.y + 0.5f, a.w - 1.0f, a.h - 1.0f}, 27.5f, line, 1.0f);
    }
};

// 小图标（网站 HugeiconsIcon；fill = fill-current）。
class IconMark : public lg::ControlOf<IconMark> {
public:
    IconMark(lg::Icon icon, float size, bool fill = false, float alpha = 1.0f)
        : icon_(icon), size_(size), fill_(fill), alpha_(alpha) {}

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {size_, size_}; }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        lg::Color c = lg::PageOf(*this, theme).foreground;
        c.a *= alpha_;
        const lg::Rect& a = AbsoluteBounds();
        lg::DrawIcon(painter, icon_, {a.x, a.y, size_, size_}, c, 0.0f, fill_);   // 靠左（父级 Stretch 会拉宽）
    }

private:
    lg::Icon icon_;
    float size_;
    bool fill_;
    float alpha_;
};

// 竖条（议程卡片里每个事件左边的 w-1 色条）。
class Bar : public lg::ControlOf<Bar> {
public:
    explicit Bar(lg::Color color) : color_(color) {}

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {4.0f, 30.0f}; }
    void Draw(lg::Painter& painter, const lg::Theme&) override {
        painter.FillRoundedRect(AbsoluteBounds(), 2.0f, color_);
    }

private:
    lg::Color color_;
};

// glass-card-basic：两排色条在卡片后面滑过（40 s / 48 s 反向，两半无缝循环），两侧 10% 渐隐；
// 卡片是 live 的——Under 每帧把它下面的色条交给玻璃，边缘把经过的色条弯折。
class Marquee : public lg::Row {
public:
    Marquee() {
        Spacing(20.0f).AlignMain(lg::MainAlign::Center).AlignCross(lg::CrossAlign::Center);
        Padding(0.0f, 56.0f);   // py-14
    }
    // 卡片取透镜下方内容。
    void Pills(const lg::Rect& area, std::vector<lg::GlassOverlay>& out) const {
        Each([&](const lg::Rect& r, lg::Color c) {
            if (r.Right() < area.x || r.x > area.Right() || r.Bottom() < area.y || r.y > area.Bottom()) return;
            if (out.size() >= lg::kMaxGlassOverlays) return;
            lg::GlassOverlay o;
            o.kind = lg::OverlayKind::Rect;
            o.rect = r;
            o.radius = r.h * 0.5f;
            o.color = c;
            out.push_back(o);
        });
    }

protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        lg::Row::Draw(painter, theme);
        drawn_ = true;
        Animate();
        painter.PushClip(AbsoluteBounds());
        Each([&](const lg::Rect& r, lg::Color c) { painter.FillRoundedRect(r, r.h * 0.5f, c); });
        painter.PopClip();
    }
    bool OnAnimate(float dt) override {
        const bool base = lg::Row::OnAnimate(dt);
        if (MotionScale() <= 0.0f) return base;   // 减少动态效果时停住（网站 marquee 同样）
        if (!drawn_) return base;                 // 所在的页被隐藏 / 滚出视口：停钟，回来时 Draw 重新起钟
        drawn_ = false;
        time_ += std::min(dt, 0.05f);
        Invalidate();
        return true;
    }

private:
    template <class F>
    void Each(F&& f) const {
        static constexpr uint32_t colours[] = {0x0a84ff, 0xff6b3d, 0x30d158, 0xff375f, 0xffd60a, 0xbf5af2};
        const lg::Rect& a = AbsoluteBounds();
        const float pitch = 96.0f + 12.0f;          // w-24 + gap-3
        const float half = pitch * 12.0f;           // 一半 = 12 个色条（含 pr-3）
        const float cy = a.y + a.h * 0.5f;
        for (int row = 0; row < 2; ++row) {
            const float seconds = row == 0 ? 40.0f : 48.0f;
            const int shift = row == 0 ? 0 : 3;
            float phase = std::fmod(time_ / seconds, 1.0f) * half;
            const float x0 = row == 0 ? a.x - phase : a.x - half + phase;   // 第二排反向
            const float y = row == 0 ? cy - 54.0f : cy + 6.0f;
            for (int i = 0; i < 36; ++i) {
                const float x = x0 + pitch * static_cast<float>(i);
                if (x + 96.0f < a.x || x > a.Right()) continue;
                const float mid = (x + 48.0f - a.x) / std::max(a.w, 1.0f);
                const float fade = std::clamp(std::min(mid, 1.0f - mid) / 0.1f, 0.0f, 1.0f);
                if (fade <= 0.0f) continue;
                lg::Color c = lg::Color::Hex(colours[(i % 12 + shift) % 6]);
                c.a = fade;
                f(lg::Rect{x, y, 96.0f, 48.0f}, c);
            }
        }
    }
    float time_ = 0.0f;
    bool drawn_ = false;
};

// glass-select-basic：13 × 7 格 40px 细网格（每格画自己的上边和左边，越往外越淡），
// 中心在触发器上（舞台中线下 14px）。选择框的玻璃通过 Under 取到它下面的网格线。
class GridStage : public lg::Column {
public:
    GridStage() {
        AlignMain(lg::MainAlign::Center).AlignCross(lg::CrossAlign::Center);
        MinSize(lg::Size{576.0f, 384.0f});   // max-w-xl h-96
    }
    // 网格中心相对舞台中线的下移（Select 有标签：14；按钮居中：0）与舞台高度。
    GridStage& Center(float dy, float height) {
        dy_ = dy;
        MinSize(lg::Size{576.0f, height});
        return *this;
    }
    // 网格中心相对舞台中线的横移（Input：网格以输入框为中心，按钮在它右边）。
    GridStage& Shift(float dx) {
        dx_ = dx;
        return *this;
    }
    void Lines(const lg::Rect& area, std::vector<lg::GlassOverlay>& out) const {
        Each([&](const lg::Rect& r, float alpha) {
            const float l = std::max(r.x, area.x), t = std::max(r.y, area.y);
            const float rr = std::min(r.Right(), area.Right()), b = std::min(r.Bottom(), area.Bottom());
            if (rr <= l || b <= t || out.size() >= lg::kMaxGlassOverlays) return;
            lg::GlassOverlay o;
            o.kind = lg::OverlayKind::Rect;
            o.rect = {l, t, rr - l, b - t};
            o.color = Ink(alpha);
            out.push_back(o);
        }, true);
    }

protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        dark_ = lg::PageOf(*this, theme).dark;
        lg::Column::Draw(painter, theme);
        Each([&](const lg::Rect& r, float alpha) { painter.FillRect(r, Ink(alpha)); }, false);
    }

private:
    lg::Color Ink(float alpha) const {
        return dark_ ? lg::Color{1.0f, 1.0f, 1.0f, 0.1f * alpha} : lg::Color{0.0f, 0.0f, 0.0f, 0.1f * alpha};
    }
    static float Fade(int col, int row) {
        const float d = std::hypot((col - 6.0f) / 6.5f, (row - 3.0f) / 3.5f);
        return std::clamp((1.0f - d) / 0.45f, 0.0f, 1.0f);
    }
    // lines = true：整行 / 整列合成一条（玻璃覆盖层最多 24 个），透明度取离中心最近的那格。
    template <class F>
    void Each(F&& f, bool lines) const {
        const lg::Rect& a = AbsoluteBounds();
        const float x0 = a.x + a.w * 0.5f + dx_ - 260.0f, y0 = a.y + a.h * 0.5f + dy_ - 140.0f;
        if (lines) {
            for (int r = 0; r < 7; ++r) f(lg::Rect{x0, y0 + 40.0f * r, 520.0f, 1.0f}, Fade(6, r));
            for (int c = 0; c < 13; ++c) f(lg::Rect{x0 + 40.0f * c, y0, 1.0f, 280.0f}, Fade(c, 3));
            return;
        }
        for (int r = 0; r < 7; ++r) {
            for (int c = 0; c < 13; ++c) {
                const float o = Fade(c, r);
                if (o <= 0.0f) continue;
                const float x = x0 + 40.0f * c, y = y0 + 40.0f * r;
                f(lg::Rect{x, y, 40.0f, 1.0f}, o);
                f(lg::Rect{x, y, 1.0f, 40.0f}, o);
            }
        }
    }
    bool dark_ = false;
    float dy_ = 14.0f;
    float dx_ = 0.0f;
};

// Dialog inline 演示：一个自己的框（像 app 预览）——标题、8 张纯色“照片”、底部按钮；对话框与暗层都关在框里。
class AlbumFrame : public lg::Column {
public:
    static constexpr float kRadius = 28.0f;
    AlbumFrame() {
        AlignMain(lg::MainAlign::End).AlignCross(lg::CrossAlign::Center);
        Padding(20.0f, 20.0f);
        MinSize(lg::Size{392.0f, 360.0f});
    }

protected:
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override {
        lg::Column::Prepare(painter, theme);
        Text(painter, theme, true);
    }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        lg::Column::Draw(painter, theme);
        const bool dark = lg::PageOf(*this, theme).dark;
        const lg::Rect& a = AbsoluteBounds();
        painter.FillRoundedRect(a, kRadius, dark ? lg::Color::Hex(0x1C1C1E) : lg::Color{1.0f, 1.0f, 1.0f, 1.0f});
        painter.StrokeRoundedRect(a, kRadius, dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.1f} : lg::Color{0.0f, 0.0f, 0.0f, 0.08f}, 1.0f);
        static const uint32_t kPhotos[8] = {0x0A84FF, 0xFF6B3D, 0xFFD60A, 0x30D158, 0xBF5AF2, 0xFF375F, 0x64D2FF, 0xFF9F0A};
        const float gap = 8.0f, side = (a.w - 40.0f - gap * 3.0f) / 4.0f;
        for (int i = 0; i < 8; ++i) {
            const float x = a.x + 20.0f + (side + gap) * static_cast<float>(i % 4);
            const float y = a.y + 76.0f + (side + gap) * static_cast<float>(i / 4);
            painter.FillRoundedRect({x, y, side, side}, 12.0f, lg::Color::Hex(kPhotos[i]));
        }
        Text(painter, theme, false);
    }

private:
    void Text(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors page = lg::PageOf(*this, theme);
        const lg::Rect& a = AbsoluteBounds();
        const lg::Color back = page.dark ? lg::Color::Hex(0x1C1C1E) : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
        title_.Set(L"Lisbon, May", 17.0f, 600);
        sub_.Set(L"8 photos", 13.0f, 400);
        const lg::Point t{a.x + 22.0f, a.y + 20.0f}, u{a.x + 22.0f, a.y + 44.0f};
        const lg::Color tc = page.foreground, uc = page.muted_fg;
        if (prepare) {
            title_.Prepare(painter, t, tc, back);
            sub_.Prepare(painter, u, uc, back);
        } else {
            title_.Draw(painter, t, tc, back);
            sub_.Draw(painter, u, uc, back);
        }
    }
    lg::TextRun title_, sub_;
};

lg::ShaderParams Backdrop(int which, bool dark = false) {
    // which：0 Metal 1 Mesh 2 Dots 3 Rays 4 Saplings（Stage 纯色另行处理）。
    using namespace lg;
    ShaderParams p;
    switch (which) {
    case 1: return lg::WorkspaceBackdrop(dark);
    case 2:   // 点阵：高频细节，折射最明显
        p.kind = ShaderKind::DotGrid;
        p.palette = ShaderPalette::Aurora();
        p.scale = 1.4f;
        break;
    case 3:   // 光束
        p.kind = ShaderKind::Rays;
        p.palette = ShaderPalette::Ember();
        p.center = {0.15f, 0.1f};
        break;
    case 4:   // 树苗：失焦的风中小树苗；指针移动才起风、光跟着指针（BackdropPointer）
        return lg::SaplingsBackdrop(dark);
    default:  // 液态金属：铬条纹 + RGB 色散
        p.kind = ShaderKind::LiquidMetal;
        p.palette = ShaderPalette::Of({Color::Hex(0x6366F1, 0.55f)}, Color::Hex(0x0B1020));
        p.shape.repetition = 4.0f;
        p.shape.softness = 0.25f;
        p.shape.shift_red = 0.45f;
        p.shape.shift_blue = 0.45f;
        p.shape.angle = 60.0f;
        break;
    }
    p.time = 7.0f;
    p.intensity = 1.0f;
    return p;
}

lg::Material OpticsMaterial(int which) {
    switch (which) {
    case 1: return lg::Material::Of(lg::MaterialKind::Pulse);
    case 2: return lg::Material::Of(lg::MaterialKind::Studio);
    default: return lg::Material::Of(lg::MaterialKind::Clear);
    }
}

// 平的实色胶囊按钮（滑动确认 mirror 演示的 Snooze：h-24 rounded-full bg-orange-500 text-xl semibold 白字，
// 没有玻璃；按下缩到 0.97，150 ms）。
class FlatPill : public lg::ControlOf<FlatPill> {
public:
    FlatPill(std::wstring_view text, lg::Color color, float w, float h) : text_(text), color_(color), w_(w), h_(h) {}

protected:
    lg::Size Measure(lg::Size available, const lg::Theme&) override {
        run_.Set(text_, 20.0f, 600);
        return {available.w > 1.0f && available.w < 1.0e4f ? std::min(w_, available.w) : w_, h_};
    }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }
    void OnMouseDown(lg::Point, uint32_t) override {
        down_ = true;
        Animate();
    }
    void OnMouseUp(lg::Point, uint32_t) override {
        down_ = false;
        Animate();
    }
    bool OnAnimate(float dt) override {
        const float goal = down_ ? 1.0f : 0.0f;
        t_ = goal > t_ ? std::min(goal, t_ + dt / 0.15f) : std::max(goal, t_ - dt / 0.15f);
        Invalidate();
        return t_ != goal;
    }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }

private:
    void Paint(lg::Painter& painter, const lg::Theme&, bool prepare) {
        const lg::Rect& a = AbsoluteBounds();
        const float k = 1.0f - 0.03f * t_;
        const lg::Rect r = lg::ScaleRect(a, k, k);
        const lg::Point at = run_.CenterIn(a);
        if (prepare) {
            run_.Prepare(painter, at, {1, 1, 1, 1}, color_);
            return;
        }
        painter.FillRoundedRect(r, r.h * 0.5f, color_);
        painter.PushScale({a.x + a.w * 0.5f, a.y + a.h * 0.5f}, k, k);
        run_.Draw(painter, at, {1, 1, 1, 1}, color_);
        painter.PopTransform();
    }
    std::wstring text_;
    lg::Color color_;
    float w_, h_;
    bool down_ = false;
    float t_ = 0.0f;
    lg::TextRun run_;
};

// 闹钟（mirror 演示左边）：闹钟图标 + “Time to wake up”（18px，neutral-600 / 400），下面你自己的时钟
// （text-7xl semibold tracking-tight tabular-nums），每秒读一次。
class AlarmClock : public lg::ControlOf<AlarmClock> {
public:
    void Tick() {
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t buf[8];
        swprintf(buf, 8, L"%02d:%02d", st.wHour, st.wMinute);
        if (time_ != buf) {
            time_ = buf;
            Invalidate();
        }
    }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override {
        Tick();
        a_.Set(L"Time to", 18.0f, 300);
        b_.Set(L"wake up", 18.0f, 500);
        t_.Set(time_, 72.0f, 600);
        return {std::max(20.0f + 8.0f + a_.Size().w + 5.0f + b_.Size().w, t_.Size().w), 28.0f + 4.0f + t_.Size().h};
    }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }

private:
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors p = lg::PageOf(*this, theme);
        const lg::Color soft = p.dark ? lg::Color::Hex(0xA3A3A3) : lg::Color::Hex(0x525252);
        const lg::Color big = p.dark ? lg::Color{1, 1, 1, 1} : lg::Color::Hex(0x171717);
        const lg::Rect& r = AbsoluteBounds();
        t_.Set(time_, 72.0f, 600);
        const float y1 = r.y + (28.0f - a_.Size().h) * 0.5f;
        const lg::Point pa{r.x + 28.0f, y1}, pb{r.x + 28.0f + a_.Size().w + 5.0f, y1};
        const lg::Point pt{r.x, r.y + 32.0f};
        if (prepare) {
            a_.Prepare(painter, pa, soft, p.stage);
            b_.Prepare(painter, pb, soft, p.stage);
            t_.Prepare(painter, pt, big, p.stage);
            return;
        }
        lg::DrawIcon(painter, lg::Icon::Clock01, {r.x, r.y + 4.0f, 20.0f, 20.0f}, soft);
        a_.Draw(painter, pa, soft, p.stage);
        b_.Draw(painter, pb, soft, p.stage);
        t_.Draw(painter, pt, big, p.stage);
    }
    std::wstring time_;
    lg::TextRun a_, b_, t_;
};
// 演示用的轻提示：整窗一个 Toaster（不收拢波纹，点一下出一条）。
lg::Toaster* g_toast = nullptr;
void GalleryToast(std::wstring_view text) {
    if (g_toast) g_toast->Show(text);
}

struct GalleryState {
    lg::GlassHost* host = nullptr;
    int backdrop = 2;   // 0 Stage 1 Metal 2 Mesh 3 Dots 4 Rays 5 Saplings
    lg::Scheme scheme = lg::Scheme::Light;
    std::vector<std::function<void()>> scheme_hooks;   // 切换明暗后要重配颜色的演示
};

void ApplyBackdrop(GalleryState& st) {
    if (st.backdrop == 0) {
        st.host->BackdropColor(st.scheme == lg::Scheme::Dark ? lg::kDarkPage.stage : lg::kLightPage.stage);
    } else {
        st.host->BackdropShader(Backdrop(st.backdrop - 1, st.scheme == lg::Scheme::Dark));
    }
    st.host->BackdropPointer(st.backdrop == 5);
}

// 网站 glass-button-props.tsx：一行一个属性。
void ButtonProps(lg::Window& w, lg::Panel& parent) {
    using namespace lg;
    auto row = [&parent](std::wstring_view prop) -> Row& {
        auto& r = parent.Add<Row>();
        r.Spacing(24.0f).AlignCross(CrossAlign::Center);
        auto& code = r.Add<PageText>(prop, 12.0f, 400, PageText::Tone::Muted, L"Geist Mono");
        code.MinSize(Size{80.0f, 0.0f});
        auto& items = r.Add<Row>();
        items.Spacing(10.0f).AlignCross(CrossAlign::Center);
        return items;
    };
    auto toast = [&w](const wchar_t* t) { return [&w, t] { GalleryToast(t); }; };
    auto& material = row(L"material");
    material.Add<lg::Button>(L"Clear", lg::GlassSize::Large).OnClick(toast(L"Clear"));
    material.Add<lg::Button>(L"Save", lg::GlassSize::Large).Tint(Color::Hex(0x2563EB)).OnClick(toast(L"Save"));
    material.Add<lg::Button>(L"Delete", lg::GlassSize::Large).Tint(Color::Hex(0xE11D48)).OnClick(toast(L"Delete"));
    material.Add<lg::Button>(L"Share", lg::GlassSize::Large).Tint(Color::Hex(0xFFFFFF)).OnClick(toast(L"Share"));
    auto& size = row(L"size");
    size.Add<lg::Button>(L"sm", lg::GlassSize::Small).Tint(Color::Hex(0x059669));
    size.Add<lg::Button>(L"md", lg::GlassSize::Medium).Tint(Color::Hex(0x059669));
    size.Add<lg::Button>(L"lg", lg::GlassSize::Large).Tint(Color::Hex(0x059669));
    size.Add<lg::Button>(L"xl", lg::GlassSize::XLarge).Tint(Color::Hex(0x059669));
    auto& icon = row(L"icon");
    icon.Add<lg::Button>(L"Back", lg::GlassSize::Large).Icon(lg::Icon::ArrowLeft02, false).OnClick(toast(L"Back"));
    icon.Add<lg::Button>(L"Next", lg::GlassSize::Large)
        .Icon(lg::Icon::ArrowRight02)
        .Tint(Color::Hex(0x7C3AED))
        .OnClick(toast(L"Next"));
    icon.Add<lg::Button>(L"", lg::GlassSize::Large).Icon(lg::Icon::Plus).OnClick(toast(L"Add"));
    auto& state = row(L"disabled");
    state.Add<lg::Button>(L"Play", lg::GlassSize::XLarge).Icon(lg::Icon::Play, false).OnClick(toast(L"Play"));
    state.Add<lg::Button>(L"Disabled", lg::GlassSize::Large).Enabled(false);
    // 安静 + 选中：工具条里的一排图标钮，选中的那颗常驻实色玻璃，其余悬停才凝出。
    auto& quiet = row(L"quiet");
    quiet.Spacing(4.0f);
    static std::vector<lg::Button*> tools;
    tools.clear();
    const lg::Icon icons[] = {lg::Icon::Cursor01, lg::Icon::Highlighter, lg::Icon::Pencil, lg::Icon::Text, lg::Icon::Square};
    for (int i = 0; i < 5; ++i) {
        auto& b = quiet.Add<lg::Button>(L"", lg::GlassSize::Medium).Icon(icons[i]).Quiet();
        b.Selected(i == 1, Color::Hex(0xFB923C));
        tools.push_back(&b);
        b.OnClick([i] {
            for (int k = 0; k < static_cast<int>(tools.size()); ++k) tools[k]->Selected(k == i, Color::Hex(0xFB923C));
        });
    }
}

GalleryState st;

// ---------------------------------------------------------------- 外壳：侧栏、顶栏、示例框

lg::Color LineColor(bool dark) {
    return dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.10f} : lg::Color{0.039f, 0.039f, 0.039f, 0.08f};
}

// 侧栏：固定宽，右边一条细线。
class SideBar : public lg::Column {
protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        lg::Column::Draw(painter, theme);
        const lg::Rect& a = AbsoluteBounds();
        painter.FillRect({a.Right() - 1.0f, a.y, 1.0f, a.h}, LineColor(lg::PageOf(*this, theme).dark));
    }
};

// 顶栏：下边一条细线。
class TopBar : public lg::Row {
protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        lg::Row::Draw(painter, theme);
        const lg::Rect& a = AbsoluteBounds();
        painter.FillRect({a.x, a.Bottom() - 1.0f, a.w, 1.0f}, LineColor(lg::PageOf(*this, theme).dark));
    }
};

// 示例框：圆角 20 的细描边，内容居中。
class Frame : public lg::Column {
public:
    Frame() {
        AlignMain(lg::MainAlign::Center).AlignCross(lg::CrossAlign::Center);
        Padding(24.0f, 28.0f);
        Spacing(16.0f);
    }

protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override {
        const lg::Rect& a = AbsoluteBounds();
        painter.StrokeRoundedRect({a.x + 0.5f, a.y + 0.5f, a.w - 1.0f, a.h - 1.0f}, 20.0f,
                                  LineColor(lg::PageOf(*this, theme).dark), 1.0f);
        lg::Column::Draw(painter, theme);
    }
};

// 侧栏的一项：选中 = 前景色 + 淡底；悬停 = 更淡的底。
class NavItem : public lg::ControlOf<NavItem> {
public:
    NavItem(std::wstring_view text, std::function<void()> fn) : text_(text), fn_(std::move(fn)) {}
    void Selected(bool on) {
        if (on == selected_) return;
        selected_ = on;
        Invalidate();
    }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override {
        run_.Set(text_, 14.0f, 400);
        return {run_.Size().w + 24.0f, 32.0f};
    }
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, true); }
    void Draw(lg::Painter& painter, const lg::Theme& theme) override { Paint(painter, theme, false); }
    void OnMouseEnter() override {
        lg::ControlOf<NavItem>::OnMouseEnter();
        hot_ = true;
        Invalidate();
    }
    void OnMouseLeave() override {
        lg::ControlOf<NavItem>::OnMouseLeave();
        hot_ = false;
        Invalidate();
    }
    void OnMouseUp(lg::Point local, uint32_t) override {
        const lg::Rect& a = AbsoluteBounds();
        if (local.x >= 0 && local.y >= 0 && local.x <= a.w && local.y <= a.h && fn_) fn_();
    }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }

private:
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
        const lg::PageColors p = lg::PageOf(*this, theme);
        const lg::Rect& a = AbsoluteBounds();
        run_.Set(text_, 14.0f, selected_ ? 500 : 400);
        const lg::Color ink = selected_ ? p.foreground
                                           : (p.dark ? (hot_ ? lg::Color{1, 1, 1, 1} : lg::Color::Hex(0xA3A3A3))
                                                     : (hot_ ? lg::Color::Hex(0x171717) : lg::Color::Hex(0x525252)));
        const lg::Point at{a.x + 12.0f, a.y + (a.h - run_.Size().h) * 0.5f};
        if (prepare) {
            run_.Prepare(painter, at, ink, p.stage);
            return;
        }
        const float k = selected_ ? 1.0f : (hot_ ? 0.5f : 0.0f);
        if (k > 0.0f) {
            const lg::Color bg = p.dark ? lg::Color{1, 1, 1, 0.09f * k} : lg::Color{0, 0, 0, 0.055f * k};
            painter.FillRoundedRect(a, 8.0f, bg);
        }
        run_.Draw(painter, at, ink, p.stage);
    }
    std::wstring text_;
    std::function<void()> fn_;
    bool selected_ = false, hot_ = false;
    lg::TextRun run_;
};

struct PageEntry {
    std::wstring key;
    lg::Column* page = nullptr;
    NavItem* nav = nullptr;
};

struct Gallery {
    std::vector<PageEntry> pages;
    lg::Scroll* scroll = nullptr;
    lg::Scroll* nav_scroll = nullptr;
    int current = -1;
    void Show(int i) {
        if (i < 0 || i >= static_cast<int>(pages.size()) || i == current) return;
        current = i;
        for (int j = 0; j < static_cast<int>(pages.size()); ++j) {
            pages[j].page->Visible(j == i);
            pages[j].nav->Selected(j == i);
        }
        if (scroll) scroll->ScrollToY(0.0f, false);
        if (nav_scroll) nav_scroll->ScrollIntoView(*pages[i].nav);   // 目录里看不见当前项时滚过去
    }
    void Show(std::wstring_view key) {
        for (int j = 0; j < static_cast<int>(pages.size()); ++j) {
            if (pages[j].key == key) Show(j);
        }
    }
};
Gallery gal;

// 一个示例：小标题 + 一行说明 + 示例框（返回框，演示放进去）。
lg::Column& Ex(lg::Column& page, std::wstring_view title, std::wstring_view caption = {}, float min_h = 0.0f) {
    using namespace lg;
    auto& sec = page.Add<Column>();
    sec.Spacing(6.0f);
    sec.Add<PageText>(title, 16.0f, 600);
    if (!caption.empty()) sec.Add<PageText>(caption, 14.0f, 400, PageText::Tone::Muted);
    auto& frame = sec.Add<Frame>();
    frame.Margin(Thickness{0.0f, 8.0f, 0.0f, 0.0f});
    frame.MinSize(Size{0.0f, min_h > 0.0f ? min_h : 160.0f});   // 小演示也给一样的高度，页面节奏整齐
    return frame;
}

using PageFn = void (*)(lg::Window&, lg::Column&);

// ---------------------------------------------------------------- 各组件页

void PageButton(lg::Window& w, lg::Column& page) {
    using namespace lg;
    auto& f = Ex(page, L"Props", L"Material, size, icon and disabled, one prop per row.");
    auto& props = f.Add<Column>();
    props.Spacing(18.0f).AlignCross(CrossAlign::Start);
    ButtonProps(w, props);
}

void PageActionButton(lg::Window& w, lg::Column& page) {
    using namespace lg;
    auto& action_row = Ex(page, L"Basic", L"Press: the label melts into a spinner, then a check draws in.", 220.0f).Add<Row>();
    action_row.Spacing(28.0f).AlignCross(CrossAlign::Center);
    {
        lg::Window* wp = &w;
        auto& deploy_col = action_row.Add<Column>();
        deploy_col.Spacing(24.0f).AlignCross(CrossAlign::Center);
        auto& deploy = deploy_col.Add<lg::ActionButton>(L"Deploy to production", lg::GlassSize::Large);
        deploy.PendingLabel(L"Deploying")
            .SuccessLabel(L"Deployed")
            .Ink(Color::Hex(0xFFFFFF))
            .Tint(Color::Hex(0x0A6CFF))
            .OnAction([wp](lg::ActionButton::Settle settle) { lg::Later(*wp, 1.4f, [settle]() { settle(true); }); });
        lg::ActionButton* dp = &deploy;
        deploy_col.Add<LinkText>(L"Start over", lg::Icon::RotateCcw, [dp]() { dp->Reset(); });
        action_row.Add<lg::ActionButton>(L"Add to cart")
            .PendingLabel(L"Adding")
            .SuccessLabel(L"Added")
            .Icon(lg::Icon::Plus)
            .Ink(Color::Hex(0xFFFFFF))
            .Tint(Color::Hex(0x2563EB))
            .ResetAfter(2.4f)
            .OnAction([wp](lg::ActionButton::Settle settle) { lg::Later(*wp, 0.9f, [settle]() { settle(true); }); });
        action_row.Add<lg::ActionButton>(L"Send")
            .PendingLabel(L"Sending")
            .ErrorLabel(L"Not sent, retry")
            .Ink(Color::Hex(0xFFFFFF))
            .Tint(Color::Hex(0xE11D48))
            .OnAction([wp](lg::ActionButton::Settle settle) { lg::Later(*wp, 1.0f, [settle]() { settle(false); }); })
            .OnActionError([&w]() { GalleryToast(L"Not sent"); });
    }
}

void PageButtonGroup(lg::Window& w, lg::Column& page) {
    using namespace lg;
    const Color k900 = Color::Hex(0x171717), white{1, 1, 1, 1};
    // glass-button-group-basic：邮件操作。Back 深色玻璃；Archive / Report 常开词；Snooze 清透；More 方形。
    Ex(page, L"Basic", L"Hover a segment: its word slides out of the glass.")
        .Add<lg::ButtonGroup>()
        .Reveal(lg::Icon::ArrowLeft02, L"Back", [&w] { GalleryToast(L"Back"); })
        .BodyTint(k900, white)
        .Split()
        .Reveal(lg::Icon::Archive, L"Archive", [&w] { GalleryToast(L"Archive"); }, true)
        .Reveal(lg::Icon::Flag02, L"Report", [&w] { GalleryToast(L"Report"); }, true)
        .Split()
        .Reveal(lg::Icon::Clock01, L"Snooze", [&w] { GalleryToast(L"Snooze"); })
        .BodyClear()
        .Split()
        .IconItem(lg::Icon::Ellipsis, L"More", [&w] { GalleryToast(L"More"); });
    // glass-button-group-split：拆分按钮与文本项
    auto& split = Ex(page, L"Split button", L"A separator inside one piece of glass.").Add<Row>();
    split.Spacing(16.0f).AlignCross(CrossAlign::Center);
    split.Add<lg::ButtonGroup>()
        .Item(L"Follow", [&w] { GalleryToast(L"Follow"); })
        .Separator()
        .IconItem(lg::Icon::ChevronDown, L"Follow options")
        .BodyTint(Color::Hex(0x2563EB), white)
        .SizeClass(lg::GlassSize::Large);
    split.Add<lg::ButtonGroup>()
        .Text(L"main", lg::Icon::GitBranch)
        .Separator()
        .Item(lg::Icon::Copy, L"Copy", [&w] { GalleryToast(L"Copy"); })
        .BodyTint(k900, white, white, k900)
        .SizeClass(lg::GlassSize::Large);
    auto& sizes = Ex(page, L"Sizes", L"Small, medium and large.").Add<Row>();
    sizes.Spacing(16.0f).AlignCross(CrossAlign::Center);
    for (lg::GlassSize gs : {lg::GlassSize::Small, lg::GlassSize::Medium, lg::GlassSize::Large}) {
        sizes.Add<lg::ButtonGroup>()
            .Item(L"Cut")
            .Item(L"Copy")
            .Item(L"Paste")
            .BodyTint(Color::Hex(0x059669), white)
            .SizeClass(gs);
    }
    Ex(page, L"Vertical", L"Map controls stacked in one column.")
        .Add<lg::ButtonGroup>()
        .IconItem(lg::Icon::Plus, L"Zoom in")
        .IconItem(lg::Icon::Minus, L"Zoom out")
        .Separator()
        .IconItem(lg::Icon::LocateFixed, L"My location")
        .Vertical()
        .SizeClass(lg::GlassSize::Large);
}

void PageInput(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        // 密码与数字：同一颗液滴，换成眼睛 / ▲▼ 步进器。
        auto& vs = Ex(page, L"Password and number", L"The droplet becomes an eye that unmasks, or a stepper: top half up, bottom half down, arrow keys too.").Add<GridStage>();
        vs.Center(0.0f, 200.0f);
        auto& r = vs.Add<Row>();
        r.Spacing(20.0f).AlignCross(CrossAlign::Center);
        auto& pw = r.Add<lg::Input>(L"Password");
        pw.StartIcon(lg::Icon::SquareLock02).Password(true).Width(260.0f);
        pw.Text(L"liquid-glass-26");
        auto& num = r.Add<lg::Input>(L"Copies");
        num.Number(1.0, 99.0, 1.0).Value(2.0).Width(150.0f);
        auto& zoom = r.Add<lg::Input>(L"Zoom");
        zoom.Number(25.0, 400.0, 25.0).Value(125.0).End(L"%").Width(170.0f);
    }
    {
        auto& stage = Ex(page, L"Validation", L"Subscribe while empty or invalid: the field shakes and an error pill rises.").Add<GridStage>();
        stage.Center(0.0f, 384.0f).Shift(-61.0f);   // h-[24rem]；网格以输入框为中心
        auto& form = stage.Add<Row>();
        form.Spacing(8.0f).AlignCross(CrossAlign::Center);
        auto& email = form.Add<lg::Input>(L"you@example.com", lg::InputSize::Large);
        email.Label(L"Email").StartIcon(lg::Icon::Mail01).Clearable(false).Width(325.0f);
        email.Validator([](const std::wstring& v) -> std::wstring {
            if (v.empty()) return L"Enter your email address.";
            const size_t at = v.find(L'@');
            if (at == std::wstring::npos || at == 0 || at + 1 >= v.size() || v.find(L' ') != std::wstring::npos)
                return L"Enter a valid email address.";
            return {};
        });
        email.Under([&stage](const Rect& area, std::vector<lg::GlassOverlay>& out) { stage.Lines(area, out); });
        auto& subscribe = form.Add<lg::Button>(L"Subscribe", lg::GlassSize::Large);
        subscribe.Tint(Color::Hex(0x007AFF));
        lg::Input* ep = &email;
        lg::Button* sp = &subscribe;
        subscribe.OnClick([ep, sp]() {
            if (ep->Check()) sp->Text(L"Subscribed");
        });
        email.OnSubmit([ep, sp]() {
            if (ep->Check()) sp->Text(L"Subscribed");
        });
        email.OnTextChanged([sp](std::wstring_view) { sp->Text(L"Subscribe"); });

        auto& side = Ex(page, L"Variants", L"Clear droplet, start icon, and fixed start / end text.").Add<GridStage>();
        side.Center(0.0f, 384.0f);
        auto& col = side.Add<Column>();
        col.Spacing(20.0f).AlignCross(CrossAlign::Center);
        col.Add<lg::Input>(L"Email").ClearLabel(L"Clear email").Text(L"hollis@example.com");
        col.Add<lg::Input>(L"Search").StartIcon(lg::Icon::Search01);
        auto& site = col.Add<lg::Input>(L"", lg::InputSize::Small);
        site.Start(L"https://").End(L".com").Text(L"example");
        for (size_t i = 0; i < col.ChildCount(); ++i) {
            if (auto* in = dynamic_cast<lg::Input*>(col.ChildAt(i))) {
                in->Under([&side](const Rect& area, std::vector<lg::GlassOverlay>& out) { side.Lines(area, out); });
            }
        }
    }
}

void PageTextarea(lg::Window& w, lg::Column& page) {
    using namespace lg;
    auto& f = Ex(page, L"Basic", L"Grows with its text, counts toward a limit; Ctrl+Enter sends.", 260.0f);
    f.Add<lg::Textarea>(L"Tell us what happened\u2026")
        .Label(L"Feedback")
        .Limit(200)
        .Width(360.0f)
        .OnSubmit([&w]() { GalleryToast(L"Sent"); });
    auto& g = Ex(page, L"No limit", L"Without a limit there is no counter.", 200.0f);
    g.Add<lg::Textarea>(L"Write a note").Width(360.0f);
}

void PageSearch(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        auto& stage = Ex(page, L"Basic", L"Four layers; an empty field buds them out as droplets after 2 s.").Add<GridStage>();
        stage.Center(0.0f, 480.0f);   // h-[30rem]
        auto& search = stage.Add<lg::Search>(L"Search");
        search.Label(L"Search").Width(448.0f).Limit(3);
        auto item = [](const wchar_t* v, const wchar_t* l, const wchar_t* d = L"", std::vector<std::wstring> k = {}) {
            lg::SearchItem it;
            it.keywords = std::move(k);
            it.value = v;
            it.label = l;
            it.description = d;
            return it;
        };
        std::vector<lg::SearchLayer> layers(4);
        layers[0].value = L"apps";
        layers[0].label = L"Apps";
        layers[0].icon = lg::Icon::LayoutGrid;
        layers[0].items = {item(L"calendar", L"Calendar", L"", {L"hijri"}), item(L"maps", L"Maps"), item(L"notes", L"Notes"),
                           item(L"prayer-times", L"Prayer times", L"", {L"salah", L"adhan"}), item(L"qibla", L"Qibla", L"", {L"compass", L"kaaba"}), item(L"quran", L"Quran", L"", {L"mushaf"})};
        layers[1].value = L"files";
        layers[1].label = L"Files";
        layers[1].icon = lg::Icon::Folder01;
        lg::Window* wp = &w;
        layers[1].search = [wp, item](const std::wstring& query, std::function<void(std::vector<lg::SearchItem>)> reply) {
            // 500 ms 后才回答的“远端”：文件名包含输入的那些
            lg::Later(*wp, 0.5f, [query, reply, item]() {
                static const wchar_t* files[] = {L"Friday khutbah notes.md", L"Hajj checklist.pdf", L"Nawawi forty hadith.pdf",
                                                 L"Ramadan plan.md", L"Sirah reading list.md", L"Zakat sheet.xlsx"};
                std::wstring q;
                for (wchar_t c : query) q.push_back(static_cast<wchar_t>(std::towlower(c)));
                std::vector<lg::SearchItem> out;
                for (const wchar_t* f : files) {
                    std::wstring l = f;
                    for (auto& c : l) c = static_cast<wchar_t>(std::towlower(c));
                    if (l.find(q) != std::wstring::npos) out.push_back(item(f, f, L"Documents"));
                }
                reply(std::move(out));
            });
        };
        layers[2].value = L"people";
        layers[2].label = L"People";
        layers[2].icon = lg::Icon::Users;
        layers[2].items = {item(L"bilal", L"Bilal ibn Rabah", L"The first muezzin"), item(L"muadh", L"Muadh ibn Jabal", L"Teacher of Yemen"),
                           item(L"musab", L"Musab ibn Umayr", L"Envoy to Medina"), item(L"umar", L"Umar ibn al-Khattab", L"Al-Faruq")};
        layers[3].value = L"actions";
        layers[3].label = L"Actions";
        layers[3].icon = lg::Icon::Zap;
        layers[3].items = {item(L"new-note", L"New note", L"", {L"create", L"write"}), item(L"sadaqah", L"Give sadaqah", L"", {L"charity", L"donate"}), item(L"mute", L"Mute for prayer", L"", {L"silence", L"quiet"}),
                           item(L"night", L"Night mode", L"", {L"dark"})};
        search.Layers(std::move(layers));
        search.Under([&stage](const Rect& area, std::vector<lg::GlassOverlay>& out) { stage.Lines(area, out); });
        lg::Search* sp = &search;
        search.OnAction([sp](const lg::SearchItem& it, const lg::SearchLayer&) {
            sp->Placeholder(L"Opened " + it.label + L". Search again");
        });
    }
}

void PageSelect(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // glass-select-basic：列表从整个按钮里鼓出来，颈拉长、断开，选项一个个到；关上倒放。
    auto& grid = Ex(page, L"Basic", L"The list swells out of the whole button; options arrive one by one.").Add<GridStage>();
    grid.Add<lg::Select>(L"Delivery")
        .Placeholder(L"Choose a speed")
        .Option(L"standard", L"Standard")
        .Option(L"express", L"Express")
        .Option(L"same-day", L"Same day")
        .Option(L"pickup", L"Pickup (closed today)", true)
        .Under([&grid](const Rect& area, std::vector<lg::GlassOverlay>& out) { grid.Lines(area, out); })
        .OnValueChange([&w](const std::wstring& v) { GalleryToast(v); });
}

void PageCheckbox(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& basic = Ex(page, L"Basic", L"Press and hold: the glass cap swells over the box.").Add<Column>();
    basic.Spacing(14.0f).AlignCross(CrossAlign::Start);
    basic.Add<lg::Checkbox>(L"Remember this device", true);
    basic.Add<lg::Checkbox>(L"Email me about new components").Description(L"About once a month");
    auto& sizes = Ex(page, L"Sizes and shapes", L"Small, medium, large; square or circle.").Add<Row>();
    sizes.Spacing(28.0f).AlignCross(CrossAlign::Center);
    sizes.Add<lg::Checkbox>(L"Small", true).SizeClass(lg::CheckboxSize::Small);
    sizes.Add<lg::Checkbox>(L"Medium", true);
    sizes.Add<lg::Checkbox>(L"Large", true).SizeClass(lg::CheckboxSize::Large);
    sizes.Add<lg::Checkbox>(L"Circle", false).Circle(true).SizeClass(lg::CheckboxSize::Large);
    auto& off = Ex(page, L"Disabled").Add<Row>();
    off.Spacing(28.0f).AlignCross(CrossAlign::Center);
    off.Add<lg::Checkbox>(L"Checked", true).Enabled(false);
    off.Add<lg::Checkbox>(L"Unchecked", false).Enabled(false);
}

void PageRadio(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Radio Group：一枚玻璃帽在选项之间滑动。
    auto& plan = Ex(page, L"Basic", L"One glass cap slides between the options; arrow keys move it.").Add<lg::RadioGroup>();
    plan.Item(L"Starter", L"1 project, community support")
        .Item(L"Pro", L"Unlimited projects")
        .Item(L"Team", L"Shared workspace, SSO")
        .Selected(1);
    plan.OnChange([&w](int i) { GalleryToast(i == 0 ? L"Starter" : (i == 1 ? L"Pro" : L"Team")); });
    Ex(page, L"Horizontal", L"Compact sizes in a row.")
        .Add<lg::RadioGroup>(std::initializer_list<std::wstring_view>{L"S", L"M", L"L", L"XL"}, 2)
        .Horizontal(true)
        .SizeClass(lg::CheckboxSize::Small);
}

void PageSwitch(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& basic = Ex(page, L"Basic", L"Drag or press: the knob turns into a glass lens.").Add<Column>();
    basic.Spacing(16.0f).AlignCross(CrossAlign::Start);
    basic.Add<lg::Switch>(true, L"Notifications").Description(L"Push and email");
    basic.Add<lg::Switch>(false, L"Airplane mode");
    auto& sizes = Ex(page, L"Sizes").Add<Row>();
    sizes.Spacing(28.0f).AlignCross(CrossAlign::Center);
    sizes.Add<lg::Switch>(true, L"Small").SizeClass(lg::SwitchSize::Small);
    sizes.Add<lg::Switch>(true, L"Medium");
    sizes.Add<lg::Switch>(false, L"Large").SizeClass(lg::SwitchSize::Large);
    auto& off = Ex(page, L"Disabled").Add<Row>();
    off.Spacing(28.0f).AlignCross(CrossAlign::Center);
    off.Add<lg::Switch>(true, L"On").Enabled(false);
    off.Add<lg::Switch>(false, L"Off").Enabled(false);
}

void PageSlider(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& basic = Ex(page, L"Basic", L"The thumb becomes a lens while you drag it.").Add<Column>();
    basic.Spacing(14.0f).MinSize(Size{380.0f, 0.0f});
    basic.Add<lg::Slider>(0.0f, 100.0f, 40.0f).Label(L"Volume").Step(1.0f);
    auto& icons = Ex(page, L"Icons", L"Icons at both ends of the track.").Add<Column>();
    icons.MinSize(Size{380.0f, 0.0f});
    icons.Add<lg::Slider>(0.0f, 100.0f, 40.0f).Label(L"Brightness").Icons(lg::Icon::KitMoon, lg::Icon::KitSun).Step(1.0f);
    auto& sizes = Ex(page, L"Sizes", L"Small, medium, large and extra large.").Add<Column>();
    sizes.Spacing(14.0f).MinSize(Size{380.0f, 0.0f});
    sizes.Add<lg::Slider>(0.0f, 100.0f, 30.0f).Label(L"Small").SizeClass(lg::SliderSize::Small).Step(1.0f);
    sizes.Add<lg::Slider>(0.0f, 100.0f, 50.0f).Label(L"Medium").Step(1.0f);
    sizes.Add<lg::Slider>(0.0f, 100.0f, 70.0f).Label(L"Large").SizeClass(lg::SliderSize::Large).Step(1.0f);
    sizes.Add<lg::Slider>(0.0f, 100.0f, 85.0f).Label(L"Extra large").SizeClass(lg::SliderSize::XLarge).Step(1.0f);
}

void PageInfoBar(lg::Window&, lg::Column& page) {
    using namespace lg;
    // InfoBar：页面里常驻的提示——磨砂面板 + 类型色实色玻璃珠，关上后折叠、不占位置。
    auto& kinds = Ex(page, L"Severities", L"Info, success, warning and error; the bead condenses a moment after the bar opens.").Add<Column>();
    kinds.Spacing(10.0f).MinSize(Size{620.0f, 0.0f});
    auto& a = kinds.Add<lg::InfoBar>(L"Sync is on", L"Changes are saved to the cloud as you work.", InfoSeverity::Info);
    auto& b = kinds.Add<lg::InfoBar>(L"Exported", L"12 sheets were written to Drawings.pdf.", InfoSeverity::Success);
    b.Action(L"Open", [] { GalleryToast(L"Open Drawings.pdf"); });
    auto& c = kinds.Add<lg::InfoBar>(L"Fonts replaced",
                                     L"Two fonts are missing and were replaced with Geist; line breaks may move a little when you print.",
                                     InfoSeverity::Warning);
    auto& d = kinds.Add<lg::InfoBar>(L"Upload failed", L"The server did not answer in time.", InfoSeverity::Error);
    d.Action(L"Retry", [] { GalleryToast(L"Retrying"); });
    auto& again = Ex(page, L"Open and close", L"A closed bar folds away; bring them all back.").Add<Row>();
    lg::InfoBar* bars[4] = {&a, &b, &c, &d};
    again.Add<lg::Button>(L"Show all").OnClick([bars] { for (auto* x : bars) x->Open(true); });
    auto& compact = Ex(page, L"Compact", L"44 high, without a close button.").Add<Column>();
    compact.MinSize(Size{620.0f, 0.0f});
    compact.Add<lg::InfoBar>(L"Read only", L"This file is opened from a shared folder.", InfoSeverity::Info).Compact(true).Closable(false);
}

void PageRangeSlider(lg::Window&, lg::Column& page) {
    using namespace lg;
    // RangeSlider：两颗 Slider 透镜拇指是同一种液体，靠近时融合，重合时合成一颗。
    auto& basic = Ex(page, L"Basic", L"Two thumbs on one track; the one you hold becomes a lens.").Add<Column>();
    basic.Spacing(14.0f).MinSize(Size{380.0f, 0.0f});
    basic.Add<lg::RangeSlider>(0.0f, 100.0f, 24.0f, 72.0f).Label(L"Price").Unit(L" \u20ac");
    auto& fused = Ex(page, L"Fused", L"Equal values melt into one drop; drag either way to pull one out.").Add<Column>();
    fused.Spacing(14.0f).MinSize(Size{380.0f, 0.0f});
    fused.Add<lg::RangeSlider>(0.0f, 100.0f, 50.0f, 50.0f).Label(L"Window");
    fused.Add<lg::RangeSlider>(16.0f, 28.0f, 19.5f, 22.0f).Step(0.5f).Label(L"Comfort").Unit(L" \u00b0C");
    auto& sizes = Ex(page, L"Sizes", L"Small, medium, large and extra large.").Add<Column>();
    sizes.Spacing(14.0f).MinSize(Size{380.0f, 0.0f});
    sizes.Add<lg::RangeSlider>(0.0f, 100.0f, 10.0f, 40.0f).Label(L"Small").SizeClass(lg::SliderSize::Small);
    sizes.Add<lg::RangeSlider>(0.0f, 100.0f, 30.0f, 60.0f).Label(L"Medium");
    sizes.Add<lg::RangeSlider>(0.0f, 100.0f, 45.0f, 80.0f).Label(L"Large").SizeClass(lg::SliderSize::Large);
    sizes.Add<lg::RangeSlider>(0.0f, 100.0f, 20.0f, 90.0f).Label(L"Extra large").SizeClass(lg::SliderSize::XLarge);
}

void PageSplitButton(lg::Window&, lg::Column& page) {
    using namespace lg;
    // SplitButton：主钮胶囊 + 下拉圆珠，中间捏出一道颈；指针下的那一半单独鼓起。
    auto& row = Ex(page, L"Basic", L"Hover each half: only that half swells, the neck holds them together. The bead opens a glass menu.").Add<Row>();
    row.Spacing(20.0f).AlignCross(CrossAlign::Center);
    auto& save = row.Add<lg::SplitButton>(L"Save", lg::Icon::FloppyDisk);
    save.OnClick([] { GalleryToast(L"Saved"); });
    save.AddItem(L"Save as\u2026", [] { GalleryToast(L"Save as\u2026"); });
    save.AddItem(L"Save a copy", [] { GalleryToast(L"Save a copy"); });
    save.AddItem(L"");
    save.AddItem(L"Export as PDF", [] { GalleryToast(L"Export as PDF"); });
    auto& merge = row.Add<lg::SplitButton>(L"Merge", lg::Icon::GitBranch);
    merge.Accent(true).Remember(true).OnClick([] { GalleryToast(L"Merge"); });
    merge.AddItem(L"Merge", [] { GalleryToast(L"Merge"); });
    merge.AddItem(L"Squash and merge", [] { GalleryToast(L"Squash and merge"); });
    merge.AddItem(L"Rebase and merge", [] { GalleryToast(L"Rebase and merge"); });
    auto& more = Ex(page, L"Remember and sizes", L"The picked item becomes the main action; large on the right.").Add<Row>();
    more.Spacing(20.0f).AlignCross(CrossAlign::Center);
    auto& share = more.Add<lg::SplitButton>(L"Share", lg::Icon::Share08);
    share.Remember(true).OnClick([] { GalleryToast(L"Share"); });
    share.AddItem(L"Share", [] { GalleryToast(L"Share"); }, lg::Icon::Share08);
    share.AddItem(L"Email", [] { GalleryToast(L"Email"); }, lg::Icon::Mail01);
    share.AddItem(L"Copy link", [] { GalleryToast(L"Copy link"); }, lg::Icon::Copy);
    auto& print = more.Add<lg::SplitButton>(L"Print", lg::Icon::Printer);
    print.Large(true).OnClick([] { GalleryToast(L"Print"); });
    print.AddItem(L"Print preview", [] { GalleryToast(L"Print preview"); });
    print.AddItem(L"Page setup\u2026", [] { GalleryToast(L"Page setup"); });
    more.Add<lg::SplitButton>(L"Disabled").Enabled(false);
}

void PageRating(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Rating：水位经过一格时凝出一颗琥珀色实色玻璃珠，相邻满珠融出细颈。
    auto& basic = Ex(page, L"Basic", L"Hover to preview; press the current value again to clear it. A full score sends a wave of colour along the drops.").Add<lg::Rating>(3.0f);
    basic.OnChange([](float v) { GalleryToast((L"Rated " + std::to_wstring(static_cast<int>(v))).c_str()); });
    Ex(page, L"Half steps", L"Each drop can be half full.").Add<lg::Rating>(3.5f).AllowHalf(true);
    Ex(page, L"Read only", L"An average of 3.6: the last drop only partly condenses.").Add<lg::Rating>(3.6f).ReadOnly(true);
    auto& sizes = Ex(page, L"Sizes", L"Small, medium and large; ten steps on the last one.").Add<Column>();
    sizes.Spacing(14.0f).AlignCross(CrossAlign::Start);
    sizes.Add<lg::Rating>(2.0f).SizeClass(lg::GlassSize::Small);
    sizes.Add<lg::Rating>(4.0f);
    sizes.Add<lg::Rating>(5.0f).SizeClass(lg::GlassSize::Large);
    sizes.Add<lg::Rating>(7.0f, 10).SizeClass(lg::GlassSize::Small);
}

void PageCalendar(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Calendar：选中的日子是一颗强调色液珠，换日子时被拉成液柱再收过去；区间两端相邻时融成胶囊。
    const DateTime now = DateTime::Now();
    auto& row = Ex(page, L"Single and range", L"Pick a day, or a first and a last day; the drop flows between them.").Add<Row>();
    row.Spacing(24.0f).AlignCross(CrossAlign::Start);
    row.Add<lg::Calendar>().Select(now).OnChange([](DateTime d) {
        GalleryToast((std::to_wstring(d.year) + L"-" + std::to_wstring(d.month) + L"-" + std::to_wstring(d.day)).c_str());
    });
    const long n = lg::Calendar::DayNumber(now);
    row.Add<lg::Calendar>().SelectRange(lg::Calendar::FromDayNumber(n + 3), lg::Calendar::FromDayNumber(n + 9));
    auto& more = Ex(page, L"Chinese, limits and sizes", L"Week starts on Sunday on the small one; days outside the bounds fade.").Add<Row>();
    more.Spacing(24.0f).AlignCross(CrossAlign::Start);
    more.Add<lg::Calendar>().Chinese(true).Select(now).Bounds(lg::Calendar::FromDayNumber(n - 5), lg::Calendar::FromDayNumber(n + 12));
    more.Add<lg::Calendar>().SizeClass(lg::GlassSize::Small).FirstDayOfWeek(0).Select(lg::Calendar::FromDayNumber(n + 1));
}

void PageDatePicker(lg::Window&, lg::Column& page) {
    using namespace lg;
    // DatePicker：磨砂面板从清透胶囊里流出来，里面是月历；选中后沿原路流回胶囊。
    const DateTime now = DateTime::Now();
    const long n = lg::Calendar::DayNumber(now);
    auto& row = Ex(page, L"Single and range", L"The panel pours out of the field; pick a day and it flows back.").Add<Row>();
    row.Spacing(24.0f).AlignCross(CrossAlign::Start);
    row.Add<lg::DatePicker>().Value(now).OnChange([](DateTime d) {
        GalleryToast((std::to_wstring(d.year) + L"-" + std::to_wstring(d.month) + L"-" + std::to_wstring(d.day)).c_str());
    });
    row.Add<lg::DatePicker>().Width(280.0f).Range(lg::Calendar::FromDayNumber(n + 3), lg::Calendar::FromDayNumber(n + 9));
    auto& more = Ex(page, L"Empty, Chinese and bounded", L"A placeholder until a day is chosen; days outside the bounds fade.").Add<Row>();
    more.Spacing(24.0f).AlignCross(CrossAlign::Start);
    more.Add<lg::DatePicker>();
    more.Add<lg::DatePicker>().Chinese(true).Bounds(lg::Calendar::FromDayNumber(n - 5), lg::Calendar::FromDayNumber(n + 20));
}

void PageTeachingTip(lg::Window&, lg::Column& page) {
    using namespace lg;
    // TeachingTip：目标边上凝出一颗强调色小珠，磨砂面板从珠子里流出来；下一步时整滴液体流到新目标。
    auto& f = Ex(page, L"Guided tour", L"Start the tour: Next flows the tip to the following button; Esc or the cross closes it.").Add<Column>();
    f.Spacing(22.0f).AlignCross(CrossAlign::Center).MinSize(Size{640.0f, 330.0f});
    auto& start = f.Add<lg::Button>(L"Start tour");
    start.Tint(Color::Hex(0x2563EB));
    auto& bar = f.Add<Row>();
    bar.Spacing(14.0f);
    lg::Button* targets[3] = {&bar.Add<lg::Button>(L"New file"), &bar.Add<lg::Button>(L"Share"), &bar.Add<lg::Button>(L"Export")};
    auto& tip = f.Add<lg::TeachingTip>();
    struct Tour {
        lg::TeachingTip* tip;
        lg::Button* targets[3];
        int step = 0;
    };
    auto tour = std::make_shared<Tour>(Tour{&tip, {targets[0], targets[1], targets[2]}});
    static const wchar_t* titles[] = {L"Start something new", L"Work together", L"Take it with you"};
    static const wchar_t* texts[] = {
        L"Create a blank document or pick a template. Everything you make is saved as you go.",
        L"Invite people by name or send a link. They see your changes the moment you make them.",
        L"Export to PDF, images or Markdown, with the same layout you see on screen."};
    static const lg::Icon icons[] = {lg::Icon::KitSparkle, lg::Icon::Users, lg::Icon::Download01};
    auto show = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weak = show;
    *show = [tour, weak](int i) {
        auto self = weak.lock();
        if (!self) return;
        tour->step = i;
        lg::TeachingTip& t = *tour->tip;
        t.Target(*tour->targets[i]).Icon(icons[i]).Title(titles[i]).Text(texts[i]).Step(i, 3);
        if (i < 2) t.Action(L"Next", [self, i]() { (*self)(i + 1); });
        else t.Action(L"Done", [tour]() { tour->tip->Close(); GalleryToast(L"Tour finished"); });
        if (i > 0) t.Secondary(L"Back", [self, i]() { (*self)(i - 1); });
        else t.Secondary(L"Skip", [tour]() { tour->tip->Close(); });
        t.Open();
    };
    start.OnClick([show]() { (*show)(0); });
    auto& g = Ex(page, L"Single hint", L"A tip with no buttons that closes when you click anywhere else.").Add<Row>();
    g.Spacing(16.0f).AlignCross(CrossAlign::Center).MinSize(Size{640.0f, 220.0f});
    auto& hint = g.Add<lg::Button>(L"What is this?");
    auto& one = g.Add<lg::TeachingTip>();
    one.Target(hint).Side(lg::TipSide::Right).Width(260.0f).LightDismiss(true).ShowClose(false)
        .AccentColor(Color::Hex(0x059669)).Icon(lg::Icon::KitSparkle).Title(L"Liquid hints")
        .Text(L"The pointer is not drawn: it is the neck of liquid joining the tip to its bead.");
    lg::TeachingTip* op = &one;
    hint.OnClick([op]() {
        if (op->IsOpen()) op->Close();
        else op->Open();
    });
}

void PageAutoSuggest(lg::Window&, lg::Column& page) {
    using namespace lg;
    // AutoSuggestBox：打字时磨砂候选面板从输入框下唇涌出，高亮药丸沿行流动，选中后流回。
    auto& f = Ex(page, L"Cities", L"Type a few letters: the matching part is bold; arrows move the highlight, Enter picks.").Add<Row>();
    f.Spacing(24.0f).AlignCross(CrossAlign::Start).MinSize(Size{640.0f, 300.0f});
    auto& box = f.Add<lg::AutoSuggestBox>(L"Search a city");
    box.Suggestions({
        {L"Amsterdam", L"Netherlands"}, {L"Antwerp", L"Belgium"},
        {L"Athens", L"Greece"},         {L"Barcelona", L"Spain"},
        {L"Berlin", L"Germany"},        {L"Copenhagen", L"Denmark"},
        {L"Lisbon", L"Portugal"},       {L"London", L"United Kingdom"},
        {L"Los Angeles", L"United States"}, {L"Madrid", L"Spain"},
        {L"New Amsterdam", L"Guyana"},  {L"Paris", L"France"},
        {L"Rotterdam", L"Netherlands"}, {L"San Francisco", L"United States"},
        {L"Tokyo", L"Japan"},           {L"Utrecht", L"Netherlands"}});
    box.EmptyText(L"No city matches");
    box.Width(300.0f);
    auto& status = f.Add<LiveText>(260.0f);
    status.SetText(L"Nothing picked yet");
    LiveText* sp = &status;
    box.OnPick([sp](const lg::Suggestion& s) { sp->SetText(L"Picked  \u00B7  " + s.text + L", " + s.detail); });
    box.OnQuery([sp](const std::wstring& q) { sp->SetText(L"Searched  \u00B7  " + q); });
    auto& g = Ex(page, L"Show all on focus", L"MinChars(0): the list pours out as soon as the field has focus.").Add<Row>();
    g.MinSize(Size{640.0f, 300.0f});
    auto& fruit = g.Add<lg::AutoSuggestBox>(L"Pick a fruit", InputSize::Large);
    fruit.Items({L"Apple", L"Apricot", L"Banana", L"Blueberry", L"Cherry", L"Dragon fruit", L"Grape", L"Kiwi"});
    fruit.MinChars(0).MaxResults(5);
    fruit.Width(320.0f);
}

void PageGauge(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Gauge：环形凹槽里的强调色液体，前头领先、主体跟着，前头一颗实色玻璃珠；读数跟着液体滚动。
    auto& t = Ex(page, L"Thermostat", L"Drag around the ring, or focus it and use the arrow keys, Page Up/Down, Home and End.").Add<Row>();
    t.Spacing(28.0f).AlignCross(CrossAlign::Center);
    auto& th = t.Add<lg::Gauge>();
    th.Diameter(220.0f).Thickness(16.0f).Range(10.0, 30.0).Step(0.5).Decimals(1).Unit(L"\u00B0C").Label(L"Living room")
        .AccentColor(Color::Hex(0xF97316)).Interactive(true).Value(21.5);
    auto& status = t.Add<LiveText>(220.0f);
    status.SetText(L"Set to 21.5 \u00B0C");
    LiveText* sp = &status;
    th.OnChange([sp](double v) {
        wchar_t b[48];
        std::swprintf(b, 48, L"Set to %.1f \u00B0C", v);
        sp->SetText(b);
    });
    auto& f = Ex(page, L"Meters", L"Random load pours the liquid; it turns amber, then red, as it crosses each zone.").Add<Column>();
    f.Spacing(18.0f).AlignCross(CrossAlign::Center);
    auto& row = f.Add<Row>();
    row.Spacing(36.0f).AlignCross(CrossAlign::End);
    auto& cpu = row.Add<lg::Gauge>();
    cpu.Unit(L"%").Label(L"CPU").Value(42.0);
    cpu.Zones({{0.0, Color::Hex(0x10B981)}, {60.0, Color::Hex(0xF59E0B)}, {85.0, Color::Hex(0xEF4444)}});
    auto& mem = row.Add<lg::Gauge>();
    mem.Diameter(160.0f).Thickness(12.0f).Range(0.0, 32.0).Decimals(1).Unit(L"GB").Label(L"Memory").Value(11.6);
    auto& bat = row.Add<lg::Gauge>();
    bat.Diameter(132.0f).Thickness(10.0f).Unit(L"%").AccentColor(Color::Hex(0x059669)).Value(76.0);
    lg::Gauge* cp = &cpu;
    lg::Gauge* mp = &mem;
    f.Add<lg::Button>(L"Random load").Tint(Color::Hex(0x2563EB)).OnClick([cp, mp]() {
        static unsigned seed = 7u;
        auto next = [] { seed = seed * 1103515245u + 12345u; return static_cast<double>((seed >> 16) % 1000u) / 1000.0; };
        cp->Value(5.0 + next() * 93.0);
        mp->Value(4.0 + next() * 26.0);
    });
}

void PageTimeline(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Timeline：竖凹槽里的强调色液体流到当前节点；可选择时选中的玻璃药丸沿行流动。
    auto& row = Ex(page, L"Order and activity", L"Advance pours the liquid down to the next stop. Click an event, or focus it and use the arrow keys.").Add<Row>();
    row.Spacing(40.0f).AlignCross(CrossAlign::Start);
    auto& left = row.Add<Column>();
    left.Spacing(14.0f);
    auto& order = left.Add<lg::Timeline>();
    order.Width(380.0f);
    order.Add(L"Order placed", L"Dec 1, 09:12", L"Paid with Visa ending 4242");
    order.Add(L"Packed", L"Dec 1, 15:40", L"Amsterdam warehouse");
    order.Add(L"Shipped", L"Dec 2, 08:05", L"PostNL 3S4419027");
    order.Add(L"Out for delivery", L"Dec 3", L"Expected 10:00 - 12:00");
    order.Add(L"Delivered", L"", L"Leave at the front door");
    order.Current(2);
    auto& btns = left.Add<Row>();
    btns.Spacing(10.0f);
    lg::Timeline* op = &order;
    btns.Add<lg::Button>(L"Back").OnClick([op]() { op->Retreat(); });
    btns.Add<lg::Button>(L"Advance").Tint(Color::Hex(0x2563EB)).OnClick([op]() { op->Advance(); });

    auto& right = row.Add<Column>();
    right.Spacing(14.0f);
    auto& log = right.Add<lg::Timeline>();
    log.Width(380.0f).Selectable(true).AccentColor(Color::Hex(0x7C3AED));
    log.Add(L"Repository created", L"09:02", L"jimmgreen/LiquidGlassUI");
    log.Add(L"Build passed", L"09:20", L"617 checks, 0 failures", Color::Hex(0x10B981));
    log.Add(L"Deploy failed", L"10:47", L"Health check timed out", Color::Hex(0xEF4444));
    log.Add(L"Hotfix merged", L"11:05", L"Raise the probe timeout to 30 s");
    log.Add(L"Deployed v0.6", L"11:31", L"Rolled out to 100%", Color::Hex(0x10B981));
    log.Add(L"Release notes", L"", L"Drafting");
    log.Current(5);
    auto& detail = right.Add<LiveText>(380.0f);
    detail.SetText(L"Nothing selected");
    LiveText* dp = &detail;
    lg::Timeline* lp = &log;
    log.OnSelect([dp, lp](int i) {
        static const wchar_t* names[] = {L"Repository created", L"Build passed", L"Deploy failed", L"Hotfix merged",
                                         L"Deployed v0.6", L"Release notes"};
        (void)lp;
        dp->SetText(std::wstring(L"Selected: ") + names[i]);
    });
}

void PageChart(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Chart：Area 平滑曲线 + 渐隐液面、玻璃珠沿曲线滑；Bars 玻璃管里升起的液柱。换数据时液体一波一波流过去。
    auto& sec = Ex(page, L"Traffic and builds", L"Hover or click a point; focus a chart and use the arrow keys. Shuffle pours in new data.").Add<Column>();
    sec.Spacing(16.0f);
    auto& row = sec.Add<Row>();
    row.Spacing(32.0f).AlignCross(CrossAlign::Start);
    static unsigned seed = 11u;
    auto next = [] { seed = seed * 1103515245u + 12345u; return static_cast<double>((seed >> 16) % 1000u) / 1000.0; };

    auto& left = row.Add<Column>();
    left.Spacing(10.0f);
    auto& area = left.Add<lg::Chart>();
    area.Width(400.0f).Height(210.0f).Unit(L"visits");
    area.Labels({L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"});
    area.Values({820, 932, 901, 1134, 1290, 1330, 1184, 1420, 1602, 1488, 1730, 1904});
    lg::Chart* ap = &area;
    left.Add<Row>().Add<lg::Button>(L"Shuffle").OnClick([ap, next]() {
        std::vector<double> v;
        double x = 600.0 + next() * 600.0;
        for (int i = 0; i < 12; ++i) {
            x = std::max(150.0, x + (next() - 0.42) * 420.0);
            v.push_back(std::round(x));
        }
        ap->Values(std::move(v));
    });

    auto& right = row.Add<Column>();
    right.Spacing(10.0f);
    auto& bars = right.Add<lg::Chart>();
    bars.Kind(ChartKind::Bars).Width(400.0f).Height(210.0f).Unit(L"min").Decimals(0).AccentColor(Color::Hex(0x7C3AED));
    bars.Labels({L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat", L"Sun"});
    bars.Values({42, 58, 37, 71, 64, 18, 9});
    lg::Chart* bp = &bars;
    right.Add<Row>().Add<lg::Button>(L"Shuffle").Tint(Color::Hex(0x7C3AED)).OnClick([bp, next]() {
        std::vector<double> v;
        for (int i = 0; i < 7; ++i) v.push_back(std::round(5.0 + next() * (i < 5 ? 90.0 : 30.0)));
        bp->Values(std::move(v));
    });

    auto& detail = sec.Add<LiveText>(400.0f);
    detail.SetText(L"Nothing selected");
    LiveText* dp = &detail;
    area.OnSelect([dp, ap](int i) {
        static const wchar_t* m[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
        wchar_t b[64];
        std::swprintf(b, 64, L"Traffic: %ls, %.0f visits", m[i], ap->ValueAt(i));
        dp->SetText(b);
    });
    bars.OnSelect([dp, bp](int i) {
        static const wchar_t* d[] = {L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat", L"Sun"};
        wchar_t b[64];
        std::swprintf(b, 64, L"Builds: %ls, %.0f min", d[i], bp->ValueAt(i));
        dp->SetText(b);
    });
}

void PageSlide(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        auto& stage = Ex(page, L"Compact", L"Drag to the end: Sending, then Sent with a ring of colour rippling out; it opens again after 2.6 s.").Add<Column>();
        stage.AlignMain(MainAlign::Center).AlignCross(CrossAlign::Center).MinSize(Size{576.0f, 220.0f});
        lg::Window* wp = &w;
        stage.Add<lg::SlideToConfirm>(L"Send")
            .SizeClass(lg::SlideSize::XLarge)
            .Width(256.0f)
            .PendingLabel(L"Sending")
            .SuccessLabel(L"Sent")
            .ResetAfter(2.6f)
            .OnConfirm([wp](lg::SlideToConfirm::Settle settle) { lg::Later(*wp, 1.4f, [settle]() { settle(true); }); });
    }
    {
        auto& stage = Ex(page, L"Alarm", L"A bare track: the knob only bends the label.").Add<Row>();
        stage.AlignMain(MainAlign::Center).AlignCross(CrossAlign::Center).MinSize(Size{672.0f, 360.0f}).Spacing(96.0f);
        auto& clock = stage.Add<AlarmClock>();
        AlarmClock* cp = &clock;
        lg::Window* wp = &w;
        std::shared_ptr<std::function<void()>> beat = std::make_shared<std::function<void()>>();
        *beat = [cp, wp, beat]() {
            cp->Tick();
            lg::Later(*wp, 1.0f, [beat]() { (*beat)(); });
        };
        (*beat)();
        auto& col = stage.Add<Column>();
        col.Spacing(0.0f)   // 滑动确认上下各带 20 的余量（gap-3 → 20）
            .AlignCross(CrossAlign::Stretch).MinSize(Size{288.0f, 0.0f});
        col.Add<FlatPill>(L"Snooze", Color::Hex(0xF97316), 288.0f, 96.0f);
        col.Add<lg::SlideToConfirm>(L"Slide to stop")
            .SizeClass(lg::SlideSize::XLarge)
            .Width(288.0f)
            .Fill(false)
            .FillColors(Color::Hex(0x171717), Color::Hex(0xFFFFFF))
            .FillColorsDark(Color::Hex(0xFFFFFF), Color::Hex(0x171717))
            .Mark([](lg::Painter& painter, const Rect& box, Color ink) {
                const float s = box.w * 28.0f / 32.0f;   // size-7 rounded-md
                painter.FillRoundedRect(lg::CenterRect(box.x + box.w * 0.5f, box.y + box.h * 0.5f, s * 0.5f, s * 0.5f), s * 6.0f / 28.0f, ink);
            })
            .SuccessLabel(L"Stopped")
            .ResetAfter(2.6f);
    }
}

void PageTimePicker(lg::Window&, lg::Column& page) {
    using namespace lg;
    // TimePicker：表盘上的强调色液珠沿圆周流动；选完小时自动换到分钟盘。
    auto& row = Ex(page, L"Dial", L"Drag around the dial: the drop flows along the ring and stretches when you move fast. Picking the hour turns the face to minutes.", 380.0f).Add<Row>();
    row.Spacing(28.0f).AlignCross(CrossAlign::Start);
    auto& tp = row.Add<lg::TimePicker>(9, 41);
    auto& status = row.Add<LiveText>(200.0f);
    status.SetText(L"9:41 AM");
    auto* sp = &status;
    tp.OnChange([sp](int h, int m) {
        const int h12 = h % 12 == 0 ? 12 : h % 12;
        sp->SetText(std::to_wstring(h12) + (m < 10 ? L":0" : L":") + std::to_wstring(m) + (h >= 12 ? L" PM" : L" AM"));
    });
    auto& more = Ex(page, L"24-hour, five-minute steps", L"Outer ring 0\u201311, inner ring 12\u201323; the drop changes rings on the same spring.", 380.0f).Add<Row>();
    more.Spacing(28.0f).AlignCross(CrossAlign::Start);
    more.Add<lg::TimePicker>(18, 30).HourCycle(24).MinuteStep(5);
    more.Add<lg::TimePicker>(7, 5).AccentColor(Color::Hex(0x17C964)).Enabled(false);
}

void PageDateReel(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        auto& stage = Ex(page, L"Basic", L"Fling a reel; the buttons spin them one after another.").Add<Column>();
        stage.AlignMain(MainAlign::Center).AlignCross(CrossAlign::Center).MinSize(Size{576.0f, 416.0f}).Spacing(20.0f);
        auto& reel = stage.Add<lg::DateReel>();
        reel.MinuteStep(5).DefaultValue(NineAfter(1));
        auto& row = stage.Add<Row>();
        row.Spacing(8.0f).AlignCross(CrossAlign::Center);
        auto& line = stage.Add<LiveText>(480.0f);
        lg::DateReel* rp = &reel;
        LiveText* lp = &line;
        reel.OnValueChange([lp](const lg::DateTime& v) { lp->SetText(LongWhen(v)); });
        row.Add<lg::Button>(L"In an hour", lg::GlassSize::Small).Tint(Color::Hex(0xF97316)).OnClick([rp]() {
            lg::DateTime t = lg::DateTime::Now();
            t.hour = std::min(23, t.hour + 1);
            t.minute = 0;
            rp->Value(t);
        });
        row.Add<lg::Button>(L"Tomorrow, 9:00", lg::GlassSize::Small).OnClick([rp]() { rp->Value(NineAfter(1)); });
        row.Add<lg::Button>(L"Monday, 9:00", lg::GlassSize::Small).Tint(Color::Hex(0x9333EA)).OnClick([rp]() {
            const int wd = WeekdayOf(lg::DateTime::Now());
            const int ahead = (8 - wd) % 7 == 0 ? 7 : (8 - wd) % 7;
            rp->Value(NineAfter(ahead));
        });
    }
}

void PageSteps(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Steps：凹槽里的强调色液体从第一步流到当前步，走过的珠位凝成实色玻璃珠。
    auto& wiz = Ex(page, L"Wizard", L"Next and Back pour the liquid along the groove; reached steps can be clicked. Next on the last step finishes with a wave of colour.").Add<Column>();
    wiz.Spacing(20.0f).AlignCross(CrossAlign::Center);
    auto& steps = wiz.Add<lg::Steps>();
    steps.Width(640.0f).Clickable(true);
    steps.Add(L"Account", L"Name and email");
    steps.Add(L"Workspace", L"Invite your team");
    steps.Add(L"Billing", L"Choose a plan");
    steps.Add(L"Done", L"Start working");
    steps.Current(1);
    steps.OnChange([](int i) { GalleryToast((L"Step " + std::to_wstring(i + 1)).c_str()); });
    auto& nav = wiz.Add<Row>();
    nav.Spacing(10.0f);
    lg::Steps* sp = &steps;
    nav.Add<lg::Button>(L"Back").OnClick([sp]() { sp->Prev(); });
    // 最后一步再点 Next：走完（全部 ✓ + 达成波）
    nav.Add<lg::Button>(L"Next").Tint(Color::Hex(0x2563EB)).OnClick([sp]() {
        if (sp->Finished()) return;
        if (sp->Current() + 1 >= sp->Count()) {
            sp->Finish();
            GalleryToast(L"All steps done");
        } else {
            sp->Next();
        }
    });
    auto& more = Ex(page, L"Compact and tinted", L"Titles only; five steps in emerald, three already behind.").Add<Column>();
    more.Spacing(18.0f).AlignCross(CrossAlign::Start);
    auto& green = more.Add<lg::Steps>();
    green.Width(640.0f).AccentColor(Color::Hex(0x059669));
    for (const wchar_t* t : {L"Cart", L"Address", L"Shipping", L"Payment", L"Review"}) green.Add(t);
    green.Current(3);
}

void PageNavigationView(lg::Window&, lg::Column& page) {
    using namespace lg;
    // NavigationView：左侧一整块磨砂玻璃；选中行下垫一块清透凸起玻璃，左缘一滴强调色液珠前头先走、尾巴后到。
    auto& f = Ex(page, L"Pane", L"Pick a row: the raised glass glides there and the accent drop flows down the edge. The menu button folds the pane to icons.", 500.0f);
    auto& row = f.Add<Row>();
    row.Spacing(24.0f).AlignCross(CrossAlign::Start);
    auto& nav = row.Add<lg::NavigationView>();
    nav.Title(L"Atlas").Height(480.0f);
    nav.Item(lg::Icon::Home01, L"Home");
    nav.Item(lg::Icon::Search01, L"Explore");
    const int inbox = nav.Item(lg::Icon::Mail01, L"Inbox");
    nav.Section(L"Library");
    nav.Item(lg::Icon::Image01, L"Photos");
    nav.Item(lg::Icon::Folder01, L"Projects");
    nav.Item(lg::Icon::Star, L"Favourites");
    nav.Item(lg::Icon::History, L"Recent");
    nav.FooterItem(lg::Icon::Users, L"Account");
    nav.FooterItem(lg::Icon::Settings02, L"Settings");
    nav.SetBadge(inbox, 3);
    auto& status = row.Add<LiveText>(320.0f);
    status.SetText(L"Home  \u00B7  expanded");
    auto* sp = &status;
    auto* np = &nav;
    static const wchar_t* names[] = {L"Home", L"Explore", L"Inbox", L"", L"Photos", L"Projects", L"Favourites", L"Recent", L"Account", L"Settings"};
    auto show = [sp, np] {
        const int i = np->Selected();
        sp->SetText(std::wstring(i >= 0 && i < 10 ? names[i] : L"") + L"  \u00B7  " + (np->IsExpanded() ? L"expanded" : L"collapsed"));
    };
    nav.OnSelect([show](int) { show(); });
    nav.OnToggle([show](bool) { show(); });

    auto& g = Ex(page, L"Rail", L"Collapsed to icons; names come up as tooltips, counts become dots.", 300.0f);
    auto& rail = g.Add<lg::NavigationView>();
    rail.Expanded(false).Height(280.0f);
    rail.Item(lg::Icon::Home01, L"Home");
    const int bell = rail.Item(lg::Icon::Notification01, L"Alerts");
    rail.Item(lg::Icon::Calendar03, L"Calendar");
    rail.Item(lg::Icon::Library, L"Library");
    rail.FooterItem(lg::Icon::Settings02, L"Settings");
    rail.SetBadge(bell, 12);
}

void PageTabs(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& basic = Ex(page, L"Basic", L"Medium and large.").Add<Column>();
    basic.Spacing(16.0f).AlignCross(CrossAlign::Center);
    basic.Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"Day", L"Week", L"Month", L"Year"}, 1);
    basic.Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"List", L"Board", L"Timeline"}, 0)
        .SizeClass(lg::GlassSize::Large);
    // glass-tabs-icons：图标 + 文字，lg
    auto& layout_tabs = Ex(page, L"Icons", L"An icon in front of each label.").Add<lg::Tabs>();
    layout_tabs.Item(L"List", lg::Icon::List).Item(L"Grid", lg::Icon::LayoutGrid).Item(L"Rows", lg::Icon::Rows3);
    layout_tabs.SizeClass(lg::GlassSize::Large).Select(1);
    // glass-tabs-vertical：竖排工具，lg
    auto& tool_tabs = Ex(page, L"Vertical", L"A tool column.").Add<lg::Tabs>();
    tool_tabs.Item(L"Select", lg::Icon::Cursor01).Item(L"Crop", lg::Icon::Crop).Item(L"Type", lg::Icon::Type)
        .Item(L"Layers", lg::Icon::Layers01);
    tool_tabs.Vertical().SizeClass(lg::GlassSize::Large);
}

void PageDropdown(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        auto& over = Ex(page, L"Over the trigger", L"The menu opens centred over its button.").Add<GridStage>();
        over.Center(0.0f, 384.0f).MinSize(Size{576.0f, 384.0f});
        auto toast = [&w](const wchar_t* s) { return [&w, s]() { GalleryToast(s); }; };
        over.Add<lg::DropdownMenu>(L"Options")
            .Size(48.0f, 24.0f, 15.0f, 500)
            .Chevron()
            .Over(lg::PopupOver::Center)
            .Item(L"Rename", lg::Icon::Pencil, toast(L"Rename"))
            .Item(L"Duplicate", lg::Icon::Copy, toast(L"Duplicate"))
            .Item(L"Share", lg::Icon::Share08, toast(L"Share"))
            .Separator()
            .Item(L"Delete", lg::Icon::Delete02, toast(L"Delete"), true)
            .Under([&over](const Rect& area, std::vector<lg::GlassOverlay>& out) { over.Lines(area, out); });
        auto& stretch = Ex(page, L"Stretch", L"The menu stretches down out of the trigger.").Add<GridStage>();
        stretch.Center(0.0f, 384.0f).MinSize(Size{576.0f, 384.0f});
        stretch.Add<lg::DropdownMenu>(L"Actions")
            .Chevron()
            .Item(L"Rename", lg::Icon::Pencil, toast(L"Rename"))
            .Item(L"Duplicate", lg::Icon::Copy, toast(L"Duplicate"))
            .Item(L"Share", lg::Icon::Share08, toast(L"Share"))
            .Separator()
            .Item(L"Delete", lg::Icon::Delete02, toast(L"Delete"), true)
            .Under([&stretch](const Rect& area, std::vector<lg::GlassOverlay>& out) { stretch.Lines(area, out); });
    }
}

void PageMenu(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        auto toast = [&w](const wchar_t* s) { return [&w, s]() { GalleryToast(s); }; };
        auto& basic = Ex(page, L"Basic", L"The button\u2019s glass grows into the menu.").Add<GridStage>();
        basic.Center(0.0f, 384.0f).MinSize(Size{576.0f, 384.0f});
        basic.Add<lg::Menu>(L"", lg::Icon::Ellipsis)
            .AlignStart(false)
            .Item(L"Save to library", lg::Icon::Heart, toast(L"Saved"))
            .Item(L"Share", lg::Icon::Share08, toast(L"Share"))
            .Item(L"Download", lg::Icon::Download01, toast(L"Download"))
            .Item(L"Move to archive", lg::Icon::Archive, toast(L"Archived"))
            .Separator()
            .Item(L"Delete", lg::Icon::Delete02, toast(L"Delete"), true)
            .Under([&basic](const Rect& area, std::vector<lg::GlassOverlay>& out) { basic.Lines(area, out); });
        auto& options = Ex(page, L"Options", L"Labels, check items, radio items and shortcuts.").Add<GridStage>();
        options.Center(0.0f, 384.0f).MinSize(Size{576.0f, 384.0f});
        options.Add<lg::Menu>(L"View", lg::Icon::SlidersHorizontal)
            .AlignStart(false)
            .MinWidth(224.0f)
            .Label(L"Show")
            .CheckItem(L"Sidebar", true)
            .CheckItem(L"Preview", false)
            .Separator()
            .Label(L"Sort by")
            .RadioItem(1, L"Name", true, toast(L"Name"))
            .RadioItem(1, L"Date modified", false, toast(L"Date modified"))
            .RadioItem(1, L"Size", false, toast(L"Size"))
            .Separator()
            .Item(L"Refresh", lg::Icon::None, toast(L"Refresh"), false, L"Ctrl+R")
            .Under([&options](const Rect& area, std::vector<lg::GlassOverlay>& out) { options.Lines(area, out); });
        auto& subs = Ex(page, L"Submenus", L"A row flows out into its own card; \u2192 opens it, \u2190 closes it.").Add<GridStage>();
        subs.Center(0.0f, 420.0f).MinSize(Size{576.0f, 420.0f});
        subs.Add<lg::Menu>(L"File", lg::Icon::Folder01)
            .Item(L"New file", lg::Icon::FileEdit, toast(L"New file"), false, L"Ctrl+N")
            .Item(L"Duplicate", lg::Icon::Copy, toast(L"Duplicate"))
            .Sub(L"Share", lg::Icon::Share08)
                .Item(L"Copy link", lg::Icon::Copy, toast(L"Link copied"))
                .Item(L"Email", lg::Icon::None, toast(L"Email"))
                .Item(L"Messages", lg::Icon::None, toast(L"Messages"))
            .EndSub()
            .Sub(L"Move to", lg::Icon::FolderInput)
                .Label(L"Recent")
                .Item(L"Projects", lg::Icon::Folder01, toast(L"Moved to Projects"))
                .Item(L"Archive", lg::Icon::Archive, toast(L"Moved to Archive"))
                .Item(L"Shared", lg::Icon::Folder01, toast(L"Shared")).Disabled()
            .EndSub()
            .Separator()
            .Item(L"Print", lg::Icon::None, toast(L"Print"), false, L"Ctrl+P").Disabled()
            .Item(L"Delete", lg::Icon::Delete02, toast(L"Delete"), true)
            .Under([&subs](const Rect& area, std::vector<lg::GlassOverlay>& out) { subs.Lines(area, out); });
        auto& sides = Ex(page, L"Side and align", L"Put the menu on any side; it flips when there is no room.").Add<GridStage>();
        sides.Center(0.0f, 384.0f).MinSize(Size{576.0f, 384.0f});
        auto& row = sides.Add<Row>();
        row.Spacing(16.0f).AlignCross(CrossAlign::Center);
        const struct { const wchar_t* name; lg::PopupSide side; lg::PopupAlign align; } kSides[] = {
            {L"Top", lg::PopupSide::Top, lg::PopupAlign::Center},
            {L"Right", lg::PopupSide::Right, lg::PopupAlign::Start},
            {L"Left", lg::PopupSide::Left, lg::PopupAlign::End},
            {L"Bottom end", lg::PopupSide::Bottom, lg::PopupAlign::End},
        };
        for (const auto& sd : kSides) {
            row.Add<lg::Menu>(sd.name)
                .Side(sd.side)
                .Align(sd.align)
                .Item(L"Copy", lg::Icon::Copy, toast(L"Copy"))
                .Item(L"Duplicate", lg::Icon::Layers01, toast(L"Duplicate"))
                .Item(L"Archive", lg::Icon::Archive, toast(L"Archive"))
                .Under([&sides](const Rect& area, std::vector<lg::GlassOverlay>& out) { sides.Lines(area, out); });
        }
    }
}

void PagePopover(lg::Window& w, lg::Column& page) {
    using namespace lg;
    auto& pop_stage = Ex(page, L"Basic", L"Pick a reminder; the choice becomes the button\u2019s label.").Add<GridStage>();
    pop_stage.Center(0.0f, 480.0f);   // h-[30rem]
    {
        auto& pop = pop_stage.Add<lg::Popover>(L"Remind me", lg::Icon::AlarmClock);
        lg::Popover* pp = &pop;
        auto pick = [&w, pp](const wchar_t* s) {
            return [&w, pp, s]() {
                pp->Text(s);
                GalleryToast(s);
            };
        };
        pop.Title(L"Remind me")
            .Description(L"We will send one notification, then leave you alone.")
            .Close(L"In an hour", lg::Icon::AlarmClock, pick(L"In an hour"))
            .Close(L"Tonight at 8", lg::Icon::Moon, pick(L"Tonight at 8"))
            .Close(L"Tomorrow morning", lg::Icon::Sunrise, pick(L"Tomorrow morning"))
            .Under([&pop_stage](const Rect& area, std::vector<lg::GlassOverlay>& out) { pop_stage.Lines(area, out); });
    }
}

void PageDropZone(lg::Window&, lg::Column& page) {
    using namespace lg;
    // DropZone：浅凹的玻璃盆；拖进来时液体从盆底涌上来，放下时涌满再退，珠子凝成对勾。
    {
        auto& f = Ex(page, L"Upload", L"Drag files in from Explorer, or click the box to browse. Only PDF, PNG and JPG are taken; try a .txt. Taking files sends a wave of colour up the box.").Add<Column>();
        f.Spacing(14.0f).AlignCross(CrossAlign::Center);
        auto& zone = f.Add<lg::DropZone>();
        zone.Accept(L"pdf, png, jpg").Width(520.0f).Height(220.0f);
        auto& status = f.Add<LiveText>(520.0f);
        status.SetText(L"No files yet");
        LiveText* sp = &status;
        zone.OnDrop([sp](const std::vector<std::wstring>& paths) {
            std::wstring s = L"Added: ";
            for (size_t i = 0; i < paths.size(); ++i) {
                const size_t k = paths[i].find_last_of(L"\\/");
                s += (i ? L", " : L"") + (k == std::wstring::npos ? paths[i] : paths[i].substr(k + 1));
            }
            sp->SetText(s);
        });
        zone.OnReject([](const std::vector<std::wstring>&) { GalleryToast(L"Only PDF, PNG or JPG"); });
        // 不拖文件也能看：直接交一个假路径给拖放区（与松手同一条路径）
        lg::DropZone* zp = &zone;
        f.Add<lg::Button>(L"Simulate a drop", lg::GlassSize::Small).OnClick([zp]() { zp->Deliver({L"C:\\Docs\\Quarterly report.pdf"}); });
    }
    {
        auto& row = Ex(page, L"Compact", L"Shorter boxes with their own colour; the avatar box takes one image at a time.").Add<Row>();
        row.Spacing(24.0f).AlignCross(CrossAlign::Center);
        row.Add<lg::DropZone>().Title(L"Avatar").Accept(L"png, jpg").Multiple(false).Width(280.0f).Height(150.0f)
            .AccentColor(Color::Hex(0x7C3AED)).OnDrop([](const std::vector<std::wstring>&) { GalleryToast(L"Avatar updated"); });
        row.Add<lg::DropZone>().Title(L"Import CSV").Accept(L"csv").Width(280.0f).Height(150.0f)
            .AccentColor(Color::Hex(0x059669)).OnDrop([](const std::vector<std::wstring>&) { GalleryToast(L"Rows imported"); });
    }
}

void PageKbd(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Kbd：一排立起来的小玻璃键；按下绑定的快捷键时，键帽按先后顺序依次沉下去再弹起。
    {
        auto& f = Ex(page, L"Shortcuts", L"Press Ctrl+K, Ctrl+Shift+P or Ctrl+B on your keyboard: the matching keys go down in the order you pressed them.");
        auto& list = f.Add<Column>();
        list.Spacing(14.0f).AlignCross(CrossAlign::Stretch).MinSize(Size{440.0f, 0.0f});
        lg::Window* wp = &w;
        auto row = [&list](const wchar_t* label, const wchar_t* chord) -> lg::Kbd& {
            auto& r = list.Add<Row>();
            r.AlignCross(CrossAlign::Center);
            r.Add<PageText>(label, 14.0f, 400);
            r.Add<Spacer>().Grow(1.0f);
            return r.Add<lg::Kbd>(chord);
        };
        row(L"Command palette", L"Ctrl+K").Bind(*wp, [] { GalleryToast(L"Command palette"); });
        row(L"Show all commands", L"Ctrl+Shift+P").Bind(*wp, [] { GalleryToast(L"All commands"); });
        row(L"Toggle sidebar", L"Ctrl+B").Bind(*wp, [] { GalleryToast(L"Sidebar toggled"); });
        row(L"Comment line", L"Ctrl+K Ctrl+C");
        row(L"Move line up", L"Alt+Up");
    }
    {
        lg::Window* wp = &w;
        auto& f = Ex(page, L"In a sentence", L"Small caps sit on the text line; Play presses every key on this card.");
        auto& col = f.Add<Column>();
        col.Spacing(22.0f).AlignCross(CrossAlign::Center);
        auto& line = col.Add<Row>();
        line.Spacing(8.0f).AlignCross(CrossAlign::Center);
        std::vector<lg::Kbd*> caps;
        line.Add<PageText>(L"Press", 14.0f, 400);
        caps.push_back(&line.Add<lg::Kbd>(L"Ctrl+K").Small(true));
        line.Add<PageText>(L"to search, or", 14.0f, 400);
        caps.push_back(&line.Add<lg::Kbd>(L"Esc").Small(true));
        line.Add<PageText>(L"to close.", 14.0f, 400);
        auto& keys = col.Add<Row>();
        keys.Spacing(12.0f).AlignCross(CrossAlign::Center);
        for (const wchar_t* k : {L"Up", L"Down", L"Left", L"Right", L"Enter", L"Tab"}) caps.push_back(&keys.Add<lg::Kbd>(k));
        caps.push_back(&keys.Add<lg::Kbd>(L"Ctrl+Z").AccentColor(Color::Hex(0x7C3AED)));
        col.Add<lg::Button>(L"Play").Icon(lg::Icon::Play, false).OnClick([caps, wp]() {
            for (size_t i = 0; i < caps.size(); ++i) {
                lg::Kbd* k = caps[i];
                lg::Later(*wp, 0.06f * static_cast<float>(i), [k]() { k->Tap(); });
            }
        });
    }
}

void PageFlyout(lg::Window& w, lg::Column& page) {
    using namespace lg;
    (void)w;
    // Flyout：一块磨砂玻璃从触发按钮里流出来，里面放任意控件；点外面、Esc、再点按钮都会流回去。
    {
        auto& stage = Ex(page, L"Share", L"Real controls in the pane: pick access, copy the link. Esc, a click outside or the button again closes it.").Add<GridStage>();
        stage.Center(0.0f, 420.0f);
        auto& fly = stage.Add<lg::Flyout>(L"Share");
        fly.Trigger().Icon(lg::Icon::Share08, false);
        fly.Title(L"Share \u201cSpring launch\u201d").Width(340.0f);
        auto& c = fly.Content();
        auto& link = c.Add<lg::Input>(L"Link");
        link.Text(std::wstring_view(L"lumen.app/b/spring-launch"));
        link.ReadOnly(true);
        auto& access = c.Add<lg::RadioGroup>();
        access.Item(L"Can view").Item(L"Can comment").Item(L"Can edit").Selected(0);
        auto& actions = c.Add<Row>();
        actions.Spacing(10.0f);
        lg::Flyout* fp = &fly;
        actions.Add<lg::Button>(L"Done").Grow().OnClick([fp]() { fp->Close(); });
        actions.Add<lg::Button>(L"Copy link").Tint(tokens::kAccent).Grow().OnClick([fp]() {
            fp->Close();
            GalleryToast(L"Link copied");
        });
    }
    {
        auto& stage = Ex(page, L"From an icon", L"A round trigger; the pane flows out of the circle and keeps the page undimmed.").Add<GridStage>();
        stage.Center(0.0f, 380.0f);
        auto& fly = stage.Add<lg::Flyout>();
        fly.Trigger().Text(L"").Icon(lg::Icon::FilterHorizontal);
        fly.Title(L"Filter").Width(300.0f);
        auto& c = fly.Content();
        c.Add<lg::Slider>(0.0f, 500.0f, 180.0f).Label(L"Max price").Step(10.0f);
        auto& size = c.Add<lg::RadioGroup>(std::initializer_list<std::wstring_view>{L"S", L"M", L"L", L"XL"}, 1);
        size.Horizontal(true);
        lg::Flyout* fp = &fly;
        c.Add<lg::Button>(L"Apply").Tint(tokens::kAccent).OnClick([fp]() {
            fp->Close();
            GalleryToast(L"Filter applied");
        });
    }
}

void PageDialog(lg::Window& w, lg::Column& page) {
    using namespace lg;
    (void)w;
    {
        auto& basic = Ex(page, L"Form", L"Rename the board; Enter saves.").Add<GridStage>();
        basic.Center(0.0f, 352.0f).MinSize(Size{576.0f, 352.0f});   // h-[22rem]
        auto& rename = basic.Add<lg::Dialog>();
        auto& open_rename = basic.Add<lg::Button>(L"Spring launch", lg::GlassSize::Large);
        lg::Dialog* rp = &rename;
        lg::Button* np = &open_rename;
        open_rename.Icon(lg::Icon::Pencil, false).OnClick([rp]() { rp->Open(); });
        // 表单：框里是当前名字，Save / Enter 改掉按钮上的名字（去掉首尾空白，空的不关）。
        rename.Title(L"Rename Board")
            .Description(L"Everyone on the team will see the new name.")
            .Field(L"Spring launch", {}, [np](const std::wstring& name) { np->Text(name); })
            .Action(L"Cancel")
            .Action(L"Save", lg::DialogAction::Solid);

        auto& alert = Ex(page, L"Alert", L"Asks before it acts; an outside press does not close it.").Add<GridStage>();
        alert.Center(0.0f, 352.0f).MinSize(Size{576.0f, 352.0f});
        auto& ask = alert.Add<lg::Dialog>();
        auto& trash = alert.Add<lg::Button>(L"Empty Trash", lg::GlassSize::Large);
        lg::Dialog* ap = &ask;
        lg::Button* tp = &trash;
        // createConfirm：Ask 打开对话框，只有 Empty Trash（Confirms）关上时回答 true；
        // 勾上 "Don't ask again" 并确认后，下次按直接清空不再问。
        struct TrashDemo {
            bool emptied = false, asking = true;
        };
        auto td = std::make_shared<TrashDemo>();
        trash.Icon(lg::Icon::Delete02, false).OnClick([ap, tp, td]() {
            if (td->emptied) {
                td->emptied = false;
                tp->Text(L"Empty Trash").Icon(lg::Icon::Delete02, false);
                return;
            }
            auto done = [tp, td]() {
                td->emptied = true;
                tp->Text(L"Put them back").Icon(lg::Icon::RotateCcw, false);
            };
            if (!td->asking) {
                done();
                return;
            }
            ap->Ask([ap, td, done](bool yes) {
                if (!yes) return;
                done();
                if (ap->Checked()) td->asking = false;
            });
        });
        ask.Alert(true)
            .Icon(lg::Icon::Delete02)
            .Title(L"Empty the trash?")
            .Description(L"Three boards will be deleted for good. You can\u2019t undo this.")
            .Check(L"Don\u2019t ask again")
            .Action(L"Cancel")
            .Action(L"Empty Trash", lg::DialogAction::Solid)
            .Confirms();
    }
    {
        // inline：对话框与暗层关在相册框里，框外的页面照常可用。
        auto& holder = Ex(page, L"Inside a frame", L"The pane and its dim stay inside the album; the page around it keeps working.").Add<GridStage>();
        holder.Center(0.0f, 400.0f).MinSize(Size{576.0f, 400.0f});
        auto& frame = holder.Add<AlbumFrame>();
        auto& share = frame.Add<lg::Dialog>();
        auto& open_share = frame.Add<lg::Button>(L"Share album", lg::GlassSize::Large);
        lg::Dialog* sp = &share;
        lg::Button* bp = &open_share;
        open_share.Icon(lg::Icon::Link02, false).OnClick([sp, bp]() {
            if (bp->Text() == L"Link copied") {
                bp->Text(L"Share album");
                return;
            }
            sp->Open();
        });
        share.Inline(frame, AlbumFrame::kRadius)
            .Title(L"Share This Album")
            .Description(L"Anyone with the link can see all 8 photos. You can turn it off at any time.")
            .Action(L"Not Now")
            .Action(L"Copy Link", lg::DialogAction::Solid, [bp]() { bp->Text(L"Link copied"); });
    }
    {
        auto& stage = Ex(page, L"Stacked", L"Three answers in a column, the main one on top.").Add<GridStage>();
        stage.Center(0.0f, 352.0f).MinSize(Size{576.0f, 352.0f});
        auto& draft = stage.Add<lg::Dialog>();
        auto& close_draft = stage.Add<lg::Button>(L"Close Draft", lg::GlassSize::Large);
        lg::Dialog* dp = &draft;
        lg::Button* cp = &close_draft;
        auto said = std::make_shared<bool>(false);
        close_draft.Icon(lg::Icon::FileEdit, false).OnClick([dp, cp, said]() {
            if (*said) {
                *said = false;
                cp->Text(L"Close Draft").Icon(lg::Icon::FileEdit, false);
                return;
            }
            dp->Open();
        });
        auto answer = [cp, said](const wchar_t* text, lg::Icon icon) {
            return [cp, said, text, icon]() {
                *said = true;
                cp->Text(text).Icon(icon, false);
            };
        };
        draft.Alert(true)
            .Title(L"Save the changes to \u201CSpring launch\u201D?")
            .Description(L"If you don\u2019t, they will be lost.")
            .Action(L"Cancel")
            .Action(L"Don\u2019t Save", lg::DialogAction::Destructive, answer(L"Changes discarded", lg::Icon::Delete02))
            .Action(L"Save", lg::DialogAction::Solid, answer(L"Saved", lg::Icon::Check));
    }
}

void PageTooltip(lg::Window& w, lg::Column& page) {
    using namespace lg;
    auto& tips = Ex(page, L"Sides", L"Hover or focus a button; the bubble fades in on the chosen side.", 200.0f).Add<Row>();
    tips.Spacing(12.0f).AlignCross(CrossAlign::Center);
    tips.Add<lg::Tooltip>(L"Copy link").Add<lg::Button>(L"Top");
    tips.Add<lg::Tooltip>(L"Opens below", lg::TooltipSide::Bottom).Add<lg::Button>(L"Bottom");
    tips.Add<lg::Tooltip>(L"Left side", lg::TooltipSide::Left).Add<lg::Button>(L"Left");
    tips.Add<lg::Tooltip>(L"Right side", lg::TooltipSide::Right).Add<lg::Button>(L"Right");
    auto& icons = Ex(page, L"Icon buttons", L"Name the action of a button that only shows an icon.", 180.0f).Add<Row>();
    icons.Spacing(12.0f).AlignCross(CrossAlign::Center);
    icons.Add<lg::Tooltip>(L"Add").Add<lg::Button>(L"", lg::GlassSize::Large).Icon(lg::Icon::Plus).OnClick([&w]() { GalleryToast(L"Add"); });
    icons.Add<lg::Tooltip>(L"Copy").Add<lg::Button>(L"", lg::GlassSize::Large).Icon(lg::Icon::Copy).OnClick([&w]() { GalleryToast(L"Copy"); });
    icons.Add<lg::Tooltip>(L"Share").Add<lg::Button>(L"", lg::GlassSize::Large).Icon(lg::Icon::Share08).OnClick([&w]() { GalleryToast(L"Share"); });
    // 接管模式：控件只写 .ToolTip(text)，由一枚 Track 的提示统一画成玻璃胶囊（“  ·  ”后是快捷键行）。
    auto& tracked = Ex(page, L"Window tips", L"Plain .ToolTip() text on any control, drawn as glass by one tracking tooltip.", 180.0f).Add<Row>();
    tracked.Spacing(12.0f).AlignCross(CrossAlign::Center);
    tracked.Add<lg::Tooltip>().Track(w);
    tracked.Add<lg::Button>(L"Save").ToolTip(L"Save the document  \u00b7  Ctrl+S");
    tracked.Add<lg::Button>(L"Export").ToolTip(L"Export as PDF");
    tracked.Add<lg::Button>(L"", lg::GlassSize::Medium).Icon(lg::Icon::Share08).ToolTip(L"Share a link  \u00b7  Ctrl+Shift+L");
}

void PageToast(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        auto& basic = Ex(page, L"Stack", L"Notifications pile up in a corner; press the pile to expand it.").Add<GridStage>();
        basic.Center(0.0f, 352.0f).MinSize(Size{576.0f, 352.0f});
        auto& news = basic.Add<lg::Toaster>();
        news.Title(L"Notifications");
        lg::Toaster* np = &news;
        auto count = std::make_shared<int>(0);
        basic.Add<lg::Button>(L"Notify", lg::GlassSize::Large).Icon(lg::Icon::KitBell, false).OnClick([np, count]() {
            struct News {
                const wchar_t* title;
                const wchar_t* description;
                const wchar_t* action;
            };
            static const News kNews[] = {
                {L"Event created", L"Friday, June 12 at 10:00", L"Undo"},
                {L"Message sent", L"To the whole design team", L"Undo"},
                {L"Hollis joined the board", L"They can edit the launch plan", L"Open"},
                {L"Invoice sent", L"In\u00E8s Moreau \u00B7 $240.00", L"View"},
            };
            const News& n = kNews[(*count)++ % 4];
            np->Show(n.title, n.description, n.action);
        });

        auto& types = Ex(page, L"Types", L"Success, info, warning, error, and a promise that settles in place.").Add<GridStage>();
        types.Center(0.0f, 352.0f).MinSize(Size{576.0f, 352.0f});
        auto& feed = types.Add<lg::Toaster>();
        feed.Side(lg::ToastSide::Bottom).Align(lg::ToastAlign::End);
        lg::Toaster* fp = &feed;
        auto& buttons = types.Add<Column>();
        buttons.Spacing(12.0f).AlignCross(CrossAlign::Center);
        auto& r1 = buttons.Add<Row>();
        r1.Spacing(12.0f);
        auto& r2 = buttons.Add<Row>();
        r2.Spacing(12.0f);
        r1.Add<lg::Button>(L"Success").OnClick([fp]() { fp->Success(L"Changes saved"); });
        r1.Add<lg::Button>(L"Info").OnClick([fp]() { fp->Info(L"A new version is ready", L"Reload the page to use it."); });
        r1.Add<lg::Button>(L"Warning").OnClick([fp]() { fp->Warning(L"Storage is almost full"); });
        r2.Add<lg::Button>(L"Error").OnClick(
            [fp]() { fp->Error(L"Changes not saved", L"You are offline. Reconnect, then try again."); });
        // toast.promise：一张通知先加载，2 s 后原地变成结果（第一次成功，第二次失败并可重试）。
        auto uploads = std::make_shared<int>(0);
        auto send = std::make_shared<std::function<void()>>();
        lg::Window* wp = &w;
        *send = [fp, uploads, wp, weak = std::weak_ptr<std::function<void()>>(send)]() {
            const int id = fp->Loading(L"Uploading photos\u2026");
            const bool ok = ++*uploads % 2 == 1;
            lg::Later(*wp, 2.0f, [fp, id, ok, weak]() {
                lg::ToastSpec s;
                if (ok) {
                    s.type = lg::ToastType::Success;
                    s.title = L"Photos uploaded";
                    s.description = L"12 photos added to Summer trip";
                } else {
                    s.type = lg::ToastType::Error;
                    s.title = L"Upload failed";
                    s.description = L"Check your connection and try again.";
                    s.action = L"Retry";
                    s.on_action = [weak]() {
                        if (auto f = weak.lock()) (*f)();
                    };
                }
                fp->Update(id, std::move(s));
            });
        };
        static std::shared_ptr<std::function<void()>> keep;   // 演示期间一直活着
        keep = send;
        r2.Add<lg::Button>(L"Promise").OnClick([send]() { (*send)(); });
    }
}

void PageProgress(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& det = Ex(page, L"Determinate", L"Solid at rest; a glass bead forms on the edge only while it fills. At 100% a wave of colour runs through it.").Add<Row>();
    det.Spacing(20.0f).AlignCross(CrossAlign::End);
    auto& up = det.Add<lg::Progress>(0.35f).Label(L"Uploading").Width(320.0f);
    lg::Progress* upp = &up;
    det.Add<lg::Tooltip>(L"Advance the upload by 15%").Add<lg::Button>(L"+15%", lg::GlassSize::Small).OnClick([upp]() {
        const float v = upp->Value() + 0.15f;
        upp->Value(v > 1.001f ? 0.0f : std::min(1.0f, v));
    });
    // 一下涨满：看达成波（再点 +15% 从 0 重来）
    det.Add<lg::Button>(L"Finish", lg::GlassSize::Small).OnClick([upp]() { upp->Value(1.0f); });
    Ex(page, L"Indeterminate", L"Liquid pours in from the left, stretches, and drains out on the right.")
        .Add<lg::Progress>()
        .Label(L"Syncing")
        .Indeterminate(true)
        .Width(320.0f);
    auto& spin = Ex(page, L"Spinner", L"Eight glass droplets, each holding a drop of ink: 16, 24 and 32.").Add<Row>();
    spin.Spacing(28.0f).AlignCross(CrossAlign::Center);
    spin.Add<lg::Spinner>(lg::SpinnerSize::Small);
    spin.Add<lg::Spinner>();
    spin.Add<lg::Spinner>(lg::SpinnerSize::Large);
}

void PageBadge(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& basic = Ex(page, L"Basic", L"Hover a badge: its text runs faster.").Add<Row>();
    basic.Spacing(18.0f).AlignCross(CrossAlign::Center);
    basic.Add<lg::Badge>(L"New");
    basic.Add<lg::Badge>(L"Beta").Paint(Color::Hex(0x7C3AED));
    basic.Add<lg::Badge>(L"Live").Paint(Color::Hex(0xF97316)).Speed(0.6f);
    auto& badges = Ex(page, L"On things", L"Stuck to a corner; hovering the card or tile speeds up only its badge.").Add<Row>();
    badges.Spacing(28.0f).AlignCross(CrossAlign::Start);
    {   // basic：描边卡片 + 橙色徽章（-top-2.5 -right-2.5）
        auto& stack = badges.Add<ZStack>();
        stack.AlignH(ZStack::Align::End).AlignV(ZStack::Align::Start);
        auto& card = stack.Add<OutlineBox>();
        card.Padding(24.0f, 24.0f);
        card.Spacing(8.0f);
        card.FillCross().Margin(Thickness{0.0f, 10.0f, 10.0f, 0.0f});
        card.MinSize(Size{320.0f, 0.0f});
        card.Add<PageText>(L"Aral\u0131k", 24.0f, 400, PageText::Tone::Fg, L"Cal Sans");   // tr-TR 本月
        card.Add<PageText>(L"Sliders, switches and checkboxes,", 14.0f, 400, PageText::Tone::Muted);
        card.Add<PageText>(L"now in liquid glass.", 14.0f, 400, PageText::Tone::Muted);
        stack.Add<lg::Badge>(L"New").Paint(Color::Hex(0xEA580C)).Over(card);   // bg-orange-600
    }
    struct App {
        const wchar_t* name;
        uint32_t tile, badge, ink, dot;
        const wchar_t* label;
    };
    const App apps[] = {
        {L"Notes", 0xFFD60A, 0x171717, 0xFFFFFF, 0xFFD60A, L"Beta"},
        {L"Radio", 0xFF375F, 0xFFFFFF, 0x171717, 0xFF375F, L"Live"},
        {L"Studio", 0x0A84FF, 0xFBBF24, 0x171717, 0xFFFFFF, L"Pro"},
    };
    for (const App& app : apps) {   // colors：每块瓦片只加速自己的徽章（-top-2 -right-3）
        auto& col = badges.Add<Column>();
        col.Spacing(12.0f).AlignCross(CrossAlign::Center);
        auto& stack = col.Add<ZStack>();
        stack.AlignH(ZStack::Align::End).AlignV(ZStack::Align::Start);
        auto& tile = stack.Add<Tile>(Color::Hex(app.tile), 112.0f, 30.0f);
        tile.Margin(Thickness{0.0f, 8.0f, 12.0f, 0.0f});
        stack.Add<lg::Badge>(app.label)
            .Paint(Color::Hex(app.badge))
            .Ink(Color::Hex(app.ink))
            .DotColor(Color::Hex(app.dot))
            .Over(tile, Color::Hex(app.tile), 30.0f);
        col.Add<PageText>(app.name, 14.0f, 500);
    }
}

// 轮播演示用的风景图：程序生成的 BMP（天空渐变 + 三层远近不同的山，越远越淡），色调克制。
lg::IconImage SceneImage(int kind) {
    struct Pal { uint32_t sky_top, sky_low, sun, far_, mid, near_; float sun_x, sun_y; };
    static const Pal pals[4] = {
        {0x8FA6C4, 0xE6D6CB, 0xF4E7DA, 0x8193AC, 0x5D718C, 0x3B4C64, 0.70f, 0.42f},   // 冰川黎明
        {0xC2B2A2, 0xEFDCC2, 0xFAEBD2, 0xB39579, 0x8C6E57, 0x5B473A, 0.30f, 0.50f},   // 沙丘傍晚
        {0xA3B8B0, 0xE2E5D8, 0xF2F1E6, 0x7F978D, 0x5A7268, 0x384C45, 0.55f, 0.36f},   // 松谷
        {0x222D40, 0x56637B, 0xC9D3E2, 0x3A475C, 0x283244, 0x161D2B, 0.62f, 0.30f},   // 夜湖
    };
    const Pal& p = pals[kind & 3];
    constexpr int W = 800, H = 450;
    auto ch = [](uint32_t c, int s) { return static_cast<float>((c >> s) & 0xFF); };
    auto mix = [&](uint32_t a, uint32_t b, float t, int s) { return ch(a, s) + (ch(b, s) - ch(a, s)) * t; };
    std::vector<std::byte> bmp(54 + W * H * 3);
    auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) bmp[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFF); };
    bmp[0] = std::byte{'B'};
    bmp[1] = std::byte{'M'};
    put32(2, static_cast<uint32_t>(bmp.size()));
    put32(10, 54);
    put32(14, 40);
    put32(18, W);
    put32(22, H);
    bmp[26] = std::byte{1};
    bmp[28] = std::byte{24};
    const float seed = 1.7f + kind * 2.3f;
    auto ridge = [&](float x, float base, float amp, float f1, float f2) {
        return base + amp * (0.6f * std::sin(x * f1 + seed) + 0.3f * std::sin(x * f2 + seed * 1.9f) + 0.1f * std::sin(x * f2 * 3.1f));
    };
    for (int y = 0; y < H; ++y) {
        const float v = static_cast<float>(y) / H;   // 0 顶 → 1 底
        for (int x = 0; x < W; ++x) {
            const float u = static_cast<float>(x) / W;
            float rgb[3];
            for (int k = 0; k < 3; ++k) rgb[k] = mix(p.sky_top, p.sky_low, std::pow(v, 0.8f), 16 - 8 * k);
            // 太阳：柔和的光（不是光斑）
            const float d = std::hypot((u - p.sun_x) * 1.78f, v - p.sun_y);
            const float glow = std::exp(-d * d * 9.0f) * 0.55f + (d < 0.045f ? 0.45f : 0.45f * std::exp(-(d - 0.045f) * 60.0f));
            for (int k = 0; k < 3; ++k) rgb[k] += (ch(p.sun, 16 - 8 * k) - rgb[k]) * std::min(1.0f, glow);
            // 三层山：远 → 近
            const float layers[3][4] = {{0.58f, 0.06f, 7.0f, 17.0f}, {0.70f, 0.07f, 4.3f, 11.0f}, {0.83f, 0.06f, 2.9f, 8.0f}};
            const uint32_t cols[3] = {p.far_, p.mid, p.near_};
            for (int l = 0; l < 3; ++l) {
                const float top = ridge(u, layers[l][0], layers[l][1], layers[l][2], layers[l][3]);
                const float cover = std::clamp((v - top) * H + 0.5f, 0.0f, 1.0f);   // 山脊抗锯齿 1 px
                if (cover <= 0.0f) continue;
                const float shade = 1.0f - 0.12f * std::min(1.0f, (v - top) * 4.0f);   // 山脚略暗
                for (int k = 0; k < 3; ++k) rgb[k] += (ch(cols[l], 16 - 8 * k) * shade - rgb[k]) * cover;
            }
            const size_t at = 54 + (static_cast<size_t>(H - 1 - y) * W + x) * 3;
            bmp[at + 0] = static_cast<std::byte>(std::clamp(static_cast<int>(rgb[2]), 0, 255));
            bmp[at + 1] = static_cast<std::byte>(std::clamp(static_cast<int>(rgb[1]), 0, 255));
            bmp[at + 2] = static_cast<std::byte>(std::clamp(static_cast<int>(rgb[0]), 0, 255));
        }
    }
    return lg::IconImage::FromMemory(bmp);
}

void PageCarousel(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Carousel：玻璃浮在图片上；页码里的白色液珠前头先走、尾巴后到。
    auto& f = Ex(page, L"Gallery", L"Drag or flick the picture, use the glass arrows or the dots. The pager and arrows are real glass over the image.", 320.0f);
    auto& col = f.Add<Column>();
    col.Spacing(12.0f).MinSize(Size{640.0f, 0.0f}).MaxSize(Size{640.0f, 100000.0f});
    auto& c = col.Add<lg::Carousel>();
    c.Add(SceneImage(0), L"Glacier at dawn", L"Cold light over the ridges.");
    c.Add(SceneImage(1), L"Dunes, evening", L"Warm sand and long shadows.");
    c.Add(SceneImage(2), L"Pine valley", L"Mist between the slopes.");
    c.Add(SceneImage(3), L"Night lake", L"The moon over still water.");
    auto& status = col.Add<LiveText>(400.0f);
    status.SetText(L"1 / 4  Glacier at dawn");
    auto* sp = &status;
    static const wchar_t* names[4] = {L"Glacier at dawn", L"Dunes, evening", L"Pine valley", L"Night lake"};
    c.OnChange([sp](int i) { sp->SetText(std::to_wstring(i + 1) + L" / 4  " + names[i & 3]); });
    auto& g = Ex(page, L"Compact", L"Shorter frame, pictures only.", 220.0f);
    auto& mini = g.Add<lg::Carousel>();
    mini.Height(200.0f).CornerRadius(18.0f).MinSize(Size{420.0f, 0.0f}).MaxSize(Size{420.0f, 1000.0f});
    mini.Add(SceneImage(2));
    mini.Add(SceneImage(0));
    mini.Add(SceneImage(3));
}

void PageCard(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& marquee = Ex(page, L"Live", L"Two rows of colour slide behind; press a card to light it up.").Add<Marquee>();
    marquee.FillCross();
    {
        auto pills = [&marquee](const Rect& area, std::vector<lg::GlassOverlay>& out) { marquee.Pills(area, out); };
        auto& weather = marquee.Add<lg::Card>();
        weather.Under(pills);
        weather.Padding(16.0f, 16.0f).Spacing(0.0f).AlignMain(MainAlign::SpaceBetween);
        weather.MinSize(Size{176.0f, 176.0f});
        auto& top = weather.Add<Column>();
        top.Spacing(2.0f);
        auto& city = top.Add<Row>();
        city.Spacing(4.0f).AlignCross(CrossAlign::Center);
        city.Add<PageText>(L"Istanbul", 13.0f, 600);
        city.Add<IconMark>(lg::Icon::Navigation, 10.0f, true);
        top.Add<PageText>(L"16\u00B0", 44.0f, 300);
        auto& bottom = weather.Add<Column>();
        bottom.Spacing(1.0f);
        bottom.Add<IconMark>(lg::Icon::Cloud, 16.0f, true).Margin(Thickness{0.0f, 0.0f, 0.0f, 4.0f});
        bottom.Add<PageText>(L"Cloudy", 12.0f, 600);
        bottom.Add<PageText>(L"H:19\u00B0 L:15\u00B0", 12.0f, 600, PageText::Tone::Muted);

        auto& agenda = marquee.Add<lg::Card>();
        agenda.Under(pills);
        agenda.Padding(20.0f, 20.0f).Spacing(0.0f).AlignMain(MainAlign::SpaceBetween);
        agenda.MinSize(Size{256.0f, 176.0f});
        auto& day = agenda.Add<Row>();
        day.AlignMain(MainAlign::SpaceBetween).AlignCross(CrossAlign::End);
        day.Add<PageText>(L"Wednesday", 14.0f, 600);
        day.Add<PageText>(L"9", 34.0f, 600);
        auto& list = agenda.Add<Column>();
        list.Spacing(8.0f);
        struct Ev {
            const wchar_t* title;
            const wchar_t* note;
            uint32_t colour;
        };
        for (const Ev& e : {Ev{L"Design review", L"10:00 \u00B7 Studio", 0x0a84ff},
                            Ev{L"Team standup", L"14:30 \u00B7 Room 4", 0xff6b3d}}) {
            auto& item = list.Add<Row>();
            item.Spacing(10.0f).AlignCross(CrossAlign::Stretch);
            item.Add<Bar>(Color::Hex(e.colour));
            auto& text = item.Add<Column>();
            text.Spacing(1.0f);
            text.Add<PageText>(e.title, 13.0f, 600);
            text.Add<PageText>(e.note, 11.0f, 500, PageText::Tone::Muted);
        }
    }
    auto& frosted = Ex(page, L"Frosted", L"Always frosted, whatever optics are chosen in the top bar.").Add<lg::Card>();
    frosted.Material(lg::MaterialKind::Frosted);
    frosted.MinSize(Size{260.0f, 0.0f});
    frosted.Add<PageText>(L"Frosted card", 15.0f, 600);
    frosted.Add<PageText>(L"Sliders, switches and checkboxes,", 14.0f, 400);
    frosted.Add<PageText>(L"now in liquid glass.", 14.0f, 400);
}

void PageAccordion(lg::Window&, lg::Column& page) {
    using namespace lg;
    {
        auto& pills_stage = Ex(page, L"Pills", L"A pill grows into a card, with up, down and close.").Add<GridStage>();
        pills_stage.Center(0.0f, 544.0f);   // h-[34rem]
        auto& pills = pills_stage.Add<lg::Accordion>();
        pills.Under([&pills_stage](const Rect& area, std::vector<lg::GlassOverlay>& out) { pills_stage.Lines(area, out); });
        pills.Item(L"Shahada", L"The testimony that there is no god but Allah, and that Muhammad is His messenger.")
            .Item(L"Salah", L"Five prayers a day, at dawn, noon, afternoon, sunset and night, facing the Kaaba.")
            .Item(L"Zakat", L"One fortieth of the savings held for a year, given to those in need.")
            .Item(L"Sawm", L"The fast of Ramadan: no food or drink from dawn until sunset, for a month.")
            .Item(L"Hajj", L"The pilgrimage to Mecca, once in a lifetime for those who are able to make it.");

        auto& tiles_stage = Ex(page, L"Tiles", L"Questions in separate tiles that spring open.").Add<GridStage>();
        tiles_stage.Center(0.0f, 480.0f);   // h-[30rem]
        auto& tiles = tiles_stage.Add<lg::Accordion>();
        tiles.Variant(lg::AccordionVariant::Tiles);
        tiles.Under([&tiles_stage](const Rect& area, std::vector<lg::GlassOverlay>& out) { tiles_stage.Lines(area, out); });
        tiles.Item(L"When does the fast begin and end?",
                   L"It begins at dawn, with the call to the fajr prayer, and ends at sunset, with the call to maghrib.", true)
            .Item(L"Who may leave the fast?",
                  L"The sick and the traveller may leave it and make up the days later. Those who cannot fast at all feed a person in need for each day.")
            .Item(L"What is zakat al-fitr?",
                  L"A small charity given for every member of the household before the Eid prayer, so that no one goes without on the day of Eid.")
            .Item(L"How is zakat worked out?", L"One fortieth of the savings above the nisab that have been held for a lunar year.");
    }
}

void PageSweep(lg::Window& w, lg::Column& page) {
    using namespace lg;
    {
        auto& stage = Ex(page, L"Pay", L"The page draws in while paying, then a green wave turns it.").Add<GridStage>();
        stage.Center(0.0f, 352.0f).MinSize(Size{576.0f, 352.0f});   // h-[22rem]
        auto& col = stage.Add<Column>();
        col.Spacing(24.0f).AlignCross(CrossAlign::Center);
        auto& amount = col.Add<StageText>(L"$48.00", 36.0f, 600, 360.0f, 40.0f);
        auto& pay = col.Add<lg::ActionButton>(L"Pay now", lg::GlassSize::Large);
        StageText* ap = &amount;
        lg::ActionButton* pp = &pay;
        auto lop = std::make_shared<OrderLine*>(nullptr);
        auto paid = std::make_shared<bool>(false);
        // 网站 bg-neutral-900 / dark:bg-white：未付款时按钮随明暗换黑底白字 / 白底黑字。
        auto idle = [pp]() {
            const bool dk = st.scheme == lg::Scheme::Dark;
            pp->Tint(Color::Hex(dk ? 0xFFFFFF : 0x171717)).Ink(Color::Hex(dk ? 0x171717 : 0xFFFFFF));
        };
        st.scheme_hooks.push_back([idle, paid]() {
            if (!*paid) idle();
        });
        auto& line = col.Add<OrderLine>(L"Two tickets, Friday at 20:00", L"Back to the order", [ap, pp, lop, idle, paid]() {
            ap->SetText(L"$48.00");
            if (lop && *lop) (*lop)->Linked(false);
            *paid = false;
            idle();
            pp->Reset();
        });
        OrderLine* lp = &line;
        *lop = lp;
        idle();
        lg::Window* wp = &w;
        // 波的四色，从后到前：deep、vivid、light、pale。
        pay.PendingLabel(L"Paying")
            .SuccessLabel(L"Paid")
            .Icon(lg::Icon::ArrowUp02)
            .OnAction([wp](lg::ActionButton::Settle settle) { lg::Later(*wp, 0.6f, [settle]() { settle(true); }); })
            .Sweep(lg::SweepFrom::Center,
                   {Color::Hex(0x009646), Color::Hex(0x35BA00), Color::Hex(0x8CEB5A), Color::Hex(0xC4FF78)},
                   [ap, pp, lp, paid]() {
                       *paid = true;
                       ap->SetText(L"Paid");
                       pp->Tint(Color::Hex(0x30D158)).Ink(Color::Hex(0x0A0A0A));
                       lp->Linked(true);
                   });
    }
    {
        struct SweepSet {
            const wchar_t* name;
            std::vector<Color> colors;
        };
        static const std::vector<SweepSet> sets = {
            {L"Kit", {}},
            {L"Green", {Color::Hex(0x0D4D1E), Color::Hex(0x3FAE2A), Color::Hex(0x86D44A), Color::Hex(0xE4F5DC)}},
            {L"Ocean", {Color::Hex(0x18C8FF), Color::Hex(0x2F6BFF), Color::Hex(0x5B3DFF), Color::Hex(0x19E0C4)}},
            {L"Sunset", {Color::Hex(0xFFC233), Color::Hex(0xFF7A2F), Color::Hex(0xFF3D6E), Color::Hex(0xB45CFF)}},
            {L"Candy", {Color::Hex(0xFF5AC8), Color::Hex(0xFFC233), Color::Hex(0x30D5FF), Color::Hex(0x8A5CFF)}},
            {L"Mono", {Color::Hex(0xF0F0F5), Color::Hex(0xB9BCC8), Color::Hex(0xF0F0F5), Color::Hex(0x8F93A3)}},
        };
        // 套件调色板时四个色点显示的近似色。
        static const std::vector<Color> kit = {Color::Hex(0x35D6F2), Color::Hex(0x2F7DFF), Color::Hex(0x5A4BFF),
                                               Color::Hex(0x9A4DFF)};
        struct SweepDemo {
            lg::SweepFrom from = lg::SweepFrom::Top;
            int set = 2;                 // 选中的一组；-1 = 改过一个色点，哪组都不是
            std::vector<lg::Color> colors;   // 此刻的四色（空 = 套件调色板 colors: null）
            bool turned = false, turning = false;
            std::vector<SetChip*> chips;
            lg::ColorPicker* dots[4] = {};
            StageText* page_name = nullptr;
            CodeLines* code = nullptr;
            lg::Button* play = nullptr;
        };
        auto demo = std::make_shared<SweepDemo>();
        demo->colors = sets[demo->set].colors;
        static const wchar_t* from_names[5] = {L"top", L"bottom", L"left", L"right", L"center"};
        static const lg::SweepFrom froms[5] = {lg::SweepFrom::Top, lg::SweepFrom::Bottom, lg::SweepFrom::Left,
                                               lg::SweepFrom::Right, lg::SweepFrom::Center};
        auto refresh = [demo]() {
            for (size_t i = 0; i < demo->chips.size(); ++i) demo->chips[i]->On(static_cast<int>(i) == demo->set);
            const auto& cs = demo->colors.empty() ? kit : demo->colors;
            for (int i = 0; i < 4; ++i) demo->dots[i]->Value(cs[i]);
            int fi = 0;
            for (int i = 0; i < 5; ++i) {
                if (froms[i] == demo->from) fi = i;
            }
            std::wstring b = L"colors: ";
            if (demo->colors.empty()) {
                b += L"null";
            } else {
                b += L"[";
                for (int i = 0; i < 4; ++i) {
                    const Color c = demo->colors[i];
                    wchar_t hex[16];
                    swprintf(hex, 16, L"'#%02x%02x%02x'", static_cast<int>(std::lround(c.r * 255.0f)),
                             static_cast<int>(std::lround(c.g * 255.0f)), static_cast<int>(std::lround(c.b * 255.0f)));
                    if (i) b += L", ";
                    b += hex;
                }
                b += L"]";
            }
            b += L", work, change })";
            demo->code->SetText(std::wstring(L"sweepPage({ ...sweepFrom(button, '") + from_names[fi] + L"'),", b);
        };

        auto& stage = Ex(page, L"Options", L"Choose where the wave comes from and its colours, then play.").Add<GridStage>();
        stage.Center(0.0f, 432.0f).MinSize(Size{576.0f, 432.0f});   // h-[27rem]
        auto& col = stage.Add<Column>();
        col.Spacing(12.0f).AlignCross(CrossAlign::Center);
        auto& tabs = col.Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"Top", L"Bottom", L"Left", L"Right", L"Button"}, 0);
        tabs.SizeClass(lg::GlassSize::Small).OnSelect([demo, refresh](int i) {
            demo->from = froms[std::clamp(i, 0, 4)];
            refresh();
        });
        auto& chip_row = col.Add<Row>();
        chip_row.Spacing(4.0f).AlignCross(CrossAlign::Center);
        for (int i = 0; i < static_cast<int>(sets.size()); ++i) {
            auto& chip = chip_row.Add<SetChip>(sets[i].name, [demo, refresh, i]() {
                demo->set = i;
                demo->colors = sets[i].colors;
                refresh();
            });
            demo->chips.push_back(&chip);
        }
        auto& dot_row = col.Add<Row>();
        dot_row.Spacing(8.0f).AlignCross(CrossAlign::Center);
        // 四个色点都能改（网站：each of the four can be changed）：改了就不再是哪一组，套件调色板也变成四个具体颜色。
        // 改回某组的四色时那组重新亮起。
        for (int i = 0; i < 4; ++i) {
            // 色点就是取色器（网站的 <input type="color">）：面板从色点里流出来。
            demo->dots[i] = &dot_row.Add<lg::ColorPicker>();
            demo->dots[i]->Alpha(false).OnChange([demo, refresh, i](Color c) {
                std::vector<Color> cs = demo->colors.empty() ? kit : demo->colors;
                cs[i] = c;
                demo->colors = cs;
                demo->set = -1;
                const auto same = [](const std::vector<Color>& a, const std::vector<Color>& b) {
                    if (a.size() != b.size()) return false;
                    for (size_t k = 0; k < a.size(); ++k) {
                        if (std::fabs(a[k].r - b[k].r) > 0.003f || std::fabs(a[k].g - b[k].g) > 0.003f ||
                            std::fabs(a[k].b - b[k].b) > 0.003f)
                            return false;
                    }
                    return true;
                };
                for (int k = 1; k < static_cast<int>(sets.size()); ++k) {
                    if (same(cs, sets[k].colors)) demo->set = k;
                }
                refresh();
            });
        }
        col.Add<Spacer>().MinSize(Size{0.0f, 12.0f});   // pb-6
        auto& play = col.Add<lg::Button>(L"Play", lg::GlassSize::Large);
        demo->play = &play;
        col.Add<Spacer>().MinSize(Size{0.0f, 12.0f});   // pt-6
        demo->page_name = &col.Add<StageText>(L"Page one", 14.0f, 500, 360.0f, 20.0f);
        demo->code = &col.Add<CodeLines>();
        lg::Window* wp = &w;
        play.OnClick([demo, wp]() {
            if (demo->turning) return;
            demo->turning = true;
            auto change = [demo]() {
                demo->turning = false;
                demo->turned = !demo->turned;
                demo->page_name->SetText(demo->turned ? L"Page two" : L"Page one");
                demo->play->Text(demo->turned ? L"Play it back" : L"Play");
            };
            lg::SweepDone done;
            if (lg::GlassHost* host = lg::FindGlassHost(*demo->play)) {
                lg::SweepOptions o;
                o.control = demo->play->AbsoluteBounds();
                o.from = demo->from;
                o.colors = demo->colors;
                done = host->Sweep(o, change);
            }
            // work：300 ms 的计时器代替请求。
            lg::Later(*wp, 0.3f, [done, change]() {
                if (done) done(true);
                else change();
            });
        });
        refresh();
    }
}

void PageLens(lg::Window&, lg::Column& page) {
    using namespace lg;
    // GlassLens（自带选项的透镜）：高亮的圆角就是透镜的圆角——rounded-lg 的高亮以圆角矩形滑动，圆角随膨胀长；
    Ex(page, L"Rounded highlight", L"The highlight's corner is the lens's corner.")
        .Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"Bold", L"Italic", L"Underline", L"Strike"}, 0)
        .HighlightCorner(8.0f)
        .SizeClass(lg::GlassSize::Large);
    // 着色高亮（蓝底白字）：清透透镜下标签只在白字在轨道上读得更清楚时变白。
    Ex(page, L"Tinted highlight", L"A blue highlight with white labels under the clear lens.")
        .Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"Draft", L"Review", L"Live"}, 2)
        .HighlightColor(Color::Hex(0x2563EB))
        .SelectedInk(Color::Hex(0xFFFFFF), Color::Hex(0xFFFFFF))
        .SizeClass(lg::GlassSize::Large);
    auto& square = Ex(page, L"Vertical", L"A square highlight sliding down a column.").Add<lg::Tabs>();
    square.Item(L"Left", lg::Icon::List).Item(L"Grid", lg::Icon::LayoutGrid).Item(L"Rows", lg::Icon::Rows3);
    square.HighlightCorner(6.0f).Vertical().SizeClass(lg::GlassSize::Medium).Select(1);
}

// ---------------------------------------------------------------- 目录

struct PageSpec {
    const wchar_t* group;   // 非空 = 新分组的第一项
    const wchar_t* key;
    const wchar_t* name;
    const wchar_t* blurb;
    PageFn build;
};


void PageSegmented(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Segmented：选中项本身是一滴玻璃；单选时前快后慢地流过去，多选时相邻的融成一块。
    auto& basic = Ex(page, L"Basic", L"The selection is a drop of glass; it flows to the new option, front first.").Add<lg::Segmented>(
        std::initializer_list<std::wstring_view>{L"Day", L"Week", L"Month", L"Year"}, 1);
    basic.OnChange([&w](int i) {
        static const wchar_t* k[] = {L"Day", L"Week", L"Month", L"Year"};
        GalleryToast(k[std::clamp(i, 0, 3)]);
    });
    auto& multi = Ex(page, L"Multiple", L"Each selected option is its own drop; neighbours fuse into one piece.").Add<lg::Segmented>(
        std::initializer_list<std::wstring_view>{L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat", L"Sun"}, 0);
    multi.Multiple(true).Toggle(1, true).Toggle(2, true).Toggle(4, true);
    auto& icons = Ex(page, L"Icons", L"Leading icons, or icon-only segments.").Add<Column>();
    icons.Spacing(14.0f).AlignCross(CrossAlign::Start);
    icons.Add<lg::Segmented>().Item(L"Home", lg::Icon::Home01).Item(L"People", lg::Icon::Users).Item(L"Tags", lg::Icon::Tag01);
    icons.Add<lg::Segmented>()
        .IconItem(lg::Icon::Home01, L"Home")
        .IconItem(lg::Icon::Users, L"People")
        .IconItem(lg::Icon::Tag01, L"Tags")
        .Select(2);
    auto& sizes = Ex(page, L"Sizes", L"Small, medium and large.").Add<Column>();
    sizes.Spacing(14.0f).AlignCross(CrossAlign::Start);
    for (auto sz : {lg::GlassSize::Small, lg::GlassSize::Medium, lg::GlassSize::Large}) {
        sizes.Add<lg::Segmented>(std::initializer_list<std::wstring_view>{L"List", L"Board", L"Calendar"}, 0).SizeClass(sz);
    }
    auto& fill = Ex(page, L"Full width", L"Segments share the available width.").Add<Column>();
    fill.MinSize(Size{460.0f, 0.0f});
    fill.Add<lg::Segmented>(std::initializer_list<std::wstring_view>{L"Overview", L"Activity", L"Settings"}, 0).FillWidth(true);
}

void PageBreadcrumb(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Breadcrumb：静止时只是一行字；指针在链接上时一枚玻璃胶囊长出来并在链接间滑动。
    auto toast = [&w](const wchar_t* t) { return [&w, t] { GalleryToast(t); }; };
    auto& basic = Ex(page, L"Basic", L"Plain text at rest. Hover a link: a glass capsule grows from the pointer and slides along.").Add<lg::Breadcrumb>();
    basic.Icon(lg::Icon::Home01)
        .Item(L"Home", toast(L"Home"))
        .Item(L"Projects", toast(L"Projects"))
        .Item(L"Liquid Glass", toast(L"Liquid Glass"))
        .Item(L"Settings");
    auto& col = Ex(page, L"Collapsed", L"Long trails fold into an ellipsis; press it to expand.").Add<lg::Breadcrumb>();
    col.MaxItems(3)
        .Item(L"Workspace", toast(L"Workspace"))
        .Item(L"Design", toast(L"Design"))
        .Item(L"Components", toast(L"Components"))
        .Item(L"Navigation", toast(L"Navigation"))
        .Item(L"Breadcrumb");
}

void PagePagination(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Pagination：当前页是实色圆片，换页时凝成玻璃滑过去。
    auto& basic = Ex(page, L"Basic", L"The current page is a solid disc; it turns to glass while it slides.").Add<lg::Pagination>(20, 6);
    basic.OnChange([&w](int p) { GalleryToast((L"Page " + std::to_wstring(p)).c_str()); });
    Ex(page, L"Few pages", L"Every page fits, no ellipsis.").Add<lg::Pagination>(5, 2);
    auto& sizes = Ex(page, L"Sizes", L"Small, medium and large; two siblings on the large one.").Add<Column>();
    sizes.Spacing(14.0f).AlignCross(CrossAlign::Start);
    sizes.Add<lg::Pagination>(12, 4).SizeClass(lg::GlassSize::Small);
    sizes.Add<lg::Pagination>(12, 4);
    sizes.Add<lg::Pagination>(30, 15).SizeClass(lg::GlassSize::Large).Siblings(2);
}

void PageStepper(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Stepper：数值像里程表一样滚动；到头时胶囊被拉一下。
    auto& basic = Ex(page, L"Basic", L"The number rolls like an odometer. Hold to repeat; at the limit the glass gets tugged.").Add<Column>();
    basic.Spacing(16.0f).AlignCross(CrossAlign::Start);
    basic.Add<lg::Stepper>(2, 0, 10).Label(L"Guests", L"Adults and children");
    basic.Add<lg::Stepper>(1, 1, 9).Label(L"Rooms");
    auto& unit = Ex(page, L"Step and suffix", L"Steps of 5 with a unit.").Add<Row>();
    unit.Spacing(24.0f).AlignCross(CrossAlign::Center);
    unit.Add<lg::Stepper>(50, 0, 100).Step(5).Suffix(L"%").Width(140.0f);
    unit.Add<lg::Stepper>(72, 40, 150).Suffix(L" kg").Width(150.0f);
    auto& sizes = Ex(page, L"Sizes", L"Small, medium and large.").Add<Row>();
    sizes.Spacing(24.0f).AlignCross(CrossAlign::Center);
    sizes.Add<lg::Stepper>(3, 0, 9).SizeClass(lg::GlassSize::Small);
    sizes.Add<lg::Stepper>(3, 0, 9);
    sizes.Add<lg::Stepper>(3, 0, 9).SizeClass(lg::GlassSize::Large);
    Ex(page, L"Disabled").Add<lg::Stepper>(4, 0, 9).Enabled(false);
}

void PageAvatar(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Avatar：彩色圆盘上盖一颗玻璃珠；头像组是一串融在一起的水珠，指针进来时被拨开。
    auto& basic = Ex(page, L"Basic", L"Initials under a glass bead, with an optional status dot.").Add<Row>();
    basic.Spacing(14.0f).AlignCross(CrossAlign::Center);
    basic.Add<lg::Avatar>(L"Ada Lovelace").Status(lg::AvatarStatus::Online);
    basic.Add<lg::Avatar>(L"Grace Hopper").Status(lg::AvatarStatus::Busy);
    basic.Add<lg::Avatar>(L"Alan Turing").Status(lg::AvatarStatus::Away);
    basic.Add<lg::Avatar>(L"Linus Torvalds");
    basic.Add<lg::Avatar>();
    auto& sizes = Ex(page, L"Sizes", L"Small, medium, large and extra large.").Add<Row>();
    sizes.Spacing(14.0f).AlignCross(CrossAlign::Center);
    sizes.Add<lg::Avatar>(L"Margaret Hamilton").SizeClass(lg::GlassSize::Small);
    sizes.Add<lg::Avatar>(L"Margaret Hamilton");
    sizes.Add<lg::Avatar>(L"Margaret Hamilton").SizeClass(lg::GlassSize::Large);
    sizes.Add<lg::Avatar>(L"Margaret Hamilton").SizeClass(lg::GlassSize::XLarge).Status(lg::AvatarStatus::Online);
    auto& group = Ex(page, L"Group", L"Beads fused together; hover to part them. Extra people fold into +N.").Add<Column>();
    group.Spacing(14.0f).AlignCross(CrossAlign::Start);
    auto& g1 = group.Add<lg::AvatarGroup>();
    g1.Add(L"Ada Lovelace", lg::AvatarStatus::Online).Add(L"Grace Hopper").Add(L"Alan Turing").Add(L"Edsger Dijkstra")
        .Add(L"Barbara Liskov").Add(L"Donald Knuth").Add(L"Ken Thompson").Max(5);
    g1.OnClick([&w](int i) { GalleryToast(i < 0 ? L"3 more" : L"Profile"); });
    group.Add<lg::AvatarGroup>().SizeClass(lg::GlassSize::Large).Add(L"Mia Wong").Add(L"Noah Patel").Add(L"Lea Fischer");
}

void PageChip(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Chip / Tag：选中时强调色像墨水在玻璃里晕开；移除时收成水珠蒸发。
    auto& filter = Ex(page, L"Filter", L"Press a chip: colour spreads from the pointer like ink, and a check squeezes in.").Add<Row>();
    filter.Spacing(8.0f).AlignCross(CrossAlign::Center);
    for (const wchar_t* t : {L"Design", L"Engineering", L"Marketing", L"Sales"}) filter.Add<lg::Chip>(t).Selectable(true);
    filter.Add<lg::Chip>(L"Support").Selectable(true).Selected(true);
    auto& tags = Ex(page, L"Removable", L"Press the cross: the chip shrinks into a drop and evaporates; the others slide in.").Add<Row>();
    tags.Spacing(8.0f).AlignCross(CrossAlign::Center);
    for (const wchar_t* t : {L"liquid", L"glass", L"refraction", L"spring", L"d2d"}) {
        tags.Add<lg::Tag>(t, lg::Icon::Tag01).Removable(true).OnRemove([&w, t] { GalleryToast(t); });
    }
    auto& sizes = Ex(page, L"Sizes", L"Small, medium and large.").Add<Row>();
    sizes.Spacing(8.0f).AlignCross(CrossAlign::Center);
    sizes.Add<lg::Chip>(L"Small", lg::Icon::Users).SizeClass(lg::GlassSize::Small).Selectable(true);
    sizes.Add<lg::Chip>(L"Medium", lg::Icon::Users).Selectable(true).Selected(true);
    sizes.Add<lg::Chip>(L"Large", lg::Icon::Users).SizeClass(lg::GlassSize::Large).Selectable(true);
    auto& off = Ex(page, L"Disabled").Add<Row>();
    off.Spacing(8.0f).AlignCross(CrossAlign::Center);
    off.Add<lg::Chip>(L"Archived").Selectable(true).Enabled(false);
    off.Add<lg::Chip>(L"Locked").Selectable(true).Selected(true).Enabled(false);
}

void PageColorPicker(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Color Picker：一颗着色玻璃珠；按下后面板从珠子里流出来，选好再流回去。
    auto& basic = Ex(page, L"Basic", L"Press the bead: the panel flows out of it. Drag the plane and the bars; the thumbs swell into lenses.").Add<Column>();
    basic.Spacing(14.0f).AlignCross(CrossAlign::Center);
    auto& picker = basic.Add<lg::ColorPicker>(Color::Hex(0x0A84FF));
    auto& code = basic.Add<CodeLines>();
    code.SetText(L"value", L"#0A84FF");
    picker.OnChange([&code, &picker](Color) { code.SetText(L"value", picker.Hex()); });
    auto& opaque = Ex(page, L"Without alpha", L"Hide the alpha bar for colours that must be solid.").Add<Row>();
    opaque.Spacing(12.0f).AlignCross(CrossAlign::Center);
    opaque.Add<lg::ColorPicker>(Color::Hex(0x34C759)).Alpha(false);
    opaque.Add<lg::ColorPicker>(Color::Hex(0xFF9500)).Alpha(false);
    opaque.Add<lg::ColorPicker>(Color::Hex(0xFF2D55)).Alpha(false);
    Ex(page, L"Custom presets", L"Your own palette; pressing one slides the thumbs there and closes.")
        .Add<lg::ColorPicker>(Color::Hex(0xF4A6B7))
        .Presets({Color::Hex(0xF4A6B7), Color::Hex(0xF9C89B), Color::Hex(0xFBE7A1), Color::Hex(0xB5E3C4),
                  Color::Hex(0xA9D8F0), Color::Hex(0xC3B8F2)});
    auto& sizes = Ex(page, L"Sizes", L"Any bead diameter; the panel stays the same.").Add<Row>();
    sizes.Spacing(16.0f).AlignCross(CrossAlign::Center);
    sizes.Add<lg::ColorPicker>(Color::Hex(0x5E5CE6)).Diameter(28.0f);
    sizes.Add<lg::ColorPicker>(Color::Hex(0x5E5CE6));
    sizes.Add<lg::ColorPicker>(Color::Hex(0x5E5CE6)).Diameter(48.0f);
    Ex(page, L"Disabled").Add<lg::ColorPicker>(Color::Hex(0x8E8E93)).Enabled(false);
}

void PageLabel(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Label：随 Scheme 取色的页面文字；单行省略、多行换行。
    auto& roles = Ex(page, L"Roles", L"Preset sizes and weights; Chinese falls back to the system font.").Add<Column>();
    roles.Spacing(6.0f).AlignCross(CrossAlign::Start);
    roles.Add<lg::Label>(L"Display \u00B7 \u9605\u8BFB", lg::TextRole::Display);
    roles.Add<lg::Label>(L"Title \u00B7 \u6587\u6863\u76EE\u5F55", lg::TextRole::Title);
    roles.Add<lg::Label>(L"Subtitle \u00B7 \u6279\u6CE8\u5C5E\u6027", lg::TextRole::Subtitle);
    roles.Add<lg::Label>(L"Body \u00B7 \u9009\u4E2D\u6279\u6CE8\uFF0C\u6309\u9700\u8C03\u6574", lg::TextRole::Body);
    roles.Add<lg::Label>(L"Caption \u00B7 \u7B2C 3 / 12 \u9875", lg::TextRole::Caption).Tone(lg::LabelTone::Secondary);
    roles.Add<lg::Label>(L"OVERLINE \u00B7 \u6700\u8FD1\u6253\u5F00", lg::TextRole::Overline).Tone(lg::LabelTone::Tertiary);
    roles.Add<lg::Label>(L"Mono \u00B7 210 \u00D7 297 mm", lg::TextRole::Mono);
    auto& tones = Ex(page, L"Tones", L"Each tone follows the page. Secondary and tertiary are see-through foreground, so tinted glass shows through them.").Add<Row>();
    tones.Spacing(16.0f).AlignCross(CrossAlign::Center);
    tones.Add<lg::Label>(L"Primary");
    tones.Add<lg::Label>(L"Secondary").Tone(lg::LabelTone::Secondary);
    tones.Add<lg::Label>(L"Tertiary").Tone(lg::LabelTone::Tertiary);
    tones.Add<lg::Label>(L"Accent").Tone(lg::LabelTone::Accent);
    tones.Add<lg::Label>(L"Saved").Tone(lg::LabelTone::Success);
    tones.Add<lg::Label>(L"Unsaved").Tone(lg::LabelTone::Warning);
    tones.Add<lg::Label>(L"Failed").Tone(lg::LabelTone::Danger);
    auto& cut = Ex(page, L"Truncation", L"Too long for one line: the end turns into an ellipsis. Rest the pointer on it and a pane of glass flows out of the text with the rest of it.").Add<Column>();
    cut.Spacing(8.0f).AlignCross(CrossAlign::Start);
    for (float w : {360.0f, 240.0f, 140.0f}) {
        cut.Add<lg::Label>(L"Annual report 2026 \u2014 final draft with comments (signed).pdf")
            .MinSize(Size{w, 0.0f})
            .MaxSize(Size{w, 100000.0f});
    }
    auto& wrap = Ex(page, L"Wrap", L"Wraps to the width it gets; MaxLines ends the last line with an ellipsis, and the glass flows downwards on hover.").Add<Row>();
    wrap.Spacing(28.0f).AlignCross(CrossAlign::Start);
    const wchar_t* para = L"\u5408\u5E76\u6587\u4EF6\u65F6\uFF0C\u4F1A\u6309\u5217\u8868\u987A\u5E8F\u628A\u6BCF\u4E2A\u6587\u4EF6\u7684\u9875\u9762\u62FC\u5728\u4E00\u8D77\uFF1B"
                         L"Page ranges like 1-3,5 pick only those pages, and encrypted files ask for a password first.";
    wrap.Add<lg::Label>(para).Wrap(true).MinSize(Size{260.0f, 0.0f}).MaxSize(Size{260.0f, 100000.0f});
    wrap.Add<lg::Label>(para).Wrap(true).MaxLines(2).Tone(lg::LabelTone::Secondary).MinSize(Size{260.0f, 0.0f}).MaxSize(Size{260.0f, 100000.0f});
}

void PageIconView(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Icon View：库图标的三种玻璃形态——刻痕图标、清透玻璃珠、着色玻璃瓦片。
    auto& plain = Ex(page, L"Glyph", L"A plain library icon in a tone, etched into the glass with a 1px highlight.").Add<Row>();
    plain.Spacing(18.0f).AlignCross(CrossAlign::Center);
    plain.Add<lg::IconView>(lg::Icon::BookOpen01, 24.0f);
    plain.Add<lg::IconView>(lg::Icon::PenTool02, 24.0f).Tone(lg::LabelTone::Secondary);
    plain.Add<lg::IconView>(lg::Icon::Files01, 24.0f).Tone(lg::LabelTone::Tertiary);
    plain.Add<lg::IconView>(lg::Icon::Combine, 24.0f).Tone(lg::LabelTone::Accent);
    plain.Add<lg::IconView>(lg::Icon::Search01, 24.0f).Tone(lg::LabelTone::Danger);
    auto& beads = Ex(page, L"Bead", L"A drop of clear glass holding the icon; it swells under the pointer and magnifies when pressed.").Add<Row>();
    beads.Spacing(16.0f).AlignCross(CrossAlign::Center);
    beads.Add<lg::IconView>(lg::Icon::BookOpen01, 20.0f).Bead().OnClick([] {});
    beads.Add<lg::IconView>(lg::Icon::PenTool02, 20.0f).Bead().OnClick([] {});
    beads.Add<lg::IconView>(lg::Icon::Search01, 20.0f).Bead().OnClick([] {});
    beads.Add<lg::IconView>(lg::Icon::Combine, 20.0f).Bead().Tone(lg::LabelTone::Accent).OnClick([] {});
    beads.Add<lg::IconView>(lg::Icon::Mail01, 26.0f).Bead(13.0f).OnClick([] {});
    auto& tiles = Ex(page, L"Tile", L"Tinted glass behind a white icon: mode switches, file types, empty states. Same swell and spring.").Add<Row>();
    tiles.Spacing(16.0f).AlignCross(CrossAlign::Center);
    tiles.Add<lg::IconView>(lg::Icon::BookOpen01, 20.0f).Tile(Color::Hex(0x6C9BFF, 0.85f));
    tiles.Add<lg::IconView>(lg::Icon::PenTool02, 20.0f).Tile(Color::Hex(0xFB923C, 0.85f));
    tiles.Add<lg::IconView>(lg::Icon::Files01, 20.0f).Tile(Color::Hex(0x34D399, 0.85f));
    tiles.Add<lg::IconView>(lg::Icon::Combine, 20.0f).Tile(Color::Hex(0xA78BFA, 0.85f));
    tiles.Add<lg::IconView>(lg::Icon::Mail01, 28.0f).Tile(Color::Hex(0x0A84FF, 0.9f), 14.0f);
    // 文件管理器（Pulse）的一组：侧栏与命令是刻痕图标，位置用着色玻璃瓦片——颜色与玻璃都由控件给。
    auto& files = Ex(page, L"Files", L"Places and commands of a file manager: etched glyphs, and tinted tiles for places.")
                      .Add<Column>();
    files.Spacing(14.0f).AlignCross(CrossAlign::Start);
    auto& place_glyphs = files.Add<Row>();
    place_glyphs.Spacing(14.0f).AlignCross(CrossAlign::Center);
    for (lg::Icon icon : {lg::Icon::Folder01, lg::Icon::Computer, lg::Icon::Laptop, lg::Icon::HardDrive,
                          lg::Icon::SquareArrowDown02, lg::Icon::File02, lg::Icon::Image01, lg::Icon::Video01,
                          lg::Icon::Headphones, lg::Icon::Star, lg::Icon::History, lg::Icon::RestoreBin,
                          lg::Icon::Globe02})
        place_glyphs.Add<lg::IconView>(icon, 20.0f);
    auto& command_glyphs = files.Add<Row>();
    command_glyphs.Spacing(14.0f).AlignCross(CrossAlign::Center);
    for (lg::Icon icon : {lg::Icon::CenterFocus, lg::Icon::Search01, lg::Icon::Tag01, lg::Icon::Copy, lg::Icon::Scissor01,
                          lg::Icon::ClipboardPaste, lg::Icon::CursorText, lg::Icon::Delete02, lg::Icon::DashboardSquareAdd,
                          lg::Icon::Layout01, lg::Icon::SidebarRight, lg::Icon::SidebarRight01, lg::Icon::AddCircle})
        command_glyphs.Add<lg::IconView>(icon, 20.0f).Tone(lg::LabelTone::Secondary);
    auto& place_tiles = files.Add<Row>();
    place_tiles.Spacing(12.0f).AlignCross(CrossAlign::Center);
    const struct { lg::Icon icon; uint32_t hex; } places[] = {
        {lg::Icon::Folder01, 0x3B82F6}, {lg::Icon::Computer, 0x22B8F0}, {lg::Icon::Laptop, 0x6470FF},
        {lg::Icon::HardDrive, 0x14B8A6}, {lg::Icon::SquareArrowDown02, 0x2F8CFF}, {lg::Icon::File02, 0x3B82F6},
        {lg::Icon::Image01, 0x22C3F0}, {lg::Icon::Video01, 0xA25BFF}, {lg::Icon::Headphones, 0xFF4F9A},
        {lg::Icon::Star, 0xF59E0B}, {lg::Icon::History, 0x6470FF}, {lg::Icon::RestoreBin, 0x14B8A6},
        {lg::Icon::Delete02, 0xEF4444}};
    for (const auto& p : places) place_tiles.Add<lg::IconView>(p.icon, 18.0f).Tile(Color::Hex(p.hex, 0.85f), 9.0f);
    auto& sizes = Ex(page, L"Sizes").Add<Row>();
    sizes.Spacing(18.0f).AlignCross(CrossAlign::Center);
    for (float s : {12.0f, 16.0f, 20.0f, 24.0f, 32.0f}) sizes.Add<lg::IconView>(lg::Icon::Users, s);
    for (float s : {14.0f, 18.0f, 24.0f}) sizes.Add<lg::IconView>(lg::Icon::Users, s).Bead(s * 0.5f);
}

void PageDivider(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Divider：刻进玻璃的接缝（暗线 + 高光，两端渐隐）；带标签时中间浮着一颗轻玻璃胶囊。
    auto& f = Ex(page, L"Seam", L"A groove cut into the glass: a shaded wall and a lit wall, fading out at both ends.", 300.0f);
    auto& card = f.Add<lg::Card>();
    card.Radius(22.0f).MinSize(Size{340.0f, 0.0f}).MaxSize(Size{340.0f, 100000.0f});
    auto& list = card.Add<Column>();
    list.Spacing(10.0f).Padding(18.0f, 16.0f);
    list.Add<lg::Label>(L"\u7F29\u7565\u56FE");
    list.Add<lg::Divider>();
    list.Add<lg::Label>(L"\u76EE\u5F55");
    list.Add<lg::Divider>().Inset(24.0f);
    list.Add<lg::Label>(L"\u6279\u6CE8");
    list.Add<lg::Divider>().Strong(true);
    list.Add<lg::Label>(L"\u641C\u7D22");
    auto& g = Ex(page, L"With a label", L"A light capsule of clear glass floats on the seam; the groove fades out on either side.").Add<Column>();
    g.Spacing(18.0f).MinSize(Size{420.0f, 0.0f}).MaxSize(Size{420.0f, 100000.0f});
    g.Add<lg::Divider>(std::wstring_view{L"\u4ECA\u5929"});
    g.Add<lg::Divider>(std::wstring_view{L"Earlier this week"});
    auto& vf = Ex(page, L"Vertical", L"Between groups in a toolbar.");
    auto& bar = vf.Add<lg::Card>();
    bar.Radius(20.0f);
    auto& row = bar.Add<Row>();
    row.Spacing(14.0f).AlignCross(CrossAlign::Stretch).Padding(16.0f, 10.0f).MinSize(Size{0.0f, 44.0f});
    row.Add<lg::IconView>(lg::Icon::BookOpen01, 18.0f);
    row.Add<lg::IconView>(lg::Icon::PenTool02, 18.0f);
    row.Add<lg::Divider>(true);
    row.Add<lg::Label>(L"55%");
    row.Add<lg::Divider>(true).Inset(4.0f);
    row.Add<lg::Label>(L"1 / 4").Tone(lg::LabelTone::Secondary);
}

void PageScroll(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Scroll：滚动条是一根细磨砂胶囊，指针靠近或拖动时鼓成清透玻璃透镜。
    auto& f = Ex(page, L"Vertical", L"Swells under the pointer and turns into a clear lens while you drag it; flings stretch it, ends squash it.", 320.0f);
    auto& card = f.Add<lg::Card>();
    card.Radius(24.0f).MinSize(Size{340.0f, 280.0f}).MaxSize(Size{340.0f, 280.0f});
    auto& sc = card.Add<lg::Scroll>();
    sc.Grow();
    auto& rows = sc.Add<Column>();
    rows.Spacing(0.0f).Padding(16.0f, 8.0f);
    static const wchar_t* names[] = {L"\u5E74\u5EA6\u62A5\u544A 2026.pdf", L"Contract \u2014 signed.pdf", L"\u8BBA\u6587\u521D\u7A3F v3.pdf",
                                     L"Invoice 0042.pdf", L"\u4F1A\u8BAE\u7EAA\u8981.pdf", L"Floor plan.pdf"};
    for (int i = 0; i < 30; ++i) {
        auto& row = rows.Add<Row>();
        row.Spacing(10.0f).AlignCross(CrossAlign::Center).MinSize(Size{0.0f, 40.0f});
        row.Add<lg::IconView>(lg::Icon::Files01, 16.0f).Tone(lg::LabelTone::Secondary);
        row.Add<lg::Label>(names[i % 6]).Grow();
        row.Add<lg::Label>(std::to_wstring(2 + (i * 7) % 40) + L" \u9875", lg::TextRole::Caption).Tone(lg::LabelTone::Tertiary);
        if (i < 29) rows.Add<lg::Divider>();
    }
    auto& pf = Ex(page, L"Progress", L"Fills the track behind the knob, like the slider: how far you have read.", 320.0f);
    auto& pcard = pf.Add<lg::Card>();
    pcard.Radius(24.0f).MinSize(Size{340.0f, 240.0f}).MaxSize(Size{340.0f, 240.0f});
    auto& psc = pcard.Add<lg::Scroll>();
    psc.Progress(Color::Hex(0x3291FF)).Grow();
    auto& prose = psc.Add<Column>();
    prose.Padding(18.0f, 14.0f);
    std::wstring longtext;
    for (int i = 0; i < 6; ++i) longtext += L"\u5408\u5E76\u6587\u4EF6\u65F6\uFF0C\u4F1A\u6309\u5217\u8868\u987A\u5E8F\u628A\u6BCF\u4E2A\u6587\u4EF6\u7684\u9875\u9762\u62FC\u5728\u4E00\u8D77\u3002Page ranges like 1-3,5 pick only those pages. ";
    prose.Add<lg::Label>(longtext).Wrap(true).MaxSize(Size{290.0f, 100000.0f});
    auto& h = Ex(page, L"Horizontal", L"The same knob along the bottom edge.", 160.0f);
    auto& strip = h.Add<lg::Scroll>();
    strip.Vertical(false).Horizontal(true);
    strip.MinSize(Size{420.0f, 92.0f}).MaxSize(Size{420.0f, 92.0f});
    auto& tiles = strip.Add<Row>();
    tiles.Spacing(12.0f).AlignCross(CrossAlign::Center).Padding(4.0f, 8.0f);
    static const unsigned colors[] = {0x6C9BFF, 0xFB923C, 0x34D399, 0xA78BFA, 0xF472B6, 0x22D3EE};
    for (int i = 0; i < 16; ++i) tiles.Add<lg::IconView>(lg::Icon::Files01, 20.0f).Tile(Color::Hex(colors[i % 6], 0.85f), 16.0f);
}

void PageList(lg::Window&, lg::Column& page) {
    using namespace lg;
    // List：选中行是一块凸起的磨砂胶囊；换行时它化成清透透镜滑过去，弯折经过的行。
    static const wchar_t* names[] = {L"\u5E74\u5EA6\u62A5\u544A 2026.pdf", L"Contract \u2014 signed.pdf", L"\u8BBA\u6587\u521D\u7A3F v3.pdf",
                                     L"Invoice 0042.pdf", L"\u4F1A\u8BAE\u7EAA\u8981.pdf", L"Floor plan.pdf", L"Scan 2026-11-28.pdf"};
    static const wchar_t* folders[] = {L"Documents \u203A Work", L"Downloads", L"Documents \u203A Thesis", L"Documents \u203A Bills",
                                       L"Desktop", L"Documents \u203A Home", L"Scans"};
    static const lg::Icon icons[] = {lg::Icon::Pdf02, lg::Icon::Pdf02, lg::Icon::Doc02, lg::Icon::Pdf02, lg::Icon::Txt02, lg::Icon::Image01, lg::Icon::Pdf02};
    auto& f = Ex(page, L"Files", L"Click or use the arrow keys: the selection becomes a clear lens while it travels and lands with a soft glow.", 380.0f);
    auto& card = f.Add<lg::Card>();
    card.Radius(24.0f).MinSize(Size{380.0f, 340.0f}).MaxSize(Size{380.0f, 340.0f});
    auto& list = card.Add<lg::List>();
    list.Grow();
    for (int i = 0; i < 40; ++i) {
        list.Add(icons[i % 7], names[i % 7], folders[i % 7], std::to_wstring(2 + (i * 7) % 40) + L" \u9875");
    }
    list.Select(2);

    auto& big = Ex(page, L"100,000 rows", L"Virtualized: only the rows in view are laid out and drawn.", 300.0f);
    auto& bcard = big.Add<lg::Card>();
    bcard.Radius(24.0f).MinSize(Size{380.0f, 260.0f}).MaxSize(Size{380.0f, 260.0f});
    auto& many = bcard.Add<lg::List>();
    many.Grow();
    std::vector<lg::ListItem> items;
    items.reserve(100000);
    for (int i = 0; i < 100000; ++i) {
        items.push_back({lg::Icon::File01, L"Page " + std::to_wstring(i + 1), {}, std::to_wstring((i * 37) % 900 + 12) + L" KB"});
    }
    many.Items(std::move(items)).SelectionTint(Color::Hex(0x3291FF)).Select(0);

    auto& e = Ex(page, L"Empty", L"Nothing to show: a clear glass bead holds the icon.", 260.0f);
    auto& ecard = e.Add<lg::Card>();
    ecard.Radius(24.0f).MinSize(Size{380.0f, 220.0f}).MaxSize(Size{380.0f, 220.0f});
    auto& none = ecard.Add<lg::List>();
    none.Grow();
    none.Empty(lg::Icon::Search01, L"No matching files", L"Try a different word, or open a folder.");
}

void PageTree(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Tree：子行从父行底下流出，导槽随之往下灌；选中与 List 同一块玻璃。
    auto& f = Ex(page, L"Outline", L"Click a chevron, or use \u2190 \u2192: children flow out from under their parent and a groove fills down beside them.", 440.0f);
    auto& card = f.Add<lg::Card>();
    card.Radius(24.0f).MinSize(Size{360.0f, 400.0f}).MaxSize(Size{360.0f, 400.0f});
    auto& t = card.Add<lg::Tree>();
    t.Grow();
    const int R = lg::Tree::kRoot;
    t.Add(R, L"Abstract", L"1");
    const int c1 = t.Add(R, L"1  Introduction", L"3");
    t.Add(c1, L"1.1  Motivation", L"3");
    const int c12 = t.Add(c1, L"1.2  Contributions", L"5");
    t.Add(c1, L"1.3  Outline of the thesis", L"6");
    const int c2 = t.Add(R, L"2  Related work", L"8");
    const int c21 = t.Add(c2, L"2.1  Liquid interfaces", L"8");
    t.Add(c21, L"2.1.1  Refraction models", L"9");
    t.Add(c21, L"2.1.2  Metaballs and smooth-min", L"12");
    t.Add(c2, L"2.2  Glass in desktop UI", L"15");
    const int c3 = t.Add(R, L"3  Method", L"19");
    for (const wchar_t* s : {L"3.1  Optics", L"3.2  Springs", L"3.3  Fusion", L"3.4  Rendering"}) t.Add(c3, s, L"20");
    const int c4 = t.Add(R, L"4  Evaluation", L"41");
    t.Add(c4, L"4.1  Study design", L"41");
    t.Add(c4, L"4.2  Results", L"47");
    t.Add(R, L"5  Conclusion", L"55");
    t.Add(R, L"References", L"58");
    t.Expand(c1).Expand(c2).Expand(c21).Select(c12);

    auto& b = Ex(page, L"Folders", L"With icons and a tinted selection.", 340.0f);
    auto& bcard = b.Add<lg::Card>();
    bcard.Radius(24.0f).MinSize(Size{360.0f, 300.0f}).MaxSize(Size{360.0f, 300.0f});
    auto& ft = bcard.Add<lg::Tree>();
    ft.Grow();
    ft.SelectionTint(Color::Hex(0x3291FF));
    const int docs = ft.Add(R, L"Documents", {}, lg::Icon::Folder01);
    const int work = ft.Add(docs, L"Work", {}, lg::Icon::Folder01);
    ft.Add(work, L"Contract \u2014 signed.pdf", L"9 \u9875", lg::Icon::Pdf02);
    const int rep = ft.Add(work, L"\u5E74\u5EA6\u62A5\u544A 2026.pdf", L"42 \u9875", lg::Icon::Pdf02);
    const int thesis = ft.Add(docs, L"Thesis", {}, lg::Icon::Folder01);
    ft.Add(thesis, L"\u8BBA\u6587\u521D\u7A3F v3.docx", L"58 \u9875", lg::Icon::Doc02);
    ft.Add(thesis, L"Figures", {}, lg::Icon::Folder01);
    const int dl = ft.Add(R, L"Downloads", {}, lg::Icon::Download01);
    ft.Add(dl, L"Invoice 0042.pdf", L"2 \u9875", lg::Icon::Pdf02);
    ft.Add(dl, L"Floor plan.pdf", L"1 \u9875", lg::Icon::Image01);
    ft.Add(R, L"Scans", {}, lg::Icon::Folder01);
    ft.Expand(docs).Expand(work).Select(rep);
}

void PageSplitter(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Splitter：接缝刻进玻璃，握柄是 Slider 的磨砂药丸，拖动时变清透透镜。
    auto& f = Ex(page, L"Side by side", L"Drag the seam: the grip turns into a clear lens. Drag the sidebar past half its minimum and it collapses; double-click the seam to restore.", 360.0f);
    auto& card = f.Add<lg::Card>();
    card.Radius(24.0f).MinSize(Size{640.0f, 320.0f}).MaxSize(Size{640.0f, 320.0f});
    auto& sp = card.Add<lg::Splitter>();
    sp.Ratio(0.34f).MinSizes(150.0f, 240.0f).Collapsible(true, false).Grow();
    auto& side = sp.Add<lg::List>();
    for (int i = 1; i <= 24; ++i) side.Add(lg::Icon::File01, L"Page " + std::to_wstring(i), {}, std::to_wstring(i));
    side.Select(0);
    auto& doc = sp.Add<Column>();
    doc.Padding(24.0f, 20.0f).Spacing(10.0f);
    doc.Add<lg::Label>(L"\u5E74\u5EA6\u62A5\u544A 2026", lg::TextRole::Title);
    doc.Add<lg::Label>(L"Merging keeps each file's pages in list order. Page ranges like 1-3,5 pick only those pages; the rest are skipped.")
        .Wrap(true).Tone(lg::LabelTone::Secondary).MaxSize(Size{340.0f, 1000.0f});

    auto& v = Ex(page, L"Stacked", L"A horizontal seam; the bottom pane collapses when dragged near the edge.", 320.0f);
    auto& vcard = v.Add<lg::Card>();
    vcard.Radius(24.0f).MinSize(Size{640.0f, 280.0f}).MaxSize(Size{640.0f, 280.0f});
    auto& vs = vcard.Add<lg::Splitter>();
    vs.Vertical(true).Ratio(0.6f).MinSizes(100.0f, 80.0f).Collapsible(false, true).Grow();
    auto& top = vs.Add<Column>();
    top.Padding(24.0f, 18.0f);
    top.Add<lg::Label>(L"Document", lg::TextRole::Subtitle);
    auto& bottom = vs.Add<Column>();
    bottom.Padding(24.0f, 14.0f).Spacing(6.0f);
    bottom.Add<lg::Label>(L"Comments", lg::TextRole::Subtitle);
    bottom.Add<lg::Label>(L"3 open \u00B7 12 resolved", lg::TextRole::Caption).Tone(lg::LabelTone::Tertiary);
}

void PageToolbar(lg::Window&, lg::Column& page) {
    using namespace lg;
    // Toolbar：面玻璃胶囊；工具组是一颗会流动的强调色液珠，打开的开关凝出实色玻璃，相邻的融成一块。
    auto& f = Ex(page, L"Editor", L"Tools flow as one drop; toggles condense, and neighbours that are both on fuse.", 120.0f);
    auto& tb = f.Add<lg::Toolbar>();
    tb.Button(lg::Icon::Undo02, L"", [] { GalleryToast(L"Undo"); }, L"Undo");
    tb.Button(lg::Icon::Redo02, L"", [] { GalleryToast(L"Redo"); }, L"Redo");
    tb.Separator();
    tb.Choice(0, lg::Icon::Hand, L"", true, [] { GalleryToast(L"Hand"); }, L"Hand");
    tb.Choice(0, lg::Icon::Cursor01, L"", false, [] { GalleryToast(L"Select"); }, L"Select");
    tb.Choice(0, lg::Icon::Highlighter, L"", false, [] { GalleryToast(L"Highlight"); }, L"Highlight");
    tb.Choice(0, lg::Icon::PenTool02, L"", false, [] { GalleryToast(L"Draw"); }, L"Draw");
    tb.Separator();
    tb.Toggle(lg::Icon::Underline, L"", true, {}, L"Underline");
    tb.Toggle(lg::Icon::Strikethrough, L"", true, {}, L"Strikethrough");
    tb.Toggle(lg::Icon::Text, L"", false, {}, L"Text box");
    tb.Separator();
    tb.Button(lg::Icon::Share08, L"Share", [] { GalleryToast(L"Share"); });
    auto& g = Ex(page, L"Overflow", L"When the strip is too narrow, the rest folds into \u2026 and opens as a glass menu.", 120.0f);
    auto& narrow = g.Add<lg::Toolbar>();
    narrow.MaxSize(Size{300.0f, 100.0f});
    narrow.Button(lg::Icon::ZoomIn, L"125%", [] { GalleryToast(L"Zoom"); });
    narrow.Separator();
    narrow.Choice(1, lg::Icon::Rows3, L"", true, {}, L"Continuous");
    narrow.Choice(1, lg::Icon::LayoutGrid, L"", false, {}, L"Grid");
    narrow.Separator();
    narrow.Button(lg::Icon::Printer, L"Print", [] { GalleryToast(L"Print"); });
    narrow.Button(lg::Icon::Download01, L"Download", [] { GalleryToast(L"Download"); });
    narrow.Toggle(lg::Icon::Moon, L"Night", false, [](bool on) { GalleryToast(on ? L"Night on" : L"Night off"); });
    auto& c = Ex(page, L"Compact with labels", L"36 DIP tall; text items and a group of two.", 110.0f);
    auto& cb = c.Add<lg::Toolbar>();
    cb.Compact(true);
    cb.Choice(0, lg::Icon::List, L"List", true, {});
    cb.Choice(0, lg::Icon::LayoutGrid, L"Grid", false, {});
    cb.Separator();
    cb.Button(lg::Icon::Plus, L"New", [] { GalleryToast(L"New"); });
    cb.Button(lg::Icon::Delete02, L"", [] { GalleryToast(L"Delete"); }, L"Delete");
}

void PageStatusBar(lg::Window&, lg::Column& page) {
    using namespace lg;
    // StatusBar：浮在页面上的面玻璃胶囊；可点项下一颗清透玻璃珠滑动。
    auto& f = Ex(page, L"Reader", L"Hover the zoom and fit items: a drop of clear glass slides between them. The buttons send progress and a message.", 220.0f);
    auto& col = f.Add<Column>();
    col.Spacing(16.0f).MinSize(Size{660.0f, 0.0f}).MaxSize(Size{660.0f, 100000.0f});
    auto& sb = col.Add<lg::StatusBar>();
    sb.Add(L"\u7B2C 3 / 58 \u9875", lg::StatusBar::Side::Left, lg::Icon::BookOpen01);
    sb.Add(L"1,204 \u5B57", lg::StatusBar::Side::Left);
    sb.Add(L"\u5DF2\u540C\u6B65", lg::StatusBar::Side::Left, lg::Icon::Cloud);
    sb.Add(L"", lg::StatusBar::Side::Right, lg::Icon::SidebarLeft, [] {});
    sb.Add(L"\u9002\u5408\u5BBD\u5EA6", lg::StatusBar::Side::Right, lg::Icon::FitToScreen, [] {});
    sb.Add(L"125%", lg::StatusBar::Side::Right, lg::Icon::ZoomIn, [] {});
    auto& row = col.Add<Row>();
    row.Spacing(10.0f);
    lg::StatusBar* bar = &sb;
    row.Add<lg::Button>(L"Save").OnClick([bar] { bar->Progress(0.7f).Message(L"\u6B63\u5728\u4FDD\u5B58\u2026", 1.6f); });
    row.Add<lg::Button>(L"Done").OnClick([bar] { bar->Progress(-1.0f).Message(L"\u5DF2\u4FDD\u5B58\u5230 \u5E74\u5EA6\u62A5\u544A 2026.pdf", 2.4f, lg::Icon::Check); });

    auto& g = Ex(page, L"Progress", L"A liquid line along the bottom edge, with a glowing bead at its head.", 120.0f);
    auto& sb2 = g.Add<lg::StatusBar>();
    sb2.MinSize(Size{660.0f, 0.0f}).MaxSize(Size{660.0f, 100.0f});
    sb2.Add(L"\u6B63\u5728\u8BC6\u522B\u6587\u5B57\uFF08OCR\uFF09", lg::StatusBar::Side::Left, lg::Icon::ZoomInArea);
    sb2.Add(L"24 / 58", lg::StatusBar::Side::Right);
    sb2.Progress(0.42f);
}

void PageDocTabs(lg::Window&, lg::Column& page) {
    using namespace lg;
    // DocTabs：选中玻璃流动；关闭留下一滴玻璃被吸走；+ 新建。
    auto& f = Ex(page, L"Documents", L"Click to switch, hover for the close bead, + opens a new one. Delete / Ctrl+W closes.", 150.0f);
    auto& tabs = f.Add<lg::DocTabs>();
    tabs.Add(L"Annual report 2026.pdf", lg::Icon::Pdf02);
    tabs.Add(L"Contract draft.pdf", lg::Icon::Pdf02);
    tabs.Add(L"Invoice 0142.pdf", lg::Icon::Pdf02);
    tabs.Add(L"Notes.pdf", lg::Icon::Pdf02);
    tabs.Modified(1, true);
    auto& status = f.Add<LiveText>(480.0f);
    status.SetText(L"Annual report 2026.pdf");
    auto* tp = &tabs;
    auto* sp = &status;
    tabs.OnSelect([tp, sp](int i) { sp->SetText(std::wstring(tp->TitleOf(i))); });
    tabs.OnClose([tp, sp](int) { if (tp->Count() == 1) sp->SetText(L"No documents open"); return true; });
    tabs.OnAdd([tp] {
        static int n = 1;
        tp->Add(L"Untitled " + std::to_wstring(n++) + L".pdf", lg::Icon::File01, true);
    });
}

void PageOverlay(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // Overlay：内容在下，浮动玻璃钉在九宫格上；Reveal 朝边滑出并淡出。
    auto& f = Ex(page, L"Floating tools", L"Tools pinned over the content. Hide them: they slide out past their own edge and fade.", 0.0f);
    auto& ov = f.Add<lg::Overlay>();
    ov.MinSize(Size{0.0f, 300.0f});
    auto& doc = ov.Add<Column>();
    doc.Spacing(10.0f).Padding(28.0f, 24.0f);
    doc.Add<PageText>(L"3  Method", 20.0f, 600);
    doc.Add<PageText>(L"We sample the backdrop through a lens whose bend follows the rim of the shape,", 14.0f, 400, PageText::Tone::Muted);
    doc.Add<PageText>(L"then add a soft highlight where the light enters. Neighbouring pieces of glass", 14.0f, 400, PageText::Tone::Muted);
    doc.Add<PageText>(L"merge with a smooth minimum, so two drops pulled close share one surface.", 14.0f, 400, PageText::Tone::Muted);
    auto& tools = ov.Add<lg::ButtonGroup>()
                      .IconItem(lg::Icon::Cursor01, L"Select", [&w] { GalleryToast(L"Select"); })
                      .IconItem(lg::Icon::Hand, L"Pan", [&w] { GalleryToast(L"Pan"); })
                      .Split()
                      .IconItem(lg::Icon::Highlighter, L"Highlight", [&w] { GalleryToast(L"Highlight"); })
                      .IconItem(lg::Icon::Pencil, L"Draw", [&w] { GalleryToast(L"Draw"); })
                      .IconItem(lg::Icon::Text, L"Text", [&w] { GalleryToast(L"Text"); })
                      .Split()
                      .IconItem(lg::Icon::ZoomOut, L"Zoom out", [&w] { GalleryToast(L"Zoom out"); })
                      .IconItem(lg::Icon::ZoomIn, L"Zoom in", [&w] { GalleryToast(L"Zoom in"); });
    auto& chip = ov.Add<lg::Chip>(L"Page 3 / 12", lg::Icon::BookOpen01);
    ov.Pin(tools, lg::Place::Bottom, 16.0f, 18.0f).Pin(chip, lg::Place::TopRight, 18.0f, 18.0f);
    auto& row = f.Add<Row>();
    row.Spacing(10.0f);
    auto* o = &ov;
    auto* t = &tools;
    auto* c = &chip;
    row.Add<lg::Button>(L"Toggle tools").OnClick([o, t] { o->Reveal(*t, !o->Revealed(*t)); });
    row.Add<lg::Button>(L"Toggle page chip").OnClick([o, c] { o->Reveal(*c, !o->Revealed(*c)); });
}

void PageContextMenu(lg::Window& w, lg::Column& page) {
    using namespace lg;
    // ContextMenu：右键处凝出一滴玻璃，长成菜单；快捷键列、勾选项、子菜单。
    auto& f = Ex(page, L"Right-click", L"Right-click anywhere in the box: a drop of glass condenses under the pointer and grows into the menu.", 0.0f);
    auto& area = f.Add<lg::ContextArea>();
    area.MinSize(Size{0.0f, 280.0f});
    auto& doc = area.Add<Column>();
    doc.Spacing(10.0f).Padding(28.0f, 24.0f);
    doc.Add<PageText>(L"Page 3 of 12", 20.0f, 600);
    doc.Add<PageText>(L"Right-click on the text, a margin, anywhere. Press Esc or click outside to close.", 14.0f, 400, PageText::Tone::Muted);
    auto& said = f.Add<LiveText>(480.0f);
    said.SetText(L"Nothing chosen yet");
    auto* sp = &said;
    auto say = [sp](const wchar_t* t) { return [sp, t] { sp->SetText(t); }; };
    area.Menu()
        .Item(L"Copy", lg::Icon::Copy, say(L"Copy"), false, L"Ctrl+C")
        .Item(L"Highlight", lg::Icon::Highlighter, say(L"Highlight"), false, L"H")
        .Item(L"Add note", lg::Icon::NotepadText, say(L"Add note"), false, L"N")
        .Separator()
        .Sub(L"Rotate page", lg::Icon::None)
        .Item(L"Clockwise", lg::Icon::None, say(L"Rotate clockwise"), false, L"Ctrl+]")
        .Item(L"Counter-clockwise", lg::Icon::None, say(L"Rotate counter-clockwise"), false, L"Ctrl+[")
        .EndSub()
        .CheckItem(L"Show thumbnails", true, [sp](bool on) { sp->SetText(on ? L"Thumbnails on" : L"Thumbnails off"); })
        .Separator()
        .Item(L"Delete page", lg::Icon::None, say(L"Delete page"), true, L"Del");
    (void)w;
}

lg::WindowFrame* g_frame = nullptr;

void PageWindowFrame(lg::Window&, lg::Column& page) {
    using namespace lg;
    // WindowFrame：看本窗口顶部——透明标题区 + 三颗会融合的玻璃珠。
    auto& f = Ex(page, L"This window", L"The top edge of this window. Hover the beads: one swells, its neighbours fuse in, close floods red.", 160.0f);
    auto& row = f.Add<Row>();
    row.Spacing(10.0f);
    row.Add<lg::Button>(L"Maximize / restore").OnClick([] { if (g_frame) g_frame->ToggleMaximize(); });
    row.Add<lg::Button>(L"Minimize").OnClick([] { if (g_frame) g_frame->Minimize(); });
}

#include "workspace_page.h"
#include "editor_page.h"
#include "grid_page.h"
#include "surface_page.h"

const PageSpec kPages[] = {
    {L"Workbench", L"workspace", L"Forms & Settings", L"Switch between sheet, output options and history without losing what you are editing.", PageWorkspace},
    {nullptr, L"editors", L"Inputs & Pickers", L"Pick a layer from history, type exact sizes, or add several commands at once.", PageEditors},
    {nullptr, L"data-grid", L"Data Tables", L"Check sheet names, choose paper sizes and follow plot progress in one table.", PageDataGrid},
    {nullptr, L"collections", L"Groups & Folders", L"Commands grouped by purpose, sheets browsed by folder.", PageCollections},
    {nullptr, L"surfaces", L"Drawers & Dialogs", L"Adjust options in a drawer, confirm in a dialog, follow task progress.", PageSurfaces},
    {L"Actions", L"button", L"Button", L"A pill of liquid glass: clear or tinted, four sizes, optional icon.", PageButton},
    {nullptr, L"action-button", L"Action Button", L"Runs an async action in place: pending, success or error.", PageActionButton},
    {nullptr, L"button-group", L"Button Group", L"Several actions sharing one piece of glass.", PageButtonGroup},
    {nullptr, L"split-button", L"Split Button", L"A main action and a menu, one drop pinched in two.", PageSplitButton},
    {L"Inputs", L"input", L"Input", L"A glass text field with label, icons, clear droplet and validation.", PageInput},
    {nullptr, L"textarea", L"Textarea", L"Multi-line text that grows with what you write.", PageTextarea},
    {nullptr, L"stepper", L"Stepper", L"Nudge a number up or down; it rolls like an odometer.", PageStepper},
    {nullptr, L"search", L"Search", L"Search across layers; results grow out of the field.", PageSearch},
    {nullptr, L"auto-suggest", L"Auto Suggest", L"A field whose suggestions pour out of its lower lip.", PageAutoSuggest},
    {nullptr, L"select", L"Select", L"Pick one option from a list that swells out of the trigger.", PageSelect},
    {nullptr, L"checkbox", L"Checkbox", L"A glass cap that swells over the box while pressed.", PageCheckbox},
    {nullptr, L"radio-group", L"Radio Group", L"One choice out of several; the cap slides to it.", PageRadio},
    {nullptr, L"switch", L"Switch", L"On or off; the knob becomes a lens while it moves.", PageSwitch},
    {nullptr, L"slider", L"Slider", L"A value on a track, with a lens for a thumb.", PageSlider},
    {nullptr, L"range-slider", L"Range Slider", L"A span on a track: two thumbs of the same liquid.", PageRangeSlider},
    {nullptr, L"rating", L"Rating", L"Stars as drops of amber glass that condense as the level rises.", PageRating},
    {nullptr, L"gauge", L"Gauge", L"A ring of liquid that pours to the value, with a glass bead at its head.", PageGauge},
    {nullptr, L"timeline", L"Timeline", L"Liquid pours down a groove to the current stop; a glass pill glides to the selection.", PageTimeline},
    {nullptr, L"chart", L"Chart", L"Area and bar charts whose liquid flows in waves; a glass readout glides along the data.", PageChart},
    {nullptr, L"slide-to-confirm", L"Slide to Confirm", L"Drag the knob to the end to confirm.", PageSlide},
    {nullptr, L"date-reel", L"Date Reel", L"Spin reels to pick a date and time.", PageDateReel},
    {nullptr, L"time-picker", L"Time Picker", L"A dial where the chosen hour is a drop that flows along the ring.", PageTimePicker},
    {nullptr, L"calendar", L"Calendar", L"A month on frosted glass; the chosen day is a drop that flows.", PageCalendar},
    {nullptr, L"date-picker", L"Date Picker", L"A field that pours out a month on frosted glass.", PageDatePicker},
    {nullptr, L"color-picker", L"Color Picker", L"A tinted bead; the panel flows out of it and back.", PageColorPicker},
    {nullptr, L"drop-zone", L"Drop Zone", L"A shallow basin of glass; files dropped in fill it with liquid.", PageDropZone},
    {nullptr, L"teaching-tip", L"Teaching Tip", L"A bead condenses by a control and a pane of advice flows out of it.", PageTeachingTip},
    {L"Navigation", L"navigation-view", L"Navigation View", L"A pane of glass for the places in an app; the selection flows down its edge.", PageNavigationView},
    {nullptr, L"tabs", L"Tabs", L"A glass lens that slides between options.", PageTabs},
    {nullptr, L"segmented", L"Segmented", L"Options in a track; the choice is a drop of glass.", PageSegmented},
    {nullptr, L"steps", L"Steps", L"Progress through a flow; liquid pours along a groove from step to step.", PageSteps},
    {nullptr, L"breadcrumb", L"Breadcrumb", L"Where you are; a glass capsule follows the pointer.", PageBreadcrumb},
    {nullptr, L"pagination", L"Pagination", L"Move between pages; the current one turns to glass in motion.", PagePagination},
    {L"Overlays", L"dropdown-menu", L"Dropdown Menu", L"A menu that opens over its trigger.", PageDropdown},
    {nullptr, L"menu", L"Menu", L"The button's own glass grows into the menu.", PageMenu},
    {nullptr, L"popover", L"Popover", L"A small panel of choices anchored to a button.", PagePopover},
    {nullptr, L"flyout", L"Flyout", L"A pane of frosted glass that pours out of its button and holds any controls.", PageFlyout},
    {nullptr, L"dialog", L"Dialog", L"The page dims and a glass panel springs up.", PageDialog},
    {nullptr, L"tooltip", L"Tooltip", L"A short label that fades in next to a control.", PageTooltip},
    {L"Feedback", L"toast", L"Toast", L"Notifications that stack and expand into a list.", PageToast},
    {nullptr, L"info-bar", L"Info Bar", L"A message that stays in the page until it is closed.", PageInfoBar},
    {nullptr, L"progress", L"Progress & Spinner", L"Show that work is happening, with or without a known end.", PageProgress},
    {L"Display", L"badge", L"Badge", L"A small running label stuck to the corner of things.", PageBadge},
    {nullptr, L"kbd", L"Kbd", L"Shortcuts as little keys of glass that go down when you press them.", PageKbd},
    {nullptr, L"card", L"Card", L"A live glass surface over moving content.", PageCard},
    {nullptr, L"carousel", L"Carousel", L"Pictures in a rounded frame with glass floating over them.", PageCarousel},
    {nullptr, L"accordion", L"Accordion", L"Sections that open and close in place.", PageAccordion},
    {nullptr, L"avatar", L"Avatar", L"People as glass beads, alone or in a fused group.", PageAvatar},
    {nullptr, L"chip", L"Chip / Tag", L"Small glass labels to filter, tag and remove.", PageChip},
    {L"Content", L"label", L"Label", L"Page text in a tone; when it is cut short, a pane of glass flows out of it with the rest.", PageLabel},
    {nullptr, L"icon-view", L"Icon View", L"A library icon on its own, in a drop of clear glass, or on a tinted glass tile.", PageIconView},
    {nullptr, L"list", L"List", L"Rows of things; the selection is a drop of glass that slides between them.", PageList},
    {nullptr, L"tree", L"Tree", L"An outline; children flow out from under their parent.", PageTree},
    {nullptr, L"context-menu", L"Context Menu", L"Right-click: a drop condenses under the pointer and grows into a menu.", PageContextMenu},
    {nullptr, L"overlay", L"Overlay", L"Glass pinned over content, sliding away when not needed.", PageOverlay},
    {nullptr, L"doc-tabs", L"Document Tabs", L"Closable tabs: a drop of glass flows to the selection.", PageDocTabs},
    {nullptr, L"window-frame", L"Window Frame", L"The window's own top edge, in glass.", PageWindowFrame},
    {nullptr, L"splitter", L"Splitter", L"A seam cut into the glass, with the slider's knob as its grip.", PageSplitter},
    {nullptr, L"toolbar", L"Toolbar", L"A strip of glass for commands, tools and toggles.", PageToolbar},
    {nullptr, L"status-bar", L"Status Bar", L"A floating strip of glass for the state of things.", PageStatusBar},
    {nullptr, L"scroll", L"Scroll", L"A clipped view whose bar is the slider's glass knob.", PageScroll},
    {nullptr, L"divider", L"Divider", L"A groove cut into the glass; a label floats on it as a glass capsule.", PageDivider},
    {L"Effects", L"sweep", L"Sweep", L"A wave of colour that turns the page from a button.", PageSweep},
    {nullptr, L"lens", L"Lens", L"The glass lens on its own, with custom highlights.", PageLens},
};

void Build(lg::Window& w, const std::wstring& image, bool motion, int optics, std::wstring_view start) {
    using namespace lg;
    auto& host = w.Root().Add<lg::GlassHost>();
    st.host = &host;
    host.Grow(1.0f);
    host.Scheme(st.scheme);
    if (!image.empty()) host.BackdropImage(image);
    else ApplyBackdrop(st);
    host.BackdropMotion(motion);
    host.Material(OpticsMaterial(optics));

    // 玻璃窗口框：代替黑色标题条，背景一直铺到窗口顶。
    auto& frame = host.Add<lg::WindowFrame>(w);
    frame.Icon(lg::Icon::Layers01).Title(L"Gallery");
    if (auto img = lg::IconImage::FromIcoResource(2); !img.Empty()) frame.Icon(std::move(img));   // 彩色应用图标
    g_frame = &frame;

    auto& shell = host.Add<Row>();
    shell.Grow(1.0f).AlignCross(CrossAlign::Stretch);

    // 侧栏：品牌 + 分组目录（目录自己滚动）。
    auto& side = shell.Add<SideBar>();
    side.MinSize(Size{248.0f, 0.0f}).MaxSize(Size{248.0f, 100000.0f});
    auto& brand = side.Add<Row>();
    brand.Spacing(10.0f).AlignCross(CrossAlign::Center).Padding(24.0f, 22.0f);
    brand.Add<PageText>(L"Liquid Glass UI", 20.0f, 400, PageText::Tone::Fg, L"Cal Sans");
    // 品牌徽章静止：它在每一页都看得见，跑马灯会让整个画廊每秒重画 55 帧、永远不空闲（徽章页照常演示流动）。
    brand.Add<lg::Badge>(L"v0.3").Speed(0.0f);
    auto& nav_scroll = side.Add<lg::Scroll>();
    nav_scroll.Grow(1.0f);
    gal.nav_scroll = &nav_scroll;
    auto& nav = nav_scroll.Add<Column>();
    nav.Padding(12.0f, 4.0f).Spacing(2.0f);

    // 右侧：顶栏 + 页面（同一时间只显示一页）。
    auto& main = shell.Add<Column>();
    main.Grow(1.0f).AlignCross(CrossAlign::Stretch);
    auto& bar = main.Add<TopBar>();
    bar.Spacing(12.0f).AlignCross(CrossAlign::Center).Padding(32.0f, 14.0f);
    bar.Add<PageText>(L"Components", 14.0f, 500, PageText::Tone::Muted);
    // 缩窄窗口时按整组换行，明暗切换始终可见。
    auto& modes = bar.Add<Column>();
    modes.AlignCross(CrossAlign::End).Grow();
    auto& choices = modes.Add<lg::WrapPanel>();
    choices.Gap(12.0f, 6.0f);
    if (image.empty()) {
        choices.Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"Stage", L"Metal", L"Mesh", L"Dots", L"Rays", L"Saplings"}, st.backdrop)
            .SizeClass(lg::GlassSize::Small)
            .OnSelect([](int i) {
                st.backdrop = i;
                ApplyBackdrop(st);
            });
    }
    choices.Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"Kit", L"Pulse", L"Studio"}, optics)
        .SizeClass(lg::GlassSize::Small)
        .OnSelect([&host](int i) { host.Material(OpticsMaterial(i)); });
    choices.Add<lg::Tabs>(std::initializer_list<std::wstring_view>{L"Light", L"Dark"}, st.scheme == lg::Scheme::Dark ? 1 : 0)
        .SizeClass(lg::GlassSize::Small)
        .OnSelect([use_presets = image.empty()](int i) {
            st.scheme = i == 1 ? lg::Scheme::Dark : lg::Scheme::Light;
            st.host->Scheme(st.scheme);
            if (use_presets && (st.backdrop == 0 || st.backdrop == 2 || st.backdrop == 5)) ApplyBackdrop(st);
            for (auto& f : st.scheme_hooks) f();
        });

    // 内容放进纵向滚动视口（滚动走 Arrange，玻璃按绝对坐标取样不受影响）。
    auto& scroll = main.Add<lg::Scroll>();
    scroll.Grow(1.0f);
    gal.scroll = &scroll;
    auto& pages = scroll.Add<Column>();
    pages.Padding(56.0f, 40.0f).AlignCross(CrossAlign::Stretch);

    for (const PageSpec& spec : kPages) {
        if (spec.group) {
            // 组标题：比条目（14）小一号、靠字重和次要色分层；Faint 太淡，像禁用。
            auto& heading = nav.Add<PageText>(spec.group, 13.0f, 600, PageText::Tone::Muted);
            heading.Margin(Thickness{12.0f, nav.ChildCount() > 1 ? 20.0f : 6.0f, 0.0f, 6.0f});
        }
        const int index = static_cast<int>(gal.pages.size());
        auto& item = nav.Add<NavItem>(spec.name, [index]() { gal.Show(index); });
        auto& page = pages.Add<Column>();
        page.Spacing(40.0f).AlignCross(CrossAlign::Stretch);
        page.Visible(false);
        auto& header = page.Add<Column>();
        header.Spacing(8.0f);
        header.Add<PageText>(spec.name, 36.0f, 400, PageText::Tone::Fg, L"Cal Sans");
        header.Add<PageText>(spec.blurb, 16.0f, 400, PageText::Tone::Muted);
        spec.build(w, page);
        // 页尾留白：浮层（选择框、菜单）滚到窗口中部时向下打开。
        page.Add<Spacer>().MinSize(Size{0.0f, 200.0f});
        gal.pages.push_back({spec.key, &page, &item});
    }
    g_toast = &host.Add<lg::Toaster>();   // 零尺寸，画在顶层
    g_toast->Gather(false);
    gal.Show(0);
    if (!start.empty()) gal.Show(start);
    // 首次布局之后再把目录滚到当前项（--page 指到下面的组件时）。
    lg::Later(w, 0.1f, []() {
        if (gal.nav_scroll && gal.current >= 0) gal.nav_scroll->ScrollIntoView(*gal.pages[gal.current].nav);
    });
}

} // namespace

int lg_main(std::span<const std::wstring_view> args) {
    std::wstring image;
    bool motion = false;
    int optics = 0;
    std::wstring start;
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == L"--image" && i + 1 < args.size()) image = std::wstring(args[++i]);
        else if (args[i] == L"--motion") motion = true;
        else if (args[i] == L"--page" && i + 1 < args.size()) start = std::wstring(args[++i]);
        else if (args[i] == L"--scheme" && i + 1 < args.size()) st.scheme = args[++i] == L"dark" ? lg::Scheme::Dark : lg::Scheme::Light;
        else if (args[i] == L"--backdrop" && i + 1 < args.size()) st.backdrop = std::clamp(std::stoi(std::wstring(args[++i])), 0, 5);
        else if (args[i] == L"--optics" && i + 1 < args.size()) {
            const std::wstring_view v = args[++i];
            optics = v == L"pulse" ? 1 : (v == L"studio" ? 2 : 0);
        }
    }
    lg::App app;
    RegisterFonts();
    lg::WindowSpec spec;
    spec.title = L"Liquid Glass UI";
    spec.size = lg::Size{1240.0f, 880.0f};
    lg::Window window(spec);
    Build(window, image, motion, optics, start);
    window.Show();
    return app.Run();
}
