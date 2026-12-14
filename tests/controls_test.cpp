// 新控件使用与窗口相同的控件树，在内存里验证键盘、命中、布局以及事件顺序。
#include <windows.h>
#include <lg/lg.h>
#include <lg/runtime/Tree.h>
#include <d2d1.h>
#include "engine/icons.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

static int checks = 0, failures = 0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { ++failures; \
    std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__); } } while (0)

#include "grid_cases.h"
#include "editor_cases.h"
#include "surface_cases.h"

static void TestWorkspace() {
    using namespace lg;
    {
        // 只有启用且带说明的标签接收悬停。普通文字仍保留卡片按压效果。
        rt::Tree tree;
        tree.SetClientSize({300, 100});
        auto& card = tree.EmplaceRoot<lg::GlassHost>().Add<Card>();
        auto& label = card.Add<lg::Row>().Add<lg::Label>(L"筛选 4");
        tree.Layout();
        const auto r = label.AbsoluteBounds();
        const lg::Point p{r.x + r.w / 2, r.y + r.h / 2};
        CHECK(tree.HitTest(p) == &card);
        label.ToolTip(L"第一列勾选参与筛选的条件");
        tree.MouseMove(p, 0);
        CHECK(tree.Hovered() == &label);
        label.Enabled(false);
        CHECK(tree.HitTest(p) == &card);
        label.Enabled(true).ToolTip(L"");
        CHECK(tree.HitTest(p) == &card);
    }
    {
        // 卡片应把点击交给下拉触发器，即使该控件没有声明 UIA 操作模式。
        rt::Tree tree;
        tree.SetClientSize({360, 300});
        auto& root = tree.EmplaceRoot<lg::GlassHost>();
        auto& card = root.Add<Card>();
        card.Grow();
        auto& row = card.Add<lg::Row>();
        auto& select = row.Add<lg::Select>();
        select.Option(L"0", L"第一项").Option(L"1", L"第二项").Value(L"0");
        tree.Layout();
        const auto r = select.AbsoluteBounds();
        const lg::Point point{r.x + r.w * 0.5f, r.y + r.h * 0.5f};
        CHECK(tree.HitTest(point) == &select);
        tree.MouseDown(point, rt::kMouseLeft, rt::kMouseLeft);
        tree.MouseUp(point, 0, rt::kMouseLeft);
        CHECK(select.IsOpen());
        tree.KeyDown(0x23); // End
        tree.KeyDown(0x0D); // Enter
        CHECK(select.Value() == L"1" && !select.IsOpen());
    }
    {
        rt::Tree tree;
        tree.SetClientSize({440, 440});
        auto& root = tree.EmplaceRoot<lg::GlassHost>();
        auto& card = root.Add<Card>();
        card.Grow().AlignMain(lg::MainAlign::Center);
        auto& row = card.Add<lg::Row>();
        row.AlignMain(lg::MainAlign::Center);
        auto& picker = row.Add<lg::ColorPicker>();
        picker.Alpha(false).Presets({{1, 0, 0, 1}});
        tree.Layout();
        const auto r = picker.AbsoluteBounds();
        const lg::Point bead{r.x + r.w / 2, r.y + r.h / 2};
        CHECK(tree.HitTest(bead) == &picker);
        auto& automation = static_cast<lg::Control&>(picker);
        CHECK(automation.AutomationPatterns() & lg::rt::kPatternExpand);
        CHECK(automation.AutomationExpand() && automation.AutomationExpandState() == 1);
        CHECK(automation.AutomationCollapse() && automation.AutomationExpandState() == 0);
        tree.MouseDown(bead, rt::kMouseLeft, rt::kMouseLeft);
        tree.MouseUp(bead, 0, rt::kMouseLeft);
        CHECK(picker.IsOpen());
        // 正中的色珠上下都没有足够空间，预设应留在窗口下沿以内。
        const lg::Point preset{120, 408};
        tree.MouseDown(preset, rt::kMouseLeft, rt::kMouseLeft);
        tree.MouseUp(preset, 0, rt::kMouseLeft);
        CHECK(!picker.IsOpen() && picker.Hex() == L"#FF0000");
        picker.Enabled(false);
        CHECK(!automation.AutomationExpand() && !picker.IsOpen());
    }
    {
        rt::Tree tree;
        tree.SetClientSize({400, 160});
        auto& root = tree.EmplaceRoot<lg::GlassHost>();
        auto& card = root.Add<Card>();
        auto& digits = card.Add<Segmented>();
        digits.Item(L"不固定").Item(L"2 位").Item(L"3 位").FillWidth();
        tree.Layout();
        auto& automation = static_cast<lg::Control&>(digits);
        int events = 0;
        digits.OnChange([&](int i) { CHECK(i == 2); ++events; });
        digits.Select(1);
        CHECK(events == 0);
        CHECK(automation.AutomationPatterns() & lg::kPatternSelection);
        const auto bounds = digits.AbsoluteBounds();
        const lg::Point third{bounds.x + bounds.w * 5 / 6, bounds.y + bounds.h / 2};
        CHECK(tree.HitTest(third) == &digits);
        CHECK(automation.AutomationSelectIndex(2) && digits.Selected() == 2 && events == 1);
        CHECK(automation.AutomationSelectIndex(2) && events == 1);
        CHECK(!automation.AutomationSelectIndex(-1) && !automation.AutomationSelectIndex(3));
        digits.Select(1);
        tree.MouseDown(third, 1, 1);
        tree.MouseUp(third, 0, 1);
        CHECK(digits.Selected() == 2 && events == 2);
        digits.Enabled(false);
        CHECK(!automation.AutomationSelectIndex(1) && digits.Selected() == 2 && events == 2);
    }
    rt::Tree tree;
    tree.SetClientSize({390, 560});
    auto& root = tree.EmplaceRoot<lg::GlassHost>();
    auto& tabs = root.Add<TabControl>();
    CHECK(tabs.Count() == 0 && tabs.Selected() == -1);
    auto& first = tabs.AddTab(L"设置");
    auto& second = tabs.AddTab(L"预览");
    int changes = 0;
    tabs.OnSelect([&](int) { ++changes; });
    auto& form = first.Add<Form>();
    auto& field = form.Field(L"图纸标题").Required().Help(L"导出时使用");
    auto& editor = field.Add<lg::Input>();
    field.Validator([&]() -> std::wstring { return editor.Text().empty() ? L"需要标题" : L""; });
    CHECK(editor.AccessibleName() == L"图纸标题");
    CHECK(!form.ValidateAll() && editor.AccessibleHelp() == L"需要标题");
    editor.Text(L"地下一层");
    CHECK(form.ValidateAll() && editor.AccessibleHelp() == L"导出时使用");
    auto& row = form.Add<lg::Row>();
    auto& nested = row.Add<FormField>(L"不可编辑字段").Error(L"错误");
    CHECK(!form.ValidateAll());
    nested.Enabled(false);
    CHECK(form.ValidateAll());
    auto& card = first.Add<SettingsCard>(L"自动打开", Icon::Layers01);
    card.Description(L"这是一个需要在窄面板和高缩放下自动换行的中文说明，旁边的开关仍应可操作。");
    auto& toggle = card.Actions().Add<lg::Switch>(true);
    second.Add<EmptyState>(Icon::Folder01, L"无内容", L"先选择图纸");
    tree.Layout();
    CHECK(first.Visible() && !second.Visible());
    CHECK(toggle.AbsoluteBounds().Right() <= card.AbsoluteBounds().Right());
    editor.Focus();
    tabs.Select(1).Select(1).Select(-1).Select(2);
    tree.Layout();
    CHECK(!first.Visible() && second.Visible() && changes == 1 && !editor.HasFocus());
    tabs.Select(0);
    tree.Layout();
    CHECK(tabs.Selected() == 0 && changes == 2 && editor.Text() == L"地下一层");
    RadioSelection group;
    auto& a = first.Add<RadioButton>(group, L"自动");
    auto& b = first.Add<RadioButton>(group, L"手动");
    int picks = 0;
    b.OnChecked([&]() { ++picks; });
    a.Checked();
    tree.Layout();
    CHECK(group.Selected() == 0 && !b.IsChecked());
    a.Focus();
    CHECK(tree.KeyDown(0x27));
    CHECK(group.Selected() == 1 && b.HasFocus() && !a.IsChecked() && picks == 1);
    CHECK(tree.KeyDown(0x20) && picks == 1);
    first.Remove(b);
    CHECK(group.Selected() == -1);
    a.Checked();
    CHECK(group.Selected() == 0);
    for (int i = 0; i < 240 && tree.Animating(); ++i) tree.Tick(1.0f / 60.0f);
    CHECK(!tree.Animating());
}

