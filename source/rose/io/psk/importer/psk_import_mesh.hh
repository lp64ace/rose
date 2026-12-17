#ifndef IO_PSK_IMPORT_MESH_HH
#define IO_PSK_IMPORT_MESH_HH

#include <stdbool.h>

struct Main;
struct Scene;

namespace rose::io::psk {

Mesh *import_mesh(struct Main *main, struct Scene *scene, const void *data, size_t size, const char *filename);

}  // namespace rose::io::psk

#endif	// IO_PSK_IMPORT_MESH_HH
