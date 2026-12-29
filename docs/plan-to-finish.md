# What is left to finish

> **History since 30 December 2026.** Its open rows went into [remaining.md](remaining.md), which is the one list to work from now.

Written 29 December 2026 from the feature audit ([audit-2026-12-29.md](audit-2026-12-29.md), B-numbers), the defect list
([defects.md](defects.md), D-numbers) and PLAN.md section 5. **This is the one list to work from**; PLAN.md keeps the reasons and the
design, completion.md is history. **[tasks.md](tasks.md) cuts it into cards that can be handed out one by one, and has the days of the release week.**
Work goes from the top, but what the release needs goes first. A stage is done when its last column holds and all tests pass.

Size: S an hour or two of building and testing, M half a day, L a day or more, as rough guesses.
State: *done*, *next*, *open*, *owner* (waits for a decision).

## Where we stand

- **Played by the owner:** the opening, Seyda Neen to Balmora, Caldera and Gnaar Mok, the first main quest stages, the Fighters Guild's rats
  and egg poachers, several small quests of the road.
- **Tested by script to the end:** the main quest, Tribunal, Bloodmoon (both sides). They jump from place to place.
- **By count:** of about 330 behaviours 4 in 10 are whole, nearly 6 in 10 partly there, 1 in 30 missing.

## Now: public by Sunday 3 January 2027

Decided by the owner on 29 December: the engine becomes public by the end of the week, if it can be made ready; the new art is a project of its own and need not be
part of it. Also decided that day: the original's **films are played** from the install; the **livelier world** is merged, off by default; **grass and clutter** come into the
engine project as a plugin, on by default; faces speak and blink before new heads are made. The order until then: stage 9 (release), stage 1, the plugins, films; quest tests beside them.

## Stage 1. Nothing is lost, nothing stands still

