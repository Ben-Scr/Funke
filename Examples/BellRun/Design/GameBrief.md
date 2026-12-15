# Bell Run

Roll a striped ball down a wooden pier and ring three brass bells to light the lighthouse. Each bell plays a higher note. Hit one gently for a wobble or build up speed and send it swinging.

**3D sample proposal** · PC · Third-person chase camera · One 60–90 second course

![A striped ball approaches the second bell on a timber pier. One of three HUD bells is lit.](Concept.png)

This [gameplay mockup](ConceptPrompt.md) sets the camera and material direction. In the playable course, place the third bell just beyond the distant ramp and keep the beacon dark until the last strike. See the [visual guide](DesignLanguage.md) for the HUD and lighting.

## One run

| Section | What the player does | What to inspect in Funke |
| --- | --- | --- |
| 1 · The dock | Roll straight into the first low bell. Its swing opens a path forward, with room to pass on either side. | A sphere collider and dynamic rigidbody turn steering forces into visible rotation. A limited hinge lets the bell swing back under gravity. |
| 2 · The bend | Bank off the outside rail or cut the corner. Line up with the second bell on the inside of the bend. | The same ball responds differently to friction on the deck and bounce on the rail. The camera follows the curve without inheriting the ball's spin. |
| 3 · The landing | Roll up a shallow ramp and hop into the last bell. A longer run-up gives the ball enough speed to reach it without a manual jump. | A launch off the ramp shows momentum and gravity. Landing on the wide deck gives room to turn back after a miss. |

Use **WASD** or **arrow keys** to steer relative to the camera. **Space** hops while grounded. **R** restarts the full run. Start directly on the pier, with the first bell in view.

Each bell counts once. On the first strike, fill its HUD icon, play a note, scatter a few sparks and move the checkpoint to a safe spot just beyond the bell. Later hits still swing the bell. If the ball passes an unlit bell, briefly point back to it. Leave room to turn around and try again.

Falling into the water returns the ball to the last checkpoint at rest, keeping all lit icons. With all three bells rung, light the beacon, play the three notes together and offer **Roll again**. No lives, countdown, enemies or level selection.

## Sample structure

One editable scene with a player, camera, pier, water reset trigger and lighthouse. Reuse a single bell prefab with a hinged body, impact sound, particles and a checkpoint marker. Keep the physical response separate from the one-time reward so repeated hits cannot finish the course early.

| Proposed data asset | Entries | Adjustable values |
| --- | --- | --- |
| BallSettings | Harbor ball | Acceleration, speed limit, hop impulse |
| BellSettings | Low, middle, high | Note, swing limit, damping |

## First playtest

Check that a new player can spot the next bell without a waypoint, hear and see the difference between a tap and a full-speed hit, recover a missed bell and finish without needing a precise jump. Verify that restarting resets the bells, checkpoint, HUD and beacon.

The course length and ramp speed are design targets. Tune both in play.
