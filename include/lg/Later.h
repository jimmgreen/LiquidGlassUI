// lg/Later.h —— 延时回到 UI 线程运行。
//   Window::SetTimeout 走 WM_TIMER：动画帧循环一直在跑时（比如转圈中）WM_TIMER 会被饿死、迟迟不到。
//   这里改用后台线程睡眠后 Window::Post（投递消息优先于 WM_TIMER，不会被帧循环挡住）。
//   窗口须活到回调到期（gallery 的窗口活到进程结束）；控件侧自己用 weak_ptr 等守卫判断是否仍有效。
#pragma once
#include "Window.h"
#include <chrono>
#include <functional>
#include <thread>

namespace lg {

// W：lg::Window 或控件 WindowOf() 给的底层窗口（都有线程安全的 Post）。
template <class W>
inline void Later(W& window, float seconds, std::function<void()> fn) {
    if (App::Hosted()) {
        // 宿主的消息循环会派发窗口定时器。关闭窗口时原生定时器和回调一起失效。
        window.SetTimeout(seconds, std::move(fn));
        return;
    }
    W* w = &window;
    std::thread([w, seconds, fn = std::move(fn)]() mutable {
        std::this_thread::sleep_for(std::chrono::duration<float>(seconds));
        w->Post(std::move(fn));
    }).detach();
}

}  // namespace lg
