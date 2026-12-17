#include "KER_action.h"
#include "KER_armature.h"
#include "KER_deform.h"
#include "KER_lib_id.h"
#include "KER_mesh.h"
#include "KER_mesh.hh"
#include "KER_modifier.h"
#include "KER_object.h"
#include "KER_object_deform.h"

#include "LIB_task.hh"
#include "LIB_listbase.h"
#include "LIB_math_matrix.hh"
#include "LIB_math_matrix.h"
#include "LIB_math_vector.hh"
#include "LIB_math_vector.h"
#include "LIB_path_utils.h"
#include "LIB_span.hh"
#include "LIB_vector_set.hh"
#include "LIB_utildefines.h"

#include "psk.h"

#include "psk_import_mesh.hh"

#include <iomanip>

namespace rose::io::psk {

void import_vertex_positions(Mesh *mesh, const rose::Vector<float3> &points) {
	rose::MutableSpan<float3> positions = KER_mesh_vert_positions_for_write_span(mesh);

	ROSE_assert(positions.size() == points.size());
	for (size_t index = 0; index < points.size(); index++) {
		positions[index] = points[index];
	}
}

void import_faces(Mesh *mesh, const rose::Vector<int3> &triangles, const rose::Vector<int> &wedges) {
	rose::MutableSpan<int> face_offsets = KER_mesh_poly_offsets_for_write_span(mesh);
	rose::MutableSpan<int> corner_verts = KER_mesh_corner_verts_for_write_span(mesh);

	ROSE_assert((face_offsets.size() == triangles.size() + 1) || (face_offsets.is_empty() && triangles.size() == 0));
	for (size_t findex = 0; findex < triangles.size(); findex++) {
		const int3& face = triangles[findex];
		face_offsets[findex] = findex * int3::type_length;
		for (size_t lindex = 0; lindex < int3::type_length; lindex++) {
			size_t cindex = findex * int3::type_length + lindex;
			// Invert the order!
			size_t vertex = wedges[triangles[findex][int3::type_length - 1 - lindex]];
			corner_verts[cindex] = vertex;
		}
	}
}

Mesh *import_mesh(Main *main, Scene *scene, const void *data, size_t size, const char *filename) {
	Mesh *mesh = NULL;

	bool has_error = false;

	rose::Vector<float3> points;
	rose::Vector<int> wedges;
	rose::Vector<int3> triangles;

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

				mesh = KER_mesh_add(main, filename);
			} break;
			/**
			 * Points
			 * Lists the vertex points the mesh consists of. Data set type is Point.
			 */
			case 'STNP': {
				ROSE_assert_msg(head->data_size == sizeof(PskPoint), "Invalid point record size");
				if (mesh == NULL || head->data_size != sizeof(PskPoint)) {
					has_error |= true;
					break;
				}

				mesh->totvert = head->data_count;

				const PskPoint *data = (const PskPoint *)chunk->data;
				for (int index = 0; index < head->data_count; index++) {
					const PskVector *vector = &data[index].location;

					points.append(float3(vector->x, vector->y, vector->z));
				}
			} break;
			/**
			 * Wedges
			 * Lists the wedges, which basically assign a material UV coordinate to a particular mesh point. 
			 * Data set type is Vertex.
			 */
			case 'WXTV': {
				ROSE_assert_msg(head->data_size == sizeof(PskVertex), "Invalid vector record size");
				if (mesh == NULL || head->data_size != sizeof(PskVertex)) {
					has_error |= true;
					break;
				}

				const PskVertex *data = (const PskVertex *)chunk->data;
				for (int index = 0; index < head->data_count; index++) {
					const PskVertex *vertex = &data[index];

					wedges.append(vertex->index);
				}
			} break;
			/**
			 * Faces
			 * List of triangle faces, combining three wedges to a triangle. Data set type is Triangle.
			 */
			case 'ECAF': {
				ROSE_assert_msg(head->data_size == sizeof(PskTriangle), "Invalid triangle record size");
				if (mesh == NULL || head->data_size != sizeof(PskTriangle)) {
					has_error |= true;
					break;
				}

				mesh->totpoly = head->data_count;
				mesh->totloop = head->data_count * 3;

				const PskTriangle *data = (const PskTriangle *)chunk->data;
				for (int index = 0; index < head->data_count; index++) {
					const PskTriangle *triangle = &data[index];

					triangles.append(int3(triangle->wedge_index[0], triangle->wedge_index[1], triangle->wedge_index[2]));
				}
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
			} break;
			/**
			 * Influences
			 * Defines how points are affected when bones move. Data set type is RawBoneInfluence.
			 */
			case 'WWAR': {
				if (!STREQ((const char *)head->chunk_id, "RAWWEIGHTS")) {
					break;	// return false;
				}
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

	if (has_error) {
		KER_id_free(main, mesh);
		mesh = NULL;
	}

	if (mesh == NULL) {
		return NULL;
	}

	KER_mesh_ensure_required_data_layers(mesh);
	KER_mesh_poly_offsets_ensure_alloc(mesh);

	import_vertex_positions(mesh, points);
	import_faces(mesh, triangles, wedges);

	return mesh;
}

}  // namespace rose::io::psk