static void TestCollections() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({350, 320});
    auto& list = tree.EmplaceRoot<lg::List>();
    int activated = -1, toggled = 0;
    list.Groups({{L"alpha", L"一", {{Icon::Pencil, L"命令 1"}, {Icon::Check, L"命令 2"}}},
                 {L"beta", L"二", {{Icon::FileEdit, L"命令 3"}}}})
        .ActivateOnClick().RowHeight(40).Select(4).OnActivate([&](int i) { activated = list.DataIndex(i); })
        .OnGroupExpanded([&](auto id, bool) { CHECK(id == L"alpha"); ++toggled; });
    tree.Layout();
    CHECK(list.SelectedDataIndex() == 2 && list.ViewIndex(2) == 4);
    list.CommandStyle();
    tree.Layout();
    CHECK(list.Selected() == 4 && list.SelectedDataIndex() == 2 && activated == -1 && toggled == 0);
    list.ExpandGroup(L"alpha", false);
    tree.Layout();
    CHECK(list.Count() == 3 && list.DataIndex(0) == -1 && list.Selected() == 2 && list.ViewIndex(0) == -1);
    CHECK(list.SelectedDataIndex() == 2 && !list.GroupExpanded(L"alpha"));
    list.Focus();
    CHECK(tree.KeyDown(0x0d) && activated == 2);
    CHECK(tree.KeyDown(0x24) && tree.KeyDown(0x27) && toggled == 2 && list.Count() == 5);
    tree.Layout();
    tree.MouseDown({48, 64}, 1, 1);
    tree.MouseUp({48, 64}, 0, 1);
    CHECK(activated == 0);
    // 窄分组保留主标题，隐藏的尾注可通过行提示查看；放宽后不留旧提示。
    list.OnGroupExpanded({}).Groups({{L"narrow", L"分类", {{Icon::FileEdit, L"结构楼梯详图", {}, L"LONG_COMMAND"}}}});
    tree.SetClientSize({170, 240});
    tree.Layout();
    tree.MouseMove({46, 62}, 0);
    CHECK(tree.Hovered() && tree.Hovered()->ToolTip() == L"结构楼梯详图  ·  LONG_COMMAND");
    CHECK(list.DataIndex(1) == 0 && list.Item(1).trailing == L"LONG_COMMAND");
    tree.SetClientSize({350, 320});
    tree.Layout();
    tree.MouseMove({46, 62}, 0);
    CHECK(tree.Hovered() && tree.Hovered()->ToolTip().empty());
    // 从单条过滤结果恢复长列表，选中的末行应在第一次布局就进入视口。
    ListGroup restored{L"restored", L"分类"};
    restored.items.resize(50);
    list.Groups({restored}).Select(50);
    tree.Layout();
    CHECK(list.SelectedDataIndex() == 49 && std::fabs(list.OffsetY() - (list.ContentHeight() - list.AbsoluteBounds().h)) < 0.5f);
    // 从玻璃滑块下缘抓起，按住不动时不能因命中范围与绘制行程不同而跳动。
    list.ThumbInset(6);
    const auto viewport = list.AbsoluteBounds();
    const float end = list.ContentHeight() - viewport.h;
    const lg::Point grip{viewport.Right() - 13, viewport.Bottom() - 10};
    tree.MouseDown(grip, 1, 1);
    tree.MouseMove(grip, 1);
    CHECK(std::fabs(list.OffsetY() - end) < 0.5f);
    tree.MouseMove({grip.x, 0}, 1);
    CHECK(list.OffsetY() < 0.5f);
    tree.MouseMove(grip, 1);
    tree.MouseUp(grip, 0, 1);
    CHECK(std::fabs(list.OffsetY() - end) < 0.5f);
    list.ScrollToY(0, false);
    list.OnGroupExpanded({}).Groups({{L"", L"未命名", {{Icon::Check, L"子项"}}}});
    list.Add(Icon::FileEdit, L"独立条目").ExpandGroup(L"", false);
    CHECK(list.Count() == 2 && list.DataIndex(1) == 1);
    list.ExpandGroup(L"", true);
    CHECK(list.Count() == 3 && list.DataIndex(1) == 0);
    list.CommandStyle(false);
    CHECK(list.GroupExpanded(L"") && list.Item(1).title == L"子项");
    list.Clear().Add(Icon::FileEdit, L"文档").Select(0);
    CHECK(list.SelectedDataIndex() == 0 && list.Count() == 1);
    restored.items.resize(4096);
    list.Groups({restored, {L"tail", L"末组", {{Icon::Check, L"最后一项"}}}}).Select(4098);
    CHECK(list.ViewIndex(4096) == 4098 && list.SelectedDataIndex() == 4096);
    list.ExpandGroup(L"restored", false);
    CHECK(list.ViewIndex(4095) == -1 && list.ViewIndex(4096) == 2 && list.Selected() == 2);
    list.ExpandGroup(L"restored", true);
    CHECK(list.DataIndex(list.ViewIndex(4095)) == 4095 && list.Selected() == 4098);
    list.Clear().Add(Icon::FileEdit, L"替换");
    CHECK(list.ViewIndex(4096) == -1 && list.ViewIndex(0) == 0 && list.ViewIndex(-1) == -1);
    auto& outline = tree.EmplaceRoot<lg::Tree>();
    const TreeItem items[] = {{-1, L"目录", {}, Icon::Folder01, true}, {0, L"图纸"}};
    CHECK(outline.SetItems(items));
    outline.Select(1);
    tree.Layout();
    CHECK(outline.Count() == 2 && outline.Expanded(0) && outline.Selected() == 1);
    const TreeItem bad[] = {{1, L"父节点不存在"}};
    CHECK(!outline.SetItems(bad) && outline.Count() == 2);
    CHECK(outline.UpdateItem(1, L"已更新") && outline.Title(1) == L"已更新");
    CHECK(!outline.UpdateItem(9, L"无效") && outline.Selected() == 1 && outline.Expanded(0));
}

