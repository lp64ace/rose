#ifndef IO_FBX_H
#define IO_FBX_H

struct rContext;

#ifdef __cplusplus
extern "C" {
#endif

void PSK_import(struct rContext *C, const char *filepath);
void PSA_import(struct rContext *C, const char *filepath);
void PSK_import_memory(struct rContext *C, const void *memory, size_t size);
void PSA_import_memory(struct rContext *C, const void *memory, size_t size);

#ifdef __cplusplus
}
#endif

#endif
