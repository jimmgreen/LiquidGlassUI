// 运行时内部：嵌套窗口消息、UIA 与 OLE 回调都必须退栈后，插件才能卸载。
#pragma once
#include <atomic>
#include <optional>

namespace lg::rt::detail {
class NativeCallback {
public:
    NativeCallback() noexcept { count_.fetch_add(1, std::memory_order_relaxed); }
    NativeCallback(const NativeCallback&) = delete;
    NativeCallback& operator=(const NativeCallback&) = delete;
    ~NativeCallback() { count_.fetch_sub(1, std::memory_order_release); }
    static bool Active() noexcept { return count_.load(std::memory_order_acquire) != 0; }
private:
    static inline std::atomic<unsigned> count_{0};
};

// 只登记已实际使用的 UI 线程缓存。插件必须在 FreeLibrary 前释放图形设备，
// 不能等 CRT 在加载器锁中析构最后一支画刷时才等待图形驱动线程退出。
class CacheEntry {
public:
    static void ResetAll() noexcept {
        for (auto* p = head_; p; p = p->previous_) p->Reset();
    }
protected:
    CacheEntry() noexcept : previous_(head_) { head_ = this; }
    CacheEntry(const CacheEntry&) = delete;
    CacheEntry& operator=(const CacheEntry&) = delete;
    ~CacheEntry() = default;
private:
    virtual void Reset() noexcept = 0;
    static inline CacheEntry* head_ = nullptr;
    CacheEntry* previous_;
};

template<class T>
class UiCache final : private CacheEntry {
public:
    T& Get() { return value_ ? *value_ : value_.emplace(); }
private:
    void Reset() noexcept override { value_.reset(); }
    std::optional<T> value_;
};
}  // namespace lg::rt::detail
