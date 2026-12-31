#include "KER_context.h"
#include "KER_global.h"
#include "KER_main.h"

#include "RNA_access.h"

#include "ED_screen.h"

#include "LIB_string.h"
#include "LIB_fileops.h"
#include "LIB_path_utils.h"

#include "WM_api.h"

#include "file_intern.h"
#include "filelist.h"

/* -------------------------------------------------------------------- */
/** \name Operator Utilities
 * \{ */

void file_sfile_to_operator_ex(rContext *C, Main *main, wmOperator *op, SpaceFile *sfile, char *filepath) {
	ScrArea *area = CTX_wm_area(C);

	FileSelectParams *params = ED_fileselect_get_active_params(sfile);
	PropertyRNA *prop;
	char dir[FILE_MAX];

	LIB_strcpy(dir, sizeof(dir), params->dir);
	LIB_path_slash_ensure(dir, FILE_MAX);

	/* XXX, not real length */
	if (params->file[0]) {
		LIB_path_join(filepath, FILE_MAX, params->dir, params->file);
	}
	else {
		LIB_strcpy(filepath, FILE_MAX, dir);
	}

	if ((prop = RNA_struct_find_property(op->ptr, "relative_path"))) {
		if (RNA_property_boolean_get(op->ptr, prop)) {
			LIB_path_rel(filepath, KER_main_rosefile_path(main));
			LIB_path_rel(dir, KER_main_rosefile_path(main));
		}
	}

	char value[FILE_MAX];
	if ((prop = RNA_struct_find_property(op->ptr, "filename"))) {
		RNA_property_string_get(op->ptr, prop, value);
		RNA_property_string_set(op->ptr, prop, params->file);
		if (RNA_property_update_check(prop) && !STREQ(params->file, value)) {
			RNA_property_update(C, op->ptr, prop);
		}
	}
	if ((prop = RNA_struct_find_property(op->ptr, "directory"))) {
		RNA_property_string_get(op->ptr, prop, value);
		RNA_property_string_set(op->ptr, prop, dir);
		if (RNA_property_update_check(prop) && !STREQ(dir, value)) {
			RNA_property_update(C, op->ptr, prop);
		}
	}
	if ((prop = RNA_struct_find_property(op->ptr, "filepath"))) {
		RNA_property_string_get(op->ptr, prop, value);
		RNA_property_string_set(op->ptr, prop, filepath);
		if (RNA_property_update_check(prop) && !STREQ(filepath, value)) {
			RNA_property_update(C, op->ptr, prop);
		}
	}

	ED_area_tag_refresh(area);
}

void file_sfile_to_operator(rContext *C, Main *main, wmOperator *op, SpaceFile *sfile) {
	char filepath_dummy[FILE_MAX];
	file_sfile_to_operator_ex(C, main, op, sfile, filepath_dummy);
}

void file_operator_to_sfile(Main *main, SpaceFile *sfile, wmOperator *op) {
	FileSelectParams *params = ED_fileselect_get_active_params(sfile);
	PropertyRNA *prop;

	/* If neither of the above are set, split the filepath back */
	if ((prop = RNA_struct_find_property(op->ptr, "filepath"))) {
		char filepath[FILE_MAX];
		RNA_property_string_get(op->ptr, prop, filepath);
		LIB_path_split_dir_file(filepath, params->dir, sizeof(params->dir), params->file, sizeof(params->file));
	}
	else {
		if ((prop = RNA_struct_find_property(op->ptr, "filename"))) {
			RNA_property_string_get(op->ptr, prop, params->file);
		}
		if ((prop = RNA_struct_find_property(op->ptr, "directory"))) {
			RNA_property_string_get(op->ptr, prop, params->dir);
		}
	}

	/* we could check for relative_path property which is used when converting
	 * in the other direction but doesn't hurt to do this every time */
	LIB_path_absolute(params->dir, sizeof(params->dir), params->dir);

	/* XXX, files and dirs updates missing, not really so important though */
}

