# Remastered rules: combat, fatigue, skills and crime

These are **our** rules (PLAN.md §5: one Remastered ruleset, no classic mode; hits always connect, skill scales damage, stagger and stamina). They are not a description of the original engine. Where a GMST of the original exists we read it, or name it when we reuse its value as a constant; meanings of GMSTs are public modding knowledge (I). Code: `Source/AshFormats/include/ash/combat/Combat.h`, `Crime.h`. Tests: `combat_*` in `tests/test_combat.cpp`. Inspect: `esmdump combat <esm>... [actor id]`.

## 1. Actor numbers (`Stats`, `statsFor`)

- **NPC_, 52-byte NPDT** (spec/esm.md §4.1.1): level, attributes, skills, health, magicka and fatigue as stored.
- **NPC_, 12-byte NPDT (autocalc, FLAG 0x10)** (I, ours): start from `character::makeCharacter(race, sex, class)` (race base + favoured attributes; skills 30/15/5 + specialization + race bonus), then with `g = level − 1`:
  - favoured attributes + 2g, the others + g/2 (integer); skills: major + 2g, minor + g, misc + g/2; all capped at 100;
  - health = ⌊(Strength + Endurance)/2⌋ + g × `fLevelUpHealthEndMult` (0.1) × Endurance, floored;
  - fatigue = Strength + Willpower + Agility + Endurance; magicka = Intelligence × `fNPCbaseMagickaMult` (2).
  - spells (`spellsOf`, I): besides those of the record, of the ordinary spells the data lets be worked out (SPDT flag 0x1) those whose chance (as for a new character, §15) is at least `fAutoSpellChance` (80) and of which the magicka pays for `iAutoSpellTimesCanCast` (3); of each school the dearest, as many as `iAutoSpell…Max` says. 469 of the 1,767 people of Morrowind.esm get some.
  - Fargoth (level 2) gets health 40; the Imperial Guard Captain (level 24) health 316.
- **CREA** (spec/esm.md §4.2.1): level, attributes, health/magicka/fatigue and attacks as stored. Each skill gets the creature's combat, magic or stealth value by the skill's SKIL specialization.
- **Player:** the `Character`'s attributes, skills, level and maxima.
- Current values start at the maxima. `ai` is the record's AIDT (spec/esm.md §4.1.2).

## 2. Hits (`meleeHit`, `rangedHit`, `applyHit`)

No to-hit roll: every swing that reaches its target connects. `swing` (0..1) is how fully the attack was wound up.

