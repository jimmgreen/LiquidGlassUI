// lg/TextBox.h —— 底层名字层：可编辑文字（光标、选区、撤销、输入法）。Input / Search / Textarea 从它派生。
// 指向 lg::rt::TextBox（DirectWrite 排版 + IMM32 输入法）。
#pragma once
#include "Control.h"
#include "runtime/TextBox.h"

namespace lg {
using TextBox = LG_BASE::TextBox;
}  // namespace lg
