// lg/Timeline.h —— 液态玻璃时间线（订单进度 / 活动记录）：左侧一道竖凹槽把各节点连起来，右侧是标题、时间、说明。
//   进度   凹槽里一股强调色液体从第一个节点流到当前节点：前头（ω19 ζ0.62）先到，主体（ω8.5 ζ0.92）后跟，
//          中间拉成一道随距离变细的细流；退回时沿原路收回
//   节点   走过的：一颗小的实色玻璃珠（可按条目指定颜色，如失败为红）；当前：大一号的强调色玻璃珠，
//          中间一个白色的芯，到达时外圈柔光一次（静止零开销）；未到：淡凹坑
//   文字   标题 14px（未到的淡一些），时间 12px 右对齐在同一行，说明 12.5px 在标题下；单行
//   选择   Selectable(true) 时：悬停的行浮起一层淡玻璃（行内节点鼓起），点击选中——选中的玻璃药丸
//          沿行流过去（走得快时沿方向拉长），带强调色微光；键盘 ↑ ↓ / Home / End 移动选中
// 尺寸：宽 = Width(...)，否则可用宽（Bounded），再否则 420；高 = 各行之和。
// Events: OnSelect(index)
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Timeline : public GlassOf<Timeline> {
public:
    Timeline() = default;
    // color：走过时这颗节点的颜色（a = 0 用强调色）。返回条目序号。
    int Add(std::wstring_view title, std::wstring_view time = {}, std::wstring_view description = {},
            lg::Color color = {0.0f, 0.0f, 0.0f, 0.0f});
    void Clear();
    Timeline& Current(int index);     // 0..Count()；Count() = 全部完成。带动画，不触发回调
    Timeline& Advance();              // Current + 1
    Timeline& Retreat();              // Current - 1
    Timeline& Selectable(bool selectable);
    Timeline& Select(int index);      // -1 = 不选；不触发回调
    Timeline& AccentColor(lg::Color color);
    Timeline& Width(float width);     // 0 = 可用宽（Bounded），否则 420
    Timeline& OnSelect(std::function<void(int)> fn) { select_ = std::move(fn); return *this; }
    int Current() const noexcept { return current_; }
    int Selected() const noexcept { return selected_; }
    int Count() const noexcept { return static_cast<int>(items_.size()); }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return selectable_ && Count() > 0; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::List; }
    std::wstring AutomationName() const override;
    int AutomationItemCount() const noexcept override { return Count(); }
    std::wstring AutomationItemName(int i) const override;
    int AutomationSelectedIndex() const noexcept override { return selected_; }
    bool AutomationSelectIndex(int i) override;

private:
    struct Item {
        std::wstring title, time, description;
        lg::Color color{0.0f, 0.0f, 0.0f, 0.0f};
        kit::Spring fill{};   // 0 = 凹坑，1 = 凝成实色珠
        kit::Spring big{};    // 1 = 当前节点（大一号、带白芯）
        TextRun title_run, time_run, desc_run;
    };
    float RowTop(int i) const noexcept;        // 相对控件
    float RowHeight(int i) const noexcept;
    float NodeY(float u) const noexcept;       // 相对控件；u 为条目序号（可带小数，按节点之间线性插值）
    lg::Rect RowRect(float u) const noexcept;  // 绝对坐标；u 可带小数（药丸在行间流动）
    int RowAt(lg::Point local) const noexcept;
    void Pick(int index, bool notify);
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Item> items_;
    int current_ = 0, selected_ = -1, hot_ = -1, down_ = -1;
    bool selectable_ = false, placed_ = false, by_key_ = false;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    float width_ = 0.0f;
    kit::Spring head_{}, body_{};    // 凹槽里液体的前头 / 主体（单位：条目）
    kit::Spring halo_{};             // 到达时的一圈柔光（1 → 0）
    kit::Spring sy_{}, sa_{};        // 选中药丸：位置（条目）/ 显隐
    kit::Spring hy_{}, ha_{};        // 悬停药丸：位置 / 显隐
    std::function<void(int)> select_;
};

}  // namespace lg
