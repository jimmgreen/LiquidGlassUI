// lg/List.h —— 玻璃列表（虚拟化：只排版、只画视口里的行）。文件列表、搜索结果、批注列表。
//   行       图标 + 标题（14/500）+ 可选说明第二行（12，次级）+ 右侧尾注（12，三级，等宽数字）
//   悬停     一块很淡的玻璃胶囊跟着指针在行间滑（欠阻尼弹簧，带一点晃）
//   选中     静止时是一块凸起的磨砂玻璃胶囊（与 Tabs 的平高亮同一语言）；换选中项时它变成清透透镜
//            滑过去——沿运动方向拉长（TRAVEL 0.35）、弯折经过的行，落位时轻轻一闪（GLOW brief）
//   空状态   Empty(图标, 标题, 提示)：一颗清透玻璃珠托着图标，下面两行字，居中
// 滚动沿用 lg::Scroll（Slider 滑块式滚动条）；键盘换行时自动滚入视野。
// 静止零开销：只在悬停、换行时请求动画时钟；十万行也只排可见的十几行。
// Events: OnSelect(index)、OnActivate(index)（双击 / Enter）
// Keys: ↑ ↓ Home End PageUp PageDown Enter
#pragma once
#include "Scroll.h"
#include "Icons.h"
#include "IconImage.h"
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace lg {

struct ListItem {
    lg::Icon icon = lg::Icon::None;
    std::wstring title;
    std::wstring detail;     // 第二行（空 = 单行）
    std::wstring trailing;   // 右侧尾注：页数、大小、时间
    lg::IconImage image;     // 彩色图标（非空时代替 icon，同一位置、同一尺寸）
    // 自绘回调收到准备 / 绘制阶段和图标槽，不在回调中改变列表。
    std::function<void(lg::Painter&, const lg::Theme&, lg::Rect, bool prepare)> draw_icon;
};

struct ListGroup {
    std::wstring id, title;
    std::vector<ListItem> items;
    bool expanded = true;
};

namespace detail {
class ListBody;
}

class List : public lg::Scroll {
public:
    List();
    ~List() override;

    List& Items(std::vector<ListItem> items);
    // 分组模式的选中与激活事件仍给出视图行。数据行按原始输入顺序编号，组头为 -1。
    List& Groups(std::vector<ListGroup> groups);
    List& ExpandGroup(std::wstring_view id, bool expanded);
    bool GroupExpanded(std::wstring_view id) const;
    int DataIndex(int view) const noexcept;
    int ViewIndex(int data) const noexcept;
    int SelectedDataIndex() const noexcept { return DataIndex(Selected()); }
    List& ActivateOnClick(bool enabled = true);
    List& OnGroupExpanded(std::function<void(std::wstring_view, bool)> fn);
    List& Add(ListItem item);
    List& Add(lg::Icon icon, std::wstring_view title, std::wstring_view detail = {}, std::wstring_view trailing = {});
    List& Clear();
    size_t Count() const noexcept;
    const ListItem& Item(size_t index) const;

    // 选中某行（-1 = 不选）；有窗口时透镜滑过去，并把该行滚进视野。
    List& Select(int index);
    int Selected() const noexcept;
    // 行高（DIP）；0 = 自动（单行 40，有说明的行 56）。
    List& RowHeight(float height);
    // 空状态：没有任何行时显示。
    List& Empty(lg::Icon icon, std::wstring_view title, std::wstring_view hint = {});
    // 选中胶囊着色（a = 0 = 磨砂白 / 暗页淡白，默认）。
    List& SelectionTint(lg::Color color);
    // 命令列表：分组细线、选中标记和更清晰的别名，不改变行高、索引或激活方式。
    List& CommandStyle(bool enabled = true);

    List& OnSelect(std::function<void(int)> fn);
    List& OnActivate(std::function<void(int)> fn);

protected:
    // 焦点 / 键盘 / UIA 在列表本身（视口大小）：若放在几千 DIP 高的内容上，焦点滚入视野会把外层页面滚走。
    bool Focusable() const noexcept override;
    bool OnKey(uint32_t vk) override;
    lg::AutomationControlType AutomationType() const noexcept override;
    std::wstring AutomationName() const override;
    int AutomationSelectedIndex() const noexcept override;
    int AutomationItemCount() const noexcept override;
    bool AutomationSelectIndex(int index) override;
    std::wstring AutomationItemName(int index) const override;

private:
    friend class detail::ListBody;
    detail::ListBody* body_ = nullptr;
};

}  // namespace lg
