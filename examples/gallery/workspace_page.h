// 将同一组控件放进实际的设置布局，验证标题、状态提示和右侧操作区的层级。
void PageWorkspace(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& frame = Ex(page, L"出图预设", L"清空图名后点保存，可查看字段下方的错误提示。");
    auto& tabs = frame.Add<lg::TabControl>();
    tabs.MinSize({552, 0}).MaxSize({552, 0});
    auto& sheet = tabs.AddTab(L"图纸", lg::Icon::Layers01);
    auto& options = tabs.AddTab(L"输出选项", lg::Icon::SlidersHorizontal);
    auto& history = tabs.AddTab(L"历史记录", lg::Icon::Clock01);
    auto& card = sheet.Add<lg::Card>();
    card.Radius(24).Coverage(0.52f).Spacing(18).Padding(24, 21);
    auto& form = card.Add<lg::Form>();
    auto& name = form.Field(L"图纸名称").Required().Help(L"此名称将显示在标题栏和出图队列中。");
    auto& title = name.Add<lg::Input>(L"输入图纸名称");
    title.StartIcon(lg::Icon::FileEdit).Text(L"A01   首层平面图");
    name.Validator([&title] {
        return title.Text().find_first_not_of(L" \t") == std::wstring::npos ? L"请先填写图纸名称。" : L"";
    });
    title.OnTextChanged([&name](std::wstring_view) { name.Error(L""); });
    auto& row = form.Add<Row>();
    row.Spacing(16);
    auto& scale = row.Add<FormField>(L"比例");
    scale.Grow();
    scale.Add<lg::NumberBox>(1, 5000, 10, 0).Start(L"1 :").Value(100);
    auto& media = row.Add<FormField>(L"图幅");
    media.Grow();
    media.Add<lg::Select>().SizeClass(GlassSize::Medium).Option(L"a1", L"A1  ·  841 × 594").Option(L"a2", L"A2  ·  594 × 420")
        .Option(L"a3", L"A3  ·  420 × 297").Value(L"a2");
    auto& footer = card.Add<Row>();
    footer.AlignCross(CrossAlign::Center).Spacing(12);
    footer.Add<lg::Label>(L"当前图纸", TextRole::Caption).Tone(LabelTone::Secondary).Grow();
    footer.Add<lg::Button>(L"保存预设", GlassSize::Small).Icon(lg::Icon::Check, false).Tint(tokens::kAccent)
        .OnClick([&form, &title] {
            if (form.ValidateAll()) GalleryToast(L"已保存  ·  " + title.Text());
            else title.Focus();
        });

    options.Spacing(12);
    auto& layers = options.Add<SettingsCard>(L"包含图层", lg::Icon::Layers01);
    layers.Description(L"PDF 中保留原图层名称。");
    layers.Actions().Add<lg::Switch>(true).AccessibleName(L"包含图层");
    auto& notes = options.Add<SettingsCard>(L"审阅批注", lg::Icon::FileEdit);
    notes.Description(L"显示与图纸关联的批注。");
    notes.Actions().Add<lg::Switch>(false).AccessibleName(L"审阅批注");
    auto& targets = options.Add<lg::Card>();
    targets.Radius(22).Spacing(10);
    targets.Add<lg::Label>(L"输出位置", TextRole::BodyStrong);
    RadioSelection destination;
    targets.Add<lg::RadioButton>(destination, L"与图纸同目录").Checked();
    auto& target = targets.Add<Row>();
    target.AlignCross(CrossAlign::Center).Spacing(10);
    auto& folder = target.Add<lg::RadioButton>(destination, L"指定目录");
    auto& path = target.Add<lg::Input>(L"输入文件夹路径", InputSize::Small);
    path.StartIcon(lg::Icon::Folder01).Grow();
    path.OnFocused([&folder](bool focus) { if (focus) folder.Checked(); });

    history.Add<lg::Card>().Add<lg::EmptyState>(lg::Icon::Archive, L"还没有出图记录",
        L"完成出图后，可在此查看历史记录。").Action(L"返回图纸", [&tabs] { tabs.Select(0); });

    auto& preview = Ex(page, L"图片预览", L"圆角裁切保留图片原色，卡片边缘呈现玻璃折射。");
    auto& tile = preview.Add<lg::Card>();
    tile.MinSize({552, 0}).MaxSize({552, 0});
    auto& line = tile.Add<Row>();
    line.Spacing(16).AlignCross(CrossAlign::Center);
    line.Add<lg::ImageView>(lg::IconImage::FromIcoResource(2)).CornerRadius(16).MinSize({72, 72}).MaxSize({72, 72});
    auto& meta = line.Add<Column>();
    meta.Spacing(4).Grow();
    meta.Add<lg::Label>(L"Liquid Glass", TextRole::BodyStrong);
    meta.Add<lg::Label>(L"应用图标  ·  多分辨率", TextRole::Caption).Tone(LabelTone::Secondary);
}

void PageCollections(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& section = Ex(page, L"命令列表", L"点击组名折叠或展开，用方向键和回车选择命令。");
    auto& card = section.Add<lg::Card>();
    card.MinSize({552, 344}).MaxSize({552, 344});
    auto& list = card.Add<lg::List>();
    list.Grow();
    list.Groups({
        {L"edit", L"图纸编辑", {{lg::Icon::Pencil, L"文字编辑", {}, L"ED"},
            {lg::Icon::Layers01, L"图层设置", {}, L"LA"}, {lg::Icon::Search01, L"查找与替换", {}, L"FIND"}}},
        {L"print", L"出图", {{lg::Icon::LayoutGrid, L"页面设置", {}, L"PAGESETUP"},
            {lg::Icon::Pdf02, L"导出 PDF", {}, L"PDF"}}}
    }).ActivateOnClick().Select(2).OnActivate([&list](int i) { GalleryToast(list.Item(i).title); });
    auto& files = Ex(page, L"图纸目录", L"重命名时保留当前选择和目录展开状态。");
    auto& box = files.Add<lg::Card>();
    box.MinSize({552, 220}).MaxSize({552, 220});
    auto& tree = box.Add<lg::Tree>();
    tree.Grow();
    const lg::TreeItem items[] = {
        {-1, L"图纸集", L"2 张图纸", lg::Icon::Folder01, true},
        {0, L"总平面图", L"A01", lg::Icon::FileEdit}, {0, L"屋顶平面图", L"A02", lg::Icon::FileEdit}
    };
    tree.SetItems(items);
    tree.Select(1);
    box.Add<lg::Button>(L"重命名图纸", GlassSize::Small).OnClick([&tree] {
        tree.UpdateItem(1, tree.Title(1) == L"总平面图" ? L"总平面图  ·  已修订" : L"总平面图", L"A01");
    });
}
