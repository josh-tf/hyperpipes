# Other pipe mods (surveyed 2026-12-10)

Searched the full ficsit.app catalogue (1,839 mods) and GitHub. The community view is that pipes can't go past 600
m³/min, and no mod we found goes above 4,800/min. Most "faster pipe" mods cheat instead, by shrinking recipe fluid
amounts.

| Mod | Source | Max | Notes |
| --- | --- | --- | --- |
| PioneerPipelines | docs only | 1,200 | Mk.3-5 pipes, pumps, valve, junctions; reuses Fluid Extras meshes. Warns of "small fluctuations in the flow display". |
| PipelineMk3Plus | none, discontinued | 4,800 | Users reported "weird fluid behaviors" and broken buffer fill/drain rates. |
| pipemk3 (K.Mods) | github.com/Satisfactory-KMods/pipemk3, **no licence**, U8 era | 1,200 | The only one with source that really raises flow. Read it, don't copy it. |
| PipeTuner | mklierman/SatisfactoryMods, GPL-3.0 | – | Tunes volume, pressure and network physics (anti-slosh), not the cap. |
| PriorityPipes | same repo, GPL-3.0 | – | A junction that moves fluid itself in `Factory_Tick`. |
| Big Pipes, MegaPump | none | 10,000 / 1,200 | Can't see how. |
| AB_FluidExtras | public, attribution + same terms | vanilla | Junction shapes only. |

## Techniques worth knowing

- **pipemk3, pipes:** an after-hook on pipeline `BeginPlay` sets `MaxContent = length × multiplier` and
  `FlowLimit = mFlowLimit`. This matches our finding that volume must grow with the limit.
- **pipemk3, pumps:** hooks `AFGBuildablePipelinePump::UpdateDefaultFlowLimit` to set `mDefaultFlowLimit` to the
  fastest connected pipe's `mFlowLimit`, then `UpdateFlowLimitOnFluidBox`. This is the same cap we measured. Our
  after-`Factory_Tick` re-apply also works (60,000/min through a Mk.2 pump).
- **pipemk3, everything else:** forces one global `FlowLimit` in `GetFluidBox` on every attachment, reservoir and
  factory port. Avoid this: it changes vanilla balance and is the likely cause of the broken buffer displays.
- **PipeTuner:** the `AFGPipeSubsystem::RegisterPipeNetwork` after-hook sets per-network gravity, friction,
  density and viscosity, and the `FFluidBox::OVERFILL_USED_FOR_PRESSURE_PCT` / `PRESSURE_LOSS` globals. A lever to
  keep in reserve if fast pipes slosh. It saves each pipe's original volume, so its settings re-apply cleanly.
- **PriorityPipes / KMods valve:** custom attachments set their own box `FlowLimit` / move litres in `Factory_Tick`.
  This is a pattern for Hyper junctions and valves as our own classes.

## For Hyperpipes

- Own classes for every part (pipes, junctions, pumps, valves). Each sets its own limit and volume, so vanilla
  parts and balance stay untouched.
- Pumps: a subclass that re-applies its limit after `Super::Factory_Tick`, or a hook on
  `UpdateDefaultFlowLimit` limited to our pumps.
- Room to lead: nobody ships more than 4,800/min, and the one mod that tried got flaky.