static std::vector<char> ReadFixture(const char* name) {
    std::ifstream in(std::string(LG_FIXTURES) + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static void TestAssets() {
    auto font = ReadFixture("fonts/CalSans-Regular.ttf");
    const auto name = lg::AddFont(std::as_bytes(std::span(font)));
    CHECK(!name.empty() && name == lg::App::AddFont(std::as_bytes(std::span(font))));
    CHECK(lg::AddFont(std::span<const std::byte>{}).empty());
    font.clear();
    auto ico = ReadFixture("resources/app.ico");
    lg::rt::Tree tree;
    auto& view = tree.EmplaceRoot<lg::ImageView>();
    CHECK(view.LoadMemory(std::as_bytes(std::span(ico))));
    const auto size = view.PixelSize();
    CHECK(size.w > 0 && size.h > 0 && size.h < lg::rt::kUnbounded);
    CHECK(!view.LoadMemory({}) && view.PixelSize().w == size.w);
    CHECK(tree.MeasureRoot(76).h <= 76);
    view.Image({});
    CHECK(view.PixelSize().w == 0);

    // 窗口共用图片像素，但不共用设备资源。源对象释放、设备重建、切回图片均可绘制。
    auto image = lg::IconImage::FromMemory(std::as_bytes(std::span(ico)));
    lg::Window first(L"Backdrop A"), second(L"Backdrop B");
    auto& a = first.Root().Add<lg::GlassHost>();
    auto& b = second.Root().Add<lg::GlassHost>();
    a.Grow();
    b.Grow();
    a.BackdropBitmap(image).BackdropVeil({1, 1, 1, 0.2f});
    b.BackdropBitmap(image);
    image = {};
    CHECK(first.RenderFrame() && second.RenderFrame());
    CHECK(first.FramesPresented() && second.FramesPresented());
    CHECK(!a.BackdropImageFailed() && !b.BackdropImageFailed());
    const auto generation = first.DeviceGeneration();
    first.SimulateDeviceLoss();
    CHECK(first.RenderFrame() && first.DeviceGeneration() > generation && !a.BackdropImageFailed());
    a.BackdropBitmap({});
    CHECK(first.RenderFrame() && a.BackdropImageFailed());
    a.BackdropImageData(std::make_shared<const std::vector<uint8_t>>(ico.begin(), ico.end()));
    CHECK(first.RenderFrame() && !a.BackdropImageFailed());
    second.Invalidate();
    CHECK(second.RenderFrame() && !b.BackdropImageFailed());

    // 显示自选图片时用户仍可原地替换或移动文件，窗口不应持有解码器的文件锁。
    wchar_t dir[MAX_PATH]{}, file[MAX_PATH]{};
    const auto length = GetTempPathW(MAX_PATH, dir);
    const bool created = length && length < MAX_PATH && GetTempFileNameW(dir, L"lgb", 0, file);
    CHECK(created);
    if (created) {
        {
            std::ofstream stream(file, std::ios::binary);
            CHECK(stream.write(ico.data(), static_cast<std::streamsize>(ico.size())));
        }
        a.BackdropImage(file);
        CHECK(first.RenderFrame() && !a.BackdropImageFailed());
        const bool removed = DeleteFileW(file) != FALSE;
        CHECK(removed);
        a.BackdropImage(file);
        CHECK(first.RenderFrame() && a.BackdropImageFailed());
        if (!removed) DeleteFileW(file);
    }
}

// 图标表（tools/genicons.js 生成）：每个 lg::Icon 都能建出几何，且落在 24×24 视口内（含文件管理器那一组）。
static void TestIcons() {
    ID2D1Factory* factory = nullptr;
    CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory)) && factory);
    if (!factory) return;
    for (int i = 1; i < static_cast<int>(lg::Icon::Count); ++i) {
        ID2D1PathGeometry* geometry = lg::engine::IconGeometry(factory, static_cast<lg::Icon>(i));
        D2D1_RECT_F b{};
        const bool ok = geometry && SUCCEEDED(geometry->GetBounds(nullptr, &b)) && b.left >= -0.5f && b.top >= -0.5f &&
                        b.right <= 24.5f && b.bottom <= 24.5f && (b.right - b.left > 1.0f || b.bottom - b.top > 1.0f);
        if (!ok) std::fprintf(stderr, "icon %d bounds %.2f %.2f %.2f %.2f\n", i, b.left, b.top, b.right, b.bottom);
        CHECK(ok);
    }
    CHECK(lg::engine::IconStroke(lg::Icon::Computer) == 1.5f && lg::engine::IconStroke(lg::Icon::RestoreBin) == 1.5f);
    CHECK(lg::engine::IconStroke(lg::Icon::KitSun) == 2.0f);
    factory->Release();
}

static void TestRangeAndCalendar() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({400, 400});
    // 区间滑块：键盘作用于当前拇指，两颗不能互相穿过；重合时按第一下的方向拉出一颗。
    auto& range = tree.EmplaceRoot<lg::RangeSlider>(0.0f, 100.0f, 20.0f, 80.0f);
    float lo = -1.0f, hi = -1.0f;
    range.OnChange([&](float a, float b) { lo = a; hi = b; });
    tree.Layout();
    range.Focus();
    CHECK(tree.KeyDown(0x27) && lo == 21.0f && hi == 80.0f);
    CHECK(tree.KeyDown(0x26) && range.ActiveThumb() == 1);
    CHECK(tree.KeyDown(0x24) && range.High() == 21.0f && range.Low() == 21.0f);
    range.Values(90.0f, 10.0f);
    CHECK(range.Low() == 10.0f && range.High() == 90.0f);
    range.MinGap(5.0f).Values(50.0f, 52.0f);
    CHECK(range.High() - range.Low() >= 5.0f);
    range.MinGap(0.0f).Values(50.0f, 50.0f);
    tree.Layout();
    const auto rb = range.AbsoluteBounds();
    const lg::Point mid{rb.x + 66.0f * 0.375f + 0.5f * (rb.w - 132.0f * 0.375f), rb.y + 27.5f + 16.75f};
    tree.MouseDown(mid, 1, 1);
    tree.MouseMove({mid.x - 30.0f, mid.y}, 1);
    tree.MouseUp({mid.x - 30.0f, mid.y}, 0, 1);
    CHECK(range.Low() < 50.0f && range.High() == 50.0f && range.ActiveThumb() == 0);

    // 月历：公历工具、键盘跨月、区间、范围限制、点击。
    CHECK(Calendar::DaysInMonth(2024, 2) == 29 && Calendar::DaysInMonth(2026, 2) == 28 && Calendar::DaysInMonth(2100, 2) == 28);
    CHECK(Calendar::Weekday(2026, 12, 1) == 2 && Calendar::Weekday(2000, 1, 1) == 6);
    const DateTime back = Calendar::FromDayNumber(Calendar::DayNumber({2026, 3, 1}) - 1);
    CHECK(back.year == 2026 && back.month == 2 && back.day == 28);
    auto& cal = tree.EmplaceRoot<lg::Calendar>();
    DateTime got{};
    cal.Today({2026, 12, 1}).Select({2026, 12, 31}).OnChange([&](DateTime d) { got = d; });
    tree.Layout();
    cal.Focus();
    CHECK(tree.KeyDown(0x27) && got.year == 2027 && got.month == 1 && got.day == 1 && cal.ShownMonth() == 1);
    CHECK(tree.KeyDown(0x21) && got.year == 2026 && got.month == 12 && got.day == 1 && cal.ShownMonth() == 12);
    cal.Mode(CalendarMode::Range);
    DateTime first{}, last{};
    cal.OnRangeChange([&](DateTime a, DateTime b) { first = a; last = b; });
    CHECK(tree.KeyDown(0x0d) && cal.HasSelection() && cal.RangeFirst().day == 1);
    CHECK(tree.KeyDown(0x28) && tree.KeyDown(0x0d) && first.day == 1 && last.day == 8);
    cal.Bounds({2026, 12, 5}, {2026, 12, 20});
    CHECK(tree.KeyDown(0x24) && tree.KeyDown(0x0d) && cal.RangeFirst().day == 5 && first.day == 1);
    // 2026-12 周一开头：第一格是 11-30，12-10 在第 2 行第 4 列。
    const auto cb = cal.AbsoluteBounds();
    const lg::Point ten{cb.x + 12.0f + 3 * 38.0f + 18.0f, cb.y + 12.0f + 40.0f + 26.0f + 38.0f + 18.0f};
    tree.MouseDown(ten, 1, 1);
    tree.MouseUp(ten, 0, 1);
    CHECK(first.day == 5 && last.day == 10 && last.month == 12);
    const lg::Point late{cb.x + 12.0f + 3 * 38.0f + 18.0f, cb.y + 12.0f + 40.0f + 26.0f + 3 * 38.0f + 18.0f};   // 12-24：超出范围
    tree.MouseDown(late, 1, 1);
    tree.MouseUp(late, 0, 1);
    CHECK(cal.RangeFirst().day == 5 && cal.RangeLast().day == 10);
}

