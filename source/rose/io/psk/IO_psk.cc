#include "KER_collection.h"
#include "KER_context.h"
#include "KER_layer.h"
#include "KER_main.h"
#include "KER_mesh.h"
#include "KER_scene.h"
#include "KER_object.h"
#include "KER_report.h"

#include "LIB_fileops.h"
#include "LIB_string.h"
#include "LIB_task.hh"
#include "LIB_path_utils.h"
#include "LIB_vector.hh"

#include "DEG_depsgraph.h"
#include "DEG_depsgraph_build.h"

#include "psk.h"

#include "WM_api.h"
#include "WM_handler.h"

#include "IO_psk.h"

#include "importer/psa_import_anim.hh"
#include "importer/psk_import_mesh.hh"

namespace rose::io::psk {

struct PskImportContext {
	const void *data;
	size_t size;

	char filename[MAX_ID_NAME];

	Main *main;
	Scene *scene;

	rose::Vector<Object *> imported_objects;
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

bool PskImportContext::import_meshes() {
	Mesh *mesh = rose::io::psk::import_mesh(this->main, this->scene, this->data, this->size, this->filename);
	this->imported_meshes.append(mesh);

	return !this->imported_meshes.is_empty();
}

bool PskImportContext::import_objects() {
	for (Mesh *mesh : this->imported_meshes) {
		Object *object = KER_object_add_for_data(this->main, this->scene, OB_MESH, KER_id_name(&mesh->id), &mesh->id, false);
		this->imported_objects.append(object);
	}

	return !this->imported_objects.is_empty();
}

bool PskImportContext::import_animation(double fps) {
	return rose::io::psk::import_animations(this->main, this->scene, this->data, this->size, fps);
}

}  // namespace rose::io::psk

using namespace rose::io::psk;

static void psk_import(Main *main, Scene *scene, ViewLayer *view_layer, const void *data, size_t size, const char *filename) {
	PskImportContext ctx(main, scene, data, size, NULL);

	ctx.import_meshes();
	ctx.import_objects();

	LayerCollection *lc = KER_layer_collection_get_active(view_layer);

	/* Add objects to collection. */
	for (Object *obj : ctx.imported_objects) {
		KER_collection_object_add(main, lc->collection, obj);
	}

	KER_view_layer_base_deselect_all(view_layer);
	for (Object *obj : ctx.imported_objects) {
		Base *base = KER_view_layer_base_find(view_layer, obj);
		KER_view_layer_base_select_and_set_active(view_layer, base);

		int flags = ID_RECALC_TRANSFORM | ID_RECALC_GEOMETRY | ID_RECALC_ANIMATION;
		DEG_id_tag_update_ex(main, &obj->id, flags);
	}

	DEG_id_tag_update(&lc->collection->id, ID_RECALC_COPY_ON_WRITE);
	DEG_relations_tag_update(main);
}

static void psa_import(Main *main, Scene *scene, const void *data, size_t size) {
	const float fps = scene->r.fps;

	PskImportContext context(main, scene, data, size, NULL);
	context.import_animation(fps);
}

void PSK_import_memory(rContext *C, const void *memory, size_t size) {
	Main *main = CTX_data_main(C);
	Scene *scene = CTX_data_scene(C);
	ViewLayer *view_layer = CTX_data_view_layer(C);
	ReportList *reports = CTX_wm_reports(C);

	if (memory == NULL || size == 0) {
		KER_reportf(reports, RPT_ERROR, "[PSK] Cannot load PSK");
		return;
	}

	psk_import(main, scene, view_layer, memory, size, NULL);
}

void PSA_import_memory(rContext *C, const void *memory, size_t size) {
	Main *main = CTX_data_main(C);
	Scene *scene = CTX_data_scene(C);
	ReportList *reports = CTX_wm_reports(C);

	if (memory == NULL || size == 0) {
		KER_reportf(reports, RPT_ERROR, "[PSA] Cannot load PSA");
		return;
	}

	psa_import(main, scene, memory, size);
}

void PSK_import(rContext *C, const char *filepath) {
	Main *main = CTX_data_main(C);
	Scene *scene = CTX_data_scene(C);
	ViewLayer *view_layer = CTX_data_view_layer(C);
	ReportList *reports = CTX_wm_reports(C);

	int fd = LIB_open(filepath, O_BINARY | O_RDONLY, 0);
	if (!fd) {
		KER_reportf(reports, RPT_ERROR, "[PSK] Cannot open file \"%s\"", filepath);
		return;
	}

	size_t size = LIB_seek(fd, 0, SEEK_END);
	LIB_seek(fd, 0, SEEK_SET);

	void *data = MEM_mallocN(size, __func__);
	LIB_read(fd, data, size);
	psk_import(main, scene, view_layer, data, size, filepath);
	MEM_freeN(data);

	close(fd);
}

void PSA_import(rContext *C, const char *filepath) {
	Main *main = CTX_data_main(C);
	Scene *scene = CTX_data_scene(C);
	ReportList *reports = CTX_wm_reports(C);

	int fd = LIB_open(filepath, O_BINARY | O_RDONLY, 0);
	if (!fd) {
		KER_reportf(reports, RPT_ERROR, "[PSA] Cannot open file \"%s\"", filepath);
		return;
	}

	size_t size = LIB_seek(fd, 0, SEEK_END);
	LIB_seek(fd, 0, SEEK_SET);

	void *data = MEM_mallocN(size, __func__);
	LIB_read(fd, data, size);
	PSA_import_memory(C, data, size);
	MEM_freeN(data);

	close(fd);
}
