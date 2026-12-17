#ifndef PSK_H
#define PSK_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PskChunkHead {
	/** Chunk ID. */
	unsigned char chunk_id[20];
	/**
	 * Type flags. If this value is decimal 1999801 or smaller, you are seeing the version of PSK/PSA files described here.
	 */
	int type_flags;
	/**
	 * Data size - how long each of the following data records are.
	 */
	int data_size;
	/**
	 * Data count - how many data records will follow this header.
	 * A chunk may be empty, which is indicated by a data count of zero. In that case, data size may be zero as well. This is particularly true for the file header chunk.
	 */
	int data_count;
} PskChunkHead;

typedef struct PskChunk {
	PskChunkHead head;

	unsigned char data[];
} PskChunk;

/**
 * Returns the first chunk denoted by #data.
 * \note This function MAY return NULL if #data is invalid or #size is insufficient.
 * \note do NOT free the result!
 */
const PskChunk *PSK_chunk_begin(const void *data, size_t size);
const PskChunk *PSA_chunk_begin(const void *data, size_t size);
/**
 * Returns the next chunk in order after #itr.
 * \note do NOT free the result!
 */
const PskChunk *PSK_chunk_next(const void *data, size_t size, const PskChunk *itr);

#pragma pack(push, 1)

/** https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#Vector */
typedef struct PskVector {
	/* 0x00 */ float x;
	/* 0x04 */ float y;
	/* 0x08 */ float z;
} PskVector;

static_assert(offsetof(PskVector, x) == 0x00);
static_assert(offsetof(PskVector, y) == 0x04);
static_assert(offsetof(PskVector, z) == 0x08);
static_assert(sizeof(PskVector) == 12);

/** https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#Quat */
typedef struct PskQuat {
	/* 0x00 */ float x;
	/* 0x04 */ float y;
	/* 0x08 */ float z;
	/* 0x0C */ float w;
} PskQuat;

static_assert(offsetof(PskQuat, x) == 0x00);
static_assert(offsetof(PskQuat, y) == 0x04);
static_assert(offsetof(PskQuat, z) == 0x08);
static_assert(offsetof(PskQuat, w) == 0x0C);
static_assert(sizeof(PskQuat) == 16);

/**
 * Specifies a skeletal mesh vertex point. Length: 12 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#Point
 */
typedef struct PskPoint {
	/* 0x00 */ PskVector location; /** The location of the point in the skeletal mesh's reference pose. */
} PskPoint;

static_assert(offsetof(PskPoint, location) == 0x00);
static_assert(sizeof(PskPoint) == 12);

/**
 * Associates skeletal mesh points with a UV coordinate of a material. Length: 12 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#Vertex
 * As seen here https://github.com/gildor2/UEViewer/blob/master/Exporters/Psk.h
 * The #index is an int and is indeed USED when referencing large meshes, we should find the version this happened at!
 */
typedef struct PskVertex {
	/* 0x00 */ int index;				/** Index of the point in the points list. */
	/* 0x04 */ float u;					/** U coordinate in the material. */
	/* 0x08 */ float v;					/** V coordinate in the material. */
	/* 0x0C */ unsigned char mat_index; /** Index of the material in the materials list. (seems unused, probably overridden by face's own MatIndex) */
	/* 0x0D */ unsigned char pad[3];	/** Padding byte to get to a multiple of four bytes for the structure. */
} PskVertex;

static_assert(offsetof(PskVertex, index) == 0x00);
static_assert(offsetof(PskVertex, u) == 0x04);
static_assert(offsetof(PskVertex, v) == 0x08);
static_assert(offsetof(PskVertex, mat_index) == 0x0C);
static_assert(offsetof(PskVertex, pad) == 0x0D);
static_assert(sizeof(PskVertex) == 16);

/**
 * Combined three vertices to a triangle face. Length: 12 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#Triangle
 */
