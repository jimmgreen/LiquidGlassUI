// Gallery 的模拟任务由控件树计时，切页销毁时自然停止，不持有窗口或后台线程。
class ExportPreview final : public lg::ControlOf<ExportPreview> {
public:
    explicit ExportPreview(lg::BusyOverlay& overlay) : overlay_(&overlay) {}
    void Start(bool known) {
        if (!overlay_ || overlay_->IsOpen()) return;
        known_ = known;
        elapsed_ = 0.0f;
        overlay_->Message(known ? L"Exporting sheets" : L"Finding title blocks")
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
        GalleryToast(known_ ? L"Sample sheets exported" : L"Title blocks found");
        return false;
    }
    lg::WeakRef<lg::BusyOverlay> overlay_;
    bool known_ = false;
    float elapsed_ = 0.0f;
};

void PageSurfaces(lg::Window&, lg::Column& page) {
    using namespace lg;
    auto& preferences = Ex(page, L"Side drawer", L"Opens from either side; Tab moves focus, Esc closes.");
    auto& drawer = preferences.Add<Drawer>();
    auto& settings = drawer.Content();
    settings.Add<Label>(L"Layers", TextRole::Overline).Tone(LabelTone::Secondary);
    auto& originals = settings.Add<Switch>(true, L"Keep layers");
    originals.Description(L"Use the layer names from the sheet.");
    settings.Add<Switch>(false, L"Include notes").Description(L"Export notes added during review.");
    settings.Add<Divider>().Margin(0.0f, 6.0f);
    settings.Add<Label>(L"Sheet folder", TextRole::Overline).Tone(LabelTone::Secondary);
    settings.Add<Slider>(2.0f, 8.0f, 4.0f).Step(1.0f).Label(L"Sheets per row");
    settings.Add<Checkbox>(L"Show file names", true);
    drawer.Actions().Add<Button>(L"Done", GlassSize::Large).Tint(tokens::kAccent)
        .OnClick([&drawer] { drawer.Close(); }).Grow();
    drawer.Title(L"Plot options").InitialFocus(originals);
    auto& sides = preferences.Add<Row>();
    sides.Spacing(12.0f);
    sides.Add<Button>(L"Open from left", GlassSize::Large).Icon(Icon::ArrowLeft02, false)
        .OnClick([&drawer] { drawer.Side(DrawerSide::Left).Open(); });
    sides.Add<Button>(L"Open from right", GlassSize::Large).Icon(Icon::ArrowRight02)
        .OnClick([&drawer] { drawer.Side(DrawerSide::Right).Open(); });

    auto& form = Ex(page, L"Form dialog", L"Create without a name to see the dialog's validation and focus.");
    auto& dialog = form.Add<ContentDialog>();
    auto& open = form.Add<Button>(L"New sheet set", GlassSize::Large);
    auto& body = dialog.Content();
    auto& name = body.Add<Input>(L"Sheet set name", InputSize::Large);
    auto& warning = body.Add<Label>(L"Enter a name for the sheet set.", TextRole::CaptionStrong);
    warning.Tone(LabelTone::Danger).Visible(false);
    auto& share = body.Add<Checkbox>(L"Share with the project team");
    name.OnSubmit([&dialog] { dialog.Confirm(); });
    name.OnTextChanged([&warning](std::wstring_view) { warning.Visible(false); });
    dialog.Title(L"New sheet set").Description(L"Keeps the sheets of one project together.")
        .Actions(L"Cancel", L"Create").InitialFocus(name)
        .Validate([&name, &warning] {
            if (name.Text().find_first_not_of(L" \r\n\t") != std::wstring::npos) return true;
            warning.Visible(true);
            name.Shake();
            name.Focus();
            return false;
        }).OnClosed([&name, &share](bool accepted) {
            if (accepted) GalleryToast((share.Checked() ? L"Shared sheet set  ·  " : L"Created sheet set  ·  ") + name.Text());
        });
    open.Icon(Icon::Plus, false).OnClick([&name, &warning, &share, &dialog] {
        name.Text(L"");
        warning.Visible(false);
        share.Checked(false);
        dialog.Open();
    });

    auto& feedback = Ex(page, L"Task progress", L"Simulated title-block search and export; the page comes back when the task ends.");
    auto& busy = feedback.Add<BusyOverlay>();
    auto& preview = feedback.Add<ExportPreview>(busy);
    auto& tasks = feedback.Add<Row>();
    tasks.Spacing(12.0f);
    tasks.Add<Button>(L"Find title blocks", GlassSize::Large).Icon(Icon::Folder01, false)
        .OnClick([&preview] { preview.Start(false); });
    tasks.Add<Button>(L"Simulate export", GlassSize::Large).Icon(Icon::Download01, false)
        .OnClick([&preview] { preview.Start(true); });
}
