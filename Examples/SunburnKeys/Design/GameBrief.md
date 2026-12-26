# Sunburn Keys: project notes

The full plan is in `Plan.md`. This file says what exists, who owns which file, and how to change things.

## What exists (steps 1 to 6)

**The town.** 1300 x 780 m in 59 pieces, about 5000 things: Old Beach with the pier and the Ferris wheel, Palm Rows, The Strip, Marina, Downtown with the police station, Sunset Shore, Docks, Mangrove Flats, Airfield and Military Base. You walk, run, get into any car, drive, drift, knock things over and get out.

**Rooms.** Twelve kinds you can walk into; the roof and the front walls disappear: diner, burger place, two sorts of store, gun shop, clothes shop, motel room, trailer, townhouse, warehouse, garage, police station with front desk, cells, weapon store and lockers.

**Money.** You start with $80. People drop cash when they die; aim at somebody long enough and they hand it over, and shopkeepers empty the till. Being knocked out costs 10 % and you wake up at the clinic.

**Shops.** Weapons, ammunition and an armour vest; clothes with four parts, styles and colours on a turning figure; food that heals; the clinic; the spray booth in the garage for a new colour and all repairs.

**Safe houses.** The motel room is yours, three more are for sale. A bed heals and saves. The game also saves after buying a house and when you quit from the pause menu. Saved: cash, clothes, weapons, health, vest, homes, and the car with its colour if it stands at the safe house where you save. You wake up at the last safe house, not where you quit.

**Screens.** Title with Continue and New game, map (M) with signs, districts and a mark whose way is drawn along the streets, phone (P) with map, taxi, own car, Nell, photo and options, pause. While playing: health, vest, cash, weapon, round map; each goes away while it does not matter.

**Traffic.** 56 cars with a home and errands. They keep to lanes and speed limits, stop at lights, stop signs and crossings, give way, indicate, change lanes on the highway, park, and their driver gets out and walks away. Out of sight they are only points on their lane. A driver who is blocked honks, then drives around. After a crash they swear, drive off fast, or get out and shout.

**People.** 110 with errands and those who stand at their places. They walk on pavements, wait at crossings, sit, lie on the beach, use the phone, go into buildings. When something happens they run, call somebody, or shout; they jump out of the way of a car.

**Stealing.** Half of the parked cars are open, the others take 2 seconds and may sound the alarm. A driver is pulled out. Whoever sees it reacts. An unlocked parked car can be taken without a crime.

**Tempers.** Everybody has one of five: Timid and Careful run, cower or call; Loud shouts; Hothead hits back; Rager hits back, chases in the car and is often armed. It decides what happens when their car is stolen, when it is hit, when they are hit and when they hear shots. An angry driver rams a few times and then drives on, or gets out. Three people at a time attack, the others stand around and wait for a gap.

**Police.** Every crime has points, and the points give up to six stars. A crime counts when the police see it, or when a witness has finished the call: about 4 seconds with a phone over their head, and whoever is scared off or hurt does not finish it. The police only know what somebody saw.

- *Seen:* the stars are solid. Everybody on duty hears over the radio where you are.
- *Lost:* after 3 seconds without being seen the stars blink, and a red area grows on both maps. Officers and cars look around inside it; each has a view cone on the round map.
- *Description:* they look for a car or a shirt, for example ORANGE MARLIN GT. In another car, after a respray or in new clothes they only know you from close up. The line under the stars shows what they look for.
- *Over:* one star after the other goes out, faster outside the area. The place stays hot for some minutes: more patrols, and they know you sooner.

| Stars | Who comes |
|---|---|
| 1 | one patrol car; they want to arrest you |
| 2 | three patrol cars; they shoot when you shoot |
| 3 | road blocks with spike strips, the helicopter; cars ram you |
| 4 | SWAT van with four in armour; they shoot at once |
| 5 | two vans; shots from the helicopter; no more arrests |
| 6 | the army: trucks with six soldiers, an armoured vehicle with a gun |

**Arrest.** Officers who stand beside you put handcuffs on; run, and they lose their grip. An arrest costs 10 % of the cash and all weapons, and you wake up in the hall of the station. The weapons lie in the evidence locker in the weapon store there.

