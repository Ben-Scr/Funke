"""What stands where, one part of the town after another. Ground, traffic and footpaths follow from the lists in place.py.
A new shop: shop(name, kind, road, station, side, bays, free bays). A new house: home(...) or a longer rows(...)."""
from place import *
HS = lambda x: H.near(x, float(np.interp(x, H.p[:, 0], H.p[:, 1])))        # station of the highway at this x
W1 = WALK1

# ==== the middle of the Palm Loop: diner, motel, garage and bait shop at the highway, homes around it
DINER = HS(-88); lot(H, DINER - 23, DINER + 22, -W1 + .1, -W1 - 31, (DINER - 14, DINER + 14), EDGE); diner = goal(by(H, DINER + 1, -W1 - 23.5, "Diner", color="e58f9b"), "Diner"); bays(H, DINER - 12, 9, -W1 - 12.6, -W1 - 7.4)
park(H, DINER - 10.5, -W1 - 10, "Coupe", "ea8c35", 1); park(H, DINER - 1.5, -W1 - 10, "Pickup", "4f8f8c", -1, 3); park(H, DINER + 10.5, -W1 - 10, "Sedan", "e9e2cf", 1, -2)
MOTEL = HS(-27); lot(H, MOTEL - 21, MOTEL + 17, -W1 + .1, -W1 - 27, (MOTEL - 10,), EDGE); motel = goal(by(H, MOTEL - 2, -W1 - 21, "Motel", color="f0b48a"), "Motel", 2); bays(H, MOTEL - 15, 9, -W1 - 13.6, -W1 - 8.4)
park(H, MOTEL - 7.5, -W1 - 11, "Sedan", "3b3c57", 1); park(H, MOTEL + 7.5, -W1 - 11, "Coupe", "4fb04a", -1, -3); by(H, MOTEL + 14, -W1 - 2.4, "MotelSign", yaw=turn((.25, 1)))
GARAGE = HS(62); lot(H, GARAGE - 21, GARAGE + 19, W1 - .1, W1 + 26, (GARAGE - 9, GARAGE + 10), EDGE); garage = goal(by(H, GARAGE - 13, W1 + 14, "Garage", color="9cc7e0", yaw=turn((.97, .25))), "Garage"); bays(H, GARAGE + 3, 5, W1 + 19, W1 + 24.4)
park(H, GARAGE + 4.6, W1 + 21.6, "Pickup", "d24a3e", -1); park(H, GARAGE + 13.5, W1 + 21.6, "Sedan", "7f6fa8", 1); park(H, GARAGE - .5, W1 + 8, "Coupe", "e9e2cf", 1, 62)
BAIT = HS(103); lot(H, BAIT - 9, BAIT + 8, W1 - .1, W1 + 15, (BAIT,), EDGE); bait = goal(by(H, BAIT - 3, W1 + 10.2, "Bait", color="3f74c4", yaw=turn((.9, .45))), "Bait", 1)
for k in (1, 2, 4, 5, 6): b = DINER - 12 + 3 * k + 1.5; D = DINER; parks.append(dict(name="Diner", road=H, enter=[(D + 26, -OUTER), (D + 14, -OUTER), (D + 14, -W1 - 3.4), (b, -W1 - 3.4), (b, -W1 - 10)], back=[(b, -W1 - 10), (b, -W1 - 3.6), (b + 6, -W1 - 3.6)], out=[(b + 6, -W1 - 3.6), (D - 14, -W1 - 3.6), (D - 14, -OUTER), (D - 27, -OUTER)], r=(5., 3.9, 3.9)))
for k in (4, 5, 6): D = MOTEL; b = D - 15 + 3 * k + 1.5; parks.append(dict(name="Motel", road=H, enter=[(D + 4, -OUTER), (D - 8.3, -OUTER), (D - 8.3, -W1 - 2.4), (b, -W1 - 2.4), (b, -W1 - 11)], back=[(b, -W1 - 11), (b, -W1 - 4.4), (b + 5.6, -W1 - 4.4)], out=[(b + 5.6, -W1 - 4.4), (D - 11.9, -W1 - 4.4), (D - 11.9, -OUTER), (D - 25, -OUTER)], r=(5., 3.9, 3.9)))
for k in (1, 2): D = GARAGE; b = D + 3 + 3 * k + 1.5; m = W1 + 13.4; parks.append(dict(name="Garage", road=H, enter=[(D - 4, OUTER), (D + 8.3, OUTER), (D + 8.3, W1 + 6), (b, W1 + 14), (b, W1 + 21.6)], back=[(b, W1 + 21.6), (b, m), (b - 5.4, m)], out=[(b - 5.4, m), (D + 11.8, m), (D + 11.8, OUTER), (D + 25, OUTER)], r=(5., 3.9, 3.9)))
SAND = L.near(30, 122); lot(L, SAND - 17, SAND + 15, HALF - .3, HALF + 14, (), HALF); bays(L, SAND - 13, 8, HALF + 8.4, HALF + 13.6); park(L, SAND - 5.5, HALF + 11, "Pickup", "efdcb2", 1); park(L, SAND + 6.5, HALF + 11, "Sedan", "3f74c4", 1, 2)
for k in (1, 3, 4, 5, 7): b = SAND - 13 + 3 * k + 1.5; q = HALF; parks.append(dict(name="Sand", road=L, enter=[(b - 12, SIDE), (b, SIDE), (b, q + 11)], back=[(b, q + 11), (b, q + 4), (b - 5.4, q + 4)], out=[(b - 5.4, q + 4), (b + 2, q + 1), (b + 8, SIDE), (b + 16, SIDE)], r=(5.4, 3.9, 9.)))
for i, (x, z, o, kind, wall, car) in enumerate([(-122, -118, -14, "HousePorch", "9ed2bb", "Sedan"), (-92, -131, -14.5, "HouseHip", "efdcb2", None), (-66, -133, -14, "HouseGable", "e58f9b", "Pickup"), (-28, -131, -14.5, "HouseHip", "9cc7e0", "Coupe"), (0, -124, -14, "HousePorch", "f0cf74", None), (29, -100, -14.5, "HouseGable", "f3eee0", "Sedan"),
        (32, -70, -14.5, "HouseHip", "f0b48a", "Pickup"), (-136, -80, -14.5, "HouseGable", "f0cf74", None), (-83, -132, 15, "HouseGable", "9cc7e0", None), (-32, -131, 15, "HousePorch", "f3eee0", "Sedan"), (22, -95, 16, "HouseHip", "9ed2bb", None),
        (-30, 58, 15, "HouseHip", "e58f9b", "Coupe"), (-27, 86, 15, "HouseGable", "efdcb2", None), (-22, 55, -15.5, "HousePorch", "9cc7e0", "Pickup"), (-20, 92, -15.5, "HouseHip", "f3eee0", None), (62, 121, -15, "HouseGable", "f0b48a", "Sedan"), (92, 116, -15.5, "HousePorch", "9ed2bb", None), (86, 118, 15, "HouseHip", "efdcb2", "Coupe"), (116, 98, 15, "HouseGable", "9cc7e0", "Pickup")]):
    home(L, L.near(x, z), 1 if o > 0 else -1, kind, wall, car, abs(o))
