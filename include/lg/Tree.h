// lg/Tree.h —— 玻璃树：文档大纲、书签、文件夹。选中与 List 同一套玻璃（磨砂胶囊 ↔ 行进透镜）。
//   展开     子行从父行底下流出来（欠阻尼弹簧，带一点回弹），淡入；收起时流回父行底下
//   导槽     展开的节点从箭头下方刻出一道细槽（Divider 的暗线 + 高光线），随子行一起往下“灌”到最后一个子行
//   箭头     线型 Chevron 随展开量转 90°（同一根弹簧）
//   选中     静止磨砂胶囊；换选中项时化成清透透镜滑过去，落位轻闪；展开 / 收起时胶囊跟着行走，不变透镜
// 虚拟化：收起的子树与视口外的子树整棵跳过；静止零开销。
// Events: OnSelect(id)、OnActivate(id)（双击 / Enter）、OnExpand(id, expanded)
// Keys: ↑ ↓ 换行；→ 展开 / 进入第一个子项；← 收起 / 回到父项；Home End Enter
#pragma once
#include "Scroll.h"
#include "Icons.h"
#include <functional>
#include <string>
#include <string_view>
#include <span>

namespace lg {

namespace detail {
class TreeBody;
}

struct TreeItem {
    int parent;
    std::wstring title;
    std::wstring trailing;
    lg::Icon icon = lg::Icon::None;
    bool expanded = false;
};

class Tree : public lg::Scroll {
public:
    static constexpr int kRoot = -1;

    Tree();
    ~Tree() override;

    // 在 parent（kRoot = 顶层）下追加一项，返回它的 id（从 0 递增）。
    int Add(int parent, std::wstring_view title, std::wstring_view trailing = {}, lg::Icon icon = lg::Icon::None);
    // 父项须先于其子项。输入非法时原树不变。
    bool SetItems(std::span<const TreeItem> items);
    bool UpdateItem(int id, std::wstring_view title, std::wstring_view trailing = {});
    Tree& Clear();
    int Count() const noexcept;
    int Parent(int id) const noexcept;
    const std::wstring& Title(int id) const;

    // 展开 / 收起（有窗口时子行流出 / 流回）。
    Tree& Expand(int id, bool expanded = true);
    bool Expanded(int id) const noexcept;
    Tree& ExpandAll(bool expanded = true);

    // 选中（-1 = 不选）；祖先自动展开，并滚进视野。
    Tree& Select(int id);
    int Selected() const noexcept;

    Tree& RowHeight(float height);   // 默认 34
    Tree& SelectionTint(lg::Color color);

    Tree& OnSelect(std::function<void(int)> fn);
    Tree& OnActivate(std::function<void(int)> fn);
    Tree& OnExpand(std::function<void(int, bool)> fn);

protected:
    bool Focusable() const noexcept override;
    bool OnKey(uint32_t vk) override;
    lg::AutomationControlType AutomationType() const noexcept override;
    std::wstring AutomationName() const override;
    int AutomationExpandState() const noexcept override;
    bool AutomationExpand() override;
    bool AutomationCollapse() override;

private:
    friend class detail::TreeBody;
    detail::TreeBody* body_ = nullptr;
};

}  // namespace lg