static void TestInfoAndRating() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 200});
    // 信息条：Enter 触发操作，点 × 关上并回调；关上后不再可聚焦。
    auto& bar = tree.EmplaceRoot<lg::InfoBar>(L"Upload failed", L"The server did not answer.", InfoSeverity::Error);
    int acted = 0, closed = 0;
    bar.Action(L"Retry", [&] { ++acted; }).OnClose([&] { ++closed; });
    tree.Layout();
    bar.Focus();
    CHECK(tree.KeyDown(0x0d) && acted == 1 && bar.IsOpen());
    const auto bb = bar.AbsoluteBounds();
    const lg::Point x{bb.Right() - 24.0f, bb.y + bb.h * 0.5f};
    tree.MouseDown(x, 1, 1);
    tree.MouseUp(x, 0, 1);
    CHECK(!bar.IsOpen() && closed == 1 && acted == 1);
    bar.Open(true);
    CHECK(bar.IsOpen() && closed == 1);
    bar.Focus();
    CHECK(tree.KeyDown(0x1b) && !bar.IsOpen() && closed == 2);
    // 评分：键盘、点击、再点清零、半格。
    auto& rate = tree.EmplaceRoot<lg::Rating>(3.0f);
    float got = -1.0f;
    rate.OnChange([&](float v) { got = v; });
    tree.Layout();
    rate.Focus();
    CHECK(tree.KeyDown(0x27) && got == 4.0f && tree.KeyDown(0x23) && rate.Value() == 5.0f && tree.KeyDown(0x24) && rate.Value() == 0.0f);
    const auto rb = rate.AbsoluteBounds();
    const lg::Point second{rb.x + 5.0f + 34.0f + 14.0f, rb.y + 19.0f};
    tree.MouseDown(second, 1, 1);
    tree.MouseUp(second, 0, 1);
    CHECK(rate.Value() == 2.0f && got == 2.0f);
    tree.MouseDown(second, 1, 1);
    tree.MouseUp(second, 0, 1);
    CHECK(rate.Value() == 0.0f);
    rate.AllowHalf(true);
    const lg::Point half{rb.x + 5.0f + 2 * 34.0f + 5.0f, rb.y + 19.0f};
    tree.MouseDown(half, 1, 1);
    tree.MouseUp(half, 0, 1);
    CHECK(rate.Value() == 2.5f);
    rate.ReadOnly(true);
    CHECK(!tree.KeyDown(0x27) || rate.Value() == 2.5f);
}

static void TestSteps() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 200});
    // 步骤条：Next / Prev 回调；只能点走到过的步；键盘在走到过的步之间移动；不可越界。
    auto& st = tree.EmplaceRoot<lg::Steps>();
    st.Width(400.0f);
    st.Add(L"One", L"a");
    st.Add(L"Two");
    st.Add(L"Three");
    st.Add(L"Four");
    int got = -1, events = 0;
    st.OnChange([&](int i) { got = i; ++events; });
    tree.Layout();
    CHECK(st.Count() == 4 && st.Current() == 0 && st.AbsoluteBounds().h > 60.0f);
    st.Next().Next();
    CHECK(st.Current() == 2 && got == 2 && events == 2);
    st.Prev();
    CHECK(st.Current() == 1 && got == 1 && events == 3);
    const auto b = st.AbsoluteBounds();
    auto click = [&](int i) {
        const float col = b.w / 4.0f;   // 根控件被拉满客户区：按实际列宽算珠心
        const lg::Point p{b.x + col * (i + 0.5f), b.y + 20.0f};
        tree.MouseDown(p, 1, 1);
        tree.MouseUp(p, 0, 1);
    };
    click(3);   // 不可点：既未走到也未开启 Clickable
    CHECK(st.Current() == 1 && events == 3);
    st.Clickable(true);
    click(3);   // 没走到过
    CHECK(st.Current() == 1 && events == 3);
    click(2);   // 走到过
    CHECK(st.Current() == 2 && got == 2 && events == 4);
    click(0);
    CHECK(st.Current() == 0 && got == 0);
    st.Focus();
    CHECK(tree.KeyDown(0x23) && st.Current() == 2 && tree.KeyDown(0x27) && st.Current() == 2);
    CHECK(tree.KeyDown(0x25) && st.Current() == 1 && tree.KeyDown(0x24) && st.Current() == 0);
    st.Current(3);
    CHECK(st.Current() == 3 && got == 0);   // Current 不触发回调
    st.Next();
    CHECK(st.Current() == 3);               // 不越界
    // 走完：Finish 不触发回调、全部 ✓；达成波放完即停（静止零开销）；之后 Prev 回到普通状态
    rt::Theme moving = tree.GetTheme();
    moving.motion_scale = 1.0f;
    tree.SetTheme(moving);
    for (int i = 0; i < 240 && tree.Animating(); ++i) tree.Tick(1.0f / 60.0f);
    const int before = events;
    st.Finish();
    CHECK(st.Finished() && st.Current() == 3 && events == before && tree.Animating());
    for (int i = 0; i < 30; ++i) tree.Tick(1.0f / 60.0f);
    CHECK(tree.Animating());                // 波还在走
    for (int i = 0; i < 400 && tree.Animating(); ++i) tree.Tick(1.0f / 60.0f);
    CHECK(!tree.Animating() && st.Finished());
    st.Prev();
    CHECK(!st.Finished() && st.Current() == 2 && got == 2);
}

