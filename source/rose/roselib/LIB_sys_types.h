#ifndef LIB_SYS_TYPES_H
#define LIB_SYS_TYPES_H

#include <float.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <uchar.h>

#undef min
#undef max

#if __cplusplus
extern "C" {
#endif

typedef unsigned char byte;
typedef unsigned short ushort;
typedef unsigned int uint;

#if __cplusplus
}
#endif

#endif	// LIB_SYS_TYPES_H
