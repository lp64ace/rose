#include "LIB_map.hh"
#include "LIB_memarena.h"
#include "LIB_vector.hh"
#include "LIB_vector_set.hh"
#include "LIB_math_axis_angle.hh"
#include "LIB_math_quaternion.hh"

#include "KER_action.h"
#include "KER_action.hh"
#include "KER_anim_data.h"
#include "KER_fcurve.h"
#include "KER_lib_id.h"

#include "psa_import_anim.hh"

namespace rose::io::psk {

bool import_animations(struct Main *main, struct Scene *scene, const void *data, size_t size, const double fps) {
	return false;
}

}  // namespace rose::io::psk
