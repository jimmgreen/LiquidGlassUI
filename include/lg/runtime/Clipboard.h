// lg/runtime/Clipboard.h —— 独立底层：剪贴板（Unicode 文本 / 文件列表 / BGRA 位图）。
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lg::rt::clipboard {

bool Text(std::wstring_view text);
std::wstring Text();
bool HasText();

bool Files(std::span<const std::wstring> paths);
std::vector<std::wstring> Files();

// bgra 为 top-down 32bpp（直通 alpha），长度至少 w*h*4。写 CF_DIBV5（带 alpha）+ 系统合成的 CF_DIB。
bool Image(std::span<const std::byte> bgra, int width, int height);
bool HasImage();

}  // namespace lg::rt::clipboard
