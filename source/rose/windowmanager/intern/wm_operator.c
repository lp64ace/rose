#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_windowmanager_types.h"

#include "UI_interface.h"
#include "UI_resource.h"

#include "KER_context.h"
#include "KER_idprop.h"
#include "KER_global.h"
#include "KER_main.h"
#include "KER_report.h"

#include "LIB_string.h"

#include "RNA_access.h"
#include "RNA_define.h"
#include "RNA_prototypes.h"

#include "WM_api.h"
#include "WM_window.h"

#include <stdio.h>

/* -------------------------------------------------------------------- */
/** \name OperatorType
 * \{ */

ROSE_STATIC ListBase operator_types;

ROSE_INLINE wmOperatorType *wm_operatortype_append_begin(void) {
	wmOperatorType *ot = MEM_callocN(sizeof(wmOperatorType), "wmOperatorType");

	ot->srna = RNA_def_struct_ex(&ROSE_RNA, "", &RNA_OperatorProperties);

	return ot;
}

ROSE_INLINE void wm_operatortype_append_end(wmOperatorType *ot) {
	RNA_def_struct_ui_text(ot->srna, ot->name, ot->description);
	RNA_def_struct_identifier(&ROSE_RNA, ot->srna, ot->idname);

	LIB_addtail(&operator_types, ot);
}

bool WM_operator_last_properties_init(wmOperator *op) {
	return false;
}

bool WM_operator_last_properties_store(wmOperator *op) {
	return false;
}

const char *WM_operatortype_name(wmOperatorType *ot, PointerRNA *pointer) {
	return RNA_struct_name(ot->srna);
}

void WM_operatortype_append(void (*opfunc)(wmOperatorType *ot)) {
	wmOperatorType *ot = wm_operatortype_append_begin();
	opfunc(ot);
	wm_operatortype_append_end(ot);
}

ROSE_INLINE void operatortype_ghash_free_cb(wmOperatorType *ot) {
	RNA_struct_free(&ROSE_RNA, ot->srna);
	MEM_freeN(ot);
}

void WM_operatortype_clear() {
	LISTBASE_FOREACH_MUTABLE(wmOperatorType *, ot, &operator_types) {
		operatortype_ghash_free_cb(ot);
	}
}

