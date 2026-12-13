// lg/SettingsCard.h —— 左侧玻璃图标，中间自适应说明，右侧放开关或操作。
#pragma once
#include "Card.h"
#include "IconView.h"

namespace lg {

class SettingsCard : public Card {
public:
    explicit SettingsCard(std::wstring_view title = {}, lg::Icon icon = lg::Icon::None);
    SettingsCard& Title(std::wstring_view text);
    SettingsCard& Description(std::wstring_view text);
    SettingsCard& Icon(lg::Icon icon);
    Row& Actions() { return *actions_; }
private:
    using Card::Clear;
    using Card::Remove;
    IconView* icon_;
    Label *title_, *detail_;
    Row* actions_;
};

} // namespace lg
