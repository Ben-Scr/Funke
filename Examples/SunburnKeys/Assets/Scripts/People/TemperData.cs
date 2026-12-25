using System.Collections.Generic;
using Funke;

/// <summary>What somebody does when they are treated badly.</summary>
public enum Reply { Flee, Shout, Fight }
/// <summary>What a driver does when the player crashes into them.</summary>
public enum CrashReply { Honk, Flee, Argue, Fight, Chase }

/// <summary>A kind of character. Everybody in town has one; Weight says how common it is.</summary>
[CreateDataAsset("Sunburn Keys/Temper")]
public class TemperData : DataAsset
{
    public string Title = "Careful";
    [ToolTip("How common it is, compared with the others.")] public float Weight = 20f;
    [ToolTip("0 runs from everything, 1 from nothing.")] public float LeastNerve = 0.2f, MostNerve = 0.5f;
    [Header("Answers")]
    [ToolTip("Pulled out of the car.")] public Reply Robbed = Reply.Flee;
    [ToolTip("Hit or shot.")] public Reply Attacked = Reply.Flee;
    [ToolTip("Knocked over by the player's car.")] public Reply Bumped = Reply.Flee;
    [ToolTip("The player crashes into their car.")] public CrashReply Crashed = CrashReply.Honk;
    [ToolTip("How much they bear before that answer: m/s of all crashes together. Below it they only honk.")] public float Fuse = 3f;
    [ToolTip("How often they do not let themselves be pulled out, but get out and hit back at once.")] [ClampValue(0f, 1f)] public float Resists;
    [Header("Fighting")]
    public float Health = 60f, RunSpeed = 5.6f;
    [ToolTip("How hard they hit, 1 is as hard as the player.")] public float Strength = 0.6f;
    [ToolTip("Seconds until they give up, on foot and by car.")] public float FightSeconds = 16f, ChaseSeconds = 24f;
    [ToolTip("How often they ram the player before they are content.")] public int Rams = 2;
    [ToolTip("What some of them carry, and how many.")] public List<WeaponData> Weapons = new();
    [ClampValue(0f, 1f)] public float ArmedShare;
    [Header("Words")] public List<string> Angry = new();
}