for s, o, kind in ((DINER - 21.4, -W1 - 26, "Dumpster"), (DINER + 19, -W1 - 26, "Bin"), (DINER + 4.6, -W1 - 16.4, "Bin"), (DINER - 22, -W1 - 3, "Hydrant"), (DINER + 21, -WALK0 - .5, "Bench"), (GARAGE - 2, W1 + 24.6, "Tyres"), (GARAGE - 4.2, W1 + 24.4, "Tyres"), (GARAGE + 18, W1 + 4, "Hydrant"), (GARAGE + 17.6, W1 + 25, "Dumpster"), (GARAGE - 2, WALK0 + .5, "Bench"), (MOTEL + 16.4, -W1 - 24, "Bin"), (BAIT + 7, W1 + 12, "BoatTrailer"), (BAIT + 6, W1 + 2, "Bin")): by(H, s, o, kind)
by(H, HS(-52), W1 + 6, "Billboard", yaw=20); by(H, HS(150), W1 + 9, "Billboard", yaw=-10)
for k in range(9): by(H, GARAGE - 20 + k * 3.03, W1 + 27, "FenceChain")
stand(diner, ("Street", 3.6, 7.6, 4.9, 8.2), ("Street", 4.9, 8.2, 3.6, 7.6), ("Office", -5., 7.2, -5., 14.), ("Beach", 0., 9.4, 0., 0.)); stand(motel, ("Office", -8., 5.6, -6.6, 5.9), ("Street", -6.6, 5.9, -8., 5.6), ("Beach", 6., 5.6, 6., 12.)); stand(garage, ("Street", 3., 7., 4.2, 8.), ("Street", 4.2, 8., 3., 7.)); stand(bait, ("Beach", 1.5, 5., 1.5, 12.), ("Beach", 3., 5.3, 1.5, 5.))

