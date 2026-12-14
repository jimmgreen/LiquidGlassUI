// 将同一组控件放进实际的设置布局，验证标题、状态提示和右侧操作区的层级。
void PageWorkspace(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& frame = Ex(page, L"Plot preset", L"Clear the sheet name and press Save to see the error under the field.");
    auto& tabs = frame.Add<lg::TabControl>();
    tabs.MinSize({552, 0}).MaxSize({552, 0});
    auto& sheet = tabs.AddTab(L"Sheet", lg::Icon::Layers01);
    auto& options = tabs.AddTab(L"Output", lg::Icon::SlidersHorizontal);
    auto& history = tabs.AddTab(L"History", lg::Icon::Clock01);
    auto& card = sheet.Add<lg::Card>();
    card.Radius(24).Coverage(0.52f).Spacing(18).Padding(24, 21);
    auto& form = card.Add<lg::Form>();
    auto& name = form.Field(L"Sheet name").Required().Help(L"Shown in the title bar and the plot queue.");
    auto& title = name.Add<lg::Input>(L"Enter a sheet name");
    title.StartIcon(lg::Icon::FileEdit).Text(L"A01   Ground floor plan");
    name.Validator([&title] {
        return title.Text().find_first_not_of(L" \t") == std::wstring::npos ? L"Enter a sheet name first." : L"";
    });
    title.OnTextChanged([&name](std::wstring_view) { name.Error(L""); });
    auto& row = form.Add<Row>();
    row.Spacing(16);
    auto& scale = row.Add<FormField>(L"Scale");
    scale.Grow();
    scale.Add<lg::NumberBox>(1, 5000, 10, 0).Start(L"1 :").Value(100);
    auto& media = row.Add<FormField>(L"Paper");
    media.Grow();
    media.Add<lg::Select>().SizeClass(GlassSize::Medium).Option(L"a1", L"A1  ·  841 × 594").Option(L"a2", L"A2  ·  594 × 420")
        .Option(L"a3", L"A3  ·  420 × 297").Value(L"a2");
    auto& footer = card.Add<Row>();
    footer.AlignCross(CrossAlign::Center).Spacing(12);
    footer.Add<lg::Label>(L"Current sheet", TextRole::Caption).Tone(LabelTone::Secondary).Grow();
    footer.Add<lg::Button>(L"Save preset", GlassSize::Small).Icon(lg::Icon::Check, false).Tint(tokens::kAccent)
        .OnClick([&form, &title] {
            if (form.ValidateAll()) GalleryToast(L"Saved  ·  " + title.Text());
            else title.Focus();
        });

    options.Spacing(12);
    auto& layers = options.Add<SettingsCard>(L"Include layers", lg::Icon::Layers01);
    layers.Description(L"Keep the original layer names in the PDF.");
    layers.Actions().Add<lg::Switch>(true).AccessibleName(L"Include layers");
    auto& notes = options.Add<SettingsCard>(L"Review notes", lg::Icon::FileEdit);
    notes.Description(L"Show notes attached to the sheet.");
    notes.Actions().Add<lg::Switch>(false).AccessibleName(L"Review notes");
    auto& targets = options.Add<lg::Card>();
    targets.Radius(22).Spacing(10);
    targets.Add<lg::Label>(L"Save to", TextRole::BodyStrong);
    RadioSelection destination;
    targets.Add<lg::RadioButton>(destination, L"Same folder as the sheet").Checked();
    auto& target = targets.Add<Row>();
    target.AlignCross(CrossAlign::Center).Spacing(10);
    auto& folder = target.Add<lg::RadioButton>(destination, L"Custom folder");
    auto& path = target.Add<lg::Input>(L"Folder path", InputSize::Small);
    path.StartIcon(lg::Icon::Folder01).Grow();
    path.OnFocused([&folder](bool focus) { if (focus) folder.Checked(); });

    history.Add<lg::Card>().Add<lg::EmptyState>(lg::Icon::Archive, L"No plots yet",
        L"Finished plots will show up here.").Action(L"Back to sheet", [&tabs] { tabs.Select(0); });

    auto& preview = Ex(page, L"Image preview", L"Rounded crop keeps the image colours; the card edge refracts like glass.");
    auto& tile = preview.Add<lg::Card>();
    tile.MinSize({552, 0}).MaxSize({552, 0});
    auto& line = tile.Add<Row>();
    line.Spacing(16).AlignCross(CrossAlign::Center);
    line.Add<lg::ImageView>(lg::IconImage::FromIcoResource(2)).CornerRadius(16).MinSize({72, 72}).MaxSize({72, 72});
    auto& meta = line.Add<Column>();
    meta.Spacing(4).Grow();
    meta.Add<lg::Label>(L"Liquid Glass", TextRole::BodyStrong);
    meta.Add<lg::Label>(L"App icon  ·  multi-resolution", TextRole::Caption).Tone(LabelTone::Secondary);
}

void PageCollections(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& section = Ex(page, L"Commands", L"Click a group to fold it; pick a command with the arrow keys and Enter.");
    auto& card = section.Add<lg::Card>();
    card.MinSize({552, 344}).MaxSize({552, 344});
    auto& list = card.Add<lg::List>();
    list.Grow();
    list.Groups({
        {L"edit", L"Editing", {{lg::Icon::Pencil, L"Edit text", {}, L"ED"},
            {lg::Icon::Layers01, L"Layer settings", {}, L"LA"}, {lg::Icon::Search01, L"Find and replace", {}, L"FIND"}}},
        {L"print", L"Plot", {{lg::Icon::LayoutGrid, L"Page setup", {}, L"PAGESETUP"},
            {lg::Icon::Pdf02, L"Export PDF", {}, L"PDF"}}}
    }).ActivateOnClick().Select(2).OnActivate([&list](int i) { GalleryToast(list.Item(i).title); });
    auto& files = Ex(page, L"Sheet folder", L"Renaming keeps the selection and the expanded folders.");
    auto& box = files.Add<lg::Card>();
    box.MinSize({552, 220}).MaxSize({552, 220});
    auto& tree = box.Add<lg::Tree>();
    tree.Grow();
    const lg::TreeItem items[] = {
        {-1, L"Sheet set", L"2 sheets", lg::Icon::Folder01, true},
        {0, L"Site plan", L"A01", lg::Icon::FileEdit}, {0, L"Roof plan", L"A02", lg::Icon::FileEdit}
    };
    tree.SetItems(items);
    tree.Select(1);
    box.Add<lg::Button>(L"Rename sheet", GlassSize::Small).OnClick([&tree] {
        tree.UpdateItem(1, tree.Title(1) == L"Site plan" ? L"Site plan  ·  revised" : L"Site plan", L"A01");
    });
}
