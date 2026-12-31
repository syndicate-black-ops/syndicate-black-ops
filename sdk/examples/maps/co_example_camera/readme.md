# Example map: co_example_camera

Shows how to put live cameras on screens. The four screens in the start room show live views from cameras around the map: a corridor with Feds on patrol, a moving lift, a yard with a 3D sky, and the start room itself. The left button turns the corridor camera off and on, and the right button switches screen 4 to the next camera. The doorway leads to everything you see on the screens, and another screen in the hall shows the start room. The INFO button opens a box with the entities and keys the map uses. Open the `.map` in your editor to see how it is built.

SBO docs: World screens.

## Entities

`point_camera` (4), `vgui_screen` (5) with **Camera**, `trigger_relay`, `multi_manager`, `trigger_changevalue`, `trigger_changetarget`, `point_worldtext`, `func_pendulum` with the yard camera on it (**Move with**), `func_train`, `monster_human_grunt`, `path_corner`, `env_static`, `env_sky`, `light_environment`

## Files

| File | Where it goes | What it is |
|---|---|---|
| `co_example_camera.map` | your editor (Valve 220 format) | the map source |

## Textures

The worldspawn `wad` key is `halflife.wad;anzymut.wad;roux.wad;co_escape.wad;sbo_tools.wad`. The map's textures come from `anzymut.wad`, `roux.wad` and `co_escape.wad` in `syndicate/` and `halflife.wad` in `valve/`, which also gives the tool textures `ORIGIN` and `sky`. The `env_sky` texture comes from `sbo_tools.wad`.

## Compiling

The map compiles with [ReSDHLT](https://github.com/MisterCalvin/ReSDHLT/releases), [SDHLT](https://github.com/seedee/SDHLT/releases) or [VHLT](https://github.com/twhl-community/VHLT-V34). These are the commands for ReSDHLT and SDHLT. The VHLT tools are named `hlcsg`, `hlbsp`, `hlvis` and `hlrad`:

```
sdHLCSG -chart co_example_camera
sdHLBSP -chart co_example_camera
sdHLVIS -chart co_example_camera
sdHLRAD -bounce 2 -moddir "C:\Program Files (x86)\Steam\steamapps\common\Half-Life\syndicate" -chart co_example_camera
```

`-moddir` is the path to your `syndicate` folder, where ReSDHLT finds the helicopter model to give it a shadow. If you use SDHLT or VHLT, leave `-moddir` and its path out.

See [Editor setup](https://sbo.sbotnas.io/mapping/getting-started/editor-setup) and [Compiling](https://sbo.sbotnas.io/mapping/getting-started/compiling) in the SBO docs for more info about setting up your editor.

Worldspawn sets `MaxRange` `100000`.
