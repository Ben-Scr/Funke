"""The buildings one can walk into: size, height, gaps in the walls and where people stand. Used by blender_rooms.py (the models) and build_all.py (the prefabs).
All places are x to the right and y to the back, seen from the front; the middle of the house is 0, 0. Yaw: 0 looks to the back, 180 to the front."""
# gaps: side (0 front, 1 right, 2 back, 3 left) -> (middle, width). keeper: who works there. use: where the customer stands. More people: (wardrobe, x, y, yaw)
ROOMS = dict(
    GunShop=dict(w=12, d=10, h=4., gaps={0: [(-2.6, 1.7)]}, keeper=("Street", .4, 3.3, 180), use=(.4, 1.0)),
    Boutique=dict(w=12, d=10, h=4.4, gaps={0: [(2.6, 1.8)]}, keeper=("Office", 4.2, 2.6, 180), use=(-1.2, .6)),
    MiniMart=dict(w=14, d=11, h=3.8, gaps={0: [(3.2, 1.9)]}, keeper=("Street", 5.6, .2, 90), use=(3.4, .2)),
    Market=dict(w=24, d=16, h=5., gaps={0: [(0, 4.2)]}, keeper=("Street", 5.2, -4.4, 90), use=(3.2, -4.4), folk=[("Street", -6, 1.2, 0), ("Beach", -2.4, 5.2, 0), ("Office", 6.4, 4.2, 180)]),
    Diner=dict(w=17, d=11, h=3.9, gaps={0: [(0, 2.7)]}, keeper=("Office", 0, 3.6, 180), use=(0, 1.1), folk=[("Beach", -4.2, 1.2, 0)]),
    Burger=dict(w=14, d=11, h=3.8, gaps={0: [(3., 1.8)]}, keeper=("Street", -1, 2.9, 180), use=(-1, .6), folk=[("Beach", 1.6, .8, 0)]),
    Motel=dict(w=30, d=8.5, h=3.3, gaps={0: [(-13.8, 1.5)]}, bed=(-11.6, .4)),
    Townhouse=dict(w=11, d=9, h=5.9, gaps={0: [(-2.2, 1.6)]}, bed=(2.2, 1.7)),
    Trailer=dict(w=12, d=4.2, h=2.9, gaps={0: [(1.6, 1.5)]}, bed=(-3.0, -.6)),
    Warehouse=dict(w=24, d=16, h=6.2, gaps={0: [(-5.5, 5.2), (1.6, 5.2), (7.5, 1.6)]}, folk=[("Street", 5.4, 3.4, 90), ("Street", 3.6, 3.6, -90)]),
    Garage=dict(w=15, d=10, h=4.4, gaps={0: [(-5, 3.9), (0, 3.9), (3.7, 1.5)]}, booth=(-5, .3)),
    Police=dict(w=34, d=20, h=8.2, pad=(-9.5, 1, 9.), gaps={0: [(0, 3.6)], 2: [(-2, 1.6)]}, folk=[("Police", 0, 1.2, 180), ("Police", -9.5, -3.4, 90), ("Police", 5.6, 5.0, -90), ("Street", 14.2, 5.4, 180), ("Street", -4.6, -7.2, -90)], weapons=[("Rifle", -13.6, 6.6), ("Shotgun", -11.2, 6.6), ("Smg", -8.8, 6.6)]))
CUT = 1.1                                                               # where the walls are cut open
