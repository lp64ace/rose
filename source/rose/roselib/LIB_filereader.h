#ifndef LIB_FILEREADER_H
#define LIB_FILEREADER_H

#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

struct FileReader;

typedef int64_t (*FileReaderReadFn)(struct FileReader *reader, void *buffer, size_t size);
typedef int64_t (*FileReaderSeekFn)(struct FileReader *reader, int64_t off, int whence);
typedef void (*FileReaderCloseFn)(struct FileReader *reader);

typedef struct FileReader {
	FileReaderReadFn read;
	FileReaderSeekFn seek;
	FileReaderCloseFn close;

	int64_t offset;
} FileReader;

/** Raw byte read from simple native file descriptor! */
FileReader *LIB_filereader_new_file(int descr);
FileReader *LIB_filereader_new_zstd(FileReader *reader);
FileReader *LIB_filereader_new_memory(const void *memory, size_t length);

bool LIB_file_magic_is_zstd(const char header[4]);

#ifdef __cplusplus
}
#endif

#endif	// LIB_FILEREADER_H