static void TestCompleteWave() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 200});
    rt::Theme moving = tree.GetTheme();
    moving.motion_scale = 1.0f;
    tree.SetTheme(moving);
    auto settle = [&] {
        int n = 0;
        while (tree.Animating() && n < 600) {
            tree.Tick(1.0f / 60.0f);
            ++n;
        }
        return n;
    };
    // 进度条：涨到 100% 才放一遍达成波（比单纯涨满多走约 1.5 s），之后静止；从 1 构造不放；关掉不放。
    auto& col = tree.EmplaceRoot<rt::Column>();
    auto& pr = col.Add<lg::Progress>(0.5f);
    auto& full = col.Add<lg::Progress>(1.0f);
    tree.Layout();
    settle();
    pr.Value(0.9f);
    const int plain = settle();
    pr.Value(1.0f);
    const int wave = settle();
    CHECK(!tree.Animating() && wave > plain + 60);
    full.Value(1.0f);
    CHECK(!tree.Animating());
    pr.Value(0.9f);
    settle();
    pr.CompleteWave(false).Value(1.0f);
    CHECK(settle() < wave - 60);
    // 评分：亲手评到满分放满分波；代码 Value(5) 不放。
    auto& rate = col.Add<lg::Rating>(3.0f);
    tree.Layout();
    settle();
    rate.Focus();
    CHECK(tree.KeyDown(0x27) && rate.Value() == 4.0f);
    settle();
    CHECK(tree.KeyDown(0x27) && rate.Value() == 5.0f);
    const int top = settle();
    CHECK(!tree.Animating());
    // 同样 4 → 5，关掉满分波：少走一截（波前经过每颗珠时的回弹）
    CHECK(tree.KeyDown(0x25) && rate.Value() == 4.0f);
    settle();
    rate.CompleteWave(false);
    CHECK(tree.KeyDown(0x27) && rate.Value() == 5.0f);
    const int plain_top = settle();
    std::printf("  rating frames: wave %d, plain %d\n", top, plain_top);
    CHECK(top > plain_top + 10);
    // 滑动确认：End 一下确认，没有 OnConfirm 直接成功 → 放一圈涟漪，放完静止；关掉不放。
    auto& sc = col.Add<lg::SlideToConfirm>(L"Send");
    tree.Layout();
    settle();
    CHECK(!sc.Waving());
    sc.Focus();
    CHECK(tree.KeyDown(0x23));
    bool rippled = false;
    for (int n = 0; n < 300 && tree.Animating(); ++n) {
        tree.Tick(1.0f / 60.0f);
        rippled = rippled || sc.Waving();
    }
    CHECK(rippled && !sc.Waving());
    settle();
    CHECK(!tree.Animating());
    auto& sc2 = col.Add<lg::SlideToConfirm>(L"Send");
    sc2.CompleteWave(false);
    tree.Layout();
    settle();
    sc2.Focus();
    CHECK(tree.KeyDown(0x23));
    bool rippled2 = false;
    for (int n = 0; n < 300 && tree.Animating(); ++n) {
        tree.Tick(1.0f / 60.0f);
        rippled2 = rippled2 || sc2.Waving();
    }
    CHECK(!rippled2);
    // UIA 设到 100 也确认（设不满不算）；确认中再设无效。
    auto& sc3 = col.Add<lg::SlideToConfirm>(L"Send");
    tree.Layout();
    settle();
    rt::Control& sc3c = sc3;   // 自动化接口在基类公开
    CHECK(!sc3c.AutomationSetRange(60.0) && sc3c.AutomationSetRange(100.0) && !sc3c.AutomationSetRange(100.0));
    settle();
    CHECK(sc3.CurrentState() == lg::SlideToConfirm::State::Success && sc3c.AutomationRangeValue() == 100.0);
    // 拖放区：收下文件放一遍四色浪（约 0.8 s 内收住）；拒收、关掉、减少动态都不放。
    auto& dz = col.Add<lg::DropZone>();
    dz.Accept(L"pdf");
    tree.Layout();
    settle();
    dz.Deliver({L"a.txt"});
    CHECK(!dz.Waving());
    settle();
    dz.Deliver({L"a.pdf"});
    CHECK(dz.Waving());
    int ticks = 0;
    while (dz.Waving() && ticks < 200) {
        tree.Tick(1.0f / 60.0f);
        ++ticks;
    }
    CHECK(!dz.Waving() && ticks >= 44 && ticks <= 52);
    settle();
    CHECK(!tree.Animating());
    dz.CompleteWave(false).Deliver({L"b.pdf"});
    CHECK(!dz.Waving());
    settle();
    dz.CompleteWave(true);
    rt::Theme still = tree.GetTheme();
    still.motion_scale = 0.0f;
    tree.SetTheme(still);
    dz.Deliver({L"c.pdf"});
    CHECK(!dz.Waving());
}

static void TestDatePicker() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({800, 600});
    // 日期选择：显示文字、打开后键盘在月历里选、Esc 关、中文与区间格式。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& dp = host.Add<lg::DatePicker>();
    DateTime got{};
    int n = 0;
    dp.OnChange([&](DateTime d) { got = d; ++n; });
    tree.Layout();
    CHECK(!dp.HasValue() && dp.Text().empty() && dp.AbsoluteBounds().h == 40.0f);
    dp.Value(DateTime{2026, 12, 13});
    CHECK(dp.Text() == L"Dec 13, 2026" && n == 0);
    dp.Open();
    CHECK(dp.IsOpen());
    CHECK(tree.KeyDown(0x27) && tree.KeyDown(0x0d));
    CHECK(n == 1 && got.day == 14 && dp.Text() == L"Dec 14, 2026");
    dp.Close();
    CHECK(!dp.IsOpen());
    dp.Open();
    CHECK(dp.IsOpen() && tree.KeyDown(0x1b) && !dp.IsOpen());
    dp.Chinese(true);
    CHECK(dp.Text() == L"2026年12月14日");
    dp.Chinese(false).Range(DateTime{2026, 12, 9}, DateTime{2026, 12, 3});
    CHECK(dp.Text() == L"Dec 3 – Dec 9, 2026" && dp.RangeFirst().day == 3);
    dp.Clear();
    CHECK(!dp.HasValue() && dp.Text().empty());
}

static void TestGauge() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 400});
    // 仪表：Value 夹在范围内、按小数位格式化；只读时不收键；可交互时方向键 / PageUp / Home / End 按步改值并回调。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& g = host.Add<lg::Gauge>();
    double got = -1.0;
    int n = 0;
    g.Range(10.0, 30.0).Step(0.5).Decimals(1).OnChange([&](double v) { got = v; ++n; });
    g.Value(21.5);
    tree.Layout();
    CHECK(g.Value() == 21.5 && g.Text() == L"21.5" && n == 0);
    g.Value(99.0);
    CHECK(g.Value() == 30.0);
    g.Focus();
    CHECK(!tree.KeyDown(0x27) && g.Value() == 30.0);
    g.Interactive(true).Value(21.5);
    g.Focus();
    CHECK(tree.KeyDown(0x27) && g.Value() == 22.0 && got == 22.0 && n == 1);
    CHECK(tree.KeyDown(0x21) && g.Value() == 27.0);
    CHECK(tree.KeyDown(0x24) && g.Value() == 10.0 && g.Text() == L"10.0");
    CHECK(tree.KeyDown(0x28) && g.Value() == 10.0 && n == 3);
    CHECK(tree.KeyDown(0x23) && g.Value() == 30.0 && n == 4);
    CHECK(g.AbsoluteBounds().w > 0.0f && g.AbsoluteBounds().h > 100.0f);
}

