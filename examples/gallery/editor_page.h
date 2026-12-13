// Gallery 的编辑控件演示，借用当前页面的网格背景和主题。
void PageEditors(lg::Window&, lg::Column& page) {
    using namespace lg;
    const std::vector<std::wstring> layers{L"轴网", L"墙体", L"门窗", L"尺寸标注", L"文字说明",
        L"房间名称", L"柱网", L"填充", L"楼梯", L"梁", L"板", L"标高", L"详图索引", L"图框"};
    {
        auto& grid = Ex(page, L"图层选择", L"输入关键字筛选，也可输入新的图层名。用方向键选择，按 Esc 还原。").Add<GridStage>();
        grid.Center(0.0f, 224.0f);
        auto& row = grid.Add<Row>();
        row.Spacing(16.0f).AlignCross(CrossAlign::Center);
        auto& layer = row.Add<lg::ComboBox>(L"搜索或输入图层名");
        layer.Width(264).Options(layers).History({L"尺寸标注", L"文字说明"}).MaxVisibleRows(5)
            .OnValueChange([](const auto& name) { GalleryToast(name); });
        layer.Editor().StartIcon(lg::Icon::Search01)
            .Under([&grid](const Rect& r, std::vector<GlassOverlay>& out) { grid.Lines(r, out); });
        row.Add<lg::ComboBox>().Editable(false).Options({L"仅当前图层", L"所有可见图层", L"全部图层"})
            .Value(L"所有可见图层").Width(170);
    }
    {
        auto& grid = Ex(page, L"出图参数", L"按步长调整份数，或输入 0 至 5,000 毫米的长度。回车提交，超限时保留原输入。").Add<GridStage>();
        grid.Center(0.0f, 170.0f);
        auto& row = grid.Add<Row>();
        row.Spacing(18.0f).AlignCross(CrossAlign::Center);
        row.Add<lg::NumberBox>(1, 12).Value(2).StartIcon(lg::Icon::FileEdit).End(L"份").Width(188);
        row.Add<lg::NumberBox>(0, 5000, 25, 2).Value(850).AutoCorrect(false).CommitOnBlur(false)
            .ShowStepper(false).Start(L"长度").End(L"mm").Width(222);
    }
    {
        auto& grid = Ex(page, L"常用命令", L"用回车或逗号添加命令，最多 8 条。输入框为空时，按退格删除最后一条。").Add<GridStage>();
        grid.Center(0.0f, 192.0f);
        grid.Add<lg::TokenBox>(L"添加命令").Width(400).MaxTokens(8)
            .Tokens({L"LINE", L"OFFSET", L"COPY", L"TRIM"});
    }
    {
        auto& row = Ex(page, L"紧凑下拉框", L"滚动浏览图层，按 End 跳到最后一项。").Add<Row>();
        row.Spacing(14.0f).AlignCross(CrossAlign::Center);
        auto& select = row.Add<lg::Select>(L"目标图层");
        select.SizeClass(GlassSize::Small).Width(202).MaxVisibleRows(4).Value(L"详图索引");
        for (const auto& name : layers) select.Option(name, name);
        row.Add<lg::Select>(L"线型").SizeClass(GlassSize::Small).Width(176)
            .Option(L"solid", L"实线").Option(L"dash", L"虚线").Option(L"center", L"点划线").Value(L"solid");
    }
}