# ==== Old Beach: Ocean Walk with its hotels, the pier, the sand
put("Tower", 52, 158, -20); put("Tower", -46, 155, 15); put("Tower", -160, 144, 20)
BS = lambda x, z: B.near(x, z); palace = goal(by(B, BS(-137, 107), -18.5, "Hotel", color="e58f9b"), "Hotel", 1); surf = goal(by(B, BS(-103, 115), -16.5, "ShopRow", color="9ed2bb"), "Shops", 1); goal(by(B, BS(-69, 119), -18.5, "Hotel", color="9cc7e0"), "Hotel", 1)
for x, z, c in ((-122, 131, "e58f9b"), (-82, 134, "f0cf74"), (-20, 133, "9cc7e0")): t = put("Kiosk", x, z, 0, c); goal(t, "Ice", 1, 1.4); stand(t, ("Beach", .4, 3.2, 0, 0), ("Beach", 1.5, 3.6, .4, 3.2))
for x, z, yaw in ((-62, 147, 10), (-52, 150, 60), (8, 152, 0), (17, 155, 40), (66, 153, 20), (74, 149, -15), (96, 148, 5), (-140, 142, 15), (-126, 149, -30), (-76, 152, 35), (-172, 128, 10), (128, 140, 25), (533, -186, 80), (540, -130, 95), (536, -96, 70)): put("Umbrella", x, z, yaw, rng.choice(["d24a3e", "edb53d", "2f9c97", "e58f9b"]))
put("Volley", -20, 152, 8); put("Volley", 112, 143, -20); put("Pier", PIER[0] + 4, 206); put("FerrisWheel", -97, 250, 0, y=.4); goal(put("Kiosk", -109.6, 240.5, 0, "f0b48a", .4), "Pier", 1, 1.4); goal(put("Kiosk", -84.4, 240.5, 0, "9ed2bb", .4), "Pier", 1, 1.4)
for z in (170, 186, 202, 218): put("Lamp", -100.3, z, 90, y=.4); put("Bench", -93.8, z + 6, 90, y=.4)
for k, (x, z, yaw) in enumerate(((-60.2, 148.2, 30), (-54.4, 148.4, 160), (-53.2, 151.6, 220), (6., 153.4, 120), (10.2, 150.6, -60), (19., 153.2, 200), (64.2, 151.4, 140), (68., 154.4, 180), (76., 150.6, 90), (94.4, 146.4, 170), (-23., 150., 90), (-17., 153.5, 270), (-138., 144.6, 60), (-124.2, 146.8, 200), (-105., 246., 30), (-89.5, 245., 330))): people.append(dict(kind="Beach", x=x, z=z, yaw=yaw))
put("Lighthouse", 118, 258, 20); put("Shack", -252, 282, 30, "c08e5a")

# ==== The Strip: shops with neon on both sides of the highway, west of the loop
gas = shop("Gas", "MiniMart", H, HS(-390), -1, 6, (2, 3), "f3eee0", gap=8.5); t = by(H, HS(-390) - 8, -W1 - 18.2, "GasCanopy", color="d24a3e"); by(H, HS(-372), -W1 - 2.4, "SignGas", yaw=10)
burger = shop("Burger", "Burger", H, HS(-350), -1, 7, (1, 2, 4, 5), "edb53d"); by(H, HS(-334.5), -W1 - 2.4, "SignArrow", yaw=-6, color="d24a3e")
dealer = shop("Dealer", "CarDealer", H, HS(-309), -1, 8, (3,), "f3eee0"); arcade = shop("Arcade", "Arcade", H, HS(-266), -1, 8, (1, 4, 6), "9d8cc4"); by(H, HS(-247.6), -W1 - 2.4, "SignArrow", yaw=8, color="3f74c4")
market = shop("Market", "Market", H, HS(-223), -1, 8, (2, 3, 5), "9ed2bb"); mall = shop("Mall", "ShopRow", H, HS(-181), -1, 8, (1, 3, 6), "f0b48a")
flamingo = shop("Flamingo", "Motel", H, HS(-390), 1, 9, (2, 4, 5, 7), "e58f9b", 2); by(H, HS(-372.5), W1 + 2.4, "MotelSign", yaw=12); records = shop("Records", "ShopRow", H, HS(-346), 1, 8, (2, 5), "9cc7e0"); pawn = shop("Pawn", "Bait", H, HS(-308), 1, 6, (1, 4), "7f6fa8"); by(H, HS(-289), W1 + 2.4, "SignArrow", yaw=-20, color="2f9c97")
kwik = shop("Kwik", "MiniMart", H, HS(-231), 1, 5, (1, 3), "9cc7e0"); salon = shop("Salon", "ShopRow", H, HS(-160), 1, 8, (2, 6), "e58f9b"); bowl = shop("Bowl", "Arcade", H, HS(-104), 1, 8, (1, 3, 6), "4f8f8c")
shop("Marina", "ShopRow", H, HS(94), -1, 8, (2, 4, 6), "9ed2bb", 1); shop("Rink", "Arcade", H, HS(166), -1, 8, (1, 5), "e58f9b")
stand(burger, ("Street", 0, 7.4, 3, 6), ("Street", 1.3, 7.8, 0, 7.4), ("Beach", -5, 7, 0, 12)); stand(dealer, ("Office", -4, 9, -9, 11), ("Street", -5.4, 9.6, -4, 9)); stand(arcade, ("Street", -3, 11, -4.5, 11.6), ("Street", -4.5, 11.6, -3, 11), ("Street", 5, 10.6, 5, 16)); stand(market, ("Street", -6, 9.6, -6, 14), ("Office", 5, 9.6, 6.2, 10)); stand(records, ("Street", -4, 7.3, -2.8, 7.8), ("Street", -2.8, 7.8, -4, 7.3)); stand(bowl, ("Beach", 3, 11, 4.4, 11.4), ("Street", 4.4, 11.4, 3, 11))
CINEMA = box(-332, -178, -252, -118); lots += [CINEMA.buffer(-2).buffer(2), box(-262, -224, -254, -150)]; put("Screen", -292, -176, 0); put("Kiosk", -262, -128, 200, "d24a3e")
for r in range(3):
    for k in range(9): x, z = -324 + k * 8. - (r % 2) * 3, -160 + r * 13.; lines += [box(x - 2.4, z - .08, x + 2.4, z + .08)]; cars.append(dict(kind=rng.choice(["Sedan", "Coupe", "Pickup"]), x=x, z=z + 4, yaw=round(rng.uniform(-3, 3), 1), color=rng.choice(PAINTS))) if (r, k) in ((0, 2), (0, 5), (1, 3), (1, 6), (2, 1)) else None
