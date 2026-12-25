# Sunburn Keys: plan

Working title. An open crime game in a sunny coast town, drawn like 2D pixel art but built as a real 3D scene, like Hot Parcel. Separate project; Hot Parcel stays as released.

**Decided by you:** separate game, large new town, free roam with money, side jobs and story missions, blood as an option (off at first), search areas plus a description of car and clothes, free aim with the mouse, enterable buildings, boats and motorbikes, helicopters, seaplanes, a police station, gangs, a dialogue box like your example, look like your reference pictures.

**Decided by me, say so if you want it different:** marked with (M).

## 1. How it plays

You walk, take any vehicle, and live off crime. Every crime can bring the police, more stars make them harsher, and hiding is a game of its own.

| | Keyboard and mouse | Gamepad |
|---|---|---|
| Walk, drive | WASD | left stick, triggers |
| Run, handbrake | Shift, Space | A, right shoulder |
| Aim, shoot | mouse | right stick, right trigger (right shoulder in a car) |
| Get in, steal, enter, talk | E | Y |
| Weapon wheel (game slows down) | hold Tab | hold left shoulder |
| Map, pause | M, Esc | View, Menu |

- **Dead or arrested (M):** you wake up at the clinic or the police station. An arrest takes weapons and 10 % of your cash, death takes 10 % of your cash. Missions can be repeated at once.
- **Saving (M):** by itself after every mission and job, and by hand in a safe house.
- **Platform (M):** Windows first, with gamepad support.

## 2. Police and stars

Six stars (M). Every crime has points, and the points give the stars. A crime counts when police see it, or when a witness finishes calling them (M: a call takes about 4 seconds and shows a phone over the head).

| Crime | Points | | Stars | From | Who comes |
|---|---|---|---|---|---|
| Hit a car, break a car window | 5 | | 1 | 10 | one patrol car; they try to arrest you |
| Steal a car, punch somebody | 10 | | 2 | 40 | several patrol cars; they shoot if you shoot |
| Rob a shop | 25 | | 3 | 90 | road blocks, spike strips, police boats, helicopter |
| Shoot at somebody | 25 | | 4 | 170 | SWAT vans with armoured teams |
| Kill somebody | 40 | | 5 | 280 | more SWAT, shooting from the helicopter |
| Shoot at police | 40 | | 6 | 420 | military: trucks, soldiers, armoured vehicle |
| Kill police | 70 | | | | |

All numbers are starting values in data files and get tuned by playing.

**The search**
1. **Seen:** stars are solid. Police know where you are and share it by radio.
2. **Lost:** nobody has seen you for 3 seconds. The stars blink, and a search area appears on map and minimap around the last known place. It grows about as fast as you could have fled.
3. **Searching:** units split up inside the area, check side streets, yards and car parks, and stop near places where you could hide. Each has a visible view cone on the minimap.
4. **Description:** they look for what was reported, such as "orange sports car" or "red shirt". Another car, a respray or new clothes make them recognise you only from close up. Committing a crime in front of them renews the description.
5. **Over:** stars fall one by one while you stay unseen, faster outside the area.

A busy place stays **hot** for some minutes after the stars are gone: more patrols, and they recognise you sooner.

## 3. Traffic with real routes

The roads become a net of lanes with a connection for every permitted turn, like the coloured lines in your first picture. Curves, a divided highway, one-way streets and ramps are all the same kind of thing in it.

- Each car has a start, a destination and a plan: home, work, shop, harbour. It parks there, and the driver gets out.
- Rules: speed limits, traffic lights with turn phases, stop signs, right before left, distance, indicators, lane changes and overtaking on the highway, stopping at zebra crossings, making way for sirens.
- Drivers have a temper. Shots, crashes or a stolen car make them brake, honk, flee, get out and shout, or fight.
- You may break traffic rules without stars; crashes count (M).
- About 50 moving cars around you, more parked. Cars out of sight continue as simple points on their route, so the same car can come round the corner later.

## 4. People

- About 70 around you, on pavements, in yards, on the beach and in shops, different by district, time of day and weather.
- They have errands, cross at crossings, talk, sit, wait at the bus stop, run from shots, call the police, film, or fight back.
- One skeleton, several bodies, and many combinations of hair, clothes and colours.
- **Gangs:** three groups, each with a district, colours, cars and weapons. Your standing with each decides whether they ignore you, attack you or give you jobs. Taking over whole districts is not in the first version (M).

## 5. Vehicles and weapons

