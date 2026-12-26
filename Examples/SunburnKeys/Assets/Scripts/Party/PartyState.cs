using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using Funke;

/// <summary>What everybody in a room tells the others about themselves, many times a second, as one line of text. It comes from other people's browsers, so reading it trusts nothing.</summary>
public sealed class PartyState
{
    /// <summary>One thing that happened: K a clip of the arms, S a shot, H somebody was hit, C a car was.</summary>
    public readonly record struct Event(int Number, char Kind, string[] What)
    {
        public float F(int i) => i < What.Length ? Number3(What[i]) : 0f;
        public string S(int i) => i < What.Length ? What[i] : "";
        public Vector3 V(int i) => new(F(i), F(i + 1), F(i + 2));
    }
    public sealed class Ride
    {
        public string Id = "", Kind = ""; public int Paint; public bool Driven, Hand, Siren, Brakes, Wrecked, Burns; public Vector3 At, Turn, Speed; public float Throttle, Steered, Spin, Health = 100f; public int Bits, Dents;
    }

    public const int Version = 1, Most = 900;
    public string Name = ""; public Vector3 At, Speed; public float Facing, Pace, Health = 1f; public int Weapon; public string Act = "", Hold = ""; public bool Once, Dead, Inside;
    public Ride? Car;
    public readonly List<Event> Events = new();

    // ---- writing
    private static string N(float v) => ((int)MathF.Round(Mathf.Clamp(v, -20000f, 20000f) * 100f)).ToString(CultureInfo.InvariantCulture);
    public static string N(Vector3 v) => $"{N(v.X)},{N(v.Y)},{N(v.Z)}";
    public static string Num(float v) => N(v);
    public string Write()
    {
        StringBuilder s = new(); s.Append(Version).Append('|').Append(Name).Append('|').Append(N(At)).Append('|').Append(N(Speed)).Append('|').Append(N(Facing)).Append(',').Append(N(Pace)).Append(',').Append(N(Health)).Append(',').Append(Weapon).Append(',').Append((Once ? 1 : 0) + (Dead ? 2 : 0) + (Inside ? 4 : 0)).Append('|').Append(Act).Append('|').Append(Hold).Append('|');
        if (Car is { } c) s.Append(c.Id).Append(',').Append(c.Kind).Append(',').Append(c.Paint).Append(',').Append((c.Driven ? 1 : 0) + (c.Hand ? 2 : 0) + (c.Siren ? 4 : 0) + (c.Brakes ? 8 : 0) + (c.Wrecked ? 16 : 0) + (c.Burns ? 32 : 0)).Append(',').Append(N(c.At)).Append(',').Append(N(c.Turn)).Append(',').Append(N(c.Speed)).Append(',').Append(N(c.Throttle)).Append(',').Append(N(c.Steered)).Append(',').Append(N(c.Spin)).Append(',').Append(N(c.Health)).Append(',').Append(c.Bits).Append(',').Append(c.Dents);
        s.Append('|'); for (int i = 0; i < Events.Count; i++) { if (i > 0) s.Append(';'); s.Append(Events[i].Number).Append(':').Append(Events[i].Kind).Append(':').Append(string.Join(',', Events[i].What)); }
        return s.ToString();
    }

    // ---- reading
    private static int Whole(string s) => int.TryParse(s, NumberStyles.Integer, CultureInfo.InvariantCulture, out int v) ? v : 0;
    private static float Number3(string s) => Mathf.Clamp(Whole(s) / 100f, -20000f, 20000f);
    private static Vector3 Three(string[] a, int i) => i + 2 < a.Length ? new Vector3(Number3(a[i]), Number3(a[i + 1]), Number3(a[i + 2])) : Vector3.Zero;
    /// <summary>Letters, digits and a few signs: names of clips and prefabs, and names of people, which the font can show.</summary>
    public static string Clean(string s, int most) { StringBuilder b = new(); foreach (char c in s) if (b.Length < most && (char.IsAsciiLetterOrDigit(c) || c is ' ' or '_' or '-' or '.')) b.Append(c); return b.ToString(); }
    private static Vector3 Short(Vector3 v, float most) => v.Length() > most ? v.Normalized() * most : v;