put("WaterTower", -354, -112, 0, "9cc7e0")

# ==== Downtown: a grid of blocks. x and z of the middles of the buildings; 0 looks south, 90 east, 180 north
def block(x0, z0, x1, z1, kind="plaza"): fields[kind].append(box(x0, z0, x1, z1))
fields = dict(plaza=[], yard=[], tarmac=[], runway=[]); E, N, W = 90, 180, -90
for x0, x1 in ((222.3, 297.7), (312.3, 387.7)):
    for z0, z1 in ((-142.7, -67.3), (-232.7, -157.3)): block(x0, z0, x1, z1)
police = goal(put("Police", 260, -83.5, 0, "9cc7e0"), "Police", 2); clinic = goal(put("Clinic", 245, -170.5, 0, "f3eee0"), "Clinic", 2); vault = goal(put("Bank", 331, -81, 0, "efdcb2"), "Bank", 2); tower = goal(put("OfficeGlass", 367, -80, 0, "3f74c4"), "Office", 2); goal(put("OfficeGlass", 281, -170, 0, "2f9c97"), "Office", 2)
goal(put("OfficeStone", 329, -131.5, N, "f0b48a"), "Office", 2); goal(put("Apartments", 366, -132.5, N, "e58f9b"), "Flats"); goal(put("Apartments", 236, -223, N, "9ed2bb"), "Flats"); goal(put("OfficeStone", 280, -221.5, N, "9cc7e0"), "Office", 2)
lots.append(box(226, -139, 294, -98)); [cars.append(dict(kind="Patrol", x=x, z=-128.5, yaw=yaw, color="f3eee0")) for x, yaw in ((240, 180), (244, 178), (252, 0), (260, 181))]; [lines.append(box(x - .08, -133, x + .08, -125)) for x in np.arange(234, 271, 4)]; fence([(224, -141), (296, -141)], gaps=((272, -141, 6),)); fence([(224, -141), (224, -97)]); fence([(296, -97), (296, -141)]); lots.append(box(266.5, -152, 277.5, -137))
put("Fountain", 350, -195); [put("Bench", 350 + 8.4 * math.sin(a), -195 + 8.4 * math.cos(a), math.degrees(a)) for a in (.8, 2.4, 3.9, 5.5)]; stand(dict(x=350, z=-195, yaw=0), ("Street", 7, 2, 0, 0), ("Office", 6.6, 3.6, 7, 2), ("Beach", -7, -3, 0, 0), ("Street", 0, 12, 0, 20)); t = put("Kiosk", 372, -166, 0, "edb53d"); goal(t, "Ice", 2, 1.4); stand(t, ("Office", .3, 3.2, 0, 0))
PARK = box(312.3, -232.7, 387.7, -157.3).difference(unary_union([Point(350, -195).buffer(13), box(347, -233, 353, -157), box(312, -198, 388, -192), box(362, -171, 382, -157)])).buffer(-1.5).buffer(1.5); fields["park"] = [PARK]
for name, kind, x, n, free_, color in (("Guns", "GunShop", 251, 8, (2, 5), "6c7a4c"), ("Books", "ShopRow", 289, 8, (1, 4), "f0cf74"), ("Clothes", "Boutique", 327, 8, (2, 4, 6), "e58f9b"), ("Corner", "MiniMart", 363.5, 7, (1, 3, 5), "9ed2bb")): shop(name, kind, H, HS(x), -1, n, free_, color, 0)
for x, kind, c in ((240, "Apartments", "9cc7e0"), (268, "OfficeStone", "e9e2cf"), (328, "Apartments", "f0b48a"), (362, "OfficeStone", "9ed2bb")): goal(put(kind, x, -42.2 if kind == "Apartments" else -41.2, N, c), "Flats" if kind == "Apartments" else "Office", 0 if kind == "Apartments" else 2)
for z, kind, c in ((-88, "Apartments", "f0cf74"), (-117, "Apartments", "9ed2bb"), (-178, "OfficeStone", "e58f9b"), (-208, "Apartments", "9cc7e0")): goal(put(kind, 198.6 if kind == "Apartments" else 197.6, z, E, c), "Flats" if kind == "Apartments" else "Office", 0 if kind == "Apartments" else 2)
for z, kind, c in ((-118, "OfficeStone", "9cc7e0"), (-178, "Apartments", "efdcb2"), (-208, "Apartments", "f0b48a"), (-30, "OfficeStone", "f0cf74")): goal(put(kind, 411.4 if kind == "Apartments" else 412.4, z, W, c), "Flats" if kind == "Apartments" else "Office", 0 if kind == "Apartments" else 2)
flat = put("Townhouse", 236, -255, 0, "e58f9b"); [goal(put("Townhouse", x, -255, 0, c), "Flats") for x, c in ((248, "9cc7e0"), (260, "f0cf74"), (272, "9ed2bb"))]; goal(put("Hotel", 312, -257.5, 0, "9ed2bb"), "Hotel", 2); goal(put("Hotel", 350, -257.5, 0, "f0cf74"), "Hotel", 1); goal(put("Apartments", 384, -256.5, 0, "9cc7e0"), "Flats")
for x, z, c in ((502, -156, "e58f9b"), (510, -112, "9cc7e0"), (508, -62, "f0b48a")): goal(by(C, C.near(x, z), 18.6, "Hotel", color=c), "Hotel", 1)
carpark("Hotel", C, C.near(480, -196), 1, 6, 15., (1, 2, 4)); carpark("Office", A3, A3.near(395, -148.5) - 58, 1, 6, 15., (1, 3, 4)); put("Tower", 545, -160, 80); put("Tower", 543, -108, 95)

