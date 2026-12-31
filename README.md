# Hyperpipes

![Hyperpipes](docs/media/banner.png)

[![Get it on ficsit.app](https://img.shields.io/badge/Get%20it%20on-ficsit.app-f28a1e?style=for-the-badge)](https://ficsit.app/mod/Hyperpipes)

An unofficial [Satisfactory](https://www.satisfactorygame.com/) mod, a companion to [Hyperbelt](https://github.com/josh-tf/hyperbelt): higher capacity pipes in seven additional tiers. Mk.1 to Mk.6 carry from 1,200 up to 60,000 m³ of fluid a minute by default (each tier's limit is a setting), and you type the Flux's limit into each run. Junctions, a pump, valves and fluid buffers keep up with all of them.

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers. In beta.

**Why it keeps up.** Raising a pipe's flow limit isn't enough on its own: each piece of pipe can only pass so much fluid per tick for the fluid it holds, and the game's junctions, pumps and fluid buffers cap a run at their own vanilla limit (a buffer fills and drains at 600 m³ a minute). Hyperpipes sizes each piece for its tier's rate (never smaller than vanilla), gives the Hyperjunction, T-Junction, Hyperpump and Hyper Fluid Buffers the 60,000 limit and room to match, and keeps the pump's limit from being reset each tick. Every rate below was measured on a dedicated server, level and climbing.

## Get started

1. Research the **Hyperpipes** tree in the MAM, one tier at a time. Mk.1 also unlocks the Hyperjunction, Hyper T-Junction, Hyperpump, Hyper Valve, Hyper Overflow Valve and Hyper Fluid Buffers.
2. Build them from the build menu's **Hyperpipes** and **Hyperpipe Fittings** sections, after the Mk.2 pipes in Logistics. Prefer them in one place? Pause menu > **Mods** > **Hyperpipes** > **Show in the Hyper build menu tab** moves them to their own **Hyper** tab, shared with the other Hyper mods when installed.

**Upgrading.** Build a Hyperjunction, Hyper T-Junction, valve or Hyper Fluid Buffer straight over the vanilla part it's based on: its pipes and fluid stay, and a valve keeps its limit. Aim at a buffer's side, as its top is for stacking. A Hyper Valve and an Overflow Valve can replace each other too. Pipes upgrade the same way, as the game's do. Pumps can't be built over yet: dismantle those first.

| Tier | Default limit | Research (MAM) | Pipe |
| --- | --- | --- | --- |
| Mk.1 | 1,200 m³/min | 100 Alclad Aluminum Sheet, 200 Plastic, 25 Computer | 1 Alclad Aluminum Sheet, 1 Plastic |
| Mk.2 | 2,400 m³/min | 200 Alclad Aluminum Sheet, 100 Aluminum Casing, 50 Computer | 1 Alclad Aluminum Sheet, 1 Rubber |
| Mk.3 | 6,000 m³/min | 50 Supercomputer, 50 Turbo Motor, 50 Fused Modular Frame | 1 Alclad Aluminum Sheet, 1 Heat Sink |
| Mk.4 | 15,000 m³/min | 100 Ficsite Trigon, 50 Time Crystal, 25 Superposition Oscillator | 1 Ficsite Trigon, 1 Time Crystal |
| Mk.5 | 30,000 m³/min | 100 Dark Matter Crystal, 25 Pressure Conversion Cube, 25 Neural-Quantum Processor | 1 Ficsite Trigon, 1 Dark Matter Crystal |
| Mk.6 | 60,000 m³/min | 50 Singularity Cell, 50 Neural-Quantum Processor, 100 Fused Modular Frame | 1 Ficsite Trigon, 1 Singularity Cell |
| Flux | 600 to 60,000, per run | 100 Singularity Cell, 100 Neural-Quantum Processor, 200 Fused Modular Frame | 1 Ficsite Trigon, 1 Singularity Cell |
| Hyperjunction | 60,000 m³/min | with Mk.1 | 4 Alclad Aluminum Sheet, 4 Plastic |
| Hyper T-Junction | 60,000 m³/min | with Mk.1 | 3 Alclad Aluminum Sheet, 3 Plastic |
| Hyperpump | 60,000 m³/min, 50 m lift | with Mk.1 | 4 Alclad Aluminum Sheet, 1 Turbo Motor, 1 Computer |
| Hyper Valve | 0 to 60,000 m³/min, as you set it | with Mk.1 | 4 Alclad Aluminum Sheet, 4 Rubber |
| Hyper Overflow Valve | 0 to 60,000 m³/min, once what feeds it is full | with Mk.1 | 4 Alclad Aluminum Sheet, 4 Rubber, 1 Computer |
| Hyper Fluid Buffer | 400 m³, fills and drains at 60,000 m³/min | with Mk.1 | 10 Alclad Aluminum Sheet, 10 Plastic |
| Hyper Industrial Fluid Buffer | 2,400 m³, fills and drains at 60,000 m³/min | with Mk.1 | 20 Alclad Aluminum Sheet, 20 Plastic, 2 Computer |

Pipe costs are per piece, scaled by length as the game's own pipes are.

**Settings.** Each tier's limit (600 to 60,000 m³ a minute) and each Hyper buffer's capacity (100 to 20,000 m³, and 100 to 100,000 for the industrial one) are per-save sliders under **Mod Savegame Settings** in the pause menu, in a Hyperpipes section. The tables show the defaults. A change applies to every pipe or buffer straight away; lowering a capacity spills what no longer fits.

**Costs.** The save has one more setting, **Research and build costs**, under pause menu > **Mod Savegame Settings**. It applies straight away, to every player:

- **Standard:** the costs above. Changes other mods make to them, such as ContentLib patches, are kept.
- **Early game:** parts you can make much sooner, in the table below.
- **Free:** no parts needed. Research is still done in order.

| Early game | Research (MAM) | Pipe |
| --- | --- | --- |
| Mk.1 | 100 Copper Sheet | 2 Copper Sheet |
| Mk.2 | 200 Copper Sheet, 50 Plastic | 2 Copper Sheet, 1 Plastic |
| Mk.3 | 100 Steel Beam, 100 Plastic | 1 Steel Beam, 1 Plastic |
| Mk.4 | 50 Encased Industrial Beam, 100 Plastic | 1 Encased Industrial Beam |
| Mk.5 | 100 Alclad Aluminum Sheet | 1 Alclad Aluminum Sheet |
| Mk.6 | 200 Alclad Aluminum Sheet, 100 Aluminum Casing | 1 Alclad Aluminum Sheet, 1 Aluminum Casing |
| Flux | 200 Alclad Aluminum Sheet, 100 Aluminum Casing | 1 Alclad Aluminum Sheet, 1 Aluminum Casing |
| Hyperjunction | with Mk.1 | 5 Copper Sheet |
| Hyper T-Junction | with Mk.1 | 4 Copper Sheet |
| Hyperpump | with Mk.1 | 5 Copper Sheet, 2 Motor |
| Hyper Valve | with Mk.1 | 5 Copper Sheet, 1 Rotor |
| Hyper Overflow Valve | with Mk.1 | 5 Copper Sheet, 2 Rotor |
| Hyper Fluid Buffer | with Mk.1 | 20 Copper Sheet, 5 Steel Beam |
| Hyper Industrial Fluid Buffer | with Mk.1 | 40 Copper Sheet, 20 Steel Beam |

Dismantling gives back what a building costs at the time, not what you paid.

![Hyperpipe Mk.1 to Mk.6 and the Flux](docs/media/lineup-pipes.png)

**The Hyperpipe Flux** has no fixed limit. Use a placed one (the interact key) and type a limit from 600 to 60,000 m³ a minute: every Flux pipe joined to it takes that limit, up to the next junction or pump. Your interact key or Esc closes the window, and **Pipe details** in it opens the game's own pipe window, with the flow reading and the flush buttons. Tab moves between its buttons and fields, and Enter or Space presses the button with the white outline. A Flux built onto a run takes that run's limit; one built on its own starts at the last limit you typed in (each player has their own). The save keeps each run's limit, and blueprints keep the limits of the Flux pipes, Hyper Valves and Overflow Valves in them.

![Hyperjunction, Hyper T-Junction, Hyperpump, Hyper Valve and Hyper Overflow Valve](docs/media/lineup-connectors.png)

**The Hyperpump** lifts fluid 50 m, as a Pipeline Pump Mk.2, at the full 60,000.

**The Hyper Valve** limits the flow through it to anything up to 60,000 m³ a minute, where the game's valve stops at 600. Use it (the interact key) and type a limit; 0 closes it. Fluid passes one way only, as through the game's valve.

**The Hyper Overflow Valve** stays shut until the junction, buffer or machine feeding it is full, then lets through up to the limit you set: put it on a junction's side branch and that branch takes only what the main line can't, which keeps the main line's machines supplied first. It looks back along the pipes in front of it to whatever feeds them. Its window also takes the fill to hold that at, 100% by default; lower it to start overflowing sooner, for instance to keep a buffer only partly full. It opens and closes over several seconds rather than at once, so it settles instead of flapping.

![Hyper Fluid Buffer and Hyper Industrial Fluid Buffer](docs/media/lineup-buffers.png)

**The Hyper Fluid Buffers** hold what the game's Fluid Buffer and Industrial Fluid Buffer hold (400 and 2,400 m³) unless you change their capacity in the settings, and fill and drain at up to 60,000 m³ a minute instead of the game's 600.

A machine's own pipe port still moves at most 600 m³ a minute, as in vanilla. Fast pipes pay off on trunk lines that gather many machines, extractors or packagers onto one run.

[Report a problem](https://github.com/josh-tf/hyperpipes/issues)

Use the same mod version on host and clients, and keep a backup of saves you test with.

## Works with

None of these are needed, but they work well together:

- **[Hypermachines](https://github.com/josh-tf/hypermachines)**: one pipe feeds a machine of the same tier.
- **[Hyperstorage](https://github.com/josh-tf/hyperstorage)**: its fluid tanks pass as much as the pipe on each port, so they keep up.
- **[Hypermonitors](https://github.com/josh-tf/hypermonitors)**: monitors show the real flow of every Hyperpipe, and how full it is.
- **[Teleport Logistics](https://github.com/josh-tf/teleport-logistics)**: Fluid Teleporters have no limit of their own: they move what the pipe carries.
- **[Hypertweaks](https://github.com/josh-tf/hypertweaks)**: its longer pipes, and pipes without supports, work with Hyperpipes too.

## Help translate

Versions after 0.2.0 follow your game's language. Hyperpipes comes in English, German, French, Italian, Spanish, Brazilian Portuguese, Polish, Russian, Ukrainian, Japanese, Korean, and Simplified and Traditional Chinese.

The translations are AI-made, so some lines may sound wrong. Fixes and new languages are welcome:

- **On GitHub:** edit your language's file in [translations](https://github.com/josh-tf/hyperpipes/tree/main/translations) and open a pull request. For a new language, copy `en.po` and fill in each `msgstr`.
- **By email:** send the English line and your better version to `satisfactory (at) josh.tf`.

## See also

Hyperpipes is part of **[the Hyper series](https://github.com/josh-tf/hyper-series)**. That page shows all the mods and how they work together.

- **[Hyperbelt](https://ficsit.app/mod/Hyperbelt)** ([GitHub](https://github.com/josh-tf/hyperbelt)): six tiers of belt and lift plus the Flux, up to 240,000 items a minute.
- **[Hypermachines](https://ficsit.app/mod/Hypermachines)** ([GitHub](https://github.com/josh-tf/hypermachines)): every production machine, extractor and generator in six tiers plus the Flux, up to 240,000 items a minute.
- **[Hyperdrones](https://github.com/josh-tf/hyperdrones)**: drone ports and drones in six tiers plus the Flux, with routes of many stops.
- **[Hypermonitors](https://github.com/josh-tf/hypermonitors)**: monitors for belts, pipes, machines, power and drone ports, and screens that list them all.
- **[Teleport Logistics](https://ficsit.app/mod/TeleportLogistics)** ([GitHub](https://github.com/josh-tf/teleport-logistics)): send items and fluids between distant factories, and travel between your outposts.
- **[Hypertweaks](https://ficsit.app/mod/Hypertweaks)** ([GitHub](https://github.com/josh-tf/hypertweaks)): 27 quality of life settings, all off until you change one.
- **[Hyperdepot](https://ficsit.app/mod/Hyperdepot)** ([GitHub](https://github.com/josh-tf/hyperdepot)): put items from the Dimensional Depot onto belts, and upload or restock with a key.
- **[Hyperspawner](https://ficsit.app/mod/Hyperspawner)** ([GitHub](https://github.com/josh-tf/hyperspawner)): item and fluid spawners and sinks, for testing.

## Development

```sh
bash scripts/build.sh
```

The banner, the pipe, connector and buffer lineups and the logo in `docs/media` come from `scripts/make-media.py` (renders) and `node scripts/make-banner.mjs` (layout).

[Models and lights](docs/models.md) · [Flow research and tests](research/feasibility.md)

`translations/` holds the text of the mod, one `.po` file per language. English comes from the source, so change it there and run `python3 scripts/localize.py`. To add a language, copy `en.po` to its code (`de.po`, `pt-BR.po`) and translate each `msgstr`. The build compiles them into the mod.

## Credits

Pipe, junction, pump and buffer models are the game's own, with per-tier markings and added lights on the pipes, junctions, pump and buffers. Satisfactory and FICSIT belong to Coffee Stain.