**Forbidden places.** Behind the front desk, the lockers and the meeting room of the station (1 star), its yard if you drive a police car (2), the army base (4).

**Weapons.** Fists, bat, knife, pistol, revolver, SMG, shotgun, rifle. All eight on foot; pistol, revolver and SMG from the car. A bat lies next to the garage, eleven more things elsewhere in the town (`weapons()` in `Tools/districts.py`); the gun shop sells them all. Health comes back to half by itself.

**Damage.** Cars dent, lose glass, smoke, burn and explode; tyres can be shot. An explosion often sets the car beside it on fire. Blood is off until switched on in the options.

**Driving.** Tyre smoke, marks and squeal on the road, dust and flying grass or sand beside it, sparks and scraping at walls, exhaust. Three different motors.

**Twenty vehicles.** Coupe, saloon, pickup, taxi, ambulance, bus, lorry, buggy, the four of the police and the army, motorbike, scooter, speedboat, fishing boat, police boat, helicopter, army helicopter, seaplane. Taxis, buses, lorries and bikes are in the traffic too, each with its own motor.

- *Bikes:* quick and narrow, and they lean. A hard crash throws the rider off, and a rider of the traffic falls off when you hit them.
- *Water:* you swim, slower than you walk, and climb out where it is shallow. A car floats for a moment, then sinks; you get out by yourself. Boats slide, lean and leave a wake, and run aground on the beach.
- *Helicopter:* the rotor needs about two seconds. Badly hit it burns and comes down. The rotor scrapes along walls; a fast crash is the end.
- *Seaplane:* takes off by itself at 17 m/s and sinks below 15. Lands on any water; on land it slides to a stop on its floats, which costs health.
- *Height* is read from the shadow, which moves away. Above 13 m the picture slowly gets wider, up to a third.
- *Where they are:* seaplanes at the pier, the jetty west of the docks and the smugglers' island; boats there, at the marina and at the lighthouse; helicopters on the roofs of the station and the clinic (ladder at the back), on the airfield and at the army base.

**Police on the water and in the air.** From three stars police boats come, chase, ram and shoot; a boat they stop is boarded. Their helicopter can be shot down with any gun (health 320: 7 hits with the revolver, 12 with the rifle, 25 with the SMG) and climbs when you fly. Officers on land stay on the shore.

**Sound and music.** Four songs of our own: a quiet one on foot, two on the car radio, one while somebody is after you. The radio can be heard from outside, muffled. Everything is dull while paused and for a moment after a near explosion.

**Mod menu (F5).** Police: stars from none to six, lose them, road block, a caller, a hot place, arrest, weapons back, no police, and WHAT THEY KNOW, which writes over every officer what they know. People: tempers, angry mob, armed mob, angry driver, panic, shots, theft, fire. Weapons, ammunition, blood. Bring, repair, burn or blow up cars. Go to any place. Game: slow motion and double speed, displays off, money, save, all homes, vest, title screen.

**Talking.** Nell from the garage explains the controls in the dialogue box while you play, and calls after the first theft. Each talk comes once.

| Key | On foot | In a car |
|---|---|---|
| W A S D | walk, up is up on the screen | gas, brake and reverse, steer |
| Shift | run | |
| Space | | handbrake, to drift; in the air: climb |
| Ctrl | | in the air: sink |
| E | get in, break in, pull the driver out, shop, bed | get out, only when almost standing; spray booth |
| E at a ladder | climb up or down | |
| M | map | map |
| P | phone | phone |
| Mouse | aim | aim |
| Left button | hit or shoot | shoot (pistol, revolver, SMG) |
| Right button | keep aiming | keep aiming |
| Tab, 1 to 8 | all weapons, one of them | the same |
| R | reload | reload |
| F5 | mod menu | mod menu |
| Enter | next line of a talk | next line of a talk |
| Esc | pause, controls | pause, controls |

## Who owns which file

