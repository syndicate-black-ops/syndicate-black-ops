# Example map: co_example_propzones

Shows how to split a map into areas with prop zones. A canyon and a glacier each have their own props and 3D sky, with a cave passage between them where players see the props from both. The meadow at the start is a third zone, where players see the map's 3D sky. Every area has a sign with an INFO button that lists the entities and keys it uses. Open the `.map` in your editor to see how it is built.

SBO docs: Prop zones.

## Entities

`func_prop_zone` (`canyon`, `glacier` and `rest`), `env_static` with **Draw only in zones**, three `env_sky` with **Parallax scale**, two of them with **Sky of these zones**, `light_environment`

## Files

| File | Where it goes | What it is |
|---|---|---|
| `co_example_propzones.map` | your editor (Valve 220 format) | the map source |

## Textures

The worldspawn `wad` key is `halflife.wad;anzymut.wad;roux.wad;co_escape.wad;sbo_tools.wad`. The map's textures come from `anzymut.wad` in `syndicate/` and `halflife.wad` in `valve/`, which also gives the tool textures `AAATRIGGER`, `CLIP` and `sky`. The `env_sky` texture comes from `sbo_tools.wad`.

## Compiling

The map compiles with [ReSDHLT](https://github.com/MisterCalvin/ReSDHLT/releases), [SDHLT](https://github.com/seedee/SDHLT/releases) or [VHLT](https://github.com/twhl-community/VHLT-V34). These are the commands for ReSDHLT and SDHLT. The VHLT tools are named `hlcsg`, `hlbsp`, `hlvis` and `hlrad`:

```
sdHLCSG -chart co_example_propzones
sdHLBSP -chart co_example_propzones
sdHLVIS -chart co_example_propzones
sdHLRAD -bounce 2 -chart co_example_propzones
```

See [Editor setup](https://sbo.sbotnas.io/mapping/getting-started/editor-setup) and [Compiling](https://sbo.sbotnas.io/mapping/getting-started/compiling) in the SBO docs for more info about setting up your editor.

Worldspawn sets `MaxRange` `100000`.
