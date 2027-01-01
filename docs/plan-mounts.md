# Mounts

A plan, 2 January 2027. **The first three steps are done: how a rider looks, riding, and the call, the bags and saves; and the saddle of the fourth.** To try it: `Ash.Mount guar` in the console, outdoors. The wish is the owner's: crossing Vvardenfell on foot is slow. A mount one can call, that carries things as well: slow ones much, fast ones little. Guar and kagouti are named; whether one buys or catches them was left open.
Where it says *(proposed)*, it is our idea and waits for the owner.

## What the original's files give
Speeds are reckoned from how far the movement carries the beast, as the game does for all. The player runs at 520 cm a second.

| Beast | Runs | Turns on the spot | Size (width, length, height, m) | |
|---|---|---|---|---|
| Kagouti | **697** | yes | 3.4, 3.0, 2.2 | faster than the player as it is |
| Alit | 519 | yes | 3.0, 2.3, 1.6 | |
| Guar | 488 | yes | 1.5, 4.5, 1.9 | |
| Pack guar | 488 | yes | 1.6, 4.5, 2.2 | the same, **with baggage on its back already** |
| Nix-hound | 460 | yes | | slowest, and slight: not for a rider |

The widths are of the model as it is stored, arms or jaws spread; they are not how broad it walks.

- **Nobody sits in the original.** No movement for riding or sitting was found by name in the three archives. There is one rider: the riekling on its boar, in Bloodmoon, which is one body with one set of movements.
- **No saddle** either. *Tamriel_Data* has saddled horses; they are others' work and not ours to give out.
- So two things are to be made: **how one sits**, and **a saddle**.

## Sitting
By reckoning, not from a file *(proposed)*: the hips are tied to a place on the beast's back and go with it; thighs and knees are bent round its flanks; the trunk stays upright and gives a little at each stride; the hands hold the reins. The beast's own run then moves the rider, in step with it by itself.
This is the one thing that can go wrong in looks: a guar's back is broad and leans forward. **So it comes first, in pictures, before anything else is built.** If it looks bad, a movement made by hand is the other way.

Seen from behind by default while riding, from the eyes if one likes; both views are there.

## The mounts *(proposed numbers)*
| | Speed at a run | Carries | Got by |
|---|---|---|---|
| **Guar** | **520, as fast as one runs oneself and no faster** (the owner, 2 January 2027), but without tiring | 400 | buying, or catching |
| **Alit** | 750 | 150 | catching |
| **Kagouti** | 1,050, twice as fast as on foot | 60 | catching |

**The order of things** (the owner): a guar carries; a kagouti is what one works for.

A guar's legs go about as fast as in the original for that, a kagouti's half as fast again. The land must keep up: a square is 117 m, so at 1,050 one crosses it in eleven seconds. That is to be measured, with an art pack as well.

## Buying or catching: both *(proposed)*
They suit different beasts. **A guar is a farm animal:** herders have them, so one buys it there, saddled, early in the game. **A kagouti is nobody's:** whoever wants the fastest has to catch it.

Catching:
1. Buy a saddle (herders, some traders).
2. Make the beast keep still: paralyse it, calm it, command it, or knock it out with fists. All of that is in the game.
3. Use the saddle on it. A few seconds; if it comes to itself, the saddle is not lost and it is angry.
4. It is yours, and gets its health back.

Anybody can do it: a fighter with fists or a scroll, a mage with a spell. Beasts that belong to somebody are theft. The ill and the blighted do not take a saddle.

## The saddle, as it is built
The rider was tied to one bone of the back, and the skin there is moved by several: the gap under them went wider and narrower at each step, as the owner saw, who took the saddle for the hardest part. So:
- **The rider sits on the hide.** Nine spots of it under the seat are followed as they move (`FAshHide`).
- **The saddle is no model.** It is shaped from the back it lies on, a little thicker, and bends with the same bones (`AshSaddle.cpp`): a rug, a seat raised before and behind, two girths close under the belly, stirrups about the feet. It fits any beast by itself, and there is never a gap.
- Its pictures are the original's: a striped rug and guar leather, from the player's own files. An art pack that changes those changes the saddle.
- No reins yet: the hands hold nothing.

## The call, the bags and saves, as they are built
- **Call:** B, or LT held and the right stick pressed. It comes from behind one's back, out of sight, 6 to 26 m off, and stops beside one. Not indoors, not from the water, not while anybody fights. The one ridden last comes.
- **Bags:** the use button held at it, or while riding. Guar 400, alit 150, kagouti 60. The window says how much of it is taken.
- **Saved** with the game (version 37): which are yours, what they carry, where they stand, and whether one sits on it.
- **It cannot be hurt.** Simpler than running off and coming back after a day, as was planned.
- It waits where it is left, and does not wander.

## Calling, and where it stays (the plan)
- **A call** on the quick wheel or a key. It comes running from out of sight, within some seconds, to where there is room. Not indoors, not in deep water, not while one fights.
- **Left alone** it waits where one got off. Going indoors, by strider, boat or spell leaves it; calling brings it from anywhere.
- **One follows you at a time;** others wait where they were bought or caught, or at a herder's.
- **It cannot be lost** *(proposed)*: hurt badly, it runs off and can be called again after a day, with all it carries.

## Riding, as it is built
- **On and off** by the key that uses things. Off also by drawing a weapon, striking, or sneaking; and by being knocked down.
- **It goes where its head points,** and turns that towards where the stick or the keys say, as seen by the eye: quickly on the spot, in an arc at a run. Walking and running as on foot, by the same key.
- The player stays the one who moves, taller and broader for the while; the beast is carried along under them and leans with the slope. So hills, the map, the coming of the land and everything else work as on foot.
- It stops before deep water, and does not go indoors. Seen from behind by itself when one gets on; the view can be changed.
- **Left for later:** jumping; a rider's weapon and shield on their back; its own sounds at a run were not listened to.

## Carrying
Its bags open like a chest, by the same button as talking, standing beside it, or in the saddle. What it carries does not weigh on the player. Full, it does not take more, and it never slows.

## What is left out at first
Fighting from the saddle (the first blow makes one get off), jumping high, races, naming it, armour for it, people on mounts.

## Steps
| | What | What the owner can look at |
|---|---|---|
| **1** | The rider on a guar and on a kagouti, standing, walking, running, turning, in pictures and a short film | does it look right? |
| **2** | Riding a guar: getting on and off, steering with stick and keys, slopes, water, the eye behind, the land keeping up | ride from Seyda Neen to Balmora |
| **3** | The call, the bags, saves | |
| **4** | Buying; the saddle; catching; alit and kagouti | |
| **5** | Companions that keep up, sounds, dust, the perk for it, if any | |

A saddle that is good to look at is work for the art project. Until then a plain one of ours.

## For the owner to say
1. ~~How fast a guar is.~~ Said: no faster than one runs. ~~How a rider looks.~~ Seen and liked.
2. That a guar is bought and a kagouti caught.
3. That a mount cannot die for good.
4. The other numbers, after riding.
