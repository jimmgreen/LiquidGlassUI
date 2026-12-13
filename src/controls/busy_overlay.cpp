// busy_overlay.cpp —— 未知进度复用玻璃水滴，已知进度只在数值变化时推进。
#include "lg/BusyOverlay.h"
#include "lg/Label.h"
#include "lg/Progress.h"
#include <algorithm>
#include <cmath>

namespace lg {

BusyOverlay::BusyOverlay()
    : ModalSurface(300.0f),
      spinner_(stack_.Add<Row>().Add<Spinner>(SpinnerSize::Large)),
      message_(stack_.Add<Label>()),
      progress_(stack_.Add<lg::Progress>()) {
    static_cast<Row*>(spinner_.Parent())->AlignMain(MainAlign::Center);
    message_.Role(TextRole::BodyStrong).Wrap(true).TextAlign(Align::Center).Visible(false);
    progress_.Visible(false);
    dim_ = 0.22f;
}

BusyOverlay& BusyOverlay::Message(std::wstring_view text) {
    message_.Text(text).Visible(!text.empty());
    AccessibleName(text);
    return *this;
}

BusyOverlay& BusyOverlay::Progress(float fraction) {
    const float value = !std::isfinite(fraction) || fraction < 0.0f ? -1.0f : std::min(fraction, 1.0f);
    if (value == fraction_) return *this;
    fraction_ = value;
    spinner_.Parent()->Visible(value < 0.0f);
    progress_.Visible(value >= 0.0f);
    if (value >= 0.0f) progress_.Value(value);
    return *this;
}

}  // namespace lg
