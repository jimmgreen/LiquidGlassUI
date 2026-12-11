# Third-party notices

`src/engine/shaders/lg_optics.hlsli` 来自 `D:\pulse`（extensions/desktop/host/render/shaders/liquid_glass_optics.hlsli），其中的算法改编自：

- **Kyant0/AndroidLiquidGlass** — Copyright 2025 Kyant, Apache License 2.0。圆角矩形 SDF、色散偏移。
- **iyinchao/liquid-glass-studio** — Copyright (c) 2024 Charles Yin, MIT License。超椭圆 SDF、Snell 折射剖面、pow-5 菲涅耳边缘、双瓣高光、smooth-min 融合。

- **bilalgursen/liquid-glass**（Liquid Glass UI，liquidglass.onemorethink.dev）— MIT License。
  控件的光学与动效逐项移植自其源码（engine.ts 片元着色器与 GLOW/LIGHT/SPRINGS/PULL/COHESION 常量、
  runtime.ts、physics.ts、glass-layer / glass-button / glass-button-group / glass-badge / glass-card /
  glass-lens / glass-tabs、Switch / RangeSlider / Checkbox），由 TypeScript/GLSL 改写为 C++/HLSL。
- **0kzh/glisse** — MIT License。卡片的径向弯折（radial bend，(1 − d/depth)^curve）。
- **Glass-HQ/liquid-glass** 0.0.2 — MIT License。指针拉动（PULL）的橡皮筋、跟随与拉伸参数。

## Paper Shaders（paper-design/shaders）

`src/runtime/shaders/lg_backdrop.hlsl` 的 `MeshGradient` / `LiquidMetal` 及辅助噪声函数移植自 Paper Shaders（https://shaders.paper.design），Apache License 2.0；
许可原文、NOTICE 与修改说明见 `third_party/paper-shaders/`。其余程序化光效（Mist / Glow / DotGrid / Rays / Flow / Liquid）来自 LUMENUI 同一着色器文件（同一作者）。

## Hugeicons（core-free-icons 4.4.0）

`include/lg/Icons.h` 与 `src/engine/icons_data.inc` 中的 Hugeicons 路径数据来自 `@hugeicons/core-free-icons`，MIT License，Copyright (c) Hugeicons。
`Kit*` 图标路径来自 liquid-glass 站点 `controls/Icon.tsx`（MIT）。

## 字体（仅示例 lg_gallery）

`examples/gallery/fonts/`：Geist / Geist Mono（Vercel，SIL Open Font License 1.1，见 Geist-OFL.txt）、
Cal Sans（Cal.com，SIL Open Font License 1.1，见 CalSans-OFL.txt）。

## LUMENUI

`src/runtime/` 的窗口、控件树、DirectWrite 文字、输入法与 UIA 底层，以及部分着色器代码迁自 LUMENUI
（https://github.com/jimmgreen/LUMENUI，MIT License，Copyright (c) 2026 jimmgreen），许可原文见 `third_party/LUMENUI-LICENSE.txt`。
