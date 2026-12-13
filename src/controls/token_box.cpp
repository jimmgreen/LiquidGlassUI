#include "lg/TokenBox.h"
#include <algorithm>

namespace lg {

class TokenBox::Field final : public Input {
public:
    explicit Field(TokenBox& owner) : owner_(owner) {
        SizeClass(InputSize::Small).Width(132.0f).Clearable(false);
    }
private:
    bool OnChar(wchar_t ch) override {
        if (Composing()) return false;
        if (!ReadOnly() && owner_.separators_.find(ch) != std::wstring::npos) {
            owner_.Commit();
            return true;
        }
        return Input::OnChar(ch);
    }
    bool OnKey(uint32_t vk) override {
        if (Composing()) return false;
        if (!ReadOnly()) {
            if (vk == 13) { owner_.Commit(); return true; }
            if (vk == 8 && Text().empty() && !owner_.tokens_.empty())
                return owner_.RemoveToken(owner_.tokens_.size() - 1);
        }
        return Input::OnKey(vk);
    }
    TokenBox& owner_;
};

TokenBox::TokenBox(std::wstring_view placeholder) {
    Gap(4.0f, 6.0f);
    field_ = &Add<Field>(*this);
    field_->Placeholder(placeholder);
    // 粘贴、拖放和 IME 提交可能包含分隔符，等 TextBox 通知完其他订阅者再切分。
    field_->OnTextChanged([this](std::wstring_view s) {
        if (s.find_first_of(separators_) != std::wstring_view::npos) Animate();
    });
}
TokenBox& TokenBox::Focus() { field_->Focus(); return *this; }
Input& TokenBox::Editor() { return *field_; }
TokenBox& TokenBox::Width(float width) {
    width_ = std::max(48.0f, width);
    Relayout();
    return *this;
}
lg::Size TokenBox::Measure(lg::Size available, const lg::Theme& theme) {
    available.w = rt::Bounded(available.w) ? std::min(width_, available.w) : width_;
    return {available.w, WrapPanel::Measure(available, theme).h};
}

TokenBox& TokenBox::Tokens(std::vector<std::wstring> tokens) {
    while (ChildCount() > 1) Remove(Child(ChildCount() - 2));
    tokens_.clear();
    field_->Text(L"");
    for (const auto& t : tokens) Append(t);
    return *this;
}
TokenBox& TokenBox::MaxTokens(size_t count) {
    max_tokens_ = count;
    if (count && tokens_.size() > count) {
        tokens_.resize(count);
        Tokens(tokens_);
    }
    return *this;
}

bool TokenBox::Append(std::wstring_view token) {
    if (max_tokens_ && tokens_.size() >= max_tokens_) return false;
    constexpr auto spaces = L" \t\n\r　";
    const auto begin = token.find_first_not_of(spaces);
    if (begin == std::wstring_view::npos) return false;
    token = token.substr(begin, token.find_last_not_of(spaces) - begin + 1);
    if (std::find(tokens_.begin(), tokens_.end(), token) != tokens_.end()) return false;
    auto& chip = Add<Chip>(token);
    // 保留同一个输入框及其焦点、撤销栈与 IME，将新标签排在它前面。
    std::iter_swap(children_.end() - 1, children_.end() - 2);
    tokens_.emplace_back(token);
    chip.SizeClass(GlassSize::Small).Removable().OnRemove([this, value = tokens_.back()] {
        const auto pos = std::find(tokens_.begin(), tokens_.end(), value);
        if (pos == tokens_.end()) return;
        tokens_.erase(pos);
        // Chip 在自身动画回调里通知移除，下一帧再销毁并通知订阅者。
        Animate();
    });
    return true;
}

bool TokenBox::OnAnimate(float dt) {
    const bool moving = WrapPanel::OnAnimate(dt);
    bool removed = false;
    for (size_t i = ChildCount(); i > 1; --i) {
        if (!Child(i - 2).Visible()) {
            Remove(Child(i - 2));
            removed = true;
        }
    }
    if (removed) {
        Focus();
        Changed();
    } else if (!field_->Composing() && field_->Text().find_first_of(separators_) != std::wstring::npos) {
        Split(false);
    }
    return moving;
}

void TokenBox::Changed() { if (changed_) changed_(tokens_); }
bool TokenBox::AddToken(std::wstring_view token) {
    if (!Append(token)) return false;
    Changed();
    return true;
}
bool TokenBox::RemoveToken(size_t index) {
    if (index >= tokens_.size()) return false;
    size_t child = 0;
    for (size_t i = 0; i < ChildCount() - 1; ++i) {
        if (Child(i).Visible() && child++ == index) {
            Remove(Child(i));
            tokens_.erase(tokens_.begin() + index);
            Changed();
            return true;
        }
    }
    return false;
}
bool TokenBox::Split(bool commit_tail) {
    // 粘贴可一次带入多个标签。达到上限后把剩余部分留在草稿中。
    const std::wstring text = field_->Text();
    size_t start = 0;
    const size_t before = tokens_.size();
    while (start < text.size()) {
        const size_t end = text.find_first_of(separators_, start);
        if (end == std::wstring::npos && !commit_tail) break;
        if (max_tokens_ && tokens_.size() >= max_tokens_) {
            field_->Shake();
            break;
        }
        Append(std::wstring_view(text).substr(start, end - start));
        start = end == std::wstring::npos ? text.size() : end + 1;
    }
    if (start) field_->Text(std::wstring_view(text).substr(start));
    if (before == tokens_.size()) return false;
    Changed();
    return true;
}
bool TokenBox::Commit() {
    return !field_->Composing() && Split(true);
}

}  // namespace lg
