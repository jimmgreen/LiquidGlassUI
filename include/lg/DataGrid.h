// lg/DataGrid.h —— 固定表头、双轴滚动的可编辑数据表。行号始终指向传入的原始数据。
#pragma once
#include "Control.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

enum class GridKind { Text, Number, Choice, Check, Button, Progress, Custom };
enum class GridCheck { Off, Mixed, On };

struct GridColumn {
    std::wstring title;
    float width = 120.0f;       // DIP；拖动表头右边界可调整
    GridKind kind = GridKind::Text;
    bool editable = false;      // 文本、数字、选择、勾选列；按钮始终可用
    bool sortable = true;
    lg::Align align = lg::Align::Leading;
    std::vector<std::wstring> choices;
    std::wstring font;          // 内容字体族，例如工程符号字体
    float grow = 0.0f;          // 按权重分配视口剩余宽度
    bool visible = true;
    bool allow_empty = false;   // 数字列允许清空
};

// 勾选用 L"1" / L"0"，进度用 0..100。缺项视为空，数字按有限十进制数排序。
using GridRow = std::vector<std::wstring>;

struct GridCellUpdate {
    int row, column;
    std::wstring value;
};

namespace detail { class GridBody; }

class DataGrid : public lg::PanelOf<DataGrid> {
public:
    using CellEvent = std::function<void(int row, int column)>;
    using EditEvent = std::function<void(int row, int column, const std::wstring& value)>;
    // 自绘只在 Custom 列调用；prepare=true 时准备文字等资源，false 时在格内绘制。回调内不要修改表格。
    using PaintEvent = std::function<void(lg::Painter&, const lg::Theme&, lg::Rect, int row, int column, bool prepare)>;

    DataGrid();
    ~DataGrid() override;
    DataGrid& Columns(std::vector<GridColumn> columns);
    DataGrid& Rows(std::vector<GridRow> rows);
    DataGrid& RowHeight(float height);
    DataGrid& ColumnWidth(int column, float width);
    float ColumnWidth(int column) const noexcept;
    DataGrid& ColumnVisible(int column, bool visible);
    bool ColumnVisible(int column) const noexcept;
    float ColumnsWidth() const noexcept;   // 可见列实际总宽
    lg::Size ContentSize() const noexcept;  // 不滚动所需的最小宽、高，含表头和留白
    // 谓词接收原始行列号，列 editable 为真时再细分。外部条件变化后调用 Refresh()。
    DataGrid& EditableWhen(std::function<bool(int, int)> predicate);
    bool CanEdit(int row, int column) const;
    DataGrid& Refresh();
    int Count() const noexcept;
    int ColumnCount() const noexcept;
    const std::wstring& Cell(int row, int column) const;
    // 程序同步不触发 OnEdit；Edit 按用户编辑路径检查列类型、可写性和输入，值变化时通知。
    DataGrid& SetCell(int row, int column, std::wstring value);
    // 按原始行号依次写入，忽略越界项。只在最后统计勾选、排序和重绘一次，不触发 OnEdit。
    DataGrid& SetCells(std::vector<GridCellUpdate> updates);
    bool Edit(int row, int column, std::wstring value);
    bool BeginEdit(int row, int column);
    bool CommitEdit();
    void CancelEdit();
    bool Editing() const noexcept;
    GridCheck CheckState(int column) const noexcept;
    DataGrid& CheckAll(int column, bool on);
    DataGrid& Highlight(int row, bool on = true);
    DataGrid& Select(int row, int column = 0);
    int Selected() const noexcept;
    int SelectedColumn() const noexcept;
    DataGrid& Sort(int column, bool ascending = true);   // -1 恢复数据顺序
    int SortColumn() const noexcept;
    bool Ascending() const noexcept;
    int DataIndex(int visible_index) const noexcept;
    int ViewIndex(int row) const noexcept;

    DataGrid& OnSelect(CellEvent fn);
    // 文本、数字等普通格内松开时触发，重复点击同一格仍通知。按钮等操作列沿用 OnActivate / OnEdit。
    DataGrid& OnCellClick(CellEvent fn);
    DataGrid& CellSelection(bool enabled = true);   // 选中透镜只覆盖当前格，默认整行
    // 传入原始行列号。回调只查询提示内容，空串表示该格不提示。
    DataGrid& CellToolTip(std::function<std::wstring(int, int)> fn);
    // 仅接管表体纵向滚轮，返回 false 继续交给滚动视口。
    DataGrid& OnWheelScroll(std::function<bool(float)> fn);
    DataGrid& OnActivate(CellEvent fn);   // 双击 / Enter / 按钮
    DataGrid& OnEdit(EditEvent fn);      // 表头全选只通知一次，row = -1
    DataGrid& OnPaintCell(PaintEvent fn);

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter&, const lg::Theme&) override;
    void Draw(lg::Painter&, const lg::Theme&) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    lg::CursorShape CursorAt(lg::Point local) const override;
    bool Focusable() const noexcept override;
    bool OnKey(uint32_t vk) override;
    lg::AutomationControlType AutomationType() const noexcept override;
    int AutomationSelectedIndex() const noexcept override;
    int AutomationItemCount() const noexcept override;
    bool AutomationSelectIndex(int index) override;
    std::wstring AutomationItemName(int index) const override;

private:
    friend class detail::GridBody;
    using lg::Panel::Add;
    using lg::Panel::Clear;
    using lg::Panel::Remove;
    DataGrid& SetCurrent(int row, int column, bool reveal);
    detail::GridBody* body_ = nullptr;
};

}  // namespace lg
