using System;
using Funke;
using Funke.UI.Widgets;

/// <summary>A screen of its own. The game waits while it is open; Screens puts it up and takes it away.</summary>
public abstract class ScreenView : PixelView
{
    protected const uint Dim = 0x100e20c8, Green = 0x7fd87aff;
    protected ScreenView(UiArt art, int order) : base(art, order) { }
    /// <summary>False: the town goes on behind it.</summary>
    public virtual bool Stops => true;
    /// <summary>One step back on the screen itself. False: there is none, so it closes.</summary>
    public virtual bool Back() => false;
    protected static void Leave() => Screens.Current?.Close();
    protected void Cover(uint color = Dim) => Add(Make(Root, "cover", Kind.Stack, new At(0f, 0f, 0f, 0f)) with { Background = color, Options = Options.BlockPointer });
    /// <summary>The name of the screen, one line below it, and the cash.</summary>
    protected void Head(ulong panel, string title, string line, float wide)
    {
        Text(panel, "head/title", title, 32f, Look.Paper, new At(28f, 24f, wide - 200f, 32f)); Text(panel, "head/cash", MoneyView.Of(Wallet.Current?.Cash ?? 0), 16f, Green, new At(-28f, 32f, 170f, 16f, 1f), TextAlign.Right);
        if (line != "") Text(panel, "head/line", line, 16f, Look.Soft, new At(28f, 68f, wide - 56f, 16f)); Tile(panel, "head/rule", new At(28f, 94f, wide - 60f, 2f), Look.Line);
    }
    /// <summary>A button over the whole width: what it is at the left, what it costs at the right.</summary>
    protected void Row(ulong panel, string name, string label, string right, At at, Action click, bool able = true, uint tone = Green, Texture? icon = null, string below = "")
    {
        ulong b = Button(panel, name, "", at, click, able ? Look.Button : Look.Off); float x = 16f, y = below != "" ? 6f : Even((at.H - 16f) * 0.5f); if (icon != null) { Picture(b, name + "/icon", new At(8f, Even((at.H - 48f) * 0.5f), 92f, 48f), icon, able ? 0xffffffff : 0xffffff80); x = 112f; }
        Text(b, name + "/what", label, 16f, able ? Look.Paper : Look.Soft, new At(x, y, at.W - x - 8f, 16f)); if (below != "") Text(b, name + "/below", below, 16f, Look.Soft, new At(x, y + 20f, at.W - x - 8f, 16f));
        Text(b, name + "/right", right, 16f, able ? tone : Look.Soft, new At(-16f, Even((at.H - 16f) * 0.5f), 220f, 16f, 1f), TextAlign.Right);
    }
    protected static float Even(float v) => MathF.Round(v / Px) * Px;
}
