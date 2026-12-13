#include "lg/Form.h"

namespace lg {

bool Form::ValidateAll() {
    // 只检查当前可用的字段。允许 Row/Grid 组合多列，也允许校验回调移除字段。
    std::vector<std::unique_ptr<WeakRef<FormField>>> fields;
    const auto collect = [&](auto& visit, Panel& root) -> void {
        for (size_t i = 0; i < root.ChildCount(); ++i) {
            auto& child = root.Child(i);
            if (!child.Visible() || !child.Enabled()) continue;
            if (auto* field = dynamic_cast<FormField*>(&child))
                fields.push_back(std::make_unique<WeakRef<FormField>>(field));
            else if (auto* panel = child.AsPanel()) visit(visit, *panel);
        }
    };
    collect(collect, *this);
    bool ok = true;
    for (const auto& f : fields) if (*f && !(*f)->Validate()) ok = false;
    return ok;
}

} // namespace lg
