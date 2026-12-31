#include "psk_bone_orientation.hh"

namespace rose::io::psk {

PskImportBone::PskImportBone(int index, const PskBone *bone) : index(index), bone(bone) {
}

}  // namespace rose::io::psk
