#include "MEM_guardedalloc.h"

#include "LIB_string.h"
#include "LIB_fileops.h"
#include "LIB_path_utils.h"

#include "filelist.h"
#include "filelist_intern.h"

ROSE_INLINE void parent_dir_until_exists_or_default_root(char *dir) {
	if (LIB_path_is_absolute_from_cwd(dir) && LIB_path_parent_dir_until_exists(dir, FILE_MAX)) {
		return;
	}

#ifdef WIN32
	LIB_windows_get_default_root_dir(dir);
#else
	LIB_strcpy(dir, FILE_MAX, "/");
#endif
}

ROSE_STATIC bool filelist_checkdir_dir(const FileList *filelist, char dirpath[FILE_MAX], const bool do_change) {
	bool is_valid;
	if (do_change) {
		parent_dir_until_exists_or_default_root(dirpath);
		is_valid = true;
	}
	else {
		is_valid = LIB_path_is_absolute_from_cwd(dirpath) && LIB_is_dir(dirpath);
	}
	return is_valid;
}

FileList *filelist_new(int type) {
	FileList *p = static_cast<FileList *>(MEM_callocN(sizeof(FileList), "FileList"));
	p->filelist.totentries = FILEDIR_NBR_ENTRIES_UNSET;
	filelist_settype(p, type);
	return p;
}

void filelist_settype(FileList *filelist, int type) {
	if (filelist->type == type) {
		return;
	}

	filelist->type = type;
	switch (filelist->type) {
		case FILE_LOADLIB: {
			/** Not implemented Yet */
			ROSE_assert_unreachable();
		} break;
		default: {
			filelist->check_dir_fn = filelist_checkdir_dir;
		} break;
	}

	filelist->flag |= FL_FORCE_RESET;
}

void filelist_free(FileList *filelist) {
	if (!filelist) {
		return;
	}

	MEM_freeN(filelist);
}

const char *filelist_dir(const FileList *filelist) {
	return filelist->filelist.root;
}

bool filelist_is_dir(const FileList *filelist, const char *path) {
	return filelist->check_dir_fn(filelist, const_cast<char *>(path), false);
}

void filelist_setdir(FileList *filelist, char dirpath[FILE_MAX]) {
	LIB_path_absolute(dirpath, FILE_MAX, dirpath);
	LIB_path_normalize(dirpath);

	const bool is_valid_path = filelist->check_dir_fn(filelist, dirpath, true);
	ROSE_assert(is_valid_path);

	if (!STREQ(filelist->filelist.root, dirpath)) {
		LIB_strcpy(filelist->filelist.root, sizeof(filelist->filelist.root), dirpath);
		filelist->flag |= FL_FORCE_RESET;
	}
}
