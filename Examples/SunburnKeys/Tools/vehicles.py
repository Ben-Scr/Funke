"""Everything that can be driven, sailed and flown: how it behaves and what it is made of. build_all.py turns each row into a data asset and a prefab; the models come from blender_cars.py and blender_rides.py.
A new car: a model, its measures in rides.json, a row in DRIVE and, if it should be seen in the town, its name in TRAFFIC or in the lists of districts.py."""
import json
from funke_kit import PROJECT
MEASURES = {**json.loads((PROJECT / "Tools/cars.json").read_text()), **json.loads((PROJECT / "Tools/rides.json").read_text())}
# title, top speed, acceleration, braking, turn rate, grip, mass
DRIVE = dict(Coupe=("Marlin GT", 36, 14, 28, 150, 40, 1200), Sedan=("Mercer 88", 29, 9.5, 23, 130, 34, 1350), Pickup=("Hauler", 27, 8.5, 21, 125, 31, 1650), Patrol=("Patrol car", 33, 11.5, 26, 138, 37, 1450), Swat=("SWAT van", 30, 9.5, 23, 120, 33, 3400), Army=("Army truck", 26, 8., 21, 105, 29, 4800), Armour=("Armour", 23, 7.5, 19, 105, 31, 8000),
    Taxi=("City cab", 30, 10.5, 24, 134, 35, 1400), Ambulance=("Ambulance", 31, 9.5, 22, 118, 32, 2800), Bus=("City bus", 21, 6., 17, 82, 27, 7600), Lorry=("Lorry", 22, 6., 17, 86, 27, 6400), Buggy=("Dune buggy", 31, 14, 25, 155, 36, 760),
    Motorbike=("Comet 600", 41, 19, 29, 172, 44, 320), Scooter=("Wasp 50", 20, 9, 19, 175, 38, 230),
    MotorBoat=("Spindrift", 21, 9, 8, 88, 11, 1100), FishingBoat=("Old Bess", 12.5, 4.5, 5, 56, 9, 4200), PoliceBoat=("Harbor patrol", 23.5, 10, 9, 84, 12, 2600),
    Helicopter=("Skylark", 27, 10, 14, 95, 9, 1800), ArmyHelicopter=("Army helicopter", 30, 11, 15, 92, 9, 3600), Seaplane=("Heron", 34, 8, 7, 70, 9, 1500))