| Files | Owner |
|---|---|
| `Assets/Scenes/Pieces/*`, `Assets/Data/Town`, `Roads` and `Paths`, `Assets/Textures/*` | the generator. Always written again, so change `Tools/districts.py` (places) or `Tools/roads.py`, not the scene |
| `Assets/Scenes/Town.scene`, all prefabs, materials, `Assets/Data/Cars`, `Outfits`, `Wardrobes`, `Shops`, `Speakers`, `Talks`, `Tempers`, `Weapons`, `Effects`, `Songs` | you. Written once, then left alone |
| `Assets/Models/*` | Blender, from `Tools/blender_*.py`; the editable files are in `ArtSource/*.blend` |

`python Tools/build_all.py` is safe at any time. `--ground` after a change of the roads, `--models` after a change of a model script. **`--scene`, `--prefabs` and `--reset` overwrite what you changed in the editor.**

## How to change things

| Wish | What to do |
|---|---|
| Other clothes or colours for the player | `Assets/Data/Outfits/Player`: head, top, trousers, shoes, a colour for each, skin |
| Another kind of crowd | a new `WardrobeData` in `Assets/Data/Wardrobes`: lists of parts and colours; everybody gets a random mix |
| A fixed look for one person | a new `OutfitData`, set as `Data` on the person's `Outfit` |
| A new piece of clothing | one function in `Tools/blender_people.py`, added to `PARTS`; then `--models`, then choose it in the data above |
| Somebody standing somewhere | one entry in `people` in `Tools/districts.py`; inside a room in `Tools/rooms.py` |
| Prices, goods, greeting of a shop | `Assets/Data/Shops/<shop>` |
| Another shop | a new `ShopData`, set on the `Counter` of a room prefab |
| Another room, or other furniture | `Tools/rooms.py`, then `--models --reset` |
| Another safe house | a line in `safe_houses()` in `Tools/districts.py`; the building needs a room with a bed |
| How much people carry, how long a robbery takes | `CashDrops` and `Holdup` in `Town.scene` |
| Price of a taxi, of bringing the car, of a respray | `MapView`, `CarService`, `SprayBooth` on the garage prefab |
| How much traffic, how long cars park | `Traffic` in `Town.scene`: Count, Parked, ShortStay, LongStay |
| Another kind of car in the traffic, other paints | the lists Kinds and Paints there |
| How many people, and how many of them near the player | `TownPeople` in `Town.scene`: Walkers, Count (bodies), Nearby |
| How many cars are locked, how often the alarm sounds | `CarDoors` on the car prefab |
| Seconds to break in or pull somebody out | `PlayerEntry` on the player |
| Another talk | a new `TalkData` in `Assets/Data/Talks` with its own Id: one row per box, with a mood and what the player has to do before the next one. `Talks.Current.Play(...)` starts it; `FirstSteps` decides when |
| Points of a crime, and how far it can be heard | `Assets/Data/Police/Rules`, list Crimes |
| What each star brings, when it goes out, how big the area is | `Assets/Data/Police/Rules`, list Stars |
| Crew, clothes, weapons, aim, speed and words of a unit | `Assets/Data/Police/<unit>`: Patrol, Swat, Army, Armour |
| Another kind of unit | a new `UnitData` with its car prefab, added to the list on `Dispatch` in `Town.scene`; if a star should count it on its own, also a column in `StarRow` |
| How long a call takes, when they lose sight, how long a place stays hot | `Assets/Data/Police/Rules`: CallSeconds, LostAfter, HotSeconds |
| How fast the handcuffs are on, what an arrest costs | the same file |
| Another forbidden place | copy an entity with `ForbiddenPlace` in `Town.scene`: size, stars, seconds |
| Where the evidence locker stands | `Tools/rooms.py`, room Police |
| How angry, brave or armed people are | `Assets/Data/Tempers`: what each kind does at a theft, a crash, a hit and shots, how many of them there are (Weight), health, lines, weapons |
| Another temper | a new `TemperData`, added to the list on `TownPeople` in `Town.scene` |
| Damage, range, speed, magazine of a weapon | `Assets/Data/Weapons/<weapon>` |
| Another weapon | a function in `Tools/weapons.py` (then `--models`), a `WeaponData`, added to the list on `Weapons` in `Town.scene` |
| Size, colours, number of puffs of an effect | `Assets/Data/Effects/<effect>` |
| How much a car can take, when it burns | `CarDamage` on the car prefab |
| Another song | an `.ogg` in `Assets/Music`, a `SongData` with its place (on foot, in the car, trouble), added to the list on `Music` in `Town.scene` |
| Another sound for something | replace the `.wav` in `Assets/Audio`; `Name1`, `Name2` and so on are takes that alternate |
| Another button in the mod menu | one entry in `ModView.cs`, what it does in `ModEvents.cs` |
| Another speaker | a function in `Tools/portraits.py`, then a `SpeakerData` with the four faces |
| A road, a lane, a turn, a light | `Tools/roads.py` and `Tools/net.py`; `python Tools/net.py` checks it and draws `Design/net.png` |
| How a car drives | `Assets/Data/Cars/<car>` |
| How things fall over when hit | `CarKnock` on the car prefab |
| A new car | a model in `Tools/blender_cars.py` or `Tools/blender_rides.py`, a line in `DRIVE` in `Tools/vehicles.py`; `MORE` there for anything special |
| How a boat, helicopter or seaplane moves | speeds in `Assets/Data/Cars/<it>`; `BoatRide`, `HelicopterRide` or `PlaneRide` on the prefab: climbing, greatest height, take-off speed, rotor and wing reach |
| How hard a crash throws somebody off a bike | `BikeFall` on the bike prefab |
| How long a car floats | `Sinking` on the car prefab |
| Another boat, aircraft or bike in the town | one line `ride(...)` in `Tools/districts.py`, with the height for a roof or the sea |
| Which kinds are in the traffic, and how often | the list Kinds on `Traffic` in `Town.scene`: one entry for each share |
| Police boats: how many, from which star, how they shoot | `Boats` in the Stars of `Assets/Data/Police/Rules`; `PoliceBoats` in `Town.scene` |
| How much the police helicopter can take | `PoliceHelicopter` in `Town.scene`: Health |
| When the picture gets wider | `CameraFollow` in `Town.scene` |
| Camera angle, pixel size | `PixelCamera` and `CameraFollow` in `Town.scene` |
| How clear a building in front of the player gets, and how fast | `Veils` in `Town.scene` |
| Weather: how often it changes, how it looks | `Weather` in `Town.scene`, the table in `Weather.cs` |
| Buildings, trees, props | `Tools/districts.py`; their box and weight are in `Tools/kinds.py` |

