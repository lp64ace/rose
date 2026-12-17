#pragma once

#include "DNA_space_types.h"

struct FileList;

#ifdef __cplusplus
extern "C" {
#endif

struct FileList *filelist_new(int type);
void filelist_settype(struct FileList *filelist, int type);
void filelist_free(struct FileList *filelist);

/**
 * Get the root path of the file list. To get the full path for a file, use
 * #filelist_file_get_full_path().
 */
const char *filelist_dir(const struct FileList *filelist);
bool filelist_is_dir(const struct FileList *filelist, const char *path);

/**
 * May modify in place given `dirpath`, which is expected to be #FILE_MAX length.
 */
void filelist_setdir(struct FileList *filelist, char dirpath[FILE_MAX]);

#ifdef __cplusplus
}
#endif
