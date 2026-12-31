#include "MEM_guardedalloc.h"

#include "KER_screen.h"

#include "RNA_access.h"

#include "KER_global.h"
#include "KER_main.h"

#include "LIB_string.h"
#include "LIB_path_utils.h"
#include "LIB_utildefines.h"

#include "ED_screen.h"
#include "ED_fileselect.h"

#include "WM_api.h"
#include "WM_window.h"

#include "file_intern.h"
#include "filelist.h"

ROSE_INLINE void fileselect_initialize_params_common(SpaceFile *sfile, FileSelectParams *params) {
	const char *rosefile_path = KER_main_rosefile_path_from_global();

	/* operator has no setting for this */
	params->active_file = -1;

	if (!params->dir[0]) {
		if (rosefile_path[0] != '\0') {
			LIB_path_split_dir_part(rosefile_path, params->dir, sizeof(params->dir));
		}
	}
}

/**
 * If needed, create and return the file select parameters for the active browse mode.
 */
FileSelectParams *ED_fileselect_ensure_active_params(SpaceFile *sfile) {
	FileSelectParams *params;
	wmOperator *op = sfile->op;

	const char *rosefile_path = KER_main_rosefile_path_from_global();

	/* create new parameters if necessary */
	if (!sfile->params) {
		sfile->params = (FileSelectParams *)MEM_callocN(sizeof(FileSelectParams), "FileSelectParams");
		LIB_path_split_dir_file(rosefile_path, sfile->params->dir, sizeof(sfile->params->dir), sfile->params->file, sizeof(sfile->params->file));
	}

	params = sfile->params;

	/* set the parameters from the operator, if it exists */
	if (op) {
		PropertyRNA *property;
		const bool is_files = (RNA_struct_find_property(op->ptr, "files") != NULL);
		const bool is_filepath = (RNA_struct_find_property(op->ptr, "filepath") != NULL);
		const bool is_filename = (RNA_struct_find_property(op->ptr, "filename") != NULL);
		const bool is_directory = (RNA_struct_find_property(op->ptr, "directory") != NULL);
		const bool is_relative_path = (RNA_struct_find_property(op->ptr, "relative_path") != NULL);

		LIB_strcpy(params->title, sizeof(params->title), WM_operatortype_name(op->type, op->ptr));

		if ((property = RNA_struct_find_property(op->ptr, "filemode"))) {
			params->type = RNA_property_int_get(op->ptr, property);
		}
		else {
			params->type = FILE_SPECIAL;
		}

		if (is_filepath && RNA_struct_property_is_set_ex(op->ptr, "filepath", false)) {
			char filepath[FILE_MAX];
			RNA_string_get(op->ptr, "filepath", filepath);
			if (params->type == FILE_LOADLIB) {
				LIB_strcpy(params->dir, sizeof(params->dir), filepath);
				params->file[0] = '\0';
			}
			else {
				LIB_path_split_dir_file(filepath, params->dir, sizeof(params->dir), params->file, sizeof(params->file));
			}
		}
		else {
			if (is_directory && RNA_struct_property_is_set_ex(op->ptr, "directory", false)) {
				RNA_string_get(op->ptr, "directory", params->dir);
				params->file[0] = '\0';
			}

			if (is_filename && RNA_struct_property_is_set_ex(op->ptr, "filename", false)) {
				RNA_string_get(op->ptr, "filename", params->file);
			}
		}

		if (params->dir[0]) {
			LIB_path_absolute(params->dir, sizeof(params->dir), params->dir);
			LIB_path_normalize_unc(params->dir, sizeof(params->dir));
			LIB_path_slash_ensure(params->dir, sizeof(params->dir));
		}

		params->flag = 0;
		if (is_directory == true && is_filename == false && is_filepath == false && is_files == false) {
			params->flag |= FILE_DIRSEL_ONLY;
		}
		if ((property = RNA_struct_find_property(op->ptr, "check_existing"))) {
			params->flag |= RNA_property_boolean_get(op->ptr, property) ? FILE_CHECK_EXISTING : 0;
		}

		if (params->type == FILE_LOADLIB) {
			ROSE_assert_unreachable();
		}

		if (is_relative_path) {
			if ((property = RNA_struct_find_property(op->ptr, "relative_path"))) {
				if (!RNA_property_is_set_ex(op->ptr, property, false)) {
					RNA_property_boolean_set(op->ptr, property, true);
				}
			}
		}
	}
	else {
		/* default values, if no operator */
		params->type = FILE_ROSE;
		params->flag &= ~FILE_DIRSEL_ONLY;
	}

	fileselect_initialize_params_common(sfile, params);

	return params;
}