What can hide the player (buildings, trees, billboards) uses the material `Cover`; `Veils` lets it fade. Everything else uses `Swatch`.

## Effects and the engine

Smoke, dust, tyre marks, stains and tracers are solid and dissolve in a pattern of dots. That fits the pixel look, and it is needed: the engine draws one loaded scene after the other, so the ground of the town pieces would cover everything see-through in `Town.scene`. It is fixed in the engine since 2026-12-24 (`changes/Fixed/additive-scene-transparency.md` there), but this game has not been tried with it. Until then, do not use see-through materials or particle systems in `Town.scene`.

**One box for each boat and aircraft.** A version with several boxes for hull, floats and wings stuck to the ground at full speed; the cause is not known (the engine moves such bodies in a small test project). Rotor and wing feel for walls with rays instead (`Feelers`).

## Loading

The pieces around the camera are loaded, the others are removed. People are made once, behind the opening curtain, and then only moved and dressed (`TownPeople`), because making one costs 1 to 2 ms and dressing one 0.01 ms.

Measured on 2026-12-24 on this PC at 144 Hz, 36 m/s along the whole highway: 1796 frames, longest 9.5 ms, longest while a piece came in 7.8 ms. A piece takes 0.1 to 0.2 s in the background. With the camera flown at 80 m/s the longest frame was 9.6 ms, and pieces were ready about 180 m ahead.

With traffic and people (32 cars, 64 people) the average stays at 7.0 ms, which is the refresh of the screen. Empty and full town were measured in turns: the hitches of about 30 ms in some runs came with both, so they are from other programs.

Step 3, same day, 144 Hz: 7.0 ms on average; longest frame 9.1 ms when the radio starts, 9.7 ms during explosions, 16.2 ms at the busy junction.

