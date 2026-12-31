#include "KER_action.h"
#include "KER_armature.h"
#include "KER_deform.h"
#include "KER_lib_id.h"
#include "KER_mesh.h"
#include "KER_mesh.hh"
#include "KER_modifier.h"
#include "KER_object.h"
#include "KER_object_deform.h"

#include "ED_armature.h"

#include "LIB_task.hh"
#include "LIB_listbase.h"
#include "LIB_math_matrix.hh"
#include "LIB_math_matrix.h"
#include "LIB_math_rotation.h"
#include "LIB_math_vector.hh"
#include "LIB_math_vector.h"
#include "LIB_math_quaternion.hh"
#include "LIB_map.hh"
#include "LIB_path_utils.h"
#include "LIB_span.hh"
#include "LIB_vector_set.hh"
#include "LIB_utildefines.h"

#include "RM_include.h"

#include "psk.h"

#include "psk_bone_orientation.hh"
#include "psk_import_common.hh"
#include "psk_import_mesh.hh"

#include <iomanip>

namespace rose::io::psk {

ROSE_INLINE rose::VectorSet<std::string> get_skin_bone_name_set(const rose::Span<PskBone>& bones) {
	rose::VectorSet<std::string> name_set;
	for (const PskBone &bone : bones) {
		name_set.add(bone.name);
	}
	return name_set;
}

bool import_mesh(PskImportContext *context, const void *data, size_t size, const char *filename) {
	bool has_error = false;

	rose::Span<PskPoint> points;
	rose::Span<PskVertex> vertices;
	rose::Span<PskTriangle> triangles;
	rose::Span<PskBone> bones;
	rose::Span<PskRawBoneInfluence> weights;

	for (const PskChunk *chunk = PSK_chunk_begin(data, size); chunk; chunk = PSK_chunk_next(data, size, chunk)) {
		const PskChunkHead *head = &chunk->head;
		
		const int lo = *(const int *)POINTER_OFFSET(head->chunk_id, 0x0);
		switch (lo) {
			/**
			 * File header
			 * Chunk ID is "ACTRHEAD", type flags value is decimal 1999801 or lower for the file version described in this article. 
			 * Data size and data count are zero, denoting an empty chunk body.
			 */
			case 'RTCA': {
				if (!STREQ((const char *)head->chunk_id, "ACTRHEAD")) {
					return NULL;
				}
			} break;
			/**
			 * Points
			 * Lists the vertex points the mesh consists of. Data set type is Point.
			 */
			case 'STNP': {
				ROSE_assert_msg(head->data_size == sizeof(PskPoint), "Invalid point record size");
				if (head->data_size != sizeof(PskPoint)) {
					has_error |= true;
					break;
				}

				points = rose::Span<PskPoint>((const PskPoint *)chunk->data, head->data_count);
			} break;
			/**
			 * Wedges
			 * Lists the wedges, which basically assign a material UV coordinate to a particular mesh point. 
			 * Data set type is Vertex.
			 */
			case 'WXTV': {
				ROSE_assert_msg(head->data_size == sizeof(PskVertex), "Invalid vector record size");
				if (head->data_size != sizeof(PskVertex)) {
					has_error |= true;
					break;
				}

				vertices = rose::Span<PskVertex>((const PskVertex *)chunk->data, head->data_count);
			} break;
			/**
			 * Faces
			 * List of triangle faces, combining three wedges to a triangle. Data set type is Triangle.
			 */
			case 'ECAF': {
				ROSE_assert_msg(head->data_size == sizeof(PskTriangle), "Invalid triangle record size");
				if (head->data_size != sizeof(PskTriangle)) {
					has_error |= true;
					break;
				}

				triangles = rose::Span<PskTriangle>((const PskTriangle *)chunk->data, head->data_count);
			} break;
			/**
			 * Materials
			 * List of materials used by the mesh. Data set type is Material.
			 */
			case 'TTAM': {
			} break;
			/**
			 * Reference bones
			 * List of skeletal bones, their reference position and how the skeletal bone tree looks. Data set type is Bone.
			 */
			case 'SFER': {
				if (!STREQ((const char *)head->chunk_id, "REFSKELT")) {
					break;	// return false;
				}

				ROSE_assert_msg(head->data_size == sizeof(PskBone), "Invalid bone record size");
				if (head->data_size != sizeof(PskBone)) {
					has_error |= true;
					break;
				}

				bones = rose::Span<PskBone>((const PskBone *)chunk->data, head->data_count);
			} break;
			/**
			 * Influences
			 * Defines how points are affected when bones move. Data set type is RawBoneInfluence.
			 */
			case 'WWAR': {
				if (!STREQ((const char *)head->chunk_id, "RAWWEIGHTS")) {
					break;	// return false;
				}

				ROSE_assert_msg(head->data_size == sizeof(PskRawBoneInfluence), "Invalid weights record size");
				if (head->data_size != sizeof(PskRawBoneInfluence)) {
					has_error |= true;
					break;
				}

				weights = rose::Span<PskRawBoneInfluence>(static_cast<const PskRawBoneInfluence *>((void *)chunk->data), head->data_count);
			} break;
			case 'RTXE': {
				if (!STREQ((const char *)head->chunk_id, "EXTRAUVS")) {
					break;	// return false;
				}
			} break;
			default:
				fprintf(stderr, "[PSK] Invalid chunk id '%s' found.\n", (const char *)head->chunk_id);
				/** Return false?! */
				break;
		}
	}

	rose::VectorSet<std::string> bone_names = get_skin_bone_name_set(bones);

	Object *obarmature = NULL;
	Object *obmesh = NULL;

	if (true /* should import armature */) {
		Armature *armature = KER_armature_add(context->main, filename);
		obarmature = KER_object_add_for_data(context->main, context->scene, OB_ARMATURE, NULL, &armature->id, false);

		ED_armature_edit_new(armature);

		rose::Vector<PskImportBone> import_bones;
		for (const size_t bone_index : bones.index_range()) {
			PskImportBone import_bone = PskImportBone(bone_index, &bones[bone_index]);
			PskBone psk_bone = bones[bone_index];

			psk_bone.parent_index = std::max(0, psk_bone.parent_index);

			import_bone.local_rotation = Quaternion(
				psk_bone.bone_pos.orientation.w,
				psk_bone.bone_pos.orientation.x,
				psk_bone.bone_pos.orientation.y,
				psk_bone.bone_pos.orientation.z
			);

			import_bone.local_translation = float3(
				psk_bone.bone_pos.position.x,
				psk_bone.bone_pos.position.y,
				psk_bone.bone_pos.position.z
			);

			if (psk_bone.parent_index == 0 && bone_index == 0) {
				import_bone.world_rotation_matrix = rose::math::from_rotation<float3x3>(import_bone.local_rotation);
				import_bone.world_matrix = rose::math::from_location<float4x4>(import_bone.local_translation);
			}
			import_bones.append(import_bone);
		}

		for (const size_t bone_index : import_bones.index_range()) {
			PskImportBone *bone = &import_bones[bone_index];
			if (bone->bone->parent_index == 0 and bone_index == 0) {
				continue;
			}

			PskImportBone *parent = &import_bones[bone->bone->parent_index];
			bone->parent = parent;
			const float3 translation = parent->world_matrix.location() + parent->world_rotation_matrix * bone->local_translation;
			bone->world_matrix = rose::math::from_location<float4x4>(translation);
			bone->world_rotation_matrix = parent->world_rotation_matrix * rose::math::from_rotation<float3x3>(rose::math::conjugate(bone->local_rotation));
		}

		for (const size_t bone_index : import_bones.index_range()) {
			PskImportBone *bone = &import_bones[bone_index];
			ED_armature_ebone_add(armature, bone_names[bone->index].c_str());
		}

		for (const size_t bone_index : import_bones.index_range()) {
			PskImportBone *bone = &import_bones[bone_index];
			EditBone *edit_bone = static_cast<EditBone *>(LIB_findlink(armature->ebonebase, bone->index));

			if (bone->parent != nullptr) {
				edit_bone->parent = static_cast<EditBone *>(LIB_findlink(armature->ebonebase, bone->parent->index));
			}
			else {
				bone->local_rotation = rose::math::conjugate(bone->local_rotation);
			}

			/* Rotation is exactly world_rotation_matrix. The root's extra conjugate dance in the Python
			 * cancels out, so it isn't needed. */
			const float3 head = bone->world_matrix.location();

			float mat[4][4];
			unit_m4(mat);
			copy_m4_m3(mat, bone->world_rotation_matrix.ptr());
			copy_v3_v3(mat[3], head);

			copy_v3_v3(edit_bone->head, head);
			copy_v3_v3(edit_bone->tail, head);
			edit_bone->tail[1] += 1.0f;

			ED_armature_ebone_from_mat4(edit_bone, mat);
		}

		/**
		 * Bones that don't point at a child look nothing like a regular rig, so (unless told otherwise) point them at their
         * children. The original orientation is remembered so that animations remain compatible with the PSK.
		 */
		// if (true /* bone orientation == align to children */) {
		//	TODO!
		// }

		ED_armature_edit_apply(context->main, armature);
		ED_armature_edit_free(armature);

		context->imported_armatures.append(armature);
		context->imported_objects.append(obarmature);
	}

	if (true /* should import mesh */) {
		Mesh *mesh = KER_mesh_add(context->main, filename);
		obmesh = KER_object_add_for_data(context->main, context->scene, OB_MESH, NULL, &mesh->id, false);

		RMesh *rm = RM_mesh_create();

		for (const PskPoint &point : points) {
			RMVert *vert = RM_vert_create(rm, float3(point.location.x, point.location.y, point.location.z), NULL, RM_CREATE_NOP);
		}

		RM_mesh_elem_table_ensure(rm, RM_VERT);

		size_t invalid_face_count = 0;
		for (const PskTriangle &triangle : triangles) {
			int3 wedges_index = int3(triangle.wedge_index[2], triangle.wedge_index[1], triangle.wedge_index[0]);
			int3 points_index = int3(vertices[wedges_index.x].index, vertices[wedges_index.y].index, vertices[wedges_index.z].index);
			RMVert *verts[] = {rm->vtable[points_index.x], rm->vtable[points_index.y], rm->vtable[points_index.z]};

			if (!RM_face_create_verts(rm, verts, 3, NULL, RM_CREATE_NOP, true)) {
				invalid_face_count++;
				continue;
			}
		}

		if (invalid_face_count > 0) {
			fprintf(stderr, "[PSK] Failed to load %zu faces.\n", invalid_face_count);
		}

		RM_mesh_elem_table_ensure(rm, RM_FACE);

		RM_mesh_rm_to_me(context->main, rm, mesh, NULL);

		RM_mesh_free(rm);

		if (obarmature) {
			ModifierData *md = KER_modifier_new(MODIFIER_TYPE_ARMATURE);
			ArmatureModifierData *amd = reinterpret_cast<ArmatureModifierData *>(md);
			amd->object = obarmature;
			LIB_addtail(&obmesh->modifiers, md);
			obmesh->parent = obarmature;
		}
		
		context->imported_meshes.append(mesh);
		context->imported_objects.append(obmesh);
	}

	return has_error;
}

}  // namespace rose::io::psk
