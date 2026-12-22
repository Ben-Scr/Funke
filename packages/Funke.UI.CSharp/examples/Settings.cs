using Funke;
using Funke.UI.Widgets;

public sealed class Settings : EntityScript
{
    private sealed class Menu : WidgetView
    {
        private readonly State<float> volume;
        private readonly State<bool> muted;

        public Menu() : base(WidgetCanvas.Mount())
        {
            volume = CreateState(.65f);
            muted = CreateState(false);
        }

        protected override void Build(WidgetTree widgets)
        {
            widgets
                .Add(new(1, Kind.Stack) { Options = Options.SafeArea })
                .Add(new(2, Kind.Column, 1) { Width = 380, Height = Size.Fit, AlignX = .5f, AlignY = .5f,
                    Background = 0x18202dff, Padding = 28, Gap = 16 })
                .Add(new(3, Kind.Text, 2) { Height = 44, FontSize = 28 }, "Audio")
                .Add(new(4, Kind.Text, 2) { Height = 28 }, muted.Value ? "Muted" : $"Volume {volume.Value:P0}")
                .Add(new(5, Kind.Slider, 2) { Height = 24, Value = volume.Value,
                    Options = muted.Value ? Options.Disabled : Options.None })
                .Add(new(6, Kind.Button, 2) { Height = 44 }, muted.Value ? "Unmute" : "Mute")
                .Add(new(7, Kind.Button, 2) { Height = 44 }, "Reset");
        }

        protected override void OnEvent(WidgetEvent input)
        {
            if (input.Id == 5 && input.Type == EventType.Change) volume.Value = input.Value;
            if (input.Id == 6 && input.Type == EventType.Click) muted.Value = !muted.Value;
            if (input.Id == 7 && input.Type == EventType.Click)
            {
                volume.Value = .65f;
                muted.Value = false;
            }
        }
    }

    private Menu? menu;
    public override void OnStart() { menu = new Menu(); menu.Update(); }
    public override void OnUpdate() => menu?.Update();
    public override void OnDestroy() => menu?.Dispose();
}
