// lg/ComboBox.h —— 可搜索的玻璃组合框。历史项排在候选项前，回填不发送事件。
#pragma once
#include "Input.h"
#include "Popup.h"

namespace lg {

class ComboBox : public ZStack {
public:
    explicit ComboBox(std::wstring_view placeholder = {});
    ComboBox(const ComboBox&) = delete;
    ComboBox& operator=(const ComboBox&) = delete;
    ComboBox& Editable(bool editable);
    bool Editable() const;
    ComboBox& Options(std::vector<std::wstring> options);
    ComboBox& History(std::vector<std::wstring> history);
    ComboBox& MaxVisibleRows(int rows);
    ComboBox& Width(float width);
    ComboBox& SizeClass(InputSize size);
    ComboBox& Placeholder(std::wstring_view text);
    ComboBox& Value(std::wstring_view value);
    const std::wstring& Value() const noexcept { return value_; }
    ComboBox& Text(std::wstring_view text);
    const std::wstring& Text() const;
    Input& Editor();
    ComboBox& Focus();
    ComboBox& OnValueChange(std::function<void(const std::wstring&)> fn) {
        changed_ = std::move(fn);
        return *this;
    }
    bool IsOpen() const;
    void Open();
    void Close();
    void Cancel();
    bool Commit();

private:
    class Field;
    class List;
    void Filter(std::wstring_view query, bool by_key);
    Field* field_;
    List* list_;
    std::vector<std::wstring> options_, history_;
    std::wstring value_;
    std::function<void(const std::wstring&)> changed_;
};

}  // namespace lg
