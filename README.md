<p align="center"><img src="docs/logo.svg" width="128" height="128" alt="LiquidGlassUI"></p>

# LiquidGlassUI

自带底层的液态玻璃组件库：C++20 · Win32 / DirectComposition / D2D 自定义效果 · 真折射（不是“模糊加描边”）。

- **光学**：移植自 `D:\pulse` 桌面整理插件的液态玻璃着色器（超椭圆 SDF、Snell 折射剖面、三色散、菲涅耳边缘、双瓣高光、smooth-min 融合），HLSL 与 C++ 单测共用同一份 `lg_optics.hlsli`。
- **邻色映边**：实色（Tinted）玻璃会把自己的颜色映到并排的相邻玻璃朝向它的那段圆角边缘上——外沿一道清楚的色边、往里几层渐淡，离得越远越弱（间距 ≤ 9 DIP 全强，约 20 DIP 消失；上下两排基本不映），相交 / 融合的玻璃不映，实色玻璃只受三成，灰白黑不发色。所有控件自动获得，零配置；静止零开销（宿主跨帧登记，局部重绘只补画受影响的一圈）。
- **组件形态**：参考 [liquidglass.onemorethink.dev](https://liquidglass.onemorethink.dev/docs)（React + WebGL2），按原生控件模型（`ControlOf` 链式 setter、Measure/Draw、UIA）重写。
- **静止零开销**：只有弹簧在动时才请求动画时钟；背景源的效果图由 D2D 按玻璃实际请求的区域计算。

## 构建

```bat
build.bat
build\lg_optics_test.exe   rem 光学核心断言，ALL PASS
build\lg_property_test.exe rem 性质测试：修过的 bug 与隐含不变式（随机输入），PROPERTY ALL PASS；证明 / 反例见 docs/invariants.md
build\lg_runtime_test.exe  rem 底层断言（WARP 离屏：控件树、文字、文本框、UIA、应用壳），RUNTIME ALL PASS
build\lg_hosted_test.exe   rem 外部消息循环、子窗、投递、停钟、UIA 引用、DLL 加载与卸载三轮
build\lg_controls_test.exe rem 控件交互、焦点、键盘、布局与内存资源
build\lg_gallery.exe       rem 示例（可加 --image 背景.jpg / --motion）
```

依赖：MSVC 2022+、CMake 3.25+、Ninja、Windows SDK（fxc）。不需要其他界面库。

在应用工程里：

```cmake
add_subdirectory(../LiquidGlassUI ${CMAKE_CURRENT_BINARY_DIR}/LiquidGlassUI)
target_link_libraries(MyApp PRIVATE liquidglass::liquidglass liquidglass::main)  # main：wWinMain → lg_main(args)
```

### 嵌入已有 Win32 宿主

插件只链接 `liquidglass::liquidglass`。宿主完成 DPI 与 OLE 初始化后，在宿主 UI 线程调用 `lg::App::InitHosted()`。同线程重复调用可用。库通过消息窗口接收投递，通过窗口消息和按需定时器呈现，不启动自己的消息循环。宿主模式下 `App::Run`、`App::PumpOnce`、`App::Quit`、同步 `ShowPopup` 和 `HostPopupMenu` 均不接管消息，菜单与对话框使用控件树内的弹层。

`WindowSpec::parent` 指定子窗的父 HWND，`frameTarget` 指定处理标题栏拖动、最小化、最大化和关闭的外壳 HWND。两者须与窗口同线程。外壳在尺寸变化时调整子窗，可将 `WM_NCHITTEST`、`WM_GETMINMAXINFO` 和 `WM_DPICHANGED` 转交子窗。子窗不会把顶层建议矩形套在自身。

卸载前先停止调用方的后台投递，在 `App::HasActiveCallbacks()` 为假时释放窗口对象。等待 `App::CanShutdownHosted()` 确认窗口、UIA 和 OLE 引用均已释放，再由原线程调用 `App::ShutdownHosted()`。未执行的投递与延时回调会取消。返回 false 时保持模块驻留，待回调返回或引用释放后重试。

## 独立化（已完成，2026-12）

LiquidGlassUI 自己负责窗口、渲染、文字、输入与无障碍，不再依赖 LUMEN。

| 阶段 | 内容 | 状态 |
|---|---|---|
| 1 名字层 | `lg/Core.h`（几何、颜色、对齐、文字角色、Theme、Painter、TextLayout）、`lg/Control.h`（控件树、面板、光标、UIA）、`lg/TextBox.h`、`lg/Window.h`（窗口、App、剪贴板）、`lg/Shader.h`、`lg/Main.h`；库内全部改写为 `lg::X` | ✅ |
| 2 补齐玻璃控件 | Text、Stack/Overlay、Scroll、List、Tree、Splitter、Divider、StatusBar、WindowFrame 等 | ✅ |
| 3 换底层 | 名字层全部指向 `lg::rt`：Painter（D2D 设备上下文）、DirectWrite 文字、控件树、窗口（DirectComposition + flip 交换链、Per-Monitor v2 DPI、设备丢失）、应用壳 `AppWindow`（快捷键、定时器、投递、模态弹出窗口）、文本编辑 / IMM32、UIA、着色器背景；`LG_STANDALONE` 开关与 LUMEN 分支已删除 | ✅ |

规则：库代码与应用代码只写 `lg::X`；CMake 守卫拒绝任何 `lumen::` / `<lumen/`。

## 用法

玻璃控件从最近的祖先 `lg::GlassHost` 采样“背后的画面”。没有宿主时退化为半透明描边外观（不会是空白）。

```cpp
#include <lg/lg.h>

auto& host = window.Root().Add<lg::GlassHost>();   // 默认 MeshGradient 极光背景
// 背景着色器另有 lg::kShaderSaplings（lg::SaplingsBackdrop(dark) 给出现成参数）：失焦的风中小树苗，配 GlassHost::BackdropPointer(true)——指针移动才起风、光跟着指针
host.Grow(1).Padding(24.0f);
host.Material(lg::MaterialKind::Regular);           // 子树默认材质：Clear / Regular / Frosted

host.Add<lg::Button>(L"Deploy to production", lg::GlassSize::XLarge).OnClick([] { /*...*/ });
host.Add<lg::Switch>(true, L"Notifications").OnToggle([](bool on) { /*...*/ });
host.Add<lg::Slider>(0.0f, 100.0f, 40.0f).OnChange([](float v) { /*...*/ });
host.Add<lg::Tabs>().Items({L"Day", L"Week", L"Month"}).OnSelect([](int i) { /*...*/ });
```

背景源：`BackdropShader(lg::ShaderParams)` / `BackdropImage(L"path.jpg")` / `BackdropImageData(bytes)`（内存里的 JPG/PNG；长边自动缩到 4096 以内，`BackdropImageFailed()` 查询解码失败；`BackdropVeil(color)` 给图片叠明暗面纱）；`lg::PaintShader(painter, rect, params)` 把同一着色器画进任意矩形（背景选择器缩略图） / `BackdropColor(color)`；`BackdropMotion(true)` 让程序化背景流动。

页面明暗：`host.Scheme(lg::Scheme::Light / Dark)` 套用文档站配色（`lg::kLightPage` / `kDarkPage`，styles.css），子树玻璃的文字色与页面色随之切换；默认跟随窗口主题。

图标与字体（`lg/Draw.h`）：

```cpp
lg::AddFont(L"fonts/Geist-SemiBold.ttf");           // 同时注册给底层文字与透镜下的覆盖层文字
host.Add<lg::Button>(L"Back").Icon(lg::Icon::ArrowLeft02, /*at_end=*/false);
lg::DrawIcon(painter, lg::Icon::Moon, rect, color);   // 自绘：Hugeicons（描边 1.5）/ Kit*（描边 2）
lg::TextRun label; label.Set(L"Week", lg::type::kCaption, lg::type::kMedium);   // 字号取自阶梯（默认 Geist）
```

图标表 `lg::Icon` 与 `src/engine/icons_data.inc` 由 `tools/genicons.js` 从 `@hugeicons/core-free-icons`（MIT）与站点 `Icon.tsx` 生成（含 LumenPDF 用的阅读 / 批注 / 页面 / 合并图标：`Highlighter`、`Underline`、`Strikethrough`、`Square`、`Circle`、`ArrowUpRight01`、`Line`、`StickyNote02`、`Stamp01`、`Signature`、`HandGrip`、`ZoomInArea`、`RotateClockwise`、`FileAdd`、`FileExport`、`Combine`…；以及文件管理器（Pulse）侧栏 / 工具栏 / 右键菜单用的 `Computer`（桌面）、`Laptop`（此电脑）、`HardDrive`、`SquareArrowDown02`（下载）、`File02`（文档）、`Video01`、`Star`、`History`、`RestoreBin`（回收站）、`Globe02`（网络）、`CenterFocus`、`CursorText`（重命名）、`DashboardSquareAdd`（应用）、`Layout01`（工作区）、`SidebarRight` / `SidebarRight01`、`AddCircle`，与已有的 Folder01、Image01、Headphones、Tag01、Copy、Scissor01、ClipboardPaste、Delete02、Search01 合起来覆盖 Pulse 原来的 26 个彩色图标。共 181 个，均为单色线条，颜色随 Scheme / LabelTone，玻璃形态由 IconView（Glyph / Bead / Tile）与按钮透镜给出，宿主应用不必再自绘图标）；示例字体 Geist / Geist Mono / Cal Sans（OFL）在 `examples/gallery/fonts/`。

自绘控件可直接调用立即模式接口 `lg::PaintGlass(painter, *this, lg::GlassPaint{...})`（形状、材质、融合邻居、透镜下的局部色块）。

## 字号阶梯（lg/Type.h）

全库控件与应用只用六档字号、三档字重（`lg::type::k*`），层级靠“字号 + 字重 + 墨色透明度”组合：

| 档 | 字号 | 用在哪 |
|---|---|---|
| Overline | 11 | 角标、上标签 |
| Caption | 12 | 提示气泡、快捷键、说明、状态栏、文档标签、读数、芯片、小号标签页 |
| Body | 14 | 按钮 / 输入 / 选择 / 菜单项 / 列表与树的行 / 正文 / 对话框说明 |
| Subtitle | 16 | 对话框与分组标题、大号控件、搜索框 |
| Title | 20 | 页面级标题 |
| Display | 32 | 展示数字 |

字重：400 正文、500 控件、600 标题 / 强调 / 按钮。`lg::Label` 的文字角色与这张表一一对应；新控件不要再写 12.5 / 13 / 15 / 17 这类字号。

## 组件进度

Gallery 默认打开「设计工作台」，使用随明暗主题切换的 Mesh 背景。可用 `build\lg_gallery.exe --page data-grid --scheme dark` 直接试用。其他示例页键为 `workspace`、`editors`、`collections` 和 `surfaces`。加 `--backdrop 0` 可切回纯色。示例数据只在内存中使用，出图和导出均为模拟操作。

| 组件 | 状态 | 说明 |
| --- | --- | --- |
| Form / FormField | ✅ 新增 | `form.Field(L"图名").Required().Help(...)` 可放输入框或其他子控件。Required 标出必填项，业务校验由 Validator 提供。ValidateAll 遍历可见且启用的字段，错误提示优先于帮助文字 |
| SettingsCard / RadioButton | ✅ 新增 | 设置卡包含玻璃图标、标题、说明和右侧 Actions 操作区。同一 RadioSelection 可跨行互斥，单选项中间可插入编辑器 |
| TabControl / EmptyState | ✅ 新增 | AddTab 返回内容列，隐藏页保留草稿。切页转移焦点。空状态支持图标、说明和操作按钮 |
| ImageView | ✅ 新增 | WIC 从内存解码，支持等比适配、铺满裁切、拉伸和圆角。图片保留原色。图标沿用 IconImage。内存字体可用 `lg::AddFont(std::span<const std::byte>)` 注册 |
| ComboBox / Select | ✅ 新增及扩展 | 可编辑组合框支持历史项、过滤、自定义值与取消。Value 用于静默回填，Text 读取输入草稿。Select 与 ComboBox 均可切换尺寸、限制可见行数、用滚轮及键盘定位 |
| NumberBox | ✅ 新增 | 沿用 Input 的数字模式。TryValue 严格读取草稿，Commit 返回提交结果。AutoCorrect、CommitOnBlur 和 ShowStepper 分别配置越界修正、失焦提交和步进按钮 |
| TokenBox | ✅ 新增 | 输入标签自动换行。支持分隔符、回车、退格、点击删除和数量上限。Tokens 回填不发事件。输入法组字期间保留编辑状态 |
| DataGrid | ✅ 新增 | 固定表头、双向滚动、可见行排版、列宽拖动、显隐和排序。支持文本、可空数字、选项、勾选、按钮、进度和自绘列。用 DataIndex / ViewIndex 转换行号，编辑事件使用原始行号，表头批量勾选只通知一次，行号为 -1 |
| List / Tree | ✅ 扩展 | List.Groups 支持分组折叠和单击激活，事件传视图行号，组头的 DataIndex 为 -1。Tree.SetItems 按父节点在前的顺序批量装入，UpdateItem 局部更新标题和尾注 |
| Drawer / ContentDialog / BusyOverlay | ✅ 新增 | 左右侧抽屉与对话框均可嵌入控件。支持初始焦点、Tab 导航、Esc 关闭、焦点恢复和确认前校验。忙碌遮罩阻断底层输入，Progress 取负数表示等待，取 0 到 1 表示进度，调用 Hide 结束 |
| Button | ✅ 1:1 | 尺寸 32/40/48/64、Geist semibold 13/14/15/18、图标前/后、文字随玻璃明暗；指针下膨胀，按住跟手拉伸；Quiet（静止无玻璃、悬停凝出一滴）+ Selected(色)（常驻实色玻璃，换选时旧滴缩回新滴凝出）用于工具条 |
| Button Group | ✅ 1:1 | 尺寸 28/32/40；文字/图标+文字/方形图标/Reveal（悬停或键盘焦点展开词，320ms）/文本项/分隔线；嵌套组各自着色或清透（BodyTint/BodyClear，≤5 段融合）；竖排圆角 16/20/24 |
| Split Button | ✅ 新增 | `lg::SplitButton`：主钮胶囊 + 下拉圆珠，中间 3 DIP 缝按 smooth-min 融成一滴被捏住的水；悬停只鼓指针下那一半（另一半被颈部牵动），按下下沉并进光；下拉走库的玻璃弹出菜单（HostPopupMenu），打开期间箭头翻转、圆珠亮起；Remember 让选过的项成为主动作；Accent 实色 / 默认清透；高 36（Large 44）；Enter/Space 主动作，↓/F4 开菜单 |
| Tabs | ✅ 1:1 | Geist semibold 12/13/14；图标 + 文字（Item(text, icon)）；竖排（Vertical，圆角 18/20/24，透镜上下拖动）；选中透镜滑动、放大下方文字与图标、随速度拉伸 |
| Badge | ✅ 1:1 | 64×22（Width 可改）；Geist 12/600 文字与方点在玻璃下流动、被边缘弯折；Coverage 0.82；Over(目标) 悬停目标时加速 ×3.5，并把目标色块透进玻璃（贴在瓦片角上） |
| Kbd | ✅ 新增 | `lg::Kbd`：快捷键画成一排立起来的小玻璃键（键高 24，`Small` 20），键面下露出一弯月牙“裙边”（暗色是玻璃厚度上的微光、浅色是淡影）；`"Ctrl+Shift+K"` 用 + 分键，空格分步（中间写 then），`Ctrl++` 的末尾 + 是键本身，Up / Down / Left / Right 画成箭头。`Tap()` 各键按先后依次沉下去（错开 70 ms，裙边被盖住、强调色微光、字变强调色）再一起回弹；`Bind(window, fn)` 用同一字符串绑定窗口快捷键，按下时先 Tap 再跑 fn；`AccentColor`，静止零开销，无障碍为 Text |
| Card | ✅ 1:1 | 纵向容器，玻璃底；圆角 28、两层 CSS 投影（实心 box-shadow）；暗色 #282828 0.62 + 内侧白线 0.45 + 外缘黑描边 0.17；按住时按点处白光（亮页 0.3 / 暗页 0.16，0.24 s 升、0.42 s 淡出，不跟手）；Under(fn) 让卡片每帧弯折它下面移动的内容（网站 live） |
| Carousel | ✅ 新增 | `lg::Carousel`：圆角画框里的图片轮播（UniformToFill + 0.3 倍视差、底部渐暗衬标题 / 说明）；页码是浮在图片上的清透玻璃胶囊，当前页一颗白色液珠前头先走、尾巴后到；左右清透玻璃箭头珠在指针进入时浮现；拖动跟手、两端橡皮筋、按速度落页（略过冲）；←→ Home End |
| Select | ✅ 1:1 | 触发器 256×48（Label 14/500、文字 15/500、chevron）；收着时是按钮（悬停 1.04、按住 1.08 + 拖拽，松开才开）；面板从整个按钮里鼓出，液颈拉长、断开、两半回弹（GOOEY 弹簧），选项间隔 0.06 s 依次淡入上移 6px；关上倒放开法（26/11 倍速）；键盘 ↑↓ Home End Enter Esc，键盘开关无动画；面板画在 GlassHost 顶层（TopLayer），下方放不下时翻到上方；Quick()、Under(fn) |
| Slider | ✅ 1:1 | 标题行 13px（数值 neutral-500）；两端图标 Icons(start, end)；拖动时滑钮展开为宽透镜，弯折轨道 |
| Range Slider | ✅ 新增 | `lg::RangeSlider`：两颗 Slider 白色磨砂药丸拇指（同一组 PressedLens 光学），按住的那颗膨胀成清透透镜，弯折轨道与两拇指之间的强调色填充；两颗是同一种液体——靠近时 smooth-min 融合（半径 = 药丸高 × 0.62），值相等时合成一颗，从合成的那颗拖出时按第一下的方向拉出一滴；不能互相穿过（MinGap）；标题行“低 – 高”+ Unit 后缀；四种尺寸；← → / PageUp PageDown / Home End 作用于当前拇指，↑ ↓ 换拇指 |
| Rating | ✅ 新增 | `lg::Rating`：一排珠位——空位是淡凹坑 + 细线星，评上的格子凝成琥珀色（#F5A524）实色玻璃珠 + 白色实心星；一根水位弹簧（ω13 ζ0.66）沿珠位走，经过一格时那颗珠从 0.35 倍凝出、到满回弹（每颗 ω16 ζ0.5）；相邻满珠 smooth-min 融出细颈（半径 = 间距 × 1.3），读起来像一串连着的水珠；小数值只读展示时最后一颗只凝到对应大小；悬停预览、再点当前值清零（AllowClear）、AllowHalf、ReadOnly、Count 1–12、三种尺寸；← → Home End；满分波：亲手评到满分时一道四色波（pale 领头、light、琥珀、deep 拖尾）流过珠串、每颗被经过时再鼓一下（CompleteWave(false) 关） |
| Gauge | ✅ 新增 | `lg::Gauge`：270° 环形凹槽（内沿暗、外沿亮），强调色液体从起点流到当前值——前头（ω19 ζ0.62，带回弹）领先、主体（ω8.5 ζ0.92）跟着，中间一道随距离变细的细流，前头一颗实色玻璃珠（按住 / 跑得快时鼓起）；读数跟着主体滚动，带单位与标签，两端标最小 / 最大值。`Zones` 按值分段着色，越过分界时整段液体在 1.5% 内渐变。`Interactive(true)`：沿环拖动设值（穿过底部缺口不跳端），← → ↑ ↓ / PageUp / PageDown / Home / End、聚焦时滚轮；`Range` / `Step` / `Decimals` / `Unit` / `Label` / `Diameter` / `Thickness` / `AccentColor` / `OnChange`，无障碍为 Slider / ProgressBar 的 Range 模式；可交互时控件四周多留 14 的抓取边（点在环外沿、珠子边上也能抓到） |
| Timeline | ✅ 新增 | `lg::Timeline`：左侧竖凹槽连起各节点，强调色液体从首节点流到当前节点——前头（ω19 ζ0.62）先到、主体（ω8.5 ζ0.92）后跟，中间一道变细的细流，退回时沿原路收回；走过的节点凝成小实色玻璃珠（可按条目指定颜色，如失败为红），当前节点大一号带白芯、到达时柔光一次，未到为淡凹坑。标题 / 右对齐时间 / 说明。`Selectable(true)`：悬停的行浮起淡玻璃、节点鼓起，选中的强调色玻璃药丸沿行流动（快时拉长），↑ ↓ / Home / End；`Current` / `Advance` / `Retreat` / `Select` / `AccentColor` / `Width` / `OnSelect`，无障碍为 List |
| Chart | ✅ 新增 | `lg::Chart`：`ChartKind::Area` 平滑曲线（单调三次插值，不冲出数据范围）+ 从液面往下渐隐的强调色液体、线下一层柔光；`ChartKind::Bars` 每列一根淡玻璃管，液柱从底升起（顶部浅、内沿一圈光）。换数据时液体从左到右一波一波流过去（每点错开 35 ms，ω12 ζ0.70），坐标轴上限一起流动；第一次显示从底涨上来。悬停 / 选中：Area 一颗实色玻璃珠沿曲线滑 + 淡竖线，Bars 该列亮起、其它列退淡；玻璃读数气泡跟着滑（标签 + 值 + 单位，千分位），放不下时翻到点下方。点击 / ← → / Home / End 选中；自动坐标轴按 1 / 2 / 2.5 / 5 取整，≥ 10k 用 k；`Values` / `Labels` / `Range` / `Unit` / `Decimals` / `AccentColor` / `Width` / `Height` / `OnSelect`，无障碍为 List |
| Switch | ✅ | 滑钮穿越时变清透透镜，落位变白 |
| Checkbox | ✅ | 勾在清透玻璃帽下描画，按下帽膨胀 |
| Action Button | ✅ | 液滴箭头（隔 0.25h）按下融回按钮 → 转圈 → 勾自己画出、玻璃鼓一下（pulse），文字逐字换；失败液滴分开、显示 ErrorLabel；ResetAfter / Reset()；尺寸 S/M/L；Sweep(from, colors, change) 成功时整页换页 |
| Slide to Confirm | ✅ | `lg::SlideToConfirm`：滑钮是 80 单位设计的透镜（光学量 ×0.9），静止磨砂白、拖动清透（膨胀 12%，随速度宽 +20% / 高 −12%）；填充以越拉越细的颈跟随（tail ω17 ζ.8，颈 0.2 × 距离、最多 0.74r），轨道像膜鼓起（4.3% 高、1.35r 宽，ω24 ζ.32）；尽头即确认，Threshold 0.9 / 甩动（≥0.6 px/ms 且过半）；等待时轨道收拢成环（ω13.4 ζ1）、箭头换成转圈，成功时玻璃染成填充色、箭头三点弯成勾并鼓起（hoverX/Y 两根弹簧）；ResetAfter：轨道先张开，滑钮飞回（ω22 ζ.75），撞墙压扁（≤20%）；标签 Shimmer 光带 2 s 一遍；键盘 ←→ / PageUp/Down / Home / End / 按住 Space·Enter 0.9 s；Hint 每 4.2 s 轻推；Fill(false) 光秃轨道、Mark 自定义图标（与勾原地交换）；成功那一刻一圈四色涟漪（pale 在最外）从滑钮荡开淡出（约 0.9 s，`CompleteWave(false)` 关） |
| Dropdown Menu | ✅ | 与 Select 共用 `lg::Popup`：默认液颈鼓出（stretch）；Over(Center/Edge) 按钮自己展开成菜单（morph）、文字逐字回来；Item(文字, 图标, 回调, destructive)、Separator；min-w 176、项 h40 r16、高亮 current/10、红色 destructive |
| Popover | ✅ | morph 开法：按下甩开 80px（0.1 s 后）→ 从按钮里长成 288 宽 r26 面板（open ω30 / cross ω16 ζ.58 / calm ω12，落下 60px），内容随玻璃放大并裁成玻璃形状、从 5.5px 模糊里聚焦（随 calm，真高斯）；关上 ω14 无回弹、内容 0.12 s 先走、文字 0.4 s 逐字回来；From 上/下、Over 围着/边；Title / Description / Close(quiet/solid) |
| Flyout | ✅ 新增 | `lg::Flyout`：触发按钮 + 从按钮里流出来的磨砂玻璃面板，`Content()` 里放任意控件（输入框、单选、滑块、按钮…），可选标题，默认宽 320、过高时面板内滚动。远边领先（ω19 ζ0.82）、近边从按钮下唇跟着，内容后半程淡入并裁在玻璃里；下方放不下翻到上方。打开期间按钮凝成一滴淡强调色玻璃；Esc / 点外面 / 再点按钮关，沿原路流回、焦点回到按钮。`ShowAt(任意控件)`、`InitialFocus`、`Width`、`OnOpened` / `OnClosed`；Enter / Space / ↓ 打开，无障碍为 Button + ExpandCollapse |
| Menu | ✅ | Popup 的 grow 开法（MENU 0.94/0.18 开、0.56/0.1 关，一根弹簧可半路掉头）：按钮的玻璃朝菜单一侧先流过去（1−(1−p)^1.6 / p^1.4），圆角不小于短边 0.34 倍，文字 0.02–0.3 淡出并变软 3px、内容 0.4–0.9 显出并从 6px 模糊里清晰（真高斯）、玻璃 0–0.3 变成卡片；Item(图标, 快捷键, destructive)、CheckItem、RadioItem、Label、Separator；Side（bottom/top/left/right，放不下翻面）+ Align（start/center/end）；子菜单 Sub…EndSub：子卡从那一行的胶囊流出（远边领先），刚离开时与菜单卡液态融合、颈部拉细后断开，→/Enter 打开、←/Esc 收起；Disabled（键盘跳过）、KeepOpen（closeOnSelect=false）、typeahead |
| NavigationView | ✅ | 导航窗格：一整块磨砂面玻璃；汉堡钮在展开 248 / 收起 56 之间切换（宽度弹簧 ω14 ζ0.86，父级跟着重排，文字随宽度淡出）；选中行下一块清透凸起玻璃欠阻尼滑过去（ω17 ζ0.62），左缘一滴强调色液珠前头先走、尾巴后到、中间拉成液柱；悬停一层淡霜跟随；Item / Section（收起变刻痕）/ FooterItem（钉底）/ SetBadge（展开是胶囊、收起是小点）；↑ ↓ Home End 选择，← → 收展 |
| Input | ✅ | `lg::Input`（`lg::TextBox` 的编辑 / IME / 撤销，外面换成 Search 的输入框玻璃）：有字时清除钮从末端掐出成一颗液滴（SPRINGS.dropletOut / In，间隔 0.25h，融合桥），文字区 0.3 s 让出 1.25h − pad/2，叉等 0.15 s 从 6px 模糊里出来；按住亮一束白光；Small / Medium / Large、Start / End（图标或文字）、Label、Validator + Check()：整个字段抖一下（x 0,−2,2,−2,2,0，0.2 s）并升起错误胶囊（弹簧 bounce 0.2 / 0.2 s 从下方 20px 升起，2 s 后向上散开 0.3 s） |
| Search | ✅ | `lg::Search`（Input 的输入框玻璃，h48 r24）：在几个层里找并排序（标签开头 5 / 词开头 4 / 包含 3 / 关键词 2，不分大小写和重音），带 search 的层异步回答；空框在焦点或指针下等 2 s，最多 4 层按 BUD 从末端芽出成液滴（budBody ω9 ζ.6 / budOut ω10.8 ζ.75 / budIn ω31.46 ζ1，0.117 s 后第一颗、再 0.05 + 0.02 s 一串），图标在 70%→99% 时从 7px 模糊、0.4 倍里清晰；打字时液滴融回、等 91 ms 后框向下长成结果（mass 7 / k 586 / c 132 打开，4 / 307 / 132 关上，关上时结果被边缘切掉），最佳结果补全文字（Tab / →），回答了的层排成小胶囊；按液滴或胶囊只在那一层找（按在结果面板上焦点留在框里）；↑↓ / Enter / Esc / 空框退格；放不下的占位符 44 px/s 流过 |
| AutoSuggestBox | ✅ 新增 | `lg::AutoSuggestBox`（派生自 Input，玻璃、清除液滴、输入法都照旧）：打字时按“开头 > 词开头 > 包含”（不分大小写）筛出候选，磨砂面板从输入框下唇涌出——远边领先带回弹、近边跟着，高度随候选个数弹（ω16 ζ0.8）；每行匹配段加粗、其余淡色，可带图标与右侧说明；高亮是一块柔和的玻璃药丸，↑↓ / 指针移动时沿行流过去（ω20 ζ0.74），走得快时沿运动方向拉长。Enter 选中补进框里（可撤销、照常触发 OnTextChanged）后流回；没高亮时 Enter = `OnQuery`；Esc 收起；失焦收起，面板里按下焦点留在框里。`Items` / `Suggestions` / `Source`（每次输入回调，异步后 `Refresh`）/ `MaxResults` / `MinChars`（0 = 获得焦点即显示）/ `EmptyText` / `OnPick` |
| Dialog | ✅ | 宿主顶层：整页暗 30%（0.2 s 进 / 0.15 s 出），面板从 92% 弹起（ω16 ζ.6）淡入，关上缩到 97% 淡出 0.15 s；卡片玻璃再磨砂 + 0 28 70 投影；Apple Alert 布局（22/14 边距、h48 胶囊、r38）；按钮 Quiet / Solid(#0088ff) / Destructive，并排或竖排；Alert(true) 外点不关、20rem；Esc / Tab / Enter；Field() 表单输入框（打开即全选、Enter / Save 提交、required、Tab 环、Ctrl+A/C/X/V、拖选、IME、关上把焦点还给触发按钮）；Check() 复选框（"Don't ask again"）；Confirms() + Ask(回答) = createConfirm（排队）；按下按钮时面板在按点处亮起（GLOW.select）；Ctrl+. 关上；**Inline(框, 圆角)**（inline + modal="trap-focus"）：面板与暗层关在框里、居中于框，框外页面照常可用，Tab 仍困在面板里 |
| Toast | ✅ | `lg::Toaster` 宿主顶层：新通知从 80% 弹起（ω16 ζ.6）淡入；堆叠每张低 10px 小 5%、同高、内容静音；按一下展开成列表（44px 标题行 + Show less / Clear，间隔 10），0.45 s cubic-bezier(.22,1,.36,1)；离开 0.15 s 淡出放大 1.03；类型图标（成功/信息/警告/错误/加载）、操作按钮、悬停角落关闭钮；5 s 自动离开、悬停 / 展开暂停；Loading + Update = toast.promise；Side × Align；**页面聚拢 + 波纹**（glass-gather：显示 48 ms 后页面收向通知将站的位置 360 ms，模糊圈 40px，松开后波峰 22 / 波谷 8 / 尾迹模糊 14 / RGB 分离 2 向外跑 1.1 s，通知晚 228 ms 从中弹起；D2D 自定义效果 `lg_gather.hlsl` 逐行移植 FRAGMENT，`Gather(false)` 关闭；也可直接 `GlassHost::Gather(point, {span, haze})`）；**滑动关闭**（右 / 下跟手、反向 √ 阻尼，过 40px 且回退 ≤10px 就沿方向飞出 0.3 s，否则 0.45 s 回位）；离开时文字与图标 0.15 s 糊掉（真高斯，最多 4px）。**列表标题行的渐进磨砂**：只磨页面（无色、线、弯折、边），10 层由外到内、行外 30px 的 0 长到名字下两倍通知磨砂（+1 mip），随标题行淡入 |
| Info Bar | ✅ 新增 | `lg::InfoBar`：页面里常驻的提示（不像 Toast 会自己离开）——Dialog / Toast 同一块磨砂面板，左缘一抹类型色淡光（30% 处渐隐）；28 的类型色实色玻璃珠（信息 / 成功 / 警告 / 错误）+ 白色图标，面板开到 35% 后才凝出并回弹；标题 14px semibold + 说明 14px 0.7 同一行，放不下截成“…”并把整段放进 ToolTip；操作钮是清透玻璃药丸（悬停液滴膨胀、按下进光），关闭是安静的 ×（靠近时凝出一滴清透玻璃）；开 / 关时高度与透明度同一根弹簧（开 ω14 ζ0.82、关 ω18 ζ1），关上后高度为 0；Compact、Closable；Enter 操作、Esc 关闭；读屏 live region |
| Accordion | ✅ | `lg::Accordion`：Pills（默认）药丸按一下宽高一起长成卡片（0.45 s cubic-bezier(.645,.045,.355,1)，半路掉头按完成度缩短回程），标签 150 ms 缩到 90% 淡出、卡片缩回 200 ms 后 300 ms 回来，内容 150 ms 后 400 ms 上移 16px 淡入；左侧上 / 下钮在卡片间跳、右上 × 与 Esc 关上（钮 0.9→1 淡入）；Tiles 问答方块：打开的一块离邻居 10px、圆角 18、高度弹簧 k300 c20（Bounce(false) = 35），箭头 0.2 s 转 180°，答案 0.3 s 淡入并从 2px 模糊里清晰出来（真高斯）；打开时柔光（GLOW 的 select 值：0.45 次按下、从中心起，范围 (1.6 + 1.2 × 扩散) × 高）；Quick()、Multiple()、Collapsible()、Under()；键盘 ↑↓ Home End Enter Space |
| Date Reel | ✅ | `lg::DateReel`：月/日/年/时/分/AM-PM 滚筒穿过同一条平的横带（rounded-xl，black 5% / white 10%，横带里是清晰的 medium 字）；一行 36、转 20°、半径 3.36 行、视点 4 个半径外（转开的行按透视变窄），透明度 cos^1.5；拖动 42 px/行，甩动（>0.5 行/s，最后 60 ms）按 e^-3t 滑行并恰好落在一项上；落位 ω17.5 ζ1.04，Value 设值 ω12.75 ζ1.04 一个接一个（70 ms）；年份两端 rubberBand(3, .5)；点上下的行把它转进来；滚轮 60 px/行（ω52.5 ζ1.18）；进场每个滚筒从 6 行前转进并淡入；键盘 ←→ ↑↓ PageUp/Down Home/End；MinuteStep、HourCycle、Years、Mode |
| Calendar | ✅ 新增 | `lg::Calendar`：月历坐在一块磨砂面板玻璃上（Dialog / 弹出面同一组值）；选中的日子是强调色实色玻璃珠，换日子时前头（ω19 ζ0.62）先走、尾巴（ω8.5 ζ0.92）留在原格，两滴 smooth-min 融合——相邻的日子被拉成液柱，远处颈部拉断成水珠再融回，字随覆盖变白；区间模式：两颗珠 + 每行一条淡强调色带，选终点时色带跟着指针，起止相邻时两颗融成胶囊；今天 = 强调色数字 + 小点；翻月时新页从翻动方向滑入 18 DIP 并淡入；Bounds、FirstDayOfWeek、Chinese、三种尺寸；方向键 / PageUp PageDown / Home End / Enter，滚轮翻月 |
| DatePicker | ✅ 新增 | `lg::DatePicker`：清透玻璃胶囊（h 40，日历图标 + 日期 / 淡色占位 + chevron，悬停 1.04、按住 1.08）；点开后磨砂面板从胶囊的下唇涌出——远边领先（ω19 ζ0.82）、近边平方缓入，内容后半程淡入并裁在玻璃里，关上时沿原路流回；面板里是 `Calendar::Bare(true)`（不叠第二层磨砂）。选中后液珠先流到位、0.2 s 后收回；`Mode(CalendarMode::Range)` 选完起止才收回，胶囊显示 “Dec 3 – Dec 9, 2026”；`Chinese(true)` 显示“2026年12月13日”。Esc / 点外面 / 再点胶囊关闭，焦点回到胶囊；`Value` / `Range` / `Clear` / `Placeholder` / `Bounds` / `FirstDayOfWeek` / `Width` / `AccentColor` / `OnChange` / `OnRangeChange`。弹出面复用 ModalSurface（新增 `morph_`：从锚点长出），ContentDialog / Drawer 行为不变 |
| DropZone | ✅ 新增 | `lg::DropZone`：浅凹的玻璃盆（上沿暗、下沿亮）+ 虚线描边，中间一颗清透玻璃珠托着上传图标。从资源管理器拖文件进来：强调色液体从盆底涌上来（波浪液面、面上一道沿波走的光），虚线收成实线强调色描边，珠子浮起略鼓、箭头轻浮，标题换成 Release to add；拖来的都不在 `Accept` 里时液体与描边换成危险色、珠子里是警示，松手整块一抖并触发 `OnReject`；放下时液体涌满再退，珠子凝成强调色对勾，标题显示文件名 / N files added，约 1.6 s 复原。点击 / Enter / Space 打开系统文件对话框（`Browse`）；`Accept("pdf, png")`（不分大小写）、`Multiple`、`Title`、`Hint`、`Width`、`Height`、`AccentColor`、`OnDrop`、`Deliver`；静止零开销，无障碍为 Button；收下文件时液面下叠四层错相的四色浪（pale 在上、deep 压底）翻上来再落回（约 0.8 s，`CompleteWave(false)` 关） |
| Time Picker | ✅ 新增 | `lg::TimePicker`：磨砂面板上的表盘时间选择器；读数“08 : 55”下一颗清透玻璃珠指出正在编辑的一组，上下午是一颗上下滑动的强调色实色珠；微凹表盘上选中的数字是一颗强调色液珠，前头先走、尾巴后到，沿圆周拉成液柱再融回；选完小时自动换分钟盘（小时数字散开淡出、分钟收拢淡入）；24 小时制外圈 0–11、内圈 12–23；MinuteStep / AccentColor；↑↓ ←→ Enter A/P |
| Lens | ✅ | GlassLens 并入 `lg::Tabs`（网站 Tabs 即 GlassLens）：换选时膨胀成清透透镜（宽 +12%、高 +35%）滑过去；按住选中项原地张开可拖、按住其他项 100 ms 玻璃从按点长出（高亮 140 ms 淡出，松开 80 ms 内无选择则缩回）；`HighlightCorner(r)` 圆角矩形透镜（圆角随膨胀长，弯折带 bevel×0.35）；`SelectedInk` + 对比度规则：透镜下标签只在选中色读得更清楚时变色 |
| Sweep | ✅ | `GlassHost::Sweep(SweepOptions{control, from, colors}, change)` 返回 `done(ok)`（glass-sweep.ts 的 turnBehindWave）：工作在跑时页面收向点（至少 1.5 s，深到 1.35），完成后一击收到 1.8（≤700 ms），拍下旧页、调用 change、拍下新页，一道波从 Top / Bottom / Left / Right 或从控件下面（Center）越过屏幕：旧页裁在波前前方（比波前小 60 点的洞），波读两张页面图（各带 7 点 / 18 点 预模糊）画出鼓起 34、色散 0.78、渐进模糊、OKLab 色带与四边的发丝线，64 颗白色光点（D2D 自定义效果 `lg_wave.hlsl` 逐行移植 Distortion Waves 0.1.0，MIT），页面 240 ms 弹回；四色 deep/vivid/light/pale 或套件余弦调色板；波在跑时一次按下 / 滚动 / 按键立刻收尾（新页照常接住这次输入）；`ActionButton::Sweep(from, colors, change)`；示例里四个色点是 `lg::ColorPicker`，面板从色点里流出来改色 |
| Radio Group | ✅ 新增 | `lg::RadioGroup`（网站没有，按 Checkbox 的玻璃帽设计）：凹陷小圆 18/22/28，选中填强调色 + 白点；整组一枚清透玻璃帽（盒子 1.2 倍）在选项间滑动（ω14 ζ0.72），按速度沿滑动方向拉长、横向收窄（体积不变），按住选中项膨胀 1.18；新项的蓝色等帽过半才涌上（ω18）；标签 + 描述（LabelBlock）、Horizontal、AccentColor；↑↓←→ Home End |
| Progress / Spinner | ✅ 新增 | `lg::Progress`：凹陷轨道 h6，强调色像液体弹簧涨（ω12），槽壁上暗下亮、液柱上亮下饱和、液面贴边月牙高光（不画浮线）；静止实色无把手，涨的时候前沿才凝出清透玻璃珠（≤22×14）弯折蓝色、按速度拉长，停下淡掉；Indeterminate：无珠子，一段液体左端涌出、中段拉长、右端收拢（1.6 s）；Label + 百分比。`lg::Spinner`：8 滴清透玻璃水珠各压一颗墨点，领头最饱满、尾随缩小变淡（0.9 s 一圈），16/24/32。都只在真正画出来时走钟；Progress 达成波：涨到 100% 时一道四色波（Sweep 的小号）扫过液柱、玻璃珠骑在波前，扫完泛一圈柔光（CompleteWave(false) 关） |
| Tooltip | ✅ 新增 | `lg::Tooltip`（包住任意控件）：指针静置 0.5 s 或键盘焦点进入时，从控件边上长出面玻璃小胶囊（Dialog PANE 玻璃，h28，Caption 12px）：0.86→1 弹簧（ω22 ζ0.68）+ 0.12 s 淡入 + 文字 3px 聚焦，离开 0.1 s 后缩回 0.94 淡出；0.4 s 内接力不再等；Top / Bottom / Left / Right，放不下翻边、左右夹进宿主；画在宿主顶层。**Track(window) 接管模式**：整窗放一枚，跟随悬停控件自己的 `.ToolTip(text)` 画成同一枚玻璃胶囊并让原生黑色提示静音；“  ·  ”后的快捷键排成 60% 墨色第二行，过长说明在中文标点处折行（≤300）；按下 / 滚轮 / 按键收起，换控件才再出；指针移动经原生消息起钟，静止零开销 |
| Textarea | ✅ 新增 | `lg::Textarea`（`lg::TextBox` 多行 + 自动换行）：Input 的输入框玻璃，圆角 20；高度随内容在 Rows(3)–MaxRows(8) 行间弹簧伸缩（ω18 ζ0.86），超出滚动；Label、Limit(n) 右下角计数（满了变红）、按住 LIGHT、指针光向；Ctrl+Enter = OnSubmit |
| Segmented | ✅ 新增 | `lg::Segmented`：浅色轨道里选中项本身是一滴清透玻璃；单选换项时前沿快（ω24）后沿慢（ω12），液滴先伸长再收尾并竖向收窄；Multiple(true) 每个选中项各一滴，从水珠长到铺满，相邻的按 COHESION 融成一块；图标项 / 纯图标项、三种尺寸、FillWidth；OnChange / OnToggle |
| Breadcrumb | ✅ 新增 | `lg::Breadcrumb`：静止时只是一行字（›分隔，末项为当前页）；指针 / 键盘焦点在链接上时一枚清透玻璃胶囊从指针处长出、在链接间滑动并按速度拉长，离开时缩成水珠散掉；MaxItems(n) 折成 “…”，按下展开；首项图标 |
| Pagination | ✅ 新增 | `lg::Pagination`：当前页是实色强调色圆片，换页时沿格子滑动（ω14 ζ0.72）并凝成清透透镜弯折经过的数字，落位变回实色；窗口滚动时原地鼓一下；格子数固定（首尾、当前 ± Siblings、省略号跳页）；三种尺寸；← → Home End |
| Stepper | ✅ 新增 | `lg::Stepper`：清透玻璃胶囊 − 数值 +；数值像里程表滚动（新数冲过头回位）；按住 0.4 s 后连续步进并加速；到头时胶囊朝那一侧被拉长再弹回；Step / Suffix / Label / 三种尺寸；↑↓←→ PageUp/PageDown Home End |
| Steps | ✅ 新增 | `lg::Steps`：向导步骤条——珠位之间一道凹槽，强调色液体从第一步流到当前步：前头（ω19 ζ0.62）先到、尾巴（ω8.5 ζ0.92）后跟，中间拉成随距离变细的细流，前头一滴跑得快时沿方向拉长；前头经过的珠位凝成强调色实色玻璃珠（ω16 ζ0.55 回弹），走过的打白 ✓，当前步写步号并在到达时外扩一圈柔光；退回时珠子随前头化回凹坑、凹槽里的液体由尾巴慢慢收回。标题 / 说明在列内居中；`Clickable(true)` 时可点或用 ← → Home End 回到走到过的步；`Next` / `Prev` / `Current` / `Width` / `AccentColor` / `OnChange`；静止零开销；Finish()：全部 ✓，一道四色波从第一步流到最后一步、每颗珠被经过时鼓一下（Finished() 查询） |
| Avatar | ✅ 新增 | `lg::Avatar` / `lg::AvatarGroup`：彩色圆盘（按名字散列 8 色）上盖一颗清透玻璃珠，首字母被弯折；悬停鼓起、按下发光；状态点（在线 / 忙碌 / 离开）；四种尺寸；头像组相邻珠子融成一串，悬停时被拨开、所指那颗鼓起浮上，超出 Max 折成 +N |
| Chip / Tag | ✅ 新增 | `lg::Chip`（`lg::Tag` 同一控件）：小清透玻璃胶囊；Selectable 时强调色从按点像墨水晕开、字变白、勾从 0 宽挤出；Removable 时按 × 胶囊收成水珠蒸发，邻居滑过来补位后触发 OnRemove；三种尺寸 |
| Color Picker | ✅ 新增 | `lg::ColorPicker`：着色玻璃珠（颜色即当前值，半透明即半透明的珠子）；按下后面板从珠子里流出来（远边领先、近边跟着，颈部拉细断开，融合），选好 / 外面按一下流回去；饱和度明度平面 + 色相条 + 透明度条（棋盘格），拨块是透镜：拖动时鼓起放大下面的颜色；Hex 输入（3/4/6/8 位）、预设色点（按下拨块滑过去并收起）；键盘 Tab / 方向键 / 直接打 Hex |
| Teaching Tip | ✅ 新增 | `lg::TeachingTip`：目标控件边上凝出一颗强调色实色玻璃小珠，磨砂面板从珠子里流出来（远边领先、近边跟着）；展开后珠子与面板之间留一道细颈——指向就是这道液体的颈，不画三角。图标 + 标题 + ×、自动换行正文、步点（当前步为强调色小胶囊）、次要按钮（淡墨）与主按钮（强调色实色玻璃）；`Target` 换目标时整滴液体沿弹簧流到新目标（ω14 ζ0.78），高度随内容弹（ω16 ζ0.8）；关上时内容先走、面板流回珠子、珠子再化掉。非模态，`LightDismiss(true)` 点外面关；`Side` 默认 Auto（下 → 上 → 右 → 左）；Enter 主按钮（没回调就关）、Esc 关；`Title` / `Text` / `Icon` / `Action` / `Secondary` / `ShowClose` / `Step` / `Width` / `AccentColor` / `OnClose` |
| Label | ✅ 新增 | `lg::Label`：随 Scheme 取色的页面文字（Primary / Secondary / Tertiary / Accent / Success / Warning / Danger，或 Ink 固定色）；次级 / 三级是半透明前景色（vibrancy），彩色玻璃上透出底色；Role 预设（Display 32 · Title 20 · Subtitle 16 · Body 14 · Caption 12 · Overline 11 · Mono · Numeric）或 FontSize / Weight / Family / Italic；单行放不下尾部省略“…”，停留 0.35 s 一块面玻璃从文字本身流开（弹簧 ω15 ζ0.62，略带回弹），全文原位续上，离开先缩回再淡出（Reveal(false) 改用普通提示）；Wrap 按宽度换行、MaxLines 末行省略，玻璃向下流开显示全部行；TextAlign、LineHeight；只在文字或宽度变化时重排 |
| IconView | ✅ 新增 | `lg::IconView`：库图标的三种玻璃形态。Glyph：按 LabelTone 取色，浅页带 1px 高光刻痕（与 Divider 同一语言）；Bead：清透玻璃珠托着图标（按钮同一套光学）；Tile(色)：着色实色玻璃瓦片 + 白图标。Bead / Tile 悬停宽高各自欠阻尼鼓起 0.08 边长、按住放大到 1.08 并从按点进光（GLOW），图标随玻璃一起放大；OnClick 后成为按钮（Enter / Space、UIA Invoke）；IconSize / Stroke / Ink / Engrave |
| Scroll | ✅ 新增 | `lg::Scroll`（继承 ScrollViewer 的滚动 / 甩动 / 锚点 / 拖动）：滚动条就是 Slider 的滑块——灰轨道（#c6c5c9 / #34353b）4px 贴边，白色磨砂玻璃药丸（PressedLens，frost 1）8px；指针靠近鼓起 22%（ω17 ζ0.42 液滴晃动）、轨道变实；拖动时药丸变成清透透镜（Slider 按住同一组光学）弯折下面的轨道与填充；快滚沿轴拉长最多 20%、横向变细；越界压扁最多 40%；Progress(色) 把滚过的部分填成强调色；命中带 18 DIP 盖住整颗透镜；淡出后不画 |
| Divider | ✅ 新增 | `lg::Divider`：刻进玻璃的接缝——1px 暗线 + 1px 高光线（浅 黑10%/白85%，深 黑45%/白7%），两端各 18%（≤32 DIP）渐隐；Strong 槽更深；Inset、Ink、Fade(false)；Text("今天") 时中间浮着一颗低矮的清透玻璃胶囊（透镜与投影比按钮轻），接缝在两侧留 8 DIP 空隙后渐隐、不与胶囊相连；Vertical；不接收指针 |
| List | ✅ 新增 | `lg::List`（继承 lg::Scroll，滚动条即 Slider 滑块）：虚拟化——十万行也只排版 / 绘制可见的十几行；行 = 图标 + 标题 + 可选说明行 + 右侧尾注；悬停一块淡玻璃胶囊跟着指针在行间滑；选中静止时是凸起的磨砂胶囊（细投影 + 0.5px 边，SelectionTint 着色时字变白），换选中项时化成清透透镜（与 Tabs 同一组光学）沿运动方向拉长 35% 滑过去、弯折经过的行，落位轻闪；Empty(图标, 标题, 提示) 空状态：清透玻璃珠托着图标；↑ ↓ Home End PageUp PageDown Enter，键盘换行自动滚入视野；OnSelect / OnActivate（双击 / Enter）；UIA List 选择模式 |
| Tree | ✅ 新增 | `lg::Tree`（继承 lg::Scroll）：文档大纲 / 书签 / 文件夹；Add(parent, 标题, 尾注, 图标) 返回 id；展开时子行从父行底下流出（ω15 ζ0.62 略带回弹）并淡入，收起时流回（ω20 ζ0.9）；展开的节点从箭头下刻出一道细槽（Divider 的暗线 + 高光线）随子行往下灌到最后一个子行；线型箭头随同一根弹簧转 90°；选中与 List 同一套玻璃（静止磨砂胶囊、换行时清透透镜滑过去、落位轻闪），展开 / 收起时胶囊随行走动；收起的选中项退回父项；收起与视口外的子树整棵跳过；← → 收起 / 展开 / 父子跳转，↑ ↓ Home End Enter；OnSelect / OnActivate / OnExpand；UIA Tree + 展开折叠模式 |
| Splitter | ✅ 新增 | `lg::Splitter`（两窗格容器，先 Add 的在左 / 上）：接缝是刻进玻璃的暗线 + 高光线（两端 20% 渐隐），中间立一颗 Slider 的白色磨砂药丸握柄（6 × 40 DIP）；指针靠近接缝鼓起 25%（ω17 ζ0.42）、接缝变深；拖动时握柄变成清透透镜弯折接缝，快拖沿拖动方向变粗、长度变短；Ratio / Position / MinSizes；Collapsible 拖过最小尺寸一半收起，接缝水滴式弹到边上（ω13 ζ0.55）；双击接缝 / Enter 复位；Vertical(true) 上下堆叠；← → ↑ ↓ 16 DIP、Home / End 收起；OnMoved |
| StatusBar | ✅ 新增 | `lg::StatusBar`：浮在页面上的面玻璃胶囊（Dialog / Toast 同一组面玻璃，高 32）；Add(文字, Left/Right, 图标, 回调) 左右两组，相邻项之间一道短刻痕（Divider 暗线 + 高光线）；可点项下一颗清透玻璃珠跟着指针滑动（ω18 ζ0.55）、悬停鼓起、按下进光（GLOW）；Progress(0..1) 底边强调色液线（弹簧长度）+ 头上发光小珠，< 0 淡出；Message(文字, 秒, 图标) 左组下沉淡出、消息从下面浮上来（ω15 ζ0.62），到时换回；UIA StatusBar |
| Toolbar | ✅ 新增 | `lg::Toolbar`：面玻璃命令条（高 44 / Compact 36）；Button 命令、Toggle 开关（打开凝出强调色实色玻璃，相邻两个打开的融成一块）、Choice 单选组（选中是一颗液珠，前头快尾巴慢，相邻拉成液柱、远处拉断再融回）、Separator 刻痕；悬停清透珠在项间滑动；放不下的项收进“…”玻璃菜单（开关 / 单选打 ✓）；←→ Home End Enter Space |
| WindowFrame | ✅ 新增 | `lg::WindowFrame(window)`：代替窗口自带标题栏（构造时 CaptionVisible(false)，同高 40）；底透明，GlassHost 背景铺到窗口顶；左侧图标 + 标题，失焦淡到 45%；Content() 放应用自己的东西，空白处拖动窗口——框接管窗口的 WM_NCHITTEST，框自身 / Content 空白 / 实现 `CaptionDragSource` 的控件报告的空白（如 DocTabs 标签之外）返回 HTCAPTION，拖动、贴边分屏、拖离最大化、右键系统菜单都走系统；双击最大化 / 还原（尊重 ShowMaximize(false)）；最小化 / 最大化（还原图标随 WM_SIZE 切换）/ 关闭是三颗清透玻璃珠：悬停那颗鼓起 18%（ω17 ζ0.42），smooth-min k 3 → 11 与邻居融出液颈；关闭珠红色（#E5484D）从中心晕开、× 变白；按下进光；OnClose 可取消 |
| DocTabs | ✅ 新增 | 文档标签条：选中项是一滴清透玻璃（高 30），换选时以 ω17 ζ0.62 流过去、途中鼓起 22%；悬停淡胶囊；选中或悬停露出 ×，× 下小玻璃珠悬停鼓起；未保存显示圆点；关闭留下一滴玻璃收成水滴被吸走（关选中项时与离开的选中玻璃 smooth-min k 14 拉出液颈），其余标签 ω22 弹簧补位；末尾 + 玻璃珠；宽 [96, 220]，挤不下等分到 72；← → Home End、Delete / Ctrl+W、Ctrl+T；OnSelect / OnClose（可取消）/ OnAdd |
| IconImage | ✅ 新增 | 彩色位图图标（应用 / 文件类型品牌图，区别于单色线条 Icon）：`IconImage::FromIco(bytes)` / `FromIcoResource(id)` 用 WIC 解码 ICO 全部帧；按目标设备像素挑不小于它的最小一帧线性绘制（小尺寸用简化帧，不被大图缩糊）；ID2D1Bitmap 按设备懒建、设备重建自动换新，拷贝共享缓存。`WindowFrame::Icon(IconImage)`（18 DIP）、`DocTabs::Add(title, IconImage)`（16 DIP）、`ListItem::image`（透镜下以 Bitmap 覆盖层一起弯折） |
| Overlay | ✅ 新增 | 层叠面板：子级默认铺满；`Pin(child, Place, mx, my)` 钉到九宫格（按期望尺寸，离边 margin）；`Reveal(child, bool)` 朝靠的边滑出 22 DIP 并淡出（ω16 ζ0.82，回来 ω15 ζ0.7 略回弹），完全隐藏后不接收指针，居中的只淡入淡出；静止不跑时钟。Stack 即名字层的 Row / Column / StackPanel |
| Input 变体 | ✅ 补齐 | `Password(true)`：液滴变眼睛（Eye / ViewOff），点一下显示 / 遮住明文，图标横向翻面 0.28 s；`Number(min, max, step, decimals)`：液滴常驻，上半 ▲ 下半 ▼（按下箭头外顶 1.5 DIP，到头变淡且抖一下），只收数字 / 小数点 / 负号（min < 0 时），↑ ↓ 步进，Enter / 失焦夹紧并格式化，非法输入抖一下回到上一个值；`Value()` / `OnValue` |
| ContextMenu | ✅ 新增 | `ContextArea` 包住内容（子级铺满），区域内任意处右键：指针下凝出一滴 10 DIP 玻璃，用 Menu 的 Grow 开法长成菜单卡、关上流回那一点；`area.Menu()` 与 Menu 同一套项（图标、快捷键列、destructive、CheckItem、RadioItem、Sub）；放不下翻面；空闲不画、不挡指针、不进 Tab 序；`OnOpening(Point)` 可取消或按位置改项 |
| FileDialog | ✅ 新增 | `lg::file_dialog::PickFile / PickFiles / PickFolder / SaveFile`：系统 IFileDialog 的薄封装，owner 传 `Window::NativeHandle()`，过滤器写成 `"PDF|*.pdf|所有文件|*.*"`；模态，取消返回空；非控件，不进 gallery |

## 已知限制

- 折射源是宿主背景（纯色/着色器/图片）加控件声明的局部色块，**不包含**其他控件的实时绘制内容（控件绘制阶段处于脏区裁剪中，不能中途切换渲染目标）。
- 玻璃效果需要 D3D 10+ 特性级别；不满足时自动走兜底外观。

第三方算法来源见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

## 性能诊断

- `LG_PERF=1`：GlassHost 每 600 帧往 `%TEMP%\lg_perf.txt` 追加一行：宿主子树每帧 CPU 录制时间（平均 / 中位 / p95 / 最大，ms）与帧率。关闭时零开销（一次缓存的布尔判断）。
- 背景（程序化 / 图片 / 面纱）与磨砂模糊的 D2D 效果开启 `D2D1_PROPERTY_CACHED`：同一帧里底图和每块玻璃共用一份结果，不再按取用次数重算。`LG_NOCACHE=1` 关掉，用于对照测量。


## 许可

LiquidGlassUI 按 [GNU Affero 通用公共许可证 v3](LICENSE)（或更新版本）发布，与 [LumenPDF](https://github.com/jimmgreen/LumenPDF) 相同。所含第三方算法、图标、着色器与 LUMENUI 底层代码的许可见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
