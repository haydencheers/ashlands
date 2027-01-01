# Light and air

Two looks, chosen in the options ("Light and air") and kept apart from art packs (D91, D92).

| | Classic | Unreal |
|---|---|---|
| Light that bounces | none: the sky lights all shade alike | Lumen, traced on the graphics card |
| Shadows | the sun and moon | also every lamp (MegaLights); sun by plain shadow maps, not virtual ones (D102) |
| Sun | up to 65 degrees | up to 40 degrees, warmer |
| Air | height fog | also haze, low mist, and beams of light in both |
| Rooms | mostly the even light of the cell | mostly the lamps; a little of the even light |

**Decided by the owner, 28 December 2026:** the gentle of two versions for daylight; the bold one (30 degrees, much haze) was too strong.
The mood follows the art direction of the art project; its reference pictures are used for mood only.

## How it is built
- `AshLook` holds the numbers and dresses lamps, rooms and the picture. `AshSky::Apply` asks it for the outdoor factors.
  Every number is a factor on the classic one and a console variable, `ash.Look.*`, that shows at once.
- `Ash.Light classic|unreal|option` switches in a running game. `Ash.Speed <seconds> <name>` logs the average frame.
- **Needs** Windows with DirectX 12, shader model 6 and ray tracing (`Config/Windows/WindowsEngine.ini`). Without them the game
  shows the classic look and the option says so. Mac and Linux: classic, until tried there.
- **Bounced light is kept on the surfaces of models** (`r.Lumen.HardwareRayTracing.LightingMode 0`, since 1 January 2027). For that each model needs cards, pictures of itself from its sides, which Unreal makes when a model is imported. Ours are built while the game runs, so each gets six plain ones then (`AshAddCards` in `AshAssets.cpp`). Before, light was worked out anew wherever a ray landed (mode 1); `-AshCards=0` at the start goes back to that. In six places side by side no difference was seen. The speed outdoors is still to be measured well: in the one clean pair of runs it was 6 in a hundred faster. People and creatures have no cards and give no bounced light to others
- **Leaves** (blended surfaces of `meshes/f`) are cut out and let light through (`M_AshFoliage`), in both looks. As see-through surfaces
  they showed their empty parts as pale squares.

## Checking it
`tools/look-pictures.ps1` takes both looks of the same places, or of a room with `-Room`. For frame rates run it alone:
`bash tools/turn.sh alone powershell -NoProfile -ExecutionPolicy Bypass -File tools/look-pictures.ps1`. Test runs have no graphics, so
they always use the classic look: how light looks needs a person.

## The night sky
Stars and moons are on one ball round the eye (`M_AshSky`, [spec/world.md](../spec/world.md) §4) in both looks. It takes the engine's own air and sun, so day and night are otherwise as they were
(compared with `ash.Sky.Dome 0`, 29 December). To tune by eye: `ash.Sky.Stars`, `.Moon`, `.MoonByDay`, `.MoonSize`, `.Drift`.
