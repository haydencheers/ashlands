# Falling bodies (ragdolls)

State: 1 January 2027. The owner has played with it and is content with how it behaves.

## For players
- **Whoever dies goes limp:** people and creatures alike fall from the pose they were in, pushed away from the one who struck them, and come to lie on whatever is under them. Flyers drop out of the air.
- **The dead can be dragged:** hold *use* on a body and it comes along by the part you took hold of. Let go and it settles.
- **In water** flesh floats, lies flat on the surface and can be towed. Metal, stone and bare bones sink: centurions, skeletons, storm atronachs, golems, fabricants.
- **A body stays as it fell,** also in a save and after leaving and coming back.
- **To have the original's way:** set the rule *Things with weight* to *Classic* in the options. Then everybody dies by the original's own movement and bodies are not dragged.

## When somebody does not go limp
They die by the original's movement instead, and lie as its last picture has them:
- more than 80 m away, or when eight are falling already;
- with the rule set to *Classic*;
- creatures with too few real bones.

## Oddities that are known
- **Stocky beasts** (alit, clannfear, scrib, kagouti, scamp) may end leaning, on the belly or on the back instead of on a side. That was measured, looked at and left.
- **A limb may stick into furniture or a wall** by the breadth of a hand. The pieces are simple rounded shapes, slimmer than armour and clothes.
- **Clothes do not hang.** A robe follows the bones.
- **Bodies do not touch one another,** nor do they move loose things they fall on.

## How it is made
People and creatures are put together while the game runs, so there is no physics asset to use. At the moment of death:
1. **The real bones are picked** (`FAshLimpBody::Begin`). Helpers in the skeletons, such as "Dummy", "Bounding Box" and "ShadowBox", are no limbs and are left out.
2. **Each joint with the bone after it becomes one solid piece,** in Unreal's physics (`FBodyInstance`), from the pose of that moment (`FAshRagdoll::Make`). A person weighs about 70 kg, shared out much as in a body; hands and feet are a little heavier than real ones, or the joints shake.
3. **Joints hold them together** (`FConstraintInstance`), each with its own range to the front, back, sides and about itself (`FAshJointRange`, `LimpRange`). Elbows and knees are hinges. For people the ranges follow published tables of joints, taken a little smaller. For beasts they are ours, by eye.
4. **The blow pushes it,** what stands highest the most, so it tips over. Beasts are helped over onto a side: low and broad as they are, they would sit down on their legs.
5. **It comes to rest** after two to seven seconds as a rule, ten at the most. The pieces are taken away and only the pose is kept. A body at rest costs nothing.

**Care that is taken:** nothing may get below the land, which is a thin shell with nothing under it. A menu halts the falling. What is held in the hand gets the weight of a hand that pulls. The pelvis follows the first joint, or the hips come apart from the legs.

**In saves:** the turn of every bone and the place of the first (`FAshSlack`), by person.

| What | Where |
|---|---|
| When it begins, dragging, how many at once | `AshHold.cpp` (`Collapse`) |
| Bones, ranges, weights, poses for saves | `AshLimp.h`, `AshLimp.cpp` |
| The pieces and joints, water, tipping, coming to rest | `AshRagdoll.h`, `AshRagdoll.cpp` |
| The older way, a net of points without the engine's physics | `ash/character/Limp.h`, in the format library |

## Looking at it, and trying changes
| In the console | |
|---|---|
| `Ash.Ragdoll 0` | The older net of points instead of the engine's physics, to compare. 1 is the default |
| `Ash.Stiff 6` | How much the joints hold back. Without it everybody crumples onto their knees |
| `Ash.BeastStiff 45` | How strongly the legs of beasts keep their shape until they are down |
| `Ash.Felled 1.8` | How hard the fatal blow throws somebody over |
| `Ash.LimpCheck [creature]` | Drops every body about, or the one named, on a floor below it and logs how well its bones follow its joints |

These count for who falls next, and are forgotten when the game ends.

Cases: `a-dead-person-goes-limp`, `the-dead-are-dragged`, `the-dead-bend-only-where-they-can`, `the-hips-of-the-dead-stay-on`, `beasts-fall-on-their-sides`, `the-dead-float`, `a-cliff-racer-falls-out-of-the-air`, `an-attacking-cliff-racer-falls-where-it-is`, `a-menu-holds-the-falling`, `bodies-lie-as-they-fell`, `classic-the-dead-fall-as-they-did`. They ask by `limp`, `trunk-lean`, `beyond-joints`, `back-bent`, `below-land`, `hips-apart`, `hands-up`, `under-water` ([testing.md](testing.md)).

**What led here,** with what went wrong on the way: [work-log.md](work-log.md), 31 December 2026 and 1 January 2027; search for "limp".