# ==== Docks
yardbox = box(410, 34, 520, 100); rows_ = [(414 + k * 7.2, z) for z in (50, 60, 78) for k in range(13)]
for k, (x, z) in enumerate(rows_):
    if (k * 7) % 13 in (2, 5) or x > 497 - (z < 55) * 6: continue
    for level in range(1 + (k * 5) % 3 % 2 + (k % 11 == 0)): put("Container", x, z, 0 if (k + level) % 5 else 180, rng.choice(["d24a3e", "3f74c4", "ea8c35", "4e9a52", "9c9fb0", "2f9c97", "9f3441"]), level * 2.6)
smuggle = goal(put("Warehouse", 452, 95.5, 0, "c6cad4"), "Warehouse"); goal(put("Warehouse", 486, 95.5, 0, "9cc7e0"), "Warehouse"); goal(put("Warehouse", 475, 185, 0, "e0a070"), "Warehouse"); put("Warehouse", 432, 134, 0, "9ed2bb"); put("Warehouse", 512, 134, 0, "c6cad4")
for x, z in ((455, 150), (462, 150), (469, 150), (455, 156), (480, 137), (487, 137), (480, 143), (505, 160), (512, 160)): put("Container", x, z, 0, rng.choice(["d24a3e", "3f74c4", "ea8c35", "4e9a52"])); put("Container", x, z, 180, rng.choice(["9c9fb0", "2f9c97", "ea8c35"]), 2.6) if x in (455, 480) else None
put("Crane", 446, 224, 0, "ea8c35"); put("Crane", 510, 224, 0, "ea8c35"); put("Ship", 478, 246.6, 0, "9f3441"); post = goal(put("PoliceBox", 384.6, 58, E, "9cc7e0"), "Post", 2); [put("Silo", x, z, 0, "c6cad4") for x, z in ((370, 82), (370, 96), (370, 110))]; put("Bait", 372, 206, 40, "7f8f6a")
for x, z, yaw in ((562, 70, 20), (566, 84, 15), (560, 100, 200), (570, 126, 10)): put("BoatTrailer", x, z, yaw)
fence([(410, 41), (505, 41)], gaps=((470, 41, 7),)); ride("Lorry", 500, 214, 90, "e9e2cf"); ride("Lorry", 424, 170, 180, "3f74c4"); carpark("Warehouse", K2, K2.length / 2 + 1, 1, 6, 14., (1, 2, 4))
# the marina
for x0, z0, x1, z1 in JETTIES: put("Jetty", (x0 + x1) / 2, (z0 + z1) / 2)
for x, z, kind, c in ((246.4, 100, "MotorBoat", "e58f9b"), (253.6, 96, "MotorBoat", "f3eee0"), (253.6, 107, "Sailboat", "3f74c4"), (276.2, 104, "Sailboat", "d24a3e"), (284, 96.5, "FishingBoat", "2f9c97"), (306.4, 98, "MotorBoat", "edb53d"), (306.2, 109, "MotorBoat", "f3eee0"), (314, 106, "Sailboat", "2f9c97")): skew = rng.uniform(-4, 4); put(kind, x, z, skew, c, SEA) if kind == "Sailboat" else ride(kind, x, z, 180, c, SEA)
carpark("Boats", H, HS(280), 1, 8, 13.4, (1, 4, 6)); goal(put("Kiosk", 296, 70, 0, "9cc7e0"), "Boats", 1, 1.4)

