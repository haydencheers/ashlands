// Shared by the game (runtime-built meshes) and the importer.
// Conversion from original-game space to Unreal space. Documented in spec/units.md.
//
// Original: right-handed, Z up, X east, Y north, one length unit ("unit").
// Unreal:   left-handed, Z up, X forward, Y right, centimetres.
//
// We map X -> X, Y -> -Y, Z -> Z and scale by UnitScale cm/unit. Mirroring one axis flips
// handedness: counter-clockwise front faces become clockwise, which is Unreal's front face, so
// triangle order is kept as stored. Rotation matrices are conjugated by
// F = diag(1, -1, 1): A_ue = F * A * F.
#pragma once

#include "CoreMinimal.h"

#include <array>
#include <string>

namespace AshConvert
{
	// Default cm per original unit (spec/units.md §1): a standing adult (top of head about 133 units)
	// is 175 cm tall.
	inline constexpr float DefaultUnitScale = 1.32f;

	inline FVector Position(const std::array<float, 3>& P, float Scale)
	{
		return FVector(P[0] * Scale, -P[1] * Scale, P[2] * Scale);
	}
	inline FVector3f Position3f(float X, float Y, float Z, float Scale)
	{
		return FVector3f(X * Scale, -Y * Scale, Z * Scale);
	}
	inline FVector3f Direction3f(float X, float Y, float Z)
	{
		return FVector3f(X, -Y, Z);
	}

	// M is an original-space rotation in the as-stored convention (v' = M v, row-major 9 floats).
	inline FQuat Rotation(const std::array<float, 9>& M)
	{
		// A = F M F flips the sign of every element with exactly one index equal to 1 (the Y axis).
		auto A = [&](int R, int C) {
			const float Sign = ((R == 1) != (C == 1)) ? -1.f : 1.f;
			return Sign * M[R * 3 + C];
		};
		// FMatrix multiplies row vectors (v' = v * Mat), so Mat = transpose(A).
		FMatrix Mat = FMatrix::Identity;
		for (int R = 0; R < 3; ++R)
			for (int C = 0; C < 3; ++C)
				Mat.M[R][C] = A(C, R);
		// Some of the plugins' people have bones a little out of true: the engine stopped for ten seconds to complain of each kind.
		const FVector X = Mat.GetScaledAxis(EAxis::X).GetSafeNormal(UE_SMALL_NUMBER, FVector::XAxisVector);
		FVector Y = Mat.GetScaledAxis(EAxis::Y);
		Y = (Y - X * (X | Y)).GetSafeNormal(UE_SMALL_NUMBER, FVector::YAxisVector);
		const FVector Z = (X ^ Y) * (((X ^ Y) | Mat.GetScaledAxis(EAxis::Z)) < 0.0 ? -1.0 : 1.0);
		return FQuat(FMatrix(X, Y, Z, FVector::ZeroVector)).GetNormalized();
	}
}
