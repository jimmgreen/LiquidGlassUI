#pragma once
#include <lg/ComboBox.h>
#include <lg/NumberBox.h>
#include <lg/Select.h>
#include <lg/TokenBox.h>
#include <lg/runtime/Tree.h>

inline void TestEditors() {
    using lg::rt::Tree;
    {
        Tree tree;
        struct NumberProbe : lg::NumberBox {
            using NumberBox::NumberBox;
            using TextBox::OnImeCompose;
            using TextBox::OnImeEnd;
        };
        auto& n = tree.EmplaceRoot<NumberProbe>(-8.0, 20.0);
        tree.SetClientSize({200, 40});
        int changes = 0, submits = 0;
        n.Value(4).AutoCorrect(false).CommitOnBlur(false).ShowStepper(false)
            .OnValue([&](double) { ++changes; });
        n.OnSubmit([&] { ++submits; });
        n.Focus();
        n.OnImeCompose(L"ni", 2, std::string(2, '\0'));
        CHECK(n.Composing() && !n.Commit());
        tree.KeyDown(13);
        CHECK(n.Composing() && submits == 0);
        n.OnImeEnd();
        double v = 0;
        for (auto text : {L"", L"-", L"3.", L"3.5", L"2e1", L"NaN", L" 7", L"20x", L"21", L"-9"}) {
            n.Text(text);
            CHECK(!n.TryValue(v));
            CHECK(tree.KeyDown(13));
            CHECK(n.Value() == 4 && n.Text() == text);
        }
        CHECK(changes == 0 && submits == 0);
        n.Text(L"12");
        n.Blur();
        CHECK(n.Value() == 4 && n.TryValue(v) && v == 12);
        n.Focus();
        CHECK(tree.KeyDown(13));
        CHECK(n.Value() == 12 && changes == 1 && submits == 1);
        n.AutoCorrect(true).Text(L"56");
        CHECK(n.Commit() && n.Value() == 20);
        n.Number(-1, 1, 0.25, 2).Text(L"-0.25");
        CHECK(n.Commit() && n.Value() == -0.25);
    }
    {
        Tree tree;
        tree.SetClientSize({320, 400});
        auto& host = tree.EmplaceRoot<lg::GlassHost>();
        auto& box = host.Add<lg::ComboBox>();
        int changed = 0;
        box.History({L"Echo", L"Echo"}).Options({L"Echo", L"Alpha", L"Alpha two", L"Beta"})
           .Value(L"Beta").MaxVisibleRows(2).OnValueChange([&](const auto&) { ++changed; });
        tree.Layout();
        box.Focus();
        box.Editor().SelectAll();
        CHECK(tree.Char(L'a'));
        CHECK(tree.Char(L'l'));
        CHECK(box.IsOpen() && box.Text() == L"al");
        CHECK(tree.KeyDown(35));
        CHECK(tree.KeyDown(13));
        CHECK(box.Value() == L"Alpha two" && changed == 1 && !box.IsOpen());
        CHECK(tree.Char(L'z'));
        CHECK(tree.KeyDown(27));
        CHECK(box.Text() == L"Alpha two" && changed == 1);
        box.Editable(false);
        CHECK(tree.KeyDown(40));
        CHECK(tree.KeyDown(36));
        CHECK(tree.KeyDown(13));
        CHECK(box.Value() == L"Echo" && changed == 2);
        box.Text(L"unknown");
        CHECK(!box.Commit() && box.Value() == L"Echo");
        box.Enabled(false);
        CHECK(!box.Editor().CanInteract() && !box.Editor().FocusVisible());
        CHECK(!tree.KeyDown(40) && !box.IsOpen());
        box.Enabled(true);
        CHECK(box.Editor().CanInteract());
        host.Visible(false);
        CHECK(!box.Editor().CanInteract());
        host.Visible(true);
        const auto at = box.Editor().AbsoluteBounds();
        tree.MouseDown({at.x + 12, at.y + 12}, 2, 2);
        tree.MouseUp({at.x + 12, at.y + 12}, 0, 2);
        CHECK(!box.IsOpen() && box.Value() == L"Echo");
        // 相同查询重复打开时复用候选。替换任一来源后必须按新的历史优先顺序重新去重。
        box.History({L"New", L"New"}).Options({L"New", L"Next", L"Next", L"Last"}).Value(L"New");
        box.Open();
        CHECK(box.IsOpen() && tree.KeyDown(27) && !box.IsOpen());
        box.Open();
        CHECK(tree.KeyDown(40) && tree.KeyDown(13) && box.Value() == L"Next");
        box.Options({L"Only"}).History({}).Value(L"");
        box.Open();
        CHECK(tree.KeyDown(35) && tree.KeyDown(13) && box.Value() == L"Only");
        box.Options({});
        box.Open();
        CHECK(!box.IsOpen());
    }
    {
        Tree tree;
        tree.SetClientSize({300, 340});
        auto& host = tree.EmplaceRoot<lg::GlassHost>();
        auto& s = host.Add<lg::Select>();
        s.SizeClass(lg::GlassSize::Small).Width(168).MaxVisibleRows(3);
        for (int i = 0; i < 2200; ++i) s.Option(std::to_wstring(i), std::to_wstring(i), i == 2199);
        tree.Layout();
        s.Focus();
        CHECK(s.AbsoluteBounds().h == 32);
        CHECK(tree.KeyDown(40));
        CHECK(tree.KeyDown(35));
        CHECK(tree.KeyDown(13));
        CHECK(s.Value() == L"2198");
        s.Value(L"0");
        CHECK(tree.KeyDown(40));
        const auto a = s.AbsoluteBounds();
        const lg::Point row{a.x + 28, a.Bottom() + 28};
        CHECK(tree.Wheel(row, -1));
        tree.MouseDown(row, 1, 1);
        tree.MouseUp(row, 0, 1);
        CHECK(s.Value() == L"2");
        const lg::Control& selected = s;
        CHECK(selected.AutomationValue() == L"2");
        s.Options({{L"2", L"改名"}, {L"3", L"下一项"}});
        CHECK(selected.AutomationValue() == L"改名");
        s.Placeholder(L"未选").Value(L"4");
        CHECK(selected.AutomationValue() == L"未选");
        s.Option(L"4", L"新增");
        CHECK(selected.AutomationValue() == L"新增");
        s.Value(L"");
        CHECK(selected.AutomationValue() == L"未选");
    }
    {
        Tree tree;
        tree.SetClientSize({210, 220});
        auto& t = tree.EmplaceRoot<lg::TokenBox>();
        int changed = 0;
        t.OnChange([&](const auto&) { ++changed; }).MaxTokens(3).Tokens({L" Blue ", L"Blue", L""});
        CHECK(t.Tokens().size() == 1 && changed == 0);
        t.Focus();
        CHECK(tree.Char(L'红'));
        CHECK(tree.Char(L'，'));
        CHECK(t.Tokens().size() == 2 && changed == 1 && t.Editor().Text().empty());
        t.Editor().Text(L"Mint");
        CHECK(tree.KeyDown(13));
        CHECK(t.Tokens().size() == 3 && changed == 2);
        tree.Layout();
        CHECK(t.Editor().AbsoluteBounds().y > t.Child(0).AbsoluteBounds().y);
        t.Editor().Text(L"Excess");
        CHECK(!t.Commit() && t.Editor().Text() == L"Excess");
        t.Editor().Text(L"");
        CHECK(tree.KeyDown(8));
        CHECK(t.Tokens().size() == 2 && changed == 3 && t.Editor().HasFocus());
        t.Tokens({L"One", L"Two", L"Three", L"Four"});
        CHECK(t.Tokens().size() == 3 && changed == 3);
        t.Child(0).Focus();
        CHECK(tree.KeyDown(46));
        for (int i = 0; i < 100; ++i) tree.Tick(0.016f);
        CHECK(t.Tokens().size() == 2 && t.Tokens().front() == L"Two" && changed == 4);
        CHECK(t.Editor().HasFocus() && t.ChildCount() == 3);
    }
}
