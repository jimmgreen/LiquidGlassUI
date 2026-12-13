// lg/Select.h —— 玻璃选择框（网站 GlassSelect + GlassPopup 的 stretch 开法，见 Popup.h）：
//   列表和触发器是同一块液态玻璃：面板从整个按钮里鼓出来，中间连着一道颈（桥），颈变细、断开，
//   两半各自回弹；选项按顺序一个个到（间隔 0.06 s，各自 0.22 s 淡入并上移 6px）；
//   关上时把记录下来的开法倒着放（快 26/11 倍）。用键盘开关时没有动画，直接到位。
// 尺寸（glass-select.tsx）：标签 text-sm 500，间距 8；触发器 w-64 h-12 圆角，pl-5 pr-4，15px 500，
//   chevron 16 × 0.6 不透明；面板 sideOffset 12、宽同触发器、rounded-3xl p-1.5；选项 h-10 rounded-2xl
//   px-3.5，选中 600，高亮 black/8（暗 white/12），禁用 0.4。
// Events: OnValueChange
// Keys: Enter / Space / ↑ / ↓ 打开；打开后 ↑ ↓ Home End 移动高亮，Enter / Space 选中，Esc / Tab 关闭
#pragma once
#include "Popup.h"

namespace lg {

struct SelectOption {
    std::wstring value;
    std::wstring label;
    bool disabled = false;
};

class Select : public Popup {
public:
    Select();
    explicit Select(std::wstring_view label);

    Select& Label(std::wstring_view label);
    Select& SizeClass(GlassSize size);
    Select& Width(float width);
    Select& MaxVisibleRows(int rows);
    Select& Placeholder(std::wstring_view text);
    Select& Option(std::wstring_view value, std::wstring_view label, bool disabled = false);
    Select& Options(std::vector<SelectOption> options);
    // 选中值（空 = 未选，显示 placeholder）。不触发 OnValueChange。
    Select& Value(std::wstring_view value);
    const std::wstring& Value() const noexcept { return value_; }
    Select& OnValueChange(std::function<void(const std::wstring&)> handler) {
        changed_ = std::move(handler);
        return *this;
    }
    Select& Quick(bool quick) {
        Popup::Quick(quick);
        return *this;
    }
    Select& Under(UnderFn fn) {
        Popup::Under(std::move(fn));
        return *this;
    }

protected:
    void Picked(int index, bool by_key) override;
    bool MayHaveSelection() const override { return !value_.empty(); }
    bool Selected(int index) const override;
    std::wstring TriggerText() const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::ComboBox;
    }
    std::wstring AutomationName() const override { return label_text_; }
    std::wstring AutomationValue() const override { return TriggerText(); }

private:
    std::wstring placeholder_;
    int visible_rows_ = 7;
    mutable int value_index_ = -2;   // -2 待查找，-1 没有匹配值
    std::wstring value_;
    std::function<void(const std::wstring&)> changed_;
};

} // namespace lg
