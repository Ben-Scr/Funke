using System;
using System.Collections.Generic;
using Funke;

public enum Mood { Calm, Happy, Angry, Worried }
/// <summary>What the player has to do before the next line. Nothing: the line goes on by itself after a while.</summary>
public enum TalkWait { Nothing, Walk, Run, GetIn, Drive, Handbrake, Arrive, GetOut }

/// <summary>Somebody who talks in the dialogue box.</summary>
[CreateDataAsset("Sunburn Keys/Speaker")]
public class SpeakerData : DataAsset
{
    public string Name = "NAME";
    [ToolTip("One picture for each mood: calm, happy, angry, worried.")] public List<Texture> Faces = new();
    [ToolTip("Sound of the letters.")] public string Voice = "Talk";
    public Texture? Face(Mood m) => Faces.Count == 0 ? null : Faces[Math.Min((int)m, Faces.Count - 1)];
}

/// <summary>One box full of text, about 100 letters at most.</summary>
[Serializable]
public class TalkLine
{
    public Mood Mood;
    public string Text = "";
    /// <summary>The text for whoever plays: with keys, or by touch.</summary>
    public string Said => Pad.Say(Text);
    [ToolTip("The next line comes when the player has done this.")] public TalkWait Wait;
    [ToolTip("For Arrive: the place on the ground, and how near is near enough.")] public float X, Z, Within = 7f;
}

/// <summary>A conversation. Put a new one into Talks or play it from any script.</summary>
[CreateDataAsset("Sunburn Keys/Talk")]
public class TalkData : DataAsset
{
    [ToolTip("Its own name, never the same twice. The save remembers by it that the player has heard this.")] public string Id = "";
    public SpeakerData? Speaker;
    [ToolTip("The phone rings first.")] public bool Phone = true;
    public List<TalkLine> Lines = new();
}