typedef struct PskTriangle {
	/* 0x00 */ short wedge_index[3];		 /** Indices of the three vertices in the wedges list. */
	/* 0x06 */ unsigned char mat_index;		 /** Index of the face's material in the materials list. */
	/* 0x07 */ unsigned char aux_math_index; /** Index of an additional material in the materials list. (seems unused) */
	/* 0x08 */ int smoothing_groups;		 /** Bit field of smoothing groups this face belongs to. (Does the engine actually care about this for skeletal meshes?) */
} PskTriangle;

static_assert(offsetof(PskTriangle, wedge_index) == 0x00);
static_assert(offsetof(PskTriangle, mat_index) == 0x06);
static_assert(offsetof(PskTriangle, aux_math_index) == 0x07);
static_assert(offsetof(PskTriangle, smoothing_groups) == 0x08);
static_assert(sizeof(PskTriangle) == 12);

/**
 * Specifies a surface material. Length: 88 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#Material
 */
typedef struct PskMaterial {
	/* 0x00 */ char name[64];	  /** Name of the material. The Unreal Engine will use this to find a texture or other material with this name in any package. */
	/* 0x40 */ int texture_index; /** Should be the same as this material's index in the materials list. (But it's probably a good idea to not rely on the value being correct.) */
	/* 0x44 */ int poly_flags;	  /** Poly flags for all faces with this material. (seems unused) */
	/* 0x48 */ int aux_material;  /** ??? (seems unused) */
	/* 0x4C */ int aux_flags;	  /** ??? (seems unused) */
	/* 0x50 */ int lod_bias;	  /** ??? (seems unused) */
	/* 0x54 */ int lod_style;	  /** ??? (seems unused) */
} PskMaterial;

static_assert(offsetof(PskMaterial, name) == 0x00);
static_assert(offsetof(PskMaterial, texture_index) == 0x40);
static_assert(offsetof(PskMaterial, poly_flags) == 0x44);
static_assert(offsetof(PskMaterial, aux_material) == 0x48);
static_assert(offsetof(PskMaterial, aux_flags) == 0x4C);
static_assert(offsetof(PskMaterial, lod_bias) == 0x50);
static_assert(offsetof(PskMaterial, lod_style) == 0x54);
static_assert(sizeof(PskMaterial) == 88);

/**
 * A helper struct for storing the bone position. Length: 44 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#JointPos
 */
typedef struct PskJointPos {
	/* 0x00 */ PskQuat orientation; /** Rotation of the bone, relative to its parent. */
	/* 0x10 */ PskVector position;	 /** Location of the bone, relative to its parent. */
	/* 0x1C */ float length;		 /** ??? (seems unused) */
	/* 0x20 */ float size_x;		 /** ??? (seems unused) */
	/* 0x24 */ float size_y;		 /** ??? (seems unused) */
	/* 0x28 */ float size_z;		 /** ??? (seems unused) */
} PskJointPos;

static_assert(offsetof(PskJointPos, orientation) == 0x00);
static_assert(offsetof(PskJointPos, position) == 0x10);
static_assert(offsetof(PskJointPos, length) == 0x1C);
static_assert(offsetof(PskJointPos, size_x) == 0x20);
static_assert(offsetof(PskJointPos, size_y) == 0x24);
static_assert(offsetof(PskJointPos, size_z) == 0x28);
static_assert(sizeof(PskJointPos) == 44);

/**
 * Specifies a node in the skeletal bone tree for both the skeletal mesh and its animations. Length: 120 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#Bone
 */
typedef struct PskBone {
	/* 0x00 */ char name[64];
	/* 0x40 */ int flags; /** ??? (seems unused) */
	/* 0x44 */ int num_children;
	/* 0x48 */ int parent_index;
	/* 0x4C */ PskJointPos bone_pos;
} PskBone;

static_assert(offsetof(PskBone, name) == 0x00);
static_assert(offsetof(PskBone, flags) == 0x40);
static_assert(offsetof(PskBone, num_children) == 0x44);
static_assert(offsetof(PskBone, parent_index) == 0x48);
static_assert(offsetof(PskBone, bone_pos) == 0x4C);
static_assert(sizeof(PskBone) == 120);

