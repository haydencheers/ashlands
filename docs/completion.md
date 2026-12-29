# Completion plan

> **History since 30 December 2026.** Nobody works from this list any more: [remaining.md](remaining.md) says what is left. Open boxes below may well be done.

Everything still missing or partial after the 2026-12-25 audit, in the order we will do it. Row detail is in
[features.md](features.md). Tick a box when the work is built **and** checked (tests or in game); note "unchecked" if
only built. Packages W1–W6 matter for playing the three games; W7–W10 are polish, expansions and the remaster goals.

**28 Dec 2026:** the order of work is now PLAN.md 6.3 and then its section 9; defects are in [defects.md](defects.md). Boxes were
updated today only where a test or a fixed defect proves it, so some open boxes below may already be done: check before starting one.

## Audit actions (docs/audit-2026-12.md)

The audit's numbered items take priority over the packages below, which they overlap. Work in this order:

- [ ] 1. Quest blockers: [x] A-001, A-002, A-003; [x] A-005 (diseases on actors)
- [ ] 2. Small quest fixes: A-007 to A-009; changes to actors kept (A-011 to A-013)
- [ ] 3. Small fixes with a large effect: A-062, A-095, A-051, A-076, A-087, A-088, A-101
- [x] 4. Werewolves and vampires: A-004, A-006 (both by script to the end; looks and sounds of the beast are open, B-056)
- [ ] 5. The remaining major items, then the minor ones
- [ ] 6. The side-by-side checks in section 4 of the audit (needs the user)

## W1. Main quest blockers
- [x] Diseases: conditions (common, blight, corprus, vampire), catching them from blows (unchecked in play)
- [x] Teleports do not keep falling speed (unchecked)
- [x] Remaining dialogue conditions: Creature Target, Friend Hit, Should Attack, werewolf kills (unchecked)
- [x] Walk the main quest in game, stage by stage, to the end; fix what stops it (`tests/cases/main-quest.txt`; not yet played by a person)
- [x] Automated quest check: drive each main-quest journal step from a script and compare indices
- [x] Tribunal and Bloodmoon main quests to their ends by script (not yet played by a person; both sides of Bloodmoon)

## W2. Magic
- [x] Demoralize, Rally, Command (override AI) (unchecked)
- [x] Reflect, Spell Absorption (unchecked); [ ] unreflectable flags, Dispel by chance
- [x] Detect Animal, Enchantment, Key on the compass (unchecked)
- [x] Disintegrate, Blind, Sound, Telekinesis (unchecked)
- [x] Stunted Magicka, Remove Curse, Turn Undead (unchecked); [ ] Sun damage (with vampirism, W8)
- [x] Recharge with soul gems; Azura's Star reusable; on-use cost reduced by skill (unchecked)
- [ ] Effects from script-added actor spells; caster-linked effects end on death
- [ ] Spell readying, casting animation timing (W4), active effects on the HUD (W3)

## W3. Menus and interface
- [x] Title screen (already existed; the audit missed it)
- [x] Options: volume and music, sensitivity, field of view, difficulty; [ ] separate effects and voice volume
- [x] Rebinding keys and mouse buttons (the menu page is unchecked); [ ] controller buttons
- [ ] Item and spell tooltips; inventory categories, armour rating, encumbrance, split stacks
- [ ] HUD: weapon and spell icons with condition and charge, sneak icon, active effects
- [ ] Journal topic index and clickable topic links; disposition bar
- [x] Local map with fog of war, door markers and notes (B-052)
- [ ] Book markup (images, fonts, alignment); `#{GMST}` strings; original icons in lists
- [ ] Self-repair and recharge screens; dispose of corpse

## W4. Animation
- [ ] Layered playback: legs, torso and arms independently, with priorities
- [ ] Directional walk and run; weapon variants; sneak; swim; jump
- [x] Casting and shooting for actors (bow, crossbow and throwing clips, unchecked)
- [x] Hit and death variants, knockdown (unchecked); [ ] knockout pose
- [ ] Female and beast clip sets; per-NPC extra files; equip and unequip
- [ ] Object animation: keyframe controllers (silt strider, banners), UV scroll and flip-book (water, lava), morphs
  (blinks, lips)
- [ ] First person: bow, torch, lockpick and spell poses

## W5. Combat, AI and crime
- [x] Knockout at no fatigue (unchecked); sneak attacks and arrow recovery (already existed); [ ] enchanted ammunition
- [x] NPCs use healing potions (unchecked); [x] followers join fights (unchecked); [ ] friendly-fire tolerance
- [ ] Greetings and idle chatter; combat voice lines; NPCs turn to face the player
- [ ] Wander with duration, repeat and time of day; path grids for all errands; crowd avoidance
- [ ] Record AI packages (travel, follow, escort, activate)
- [ ] Trespass, doors and beds ownership, faction expulsion for murder, jail skill loss and confiscation, guards
  attack above the bounty threshold
- [x] Jail costs skills (unchecked)

## W6. World and items
- [ ] Condition per item, not per item type (save version bump); value scaled by condition
- [x] Script-moved references and lock states kept across unload and saves (already existed; the audit missed it)
- [x] Carried torches light and burn down (use one to light it; burn time saved, D99)
- [ ] Interior cells that behave like exteriors (Mournhold); moons and stars
- [x] Merchants buy by category and restock gold daily (already existed; the audit missed it)

## W7. Rendering
- [ ] Particle systems (fires, smoke, steam, ash) and spell effect particles
- [ ] Lights inside models, flicker and pulse, negative lights
- [ ] Billboards, LOD and switch nodes; extra texture maps; environment maps
- [ ] Animated water with reflections; blood; chameleon and invisibility look

## W8. Data, mods and expansions
- [ ] `Morrowind.ini` fallback values (weather, moons, level-up texts, chargen questions)
- [ ] Custom class and class by questions
- [ ] ESP plugins: load order, master checks, deleted and moved records
- [ ] Bitmap fonts; splash screens; Bink videos (needs a decision: play from the install, or skip)
- [ ] Vampirism
- [ ] Werewolves (Bloodmoon): transformation, body, rules, scripts
- [ ] Remaining script functions: resist and stat functions, COC, fades, others that read 0

## W9. Remaster gameplay (PLAN.md §5)
- [ ] Perks; radial quick menu; lock-on; third-person camera
- [ ] Physics objects and free placement in houses; light-and-noise stealth
- [ ] Balance pass; accessibility (UI scale, subtitles, colourblind)

## W10. Quality and release
- [ ] Saves and autosaves by character (D124, branch `save-groups`)
- [ ] Performance pass and load-time freeze
- [ ] macOS and Linux builds
- [ ] Ownership check at first launch; leak gate for packaging
- [ ] Remaster art pipeline (PLAN.md §4) — after playtesting, as agreed

## Needs you
- Playing with a real controller and keyboard: no input has been tested on hardware by me.
- Bink videos: play them from your install, or skip them?
- Anything that looks wrong: placeholder visuals, balance, feel.
