#include "DNA_screen_types.h"

#include "RNA_access.h"
#include "RNA_define.h"
#include "RNA_enum_types.h"

#include "rna_internal.h"
#include "rna_internal_types.h"

ROSE_STATIC void rna_def_area(RoseRNA *rna) {
	StructRNA *area = RNA_def_struct(rna, "Area", NULL);
	RNA_def_struct_sdna(area, "ScrArea");
	RNA_def_struct_ui_text(area, "Area", "Area in a subdivided screen, containing an editor");

	do {
		/* Note on space type use of #SPACE_EMPTY, this is not visible to the user,
		 * and script authors should be able to assign this value, however the value may be set
		 * and needs to be read back by script authors.
		 *
		 * This happens when an area is full-screen (when #ScrArea.full is set).
		 * in this case reading the empty value is needed, but it should never be set, see: #87187. */
		PropertyRNA *type = RNA_def_property(area, "type", PROP_ENUM, PROP_NONE);
		RNA_def_property_enum_sdna(type, NULL, "spacetype");
		RNA_def_property_enum_items(type, rna_enum_space_type_items);
		RNA_def_property_enum_default(type, SPACE_VIEW3D);
		RNA_def_property_enum_funcs(type, "rna_Area_type_get", "rna_Area_type_set", NULL);
		RNA_def_property_ui_text(type, "Editor Type", "Current editor type for this area");
		RNA_def_property_flag(type, PROP_CONTEXT_UPDATE);
		RNA_def_property_clear_flag(type, PROP_ANIMATABLE);
		RNA_def_property_update(type, "rna_Area_type_update");

		PropertyRNA *ui_type = RNA_def_property(area, "ui_type", PROP_ENUM, PROP_NONE);
		RNA_def_property_enum_items(ui_type, rna_enum_dummy_NULL_items); /* in fact dummy */
		RNA_def_property_enum_default(ui_type, SPACE_VIEW3D << 16);
		RNA_def_property_enum_funcs(ui_type, "rna_Area_ui_type_get", "rna_Area_ui_type_set", "rna_Area_ui_type_itemf");
		RNA_def_property_ui_text(ui_type, "Editor Type", "Current editor type for this area");
		RNA_def_property_flag(ui_type, PROP_CONTEXT_UPDATE);
		RNA_def_property_clear_flag(ui_type, PROP_ANIMATABLE);
		RNA_def_property_update(ui_type, "rna_Area_ui_type_update");
	} while (false);
}

ROSE_STATIC void rna_def_screen(RoseRNA *rna) {
	StructRNA *screen = RNA_def_struct(rna, "Screen", "ID");
	RNA_def_struct_sdna(screen, "Screen");
	RNA_def_struct_ui_text(screen, "Screen", "Screen data-block, defining the layout of areas in a window");

	/* collections */
	do {
		PropertyRNA *areas = RNA_def_property(screen, "areas", PROP_COLLECTION, PROP_NONE);
		RNA_def_property_collection_sdna(areas, NULL, "areabase", NULL);
		RNA_def_property_struct_type(areas, "Area");
		RNA_def_property_ui_text(areas, "Areas", "Areas the screen is subdivided into");
	} while (false);
}

void RNA_def_screen(RoseRNA *rna) {
	rna_def_screen(rna);
	rna_def_area(rna);
}