| What | Items | Size | State |
|---|---|---|---|
| Magic menu and character sheet | D123, B-053 | M | done |
| Ask before saving over, New game and Quit; say when a load fails; saves offered at death; delete a save | B-002 | S | done |
| Hours that pass (rest, wait, travel, training, jail) run magic too | B-003 | S | done |
| A load forgets nothing (the player's own standing magic is kept, D127): magic on others, moved things, deaths a quest waits for, weather set from afar, orders to people elsewhere | B-004, B-005, B-006, B-009, B-014 | S each | done |
| People stay where they went; several orders in turn | B-012, B-013 | M | done; orders in turn go with mods (stage 6) |
| Goods taken on arrest are kept as evidence; a brawl among guild brothers warns first | B-016, B-015 | S | done |
| Smaller: entries lower than a quest has reached (to be compared with the original first), health kept as gained at each level, bodies lying as they fell | B-008, B-093, B-094 | S each | open |

Done when: a case for each; a save made in the middle of a fight, a spell and a quest gives back the same.

## Stage 2. Every quest line can be finished

One test for each line, stage by stage, as for the main quest. What stops one is mended there and then. The owner plays any of them at any time; what
they have finished needs no hurry.

| Line | Size | State |
|---|---|---|
| Fighters Guild (tests/cases/guild-fighters.txt; two quests played by the owner, a third begun) | M | done |
| Mages Guild (guild-mages.txt) | M | done |
| Thieves Guild (guild-thieves.txt) | M | done |
| House Hlaalu, Redoran, Telvanni, with their strongholds (house-*.txt) | L each | done |
| Temple and its pilgrimages; Imperial Cult; Imperial Legion (guild-temple, guild-imperial-cult, guild-legion.txt) | M each | done |
| Morag Tong: joining, 16 writs, the Dark Brotherhood (guild-morag-tong.txt) and 26 of the 27 Threads | M | done |
| Vampires: turning, three clans, others' errands, the cure (vampires.txt); a bite in a fight is not tested | M | done |
| Daedric quests (daedric.txt); people on the road (roadside.txt) | L | done |
| Small quests by town (towns, vivec, mournhold, solstheim.txt; smiths, hirelings, propylons, other-ends-*.txt); left: a few second endings | L | done but for those |
| East Empire Company and Raven Rock on Falco's side (raven-rock.txt) | L | done |
| The same on Carnius' side (raven-rock-carnius.txt); the werewolf side of Bloodmoon (werewolf.txt) | L | done |

Done when: every line has a case that reaches its last entry. Werewolf talk and rules (B-010, B-056) go with their line.

## Stage 3. Things and fights feel right

| What | Items | Size | State |
|---|---|---|---|
| Each item has its own condition, charge and script variables; worn out means broken | B-027, B-028, B-007 | M | done 29 Dec |
| Two-handed weapons, shields, torches and beast feet exclude each other; enchanted arrows work | B-029, B-030 | S | open |
| Sounds of items, menus, skills, journal (a level gained: with the music, B-077) | B-051 | S | done, to be heard |
| Sounds of items, menus, level-ups, journal | B-051 | S | open |
| The player can be staggered and knocked out; creatures use their weapons; blood and hit sounds | B-040, B-041, B-067 | M | done 29 Dec; others' gear wears with D-a |
| Fighters keep distance, circle, search, give up; casters use all they have | B-042, B-036, B-047 | L | fighters done 29 Dec; casters open |
| Spells hold and end as they should; summons bring the right creature; pools follow magic | B-034, B-035, B-037, B-039 | S each | open |
| Smaller rules of fights, crafts and trade | B-064 to B-072, B-081, B-082, B-086, B-087 | S each | open |
| Resting in dangerous places can be broken; corprus worsens and its effects work; script orders reach whom they are meant for | B-055, B-079, B-083 | S each | open |

## Stage 4. The world lives

| What | Items | Size | State |
|---|---|---|---|
| The wilds refill; bodies go | B-024 | M | done 29 December |
| Moons with phases, stars, drifting clouds, the red moon | B-026 | M | done 29 December; to be seen by the owner |
| Mournhold under the sky, with its weather | B-020 | M | open |
| People make way, walk the streets, help each other, react to crime, wear their best, carry torches | B-043, B-044, B-045, B-031 | M each | open |
| Others swim, drown, and fly when at peace; water moves | B-046, B-090 | M | open |
| Crime and law: sleeping in another's bed, crimes heard, the player told of a report, bounties from the game's settings | B-073, B-074 | S each | open |
| Talk: opinion shown while talking and changing with deals, remarks on dress, fleeing lines, subtitles for unprompted lines, link marks | B-060 to B-063 | S each | open |
| Companions' own terms: a mercenary leaves unpaid, someone told to wait outside does | B-085 | S | open |
| Places: intervention from anywhere, doors that stop at people, light from the flame, place names on arrival, storms that push, sound distances, music for title, level and death, a sea floor beyond the edge, quest buildings right from afar | B-075 to B-078, B-080, B-088, B-089, B-091, B-092 | S each | done 29 December: light from the flame (B-077), sound distances (B-088), music (B-089); the rest open |
| Levers, machines, banners, striders, lava | B-022, B-023 | L | open |
| Slow stretches outdoors; loading times, long play and battles measured | D19, B-105, B-106 | M | open |
| More enemies (a plugin inside the engine project, built; off by default); townspeople later | PLAN 6.2, P-1, P-5 | S | done; townspeople open |
| Grass and clutter (a plugin inside the engine project; on by default): scattering, then region by region | PLAN 6.2, P-2, P-3 | L | done; stones, litter and more density open |
| Rock faces on steep ground | P-4 | M | open |

## Stage 5. Screens and the start of a character

| What | Items | Size | State |
|---|---|---|---|
| Face, hair, the ten questions, naming one's class, starting spells; the name typed with a controller | B-048, B-038, B-054 | M | open |
| Journal: every topic heard, links | B-049 | M | open |
| Books with pictures and Daedric letters | B-050 | M | done |
| Local map: explored rooms, doors, own notes (the world map is done, D116) | B-052 | M | done |
| Spellmaking and enchanting with free numbers | B-032 | M | open |
| Third-person view | B-025 | L | open |
| Options for picture, sound and keys; colours and text size | B-096, B-097, B-102, B-103, B-104 | S each | open |
| Loading screens with the game's pictures; credits | B-098 | S | open |
| Films played from the install, skipped with a button | B-021 | M to L | after the release (decided 29 December)): something that can be built into the engine project to play them, or a one-time conversion on the player's own computer; both need a reader for the format, and which one is chosen then (E-1, [spec/bink.md](../spec/bink.md)) |

## Stage 6. Mods (out of scope unless somebody asks; the owner, 29 December)

| What | Items | Size | State |
|---|---|---|---|
| Plugins in a chosen order; saves that survive a changed plugin; choosing the install | B-018, B-017, B-019 | L | open |
| Script functions that mods use; the game's own words; a console | B-084, B-057, B-059 | M | open |
| Picture and text forms of other language versions; bringing in original saved games | B-095, B-107 | S, L | open |

## Stage 7. New in the remaster (PLAN.md section 5)

Perks; quick menu on a wheel; lock-on; light-and-noise stealth; free placing of things in houses; a pass over balance. Not begun. Spell looks (B-033), full
movement (B-100) and hands (B-101) belong here too, as they are more than the original had, and the extra layers of original models (B-058) unless new art makes them unnecessary.

## Stage 8. New art (its own project)

Seyda Neen is in work: outdoors, and since 29 December indoors. Heads and hair can come from packs since that day; Fargoth's is the trial. Each new solid shape needs the owner's approval. The rest of the world follows town by town.

## Stage 9. Before anyone else gets it

**Decided: by 3 January 2027.** Cards R-1 to R-8: what becomes public; what the repository holds (the owner's e-mail address is in every commit); licence and names; a game that runs without
the editor (a first version works since 29 December); finding the player's own install; words for strangers; a clean machine; the last check. Mac and Linux builds and a clean-up of old
branches and worktrees come after.

## Waits for the owner

1. Nothing about the release: the owner publishes it, as "Ashlands" (R-1). Decided: source only, PolyForm Noncommercial, AI authorship said openly.
2. The solid shapes of the new art, model by model.
