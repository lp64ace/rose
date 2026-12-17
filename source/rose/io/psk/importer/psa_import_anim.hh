#ifndef PSA_IMPORT_ANIM_HH
#define PSA_IMPORT_ANIM_HH

#include <stdbool.h>

struct Main;
struct Scene;

namespace rose::io::psk {

bool import_animations(struct Main *main, struct Scene *scene, const void *data, size_t size, const double fps);

}  // namespace rose::io::psk

#endif // PSA_IMPORT_ANIM_HH
