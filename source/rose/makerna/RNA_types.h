#ifndef RNA_TYPES_H
#define RNA_TYPES_H

#include "LIB_listbase.h"

struct ID;

#ifdef __cplusplus
extern "C" {
#endif

typedef struct StructRNA StructRNA;
typedef struct PropertyRNA PropertyRNA;

/* -------------------------------------------------------------------- */
/** \name Pointer RNA
 * \{ */

typedef struct PointerRNA {
	struct ID *owner;
	struct StructRNA *type;
	void *data;
} PointerRNA;

extern const PointerRNA PointerRNA_NULL;

#define RNA_STRUCT_BEGIN(ptr, property)                                                                                                                                             \
	{                                                                                                                                                                               \
		CollectionPropertyIterator rna_macro_iter;                                                                                                                                  \
		for (RNA_property_collection_begin(ptr, RNA_struct_iterator_property((ptr)->type), &rna_macro_iter); rna_macro_iter.valid; RNA_property_collection_next(&rna_macro_iter)) { \
			PropertyRNA *property = (PropertyRNA *)rna_macro_iter.ptr.data;

#define RNA_STRUCT_END								  \
			}										  \
		RNA_property_collection_end(&rna_macro_iter); \
	}												  \
	((void)0)

/** \} */

/* -------------------------------------------------------------------- */
/** \name Public API
 * \{ */

struct CollectionPropertyIterator;

typedef struct PathResolvedRNA {
	struct PointerRNA ptr;
	struct PropertyRNA *property;
	/**
	 * In case the #property is an array property this stores the index 
	 * of the accessed element.
	 * 
	 * \note -1 for not array access.
	 */
	int index;
} PathResolvedRNA;

typedef bool (*IteratorSkipFunc)(struct CollectionPropertyIterator *iter, void *data);

typedef struct ArrayIterator {
	char *ptr;
	/** Past the last valid pointer, only for comparisons, ignores skipped values. */
	char *endptr;
	/** Will be freed if set. */
	void *free_ptr;
	int itemsize;

	/**
	 * Array length with no skip functions applied,
	 * take care not to compare against index from animsys or Python indices.
	 */
	int length;

	/**
	 * Optional skip function,
	 * when set the array as viewed by rna can contain only a subset of the members.
	 * this changes indices so quick array index lookups are not possible when skip function is used.
	 */
	IteratorSkipFunc skip;
} ArrayIterator;

typedef struct ListBaseIterator {
	struct Link *link;
	int flag;
	IteratorSkipFunc skip;
} ListBaseIterator;

typedef struct CollectionPropertyIterator {
	struct PointerRNA parent;
	struct PointerRNA builtin_parent;
	struct PropertyRNA *property;

	union {
		ArrayIterator array;
		ListBaseIterator listbase;
		void *custom;
	} internal;

	struct PointerRNA ptr;
	
	unsigned int level : 7;
	unsigned int valid : 1;
} CollectionPropertyIterator;

typedef struct CollectionPointerLink {
	struct CollectionPointerLink *prev, *next;
	PointerRNA ptr;
} CollectionPointerLink;

/** \} */

/* -------------------------------------------------------------------- */
/** \name Property Type RNA Enumerators
 * \{ */

typedef enum eRawPropertyType {
	PROP_RAW_UNSET = -1,
	PROP_RAW_INT,
	PROP_RAW_SHORT,
	PROP_RAW_CHAR,
	PROP_RAW_BOOLEAN,
	PROP_RAW_DOUBLE,
	PROP_RAW_FLOAT,
	PROP_RAW_UINT8,
	PROP_RAW_UINT16,
	PROP_RAW_INT64,
	PROP_RAW_UINT64,
	PROP_RAW_INT8,
} eRawPropertyType;

typedef enum ePropertyType {
	PROP_BOOLEAN = 0,
	PROP_INT,
	PROP_FLOAT,
	PROP_STRING,
	PROP_ENUM,
	PROP_POINTER,
	PROP_COLLECTION,
} ePropertyType;

typedef enum PropertyUnit {
	PROP_UNIT_NONE = (0 << 16),
	PROP_UNIT_LENGTH = (1 << 16),		 // m
	PROP_UNIT_ROTATION = (2 << 16),		 // radians
	PROP_UNIT_VELOCITY = (3 << 16),		 // m/s
	PROP_UNIT_ACCELERATION = (4 << 16),	 // m/(s^2)
} PropertyUnit;

/**
 * Use values besides #PROP_SCALE_LINEAR
 * so the movement of the mouse doesn't map linearly to the value of the slider.
 *
 * For some settings it's useful to space motion in a non-linear way, see T77868.
 *
 * NOTE: The scale types are available for all float sliders.
 * For integer sliders they are only available if they use the visible value bar.
 * Sliders with logarithmic scale and value bar must have a range > 0
 * while logarithmic sliders without the value bar can have a range of >= 0.
 */
typedef enum PropertyScaleType {
	/** Linear scale (default). */
	PROP_SCALE_LINEAR = 0,
	/**
	 * Logarithmic scale
	 * - Maximum range: `0 <= x < inf`
	 */
	PROP_SCALE_LOG = 1,
	/**
	 * Cubic scale.
	 * - Maximum range: `-inf < x < inf`
	 */
	PROP_SCALE_CUBIC = 2,
} PropertyScaleType;

#define RNA_SUBTYPE_UNIT(subtype) ((subtype) & 0x00FF0000)
#define RNA_SUBTYPE_VALUE(subtype) ((subtype) & ~0x00FF0000)
#define RNA_SUBTYPE_UNIT_VALUE(subtype) ((subtype) >> 16)

typedef enum ePropertySubType {
	PROP_NONE = 0,

	PROP_FILEPATH = 1,
	PROP_DIRPATH = 2,
	PROP_FILENAME = 3,
	PROP_UNSIGNED = 4,
	PROP_PIXEL = 5,
	PROP_DISTANCE = 6 | PROP_UNIT_LENGTH,
	PROP_FACTOR = 7,
	PROP_ANGLE = 8 | PROP_UNIT_ROTATION,
	PROP_COLOR = 9,
	PROP_TRANSLATION = 10 | PROP_UNIT_LENGTH,
	PROP_EULER = 11 | PROP_UNIT_ROTATION,
	PROP_QUATERNION = 12,
	PROP_AXISANGLE = 13,
	PROP_XYZ = 14,
	PROP_XYZ_LENGTH = 15 | PROP_UNIT_LENGTH,
	PROP_COORDS = 16,
} ePropertySubType;

typedef enum ePropertyFlag {
	/**
	 * Animatable means the property can be driven by some
	 * other input, be it animation curves, expressions, ..
	 * properties are animatable by default except for pointers
	 * and collections.
	 */
	PROP_ANIMATABLE = (1 << 0),
	/**
	 * Editable means the property is editable in the user interface, 
	 * properties are editable by default except for pointers and collectins.
	 */
	PROP_EDITABLE = (1 << 1),
	/**
	 * Use for...
	 *  - pointers: in the UI so unsetting for setting to None won't work.
	 *  - strings: so out internal generated get/length/set functions know to do NULL checks before.
	 */
	PROP_NEVER_NULL = (1 << 2),
	/**
	 * Pointers to data that is not owned by the struct.
	 * Typical example: Bone.parent, Bone.child, etc., and rearly all ID pointers.
	 */
	PROP_PTR_NO_OWNERSHIP = (1 << 3),
	/**
	 * This is an IDProperty, not a DNA one.
	 */
	PROP_IDPROPERTY = (1 << 4),
	/**
	 * Mark this property as handling ID user count.
	 *
	 * This is done automatically by the auto-generated setter function. If an RNA property has a
	 * custom setter, it's the setter's responsibility to correctly update the user count.
	 *
	 * \note In most basic cases, makesrna will automatically set this flag, based on the
	 * `STRUCT_ID_REFCOUNT` flag of the defined pointer type. This only works if makesrna can find a
	 * matching DNA property though, 'virtual' RNA properties (using both a getter and setter) will
	 * never get this flag defined automatically.
	 */
	PROP_ID_REFCOUNT = (1 << 5),
	/** Use #PropertyUpdateContextFunc instead of #PropertyUpdateFunc for updates */
	PROP_CONTEXT_UPDATE = (1 << 6),
} ePropertyFlag;

typedef enum ePropertyInternalFlag {
	PROP_INTERN_RUNTIME = (1 << 0),
	PROP_INTERN_FREE_POINTERS = (1 << 1),
	PROP_INTERN_RAW_ACCESS = (1 << 2),
	PROP_INTERN_PTR_OWNERSHIP_FORCED = (1 << 3),
	PROP_INTERN_BUILTIN = (1 << 4),
} ePropertyInternalFlag;

/** \} */

/* -------------------------------------------------------------------- */
/** \name Enum Property Item Structure
 * \{ */

/**
 * This struct is are typically defined in arrays which define an *enum* for RNA,
 * which is used by the RNA API both for user-interface and the Python API.
 */
typedef struct EnumPropertyItem {
	/** The internal value of the enum, not exposed to users. */
	int value;
	/**
	 * Note that identifiers must be unique within the array,
	 * by convention they're upper case with underscores for separators.
	 * - An empty string is used to define menu separators.
	 * - NULL denotes the end of the array of items.
	 */
	const char *identifier;
	/** Optional icon, typically 'ICON_NONE' */
	int icon;
	/** Name displayed in the interface. */
	const char *name;
	/** Longer description used in the interface. */
	const char *description;
} EnumPropertyItem;

/**
 * Heading for RNA enum items (shown in the UI).
 *
 * The description is currently only shown in the Python documentation.
 * By convention the value should be a non-empty string or NULL when there is no description
 * (never an empty string).
 */
#define RNA_ENUM_ITEM_HEADING(name, description) {0, "", 0, name, description}

/** Separator for RNA enum items (shown in the UI). */
#define RNA_ENUM_ITEM_SEPR {0, "", 0, NULL, NULL}

/** Separator for RNA enum that begins a new column in menus (shown in the UI). */
#define RNA_ENUM_ITEM_SEPR_COLUMN RNA_ENUM_ITEM_HEADING("", NULL)

/** \} */

/* -------------------------------------------------------------------- */
/** \name Struct RNA Enumerators
 * \{ */

typedef enum eStructFlag {
	/** Indicates that this struct is an ID struct. */
	STRUCT_ID = (1 << 0),
	/**
	 * Indicates that this ID type's usages should typically be refcounted (i.e. makesrna will
	 * automatically set `PROP_ID_REFCOUNT` to PointerRNA properties that have this RNA type
	 * assigned).
	 */
	STRUCT_ID_REFCOUNT = (1 << 1),
	/** defaults on, indicates when changes in members of a StructRNA should trigger undo steps. */
	STRUCT_UNDO = (1 << 2),

	STRUCT_PUBLIC_NAMESPACE = (1 << 8),
	STRUCT_PUBLIC_NAMESPACE_INHERIT = (1 << 9),
	STRUCT_RUNTIME = (1 << 10),
	STRUCT_FREE_POINTERS = (1 << 11),
} eStructFlag;

/** \} */

/* -------------------------------------------------------------------- */
/** \name Rose RNA Data Structures
 * \{ */

typedef struct RoseRNA {
	ListBase srnabase;
	/**
	 * A map of structs: `{StructRNA.identifier -> StructRNA}`
	 * These are ensured to have unique names (with #STRUCT_PUBLIC_NAMESPACE enabled).
	 */
	struct GHash *srnahash;
	/** Needed because types with an empty identifier aren't included in `srnahash`. */
	unsigned int totsrna;
} RoseRNA;

#define CONTAINER_RNA_ID(container) (*(const char **)(((ContainerRNA *)(container)) + 1))

/** \} */

#ifdef __cplusplus
}
#endif

#endif	// RNA_TYPES_H