- **Cars:** 12 kinds including police car, SWAT van, ambulance, bus and lorry. Stealing: pull the driver out, or break into a parked car (2 seconds, may start the alarm).
- **Damage:** dents, broken glass, smoke, fire, explosion. Shot tyres pull to the side. Fire and explosions pass to things nearby.
- **Motorbikes:** quick and narrow; a hard crash throws you off.
- **Boats:** motor boat, fishing boat, police boat. Falling into the water means swimming, not a rescue.
- **Helicopter:** height by keys, shown by the shadow; the picture pulls back while flying. It can be stolen at the police station, the clinic, the airfield and the military base.
- **Seaplane:** like the one in your pictures: high cream wing with coloured tips, red body, propeller, two floats, tied to a wooden pier.
  - W and S are gas and brake, A and D steer on the water and turn in the air, Space climbs, Ctrl sinks. It takes off by itself once it is fast enough; too slow in the air, it sinks.
  - It flies low over roads and roofs at the same pixel size as the cars, as in your picture. Its shadow on the ground moves away from it with height, which is how you read the height. The picture pulls back only when it flies high (M).
  - It lands on any open water. On land it can only slide to a stop on its floats, with damage (M). High buildings, masts and the water at a steep angle destroy it.
  - Three landing places: Old Beach pier, the Docks and the outer island. Paints differ by owner, and one belongs to smugglers.
- **Weapons:** fists, bat, knife, pistol, revolver, SMG, shotgun, rifle. Bought, found, or taken from the fallen. Only pistol, revolver and SMG from a car.
- Armour vest, health from food and the clinic.

## 6. The town

About 1300 x 800 m, ten times Port Ember, on a coast with a bay and two small islands.

| District | What it is for |
|---|---|
| Old Beach | start; shops, pier, motel, first safe house |
| Palm Rows | homes with yards, pools and driveways |
| The Strip | divided highway, diners, car dealers, neon signs |
| Downtown | offices, bank, **police station**, clinic |
| Docks | containers, warehouses, smugglers, ship yard |
| Mangrove Flats | trailers, swamp roads, dirt tracks, jumps |
| Airfield and base | small airfield; the military behind a fence |

**The police station** is a place, not just a building: front desk, cells, weapon store, yard with patrol cars, helicopter on the roof.
- You wake up there after an arrest and walk out through the front door.
- Patrol cars start from it and go back to it. A smaller post stands at the Docks (M).
- The front desk is open to everybody. Behind it is forbidden: going there, or stealing from the yard, gives stars at once.
- Weapons taken at an arrest lie in the weapon store. Getting them back by break-in is a job of its own (M).

**Rooms you can enter** (M: nine kinds, reused with other furniture): gun shop, clothes shop, two sorts of store, diner, motel room or safe house, warehouse, respray garage, police station. The roof disappears when you walk in. Police can follow you inside.

## 7. Money and jobs

- **Income:** robbing people and tills, delivering wanted cars to the docks, side jobs, missions.
- **Spending:** weapons, armour, clothes, respray and repair, three more safe houses with garages.
- **Side jobs from phone boxes:** steal a certain car, getaway driver, delivery, taxi, street race, boat smuggling, mail flight by seaplane, gang job. Each is a data file with places and rewards, so new ones need no new code.

## 8. Story (M: a proposal)

You are a courier who opens the wrong parcel, a small nod to Hot Parcel. It belongs to the Docks gang, and working off the debt leads through all three gangs to the person who sent it. Dry humour, short dialogues, no voices.

| # | Mission | Teaches |
|---|---|---|
| 1 | Wrong Parcel | walking, driving, losing one star |
| 2 | Borrowed Wheels | stealing and delivering a car |
| 3 | Closing Time | robbing a shop, witnesses |
| 4 | New Shirt | description, clothes, respray |
| 5 | Low Tide | boat, smuggling at night |
| 6 | Two Wheels | motorbike chase through yards |
| 7 | Bad Neighbours | fight between two gangs |
| 8 | Road Block | getaway driver at three stars |
| 9 | Mail Flight | seaplane: take off, drop parcels, land at the island |
| 10 | Bird's Eye | stealing the helicopter from the police station |
| 11 | Return to Sender | finale with SWAT, and the military if it goes wrong |

## 9. Look and interface

**Picture**
- One pixel is 7.5 cm of ground, half of Hot Parcel's. A car is about 60 pixels long and a person about 18 high, so weapons and clothes can be read. The picture is shown three times enlarged at 1440p and twice at 1080p.
- Flat colours in two or three steps, no dot pattern, thin dark outline, purple shadows, warm asphalt, turquoise water. Night, rain and storm come along from Hot Parcel. Snow does not (M).
- Movements of people run at 12 steps per second, so they look like drawn frames.
- All buildings, signs, cars and names are our own. The reference pictures give the direction only.

