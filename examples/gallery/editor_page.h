// Gallery 的编辑控件演示，借用当前页面的网格背景和主题。
void PageEditors(lg::Window&, lg::Column& page) {
    using namespace lg;
    const std::vector<std::wstring> layers{L"Grid", L"Walls", L"Doors & windows", L"Dimensions", L"Notes",
        L"Room names", L"Columns", L"Hatch", L"Stairs", L"Beams", L"Slabs", L"Levels", L"Callouts", L"Title block"};
    {
        auto& grid = Ex(page, L"Layer picker", L"Type to filter or enter a new layer name. Arrow keys to choose, Esc to restore.").Add<GridStage>();
        grid.Center(0.0f, 224.0f);
        auto& row = grid.Add<Row>();
        row.Spacing(16.0f).AlignCross(CrossAlign::Center);
        auto& layer = row.Add<lg::ComboBox>(L"Search or type a layer");
        layer.Width(264).Options(layers).History({L"Dimensions", L"Notes"}).MaxVisibleRows(5)
            .OnValueChange([](const auto& name) { GalleryToast(name); });
        layer.Editor().StartIcon(lg::Icon::Search01)
            .Under([&grid](const Rect& r, std::vector<GlassOverlay>& out) { grid.Lines(r, out); });
        row.Add<lg::ComboBox>().Editable(false).Options({L"Current layer only", L"All visible layers", L"All layers"})
            .Value(L"All visible layers").Width(170);
    }
    {
        auto& grid = Ex(page, L"Plot settings", L"Step the copies, or type a length from 0 to 5,000 mm. Enter commits; out-of-range input is kept as typed.").Add<GridStage>();
        grid.Center(0.0f, 170.0f);
        auto& row = grid.Add<Row>();
        row.Spacing(18.0f).AlignCross(CrossAlign::Center);
        row.Add<lg::NumberBox>(1, 12).Value(2).StartIcon(lg::Icon::FileEdit).End(L"copies").Width(188);
        row.Add<lg::NumberBox>(0, 5000, 25, 2).Value(850).AutoCorrect(false).CommitOnBlur(false)
            .ShowStepper(false).Start(L"Length").End(L"mm").Width(222);
    }
    {
        auto& grid = Ex(page, L"Favourite commands", L"Add commands with Enter or a comma, up to 8. Backspace on an empty field removes the last one.").Add<GridStage>();
        grid.Center(0.0f, 192.0f);
        grid.Add<lg::TokenBox>(L"Add a command").Width(400).MaxTokens(8)
            .Tokens({L"LINE", L"OFFSET", L"COPY", L"TRIM"});
    }
    {
        auto& row = Ex(page, L"Compact selects", L"Scroll through the layers; End jumps to the last one.").Add<Row>();
        row.Spacing(14.0f).AlignCross(CrossAlign::Center);
        auto& select = row.Add<lg::Select>(L"Target layer");
        select.SizeClass(GlassSize::Small).Width(202).MaxVisibleRows(4).Value(L"Callouts");
        for (const auto& name : layers) select.Option(name, name);
        row.Add<lg::Select>(L"Line type").SizeClass(GlassSize::Small).Width(176)
            .Option(L"solid", L"Solid").Option(L"dash", L"Dashed").Option(L"center", L"Dash-dot").Value(L"solid");
    }
}
