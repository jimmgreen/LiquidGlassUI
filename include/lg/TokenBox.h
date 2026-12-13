// lg/TokenBox.h —— 折行标签编辑框。回填、调整上限不发 OnChange。
#pragma once
#include "Chip.h"
#include "Input.h"

namespace lg {

class TokenBox : public WrapPanel {
public:
    explicit TokenBox(std::wstring_view placeholder = L"Add a tag");
    TokenBox(const TokenBox&) = delete;
    TokenBox& operator=(const TokenBox&) = delete;
    TokenBox& Tokens(std::vector<std::wstring> tokens);
    const std::vector<std::wstring>& Tokens() const noexcept { return tokens_; }
    TokenBox& MaxTokens(size_t count);
    TokenBox& Separators(std::wstring_view chars) { separators_ = chars; return *this; }
    TokenBox& Width(float width);
    TokenBox& OnChange(std::function<void(const std::vector<std::wstring>&)> fn) {
        changed_ = std::move(fn);
        return *this;
    }
    TokenBox& Focus();
    Input& Editor();
    bool AddToken(std::wstring_view token);
    bool RemoveToken(size_t index);
    bool Commit();

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    bool OnAnimate(float dt) override;

private:
    class Field;
    bool Append(std::wstring_view token);
    void Changed();
    bool Split(bool commit_tail);
    std::vector<std::wstring> tokens_;
    std::wstring separators_ = L",;，；";
    size_t max_tokens_ = 0;   // 0 不限
    float width_ = 360.0f;
    Field* field_;
    std::function<void(const std::vector<std::wstring>&)> changed_;
};

}  // namespace lg
