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

## Goal: compare gameplay mechanics by script (added 27 December)
A scenario is written once; a script runs it on both games, records the numbers or states and compares them; an agent
only reads the differences. Each side needs a way to set up, act and read results (row 87 of the register; MCP can be
added over it). Dice-based results need repeats or a comparison of the chances. Start with one mechanic, fatigue drain
(row 54), to see what the other game lets a script set up and read. The other side is a separate project, built by an
agent that never works on this engine, and its source is never read.

## Tasks for 28 December
1. **Originality, plagiarism and licensing audit.** Our code, data files and documents; third-party parts and their
   licences; no original game data or text committed; a licence for the project. Any comparison with other
   implementations is made by a throwaway agent that reports findings only and deletes their source afterwards. The
   result is an engineering review, not legal advice. It also confirms that no Morrowind program (.exe or .dll) was
   decompiled or disassembled (PLAN.md forbids it). A search of the repository and session logs on 27 December found
   none; the only such tool run listed text in Morrowind.bsa, a data archive.
2. **Technical documentation of the architecture and how the engine was built.** Sources of each rule (game data,
   measurements, observed behaviour), with pointers to `spec/`, tests and commit history. It must be accurate about
   exposure too: earlier agents of their own read OpenMW's source to list or compare features only (provenance.md §4), and the AI used here may
   have seen public material about it in training.
   Build it by reading the git history in order (and the session logs where a reason is missing), with a dated record
   of each decision and the commit it came from. Say plainly that it was written afterwards. The history itself is
   not rewritten.
