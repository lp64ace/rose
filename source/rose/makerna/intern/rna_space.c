#include "DNA_object_types.h"

#include "UI_resource.h"

#include "RNA_access.h"
#include "RNA_define.h"
#include "RNA_enum_types.h"

#include "rna_internal.h"
#include "rna_internal_types.h"

const EnumPropertyItem rna_enum_space_type_items[] = {
	{.value = SPACE_EMPTY, .identifier = "EMPTY", .icon = ICON_NONE, .name = "Empty", .description = ""},

	/* General. */
	RNA_ENUM_ITEM_HEADING("General", NULL),
	{.value = SPACE_VIEW3D, .identifier = "VIEW3D", .icon = ICON_VIEW3D, .name = "3D Viewport", .description = "Manipulate objects in a 3D environment"},

	/* Animation. */
	RNA_ENUM_ITEM_HEADING("Animation", NULL),
	{.value = SPACE_ACTION, .identifier = "TIMELINE", .icon = ICON_TIME, .name = "Timeline", .description = "Timeline and playback controls (NOTE: Switch to 'Timeline' mode)"},
	
	/* Scripting. */
	RNA_ENUM_ITEM_HEADING("Scripting", NULL),
	// {.value = SPACE_INFO, .identifier = "INFO", .icon = ICON_INFO, .name = "Info", .description = "Log of operations, warnings and error messages"},
	{.value = SPACE_TOPBAR, .identifier = "TOPBAR", .icon = ICON_NONE, .name = "Top Bar", .description = "Global bar at the top of the screen for global per-window settings"},
	{.value = SPACE_STATUSBAR, .identifier = "STATUSBAR", .icon = ICON_NONE, .name = "Status Bar", .description = "Global bar at the bottom of the screen for general status information"},
	
	/* Data. */
	RNA_ENUM_ITEM_HEADING("Data", NULL),
	{.value = SPACE_FILE, .identifier = "FILE_BROWSER", .icon = ICON_FILE_FOLDER, .name = "File Browser", .description = "Browse for files"},

	{.value = 0, .identifier = NULL, .icon = 0, .name = NULL, .description = NULL},
};

ROSE_STATIC void rna_def_fileselect_params(RoseRNA *rna) {
	StructRNA *fileselectparams = RNA_def_struct(rna, "FileSelectParams", NULL);
	RNA_def_struct_sdna(fileselectparams, "FileSelectParams");
	RNA_def_struct_ui_text(fileselectparams, "File Select Parameters", "File Select Parameters");

	do {
		PropertyRNA *title = RNA_def_property(fileselectparams, "title", PROP_STRING, PROP_NONE);
		RNA_def_property_string_sdna(title, NULL, "title");
		RNA_def_property_ui_text(title, "Title", "Title for the file browser");
		RNA_def_property_clear_flag(title, PROP_EDITABLE);
	} while (false);

	do {
		PropertyRNA *directory = RNA_def_property(fileselectparams, "directory", PROP_STRING, PROP_NONE);
		RNA_def_property_string_sdna(directory, NULL, "dir");
		RNA_def_property_ui_text(directory, "Directory", "Directory displayed in the file browser");
	} while (false);

	do {
		PropertyRNA *filename = RNA_def_property(fileselectparams, "filename", PROP_STRING, PROP_FILENAME);
		RNA_def_property_string_sdna(filename, NULL, "file");
		RNA_def_property_ui_text(filename, "File Name", "Active file in the file browser");
	} while (false);
}

ROSE_STATIC void rna_def_space(RoseRNA *rna) {
	StructRNA *space = RNA_def_struct(rna, "Space", NULL);
	RNA_def_struct_sdna(space, "SpaceLink");
	RNA_def_struct_ui_text(space, "Space", "Space data for a screen area");

	do {
		PropertyRNA *type = RNA_def_property(space, "type", PROP_ENUM, PROP_NONE);
		RNA_def_property_enum_sdna(type, NULL, "spacetype");
		RNA_def_property_enum_items(type, rna_enum_space_type_items);
		RNA_def_property_clear_flag(type, PROP_EDITABLE);
		RNA_def_property_ui_text(type, "Type", "Space data type");
	} while (false);
}

void RNA_def_space(RoseRNA *rna) {
	rna_def_space(rna);
	rna_def_fileselect_params(rna);
}
