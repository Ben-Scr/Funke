using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>One step of a <see cref="Wizard"/>.</summary>
public sealed class WizardStep(string title)
{
    public string Title { get; set; } = title;
    /// <summary>Small text under the title, such as "Optional".</summary>
    public string Subtitle { get; set; } = "";
    /// <summary>Adds the step's page under the content key it gets. Use keys of your own, outside the wizard's range.</summary>
    public ContentBuilder? Content { get; set; }
    /// <summary>Asked before leaving the step forward: null lets the user go on, a message keeps them here and shows it.</summary>
    public Func<string?>? Validate { get; set; }
    /// <summary>Your own data for the step.</summary>
    public object? Tag { get; set; }
}

/// <summary>
/// A multi-step flow, such as creating a character or checking out: a step indicator along the top (done steps carry a
/// tick, the current one is ringed in the accent color, later ones are gray, joined by lines that fill as the user
/// goes on), the current step's page, and Back and Next buttons; on the last step Next becomes Finish. Each step can
/// check its page before the user goes on (<see cref="WizardStep.Validate"/>) and show what is missing. Done steps in
/// the indicator are buttons back to them. Set <see cref="ShowContent"/> and <see cref="ShowButtons"/> to false for
/// the indicator alone (a stepper). Build it inside a WidgetView's Build, pass every event to HandleEvent and rebuild
/// when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 255</c>.
/// </summary>
public sealed class Wizard
{
    private const int k_MaxSteps = 16;
    private readonly ulong first;
    private readonly HashSet<int> done = [];
    private int current;
    private string error = "";

    public Wizard(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 256) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static w => ((Wizard)w).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the wizard's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The steps can be looked through with Back and Next and the indicator, but Finish is off and steps are not
    /// checked or marked done. The pages' own controls are yours to make read-only.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The user moved to another step: its index.</summary>
    public event Action<int>? StepChanged;
    /// <summary>Next on the last step passed its check.</summary>
    public event Action? Finished;
    /// <summary>The Cancel button was pressed (ShowCancel).</summary>
    public event Action? Cancelled;

    public List<WizardStep> Steps { get; } = [];
    private int StepCount => Math.Min(Steps.Count, k_MaxSteps);
    public int Current => Math.Min(current, Math.Max(0, StepCount - 1));
    public bool IsLast => Current >= StepCount - 1;
    /// <summary>The message the current step's check gave, or empty.</summary>
    public string Error => error;
    public bool IsDone(int step) => done.Contains(step);
    /// <summary>Steps already visited can be reached by tapping them in the indicator, also ahead of the current one.</summary>
    public bool AllowJumpToVisited { get; set; } = true;
    public bool ShowContent { get; set; } = true;
    public bool ShowButtons { get; set; } = true;
    public bool ShowCancel { get; set; }
    // Texts left null follow UiStrings, so they change with the language.
    public string BackText { get => backText ?? UiStrings.Get("common.back"); set => backText = value; }
    public string NextText { get => nextText ?? UiStrings.Get("common.next"); set => nextText = value; }
    public string FinishText { get => finishText ?? UiStrings.Get("wizard.finish"); set => finishText = value; }
    public string CancelText { get => cancelText ?? UiStrings.Get("common.cancel"); set => cancelText = value; }
    public string Name { get => name ?? UiStrings.Get("wizard.name"); set => name = value; }
    private string? backText, nextText, finishText, cancelText, name;

    /// <summary>Height of the page; -1 takes its content's height, zero fills the parent.</summary>
    public float ContentHeight { get; set; } = -1;
    public float CircleSize { get; set; } = 36;
    /// <summary>The narrowest a step of the indicator gets; the steps share the width.</summary>
    public float StepWidth { get; set; } = 90;
    public float FontSize { get; set; } = 18;
    public float ButtonHeight { get; set; } = 48;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint OnAccentColor { get; set; } = 0x0f141cff;
    public uint TrackColor { get; set; } = 0x2c3a50ff;
    public uint SurfaceColor { get; set; } = 0x233048ff;
    public uint ErrorColor { get; set; } = 0xe25c5cff;

    private int visited;
    private ulong Indicator => first + 1;
    private ulong Back => first + 2;
    private ulong Next => first + 3;
    private ulong Cancel => first + 4;
    private ulong ErrorText => first + 5;
    private ulong Buttons => first + 6;
    /// <summary>The key of the page the current step's Content builds under.</summary>
    public ulong ContentId => first + 8;
    private ulong Step(int i) => first + 16 + (ulong)i * 8;