    public static PartyState? Read(string line)
    {
        if (line.Length is 0 or > Most * 3) return null; string[] p = line.Split('|'); if (p.Length < 9 || Whole(p[0]) != Version) return null;
        string[] f = p[4].Split(','); if (f.Length < 5) return null; int flags = Whole(f[4]);
        PartyState s = new() { Name = Clean(p[1], 18), At = Three(p[2].Split(','), 0), Speed = Short(Three(p[3].Split(','), 0), 30f), Facing = Number3(f[0]), Pace = Mathf.Clamp(Number3(f[1]), 0f, 12f), Health = Mathf.Clamp01(Number3(f[2])), Weapon = Whole(f[3]), Once = (flags & 1) != 0, Dead = (flags & 2) != 0, Inside = (flags & 4) != 0, Act = Clean(p[5], 16), Hold = Clean(p[6], 16) };
        if (p[7].Split(',') is { Length: >= 19 } c)
        {
            int k = Whole(c[3]); s.Car = new Ride { Id = Clean(c[0], 24), Kind = Clean(c[1], 24), Paint = Whole(c[2]) & 0xffffff, Driven = (k & 1) != 0, Hand = (k & 2) != 0, Siren = (k & 4) != 0, Brakes = (k & 8) != 0, Wrecked = (k & 16) != 0, Burns = (k & 32) != 0, At = Three(c, 4), Turn = Three(c, 7), Speed = Short(Three(c, 10), 90f), Throttle = Mathf.Clamp(Number3(c[13]), -1f, 1f), Steered = Mathf.Clamp(Number3(c[14]), -1f, 1f), Spin = Mathf.Clamp(Number3(c[15]), -8f, 8f), Health = Mathf.Clamp(Number3(c[16]), 0f, 1000f), Bits = Whole(c[17]) & 192, Dents = Whole(c[18]) & 0xfffff };
            if (s.Car.Id == "" || s.Car.Kind == "") s.Car = null;
        }
        foreach (string e in p[8].Split(';')) if (s.Events.Count < 12 && e.Split(':') is { Length: 3 } q && q[1].Length == 1) s.Events.Add(new Event(Whole(q[0]), q[1][0], q[2].Split(',')));
        return s;
    }

    // ---- clothes, which change seldom and travel on their own
    public static string Write(Clothes c) => string.Join(',', c.Head?.UUID ?? 0, c.Top?.UUID ?? 0, c.Legs?.UUID ?? 0, c.Feet?.UUID ?? 0, SaveGame.Hex(c.HeadColor), SaveGame.Hex(c.TopColor), SaveGame.Hex(c.LegsColor), SaveGame.Hex(c.FeetColor), SaveGame.Hex(c.Skin), SaveGame.Hex(c.Second), SaveGame.Hex(c.TopSecond));
    /// <summary>known: only clothes that this game has. Anything else stays as it was.</summary>
    public static Clothes Dress(string line, Clothes was, Func<ulong, Mesh?> known)
    {
        string[] p = line.Split(','); if (p.Length != 11) return was; Mesh? M(int i, Mesh? old) => ulong.TryParse(p[i], NumberStyles.None, CultureInfo.InvariantCulture, out ulong id) ? known(id) ?? old : old; Color K(int i) => SaveGame.Colour(Whole(p[i]) & 0xffffff);
        return new Clothes { Head = M(0, was.Head), Top = M(1, was.Top), Legs = M(2, was.Legs), Feet = M(3, was.Feet), HeadColor = K(4), TopColor = K(5), LegsColor = K(6), FeetColor = K(7), Skin = K(8), Second = K(9), TopSecond = K(10) };
    }
}
