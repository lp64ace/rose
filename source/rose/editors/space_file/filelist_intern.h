#pragma once

#include "DNA_space_types.h"
#include "DNA_windowmanager_types.h"

struct FileList;

#ifdef __cplusplus
extern "C" {
#endif

#define FILEDIR_NBR_ENTRIES_UNSET -1

typedef struct FileList {
	FileDirEntryArr filelist;

	/**
	 * Set given path as root directory.
	 *
	 * \param do_change: When true, the callback may change given string in place to a valid value.
	 * \return True when `dirpath` is valid.
	 */
	bool (*check_dir_fn)(const FileList *filelist, char dirpath[FILE_MAX], const bool do_change);

	int type;
	int flag;
} FileList;

/** #FileList->flag */
enum {
	FL_FORCE_RESET = 1 << 0,
	FL_IS_READY = 1 << 1,
	FL_IS_PENDING = 1 << 2,
	FL_NEED_SORTING = 1 << 3,
	FL_SORT_INVERT = 1 << 4,
};

#ifdef __cplusplus
}
#endif
