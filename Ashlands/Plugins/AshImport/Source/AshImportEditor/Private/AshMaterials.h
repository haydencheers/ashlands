// Master materials generated in code (docs/importer.md "Materials").
//
// Mesh masters (Opaque / Masked / Translucent), parameters:
//   BaseTexture (texture)        base colour map
//   Diffuse (vector, white)      NiMaterialProperty diffuse, used when vertex colours are off
//   VertexColorAmount (scalar)   1 = vertex colour replaces Diffuse
//   Emissive (vector, black)     NiMaterialProperty emissive, multiplied by the texture
//   Alpha (scalar, 1)            NiMaterialProperty alpha
//   BaseColor = Tex.rgb * lerp(Diffuse, VertexColor.rgb, VertexColorAmount)
//   Emissive  = Tex.rgb * Emissive
//   Opacity / OpacityMask = Tex.a * Alpha * lerp(1, VertexColor.a, VertexColorAmount)
//   ClipValue (scalar, 0.5)      masked only: the alpha cut-off (the mask is shifted so the material clip stays 0.5)
//
// The game uses copies of the three mesh masters saved as our own content in /Game/Ashlands/Materials
// (-run=AshMaterials); they contain nothing from the original data and are committed.
//
// Terrain master, parameters:
//   LandTextures (Texture2DArray) every land texture, slot 0 = default
//   LandIndex (18x18 texture)     slot per tile in red, one-tile border from neighbour cells
//   BlendWidth (scalar, 0.35)     fraction of a tile over which neighbouring textures blend
//   UV0 is in tile units (0..16 across a cell). Four neighbouring tiles are sampled and blended
//   with sharpened bilinear weights; the result is multiplied by the vertex colour (VCLR).
//
// Art packs (docs/packs-and-mods.md): Pack* are the same with NormalMap and OrmMap; M_AshPackTerrain adds PackBase, PackNormal
// and PackOrm arrays, chosen per tile through LandIndex.
//
// Grass (docs/packs-and-mods.md "Scatter"), for instances with four numbers each: the ground's colour and the rank (0 to 1).
//   The foot (vertex colour 0) takes the ground's colour by GroundTint, the tip (1) moves by Wind; pieces go one after another,
//   the highest rank first, between FadeFrom and FadeTo (cm). M_AshGrassCut also cuts holes at half see-through.
//
// Sky (AshSky.cpp, spec/world.md §4), on a ball round the eye: the engine's air and sun, and behind them stars and two moons.
//   Stars, Turn (how far the stars have gone round, radians); MasserPicture, MasserTo and MasserSide (unit vectors: towards it, and
//   the right of its picture), MasserSize (tangent of half its width), MasserLight (its picture's colour and strength), MasserHides (how
//   much of the stars its disc covers); the same for Secunda.
//
// Weather (AshStorm.cpp). M_AshSkyfall: squares that lie in rows, each with four random numbers and put in place here; Shape 0 a streak, 1 ash, 2 snow,
//   3 a splash, 4 lightning. Slide: where it has all fallen to, as a share of Box; Map: the height of the highest thing at each place
//   (a repeating map of 96 m about Mid), under which nothing falls. M_AshDust: dust or mist in the volumetric fog. M_AshGround and
//   M_AshGroundWet: decals that lay snow, ash or wet over what lies open to the sky, and make the wet shine.
//
// Magic (AshSpellShow.cpp). M_AshSpell and M_AshSpellMist: the motes of a spell's look (ash/nif/Show.h), light added or drawn over; each square knows when
//   it is born and how it goes, the rest follows from the time. By the component (custom primitive data): 0 Start, 1 Loop, 2 End, 3 Strength,
//   4 to 6 Drift (cm a second it flies, so that motes stay behind). M_AshSpellShell: a shell with a sliding picture; 0 Strength, 1 and 2 the slide.
//   M_AshGlow: laid over a thing or a person: bands of light that move; Colour, Strength. M_AshVeil: a surface seen through by degrees; 7 Share.
// Things that move by their own file (AshMoving.h). M_AshMove*: the mesh masters and the packs' ones, with
//   Flow: the picture slides, repeats a second across and down, and sways (how far, seconds for one);
//   Moves, Normals (tables: a column for each point, a row for each moment), Points, Rows, Long (seconds), Turns (there is a table of
//   normals), Rest (cm from the eye, beyond which nothing bends). The point's column is in texture coordinate 1. Custom primitive data 0
//   to 3: the world time it began, from where in the table and how far (shares of it), and whether it goes round.
// M_AshLayer*: the mesh masters with the originals' other pictures (spec/nif.md 15): Dark and Glow (which picture), DarkAmount and GlowAmount, DarkUv and
//   GlowUv (0 or 1, the set of coordinates), Mirror (0 to 1: how much of the surroundings it shows). The moving masters have them as well.
// M_AshSplash (AshRipples.cpp): water thrown up. The squares of the weather; At, Age (s), Power (cm a second).
#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UPackage;

namespace AshMaterials
{
enum class EKind { Opaque, Masked, Translucent, Terrain, Precipitation, DistantLand, Water, PackOpaque, PackMasked, PackTranslucent, PackFoliage, Flame, Smoke, Blaze, MapOver, PackTerrain, Foliage, Grass, GrassCut, Sky, Fall, Dust, Cover, Shine, Puddle, Spell, SpellMist, SpellShell, Glow, Veil, MoveOpaque, MoveMasked, MoveTranslucent, MovePackOpaque, MovePackMasked, MovePackTranslucent, Splash, LayerOpaque, LayerMasked, LayerTranslucent, Adds };

// DefaultArray: default texture for the terrain master's array sampler (a material cannot compile
// with an empty Texture2DArray sampler).
// DefaultIndex: linear (non-sRGB) default for the LandIndex sampler.
UMaterial* Build(UPackage* Package, FName Name, EKind Kind, class UTexture* DefaultArray = nullptr, class UTexture* DefaultIndex = nullptr, class UTexture* LinearArray = nullptr);
}
