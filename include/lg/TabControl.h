// lg/TabControl.h —— 透镜标签条与常驻页面，隐藏页面不参与布局。
#pragma once
#include "Tabs.h"

namespace lg {

class TabControl : public Column {
public:
    TabControl();
    Column& AddTab(std::wstring_view title, lg::Icon icon = lg::Icon::None);
    int Count() const noexcept { return int(ChildCount()) - 1; }
    Column& Page(int index) const;
    TabControl& Select(int index);
    int Selected() const noexcept { return current_; }
    TabControl& SizeClass(GlassSize size);
    TabControl& OnSelect(std::function<void(int)> fn) { select_ = std::move(fn); return *this; }
private:
    using Column::Add;
    using Column::Clear;
    using Column::Remove;
    Tabs* tabs_;
    int current_ = -1;
    std::function<void(int)> select_;
};

} // namespace lg