static void TestTimeline() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 500});
    // 时间线：Add 返回序号；Current 夹在 0..Count；不可选时不收键；可选时 ↓ ↑ Home End 移动选中并回调。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& t = host.Add<lg::Timeline>();
    CHECK(t.Add(L"A", L"09:00", L"first") == 0);
    t.Add(L"B", L"10:00");
    t.Add(L"C", L"", L"third");
    t.Add(L"D");
    int got = -2, n = 0;
    t.OnSelect([&](int i) { got = i; ++n; });
    t.Current(2);
    tree.Layout();
    CHECK(t.Current() == 2 && t.Count() == 4 && t.Selected() == -1);
    CHECK(std::fabs(t.AbsoluteBounds().h - 204.0f) < 0.01f);   // 60 + 42 + 60 + 42（有说明的行高 60）
    t.Current(99);
    CHECK(t.Current() == 4);
    t.Retreat().Retreat();
    CHECK(t.Current() == 2);
    t.Focus();
    CHECK(!tree.KeyDown(0x28) && t.Selected() == -1);
    t.Selectable(true);
    t.Focus();
    CHECK(tree.KeyDown(0x28) && t.Selected() == 0 && got == 0 && n == 1);
    CHECK(tree.KeyDown(0x28) && t.Selected() == 1 && got == 1);
    CHECK(tree.KeyDown(0x23) && t.Selected() == 3);
    CHECK(tree.KeyDown(0x28) && t.Selected() == 3 && n == 3);
    CHECK(tree.KeyDown(0x24) && t.Selected() == 0 && n == 4);
    t.Select(2);
    CHECK(t.Selected() == 2 && n == 4);
}

static void TestChart() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 400});
    // 图表：自动坐标轴按 1/2/2.5/5 取整；← → Home End 移动选中并回调；换数据后数量 / 选中夹紧。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& c = host.Add<lg::Chart>();
    int got = -2, n = 0;
    c.Width(400.0f).Height(200.0f).OnSelect([&](int i) { got = i; ++n; });
    c.Values({820, 932, 1904});
    tree.Layout();
    CHECK(c.Count() == 3 && c.AxisMin() == 0.0 && c.AxisMax() == 2000.0 && c.Selected() == -1);
    CHECK(c.AbsoluteBounds().h == 200.0f && c.AbsoluteBounds().w > 0.0f);   // 宽由宿主排布决定
    c.Focus();
    CHECK(tree.KeyDown(0x27) && c.Selected() == 0 && got == 0 && n == 1);
    CHECK(tree.KeyDown(0x23) && c.Selected() == 2 && n == 2);
    CHECK(tree.KeyDown(0x27) && c.Selected() == 2 && n == 2);
    CHECK(tree.KeyDown(0x25) && c.Selected() == 1 && got == 1);
    c.Values({5, 7});
    CHECK(c.Count() == 2 && c.Selected() == 1 && c.AxisMax() == 8.0 && c.ValueAt(1) == 7.0);
    c.Values({3});
    CHECK(c.Selected() == -1 && c.AxisMax() == 4.0);
    c.Range(0.0, 100.0);
    CHECK(c.AxisMax() == 100.0);
}

static void TestKbd() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 400});
    // 键帽：“+”分键、空格分步、“Ctrl++”的末尾“+”是键本身；键高 24（Small 20）+ 裙边。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& col = host.Add<Column>();
    col.AlignCross(CrossAlign::Start);
    auto& a = col.Add<lg::Kbd>(L"Ctrl+Shift+K");
    auto& b = col.Add<lg::Kbd>(L"Ctrl+K Ctrl+C");
    auto& c = col.Add<lg::Kbd>(L"Ctrl++");
    auto& d = col.Add<lg::Kbd>(L"Esc").Small(true);
    tree.Layout();
    CHECK(a.KeyCount() == 3 && b.KeyCount() == 4 && c.KeyCount() == 2 && d.KeyCount() == 1);
    CHECK(a.Chord() == L"Ctrl+Shift+K");
    CHECK(a.AbsoluteBounds().h == 28.0f && d.AbsoluteBounds().h == 24.0f);
    CHECK(d.AbsoluteBounds().w >= 20.0f && b.AbsoluteBounds().w > a.AbsoluteBounds().w);
    a.Keys(L"+");
    CHECK(a.KeyCount() == 1);
    a.Keys(L"  ");
    CHECK(a.KeyCount() == 0);
}

