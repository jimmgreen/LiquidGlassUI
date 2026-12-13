// drawer.cpp —— 固定标题和操作行，表单滚动时仍能随时退出或确认。
#include "lg/Drawer.h"
#include "lg/Button.h"
#include "lg/Label.h"
#include "lg/Scroll.h"

namespace lg {

Drawer::Drawer()
    : ModalSurface(380.0f, Place::Right), title_(stack_.Add<Row>().Add<Label>()),
      scroll_(stack_.Add<Scroll>()), content_(scroll_.Add<Column>()) {
    stack_.Padding(0.0f, 12.0f);
    scroll_.Grow();
    dismiss_outside_ = true;
    auto& header = static_cast<Row&>(*title_.Parent());
    header.Padding(22.0f, 0.0f).Spacing(12.0f).AlignCross(CrossAlign::Center);
    title_.Role(TextRole::Title).Grow();
    header.Add<Button>().Icon(Icon::Cancel01).Quiet().AccessibleName(L"Close").OnClick([this] { Close(); });
    content_.Padding(22.0f, 4.0f).Spacing(14.0f);
}

Row& Drawer::Actions() {
    if (!actions_) {
        actions_ = &stack_.Add<Row>();
        actions_->Padding(22.0f, 0.0f).Spacing(10.0f).AlignCross(CrossAlign::Center);
    }
    return *actions_;
}

void Drawer::Open() {
    if (!IsOpen()) scroll_.ScrollToY(0.0f, false);
    Present();
}

Drawer& Drawer::Title(std::wstring_view text) {
    title_.Text(text);
    AccessibleName(text);
    return *this;
}

Drawer& Drawer::Side(DrawerSide side) {
    place_ = side == DrawerSide::Left ? Place::Left : Place::Right;
    Relayout();
    return *this;
}

void Drawer::Close() {
    const auto done = closed_;
    if (Dismiss() && done) done();
}

}  // namespace lg