# ==== airfield and base
fields["tarmac"] += [box(-402, -308, -252, -260), box(-336, -262, -322, -226), box(-262, -350, -248, -290), box(-402, -350, -390, -300)]; fields["runway"].append(box(-576, -371, -236, -347))
for x, c in ((-374, "9cc7e0"), (-338, "f0b48a"), (-302, "9ed2bb")): put("Hangar", x, -318, 0, c)
put("ControlTower", -270, -316, 0, "f3eee0"); [put("Plane", x, z, yaw, c) for x, z, yaw, c in ((-376, -292, 10, "d24a3e"), (-350, -284, -30, "3f74c4"), (-290, -290, 25, "edb53d"))]; put("Windsock", -240, -340); put("Silo", -410, -286, 0, "f3eee0")
for k in range(14): lines.append(box(-556 + k * 22, -359.4, -546 + k * 22, -358.6))
for x in (-570, -242): lines += [box(x - 3, -369 + k * 3., x + 3, -367.6 + k * 3.) for k in range(7)]
BASE = box(-598, -336, -448, -84); fenced.append(BASE.buffer(1)); fields["yard"] += [box(-592, -212, -500, -102), box(-502, -138, -426, -122), box(-592, -322, -470, -262), box(-548, -264, -534, -210)]
fence([(-448, -84), (-448, -336), (-598, -336), (-598, -84), (-448, -84)], "FenceBarb", 6., ((-448, -130, 8.5),)); put("GuardHouse", -452, -118, E, "6c7a4c"); put("BarrierArm", -447.6, -124, 90); put("BaseSign", -441, -112, 60)
for x, z in ((-453, -90), (-453, -330), (-593, -330), (-593, -90)): put("GuardTower", x, z)
[put("Barracks", x, z, yaw, "8a9468") for x, z, yaw in ((-572, -226, 0), (-572, -240, 0), (-520, -226, 0), (-520, -240, 0))]; [put("Helipad", x, -292) for x in (-575, -550)]; put("Radar", -500, -316); [put("Tank", x, -120, yaw, "6c7a4c") for x, yaw in ((-580, 180), (-572, 180), (-564, 178))]; [put("ArmyTruck", x, z, yaw, "6c7a4c") for x, z, yaw in ((-545, -118, 180), (-540, -118, 180), (-512, -160, 90))]; put("Hangar", -500, -290, 0, "8a9468"); [people.append(dict(kind="Army", x=x, z=z, yaw=yaw)) for x, z, yaw in ((-452.5, -124.6, -90), (-452.5, -135.6, -90), (-560, -124.5, 180), (-543, -126, 200), (-546, -234, 90))]

# ==== Mangrove Flats: trailers, shacks, swamp and jumps
GS = lambda x, z: G.near(x, z)
for road, x, z, o, c in ((G, -434, 18, 12, "9ed2bb"), (G, -452, 58, -13, "f0cf74"), (G, -462, 122, 12, "e58f9b"), (G2, -424, 77, -12, "9cc7e0"), (G2, -372, 82, 12, "efdcb2"), (G, -300, 120, -13, "f0b48a"), (G, -284, 54, 12, "9ed2bb"), (G, -396, 182, -13, "e9e2cf")): t = goal(beside(road, x, z, o, "Trailer", c), "Trailer"); put("Tyres", *at(t, -8, 3)); stand(t, ("Street", 3.4, 4, 3.4, 9)) if rng.random() < .5 else None
cabin = beside(G, -276, 24, -13, "Trailer", "4f8f8c")
for x, z, yaw, c in ((-548, 62, 60, "c08e5a"), (-496, 160, 100, "9a6842"), (-356, 118, 270, "c08e5a"), (-560, 150, 40, "8e5f45")): put("Shack", x, z, yaw, c)
for road, x, z, o in ((G, -463, 124, -7.2), (G, -432, 163, -7.2), (G2, -384, 78, 7.2), (G, -330, 166, -7.2)): s = road.near(x, z); p, t = road.at(s, o); put("Ramp", *p, turn((-t[0], -t[1])))
for x, z, yaw in ((-500, 100, 30), (-408, 96, 130), (-318, 66, 80), (-540, 120, 200)): put("Wreck", x, z, yaw, rng.choice(["a8603a", "757890"]))

