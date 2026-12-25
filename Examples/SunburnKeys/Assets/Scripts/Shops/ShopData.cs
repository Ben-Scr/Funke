using System;
using System.Collections.Generic;
using Funke;

public enum ShopKind { Food, Weapons, Clothes, Doctor }
/// <summary>Something to eat: what it is called, what it costs and how much health it gives.</summary>
[Serializable] public class FoodRow { public string Name = ""; public int Price; public float Health; }

/// <summary>What a shop sells. A new shop is a new asset of this kind on a Counter.</summary>
[CreateDataAsset("Sunburn Keys/Shop")]
public class ShopData : DataAsset
{
    public string Title = "SHOP";
    public ShopKind Kind;
    [ToolTip("What the shopkeeper says.")] public string Hello = "";
    [Header("Food")] public List<FoodRow> Goods = new();
    [Header("Weapons")] public List<WeaponData> Weapons = new();
    [ToolTip("0: no vests here.")] public int VestPrice;
    [Header("Clothes")] [ToolTip("Everything in these wardrobes hangs here.")] public List<WardrobeData> Wardrobes = new();
    public int HeadPrice = 35, TopPrice = 60, LegsPrice = 50, FeetPrice = 45, ColorPrice = 15;
    [Header("The till, in dollars")] public int TillLeast, TillMost;
}