**Interface: new, without panels**
- While playing, everything sits directly on the picture with a dark outline: heart and health bar, cash in green, stars, weapon with ammunition, round minimap. Parts that do not matter right now fade out.
- Weapon wheel: small cards in a ring over the darkened, slowed game, name in the middle.
- Phone: contacts, jobs, map, camera, settings.
- **Dialogue** like your example: a wide cream box with a thin dark outline at the bottom, the name on a small tab with a striped edge, a pixel portrait on turquoise, dark pixel letters that appear one after another, a small pink arrow for "next".
  - The game stays visible behind it. Controls are explained by the person speaking ("W for gas, A and D to steer"), not by a help screen, and gamepad players read their own buttons.
  - Lines can wait for you to do something, such as getting in, and come up while driving or flying without stopping the game.
  - Texts are data files with speaker, mood of the portrait and line. Names, faces and lines are our own.
- Cream belongs to small things: dialogue, weapon cards, signs. Whole screens (shop, map, pause, options, title) are dark, each on its own.
- Short words in the picture for big moments, such as LOCKED UP after an arrest.

## 10. What we take along and what is new

| From Hot Parcel | Changes |
|---|---|
| Pixel camera | finer pixels, new outline and colour steps, pulling back |
| Car physics, tyre marks, engine sounds | more kinds, damage, motorbikes |
| Weather, time of day, lamps | new colours |
| Finding a way for police and traffic | rewritten: today it only knows straight streets in a grid |
| Town generator | rewritten: curved roads, plots, yards |
| F5 mod menu | stays as a cheat menu and for testing |

New: people with animation, walking, weapons, crimes and witnesses, search, districts that load in pieces, rooms, gangs, missions, dialogue, saving, the whole interface.

**Three technical decisions**
1. **The ground is geometry, not one painted picture.** At this fineness one picture would be about 17,000 x 11,000 pixels.
2. **The town loads in pieces of about 130 x 130 m** as separate scenes around a permanent one with the player, police and rules. The engine can already load scenes side by side in one physics world; whether it stays free of stutter at full speed gets measured in step 1, before the town is built.
3. **The road plan is one file** that produces road surface, markings, lights, signs, lanes and pavements for people together, so they always fit.

## 11. Steps

Every step ends with something you can play.

| Step | Playable at the end |
|---|---|
| **1. Test block** (built 2026-12-24) | One curved piece of highway and one junction in the final look, loaded in pieces. Walk, get into a car, drive. Decides look, pixel size and loading. |
| **2. Living street** (built 2026-12-24) | Traffic with rules and destinations, people, stealing cars, panic, the dialogue box. |
| **3. Weapons and damage** (built 2026-12-24) | All eight weapons, weapon wheel, hits, burning cars, blood option. |
| **4. Police** (built 2026-12-24, after step 5; police boats came with step 6) | Crimes, witnesses, six stars, search areas, description, SWAT, military. |
| **5. The town** (built 2026-12-24, before step 4) | All districts, rooms, police station, shops, money, clothes, respray, saving, full interface. |
| **6. Bikes, boats, aircraft** (built 2026-12-25) | All vehicles, seaplane, police boat and helicopter. |
| **7. Gangs and jobs** | Three gangs, eight kinds of side jobs. |
| **8. Story** | Eleven missions with dialogue. |
| **9. Finish** | Balance, music and sounds, speed, release folder. |

After step 4 it is a real game in one district. Steps 6, 7 and 8 can swap places. If something has to go, the story is the cheapest to shorten, and the town can grow later, because it consists of pieces.

## 12. Where it can go wrong

- **Filling the town** is the largest part. A generator places the ordinary, and each district gets about ten places made by hand. If that looks empty, a smaller, fuller town is better than a large one.
- **Traffic jams and stuck cars** are typical for real rules. Stuck cars solve themselves out of sight, and a short automatic test counts jams.
- **Fair police:** they must only know what somebody saw. A test view shows what each officer knows.
- **Flying needs the town faster** than driving does. The seaplane's top speed is set by what loads without stutter, which step 1 also measures. Result: at 80 m/s, more than twice the fastest car, pieces were ready about 180 m ahead and the longest frame was 9.6 ms, so loading does not limit the seaplane.
- **Readability:** you behind roofs, trees and wires. Things in front of you become see-through, as in your second picture.