    public WizardStep Add(string title, ContentBuilder? content = null, Func<string?>? validate = null)
    {
        if (StepCount >= k_MaxSteps) throw new InvalidOperationException($"A wizard has at most {k_MaxSteps} steps.");
        var step = new WizardStep(title) { Content = content, Validate = validate };
        Steps.Add(step);
        Changed?.Invoke();
        return step;
    }

    /// <summary>Starts over at the first step with nothing done.</summary>
    public void Reset()
    {
        done.Clear();
        current = visited = 0;
        error = "";
        Changed?.Invoke();
    }

    /// <summary>Goes to a step without checks, as code may.</summary>
    public void Go(int step)
    {
        int next = Math.Clamp(step, 0, Math.Max(0, StepCount - 1));
        error = "";
        if (next == current) { Changed?.Invoke(); return; }
        current = next;
        visited = Math.Max(visited, current);
        StepChanged?.Invoke(current);
        Changed?.Invoke();
    }

    /// <summary>Runs the current step's check and goes on, or finishes on the last step. False when the check refused.</summary>
    public bool TryNext()
    {
        current = Current;
        if (StepCount == 0) return false;
        if (readOnly)
        {
            if (IsLast) return false;
            Go(current + 1);
            return true;
        }
        string? message = Steps[current].Validate?.Invoke();
        if (!string.IsNullOrEmpty(message))
        {
            error = message;
            Changed?.Invoke();
            return false;
        }
        done.Add(current);
        if (IsLast)
        {
            error = "";
            Changed?.Invoke();
            Finished?.Invoke();
            return true;
        }
        Go(current + 1);
        return true;
    }

    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        // Read-only is the container's alone: the controls inside are the app's.
        tree.ApplyState(start, enabled, false);
    }

    private void BuildCore(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        int count = StepCount;
        current = Current;
        bool subtitles = false;
        for (int i = 0; i < count; ++i) subtitles |= Steps[i].Subtitle.Length > 0;
        float label = FontSize * 1.35f, indicatorHeight = CircleSize + 8 + label * (subtitles ? 1.8f : 1);
        tree.Add(new(first, Kind.Column, parent) { Height = ContentHeight == 0 ? 0 : -1, Gap = 20 }).Part("wizard");
        tree.Add(new(Indicator, Kind.Row, first) { Height = indicatorHeight, Gap = 0 }, "",
            UiStrings.Format("wizard.summary", Name, current + 1, count, count > 0 ? Steps[current].Title : "")).Part("wizard.indicator");
        for (int i = 0; i < count; ++i)
        {
            var step = Steps[i];
            bool isDone = done.Contains(i) && i != current, isCurrent = i == current;
            bool reachable = !isCurrent && (i < current || (AllowJumpToVisited && i <= visited));
            ulong id = Step(i);
            string state = UiStrings.Get(isCurrent ? "wizard.current" : isDone ? "wizard.done" : "wizard.notDone");
            string name = UiStrings.Format("wizard.step", i + 1, count, step.Title, state);
            if (reachable)
                tree.Add(new(id, Kind.Button, Indicator) { MinWidth = StepWidth, Height = indicatorHeight, Padding = 0, Radius = 12, Background = 0x00000001, BorderWidth = -1 },
                    "", name);
            else
                tree.Add(new(id, Kind.Stack, Indicator) { MinWidth = StepWidth, Height = indicatorHeight }, "", name);
            // Lines to the neighbours run from the cell's edges to its middle, under the circle; they fill once passed.
            if (i > 0)
                tree.Add(new(id + 5, Kind.Box, id) { WidthPercent = 50, Height = 3, Y = CircleSize / 2 - 1.5f, Background = i <= current ? AccentColor : TrackColor,
                    Options = Options.ExcludeSemantics }).Part(i <= current ? "wizard.line wizard.line.done" : "wizard.line");
            if (i < count - 1)
                tree.Add(new(id + 6, Kind.Box, id) { WidthPercent = 50, AlignX = 1, Height = 3, Y = CircleSize / 2 - 1.5f, Background = i < current ? AccentColor : TrackColor,
                    Options = Options.ExcludeSemantics }).Part(i < current ? "wizard.line wizard.line.done" : "wizard.line");
            uint ring = isCurrent || isDone ? AccentColor : TrackColor;
            tree.Add(new(id + 1, Kind.Text, id)
            {
                Width = CircleSize, Height = CircleSize, AlignX = .5f, Radius = CircleSize / 2, FontSize = FontSize * .95f, Style = FontStyle.Bold,
                Background = isDone ? AccentColor : SurfaceColor, BorderWidth = 2.5f, BorderColor = ring,
                Foreground = isCurrent ? AccentColor : MutedTextColor, Options = Options.ExcludeSemantics
            }, isDone ? "" : (i + 1).ToString(System.Globalization.CultureInfo.InvariantCulture))
                .Part(isCurrent ? "wizard.step wizard.step.current" : isDone ? "wizard.step wizard.step.done" : "wizard.step");
            if (isDone)
                tree.Add(new(id + 2, Kind.Path, id)
                {
                    Width = CircleSize * .5f, Height = CircleSize * .5f, AlignX = .5f, Y = CircleSize * .25f, Fit = ImageFit.Contain, BorderWidth = 2.6f,
                    BorderColor = OnAccentColor, Options = Options.ExcludeSemantics
                }, KitIcons.Check).Part("wizard.check");
            tree.Add(new(id + 3, Kind.Text, id)
            {
                Y = CircleSize + 8, Height = label, FontSize = FontSize * .9f, Style = isCurrent ? FontStyle.Bold : FontStyle.None,
                Foreground = isCurrent || isDone ? TextColor : MutedTextColor, Overflow = TextOverflow.Ellipsis, Options = Options.ExcludeSemantics
            }, step.Title).Part(isCurrent ? "wizard.stepTitle wizard.stepTitle.current" : "wizard.stepTitle");
            if (step.Subtitle.Length > 0)
                tree.Add(new(id + 4, Kind.Text, id)
                {
                    Y = CircleSize + 8 + label, Height = label * .8f, FontSize = FontSize * .72f, Foreground = MutedTextColor, Overflow = TextOverflow.Ellipsis,
                    Options = Options.ExcludeSemantics
                }, step.Subtitle).Part("wizard.stepSubtitle");
        }
        if (ShowContent && count > 0)
        {
            tree.Add(new(ContentId, Kind.Column, first) { Height = ContentHeight, Gap = 12 }, "", Steps[current].Title).Part("wizard.page");
            Steps[current].Content?.Invoke(tree, ContentId);
        }
        if (error.Length > 0)
            tree.Add(new(ErrorText, Kind.Text, first)
            {
                Height = -1, FontSize = FontSize * .9f, Foreground = ErrorColor, Align = TextAlign.Left, Overflow = TextOverflow.Wrap
            }, error).Part("wizard.error");
        if (!ShowButtons || count == 0) return;
        tree.Add(new(Buttons, Kind.Row, first) { Height = ButtonHeight, Gap = 12 }).Part("wizard.buttons");
        if (ShowCancel)
            tree.Add(new(Cancel, Kind.Button, Buttons) { Width = -1, MinWidth = 120, Padding = 18, FontSize = FontSize, Background = 0x00000001, BorderWidth = -1,
                Foreground = MutedTextColor }, CancelText).Part("button.ghost wizard.cancel");
        tree.Add(new(first + 7, Kind.Spacer, Buttons));
        tree.Add(new(Back, Kind.Button, Buttons)
        {
            Width = -1, MinWidth = 120, Padding = 18, FontSize = FontSize, Background = 0x00000001, BorderWidth = 1.5f, BorderColor = TrackColor,
            Foreground = TextColor, Options = current == 0 ? Options.Disabled : Options.None
        }, BackText).Part("button.secondary wizard.back");
        bool finishOff = IsLast && readOnly;
        tree.Add(new(Next, Kind.Button, Buttons)
        {
            Width = -1, MinWidth = 140, Padding = 18, FontSize = FontSize, Style = FontStyle.Bold, Background = AccentColor, Foreground = OnAccentColor,
            BorderWidth = -1, Options = finishOff ? Options.Disabled : Options.None
        }, IsLast ? FinishText : NextText).Part("button.primary wizard.next");
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 256) return false;
        if (e.Type != EventType.Click) return true;
        if (e.Id == Next) TryNext();
        else if (e.Id == Back && current > 0) Go(current - 1);
        else if (e.Id == Cancel) Cancelled?.Invoke();
        else if (e.Id >= Step(0) && e.Id < Step(k_MaxSteps) && (e.Id - Step(0)) % 8 == 0)
        {
            int step = (int)((e.Id - Step(0)) / 8);
            if (step < StepCount && (step < current || (AllowJumpToVisited && step <= visited))) Go(step);
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        OnAccentColor = p.OnAccent;
        TrackColor = p.IsDark ? 0x34425aff : 0xd5dbe4ff;
        SurfaceColor = p.Panel;
        Changed?.Invoke();
    }
}
