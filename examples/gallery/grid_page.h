// 示例和控件共用一份数据；回调始终按原始行号定位，不受排序影响。
void PageDataGrid(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& frame = Ex(page, L"Batch plot", L"Double-click a name or a count to edit. Click a header to sort, drag a column edge to resize.");
    auto& print = frame.Add<lg::DataGrid>();
    print.MinSize({0, 316}).MaxSize({760, 316}).AccessibleName(L"Batch plot");
    print.Columns({
        {L"Plot", 44, GridKind::Check, true, false},
        {L"Sheet name", 128, GridKind::Text, true, true, lg::Align::Leading, {}, {}, 1},
        {L"Paper", 72, GridKind::Choice, true, true, lg::Align::Leading, {L"A1", L"A2", L"A3", L"A4"}},
        {L"Copies", 64, GridKind::Number, true, true, lg::Align::Trailing},
        {L"Progress", 110, GridKind::Progress},
        {L"Action", 72, GridKind::Button, false, false, lg::Align::Center}
    }).Rows({
        {L"1", L"A01   Site plan",   L"A1", L"2", L"100", L"Reset"},
        {L"1", L"A02   Ground floor plan",      L"A2", L"1", L"74",  L"Done"},
        {L"0", L"A03   Mezzanine plan",   L"A3", L"1", L"32",  L"Done"},
        {L"1", L"A04   Roof plan",   L"A2", L"4", L"0",   L"Done"},
        {L"0", L"A05   East elevation", L"A1", L"3", L"0",   L"Done"},
        {L"1", L"A06   Details",     L"A4", L"8", L"0",   L"Done"}
    }).RowHeight(43).Select(1, 1);
    auto& status = frame.Add<LiveText>(420.0f);
    status.SetText(L"4 of 6 selected");
    print.OnEdit([&print, &status](int, int, const std::wstring&) {
        int count = 0;
        for (int i = 0; i < print.Count(); ++i) count += print.Cell(i, 0) == L"1";
        status.SetText(L"" + std::to_wstring(count) + L" of 6 selected");
    });
    print.OnActivate([&print](int r, int c) {
        if (c != 5) return;
        const bool done = print.Cell(r, 4) == L"100";
        print.SetCell(r, 4, done ? L"0" : L"100").SetCell(r, 5, done ? L"Done" : L"Reset");
    });

    auto& panel = Ex(page, L"Window schedule", L"10,000 rows; Home and End jump. F2 edits a size, Enter saves, Esc cancels.");
    auto& schedule = panel.Add<lg::DataGrid>();
    schedule.MinSize({0, 296}).MaxSize({760, 296}).AccessibleName(L"Window schedule");
    std::vector<GridRow> schedule_rows;
    schedule_rows.reserve(10000);
    for (int i = 0; i < 10000; ++i) {
        schedule_rows.push_back({L"W-" + std::to_wstring(10001 + i),
            i % 2 ? L"North" : L"South", std::to_wstring(900 + (i * 3 % 7) * 150),
            std::to_wstring(1200 + (i % 5) * 200), L""});
    }
    schedule.Columns({
        {L"Mark", 105, GridKind::Text, false, true, lg::Align::Leading, {}, {}, 1},
        {L"Elevation", 110, GridKind::Choice, true, true, lg::Align::Leading, {L"North", L"South", L"East", L"West"}},
        {L"Width (mm)", 108, GridKind::Number, true, true, lg::Align::Trailing},
        {L"Height (mm)", 116, GridKind::Number, true, true, lg::Align::Trailing},
        {L"Type", 88, GridKind::Custom, false, false, lg::Align::Center}
    }).Rows(std::move(schedule_rows)).RowHeight(39).Highlight(3).Select(0, 2);
    schedule.OnPaintCell([&schedule](lg::Painter& p, const lg::Theme& t, lg::Rect box, int r, int, bool prepare) {
        if (prepare) return;
        const auto ink = PageOf(schedule, t).foreground;
        const auto dimension = [&schedule, r](int c) {
            const auto raw = std::wcstod(schedule.Cell(r, c).c_str(), nullptr);
            return static_cast<float>(std::clamp(raw, 200.0, 2400.0) / 100.0);
        };
        const float w = dimension(2), h = dimension(3);
        const lg::Rect frame_box{box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h};
        p.StrokeRoundedRect(frame_box, 1.5f, ink, 1.25f);
        p.FillRoundedRect({frame_box.x + w / 2 - 0.5f, frame_box.y, 1, h}, 0, ink);
    });
}
