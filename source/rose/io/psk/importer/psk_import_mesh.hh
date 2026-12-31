#ifndef IO_PSK_IMPORT_MESH_HH
#define IO_PSK_IMPORT_MESH_HH

#include "psk_import_common.hh"

#include <stdbool.h>

struct Main;
struct Scene;

namespace rose::io::psk {

bool import_mesh(PskImportContext *context, const void *data, size_t size, const char *filename);

}  // namespace rose::io::psk

#endif	// IO_PSK_IMPORT_MESH_HH
