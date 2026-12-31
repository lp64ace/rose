#pragma once

#include "KER_main.h"
#include "KER_armature.h"
#include "KER_mesh.h"
#include "KER_object.h"

#include "LIB_string.h"
#include "LIB_path_utils.h"

namespace rose::io::psk {

struct PskImportContext {
	const void *data;
	size_t size;

	char filename[MAX_ID_NAME];

	Main *main;
	Scene *scene;

	rose::Vector<Object *> imported_objects;
	rose::Vector<Armature *> imported_armatures;
	rose::Vector<Mesh *> imported_meshes;

	PskImportContext(Main *main, Scene *scene, const void *data, size_t size, const char *filepath) : main(main), scene(scene), data(data), size(size) {
		LIB_strcpy(filename, sizeof(filename), "UnnamedUnrealEnginePackage");
		if (filepath) {
			LIB_path_split_dir_file(filepath, NULL, 0, filename, ARRAY_SIZE(filename));
		}
	}

	bool import_meshes();
	bool import_objects();
	bool import_animation(double fps);
};

}  // namespace rose::io::psk
