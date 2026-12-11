// lg/Type.h —— 字号阶梯：全库控件与应用只用这几档（DIP），不再各写各的 12.5 / 13 / 15 / 17。
// 与 lg::Label 的文字角色一一对应（Label 的 SpecOf 也取自这里）：
//   kOverline 11  角标、上标签（Overline）
//   kCaption  12  次要信息：提示气泡、快捷键、说明、状态栏、文档标签、读数、芯片（Caption）
//   kBody     14  主体：按钮 / 输入 / 选择 / 菜单项 / 列表与树的行 / 正文 / 对话框说明（Body）
//   kSubtitle 16  分组与对话框标题、大号控件（Subtitle）
//   kTitle    20  页面级标题（Title）
//   kDisplay  32  展示数字 / 封面（Display）
// 字重同样只三档：kRegular 400（正文）、kMedium 500（控件）、kSemibold 600（标题、强调、按钮）。
// 层级靠“字号 + 字重 + 墨色透明度”三者组合，不靠多加字号。
#pragma once
#include <cstdint>

namespace lg::type {

inline constexpr float kOverline = 11.0f;
inline constexpr float kCaption = 12.0f;
inline constexpr float kBody = 14.0f;
inline constexpr float kSubtitle = 16.0f;
inline constexpr float kTitle = 20.0f;
inline constexpr float kDisplay = 32.0f;

inline constexpr uint16_t kRegular = 400;
inline constexpr uint16_t kMedium = 500;
inline constexpr uint16_t kSemibold = 600;

}  // namespace lg::type
