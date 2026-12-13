// Gallery 的模拟任务由控件树计时，切页销毁时自然停止，不持有窗口或后台线程。
class ExportPreview final : public lg::ControlOf<ExportPreview> {
public:
    explicit ExportPreview(lg::BusyOverlay& overlay) : overlay_(&overlay) {}
    void Start(bool known) {
        if (!overlay_ || overlay_->IsOpen()) return;
        known_ = known;
        elapsed_ = 0.0f;
        overlay_->Message(known ? L"正在导出图纸" : L"正在识别图框")
            .Progress(known ? 0.0f : -1.0f).Show();
        Animate();
    }
private:
    void Draw(lg::Painter&, const lg::Theme&) override {}
    bool OnAnimate(float dt) override {
        if (!overlay_ || !overlay_->IsOpen()) return false;
        elapsed_ += dt;
        if (known_) overlay_->Progress(elapsed_ / 2.0f);
        if (elapsed_ < (known_ ? 2.35f : 1.6f)) return true;
        overlay_->Hide();
        GalleryToast(known_ ? L"示例图纸导出完成" : L"图框识别完成");
        return false;
    }
    lg::WeakRef<lg::BusyOverlay> overlay_;
    bool known_ = false;
    float elapsed_ = 0.0f;
};

void PageSurfaces(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& preferences = Ex(page, L"侧边抽屉", L"从任意一侧展开，按 Tab 切换焦点，按 Esc 返回。");
    auto& drawer = preferences.Add<Drawer>();
    auto& settings = drawer.Content();
    settings.Add<Label>(L"图层", TextRole::Overline).Tone(LabelTone::Secondary);
    auto& originals = settings.Add<Switch>(true, L"保留图层");
    originals.Description(L"沿用图纸中的图层名称。");
    settings.Add<Switch>(false, L"包含批注").Description(L"输出审阅时添加的批注。");
    settings.Add<Divider>().Margin(0.0f, 6.0f);
    settings.Add<Label>(L"图纸目录", TextRole::Overline).Tone(LabelTone::Secondary);
    settings.Add<Slider>(2.0f, 8.0f, 4.0f).Step(1.0f).Label(L"每行图纸数");
    settings.Add<Checkbox>(L"显示文件名", true);
    drawer.Actions().Add<Button>(L"完成", GlassSize::Large).Tint(tokens::kAccent)
        .OnClick([&drawer] { drawer.Close(); }).Grow();
    drawer.Title(L"出图选项").InitialFocus(originals);
    auto& sides = preferences.Add<Row>();
    sides.Spacing(12.0f);
    sides.Add<Button>(L"从左侧打开", GlassSize::Large).Icon(Icon::ArrowLeft02, false)
        .OnClick([&drawer] { drawer.Side(DrawerSide::Left).Open(); });
    sides.Add<Button>(L"从右侧打开", GlassSize::Large).Icon(Icon::ArrowRight02)
        .OnClick([&drawer] { drawer.Side(DrawerSide::Right).Open(); });

    auto& form = Ex(page, L"表单对话框", L"不填名称直接创建，检查对话框中的校验和焦点。");
    auto& dialog = form.Add<ContentDialog>();
    auto& open = form.Add<Button>(L"新建图纸集", GlassSize::Large);
    auto& body = dialog.Content();
    auto& name = body.Add<Input>(L"图纸集名称", InputSize::Large);
    auto& warning = body.Add<Label>(L"请填写图纸集名称。", TextRole::CaptionStrong);
    warning.Tone(LabelTone::Danger).Visible(false);
    auto& share = body.Add<Checkbox>(L"与项目组共享");
    name.OnSubmit([&dialog] { dialog.Confirm(); });
    name.OnTextChanged([&warning](std::wstring_view) { warning.Visible(false); });
    dialog.Title(L"新建图纸集").Description(L"将同一项目的图纸归到一起。")
        .Actions(L"取消", L"创建").InitialFocus(name)
        .Validate([&name, &warning] {
            if (name.Text().find_first_not_of(L" \r\n\t") != std::wstring::npos) return true;
            warning.Visible(true);
            name.Shake();
            name.Focus();
            return false;
        }).OnClosed([&name, &share](bool accepted) {
            if (accepted) GalleryToast((share.Checked() ? L"已共享图纸集  ·  " : L"已创建图纸集  ·  ") + name.Text());
        });
    open.Icon(Icon::Plus, false).OnClick([&name, &warning, &share, &dialog] {
        name.Text(L"");
        warning.Visible(false);
        share.Checked(false);
        dialog.Open();
    });

    auto& feedback = Ex(page, L"任务进度", L"模拟图框识别和导出，任务结束后自动回到当前页面。");
    auto& busy = feedback.Add<BusyOverlay>();
    auto& preview = feedback.Add<ExportPreview>(busy);
    auto& tasks = feedback.Add<Row>();
    tasks.Spacing(12.0f);
    tasks.Add<Button>(L"识别图框", GlassSize::Large).Icon(Icon::Folder01, false)
        .OnClick([&preview] { preview.Start(false); });
    tasks.Add<Button>(L"模拟导出", GlassSize::Large).Icon(Icon::Download01, false)
        .OnClick([&preview] { preview.Start(true); });
}
