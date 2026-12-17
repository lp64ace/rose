#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "psk.h"

#include <stdio.h>

#define POINTER_OFFSET(ptr, offset) (void *)(((const unsigned char *)(ptr)) + offset)

static bool PSK_chunk_validate(const void *data, size_t size, const PskChunkHead *head) {
	if (data == NULL || (size_t)head < (size_t)data || (size_t)POINTER_OFFSET(data, size) <= (size_t)head) {
		return NULL;
	}

	if (head->data_size < 0 || head->data_count < 0) {
		return false;
	}

	size_t payload = (size_t)head->data_size * (size_t)head->data_count;
	if ((size_t)POINTER_OFFSET(data, size) < (size_t)POINTER_OFFSET(head, sizeof(PskChunkHead) + payload)) {
		return false;
	}
	return true;
}

static const PskChunk *_chunk_begin_ex(const void *data, size_t size, const char *expect) {
	const PskChunkHead *head = (const PskChunkHead *)data;

	if (!PSK_chunk_validate(data, size, head)) {
		return NULL;
	}

	if (strcmp((const char *)head->chunk_id, expect) != 0) {
		return NULL;
	}

	if (head->type_flags > 1999801) {
		fprintf(stderr, "[PSK] Warning loading UE file whose version is newer than 1999801.\n");
	}

	return (const PskChunk *)data;
}

const PskChunk *PSK_chunk_begin(const void *data, size_t size) {
	return _chunk_begin_ex(data, size, "ACTRHEAD");
}

const PskChunk *PSA_chunk_begin(const void *data, size_t size) {
	return _chunk_begin_ex(data, size, "ANIMHEAD");
}

const PskChunk *PSK_chunk_next(const void *data, size_t size, const PskChunk *itr) {
	const PskChunkHead *head = &itr->head;
	const size_t payload = head->data_size * head->data_count;
	const PskChunkHead *next = (const PskChunkHead *)POINTER_OFFSET(itr, sizeof(PskChunkHead) + payload);

	if (!PSK_chunk_validate(data, size, next)) {
		return NULL;
	}

	return (const PskChunk *)next;
}