/**
 * Get the file select parameters for the active browse mode.
 */
FileSelectParams *ED_fileselect_get_active_params(const SpaceFile *sfile) {
	if (!sfile) {
		/* Sometimes called in poll before space type was checked. */
		return NULL;
	}

	return sfile->params;
}

FileSelectParams *ED_fileselect_get_file_params(const SpaceFile *sfile) {
	if (!sfile) {
		/* Sometimes called in poll before space type was checked. */
		return NULL;
	}

	// ROSE_assert(sfile->browse_mode == FILE_BROWSE_MODE_FILES);

	return sfile->params;
}

void ED_fileselect_clear(WindowManager *wm, SpaceFile *sfile) {
	if (sfile->files) {
		// filelist_readjob_stop(sfile->files, wm);
		// filelist_clear(sfile->files);
	}
}

void ED_fileselect_exit(WindowManager *wm, SpaceFile *sfile) {
	if (!sfile) {
		return;
	}
	if (sfile->op) {
		ED_fileselect_params_to_userdef(sfile);
		sfile->op = NULL;
	}

	if (sfile->files) {
		ED_fileselect_clear(wm, sfile);
		filelist_free(sfile->files);
		sfile->files = NULL;
	}
}

void ED_fileselect_set_params_from_userdef(SpaceFile *sfile) {
	// TODO
}

void ED_fileselect_params_to_userdef(SpaceFile *sfile) {
	// TODO
}

ScrArea *ED_fileselect_handler_area_find(const wmWindow *win, const wmOperator *file_operator) {
	Screen *screen = WM_window_get_active_screen(win);

	ED_screen_areas_iter(win, screen, area) {
		if (area->spacetype == SPACE_FILE) {
			SpaceFile *sfile = static_cast<SpaceFile *>(area->spacedata.first);

			if (sfile->op == file_operator) {
				return area;
			}
		}
	}

	return NULL;
}

ScrArea *ED_fileselect_handler_area_find_any_with_op(const wmWindow *win) {
	const Screen *screen = WM_window_get_active_screen(win);

	ED_screen_areas_iter(win, screen, area) {
		if (area->spacetype != SPACE_FILE) {
			continue;
		}

		const SpaceFile *sfile = static_cast<SpaceFile *>(area->spacedata.first);
		if (sfile->op) {
			return area;
		}
	}

	return NULL;
}

void ED_file_change_dir_ex(rContext *C, ScrArea *area) {
	SpaceFile *sfile = static_cast<SpaceFile *>(area->spacedata.first);
	FileSelectParams *params = ED_fileselect_get_active_params(sfile);
	if (params) {
		WindowManager *wm = CTX_wm_manager(C);
		ED_fileselect_clear(wm, sfile);

		/* Clear search string, it is very rare to want to keep that filter while changing dir,
		 * and usually very annoying to keep it actually! */
		params->active_file = -1;

		if (!filelist_is_dir(sfile->files, params->dir)) {
			LIB_strcpy(params->dir, sizeof(params->dir), filelist_dir(sfile->files));
			/* could return but just refresh the current dir */
		}
		filelist_setdir(sfile->files, params->dir);

		file_draw_check_ex(C, area);
	}
}

void ED_file_change_dir(rContext *C) {
	ScrArea *area = CTX_wm_area(C);
	ED_file_change_dir_ex(C, area);
}
