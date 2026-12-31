# Example map: co_example_objectives

Objectives. A three-step mission: turn on the power, take the keycard, open the security door. The objectives show in the panel at the top left, and the mission ends 5 seconds after the last one. Every setup has a label on the wall next to it and an INFO button that opens a box with the entities and keys it uses. Open the `.map` in your editor to see how it is built.

SBO docs: trigger_objective.

## Entities

`trigger_objective` (3), `item_pickup`, `player_hasinventory` as a button **Master**, `func_door`, `multi_manager`, `game_text`, `game_end`

## Files

| File | Where it goes | What it is |
|---|---|---|
| `co_example_objectives.map` | your editor (Valve 220 format) | the map source |

## Textures

The worldspawn `wad` key is `halflife.wad;anzymut.wad;roux.wad;co_escape.wad;sbo_tools.wad`. The map's textures come from `anzymut.wad`, `roux.wad` and `co_escape.wad` in `syndicate/`; `halflife.wad` (in `valve/`) only gives the tool textures `ORIGIN`, `AAATRIGGER` and `sky`.

## Compiling

The map compiles with [ReSDHLT](https://github.com/MisterCalvin/ReSDHLT/releases), [SDHLT](https://github.com/seedee/SDHLT/releases) or [VHLT](https://github.com/twhl-community/VHLT-V34). These are the commands for ReSDHLT and SDHLT. The VHLT tools are named `hlcsg`, `hlbsp`, `hlvis` and `hlrad`:

```
sdHLCSG -chart co_example_objectives
sdHLBSP -chart co_example_objectives
sdHLVIS -chart co_example_objectives
sdHLRAD -bounce 2 -chart co_example_objectives
```

See [Editor setup](https://sbo.sbotnas.io/mapping/getting-started/editor-setup) and [Compiling](https://sbo.sbotnas.io/mapping/getting-started/compiling) in the SBO docs for more info about setting up your editor.

Worldspawn sets `MaxRange` `100000`.