/**
 * Specifies the influence of a bone's movement on a skeletal mesh point.
 * Length: 12 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#RawBoneInfluence
 */
typedef struct PskRawBoneInfluence {
	/* 0x00 */ float weight;	/** How strongly the bone affects the point's location. Range: (0.0, 1.0]. */
	/* 0x04 */ int point_index; /** Index of the affected point in the points list. */
	/* 0x08 */ int bone_index;	/** Index of the affecting bone in the bones list. */
} PskRawBoneInfluence;

static_assert(offsetof(PskRawBoneInfluence, weight) == 0x00);
static_assert(offsetof(PskRawBoneInfluence, point_index) == 0x04);
static_assert(offsetof(PskRawBoneInfluence, bone_index) == 0x08);
static_assert(sizeof(PskRawBoneInfluence) == 12);

/**
 * Specifies an animation sequence. Length: 168 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#AnimInfo
 */
typedef struct PskAnimInfo {
	/* 0x00 */ char name[64];			  /** Name of the animation sequence. */
	/* 0x40 */ char group[64];			  /** Group name of the animation sequence. */
	/* 0x80 */ int total_bones;			  /** Total number of bones involved in this animation. */
	/* 0x84 */ int root_include;		  /** ??? (seems unused) */
	/* 0x88 */ int key_compression_style; /** ??? (related to animation compression) */
	/* 0x8C */ int key_quotum;			  /** ??? (related to animation compression) */
	/* 0x90 */ float key_reduction;		  /** ??? (related to animation compression) */
	/* 0x94 */ float track_time;		  /** ??? (seems unused; overridden by AnimRate * NumRawFrames) */
	/* 0x98 */ float anim_rate;			  /** Default animation speed in frames per second. */
	/* 0x9C */ int start_bone;			  /** ??? (something about partial animations; seems unused) */
	/* 0xA0 */ int first_raw_frame;		  /** First entry in the animation keys list for this animation. */
	/* 0xA4 */ int num_raw_frames;		  /** Number of entries in the animation keys list for this animation. */
} PskAnimInfo;

static_assert(offsetof(PskAnimInfo, name) == 0x00);
static_assert(offsetof(PskAnimInfo, group) == 0x40);
static_assert(offsetof(PskAnimInfo, total_bones) == 0x80);
static_assert(offsetof(PskAnimInfo, root_include) == 0x84);
static_assert(offsetof(PskAnimInfo, key_compression_style) == 0x88);
static_assert(offsetof(PskAnimInfo, key_quotum) == 0x8C);
static_assert(offsetof(PskAnimInfo, key_reduction) == 0x90);
static_assert(offsetof(PskAnimInfo, track_time) == 0x94);
static_assert(offsetof(PskAnimInfo, anim_rate) == 0x98);
static_assert(offsetof(PskAnimInfo, start_bone) == 0x9C);
static_assert(offsetof(PskAnimInfo, first_raw_frame) == 0xA0);
static_assert(offsetof(PskAnimInfo, num_raw_frames) == 0xA4);
static_assert(sizeof(PskAnimInfo) == 168);

/**
 * Specifies the position, orientation and time index for a single bone
 * in an animation sequence. Length: 32 bytes.
 * https://wiki.beyondunreal.com/PSK_%26_PSA_file_formats#QuatAnimKey
 */
typedef struct PskQuatAnimKey {
	/* 0x00 */ PskVector position;	/** Position of the bone at this time index, relative to the parent bone. */
	/* 0x0C */ PskQuat orientation; /** Orientation of the bone at this time index, relative to the parent bone. */
	/* 0x1C */ float time;			/** Duration until the next key. */
} PskQuatAnimKey;

static_assert(offsetof(PskQuatAnimKey, position) == 0x00);
static_assert(offsetof(PskQuatAnimKey, orientation) == 0x0C);
static_assert(offsetof(PskQuatAnimKey, time) == 0x1C);
static_assert(sizeof(PskQuatAnimKey) == 32);

#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif	// !PSK_H
