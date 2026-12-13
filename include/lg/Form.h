// lg/Form.h —— 显式验证表单，校验规则由调用者提供。
#pragma once
#include "FormField.h"

namespace lg {

class Form : public Column {
public:
    Form() { Spacing(16.0f); }
    FormField& Field(std::wstring_view title) { return Add<FormField>(title); }
    bool ValidateAll();
};

} // namespace lg
