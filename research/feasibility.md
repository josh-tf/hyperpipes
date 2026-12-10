# Can pipes go faster than 600 m³/min?

Test of 2026-12-10, with `PipeFlowTest/` on a Linux dedicated server (30 ticks a second). Full log:
[pipe-flow-test-2026-12-10.log](pipe-flow-test-2026-12-10.log).

## Setup

The mod builds 15 rigs high above a new game: an endless source → 29 m Mk.2 pipe → cross junction → 29 m Mk.2 pipe
→ an endless drain, all level. Each tick it refills the source, empties the drain, and counts both. It rewrites
the pipes' and junction's `FFluidBox::FlowLimit` (and the pipe's `mFlowLimit`) every tick, and in some rigs also
grows each box's `MaxContent` in step with the limit. The figures are from 30 s windows after a 40 s warm-up.

## Results (m³/min, steady across three windows)

| Flow limit | Limit only | Limit + volume scaled |
| --- | --- | --- |
| 600 (vanilla) | 600 | – |
| 1,200 | 1,200 | 1,200 |
| 3,000 | 3,000 | 3,000 |
| 6,000 | 6,000 | 6,000 |
| 12,000 | ~10,000 | 12,000 |
| 30,000 | ~10,000 | 30,000 |
| 60,000 | ~10,000 | 60,000 |

- Pipe only, no junction, 6,000 limit: 6,000.
- 6,000 pipes through a vanilla junction (junction limit left at 600): **600**.
- Fed and drained match within 0.1 %, and the per-second figures stay within 1 % of the average once the volume
  is scaled (the unscaled 10,000 cap wobbles by about 4 %).

## What this means

1. **Raising the flow limit works.** The game's fluid simulation honours `FlowLimit` up to 6,000/min as it is.
2. **Above about 10,000/min the box volume caps it.** Grow each box's `MaxContent` with the limit (×limit/600) and
   it held exactly at 60,000/min, the highest tested. A box can only pass so much of its own content per tick.
3. **Every junction in the run must be a Hyper one** (or have its limit raised): one vanilla junction pins the whole
   run to 600. Pumps and valves have their own limits too and will need the same treatment (not tested).

## Height and pumps (second run, same day)

Rigs with the drain above or below the middle part, and a Mk.2 pump (55 m head, no-power rule on) as the middle
part. `-PipeFlowSet=2` and `3` on the server command line pick these rigs. Log:
[pipe-flow-test-height-pumps-2026-12-10.log](pipe-flow-test-height-pumps-2026-12-10.log).

| Rig | Limit | Result |
| --- | --- | --- |
| Up 5 m / 20 m, source with 10 m head | 600 and 60,000 (volume scaled) | full rate |
| Up 10 m / 20 m / 40 m, no head, no pump | 600 | 0 (as in vanilla) |
| Down 20 m | 600 and 60,000 (volume scaled) | exactly the limit: gravity doesn't push past it |
| Mk.2 pump, up 40 m | 600 | 600; pointed the wrong way: 0 |
| Mk.2 pump, level or up 40 m | 6,000, pump limit raised | **600** |
| Same, pump ports switched to plain pipe ports | 6,000 | 600, still lifts 40 m |

- **Height behaves as in vanilla at any speed.** Head lift decides whether fluid gets up; the flow limit decides
  how fast. Nothing new is needed for gravity or downhill runs.
- **The vanilla pump caps at 600 by itself.** Every tick, before the simulation runs, it resets its own
  `mDefaultFlowLimit` and its box's `FlowLimit` to 10 m³/s. The test raised them again on its own tick, which runs
  after the simulation, so the raise never took effect. A Hyperpump has to set them right after the pump's own
  `Factory_Tick` (a subclass that calls `Super` and then sets them), before the simulation reads them. Not yet
  shown to work.
- With the volume scaled, a capped pump feeding a big pipe takes minutes to fill it. Expect slow filling wherever
  the flow into a fast pipe is slow.

## Pump fix and a head-lift problem (third run, same day)

`-PipeFlowSet=3`, `4`, `5`. Log: [pipe-flow-test-pump-fix-2026-12-10.log](pipe-flow-test-pump-fix-2026-12-10.log).
The pump fix is an SML after-hook on `AFGBuildablePipelinePump::Factory_Tick` that puts back `mDefaultFlowLimit`
and the box `FlowLimit`, which is what a Hyperpump subclass would do after `Super::Factory_Tick`.

| Rig | Result |
| --- | --- |
| Hooked Mk.2 pump, 60,000 limit, volume scaled, level or up 40 m | **60,000** |
| Hooked pump, 6,000 limit, volume not scaled | ~5,000 (the pump's 5 m³ box caps it, as junctions do unscaled) |
| Volume scaled, **no pump**, up 10 m / 40 m | **60,000** (vanilla: 0) |
| Hooked pump, volume scaled, up 100 / 150 / 300 m | 60,000 (rated head 55 m) |
| Volume scaled, overfill kept at vanilla m³, no pump, up 10 m | 0, as in vanilla |
| Same, level | 59,250 |
| Same, pump up 100 m | 0, as it should be |
| Same, pump up 40 m | ~100 and unsteady: **too weak** |

- **The pump fix works.** Re-applying the limit after the pump's own tick lifts its cap to 60,000/min.
  pipemk3 hooks `UpdateDefaultFlowLimit` instead (see [other-mods.md](other-mods.md)).
- ~~Scaling the volume breaks head lift.~~ **Retracted after Sets 6 and 7, below:** this only happened with one
  giant pipe spanning the whole climb.

## Head lift in multi-piece climbs (Sets 6 and 7)

Logs: [pipe-flow-test-set6-2026-12-10.log](pipe-flow-test-set6-2026-12-10.log),
[pipe-flow-test-set7-2026-12-10.log](pipe-flow-test-set7-2026-12-10.log). Each run is cut into 4 straight pipe pieces,
as a real build would be. Scaled = 60,000/min with `MaxContent × 100` and the overfill % left alone.

| Climb (4 pieces) | Vanilla 600 | Scaled 60,000 |
| --- | --- | --- |
| No pump, up 10 m | 600 | 60,000 |
| No pump, up 20 m / 40 m | 0 | 0 |
| Mk.2 pump, up 70 m | 600 | 60,000 |
| Mk.2 pump, up 100 m / 150 m | 0 | 0 |

- **Scaled pipes hit exactly the same height limits as vanilla.** Plain volume scaling is the answer; the
  overfill needs no compensation.
- Holding the overfill at its vanilla m³ (Set 6) made scaled pipes *weaker* than vanilla (no 10 m climb, no 70 m
  pump lift), so don't do that.
- Absolute heights here are higher than the game's ratings (a 55 m pump lifting 70 m, 10 m with no pump) because the
  rig's source keeps its pipe at full overfill. That applies to vanilla and scaled alike.
- Open: a single very long scaled pipe climbing in one piece still over-lifts (Sets 4/5). If that matters in play,
  cap Hyperpipe piece length or scale the volume per metre of length rather than per piece. Worth one check in game.

## Not covered yet

- One long scaled pipe climbing in a single piece over-lifts; check whether real pipe lengths make it matter.
- Real machine ports: Teleport Logistics found that `Factory_PullPipeInput`/`PushPipeOutput` move at most 600/min
  whatever the port's limit, so buildings at the ends set their own pace (fine for machines, matters for buffers).
- Faster than 60,000/min (a Flux pipe at 120,000 or 240,000), and a client host at 60+ fps.
- Bigger boxes mean more fluid held in a pipe (a 29 m Mk.2 run at 60,000/min holds ~3,850 m³), so a run takes
  longer to fill and the flow indicator reads differently.

## The mod itself, 0.1.0 skeleton (Sets 8 to 10)

Log: [mod-0.1.0-set8-2026-12-10.log](mod-0.1.0-set8-2026-12-10.log). Rigs built from the packaged mod's own classes
(`Build_HyperpipeMk1..6`, `Build_Hyperjunction`, `Build_Hyperpump`) with no test overrides, 4-piece runs.

- **First build: Mk.1 passed 1,120 and Mk.2 2,389 through a Hyperjunction.** The junction had 100x vanilla volume
  (1,000 m³, sized for 60,000) and never filled at low flow, so the pipes after it ran short (Set 9: 1x to 20x all
  exact at Mk.1; Mk.6 still exact at 10x).
- **Fixed size instead:** junction 10x and pump 20x, a 100 m³ box each. A box passes about 1,000 m³/min per m³ of
  volume at 30 Hz: the pump at 10x (50 m³) capped Mk.6 at 50,246 level and nearly stopped it climbing 40 m. At 100x
  the pump fell short at Mk.1 the same way the junction did; 20x and 40x were exact everywhere (Set 10).

Final check, after the fix:

| Rig | Result |
| --- | --- |
| Mk.1 to Mk.6 through a Hyperjunction, level | exact: 1,200 / 2,400 / 6,000 / 15,000 / 30,000 / 60,000 |
| Hyperpump, level: Mk.1 / Mk.2 / Mk.6 | exact: 1,200 / 2,400 / 60,000 |
| Hyperpump up 40 m: Mk.1 / Mk.6 | exact: 1,200 / 60,000 |
| Mk.6 + Hyperpump up 100 m, Mk.6 junction up 20 m | 0, as vanilla |
- Ceiling to remember: 100 m³ boxes give about 100,000/min at 30 Hz, enough for Mk.6. A faster Flux needs bigger ones.

## The Flux (Set 11, 2026-12-10)

The Flux pipe (`Build_HyperpipeMk7`) with each run set through the mod's own `AHyperpipesSubsystem::SetRunLimit`, called by
name on one pipe per side of the junction or pump, as the flow window does. Four pieces per run; the other three have to
follow. Log: `mod-0.1.0-set11-flux-2026-12-10.log`.

| Rig | Every piece's limit | Delivered |
| --- | --- | --- |
| Set 600, junction, level | 600 | 600 |
| Set 15,000, no middle, level | 15,000 | 15,000 |
| Set 60,000, junction, level | 60,000 | 60,000 |
| Set 60,000, pump, up 40 m | 60,000 | 60,000 |

Each piece's box was rescaled with its limit (9.6 m³ at 600, 962 m³ at 60,000, as the tiers). The "default" rig also ran
60,000 rather than Mk.1's 1,200: a new Flux takes its run's limit on the tick after it is built, which here came after the
other rigs had been set, so it took the last limit typed, as designed. The first build crashed reading a pipe's ends while it
was still spawning; the build event is now handled a tick later.

## Pipe volume for fill time and climbs (Sets 12 and 13, 2026-12-10)

Pipes used to hold up to 100x vanilla (962 m³ per Mk.6 piece), so a run fed by a 600 m³/min machine took many minutes to fill
before it delivered or a pump showed any head lift. Each piece now holds `max(vanilla, limit x VolumePerLimit)`.

- **0.12 (twice the level-flow need): level runs fine, climbs not.** Fed at 600 m³/min (Set 12, `PipeFlowTest`), every level
  run delivered within about 12 s. But a Hyperpump climb gave two thirds of the tier: Mk.6 up 40 m 40,152, up 20 m 49,169
  (also found by the Hyperspawner session).
- **The rig matters.** `PipeFlowTest`'s sink empties its box every tick, which sucks fluid up a climb and hides this. Set 13
  uses real Hyperspawner fluid spawners and sinks instead (`~/scratch/hyperpipes-test/fluidtest`, from the Hyperspawner
  session's rig): the sink takes only what arrives, as a machine does.
- **Volume is what a climb needs, not pump pressure or pump size.** Mk.6 up 40 m (m³ per pipe piece → delivered): 120 → 40,152;
  250, 300, 400, 500, 962 → 60,000. A 500 m³ pump box changed nothing. At 48 m (the pump's limit is 50): 250 gave the full rate
  with the pipes after the pump 129% full of their 140% maximum, 400 at 116%. `VolumePerLimit` is 0.4 (400 m³ for Mk.6).

Final check, the mod's own volumes, Hyperspawner spawner at unlimited into a sink:

| Rig | Delivered (m³/min) |
| --- | --- |
| Hyperpump up 48 m, 4 pieces each side: Mk.1 to Mk.6 | 1,200 / 2,400 / 6,000 / 15,000 / 30,000 / 60,000 |
| Mk.6 Hyperpump up 20 m; up 48 m in 2 steep pieces | 60,000; 60,000 |
| Hyperjunction level: Mk.1 / Mk.6 | 1,200 / 60,000 |

A Mk.6 run of 8 pieces plus a pump now holds about 3,300 m³ against 7,800 before: fed at 600 m³/min it fills in about 5½
minutes instead of 13. A shorter run, or one fed by several machines, fills proportionally faster.
