# LiquidGlassUI 仓库规范

- 中文简洁回复，先说结果；开工前给出目标 / 归属层 / 文件 / 验证 / 退出条件的短清单。
- 公共 API 以 `include/lg/` 为准；底层 `lg::rt`（`include/lg/runtime/` + `src/runtime/`：窗口、合成、控件树、DirectWrite 文字、IMM32、UIA、着色器背景）由本库自己维护，不依赖 LUMEN 或其他界面库（CMake 守卫拦截 `lumen::` / `<lumen/`）。新增外部依赖须在 README 说明。
- 光学代码 `src/engine/shaders/lg_optics.hlsli` 与 `D:\pulse` 同源：改动保持 HLSL / C++ 双路径可编译，并更新 `tests/optics_test.cpp`。
- 新控件：`include/lg/X.h` + `src/controls/x.cpp`，登记到 `lg.h`、`CMakeLists.txt`、README 组件表，并在 `examples/gallery` 展示。Measure 遵守 `Bounded()` 契约；Draw 中的文字/圆角裁剪在 Prepare 中准备同参数。
- 静止零开销：只在弹簧运动时 `Animate()`；不要每帧无条件 Invalidate。
- 验证：`build.bat` 通过、`build\lg_optics_test.exe` ALL PASS；改底层时 `build\lg_runtime_test.exe` RUNTIME ALL PASS；影响外观时运行 `lg_gallery.exe` 实机检查。未运行的检查不得报告为通过。
- 中文注释，UTF-8。