Step 5, 1.1 km along the highway at 32 m/s through the big town, 144 Hz: 7.3 ms on average, 99 % of the frames under 12.6 ms, longest 14.3 ms. New pieces came 100 to 140 m ahead. Other programs were running, so single long frames say little. Looking for ways on foot was the most expensive script; it now searches towards the goal and at most once in a frame.

Step 6, 2026-12-25, 144 Hz: 7.0 ms on average and no frame above 12 ms in 10 s of flight over the town at 34 m/s; 7.0 ms with five stars; 7.0 ms in a chase at sea. Before, flying took 14 ms and five stars 10 ms, because scripts asked switched off cars for their speed: for a body that does not exist the engine looks through the whole world, at every question. So `CarBody.Velocity` is zero for a switched off car. Do not touch the `Rigidbody3D` of something that is switched off.

After a taxi ride or a night at the clinic, cars and people come along (`CameraFollow.Fresh`): only then may they appear inside the picture.

Step 4, 24 s with six stars (SWAT, two army trucks, armoured vehicle, helicopter), 144 Hz: 7.0 ms on average, 99 % of the frames under 10.7 ms, longest 16.2 ms.

## Tests

`bash Tests/build.sh` builds the scripts. `bash Tests/run.sh <name>` plays `Tests/<name>.txt` in a muted window in the background and collects pictures. `bash Tests/some.sh traffic:headless traffic2:headless talk` plays up to three at the same time. Useful ones: `traffic`, `traffic2` (100 s each without a picture; counts crashes, red lights, long stops), `steal`, `break`, `alarm`, `panic`, `talk`, `street`, `street2`, `block` and `block2` (a car stands in the way, narrow road and highway), `ram` (what drivers do after a crash), `run_over`, `keys` (real keys), `people`, `knock`, `leave`, `wall`, `final`. Step 3: `rob` (a robbed driver hits back), `hunt` (a driver chases and rams), `mob2`, `armed`, `shots`, `blood`, `boom`, `chain` (fire goes from car to car), `tyre`, `skid`, `songs`, `radio`, `menus`, `pages`. `python Tests/sounds.py` looks for clipping and clicks in loops. `STEP= bash Tests/run.sh load 45` measures loading in real time; run it alone, because other programs disturb it. The first `probe.start` of a run still counts the start-up in `slowestPiece` and `missingNearerThan`; the later ones do not.

Step 5: `town_downtown`, `town_strip`, `town_docks` (110 s of traffic in three districts, headless), `shops`, `dress`, `spray`, `holdup`, `homes`, `bank` (save and load), `carhome` (the saved car, on an occupied bay and loaded twice), `title`, `mapui`, `door`, `pier`, `tour`, `load` (real time: `STEP= bash Tests/run.sh load 70`). Tests of steps 1 to 3 that name places by coordinates were written for the small block; around Old Beach they still fit.

Step 4, headless: `police_basic` (witness, call, search area, star goes out), `police_crimes` (shots in a crowd, changing the car), `police_foot` (arrest and station), `police_car` (chase), `police_block` (spike strip), `police_swat`, `police_station` (evidence locker, forbidden rooms, save and load), `police_places` (army base, no police), `police_yard`. With pictures: `pic_witness`, `pic_block`, `pic_army`, `pic_map`, `pic_station`. Frame times: `STEP= bash Tests/run.sh police_frames`. Commands: `stars n`, `crime <kind>`, `police.tell`, `police.view 1`, `police.lose`, `police.block`, `police.call`, `police.arrest`, `police.off 1`.

Step 6: `ride_bike`, `ride_lean`, `ride_boat`, `ride_shore`, `ride_sink` (a car in the sea, swimming, climbing out), `ride_plane`, `ride_heli` (ladder, roof, landing), `ride_walls`, `ride_burn`, `ride_law` (police boats and their helicopter), `ride_air` (police against a helicopter), `ride_shoot`, `ride_save`, `ride_look` (jetties). Commands: `ride.at x y z yaw speed`, `lift -1..1` together with `drive`, `ride.tell`, `boats.tell`, `sky.tell`, `aim.at sky 1`.
