#pragma once
#include "lg/DataGrid.h"
#include "lg/runtime/Tree.h"

void TestDataGrid() {
    using namespace lg;
    rt::Tree tree;
    auto& grid = tree.EmplaceRoot<DataGrid>();
    tree.SetClientSize({540, 224});
    grid.Columns({
        {L"Row", 100, GridKind::Text, true},
        {L"Height", 90, GridKind::Number, true},
        {L"Include", 50, GridKind::Check, true},
        {L"Format", 100, GridKind::Choice, true, true, lg::Align::Leading, {L"A1", L"A2", L"A3"}},
        {L"Action", 80, GridKind::Button, false, false},
        {L"Ratio", 90, GridKind::Progress}
    }).Rows({{L"b", L"10", L"1", L"A2", L"Run", L"85"},
             {L"a", L"2", L"0", L"A1", L"Run", L"100"},
             {L"c", L"2", L"0", L"A3", L"Run", L"1"},
             {L"d"}}).RowHeight(40);
    tree.Layout();
    auto click = [&](float x, float y) {
        tree.MouseDown({x, y}, rt::kMouseLeft, rt::kMouseLeft);
        tree.MouseUp({x, y}, 0, rt::kMouseLeft);
    };
    int changes = 0, row = -2, col = -2, activated = -1;
    grid.OnEdit([&](int r, int c, const std::wstring&) { ++changes; row = r; col = c; })
        .OnActivate([&](int r, int) { activated = r; });
    CHECK(grid.Count() == 4 && grid.ColumnCount() == 6);
    CHECK(grid.Cell(3, 1).empty() && grid.DataIndex(-1) == -1 && grid.ViewIndex(4) == -1);
    CHECK(grid.CheckState(2) == GridCheck::Mixed);
    click(216, 20);
    CHECK(changes == 1 && row == -1 && col == 2 && grid.CheckState(2) == GridCheck::On);
    CHECK(grid.Cell(3, 2) == L"1");
    grid.CheckAll(2, false);
    CHECK(grid.CheckState(2) == GridCheck::Off && changes == 1);
    grid.Select(0, 1);
    click(140, 20);
    CHECK(grid.Selected() == 0 && grid.ViewIndex(0) == 2);
    CHECK(grid.DataIndex(0) == 1 && grid.DataIndex(1) == 2 && grid.DataIndex(3) == 3);
    click(140, 20);
    CHECK(grid.DataIndex(0) == 0 && !grid.Ascending() && grid.DataIndex(3) == 3);
    CHECK(!grid.Edit(0, 1, L"nan") && !grid.Edit(0, 1, L"12px") && !grid.Edit(0, 1, L"1e999"));
    CHECK(!grid.Edit(0, 3, L"A4") && !grid.Edit(0, 4, L"X") && !grid.Edit(0, 2, L"yes"));
    CHECK(grid.Edit(0, 1, L"-1.25") && grid.DataIndex(2) == 0 && changes == 2);
    CHECK(grid.Edit(0, 1, L"-1.25") && changes == 2);
    grid.SetCell(1, 1, L"11").Sort(1);
    CHECK(grid.DataIndex(0) == 0 && grid.DataIndex(1) == 2);
    click(215, 100);
    CHECK(row == 2 && col == 2 && grid.Cell(2, 2) == L"1");
    CHECK(tree.KeyDown(0x20) && grid.Cell(2, 2) == L"0");
    click(385, 100);
    CHECK(activated == 2);
    tree.MouseDoubleClick({38, 100}, rt::kMouseLeft);
    tree.MouseUp({38, 100}, 0, rt::kMouseLeft);
    CHECK(grid.Editing() && grid.Selected() == 2);
    CHECK(tree.Char(L'X') && tree.KeyDown(0x0D));
    CHECK(!grid.Editing() && grid.Cell(2, 0) == L"X" && row == 2 && col == 0);
    CHECK(tree.KeyDown(0x27) && tree.KeyDown(0x71));
    CHECK(tree.Char(L'x') && tree.KeyDown(0x0D) && grid.Editing());
    CHECK(tree.KeyDown(0x1B) && !grid.Editing() && grid.Cell(2, 1) == L"2");
    CHECK(grid.BeginEdit(0, 1) && tree.Char(L'7'));
    grid.Sort(0);
    CHECK(tree.KeyDown(0x0D) && grid.Cell(0, 1) == L"7" && row == 0);
    CHECK(grid.BeginEdit(1, 0) && tree.Char(L'Q'));
    click(140, 100);
    CHECK(!grid.Editing() && grid.Cell(1, 0) == L"Q");
    CHECK(grid.BeginEdit(0, 3));
    CHECK(tree.KeyDown(0x28) && tree.KeyDown(0x0D));
    CHECK(!grid.Editing() && grid.Cell(0, 3) == L"A3");
    CHECK(grid.BeginEdit(0, 3) && tree.KeyDown(0x1B) && !grid.Editing());
    tree.MouseDown({106, 20}, rt::kMouseLeft, rt::kMouseLeft);
    tree.MouseMove({130, 20}, rt::kMouseLeft);
    tree.MouseUp({130, 20}, 0, rt::kMouseLeft);
    CHECK(grid.ColumnWidth(0) == 124);
    CHECK(grid.ColumnsWidth() == 534 && grid.ContentSize().h == 217);
    grid.Select(1, 1).ColumnVisible(1, false);
    CHECK(grid.SelectedColumn() == 2 && grid.ColumnWidth(1) == 0);
    CHECK(tree.KeyDown(0x25) && grid.SelectedColumn() == 0);
    CHECK(tree.KeyDown(0x27) && grid.SelectedColumn() == 2);
    CHECK(!grid.BeginEdit(1, 1));
    grid.ColumnVisible(1, true).EditableWhen([](int r, int) { return r != 1; });
    CHECK(!grid.BeginEdit(1, 1) && !grid.Edit(1, 0, L"locked"));
    grid.CheckAll(2, true);
    CHECK(grid.Cell(1, 2) == L"0" && grid.CheckState(2) == GridCheck::On);
    grid.EditableWhen({});
    CHECK(grid.CheckState(2) == GridCheck::Mixed);
    GridColumn number{L"mm", 90, GridKind::Number, true};
    number.allow_empty = true;
    grid.Columns({number});
    CHECK(grid.Edit(0, 0, L"") && grid.Cell(0, 0).empty());
    grid.Sort(-1).Rows(std::vector<GridRow>(10000, GridRow{L"Row", L"1"}));
    tree.Layout();
    grid.Focus();
    CHECK(tree.KeyDown(0x23) && grid.Selected() == 9999);
    CHECK(tree.KeyDown(0x26) && grid.Selected() == 9998);
    CHECK(tree.KeyDown(0x24) && grid.Selected() == 0);
    CHECK(tree.FocusOrder().size() == 1);   // 一万行仍只有表格一个焦点，不创建逐格控件
    CHECK(grid.BeginEdit(0, 0));
    grid.Rows({});
    CHECK(!grid.Editing() && grid.Count() == 0 && grid.Selected() == -1);
    grid.Columns({{L"Action", 120, GridKind::Button, false, false}})
        .Rows(std::vector<GridRow>(12, GridRow{L"Open"}));
    tree.SetClientSize({320, 159});
    tree.Layout();
    click(65, 129);  // 第三行下沿被裁掉，按下时不应自动滚动
    CHECK(activated == 2 && grid.Selected() == 2);
    int clicks = 0;
    float wheel = 0;
    grid.Columns({{L"A", 110}, {L"B", 110}}).Rows({{L"a", L"b"}})
        .CellSelection()
        .OnCellClick([&](int r, int c) { if (r == 0 && c == 0) ++clicks; })
        .CellToolTip([&](int r, int c) { return grid.Cell(r, c); })
        .OnWheelScroll([&](float delta) { wheel += delta; return true; });
    tree.Layout();
    click(45, 60);
    click(45, 60);
    CHECK(clicks == 2);
    tree.MouseMove({45, 60}, 0);
    auto* cell = tree.Hovered();
    CHECK(cell && cell->ToolTip() == L"a" && cell->ToolTipAnchor().Contains(45, 60));
    tree.MouseMove({155, 60}, 0);
    CHECK(cell && cell->ToolTip() == L"b" && cell->ToolTipAnchor().Contains(155, 60));
    CHECK(tree.Wheel({155, 60}, -1) && wheel == -1);
    grid.OnWheelScroll({}).CellToolTip({});
    CHECK(cell && !cell->HasToolTip());
    CHECK(!tree.Wheel({155, 60}, -1) && wheel == -1);
    tree.MouseLeave();
    for (int i = 0; i < 240 && tree.Animating(); ++i) tree.Tick(1.0f / 60.0f);
    CHECK(!tree.Animating());

    // 后台进度按数据行批量刷新。排序和勾选统计只看整批最终值，保留未被覆盖的输入。
    int eligibilityCalls = 0;
    grid.Columns({{L"Name", 110, GridKind::Text, true},
                  {L"Print", 80, GridKind::Check, true},
                  {L"Progress", 110, GridKind::Progress}})
        .Rows({{L"A", L"0", L"0"}, {L"B", L"1", L"10"}, {L"C", L"0", L"20"}})
        .EditableWhen([&](int r, int c) {
            if (c != 1) return true;
            ++eligibilityCalls;
            return grid.Cell(r, 0) != L"skip";
        }).Sort(2);
    tree.Layout();
    const int before = changes;
    CHECK(grid.BeginEdit(0, 0) && tree.Char(L'Z'));
    eligibilityCalls = 0;
    grid.SetCells({{0, 2, L"80"}, {0, 1, L"1"}, {1, 2, L"2"}, {0, 2, L"10"},
                   {2, 0, L"skip"}, {2, 2, L"2"}, {-1, 2, L"4"}, {0, 3, L"?"}});
    CHECK(eligibilityCalls == 3 && grid.CheckState(1) == GridCheck::On && changes == before);
    CHECK(grid.DataIndex(0) == 1 && grid.DataIndex(1) == 2 && grid.ViewIndex(0) == 2);
    CHECK(grid.Selected() == 0 && grid.Editing() && grid.Cell(0, 2) == L"10");
    grid.SetCells({}).SetCells({{0, 2, L"10"}, {3, 1, L"1"}});
    CHECK(eligibilityCalls == 3 && tree.KeyDown(0x0D) && grid.Cell(0, 0) == L"Z");
    CHECK(grid.BeginEdit(1, 0) && tree.Char(L'X'));
    grid.SetCells({{1, 0, L"replaced"}});
    CHECK(!grid.Editing() && grid.Cell(1, 0) == L"replaced" && changes == before + 1);
    grid.EditableWhen({}).SetCells({{0, 1, L"0"}, {0, 1, L"1"}, {2, 1, L"1"}});
    CHECK(grid.CheckState(1) == GridCheck::On);
}
