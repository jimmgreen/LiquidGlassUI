# LiquidGlassUI —— 液态玻璃组件库（C++20 / D2D 自定义效果）；自带底层 lg_runtime（窗口、控件树、文字、输入法、UIA），不依赖其他界面库。
# 玻璃光学移植自 D:\pulse 桌面整理插件的液态玻璃实现；组件形态参考 liquidglass.onemorethink.dev。
cmake_minimum_required(VERSION 3.25)
project(liquidglass LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(LG_BUILD_EXAMPLES "Build lg_gallery" ${PROJECT_IS_TOP_LEVEL})
option(LG_BUILD_TESTS "Build lg_optics_test" ${PROJECT_IS_TOP_LEVEL})

# ---- 独立守卫：库里不许再出现 lumen（旧界面库已拆除） ----
file(GLOB_RECURSE _lg_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
set(_lg_leaks "")
foreach(_f IN LISTS _lg_sources)
    file(STRINGS "${_f}" _hits REGEX "lumen::|<lumen/")
    if(_hits)
        list(APPEND _lg_leaks "${_f}")
    endif()
endforeach()
if(_lg_leaks)
    list(JOIN _lg_leaks "\n  " _lg_leaks_text)
    message(FATAL_ERROR "lumen reference found (the library no longer depends on LUMEN; write lg::X):\n  ${_lg_leaks_text}")
endif()

# ---- 着色器：构建期 fxc 编译为字节数组头 ----
find_program(LG_FXC fxc)
if(NOT LG_FXC)
    message(FATAL_ERROR "fxc.exe (Windows SDK) not found; configure from a vcvars64 environment")
endif()
find_path(LG_D2D_HLSL_DIR NAMES d2d1effecthelpers.hlsli)
if(NOT LG_D2D_HLSL_DIR AND DEFINED ENV{WindowsSdkDir} AND DEFINED ENV{WindowsSDKVersion})
    file(TO_CMAKE_PATH "$ENV{WindowsSdkDir}/Include/$ENV{WindowsSDKVersion}/um" _lg_sdk_um)
    find_path(LG_D2D_HLSL_DIR NAMES d2d1effecthelpers.hlsli HINTS "${_lg_sdk_um}" NO_DEFAULT_PATH)
endif()
if(NOT LG_D2D_HLSL_DIR)
    file(GLOB _lg_helpers "C:/Program Files (x86)/Windows Kits/10/Include/*/um/d2d1effecthelpers.hlsli")
    list(SORT _lg_helpers)
    list(LENGTH _lg_helpers _lg_n)
    if(_lg_n GREATER 0)
        list(GET _lg_helpers -1 _lg_last)
        get_filename_component(LG_D2D_HLSL_DIR "${_lg_last}" DIRECTORY)
    endif()
endif()
if(NOT LG_D2D_HLSL_DIR)
    message(FATAL_ERROR "d2d1effecthelpers.hlsli not found in Windows SDK")
endif()

set(LG_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")
set(LG_SHADER_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/lg_glass.hlsl")
set(LG_SHADER_INC "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/lg_optics.hlsli")
set(LG_SHADER_HDR "${LG_SHADER_DIR}/lg_glass_ps.h")
file(MAKE_DIRECTORY "${LG_SHADER_DIR}")
add_custom_command(
    OUTPUT "${LG_SHADER_HDR}"
    COMMAND "${LG_FXC}" /nologo /T ps_4_0 /E main /O3 /D D2D_FULL_SHADER /D D2D_ENTRY=main
            /I "${LG_D2D_HLSL_DIR}" /I "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders"
            /Vn g_lg_glass_ps /Fh "${LG_SHADER_HDR}" "${LG_SHADER_SRC}"
    DEPENDS "${LG_SHADER_SRC}" "${LG_SHADER_INC}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/lg_studio.hlsli"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/lg_kit.hlsli"
    COMMENT "Compile Liquid Glass pixel shader (ps_4_0)"
    VERBATIM)
set(LG_GATHER_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/lg_gather.hlsl")
set(LG_GATHER_HDR "${LG_SHADER_DIR}/lg_gather_ps.h")
add_custom_command(
    OUTPUT "${LG_GATHER_HDR}"
    COMMAND "${LG_FXC}" /nologo /T ps_4_0 /E main /O3 /D D2D_FULL_SHADER /D D2D_ENTRY=main
            /I "${LG_D2D_HLSL_DIR}" /Vn g_lg_gather_ps /Fh "${LG_GATHER_HDR}" "${LG_GATHER_SRC}"
    DEPENDS "${LG_GATHER_SRC}"
    COMMENT "Compile page gather pixel shader (ps_4_0)"
    VERBATIM)
set(LG_WAVE_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/lg_wave.hlsl")
set(LG_WAVE_HDR "${LG_SHADER_DIR}/lg_wave_ps.h")
add_custom_command(
    OUTPUT "${LG_WAVE_HDR}"
    COMMAND "${LG_FXC}" /nologo /T ps_4_0 /E main /O3 /D D2D_FULL_SHADER /D D2D_ENTRY=main
            /I "${LG_D2D_HLSL_DIR}" /Vn g_lg_wave_ps /Fh "${LG_WAVE_HDR}" "${LG_WAVE_SRC}"
    DEPENDS "${LG_WAVE_SRC}"
    COMMENT "Compile sweep wave pixel shader (ps_4_0)"
    VERBATIM)
set(LG_BACKDROP_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/shaders/lg_backdrop.hlsl")
set(LG_BACKDROP_HDR "${LG_SHADER_DIR}/lg_backdrop_ps.h")
add_custom_command(
    OUTPUT "${LG_BACKDROP_HDR}"
    COMMAND "${LG_FXC}" /nologo /T ps_4_0 /E main /O3 /Vn g_lg_backdrop_ps /Fh "${LG_BACKDROP_HDR}" "${LG_BACKDROP_SRC}"
    DEPENDS "${LG_BACKDROP_SRC}"
    COMMENT "Compile procedural backdrop pixel shader (ps_4_0)"
    VERBATIM)

# ---- 库 ----
add_library(liquidglass STATIC
    src/engine/glass_effect.cpp
    src/engine/gather_effect.cpp
    src/engine/wave_effect.cpp
    src/engine/wave_model.cpp
    src/engine/glass_sweep.cpp
    src/engine/shadow.cpp
    src/engine/glass_host.cpp
    src/engine/icons.cpp
    src/engine/typography.cpp
    src/controls/button.cpp
    src/controls/button_group.cpp
    src/controls/card.cpp
    src/controls/badge.cpp
    src/controls/switch.cpp
    src/controls/checkbox.cpp
    src/controls/slider.cpp
    src/controls/tabs.cpp
    src/controls/popup.cpp
    src/controls/select.cpp
    src/controls/dropdown_menu.cpp
    src/controls/popover.cpp
    src/controls/menu.cpp
    src/controls/action_button.cpp
    src/controls/dialog.cpp
    src/controls/toast.cpp
    src/controls/accordion.cpp
    src/controls/input.cpp
    src/controls/search.cpp
    src/controls/slide_to_confirm.cpp
    src/controls/date_reel.cpp
    src/controls/radio_group.cpp
    src/controls/progress.cpp
    src/controls/tooltip.cpp
    src/controls/textarea.cpp
    src/controls/segmented.cpp
    src/controls/breadcrumb.cpp
    src/controls/pagination.cpp
    src/controls/stepper.cpp
    src/controls/avatar.cpp
    src/controls/chip.cpp
    src/controls/color_picker.cpp
    src/controls/label.cpp
    src/controls/icon_view.cpp
    src/controls/divider.cpp
    src/controls/scroll.cpp
    src/controls/list.cpp
    src/controls/tree.cpp
    src/controls/splitter.cpp
    src/controls/status_bar.cpp
    src/controls/window_frame.cpp
    src/controls/doc_tabs.cpp
    src/controls/icon_image.cpp
    src/controls/overlay.cpp
    src/controls/context_menu.cpp
    src/controls/file_dialog.cpp
    "${LG_SHADER_HDR}"
    "${LG_GATHER_HDR}"
    "${LG_WAVE_HDR}")
add_library(liquidglass::liquidglass ALIAS liquidglass)
set_source_files_properties(src/engine/glass_effect.cpp PROPERTIES OBJECT_DEPENDS "${LG_SHADER_HDR}")
set_source_files_properties(src/engine/gather_effect.cpp PROPERTIES OBJECT_DEPENDS "${LG_GATHER_HDR}")
set_source_files_properties(src/engine/wave_effect.cpp PROPERTIES OBJECT_DEPENDS "${LG_WAVE_HDR}")
target_include_directories(liquidglass
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${LG_SHADER_DIR}")
target_compile_options(liquidglass PRIVATE /utf-8 /W3 /permissive-)
target_link_libraries(liquidglass PUBLIC lg_runtime PRIVATE d2d1 dxguid dwrite windowscodecs ole32 shell32)

# ---- 底层 lg_runtime：Win32 窗口、合成、控件树、DirectWrite 文字、IMM32、UIA、着色器背景 ----
add_library(lg_runtime STATIC
    src/runtime/animate.cpp
    src/runtime/control.cpp
    src/runtime/layout.cpp
    src/runtime/painter.cpp
    src/runtime/text.cpp
    src/runtime/theme.cpp
    src/runtime/tree.cpp
    src/runtime/window.cpp
    src/runtime/app_window.cpp
    src/runtime/hotkey.cpp
    src/runtime/scroll_viewer.cpp
    src/runtime/dialogs.cpp
    src/runtime/clipboard.cpp
    src/runtime/text_box.cpp
    src/runtime/popup_menu.cpp
    src/runtime/uia.cpp
    src/runtime/shader_effect.cpp
    "${LG_BACKDROP_HDR}")
add_library(liquidglass::runtime ALIAS lg_runtime)
# 入口（wWinMain → lg_main）：独立构建的应用链它。
add_library(lg_main OBJECT src/runtime/main_entry.cpp)   # 目标文件直接进 exe：wWinMain 不会被静态库丢掉
add_library(liquidglass::main ALIAS lg_main)
target_link_libraries(lg_main PUBLIC lg_runtime)
target_compile_options(lg_main PRIVATE /utf-8 /W4 /permissive-)
set_source_files_properties(src/runtime/shader_effect.cpp PROPERTIES OBJECT_DEPENDS "${LG_BACKDROP_HDR}")
target_include_directories(lg_runtime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" PRIVATE "${LG_SHADER_DIR}")
target_compile_options(lg_runtime PRIVATE /utf-8 /W4 /permissive-)
# NOMINMAX 公开：使用方先包含 <windows.h> 时 min/max 宏会打断 std::min（与原 lumen 目标一致）。
target_compile_definitions(lg_runtime PUBLIC NOMINMAX PRIVATE WIN32_LEAN_AND_MEAN)
target_link_libraries(lg_runtime PUBLIC d2d1 dxguid dwrite d3d11 dxgi dcomp dwmapi ole32 user32 shell32 uuid imm32 uiautomationcore oleaut32)

# ---- 示例 ----
if(LG_BUILD_EXAMPLES)
    add_executable(lg_gallery WIN32 examples/gallery/main.cpp examples/gallery/app.rc)
    target_link_libraries(lg_gallery PRIVATE liquidglass lg_main)
    target_compile_options(lg_gallery PRIVATE /utf-8)
    # 网站字体（Geist / Geist Mono / Cal Sans，OFL）复制到 exe 旁的 fonts/。
    add_custom_command(TARGET lg_gallery POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/gallery/fonts" "$<TARGET_FILE_DIR:lg_gallery>/fonts"
        VERBATIM)
endif()

# ---- 独立底层冒烟示例（只链 lg_runtime，不含 LUMEN） ----
if(LG_BUILD_EXAMPLES)
    add_executable(lg_rt_demo WIN32 examples/rt_demo/main.cpp)
    target_link_libraries(lg_rt_demo PRIVATE lg_runtime)
    target_compile_options(lg_rt_demo PRIVATE /utf-8 /W4 /permissive-)
endif()

# ---- 测试：光学核心 C++ 路径（无需 GPU） ----
if(LG_BUILD_TESTS)
    add_executable(lg_optics_test tests/optics_test.cpp)
    target_include_directories(lg_optics_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders")
    target_compile_options(lg_optics_test PRIVATE /utf-8)
    # 性质测试：修过的 bug 与隐含不变式，对随机输入断言（纯 CPU）。
    add_executable(lg_property_test tests/property_test.cpp)
    target_include_directories(lg_property_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders" "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_options(lg_property_test PRIVATE /utf-8)
    # 独立底层：WARP 离屏渲染，读回像素断言（无窗口、无 LUMEN）。
    add_executable(lg_runtime_test tests/runtime_test.cpp)
    target_link_libraries(lg_runtime_test PRIVATE lg_runtime d3d11 dxgi)
    target_include_directories(lg_runtime_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(lg_runtime_test PRIVATE "LG_TEST_FONT_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/examples/gallery/fonts\"")
    target_compile_options(lg_runtime_test PRIVATE /utf-8 /W4 /permissive-)
endif()
