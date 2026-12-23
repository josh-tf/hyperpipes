Flux limits stay with the player who typed them, and blueprints keep the limits of the pipes and valves in them. Beta: keep a backup of your saves.

## Fixed

- **Flux pipes from a blueprint lost their limit:** they ran at 1,200 m³ a minute, whatever they were set to. Blueprints now keep the limit of every Flux pipe in them.
- **Hyper Valves and Overflow Valves from a blueprint were fully open:** they now keep their limit, and the Overflow Valve keeps how full it waits for.
- **One player's Flux limit changed another's:** a new Flux run started at the last limit anyone on the server typed. Each player now has their own.
- **A typed decimal came out ten times larger:** 1200.5 became 12,005. The limit window now rounds to the nearest whole number, and still reads 1,200, 1.200 and 1 200 as 1200.

A blueprint saved before this version has valve limits in it, but no Flux limits and no Overflow Valve percentages: load it in the designer, set those and save it again.

## New

- **Pipe details:** a button in the Flux window opens the game's own pipe window, with the flow reading and the flush buttons.

## Install

Use [Satisfactory Mod Manager](https://smm.ficsit.app/) and search for Hyperpipes. For a manual install, download the zip for your platform (`Hyperpipes-0.3.2-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperpipes`. `Hyperpipes-0.3.2.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client.
