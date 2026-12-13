// 离屏树直接驱动真实焦点、键盘、鼠标及动画。
#pragma once
#include <lg/runtime/Tree.h>
#include <lg/Drawer.h>
#include <lg/BusyOverlay.h>
#include <lg/ContentDialog.h>

void TestSurfaces() {
    lg::rt::Tree tree;
    auto& host = tree.EmplaceRoot<lg::GlassHost>();
    tree.SetClientSize({760.0f, 540.0f});
    int behind = 0, closed = 0;
    auto& trigger = host.Add<lg::Button>(L"Open").OnClick([&] { ++behind; });
    auto& drawer = host.Add<lg::Drawer>();
    auto& first = drawer.Content().Add<lg::Button>(L"First");
    int pressed = 0;
    auto& last = drawer.Content().Add<lg::Button>(L"Last").OnClick([&] { ++pressed; });
    drawer.Title(L"Options").Width(330.0f).InitialFocus(first).OnClosed([&] { ++closed; });
    auto& busy = host.Add<lg::BusyOverlay>();
    auto& dialog = host.Add<lg::ContentDialog>();
    auto& name = dialog.Content().Add<lg::Input>(L"Name");
    int accepted = 0, cancelled = 0;
    dialog.Title(L"Create").InitialFocus(name)
        .Validate([&] { return !name.Text().empty(); })
        .OnClosed([&](bool ok) { ok ? ++accepted : ++cancelled; });
    name.OnSubmit([&] { dialog.Confirm(); });
    auto settle = [&] {
        tree.Layout();
        for (int i = 0; i < 240 && tree.Animating(); ++i) tree.Tick(1.0f / 60.0f);
        tree.Layout();
    };
    auto click = [&](lg::Point p) {
        tree.MouseDown(p, lg::rt::kMouseLeft, lg::rt::kMouseLeft);
        tree.MouseUp(p, 0, lg::rt::kMouseLeft);
    };
    settle();
    CHECK(tree.FocusOrder().size() == 1);
    trigger.Focus();
    drawer.Open();
    drawer.Open();
    settle();
    CHECK(!tree.Animating());
    CHECK(tree.Focused() == &first);
    CHECK(drawer.PaneBounds().Right() == 748.0f);
    CHECK(tree.KeyDown(0x09));
    CHECK(tree.Focused() == &last);
    CHECK(tree.KeyDown(0x09));
    CHECK(tree.Focused() != &trigger);
    CHECK(tree.KeyDown(0x09, true));
    CHECK(tree.Focused() == &last);
    const auto box = last.AbsoluteBounds();
    click({box.x + box.w * 0.5f, box.y + box.h * 0.5f});
    CHECK(pressed == 1);
    busy.Message(L"Saving").Progress(2.0f).Show();
    settle();
    CHECK(busy.Progress() == 1.0f);
    CHECK(!tree.Animating());
    CHECK(tree.KeyDown(0x1b));
    CHECK(tree.KeyDown(0x09));
    CHECK(tree.Wheel({30.0f, 20.0f}, -1.0f));
    trigger.Focus();
    CHECK(tree.Focused() != &trigger);
    click({30.0f, 20.0f});
    CHECK(busy.IsOpen() && behind == 0);
    busy.Hide();
    CHECK(tree.Focused() == &last);
    CHECK(tree.KeyDown(0x1b));
    CHECK(!drawer.IsOpen() && tree.Focused() == &trigger && closed == 1);
    drawer.Side(lg::DrawerSide::Left).Open();
    settle();
    CHECK(drawer.PaneBounds().x == 12.0f);
    click({660.0f, 20.0f});
    CHECK(!drawer.IsOpen() && closed == 2 && behind == 0);
    for (int i = 0; i < 18; ++i) drawer.Content().Add<lg::Button>(L"Row");
    auto& save = drawer.Actions().Add<lg::Button>(L"Apply").OnClick([&] { drawer.Close(); });
    save.Grow();
    drawer.Open();
    settle();
    const auto actions = save.AbsoluteBounds();
    const auto start = first.AbsoluteBounds();
    CHECK(actions.y > start.y && actions.y + actions.h <= drawer.PaneBounds().Bottom());
    CHECK(tree.Wheel({start.x + 10, start.y + 10}, -1.0f));
    settle();
    CHECK(first.AbsoluteBounds().y < start.y && save.AbsoluteBounds().y == actions.y);
    click({actions.x + actions.w * 0.5f, actions.y + actions.h * 0.5f});
    CHECK(!drawer.IsOpen() && closed == 3);
    drawer.Open();
    settle();
    CHECK(first.AbsoluteBounds().y == start.y);
    drawer.Close();
    dialog.Open();
    CHECK(tree.Focused() == &name);
    CHECK(!dialog.Confirm() && dialog.IsOpen());
    CHECK(tree.Char(L'A'));
    CHECK(tree.KeyDown(0x0d));
    CHECK(!dialog.IsOpen() && accepted == 1 && cancelled == 0);
    CHECK(tree.Focused() == &trigger);
    dialog.Open();
    settle();
    const float formHeight = dialog.PaneBounds().h;
    CHECK(tree.KeyDown(0x1b));
    CHECK(!dialog.IsOpen() && accepted == 1 && cancelled == 1);
    dialog.ShowActions(false).Open();
    settle();
    CHECK(dialog.PaneBounds().h < formHeight && tree.FocusOrder().size() == 1);
    CHECK(tree.KeyDown(0x0d));
    CHECK(!dialog.IsOpen() && accepted == 1 && cancelled == 2);
    dialog.ShowActions(true).Open();
    settle();
    CHECK(dialog.PaneBounds().h == formHeight && tree.FocusOrder().size() == 3);
    dialog.Close();
    settle();
    trigger.Focus();
    const auto point = lg::Point{380, 270};
    const auto* before = tree.HitTest(point);
    const auto order = tree.FocusOrder();
    dialog.Instant();
    for (int i = 0; i < 10; ++i) {
        dialog.Preview(true);
        CHECK(dialog.IsPreviewing() && !dialog.IsOpen() && dialog.PaneBounds().Contains(point.x, point.y));
        CHECK(tree.ModalRoot() == nullptr && tree.Focused() == &trigger && tree.FocusOrder() == order);
        CHECK(tree.HitTest(point) == before);
        dialog.Preview(false);
        CHECK(!dialog.IsPreviewing() && dialog.PaneBounds().IsEmpty());
    }
    CHECK(accepted == 1 && cancelled == 3);
    dialog.Anchor(trigger).Preview(true);
    const auto anchored = dialog.PaneBounds();
    CHECK(anchored.y > trigger.AbsoluteBounds().Bottom() && anchored.Bottom() <= 540);
    dialog.Open();
    CHECK(dialog.PaneBounds().x == anchored.x && dialog.PaneBounds().y == anchored.y);
    dialog.Preview(false);
    CHECK(!dialog.IsPreviewing() && dialog.IsOpen() && tree.ModalRoot() == &dialog);
    CHECK(tree.Focused() == &name && tree.KeyDown(0x1b));
    CHECK(dialog.PaneBounds().IsEmpty() && tree.Focused() == &trigger && !tree.ModalRoot());
    busy.Progress(-1.0f).Show();
    host.Remove(trigger);
    busy.Hide();
    CHECK(tree.Focused() == nullptr);
    drawer.Open();
    host.Remove(drawer);
    settle();
    CHECK(tree.ModalRoot() == nullptr);
    CHECK(!tree.Animating());
    CHECK(tree.FocusOrder().empty());
}
