# Play-test plan

The defects and requests from play-testing are in [defects.md](defects.md); how they are tested is in
[testing.md](testing.md).

## To decide before batch 4
- Art for grass, clutter and critters: simple procedural shapes now, or wait for the reviewed AI art?
- May critters reuse the original creature models (parsed from your install), or must they be new?
- How much faster should walking be, and on by default?

## Scope decision (26 December)
The engine plays the player's own Morrowind and looks like the base game, with modern play conveniences and new
lighting and water. Remastered or reimagined art is a separate project: an optional pack, switchable when installed,
of new work only. Rows 24 and 25 of the register belong there unless they can be done from the original assets.
Existing community mesh and texture packs are their authors' work: players install them themselves and the engine
is to load them over the originals, in the precedence order in PLAN.md. We do not bundle them.
Our own add-on pack is new work: modern, reimagined assets made for this project. Nothing in it is taken from
other people's mods; community packs are only ever something a player installs for themselves.
