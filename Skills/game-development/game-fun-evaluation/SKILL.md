---
name: game-fun-evaluation
description: "Evaluate whether gameplay is enjoyable for its intended audience and run human playtests. Use before approving a new mechanic, core loop, vertical slice or release, when planning or summarizing a playtest, and whenever someone claims a game is or is not fun."
---

# Fun evaluation and playtesting

Ask "is it fun?" before a mechanic is approved, content is expanded or a playable milestone is called done. Working features, polish, retention numbers and content volume do not answer it. Fun depends on the audience: tension, mastery, discovery, expression, relaxation and social play are all valid goals. Do not push combat, speed or constant rewards into a game that does not need them.

## State the intended experience

Write who should enjoy which activity, under which conditions, and why. Define the signals that would show the hypothesis is wrong before testing. Keep the user's approved design; ask before a major redesign.

## Play before expanding

1. Build the smallest representative loop. More content does not fix a weak loop.
2. Play as a new player with no debug shortcuts: first interaction, first real decision, one full loop, repeated loops, failure and recovery. Cover the intended difficulty and input devices. Record build, seed, settings and duration.
3. Where possible, bring in consenting players from the target audience. Do not coach them unless onboarding is the thing under test. Ask neutral questions: What did you enjoy? What felt tedious or unfair? What would you do next? Would you play another round? Let them stop when they want.
4. Keep four things apart in the notes: observed behaviour, what players said, design hypotheses, and your own judgment.
5. Find the biggest friction point, make one small reversible change, test it against the baseline under the same conditions and keep it only if the evidence supports it.

Scripted input can show that mechanics work and how long they take. It cannot experience fun. Never write player feedback that no player gave, and never claim to have enjoyed the game yourself.

## Running a playtest

- Define tasks, hypotheses and what a representative session is.
- Record completion, failures, points of confusion and performance. Keep observations apart from opinions.
- Rank the fixes, apply them and test again.

## Rubric

Rate each relevant dimension strong, mixed, weak or not observed, with evidence:

- **Agency:** choices have consequences the player understands. No fake choices or required busywork.
- **Core loop:** still satisfying on the tenth cycle.
- **Game feel:** responsive controls; feedback that is readable and in proportion.
- **Challenge:** difficulty fits the intended experience; failure is understandable and recovery fair.
- **Pacing:** calm by design is different from waiting, repeated travel or grind.
- **Variety and depth:** mechanics interact; novelty is more than cosmetic or numeric.
- **Motivation:** players know their goals and have a reason to pursue them.
- **Onboarding:** mechanics are discovered without permanent instruction clutter.
- **Accessibility:** intended challenge is separate from needless barriers.

Do not replace the evidence with a numeric fun score. Time spent is not enjoyment, and manipulative retention tactics are not a design goal.

## Verdict

- **PASS:** playtest evidence from the target audience supports the intended experience and no critical blocker remains in the tested scope. State sample size and limits.
- **FAIL:** evidence contradicts the intended experience or shows a critical blocker. Fix it or get explicit approval for a changed scope. Polish does not hide it.
- **NOT VERIFIED:** no adequate human evidence, no runtime, or too little coverage. Design review and automated tests support a provisional hypothesis only. Reversible work may continue; the game is not called verified fun or release ready without a recorded exception.

For a purely technical change, check whether it affects the player experience and reuse earlier evidence that is still valid.

## Report

Intended audience and experience; build and conditions; observed evidence; number of human testers (zero if none); rubric findings; the biggest friction; changes and retest results; remaining risks; the answer to "is it fun?" as PASS, FAIL or NOT VERIFIED.

## In Funke

Agent-driven runs (`funke test`, `funke run --input-script=…`) prove the loop works end to end; they are the functional half only. Hand the user a short play checklist for the human half, as `funke-make-a-game` asks in its hand-off step.

## Related skills

`game-design`, `game-feel`, `game-balancing`, `game-genres` (genre fun probes), `game-onboarding`, `game-testing`, `game-production`.
