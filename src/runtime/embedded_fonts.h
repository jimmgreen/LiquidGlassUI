// 文字层和透镜覆盖层使用同一批内存字体引用。仅在 UI 线程调用。
#pragma once
struct IDWriteFontSetBuilder1;
namespace lg::rt {
void AppendEmbeddedFonts(IDWriteFontSetBuilder1& builder);
}
