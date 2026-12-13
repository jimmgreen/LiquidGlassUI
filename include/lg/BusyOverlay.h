// lg/BusyOverlay.h —— 任务期间隔离指针与键盘，只有调用 Hide() 才离开。
#pragma once
#include "ContentDialog.h"

namespace lg {

class Spinner;
class Progress;

class BusyOverlay final : public detail::ModalSurface {
public:
    BusyOverlay();
    BusyOverlay& Message(std::wstring_view text);
    // 负值表示等待，0..1 表示已知进度。到 100% 后由调用方决定何时 Hide。
    BusyOverlay& Progress(float fraction);
    float Progress() const noexcept { return fraction_; }
    void Show() { Present(); }
    void Hide() { Dismiss(); }

private:
    lg::Spinner& spinner_;
    lg::Label& message_;
    lg::Progress& progress_;
    float fraction_ = -1.0f;
};

}  // namespace lg