wmOperatorType *WM_operatortype_find(const char *idname, bool quiet) {
	LISTBASE_FOREACH(wmOperatorType *, ot, &operator_types) {
		if (STREQ(idname, ot->idname)) {
			return ot;
		}
	}

	if (!quiet) {
		fprintf(stderr, "[WindowManager] Search for unkown operator \"%s\".\n", idname);
		ROSE_assert_unreachable();
	}

	return NULL;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Operator
 * \{ */

bool WM_operator_poll(rContext *C, wmOperatorType *ot) {
	if (ot->poll) {
		return ot->poll(C);
	}

	return true;
}

void WM_operator_properties_create_ptr(PointerRNA *ptr, wmOperatorType *ot) {
	/* Set the ID so the context can be accessed: see #STRUCT_NO_CONTEXT_WITHOUT_OWNER_ID. */
	*ptr = RNA_pointer_create_discrete((ID *)(G_MAIN->wm.first), ot->srna, NULL);
}

bool WM_operator_properties_default(PointerRNA *ptr, bool do_update) {
	bool changed = false;
	RNA_STRUCT_BEGIN(ptr, property) {
		switch (RNA_property_type(property)) {
			case PROP_POINTER: {
				struct StructRNA *ptype = RNA_property_pointer_type(ptr, property);
				if (ptype != &RNA_Struct) {
					PointerRNA opptr = RNA_property_pointer_get(ptr, property);
					changed |= WM_operator_properties_default(&opptr, do_update);
				}
				break;
			}
			default:
				if ((do_update == false) || (RNA_property_is_set(ptr, property) == false)) {
					if (RNA_property_reset(ptr, property, -1)) {
						changed = true;
					}
				}
				break;
		}
	}
	RNA_STRUCT_END;

	return changed;
}

void WM_operator_properties_create(PointerRNA *ptr, const char *opstring) {
	wmOperatorType *ot = WM_operatortype_find(opstring, false);

	if (ot) {
		WM_operator_properties_create_ptr(ptr, ot);
	}
}

void WM_operator_properties_alloc(PointerRNA **ptr, IDProperty **properties, const char *opstring) {
	IDProperty *tmp_properties = NULL;
	/* Allow passing nullptr for properties, just create the properties here then. */
	if (properties == NULL) {
		properties = &tmp_properties;
	}

	if (*properties == NULL) {
		*properties = IDP_New(IDP_GROUP, NULL, 0, "wmOpItemProp", 0);
	}

	if (*ptr == NULL) {
		*ptr = MEM_callocN(sizeof(PointerRNA), "wmOpItemPtr");
		WM_operator_properties_create(*ptr, opstring);
	}

	(*ptr)->data = *properties;
}

void WM_operator_type_set(wmOperator *op, wmOperatorType *ot) {
	op->type = ot;
	op->ptr->type = ot->srna;

	if (op->properties) {
		PointerRNA ptr;
		WM_operator_properties_create_ptr(&ptr, ot);
		WM_operator_properties_default(&ptr, false);

		if (ptr.data) {
			IDP_SyncGroupTypes(op->properties, ptr.data, true);
		}

		WM_operator_properties_free(&ptr);
	}
}

void WM_operator_properties_free(PointerRNA *ptr) {
	IDProperty *properties = (IDProperty *)(ptr->data);

	if (properties) {
		IDP_FreeProperty(properties);
		ptr->data = NULL; /* Just in case. */
	}
}

void WM_operator_free(wmOperator *op) {
	if (op->ptr) {
		op->properties = (IDProperty *)(op->ptr->data);
		MEM_freeN(op->ptr);
	}

	if (op->properties) {
		IDP_FreeProperty(op->properties);
	}

	if (op->reports && (op->reports->flag & RPT_FREE)) {
		KER_reports_free(op->reports);
		MEM_freeN(op->reports);
		op->reports = NULL;
	}

	MEM_SAFE_FREE(op->customdata);
	MEM_freeN(op);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Operator Properties
 * \{ */

void WM_operator_properties_filesel(wmOperatorType *ot, int filter, int type, int action, int flag) {
	PropertyRNA *property = NULL;
	if (flag & WM_FILESEL_FILEPATH) {
		property = RNA_def_string_file_path(ot->srna, "filepath", NULL, FILE_MAX, "File Path", "Path to file");
	}
	if (flag & WM_FILESEL_DIRECTORY) {
		property = RNA_def_string_dir_path(ot->srna, "directory", NULL, FILE_MAX, "Directory", "Directory of the file");
	}
	if (flag & WM_FILESEL_FILENAME) {
		property = RNA_def_string_file_name(ot->srna, "filename", NULL, FILE_MAX, "File Name", "Name of the file");
	}
	if (flag & WM_FILESEL_FILES) {
		property = RNA_def_collection_runtime(ot->srna, "files", &RNA_OperatorFileListElement, "Files", "");
	}

	property = RNA_def_int(ot->srna, "filemode", type, FILE_ROSE, FILE_ROSE, "File Browser Mode", "The setting for the file browser mode to load a .blend file, a library or a special file", FILE_ROSE, FILE_ROSE);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Quit Operator
 * \{ */

static wmOperatorStatus wm_rose_quit_exec(rContext *C, wmOperator *op) {
	WindowManager *wm = CTX_wm_manager(C);
	LISTBASE_FOREACH(wmWindow *, window, &wm->windows) {
		if (window->parent == NULL) {
			WM_window_post_quit_event(window);
		}
	}
	return OPERATOR_FINISHED;
}

static wmOperatorStatus wm_rose_quit_invoke(rContext *C, wmOperator *op, const wmEvent *evt) {
	wm_rose_quit_exec(C, op);
	return OPERATOR_FINISHED;
}

void WM_OT_quit_rose(wmOperatorType *ot) {
	ot->name = "Quit Rose";
	ot->description = "Quit Rose";
	ot->idname = "WM_OT_quit_rose";

	ot->invoke = wm_rose_quit_invoke;
	ot->exec = wm_rose_quit_exec;

	WM_operator_properties_filesel(ot, FILE_TYPE_FOLDER, FILE_ROSE, FILE_OPENFILE, WM_FILESEL_FILEPATH | WM_FILESEL_DIRECTORY | WM_FILESEL_FILES);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Operator Registration & Keymaps
 * \{ */

void WM_operatortypes_register() {
	WM_operatortype_append(WM_OT_open_mainfile);
	WM_operatortype_append(WM_OT_save_mainfile);
	WM_operatortype_append(WM_OT_quit_rose);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Operator Registration & Keymaps
 * \{ */

void WM_keymap_window(wmKeyConfig *keyconf) {
	/* Window --------------------------------------------------------- */
	wmKeyMap *keymap = WM_keymap_ensure(keyconf, "Window", SPACE_EMPTY, RGN_TYPE_WINDOW);

	/* clang-format off */

	WM_keymap_add_item(keymap, "WM_OT_open_mainfile", &(KeyMapItem_Params){
		.type = EVT_OKEY,
		.value = KM_PRESS,
		.modifier = KM_CTRL,
	});

	WM_keymap_add_item(keymap, "WM_OT_save_mainfile", &(KeyMapItem_Params){
		.type = EVT_SKEY,
		.value = KM_PRESS,
		.modifier = KM_CTRL,
	});

	WM_keymap_add_item(keymap, "WM_OT_quit_rose", &(KeyMapItem_Params){
		.type = EVT_F4KEY,
		.value = KM_PRESS,
		.modifier = KM_ALT,
	});

	/* clang-format on */
}

/** \} */
