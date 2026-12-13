#include "lg/TabControl.h"
#include <stdexcept>

namespace lg {

TabControl::TabControl() {
    Spacing(16);
    auto& head = Add<Row>();
    head.AlignMain(MainAlign::Center);
    tabs_ = &head.Add<Tabs>();
    head.Visible(false);
    tabs_->OnSelect([this](int next) {
        if (current_ == next || next < 0 || next >= Count()) return;
        // 代码切页时焦点可能还在输入框上，隐藏前先把键盘移到标签条。
        if (current_ >= 0) {
            WeakRef<TabControl> self(this);
            for (auto* node = HostOf() ? HostOf()->HostFocused() : nullptr; node; node = node->Parent()) {
                if (node != &Page(current_)) continue;
                tabs_->Focus();
                if (!self || tabs_->Selected() != next) return;
                break;
            }
            Page(current_).Visible(false);
        }
        current_ = next;
        Page(next).Visible(true);
        if (auto fire = select_) fire(next);
    });
}

Column& TabControl::AddTab(std::wstring_view title, lg::Icon icon) {
    tabs_->Item(title, icon);
    tabs_->Parent()->Visible(true);
    auto& page = Add<Column>();
    if (current_ < 0) current_ = 0;
    page.Visible(Count() - 1 == current_);
    return page;
}

Column& TabControl::Page(int index) const {
    if (index < 0 || index >= Count()) throw std::out_of_range("TabControl::Page");
    return static_cast<Column&>(Child(static_cast<size_t>(index) + 1));
}

TabControl& TabControl::Select(int index) {
    if (index >= 0 && index < Count() && index != current_) tabs_->Select(index);
    return *this;
}

TabControl& TabControl::SizeClass(GlassSize size) {
    tabs_->SizeClass(size);
    return *this;
}

} // namespace lg
