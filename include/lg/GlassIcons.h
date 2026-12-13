// lg/GlassIcons.h —— 液态玻璃彩色图标：文件夹、位置、驱动器与常用命令的全彩图标（24×24 SVG）。
// 由 tools/genglassicons.py 生成，勿手改；源文件在 assets/glass-icons/*.svg，可直接用于设计稿或其他程序。
//   材质     饱和色本体 + 半透明玻璃片（边缘光、悬浮阴影、镜面高光），浅色与深色背景通用
//   绘制     Direct2D SVG（ID2D1DeviceContext5，Windows 10 1703+）；文档按设备与着色缓存，静止时零开销
//   着色     Folder 可传强调色整体换色（文件夹跟随强调色）；其它图标忽略 tint
//   字形映射 GlassIconForGlyph 把 Segoe Fluent 字形（如 Pulse 侧栏的 \xE8B7）换成对应的玻璃图标
#pragma once
#include "Core.h"
#include <cstdint>
#include <string_view>

namespace lg {

enum class GlassIcon : uint16_t {
    None,
    Folder,  // 文件夹（可按强调色着色）（folder.svg）
    Desktop,  // 桌面（desktop.svg）
    Pc,  // 此电脑（显示器 + 主机）（pc.svg）
    Drive,  // 磁盘驱动器（drive.svg）
    Downloads,  // 下载（arrow_square_down.svg）
    Documents,  // 文档（document_text.svg）
    Pictures,  // 图片（image.svg）
    Videos,  // 视频（video.svg）
    Music,  // 音乐（耳机）（headphones.svg）
    Star,  // 收藏（星标）（star.svg）
    History,  // 最近使用（历史）（history.svg）
    RecycleBin,  // 回收站（recycle.svg）
    Delete,  // 删除（delete.svg）
    Network,  // 网络（地球）（globe.svg）
    VisualSearch,  // 视觉搜索（取景框）（search_visual.svg）
    Search,  // 搜索（地址栏）（search.svg）
    Tag,  // 标签（tag.svg）
    Copy,  // 复制（copy.svg）
    Cut,  // 剪切（cut.svg）
    Paste,  // 粘贴（clipboard_paste.svg）
    Rename,  // 重命名（rename.svg）
    Apps,  // 应用（apps.svg）
    Workspace,  // 工作区（workspace.svg）
    PanelRight,  // 打开右侧面板（panel_right.svg）
    PanelRightClose,  // 收起右侧面板（panel_right_contract.svg）
    AddCircle,  // 新建（加号）（add_circle.svg）
    Count
};

// 画图标：rect 为当前变换下的 DIP，图标按短边缩放并居中。opacity 0..1。
// 返回是否画出（设备不支持 SVG、icon 无效、rect 为空时返回 false，宿主可回退到字形）。
bool DrawGlassIcon(lg::Painter& painter, GlassIcon icon, const lg::Rect& rect, float opacity = 1.0f);
// 带强调色：只对 Folder 生效（亮 / 中 / 深三档由 tint 推出），其它图标与上面相同。
bool DrawGlassIcon(lg::Painter& painter, GlassIcon icon, const lg::Rect& rect, lg::Color tint,
                   float opacity = 1.0f);

// 文件名（不含 .svg，如 "folder"）；None / 越界返回空。
std::string_view GlassIconName(GlassIcon icon) noexcept;
// 内嵌的 SVG 源（UTF-8，与 assets/glass-icons/<名>.svg 相同）。
std::string_view GlassIconSvg(GlassIcon icon) noexcept;
// 按文件名查找；找不到返回 None。
GlassIcon GlassIconFromName(std::string_view name) noexcept;
// Segoe Fluent Icons 字形 → 玻璃图标；没有对应时返回 None。
GlassIcon GlassIconForGlyph(wchar_t glyph) noexcept;

} // namespace lg
