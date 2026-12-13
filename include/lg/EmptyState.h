// lg/EmptyState.h —— 玻璃徽记、标题、说明和可选操作。
#pragma once
#include "IconView.h"
#include "Button.h"

namespace lg {

class EmptyState : public Column {
public:
    EmptyState(lg::Icon icon = lg::Icon::None, std::wstring_view title = {}, std::wstring_view hint = {});
    EmptyState& Icon(lg::Icon icon);
    EmptyState& Title(std::wstring_view value);
    EmptyState& Hint(std::wstring_view value);
    EmptyState& Action(std::wstring_view text, std::function<void()> action = {});
private:
    using Column::Clear;
    using Column::Remove;
    IconView* icon_;
    Label *title_, *hint_;
    Button* action_;
    std::function<void()> click_;
};

} // namespace lg