# ==== homes in rows: roads of Palm Rows and around it
taken = [roads.buffer(3.4), tracks.buffer(3), *[f for k in ("plaza", "yard", "tarmac", "runway") for f in fields[k]], *lots, CINEMA, BASE, *[l.buffer(6) for l in ()]]
WALLS = ["9ed2bb", "efdcb2", "e58f9b", "9cc7e0", "f0cf74", "f3eee0", "f0b48a"]; count = [0]
def rows(road, side, s0, s1, step=27.):
    s = s0; blockers = prepare_all()
    while s < s1:
        yard_ = road.strip(max(0, s - 9.5), min(road.length, s + 9.5), *sorted((side * (road.half + 3.6), side * 25))); n = count[0]
        if grass.buffer(-2).contains(yard_) and not blockers.intersects(yard_): home(road, s, side, ("HouseHip", "HouseGable", "HousePorch")[n * 5 % 3], WALLS[n * 3 % 7], (None, "Sedan", None, "Pickup", None, "Coupe")[n % 6]); count[0] += 1; blockers = blockers.union(yard_); s += step
        else: s += 3.
def prepare_all(): return unary_union([*taken, *lots, *[footprint(t, 2.) for t in things], *[h["road"].strip(max(0, h["s"] - 9.5), min(h["road"].length, h["s"] + 9.5), *sorted((h["side"] * (h["road"].half + 3), h["side"] * 25))) for h in homes]])
for road, side, s0, s1 in ((C, -1, C.near(-235, -226), C.near(140, -230)), (C, 1, C.near(-240, -226), C.near(175, -236)), (Y, -1, 16, Y.length - 16), (Y, 1, 18, Y.length - 18), (O, -1, 14, O.length - 14), (O, 1, 14, O.length - 14), (S1, -1, 22, S1.near(180, -62)), (S1, 1, 40, S1.near(180, -62)), (B, -1, 26, B.near(-184, 68)), (B, 1, 26, B.near(-190, 50))): rows(road, side, s0, s1)

# ==== bikes, buggies, boats and aircraft that wait for somebody. Yaw: 0 the nose looks north, 90 west, 180 south, -90 east
for x, z, kind, c in ((-303.2, -64, "Taxi", "f0b63c"), (285.5, 3.7, "Taxi", "f0b63c"), (159.1, 16.6, "Taxi", "f0b63c"), (-6.6, -31.6, "Motorbike", "d24a3e"), (-276.3, -63.2, "Motorbike", "3b3c57"), (291.5, 3.2, "Motorbike", "3f74c4"), (329.1, 0, "Motorbike", "edb53d"), (-223.6, -65.1, "Scooter", "9ed2bb"), (-349.6, -15.5, "Scooter", "e58f9b"), (323.2, .6, "Scooter", "e9e2cf"), (173.5, 15.1, "Scooter", "d24a3e"),
    (-194.3, -68.1, "Buggy", "edb53d"), (35.2, 137.9, "Buggy", "2f9c97")): swap(x, z, kind, c)