void file_draw_check_ex(rContext *C, ScrArea *area) {
	/* May happen when manipulating non-active spaces. */
	if (area->spacetype != SPACE_FILE) {
		return;
	}
	SpaceFile *sfile = static_cast<SpaceFile *>(area->spacedata.first);
	wmOperator *op = sfile->op;
	if (op) { /* fail on reload */
		if (op->type->check) {
			Main *main = CTX_data_main(C);
			file_sfile_to_operator(C, main, op, sfile);

			/* redraw */
			if (op->type->check(C, op)) {
				file_operator_to_sfile(main, sfile, op);

				/* redraw, else the changed settings won't get updated */
				ED_area_tag_redraw(area);
			}
		}
	}
}

void file_draw_check_cb(rContext *C, void *arg1, void *arg2) {
	file_draw_check(C);
}

void file_draw_check(rContext *C) {
	ScrArea *area = CTX_wm_area(C);
	file_draw_check_ex(C, area);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Operators (Common)
 * \{ */

ROSE_INLINE bool ED_operator_regionactive(rContext *C) {
	if (CTX_wm_window(C) == NULL) {
		return false;
	}
	if (CTX_wm_screen(C) == NULL) {
		return false;
	}
	if (CTX_wm_region(C) == NULL) {
		return false;
	}
	return true;
}

ROSE_INLINE bool ED_operator_areaactive(rContext *C) {
	if (CTX_wm_window(C) == NULL) {
		return false;
	}
	if (CTX_wm_screen(C) == NULL) {
		return false;
	}
	if (CTX_wm_area(C) == NULL) {
		return false;
	}
	return true;
}

ROSE_INLINE bool ed_spacetype_test(rContext *C, int type) {
	if (ED_operator_areaactive(C)) {
		SpaceLink *sl = static_cast<SpaceLink *>(CTX_wm_space_data(C));
		return sl && (sl->spacetype == type);
	}
	return false;
}

bool ED_operator_file_browsing_active(rContext *C) {
	if (ed_spacetype_test(C, SPACE_FILE)) {
		return true;
	}
	return false;
}

/* -------------------------------------------------------------------- */
/** \name Execute File Selector Operator
 * \{ */

/**
 * Execute the active file, as set in the file select params.
 */
ROSE_STATIC bool file_execute(rContext *C, SpaceFile *sfile) {
	Main *main = CTX_data_main(C);
	FileSelectParams *params = ED_fileselect_get_active_params(sfile);
	FileDirEntry *file = NULL; // = filelist_file(sfile->files, params->active_file);

	/* directory change */
	if (file && (file->flag & FILE_TYPE_DIR)) {
		if (!file->relpath) {
			return false;
		}

		if (FILENAME_IS_PARENT(file->relpath)) {
			LIB_path_parent_dir(params->dir, sizeof(params->dir));
		}
		else {
			LIB_path_absolute(params->dir, sizeof(params->dir), KER_main_rosefile_path(main));
			LIB_path_normalize(params->dir);
			LIB_path_join(params->dir, sizeof(params->dir), params->dir, file->relpath);
		}
		ED_file_change_dir(C);
	}
	/* Opening file, sends events now, so things get handled on window-queue level. */
	else if (sfile->op) {
		ScrArea *area = CTX_wm_area(C);
		wmOperator *op = sfile->op;
		char filepath[FILE_MAX];

		sfile->op = NULL;

		file_sfile_to_operator_ex(C, main, op, sfile, filepath);

		WM_event_fileselect_event(CTX_wm_manager(C), op, EVT_FILESELECT_EXEC);
	}

	return true;
}

ROSE_STATIC wmOperatorStatus file_exec(rContext *C, wmOperator *op) {
	SpaceFile *sfile = CTX_wm_space_file(C);

	if (!file_execute(C, sfile)) {
		return OPERATOR_CANCELLED;
	}

	return OPERATOR_FINISHED;
}

void FILE_OT_execute(wmOperatorType *ot) {
	/* identifiers */
	ot->name = "Execute File Window";
	ot->description = "Execute selected file";
	ot->idname = "FILE_OT_execute";

	/* API callbacks. */
	ot->exec = file_exec;
	/* Important since handler is on window level.
	 *
	 * Avoid using #file_operator_poll since this is also used for entering directories
	 * which is used even when the file manager doesn't have an operator. */
	ot->poll = ED_operator_file_browsing_active;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Cancel File Selector Operator
 * \{ */

ROSE_STATIC bool file_operator_poll(rContext *C) {
	bool poll = ED_operator_file_browsing_active(C);
	SpaceFile *sfile = CTX_wm_space_file(C);

	if (!sfile || !sfile->op) {
		poll = false;
	}

	return poll;
}

ROSE_STATIC wmOperatorStatus file_cancel_exec(rContext *C, wmOperator *unused) {
	WindowManager *wm = CTX_wm_manager(C);
	SpaceFile *sfile = CTX_wm_space_file(C);
	wmOperator *op = sfile->op;

	sfile->op = NULL;

	WM_event_fileselect_event(wm, op, EVT_FILESELECT_CANCEL);

	return OPERATOR_FINISHED;
}

void FILE_OT_cancel(wmOperatorType *ot) {
	/* identifiers */
	ot->name = "Cancel File Operation";
	ot->description = "Cancel file operation";
	ot->idname = "FILE_OT_cancel";

	/* API callbacks. */
	ot->exec = file_cancel_exec;
	ot->poll = file_operator_poll;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Cancel File Selector Operator
 * \{ */

ROSE_STATIC wmOperatorStatus file_parent_exec(rContext *C, wmOperator *unused) {
	ScrArea *area = CTX_wm_area(C);

	Main *main = CTX_data_main(C);
	SpaceFile *sfile = CTX_wm_space_file(C);
	FileSelectParams *params = ED_fileselect_get_active_params(sfile);

	if (params) {
		if (LIB_path_parent_dir(params->dir, sizeof(params->dir))) {
			LIB_path_absolute(params->dir, sizeof(params->dir), params->dir);
			LIB_path_normalize(params->dir);
			ED_file_change_dir(C);
		}
		ED_area_tag_refresh(area);
	}

	return OPERATOR_FINISHED;
}

void FILE_OT_parent(wmOperatorType *ot) {
	/* identifiers */
	ot->name = "Parent Directory";
	ot->description = "Move to parent directory";
	ot->idname = "FILE_OT_parent";

	/* API callbacks. */
	ot->exec = file_parent_exec;
	ot->poll = ED_operator_file_browsing_active;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Operators
 * \{ */

void file_operatortypes() {
	WM_operatortype_append(FILE_OT_execute);
	WM_operatortype_append(FILE_OT_cancel);
	WM_operatortype_append(FILE_OT_parent);
}

void file_directory_enter_handle(rContext *C, void *arg_unused, void *arg_but) {
	SpaceFile *sfile = CTX_wm_space_file(C);
	FileSelectParams *params = ED_fileselect_get_active_params(sfile);
	if (params == NULL) {
		return;
	}

	const Main *main = CTX_data_main(C);
	char old_dir[sizeof(params->dir)];

	LIB_strcpy(old_dir, sizeof(old_dir), params->dir);

	/* Special case, user may have pasted a path including a file-name into the directory. */
	if (!filelist_is_dir(sfile->files, params->dir)) {
		char tdir[FILE_MAX];
		char *group, *name;

		if (LIB_is_file(params->dir)) {
			char dirpath[sizeof(params->dir)];
			LIB_strcpy(dirpath, sizeof(dirpath), params->dir);
			LIB_path_split_dir_file(dirpath, params->dir, sizeof(params->dir), params->file, sizeof(params->file));
		}
	}
	if (filelist_is_dir(sfile->files, params->dir)) {
		/* Avoids flickering when nothing's changed. */
		if (!STREQ(params->dir, old_dir)) {
			/* If directory exists, enter it immediately. */
			ED_file_change_dir(C);
		}
	}
}

void file_filename_enter_handle(rContext *C, void *arg_unused, void *arg_but) {
	ROSE_assert_unreachable();
}

/** \} */