- **Factors:** strength `S = 0.5 + 0.01 × Strength` (the values of `fDamageStrengthBase` / `fDamageStrengthMult`); skill `K = 0.5 + 0.01 × skill`; fatigue `F = 0.75 + 0.25 × fatigue / maxFatigue` (1 when maxFatigue is 0). Strength 50 and skill 50 at full fatigue scale by exactly 1.
- **Weapon:** `damage = lerp(min, max, swing) × S × K × F`, with min/max of the chosen attack (chop, slash, thrust); ranged weapons always use chop. Skill = `weaponSkill(weapon)`.
- **Ranged shot:** `damage = (lerp(launcher chop, draw) + lerp(ammo chop, draw)) × S × K(Marksman) × F`.
- **Creature, no weapon:** `damage = lerp(attack[i] min, max, swing) × K(combat) × F` (no S: the attack values already reflect the creature).
- **Stagger:** every weapon or creature hit also does `fatigueDamage = 0.25 × damage`.
- **Hand-to-hand:** `fatigueDamage = HandToHand × lerp(0.1, 0.5, swing) × S × F` (the values of `fMinHandToHandMult` / `fMaxHandToHandMult`); `damage = 0.5 × fatigueDamage` (ours; the original's `fHandtoHandHealthPer` is 0.1), flagged `handToHand`.
- **Knockdown:** `swing ≥ 0.9` and `Strength + weapon skill ≥ 75 + the victim's Agility` (creatures: their combat value as the skill; ours). `applyHit` also reports a knockdown when the target's fatigue reaches 0.
- **On the ground (ours):** a blow that takes the last fatigue knocks out: down until a tenth of the fatigue is back, for the player and everyone else. Knocked down, the player lies 1.4 s; a blow of a fifth of the
  health or more makes them reel for 0.35 s. Both break off a swing or a guard. After getting up nothing knocks the player over for 3 s, so that nobody is kept on the ground for good.
- **Footing (ours):** between two blows people step aside or, when hurt, back (two times in three; beasts one in five). Whoever has something to shoot, or knows Destruction above 40 and has a spell to
  send, steps back from a foe nearer than 4.2 m, at most every 5 s. Whoever cannot get at their foe stands; hit there for 6 s they take cover, and after 20 s they let it be for 15 s.
- **Losing sight (ours):** an enemy knows where the player is while they notice them and see them or are within 3.5 m, and for 3 s after. Then they go to where that was, look about there for 14 s and give up. Those
  a script told to fight never lose track.
- **Creatures with weapons:** whose record has flag 0x4 and whose body has a place for a weapon use what they carry, but never do less than their own attack would; they block with a shield as people do.
- **Difficulty:** blows and spells the player takes from others are multiplied by it, what the player deals is divided by it. Falls, hunger for air and lava are not touched.
- **Applying (`applyHit`):** fatigue −= fatigueDamage; health −= `applyArmor(damage, rating)`, except that hand-to-hand health damage lands only on creatures or on targets whose fatigue was already 0 or who are knocked out. Both clamp at 0.
- **Balance checks (V, `combat_masters_balance`):** a starting Dark Elf Warrior (Strength 50, Short Blade 15) with an iron dagger (4–5 / 4–5 / 5–5) kills a mudcrab (15 health) in 5–6 hits at any swing; an `Imperial Guard` (Strength 100, Long Blade 75) with a silver longsword (slash 1–20) kills that player (50 health, no armour) in 3 hits at half swing and 2 at full.

## 3. Armour (`armorRating`, `applyArmor`, `armorSkill`)

- **Weight class (`armorSkill`, I: the original's GMSTs for the boundaries):** slot base weight from `iHelmWeight` 5, `iCuirassWeight` 30, `iPauldronWeight` 10, `iGauntletWeight` 5 (gauntlets and bracers), `iGreavesWeight` 15, `iBootsWeight` 20, `iShieldWeight` 15. Light Armor if weight ≤ base × `fLightMaxMod` (0.6), Medium Armor if ≤ base × `fMedMaxMod` (0.9), else Heavy Armor. Checked (V): iron and steel cuirass, iron helmet, iron bracer, ebony closed helm heavy; imperial chain and bonemold cuirass medium; netch leather, glass cuirass, chitin shield light.
- **Rating:** nine coverage slots weighted helm 0.1, cuirass 0.3, each pauldron 0.1, greaves 0.1, boots 0.1, each gauntlet/bracer 0.05, shield 0.1 (sum 1; weights I). A worn piece gives `AR × armour skill / iBaseArmorSkill (30)`; an empty slot gives Unarmored `fUnarmoredBase1 × U × fUnarmoredBase2 × U` (0.0065 U²; creatures 0). Rating = Σ weight × slot value. Two pieces in one slot: the better counts.
- **Mitigation:** `applyArmor(d, r) = d × max(d / (d + r), 0.25)` (floor = the value of `fCombatArmorMinMult`); 0 for d ≤ 0. Item condition is not considered yet.

## 4. Fatigue costs and falls (`swingFatigueCost`, `jumpFatigueCost`, `fatigueRegenPerSecond`, `fallDamage`)

- Swing: `2 + 0.25 × weapon weight × swing` (`fFatigueAttackBase`, `fWeaponFatigueMult`; unarmed weight 0).
- Running and sprinting cost nothing (a remaster rule). Jump: `max(2, 8 − 0.04 × Acrobatics)` (ours).
- Regen: `2.5 + 0.02 × Endurance` per second (`fFatigueReturnBase`, `fFatigueReturnMult`).
- Falls: none up to `fFallDamageDistanceMin` (400 units); beyond it
  `(fFallDistanceBase + fFallDistanceMult × excess) × (fFallAcroBase + fFallAcroMult × (100 − Acrobatics))` (I).

## 5. Skill use (`useSkill`, `skillUseValue`, `skillProgressNeeded`)

- Experience for one use = SKIL use value for the kind of use (spec/esm.md §4.19); the caller passes it as `amount`.
- Needed for the next point: `(skill + 1) × m`, m = `fMajorSkillBonus` 0.75 / `fMinorSkillBonus` 1 / `fMiscSkillBonus` 1.25, × `fSpecialSkillBonus` 0.8 when the skill is of the class specialization.
- When progress reaches it: skill + 1 (max 100), progress resets to 0 (surplus dropped), and every rise adds to `Character::levelProgress` (§7, Levels).

## 6. Crime (`bounty`, `fine`, `jailDays`, `witnessReports`)

| Crime | Bounty | GMST (value) |
|---|---|---|
| Trespass | fixed; also working at a lock of others, from the moment somebody sees it, whether it opens or not. A door is theirs if what is behind it is | `iCrimeTresspass` (5; the GMST is spelled so) |
| Pickpocket | fixed | `iCrimePickPocket` (25) |
| Theft | stolen value × `fCrimeStealing` (1), rounded, at least 1; 0 for nothing stolen | (I) |
| Assault | fixed | `iCrimeAttack` (40) |
| Murder | fixed | `iCrimeKilling` (1000) |

- Fine paid to a guard = the bounty (I). Jail = ⌈bounty / `iDaysinPrisonMod` (100)⌉ days, at least 1 for any bounty (I).
- A witness reports when it is an NPC with AIDT alarm ≥ 50 (`kWitnessAlarm`, I); creatures never report. Guards have alarm 100. **Whose it is, or who is of the guild it belongs to, reports a theft or work at a lock they see whatever their alarm** (ours). They look from the eyes (155 cm, a beast from 0.8 of its height), not from the hips: shop counters are 90 cm high.
- **Told:** when a crime is reported the player hears so (`sCrimeMessage`).
- **Heard (ours):** blows and a death are also heard, through a wall, by whoever is within 8 m; from one who sneaks within 4 m; from the invisible not at all, as nobody knows who it was. Theft, pockets, locks and beds make no noise.
  Only those who saw it judge the player for it (7, 9).
- **Beds:** somebody else's bed is marked as owned and may be slept in. Lying down in it is trespass if it is seen, and then there is no sleep either.
- `iCrimeThreshold` (1000), `iCrimeThresholdMultiplier` (10), `fCrimeGoldDiscountMult` (0.5) and `fCrimeGoldTurnInMult` (0.9) exist but are not used yet.

## 7. Social rules (`ash/social`)

Numbers come from GMSTs where one exists. Unless marked otherwise the formulas are ours (I), written from the data and
public knowledge of the original.

- **Rank Requirement** (dialogue function): 0 neither, 1 skills and attributes, 2 faction reputation, 3 both, for the
  next rank. One favoured skill at the higher figure and two at the lower.
- **Disposition**: §7.1.
- **Refusal topics** ("Service Refusal", "Info Refusal"): the disposition on a line is a ceiling, not a minimum.
- **Barter**: prices are §7.2. A merchant sells what they carry and what lies in containers they own; their gold refills after a day.
- **Training**: skill x iTrainingMod before haggling; one point, two hours; never past the trainer or the governing
  attribute.
- **Travel**: distance / fTravelMult gold and distance / fTravelTimeMult hours; guild guides fMagesGuildTravel, no time.
- **Persuasion**: chance from speechcraft (bribes: mercantile), personality, luck and level on both sides.
- **Levels** (remastered): every skill increase counts toward the next level, a major skill 1.5, a minor 1.25, any
  other 1; at iLevelUpTotal points the level is taken on rest. Three attributes are chosen, each raised by 1 to 5 by
  the increases of its skills since the last level (none 1, 1-4 2, 5-7 3, 8-9 4, 10+ 5; Luck always 1). Health follows
  Endurance and level.

### 7.1 Disposition (own design, 28 December 2026)
Record value and past changes, then: race, disease, drawn weapon and personality from the game's settings (fDispRaceMod,
fDispDiseaseMod, fDispWeaponDrawn, fDispPersonalityMult, fDispPersonalityBase).
- Faction, own: 8 plus 3 per rank; expelled -20.
- Faction, others: 4 x the recorded reaction x (1 + rank / 10) for each of the player's factions. The best and the worst
  are added together, within 30 either way. fDispFactionMod and the fDispFactionRank settings are not used.
- Bounty: -5 x log2(1 + bounty / 100), at most 40.

### 7.2 Prices (own design, 28 December 2026)
- Haggling, 0 to 100: 0.7 mercantile + 0.2 personality + 0.1 luck, times 0.6 when exhausted up to 1 when rested.
- Margin = 2 to the power of -(1.5 x edge + 0.5 x warmth), from 0.1 to 4. Edge is the player's haggling less the
  merchant's, over 100. Warmth is (disposition - 50) / 50.
- The player pays value x (1 + 0.25 margin), rounded up, and gets value / (1 + 1.5 margin), rounded down, at least 1.
- Buying never costs less than the value and selling never brings more, so trading back and forth cannot profit.

Both replace earlier rules without a recorded source (docs/audit-originality-2026-12-28.md, H1 and M1). They were written
from the needs above, by the lead, who has not read any other implementation's code for them.

### 7.3 Opinions that wear off (ours, I)
- Of what admiring or a bribe wins half lasts; the other half fades evenly over 48 hours. What a threat wins fades whole. What is lost, by failing or taunting, stays lost.
- A visit to a merchant with a deal in it is worth `iBarterSuccessDisposition` (1), each offer refused `iBarterFailDisposition` (-1), counted when the window is shut. At most 5 either way at a time, and it fades in the same 48 hours.
- Disposition, persuasion and the conditions of dialogue take the player's attributes and skills as magic has them; what a rank asks for does not.

### 7.4 One offer (ours)
- "Several things in one offer" in the barter window: what is picked goes in, picked again it comes out, and one line shows the total and strikes the deal. Each price is that of its row, haggling included; the merchant agrees or refuses once,
  to all of it. Goods pay for goods; what is owed to the player beyond the merchant's gold is lost, as with a single sale.

## 8. Magic (`ash/magic`, `AshMagic`)

Unless marked otherwise the rules are ours (I).

- **Casting** (remastered): spells are cast directly (Q), with a weapon out or not, and never fail. Cost is the record's,
  or worked out from the effects when auto-calculated, times 1.25 at school skill 0 down to 0.75 at 100. Powers cost
  nothing and work once a day.
- **Range**: self applies at once; touch hits what is in reach ahead; target flies as a bolt and covers its area (feet)
  where it lands, never the caster.
- **Effects**: magnitude is rolled once per cast; recasting the same source replaces it. Harmful effects are reduced
  by resistance and raised by weakness: fire, frost, shock and poison by their own, everything else by that to magicka.
- **The mind**: calm, frenzy, demoralize, rally, command and turn undead hold while the spell does, only on the kind they name (person, creature, undead) and only on somebody whose level is no higher than the magnitude.
  A blow ends calm. The frenzied go for whoever is nearest. The commanded follow the player.
- **Hiding**: invisibility ends when the player strikes, casts, talks or takes something (a worn one does not). Chameleon shortens the distance one is noticed from by its magnitude in percent.
- **Pools**: a change of Intelligence changes magicka by the character's own multiple, Strength, Willpower, Agility and Endurance change fatigue; health does not follow. No attribute or skill falls below 0.
- **Reflect** sends back what harms, and of a spell's parts only those that can be: what the records leave to no spellmaker and no enchanter (Sun Damage, vampirism, stunted magicka) lands all the same, and so does
  whatever helps (I). It goes to whoever cast it.
- **Burden** on others: beyond five times their strength they only walk, as the player does. **Sun Damage** burns anybody outdoors between six and twenty o'clock, in any weather (I).
- **Seeing**: Night Eye 25 is one stop brighter, three at most; Blind 12.5 one stop darker, six at most (I).
- **Being seen through** (looks only): the invisible to 6 %, one's own hands to 30 %; the chameleon by 0.85 of its magnitude in percent (I).
- **Elemental shields** also hurt whoever strikes from near by: magnitude x `fElementalShieldMult` (0.1), less their resistance.
- **Corprus**: what it takes and gives grows by its own size each whole day, less in proportion to Resist Corprus and more to Weakness (I); at 100 % it stays as it began. Resist Corprus, not Resist Blight, also counts for catching it. Cure Blight does not touch it.
- **Others' magic**: they heal below 45 % health; else, four times in ten, prepare (summon, one creature at a time; bound arms; shields, resistances, fortifying, hiding), else harm. The same with scrolls and enchanted
  things, three times in ten even if they have a spell. Potions: what they need, and in a fight whatever makes them better, one in six seconds.
- **Making**: magnitudes 1 to 100, 1 to 1,440 seconds, up to 50 feet; no failing.
- **Abilities, diseases, curses and constant enchantments** last as long as they are known or worn.
- **Scrolls** are used up. **"When used" items** spend charge (less with Enchant skill) and get one point back an hour.
  **"On strike" weapons** spend charge on each hit that lands.
- **Ingredients**: eating gives the first effect, magnitude 1 + alchemy/20 for 10 + alchemy/5 seconds.
- **Sanctuary**: there is no to-hit roll, so it lowers damage taken by half its magnitude in percent.
- **Levitate, Water Walking, Slow Fall, Jump, Swift Swim** change the player's movement; **Paralyze** stops it.
- **Mark, Recall, Interventions** move the player; an intervention goes to the marker nearest to where one stands, or
  indoors to where the nearest way out comes out, however many rooms away.

- **Magicka returns** (ours, after the later game): each second `(0.75 + 0.02 x Willpower) / 100` of the whole; an hour waited or slept counts as 120 s. Not under Stunted Magicka. Always on; only a test run can turn it off (`SlowMagicka`).
- **The Cast button**: the spell leaves the hands after 0.45 s; the next can begin after 1.1 s, and no blow before. What cannot be cast says so at once.

## 9. Fighting behaviour (ours)

- **Blocking** (right mouse): only from the front. A shield takes 40% of a blow plus half a percent per Block point, a
  weapon or bare hands 25% plus 0.35; it costs fatigue and trains Block. NPCs with a shield block now and then
  (chance Block/200).
- **Shooting**: bows and crossbows use the worn ammunition or the best carried; thrown weapons use themselves. The
  missile drops with distance. Half of those that strike an actor can be taken back from it.
- **NPCs** shoot or cast when out of reach and able to see; casters heal themselves below 45% health.
- **Fleeing**: at once for Flee 90+ with Fight under 50; otherwise when health falls under Flee x 0.4 percent.
- **Help**: against whoever began a fight by themselves (never one that a script ordered) come, from within 15 m if they can see it, at most three: guards, for the player too unless a bounty stands; and those of the
  same house or guild with Fight 30 or more, for the player if they are a member and liked (50). Afterwards they walk back.
- **Witnesses** of an assault think 10 less of the player, of a murder 25. With Fight 60 (their own people 30, or 40 if the player is of the same house or guild) they attack, unless Flee is 60; their own people also if they come to see the fight later, within 15 m; with Flee 30 they run. Guards arrest.
- **Companions** let three stray blows of the player's pass in a fight, and a blow at one is no crime.
- **Among people**: walkers steer round whoever is within some 1.5 m ahead; two who meet each keep to their right. One who stands and is walked into for 0.3 s steps aside (or back, between walls) and returns after 5 s.
  Those who may wander 2.5 m or more stroll between the points of the data's path grid within their round.
- **Torches**: outdoors from 20 to 6 o'clock whoever has a torch in their record (every guard of a town) holds it, in place of a shield, and one in three of those who walk about; put away to fight. At most the sixteen
  nearest give light.
- **Paths**: straight when the way is clear, otherwise over the cell's pathgrid (PGRD), grids joined at cell borders.


## 10. Sneaking, theft and pockets (ours)

- A sneaking player is noticed only by who could see them (no wall between), within `noticeRange`, longer or shorter by a quarter with the watcher's own Sneak: 1500 cm, shrunk by Sneak and Agility/5 (to a seventh at 120),
  times 0.15 from behind and 0.7 while still. Never less than 120 cm in front, 50 cm behind. Sight lines still apply.
- A blow on someone who has not noticed and is not fighting does four times the damage.
- Pockets: only from behind, and `value / 10 + weight x 5 <= Sneak + Agility / 4 - 10`. Weapons, armour and clothing
  cannot be lifted. Failing is the pickpocket crime.
- Taking an owned item, or from an owned container, is theft. Faction property is free to members of the rank.
  Items so taken are marked stolen; paying the fine in full removes them.
- The Tribunal assassins leave sleepers below level 15 alone (the original sends them from level 1).

## 11. Sounds that come again and again (ours)

- A sound of something done repeatedly is never twice quite alike: its pitch varies by up to 7 % either way. This holds for steps, blows and swings, doors and locks, and things taken up, put down, gathered, eaten or drunk.
- It does not hold for buttons and menus, music, voices and loops. A creature's cry has a pitch of its own, by who it is, varied by 3 %.
- `AshTone::Varied()` gives the pitch. A new sound of this kind uses it.
- The creaks of Dwemer halls are heard one at a time, then 8 to 20 s of quiet.

## 12. In and on the water (ours)

- **Swimming**: where the water stands higher than 0.72 of their height, people swim, at 0.55 of their running speed and at most 260 cm/s, head out. They dive after somebody up to 12 m away while more than 7 s of breath are left.
  Creatures swim if their record says so (flag 0x10); the others stay on the shore. At peace people keep out of deep water, but follow and travel through it.
- **Breath**: as the player's: `fHoldBreathTime`, then `fSuffocationDamage` each second, not under Water Breathing. Only for people whose head was above water before, so that nobody the data puts under water drowns.
- **Fish and flyers at peace** go about within their wander distance (at most 30 m), fish between bed and surface, flyers 1.8 m or more above the ground.
- **Flight**: a way out is chosen for its room and for leading away, and kept for 0.8 s.
- **Water thrown up**: a fall into the water faster than 220 cm/s (a drop of a quarter of a metre) throws it up, at 200 to 750 cm/s for falls up to 1400 cm/s; whoever runs or swims faster than 260 cm/s through it throws a little every 90 cm.
- **The sea floor**: where the data has no land it goes on from the edge of the land there is, falls to 2048 units (27 m) within 1.25 squares, and lies there with low dunes. It is made of sand.
- **Rings**: every 55 cm waded or swum, now and then about who stands, when somebody or an arrow falls in; twelve at once, within 40 m. Rain makes its own within 25 m.


## 17. What moves by itself (ours, where the data does not say)

- **Banners** with a script (`OutsideBanner`) do what it says. One without does the same by itself: in thunder, ash, blight and blizzards the file's `Idle3` (it flies), else `Idle2` (it stirs) or, 37 times in a hundred, nothing for 1 to 4 s. In a room it hangs still.
- **Banners that go round for ever** (Vivec's) each begin at another moment.
- **A silt strider** goes through its `Idle` (26.6 s). `Idle2`, in which a leg travels five metres, is not used: nobody has looked whether it clears the platforms.
- **At rest far away**: beyond 160 m, a silt strider beyond 300 m.
- **Memory**: what nothing has shown for 10 minutes is let go of.

## 18. Drawing, leaping, and how people meet a werewolf

- **Drawing:** who begins a fight draws first, with the movement the data has for that way of holding (at most 1.2 s), and puts the weapon away with the other one when the fight is over. Whoever is still putting it away need not draw again.
- **Leaping (ours):** people, not beasts, leap in a fight and when they follow somebody: up a ledge of 45 to 120 cm to who stands higher, down as much as 3.5 m to who stands lower, and over a gap of up to 2.3 m; not on errands of a script, never into deep water, nor carrying more than they can run with. Slopes and stairs are walked.
- **A werewolf in sight:** people of level 20 or more attack (`iWereWolfLevelToAttack`), and so do guards and who would attack anyway (I); the others run.
- **Known as a werewolf** is who is seen *changing*, either way, by somebody who reports crimes, within `fAlarmRadius`: `PCKnownWerewolf` is set, and `iWereWolfBounty` (1000) comes on their head, once. The game's scripts take it back with the curse.
- **Silver** does `fWereWolfSilverWeaponDamageMult` (2) times the harm to a werewolf, whoever it is, before armour. The beast's reach is that of a weapon of 1.3 (`fCombatDistanceWerewolfMod` 0.3 more).
