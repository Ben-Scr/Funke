# CubeRush regression lessons

These are problems encountered while building CubeRush. Use the checks that apply to the current game.

## Presentation and gameplay

- Keeping the whole game in the court scene tied the menus to the map. Give the menu and match separate lifetimes. Test entry, cancellation, exit and a second match, including cursor release and session teardown.
- A background image and pre-rendered shop poses could not deliver the requested live courtyard or rotating preview. Inspect the actual scene, rotate the player and change the selected item. Check hand contact and model identity in the shop, first person, bots and multiplayer.
- A row of previews looked scrollable before drag selection worked. Test tap, swipe and wheel with the first and last items and confirm the centered item matches the preview and action.
- Menu selections could change visually while the game still used defaults. Exercise equip, replacement, unequip, a cold restart, joining a room and respawning. Verify the selected item in the match and on a second client. Exercise both scope modes, every throwable and the disabled choice.
- A flat impact and a shared shot effect made different items hard to distinguish. Check motion, world placement, overlap and cleanup for simultaneous effects. Check death feedback from the defeated player's own camera as well as a bystander's.
- Team checkmarks originally only displayed membership. Test both switches, a full destination including bots, and a vacancy after a player leaves. The host checks capacity. Drive the checkmark from confirmed state. Follow player identity across seat changes for stats, chat and loadout.
- Increasing player capacity left assumptions about six slots in checks. Review all per-player pools, packet fields, spawn points, UI rows and tests. Distinguish the human connection limit from total participants. Test a full roster on each new layout.

## Mobile alignment

Desktop touch simulation missed a 76 px crosshair offset on a 2424 × 1080 phone. The camera and hover ray used the full viewport while the HUD inherited the safe area. Compare the rendered crosshair, scope dot and hit marker with the viewport center on hardware. Check both enemy and empty views. Recheck manual touch regions, chat scrolling and previews against the safe-area layout. See [Funke game UI](../../funke-game-ui/SKILL.md#camera-overlays-on-phones).

## Test reliability

- Interactive automation could capture the user's cursor. Use background input scripts with isolated preferences and disable pointer lock in headless browser tests. Verify normal play still captures and releases the cursor when intended.
- A timed browser launch reached the host before its listener opened. Poll readiness with a timeout. An early scripted switch during loading also missed the intended item. Wait for playable state and verify selection before testing the effect.
- A log parser assumed the equipment number was the last field. Parse named fields independently and check the current run. Label older evidence separately from fresh tests.
- A successful package check and simulated touch input did not prove the phone UI worked. Verify the signed package identity, installed build and real device rendering. Record physical coverage separately from build success.
