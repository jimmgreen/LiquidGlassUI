// lg/RadioGroup.h —— 玻璃单选组（网站没有，按 Checkbox 的玻璃帽设计）：
//   每一项是一个凹陷的小圆（盒子 18/22/28，与 Checkbox 同尺寸），选中的那一个填上强调色、中间一颗白点；
//   整组只有一枚清透玻璃帽（盒子的 1.2 倍），选中换了它就从旧的一项滑到新的一项（弹簧 ω14 ζ0.72），
//   路上按速度沿滑动方向拉长、横向收窄（体积不变的液滴），落位时回弹成圆；按住某一项时帽膨胀 1.18 倍。
//   新一项的蓝色等帽到了一半才涌上来，旧的一项随帽离开褪掉（填充弹簧 ω18 ζ1）。
// 标签：Checkbox 同款 13px medium + 12px 描述（neutral-500），离盒子 12；行距 12（Horizontal：项距 20）。
// Events: OnChange(int)
// Keys: ↑← 上一项、↓→ 下一项（循环，选中随焦点走，同浏览器 radio）；Home / End
#pragma once
#include "Checkbox.h"
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class RadioGroup : public GlassOf<RadioGroup> {
public:
    RadioGroup() = default;
    RadioGroup(std::initializer_list<std::wstring_view> labels, int selected = 0);

    // 追加一项（label + 可选描述）。
    RadioGroup& Item(std::wstring_view label, std::wstring_view description = {});
    RadioGroup& Selected(int index);
    int Selected() const noexcept { return selected_; }
    RadioGroup& SizeClass(CheckboxSize size);
    RadioGroup& Horizontal(bool horizontal);
    RadioGroup& AccentColor(lg::Color color);
    RadioGroup& OnChange(std::function<void(int)> fn) {
        change_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return !items_.empty(); }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::List;
    }
    std::wstring AutomationName() const override;

    // 分散布置的单选按钮也沿用同一套玻璃帽、文字与按压反馈。
    void SingleChecked(bool on);
private:
    bool single_checked_ = true;
    struct Entry {
        std::wstring label, description;
        LabelBlock text;
        lg::Rect row{};   // 相对控件
        kit::Spring fill{};
    };
    float Box() const noexcept;
    lg::Point BoxCenter(int i) const;   // 绝对
    int RowAt(lg::Point local) const;
    void Pick(int i, bool notify);
    void PaintLabels(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Entry> items_;
    int selected_ = 0, down_ = -1;
    CheckboxSize size_ = CheckboxSize::Medium;
    bool horizontal_ = false;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    // 帽：沿排列方向的位置（相对控件，盒子中心）与速度
    kit::Spring cap_{};
    bool cap_placed_ = false;
    std::function<void(int)> change_;
};

}  // namespace lg