ride("Buggy", -34, 139, 70, "ea8c35"); ride("Buggy", 92, 139, 110, "4fb04a"); ride("Scooter", -87.5, 146, 20, "3f74c4"); ride("Scooter", -105.6, 147.5, -15, "f3eee0")
ride("Seaplane", -88, 205, -90, "d24a3e", SEA); ride("MotorBoat", -102.6, 200, 180, "3f74c4", SEA)                                                              # Old Beach pier: the mail plane
ride("Seaplane", 311, 180, 90, "3f74c4", SEA); ride("FishingBoat", 334, 183.5, 90, "ea8c35", SEA); ride("MotorBoat", 322, 183.1, 90, "e9e2cf", SEA); ride("PoliceBoat", 332, 176.8, 90, "33406f", SEA)      # west of the docks
ride("MotorBoat", 121.2, 214, 0, "e58f9b", SEA); ride("MotorBoat", 114.8, 224, 180, "2f9c97", SEA)                                                              # the lighthouse
ride("Seaplane", -252, 220, 0, "3b3c57", SEA); ride("MotorBoat", -248.8, 238, 0, "2a2740", SEA)                                                                 # the smugglers' island
ride("Helicopter", 250.5, -84.5, 90, "3f74c4", 8.62); ride("Helicopter", 245, -168.9, 90, "d24a3e", 6.76); ride("Helicopter", -318, -284, 0, "edb53d"); [ride("ArmyHelicopter", x, -292, 180, "7d8a58", .14) for x in (-575, -550)]
ride("Ambulance", 262.5, -166.5, 180, "f3eee0"); ride("Bus", -300, -266, 90, "2f9c97")
put("Ladder", 275.4, -94.4, 180); put("LadderLow", 253.5, -178.4, 180)                                                                                          # behind the station and the clinic, up to the helicopters
def landmarks():
    """Places with a name: name, x, z of where one arrives."""
    r = lambda n, p: [n, round(float(p[0]), 1), round(float(p[1]), 1)]; f = lambda t, d=3.: at(t, 0, SIZE[t["kind"]][1] / 2 + d)
    return [r("GARAGE", H.at(GARAGE + 9, W1 + 12)[0]), r("DINER", H.at(DINER + 5, -W1 - 14.5)[0]), r("MOTEL", H.at(MOTEL + 6, -W1 - 13)[0]), r("BAIT SHOP", H.at(BAIT, W1 + 4)[0]), r("JUNCTION", (-8, 17.5)), r("PALM LOOP", L.at(L.near(124, 66), HALF + 3)[0]), r("BEACH", (-34, 146)), r("NORTH ROAD", L.at(L.near(-14, -112), HALF + 3)[0]),
        r("THE STRIP", f(arcade)), r("GUN SHOP", (251, -1)), r("CLOTHES", (327, -3)), r("POLICE", f(police)), r("CLINIC", f(clinic)), r("BANK", f(vault)), r("CITY PARK", (350, -181)), r("OCEAN WALK", B.at(BS(-103, 115), 6.5)[0]), r("PIER", (-97, 160)), r("DOCKS", (452, 107)), r("SHIP", (478, 232)), r("MARINA", (280, 66)), r("AIRFIELD", (-330, -270)), r("BASE", (-438, -130)), r("CINEMA", (-292, -140)), r("FLATS", G2.at(60, 5)[0]), r("PALM ROWS", O.at(130, 5.4)[0])]
def safe_houses():
    """Where one can sleep and save: id, name, price, x and z in front of the door, and the direction out of it. The first one belongs to the player."""
    out = lambda i, name, price, t, x: [i, name, price, *[round(float(v), 1) for v in at(t, x, SIZE[t["kind"]][1] / 2 + 1.6)], float(t["yaw"] + 180)]
    return [out("motel", "MOTEL ROOM", 0, motel, -13.8), out("trailer", "THE TRAILER", 1500, cabin, 1.6), out("flamingo", "FLAMINGO ROOM", 2800, flamingo, -13.8), out("townhouse", "TOWNHOUSE", 8500, flat, -2.2)]
def signs():
    """What the map shows: kind (0 food, 1 weapons, 2 clothes, 3 doctor, 4 garage, 5 police), name, x, z."""
    kinds = dict(Diner=(0, "DINER"), MiniMart=(0, "MINI MART"), Market=(0, "SUPERMARKET"), Burger=(0, "BURGERS"), GunShop=(1, "WEAPONS"), Boutique=(2, "CLOTHES"), Clinic=(3, "CLINIC"), Garage=(4, "RESPRAY"), Police=(5, "POLICE"))
    return [[*kinds[t["kind"]], *[round(float(v), 1) for v in at(t, 0, SIZE[t["kind"]][1] / 2)]] for t in things if t["kind"] in kinds]
def weapons():
    """Weapons that lie around for good: a bat beside the garage, the others are further away than the shop that sells them."""
    p = lambda road, s, o: [round(float(v), 2) for v in road.at(s, o)[0]]
    return [(n, *p(H, GARAGE + 7 + k * 1.9, W1 + 2.4)) for k, n in enumerate(("Bat",))] + [("Bat", *p(H, DINER - 17, -W1 - 27)), ("Pistol", *p(H, MOTEL - 17, -W1 - 21)), ("Knife", *p(H, BAIT + 5, W1 + 12.5)), ("Shotgun", 7.5, -141.), ("Revolver", -30., 152.), ("Smg", 468.4, 60.), ("Rifle", -585., -296.), ("Shotgun", -548., 72.), ("Pistol", -97., 259.), ("Knife", -262., -132.), ("Revolver", 236., -137.)]
DISTRICTS = [("PALM ROWS", box(-215, -400, 146, -86)), ("THE STRIP", box(-450, -215, -142, 42)), ("DOWNTOWN", box(146, -400, 470, 24)), ("SUNSET SHORE", box(470, -400, 640, 24)), ("DOCKS", box(340, 24, 640, 300)), ("MARINA", box(206, 24, 340, 140)), ("MANGROVE FLATS", box(-640, -20, -226, 300)), ("AIRFIELD", box(-446, -400, -215, -240)), ("MILITARY BASE", box(-640, -400, -446, -60)), ("OLD BEACH", box(-226, -86, 206, 300))]
