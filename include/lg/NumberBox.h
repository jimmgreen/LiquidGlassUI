// lg/NumberBox.h —— 数值编辑框。Text() 为尚未提交的草稿，Value() 为最近一次已提交值。
#pragma once
#include "Input.h"

namespace lg {

class NumberBox : public Input {
public:
    explicit NumberBox(double min = 0.0, double max = 100.0, double step = 1.0, int decimals = 0);
};

}  // namespace lg
