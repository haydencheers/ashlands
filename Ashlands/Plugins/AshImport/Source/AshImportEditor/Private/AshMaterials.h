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
//
// Terrain master, parameters:
//   LandTextures (Texture2DArray) every land texture, slot 0 = default
//   LandIndex (18x18 texture)     slot per tile in red, one-tile border from neighbour cells
//   BlendWidth (scalar, 0.35)     fraction of a tile over which neighbouring textures blend
//   UV0 is in tile units (0..16 across a cell). Four neighbouring tiles are sampled and blended
//   with sharpened bilinear weights; the result is multiplied by the vertex colour (VCLR).
#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UPackage;

namespace AshMaterials
{
enum class EKind { Opaque, Masked, Translucent, Terrain, Precipitation, DistantLand, Water };

// DefaultArray: default texture for the terrain master's array sampler (a material cannot compile
// with an empty Texture2DArray sampler).
// DefaultIndex: linear (non-sRGB) default for the LandIndex sampler.
UMaterial* Build(UPackage* Package, FName Name, EKind Kind, class UTexture* DefaultArray = nullptr, class UTexture* DefaultIndex = nullptr);
}