static void TestFlyout() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({800, 600});
    // 浮出面板：点按钮开、焦点进 InitialFocus、Esc / 点外面 / 再点按钮关；面板在按钮下方、宽按 Width。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& f = host.Add<lg::Flyout>(L"Share");
    auto& first = f.Content().Add<lg::Button>(L"A");
    auto& second = f.Content().Add<lg::Button>(L"B");
    int opened = 0, closed = 0;
    f.Title(L"Share").Width(300.0f).InitialFocus(second);
    f.OnOpened([&] { ++opened; }).OnClosed([&] { ++closed; });
    tree.Layout();
    const Rect t = f.Trigger().AbsoluteBounds();
    const Point mid{t.x + t.w * 0.5f, t.y + t.h * 0.5f};
    CHECK(t.w > 0.0f && t.h > 0.0f && !f.IsOpen());
    tree.MouseDown(mid, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseUp(mid, 0, rt::kMouseLeft);
    CHECK(f.IsOpen() && opened == 1 && second.HasFocus() && !first.HasFocus());
    CHECK(f.Trigger().IsSelected());
    CHECK(f.PaneBounds().w == 300.0f && f.PaneBounds().y >= t.y + t.h);
    CHECK(tree.KeyDown(0x1b) && !f.IsOpen() && closed == 1 && !f.Trigger().IsSelected());
    f.Open();
    CHECK(f.IsOpen() && opened == 2);
    tree.MouseDown({790.0f, 590.0f}, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseUp({790.0f, 590.0f}, 0, rt::kMouseLeft);
    CHECK(!f.IsOpen() && closed == 2);
    f.Open();
    // 打开时再点按钮：关上，不会在抬起时又打开
    tree.MouseDown(mid, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseUp(mid, 0, rt::kMouseLeft);
    CHECK(!f.IsOpen() && closed == 3 && opened == 3);
    f.Trigger().Visible(false);
    tree.Layout();
    f.ShowAt(host);
    CHECK(f.IsOpen() && !f.Trigger().IsSelected());
    f.Close();
    CHECK(!f.IsOpen() && closed == 4);
}

static void TestDropZone() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({800, 600});
    // 拖放区：按扩展名过滤（不分大小写）；不合格也接下拖动并显示拒收，松手触发 OnReject；Multiple(false) 只收一个。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& dz = host.Add<lg::DropZone>();
    std::vector<std::wstring> got;
    int drops = 0, rejects = 0;
    dz.Accept(L"pdf, .PNG").Width(400.0f);
    dz.OnDrop([&](const std::vector<std::wstring>& p) { got = p; ++drops; });
    dz.OnReject([&](const std::vector<std::wstring>&) { ++rejects; });
    tree.Layout();
    const Rect b = dz.AbsoluteBounds();
    const Point mid{b.x + b.w * 0.5f, b.y + b.h * 0.5f};
    CHECK(b.w > 0.0f && b.h == 200.0f);   // 宽由宿主排布决定
    CHECK(dz.Accepts(L"C:\\a\\x.Pdf") && dz.Accepts(L"y.png") && !dz.Accepts(L"z.txt") && !dz.Accepts(L"noext"));
    const std::vector<std::wstring> mixed{L"C:\\a\\x.PDF", L"C:\\b.txt"};
    CHECK(tree.FileDragOver(mid, mixed) && dz.DragOver() && !dz.DragRejected());
    CHECK(tree.FileDrop(mid, mixed) && !dz.DragOver() && drops == 1 && got.size() == 1 && got[0] == L"C:\\a\\x.PDF");
    const std::vector<std::wstring> bad{L"notes.txt"};
    CHECK(tree.FileDragOver(mid, bad) && dz.DragRejected());
    CHECK(tree.FileDrop(mid, bad) && rejects == 1 && drops == 1);
    CHECK(tree.FileDragOver(mid, mixed) && dz.DragOver());
    tree.FileDragLeave();
    CHECK(!dz.DragOver() && drops == 1);
    dz.Multiple(false);
    dz.Deliver({L"a.png", L"b.png"});
    CHECK(drops == 2 && got.size() == 1 && got[0] == L"a.png");
    dz.Accept(L"");
    dz.Deliver({L"c.bin"});
    CHECK(drops == 3 && got[0] == L"c.bin");
}

static void TestAutoSuggest() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({800, 600});
    // 自动补全：开头 > 词开头 > 包含；↓ 高亮、Enter 选中补进框里；Esc 收起；没高亮 Enter = OnQuery。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& box = host.Add<lg::AutoSuggestBox>(L"City");
    box.Items({L"Amsterdam", L"New Amsterdam", L"Rotterdam", L"Berlin"});
    std::wstring picked, queried;
    int changes = 0;
    box.OnPick([&](const lg::Suggestion& s) { picked = s.text; });
    box.OnQuery([&](const std::wstring& q) { queried = q; });
    box.OnTextChanged([&](std::wstring_view) { ++changes; });
    tree.Layout();
    box.Focus();
    CHECK(!box.IsOpen());
    for (wchar_t c : std::wstring(L"am")) tree.Char(c);
    CHECK(box.IsOpen() && box.ResultCount() == 3);
    CHECK(box.Result(0).text == L"Amsterdam" && box.Result(1).text == L"New Amsterdam" && box.Result(2).text == L"Rotterdam");
    CHECK(tree.KeyDown(0x28) && tree.KeyDown(0x28) && box.Highlighted() == 1);
    CHECK(tree.KeyDown(0x0d) && picked == L"New Amsterdam" && box.Text() == L"New Amsterdam" && !box.IsOpen());
    CHECK(changes == 3);
    CHECK(tree.KeyDown(0x28) && box.IsOpen() && box.ResultCount() == 1);
    CHECK(tree.KeyDown(0x1b) && !box.IsOpen());
    box.Text(L"");
    tree.Char(L'z');
    CHECK(!box.IsOpen() && box.ResultCount() == 0);
    tree.KeyDown(0x0d);
    CHECK(queried == L"z");
    box.EmptyText(L"No matches");
    tree.Char(L'q');
    CHECK(box.IsOpen() && box.ResultCount() == 0);
}

static void TestTeachingTip() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({800, 600});
    // 引导气泡：没目标不开；打开后焦点在气泡上，Enter 主按钮、Esc 关；主按钮没回调就关；LightDismiss 点外面关。
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    auto& btn = host.Add<lg::Button>(L"Share");
    auto& tip = host.Add<lg::TeachingTip>();
    int next = 0, closed = 0;
    tip.Title(L"Share").Text(L"Invite people by name.").OnClose([&] { ++closed; });
    tree.Layout();
    tip.Open();
    CHECK(!tip.IsOpen());
    tip.Target(btn).Action(L"Next", [&] { ++next; }).Step(0, 3);
    tip.Open();
    CHECK(tip.IsOpen() && tip.HasFocus());
    CHECK(tree.KeyDown(0x0d) && next == 1 && tip.IsOpen());
    CHECK(tree.KeyDown(0x1b) && !tip.IsOpen() && closed == 1);
    tip.Action(L"Got it");
    tip.Open();
    CHECK(tip.IsOpen() && tree.KeyDown(0x0d) && !tip.IsOpen() && closed == 2);
    tip.LightDismiss(true);
    tip.Open();
    CHECK(tip.IsOpen());
    tree.MouseDown({790.0f, 590.0f}, 1, 1);
    tree.MouseUp({790.0f, 590.0f}, 0, 1);
    CHECK(!tip.IsOpen() && closed == 3);
}

static void TestSplitAndToolbar() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 200});
    // 分裂按钮：Enter / 点主钮触发主动作；Remember 时选过的项成为主动作。
    auto& sb = tree.EmplaceRoot<lg::SplitButton>(L"Merge", lg::Icon::GitBranch);
    int main_hits = 0, squash = 0, last = -1;
    sb.OnClick([&] { ++main_hits; }).OnPick([&](int i) { last = i; });
    sb.AddItem(L"Merge");
    sb.AddItem(L"Squash and merge", [&] { ++squash; });
    sb.AddItem(L"");
    sb.AddItem(L"Rebase and merge");
    sb.Remember(true);
    tree.Layout();
    sb.Focus();
    CHECK(tree.KeyDown(0x0d) && main_hits == 1);
    const auto b = sb.AbsoluteBounds();
    const lg::Point mid{b.x + 30.0f, b.y + 18.0f};
    tree.MouseDown(mid, 1, 1);
    tree.MouseUp(mid, 0, 1);
    CHECK(main_hits == 2);
    sb.Pick(2);   // 分隔线：忽略
    CHECK(last == -1 && sb.Current() == -1);
    sb.Pick(1);
    CHECK(squash == 1 && last == 1 && sb.Current() == 1 && sb.Label() == L"Squash and merge");
    tree.Layout();
    sb.Focus();
    CHECK(tree.KeyDown(0x20) && squash == 2 && main_hits == 2);
    // 工具条：单选组、开关、命令；窄了收进溢出。
    auto& tb = tree.EmplaceRoot<lg::Toolbar>();
    int undo = 0;
    bool under = false;
    tb.Button(lg::Icon::Undo02, L"", [&] { ++undo; }, L"Undo");
    tb.Separator();
    const int hand = tb.Choice(0, lg::Icon::Hand, L"", true, {}, L"Hand");
    const int pick = tb.Choice(0, lg::Icon::Cursor01, L"", false, {}, L"Select");
    tb.Separator();
    const int u = tb.Toggle(lg::Icon::Underline, L"", false, [&](bool on) { under = on; }, L"Underline");
    tb.Button(lg::Icon::Share08, L"Share", {});
    tree.Layout();
    CHECK(tb.Selected(0) == hand && tb.VisibleCount() == tb.Count());
    tb.Focus();
    CHECK(tree.KeyDown(0x24) && tree.KeyDown(0x0d) && undo == 1);
    CHECK(tree.KeyDown(0x27) && tree.KeyDown(0x27) && tree.KeyDown(0x20) && tb.Selected(0) == pick);
    CHECK(tree.KeyDown(0x27) && tree.KeyDown(0x0d) && under && tb.IsOn(u));
    const auto tbb = tb.AbsoluteBounds();
    const lg::Point first{tbb.x + 4.0f + 18.0f, tbb.y + 22.0f};
    tree.MouseDown(first, 1, 1);
    tree.MouseUp(first, 0, 1);
    CHECK(undo == 2);
    tree.SetClientSize({150, 200});
    tree.Layout();
    CHECK(tb.VisibleCount() < tb.Count() && tb.VisibleCount() >= 1);
}

