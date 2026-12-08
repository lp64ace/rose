#ifndef RNA_ENUM_TYPES_H
#define RNA_ENUM_TYPES_H

#include "RNA_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Types */
#define DEF_ENUM(id) extern const EnumPropertyItem id[];
#include "RNA_enum_items.h"

#ifdef __cplusplus
}
#endif

#endif	// !RNA_ENUM_TYPES_H
