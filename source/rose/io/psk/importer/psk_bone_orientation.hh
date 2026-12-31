#pragma once

#include "LIB_math_matrix.hh"
#include "LIB_math_vector.hh"
#include "LIB_math_quaternion.hh"

#include "psk.h"

namespace rose::io::psk {

using rose::math::Quaternion;

struct PskImportBone {
	PskImportBone(int index, const PskBone *bone);

	int index = -1;
	const PskBone *bone = nullptr;
	PskImportBone *parent = nullptr;
	Quaternion local_rotation = Quaternion::identity();
	Quaternion original_rotation = Quaternion::identity();
	Quaternion post_rotation = Quaternion::identity();
	float3 local_translation = float3();
	float3 original_location = float3();
	float3x3 world_rotation_matrix;
	float4x4 world_matrix;
};

}  // namespace rose::io::psk