BIKES, BOATS, HELICOPTERS, PLANES = ("Motorbike", "Scooter"), ("MotorBoat", "FishingBoat", "PoliceBoat"), ("Helicopter", "ArmyHelicopter"), ("Seaplane",)
KIND = {**{n: 1 for n in BIKES}, **{n: 2 for n in BOATS}, **{n: 3 for n in HELICOPTERS}, **{n: 4 for n in PLANES}}          # see VehicleKind
OFFICIAL = ("Patrol", "Swat", "Army", "Armour", "PoliceBoat", "ArmyHelicopter")
TOUGH = dict(Patrol=120., Swat=240., Army=220., Armour=700., Ambulance=130., Bus=240., Lorry=220., Buggy=80., Motorbike=60., Scooter=45., MotorBoat=110., FishingBoat=170., PoliceBoat=190., Helicopter=170., ArmyHelicopter=300., Seaplane=120.)
OWN_COLOR = dict(Swat="#3D4668", Army="#7D8A58", Armour="#7D8A58", Taxi="#F0B63C", Ambulance="#F3EEE0", PoliceBoat="#33406F", ArmyHelicopter="#7D8A58")
OPEN_CAR = dict(Buggy=(-.3, .48, .5), MotorBoat=(-.45, .4, .45), Motorbike=(0, 0, 0), Scooter=(0, 0, 0))                    # who drives it can be seen: where the doll stands
MOTOR = dict(Coupe="EngineCoupeLoop", Patrol="EngineCoupeLoop", Pickup="EnginePickupLoop", Swat="EnginePickupLoop", Army="EngineDieselLoop", Armour="EngineDieselLoop", Ambulance="EnginePickupLoop", Bus="EngineDieselLoop", Lorry="EngineDieselLoop", Buggy="EnginePickupLoop", Motorbike="EngineBikeLoop", Scooter="EngineScooterLoop", MotorBoat="EngineBoatLoop", FishingBoat="EngineDieselLoop", PoliceBoat="EngineBoatLoop", Helicopter="HelicopterLoop", ArmyHelicopter="HelicopterLoop", Seaplane="PropellerLoop")
# pitch when it stands, how much it rises, and the speed at which the motor changes up. Boats and aircraft have one gear
PITCH = {**{n: dict(IdlePitch=.55, GearPitch=.75, GearSpeed=26.) for n in BOATS}, **{n: dict(IdlePitch=.86, GearPitch=.3, GearSpeed=44., MotorLoud=.5) for n in HELICOPTERS}, "Seaplane": dict(IdlePitch=.62, GearPitch=.7, GearSpeed=46., MotorLoud=.36), "Bus": dict(GearSpeed=6.5), "Lorry": dict(GearSpeed=6.5), "Motorbike": dict(IdlePitch=.5, GearPitch=1.2, GearSpeed=12.)}
STARTS = dict(Motorbike="BikeStart", Scooter="BikeStart", Helicopter="RotorStart", ArmyHelicopter="RotorStart")
HINT = dict(Motorbike="A HARD CRASH THROWS YOU OFF", Helicopter="SPACE CLIMBS, CTRL SINKS", ArmyHelicopter="SPACE CLIMBS, CTRL SINKS", Seaplane="HOLD W TO TAKE OFF. SPACE CLIMBS, CTRL SINKS")
MORE = dict(MotorBoat=dict(Reverse=5., Coasting=2.4, TurnResponse=4.), FishingBoat=dict(Reverse=3.5, Coasting=1.6, TurnResponse=2.6), PoliceBoat=dict(Reverse=5., Coasting=2.6, TurnResponse=4.), Helicopter=dict(Reverse=9., Coasting=5.5, TurnResponse=5.), ArmyHelicopter=dict(Reverse=9., Coasting=5.5, TurnResponse=5.), Seaplane=dict(Reverse=3., Coasting=2.2, TurnResponse=3.))
# what floats and flies: axles only say how long the hull is. front, rear, half of the width, half of the length; then the box one bumps into (width, height, depth, x, y, z), the nose looks to -z
HULL = dict(MotorBoat=(2.6, -2.8, 1.05, 3.5), FishingBoat=(3.4, -3.1, 1.4, 4.2), PoliceBoat=(3.2, -3.3, 1.25, 4.1), Helicopter=(1.5, -1.9, .95, 3.), ArmyHelicopter=(1.7, -2.1, 1.05, 3.2), Seaplane=(2.35, -3.85, 1.4, 3.9))
# One box each: with several boxes the seaplane stuck to the ground at full speed. Rotor and wing tips use rays (Feelers).
BOX = dict(MotorBoat=(2.1, 1.3, 6.7, 0, .3, .1), FishingBoat=(2.8, 2.4, 8., 0, .75, -.15), PoliceBoat=(2.5, 2.2, 7.9, 0, .7, .12), Helicopter=(1.9, 2.3, 6., 0, 1.15, .2), ArmyHelicopter=(2.1, 2.4, 6.2, 0, 1.2, .2), Seaplane=(3., 2., 6.8, 0, .7, .55))
WAKE = dict(MotorBoat=(2.6, 3.3, .8), FishingBoat=(3.3, 3.8, 1.1), PoliceBoat=(3.1, 3.8, 1.), Seaplane=(2.2, 2.6, .9))          # metres to the bow and the stern, half of the width
TRAFFIC = ("Sedan", "Coupe", "Taxi", "Pickup", "Sedan", "Motorbike", "Coupe", "Sedan", "Scooter", "Pickup", "Coupe", "Bus", "Sedan", "Taxi", "Coupe", "Lorry", "Motorbike", "Pickup")
PARKED = ("Coupe", "Sedan", "Pickup", "Patrol", "Taxi", "Ambulance", "Bus", "Lorry", "Buggy", "Motorbike", "Scooter", "MotorBoat", "FishingBoat", "Helicopter", "ArmyHelicopter", "Seaplane", "PoliceBoat", "Swat", "Army", "Armour")       # the order that ParkedCars.dataasset counts; new ones at the end
