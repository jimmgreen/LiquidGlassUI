// lg/Segmented.h —— 玻璃分段选择器（网站没有；与 Tabs 的“平高亮 + 换选时透镜”不同，这里选中项本身就是一滴清透玻璃）：
//   浅色胶囊轨道（黑 5% / 白 8%，内边距 3），等宽分段，未选中字 neutral-500，选中字前景色 medium。
//   单选：选中项上是一滴玻璃。换选时它像水一样“流”过去 —— 前沿弹簧快、后沿弹簧慢，液滴先朝目标伸长、
//     再把尾巴收过去；经过的字被弯折放大。按住一项：液滴从按点亮起并鼓起。
//   多选（Multiple(true)）：每个选中项各是一滴玻璃，选中时从中心长出（先是水珠，再横向铺满），取消时缩回散掉；
//     相邻的选中项靠得足够近，两滴按 COHESION 融成一整块（smooth-min 颈部），像水珠彼此吸住。
//   每项可带图标（Item(text, icon)；IconItem(icon, name) 只有图标的方形分段）。
// Events: OnChange(int)（单选），OnToggle(int, bool)（多选）
// Keys: ← → 移动（单选立即选中；多选只移动焦点），Space / Enter 多选时切换，Home / End 第一项 / 最后一项
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace lg {

class Segmented : public GlassOf<Segmented> {
public:
    Segmented() = default;
    Segmented(std::initializer_list<std::wstring_view> items, int selected = 0);
    Segmented& Item(std::wstring_view text, lg::Icon icon = lg::Icon::None);
    Segmented& IconItem(lg::Icon icon, std::wstring_view name);
    Segmented& Multiple(bool multiple = true);
    Segmented& Select(int index);                  // 单选：选中；多选：只选中这一项
    Segmented& Toggle(int index, bool on);         // 多选
    int Selected() const noexcept { return selected_; }
    bool IsOn(int index) const noexcept;
    Segmented& SizeClass(GlassSize size);          // 分段高 Small 26 / Medium 30 / Large 38（轨道再加 6）
    Segmented& FillWidth(bool fill = true);        // 撑满父级宽度（分段平分）
    Segmented& Clear();                            // 去掉全部分段（宿主换一组标签时重用同一个控件）
    Segmented& LabelSize(float px);                // 标签字号（DIP）；0 = 按分段高取 Caption / Body
    Segmented& OnChange(std::function<void(int)> fn) {
        change_ = std::move(fn);
        return *this;
    }
    Segmented& OnToggle(std::function<void(int, bool)> fn) {
        toggle_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Tab;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternSelection; }
    int AutomationSelectedIndex() const noexcept override { return selected_; }
    int AutomationItemCount() const noexcept override { return static_cast<int>(items_.size()); }
    std::wstring AutomationItemName(int i) const override;
    bool AutomationSelectIndex(int i) override {
        if (!Enabled() || i < 0 || i >= static_cast<int>(items_.size())) return false;
        // 单选辅助操作与键盘、鼠标共用提交流程；Select 留给静默回填。
        focus_ = i;
        if (multiple_) Select(i);
        else Commit(i);
        return true;
    }

private:
    struct Entry {
        std::wstring text;
        lg::Icon icon = lg::Icon::None;
        bool icon_only = false;
        TextRun run;
        bool on = false;               // 多选
        kit::Spring grow{};            // 多选：0..1
        float x = 0.0f, w = 0.0f;      // 本地
    };
    float ItemH() const noexcept;
    float Pad() const noexcept { return 3.0f; }
    void Layout();
    int HitIndex(lg::Point local) const;
    void Commit(int index);            // 用户触发的单选
    void FlipItem(int index);          // 用户触发的多选切换
    lg::Color Ink(const lg::Theme& theme, float sel) const;
    void PaintLabels(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    float Coverage(size_t i) const;    // 0..1：这一项被玻璃盖住多少（字色）

    std::vector<Entry> items_;
    int selected_ = 0;
    bool multiple_ = false, fill_ = false;
    GlassSize size_ = GlassSize::Medium;
    float natural_w_ = 0.0f;
    float label_size_ = 0.0f;
    kit::Spring lo_{}, hi_{};          // 单选液滴左右边（本地 x）
    bool placed_ = false;
    int hot_ = -1, down_ = -1, focus_ = -1;
    std::function<void(int)> change_;
    std::function<void(int, bool)> toggle_;
};

}  // namespace lg
