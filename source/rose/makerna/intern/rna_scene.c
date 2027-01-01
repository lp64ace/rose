#include "DNA_scene_types.h"

#include "RNA_access.h"
#include "RNA_define.h"
#include "RNA_enum_types.h"

#include "rna_internal.h"
#include "rna_internal_types.h"

ROSE_STATIC void rna_def_scene(RoseRNA *rna) {
	StructRNA *scene = RNA_def_struct(rna, "Scene", "ID");
	RNA_def_struct_sdna(scene, "Scene");
	RNA_def_struct_ui_text(scene, "Scene", "Scene data-block, consisting in objects and defining time and render related settings");

	/* Frame Range Stuff */
	do {
		PropertyRNA *frame_current = RNA_def_property(scene, "frame_current", PROP_INT, PROP_NONE);
		RNA_def_property_clear_flag(frame_current, PROP_ANIMATABLE);
		RNA_def_property_int_sdna(frame_current, NULL, "r.cframe");
		RNA_def_property_range(frame_current, 0, INT_MAX);
		// RNA_def_property_int_funcs(frame_current, NULL, "rna_Scene_frame_current_set", NULL);
		RNA_def_property_ui_text(frame_current, "Current Frame", "Current frame, to update animation data from Python frame_set() instead");
		RNA_def_property_flag(frame_current, PROP_CONTEXT_UPDATE);

		PropertyRNA *frame_start = RNA_def_property(scene, "frame_start", PROP_INT, PROP_NONE);
		RNA_def_property_clear_flag(frame_start, PROP_ANIMATABLE);
		RNA_def_property_int_sdna(frame_start, NULL, "r.sframe");
		// RNA_def_property_int_funcs(frame_start, NULL, "rna_Scene_start_frame_set", NULL);
		RNA_def_property_range(frame_start, 0, INT_MAX);
		RNA_def_property_ui_text(frame_start, "Start Frame", "First frame of the playback/rendering range");

		PropertyRNA *frame_end = RNA_def_property(scene, "frame_end", PROP_INT, PROP_NONE);
		RNA_def_property_clear_flag(frame_end, PROP_ANIMATABLE);
		RNA_def_property_int_sdna(frame_end, NULL, "r.eframe");
		// RNA_def_property_int_funcs(frame_end, NULL, "rna_Scene_end_frame_set", NULL);
		RNA_def_property_range(frame_end, 0, INT_MAX);
		RNA_def_property_ui_text(frame_end, "End Frame", "Final frame of the playback/rendering range");
	} while (false);
}

void RNA_def_scene(RoseRNA *rna) {
	rna_def_scene(rna);
}