static void TestTimeAndCarousel() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 400});
    // 表盘：键盘调值、换组、上下午；点表盘 3 点钟位置选 3 点并自动换到分钟。
    auto& tp = tree.EmplaceRoot<lg::TimePicker>(9, 41);
    int got_h = -1, got_m = -1;
    tp.OnChange([&](int h, int m) { got_h = h; got_m = m; });
    tree.Layout();
    tp.Focus();
    CHECK(tree.KeyDown(0x26) && got_h == 10 && tp.Minute() == 41);
    CHECK(tree.KeyDown(0x50) && tp.Hour() == 22 && tree.KeyDown(0x41) && tp.Hour() == 10);
    CHECK(tree.KeyDown(0x27) && tp.EditingMinutes() && tree.KeyDown(0x28) && got_m == 40);
    CHECK(tree.KeyDown(0x25) && !tp.EditingMinutes());
    const auto b = tp.AbsoluteBounds();
    const lg::Point three{b.x + 148.0f + 96.0f, b.y + 212.0f};
    tree.MouseDown(three, 1, 1);
    tree.MouseUp(three, 0, 1);
    CHECK(tp.Hour() == 3 && tp.EditingMinutes());
    const lg::Point half{b.x + 148.0f, b.y + 212.0f + 96.0f};   // 分钟盘 6 点钟 = 30 分
    tree.MouseDown(half, 1, 1);
    tree.MouseUp(half, 0, 1);
    CHECK(tp.Minute() == 30 && tp.Hour() == 3);
    tp.HourCycle(24).EditMinutes(false);
    tree.Layout();
    const lg::Point inner{b.x + 148.0f + 60.0f, b.y + 212.0f};   // 24 小时内圈 3 点钟 = 15 点
    tree.MouseDown(inner, 1, 1);
    tree.MouseUp(inner, 0, 1);
    CHECK(tp.Hour() == 15);
    // 轮播：键盘、箭头、点。
    auto& car = tree.EmplaceRoot<lg::Carousel>();
    int idx = -1;
    car.Add(lg::IconImage(), L"A");
    car.OnChange([&](int i) { idx = i; });
    car.Add(lg::IconImage(), L"B");
    car.Add(lg::IconImage(), L"C");
    car.Add(lg::IconImage(), L"D");
    tree.Layout();
    car.Focus();
    CHECK(tree.KeyDown(0x27) && idx == 1 && tree.KeyDown(0x23) && car.Index() == 3 && tree.KeyDown(0x24) && car.Index() == 0);
    const auto cb = car.AbsoluteBounds();
    const lg::Point next{cb.Right() - 34.0f, cb.y + 140.0f};
    tree.MouseDown(next, 1, 1);
    tree.MouseUp(next, 0, 1);
    CHECK(car.Index() == 1 && idx == 1);
    const lg::Point dot3{cb.x + cb.w * 0.5f + 21.0f, cb.y + 258.0f};
    tree.MouseDown(dot3, 1, 1);
    tree.MouseUp(dot3, 0, 1);
    CHECK(car.Index() == 3 && idx == 3);
}

static void TestNavigationView() {
    using namespace lg;
    rt::Tree tree;
    tree.SetClientSize({600, 600});
    auto& nav = tree.EmplaceRoot<lg::NavigationView>();
    int got = -1, toggles = 0;
    nav.Title(L"T").Height(480.0f);
    nav.Item(lg::Icon::Home01, L"Home");
    nav.Item(lg::Icon::Search01, L"Explore");
    nav.Section(L"Library");
    nav.Item(lg::Icon::Image01, L"Photos");
    const int settings = nav.FooterItem(lg::Icon::Settings02, L"Settings");
    nav.OnSelect([&](int i) { got = i; });
    nav.OnToggle([&](bool) { ++toggles; });
    tree.Layout();
    CHECK(nav.Selected() == 0 && settings == 4);
    const auto b = nav.AbsoluteBounds();
    CHECK(b.h >= 480.0f && b.w >= 56.0f);
    nav.Focus();
    // ↓ 跳过小标题；End 到底部项；Home 回来
    CHECK(tree.KeyDown(0x28) && got == 1 && tree.KeyDown(0x28) && got == 3);
    CHECK(tree.KeyDown(0x23) && got == settings && tree.KeyDown(0x24) && got == 0);
    // 点第二行（顶栏 8 + 40 + 8，行高 40 + 2）
    const lg::Point explore{b.x + 100.0f, b.y + 56.0f + 42.0f + 20.0f};
    tree.MouseDown(explore, 1, 1);
    tree.MouseUp(explore, 0, 1);
    CHECK(got == 1 && nav.Selected() == 1);
    // 底部项钉在底部
    const lg::Point foot{b.x + 100.0f, b.Bottom() - 8.0f - 20.0f};
    tree.MouseDown(foot, 1, 1);
    tree.MouseUp(foot, 0, 1);
    CHECK(got == settings);
    // 汉堡钮：收起 / → 展开
    const lg::Point burger{b.x + 28.0f, b.y + 28.0f};
    tree.MouseDown(burger, 1, 1);
    tree.MouseUp(burger, 0, 1);
    CHECK(!nav.IsExpanded() && toggles == 1);
    CHECK(tree.KeyDown(0x27) && nav.IsExpanded() && toggles == 2);
    nav.Select(2);
    CHECK(nav.Selected() == settings);   // 小标题不可选：选中不变
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    lg::App::Init();
    std::puts("Workspace");
    TestWorkspace();
    std::puts("Collections");
    TestCollections();
    std::puts("Assets");
    TestAssets();
    std::puts("DataGrid");
    TestDataGrid();
    std::puts("Surfaces");
    TestSurfaces();
    std::puts("Editors");
    TestEditors();
    std::puts("Icons");
    TestIcons();
    std::puts("RangeAndCalendar");
    TestRangeAndCalendar();
    std::puts("InfoAndRating");
    TestInfoAndRating();
    std::puts("SplitAndToolbar");
    TestSplitAndToolbar();
    std::puts("TimeAndCarousel");
    TestTimeAndCarousel();
    std::puts("NavigationView");
    TestNavigationView();
    std::puts("Steps");
    TestSteps();
    std::puts("CompleteWave");
    TestCompleteWave();
    std::puts("DatePicker");
    TestDatePicker();
    std::puts("TeachingTip");
    TestTeachingTip();
    std::puts("AutoSuggestBox");
    TestAutoSuggest();
    std::puts("Gauge");
    TestGauge();
    std::puts("Timeline");
    TestTimeline();
    std::puts("Chart");
    TestChart();
    std::puts("Kbd");
    TestKbd();
    std::puts("Flyout");
    TestFlyout();
    std::puts("DropZone");
    TestDropZone();
    std::printf("CONTROLS %s (%d checks, %d failures)\n", failures ? "FAIL" : "ALL PASS", checks, failures);
    return failures != 0;
}
