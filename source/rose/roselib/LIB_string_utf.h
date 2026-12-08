#ifndef LIB_STRING_UTF_H
#define LIB_STRING_UTF_H

#include "LIB_utildefines.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ROSE_UTF8_MAX 6
#define ROSE_UTF8_WIDTH_MAX 2 /* columns */
#define ROSE_UTF8_ERR ((unsigned int)-1)

/* -------------------------------------------------------------------- */
/** \name Unicode Symbols
 * \{ */

#define ROSE_STR_UTF8_EM_DASH "\xe2\x80\x94"
#define ROSE_STR_UTF8_HORIZONTAL_ELLIPSIS "\xe2\x80\xa6"

/** \} */

/* -------------------------------------------------------------------- */
/** \name Unicode
 * \{ */

/** Encode a unicode code point using UTF-8. */
size_t LIB_unicode_encode_as_utf8(char *out, size_t maxncpy, uint32_t unicode);
/** Encode a unicode string using UTF-8. */
size_t LIB_strncpy_wchar_as_utf8(char *out, size_t maxncpy, const wchar_t *unicode);

int LIB_wcwidth_or_error(wchar_t ucs);
int LIB_wcwidth_safe(wchar_t ucs);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UTF8
 * \{ */

unsigned int LIB_str_utf8_size_safe(const char *p);

const char *LIB_str_find_next_char_utf8(const char *p, const char *str_end);
const char *LIB_str_find_prev_char_utf8(const char *p, const char *str_start);

bool LIB_str_cursor_step_next_utf8(const char *str, int str_maxlen, int *pos);
bool LIB_str_cursor_step_prev_utf8(const char *str, int str_maxlen, int *pos);

ptrdiff_t LIB_str_utf8_invalid_byte(const char *str, size_t str_len);

typedef enum eStrCursorJumpType {
	STRCUR_JUMP_NONE,
	STRCUR_JUMP_DELIM,
	STRCUR_JUMP_ALL,
} eStrCursorJumpType;

typedef enum eStrCursorJumpDirection {
	STRCUR_DIR_PREV,
	STRCUR_DIR_NEXT,
} eStrCursorJumpDirection;

void LIB_str_cursor_step_utf8(const char *str, int str_maxlen, int *pos, eStrCursorJumpDirection direction, eStrCursorJumpType jump, bool use_init_step);

void LIB_str_cursor_step_bounds_utf8(const char *p, int maxlen, int pos, int *left, int *right);

unsigned int LIB_str_utf8_char_width_or_error(const char *p);
unsigned int LIB_str_utf8_size_or_error(const char *p);

unsigned int LIB_str_utf8_as_unicode_step_safe(const char *p, size_t length, size_t *r_index);

/** \} */

#ifdef __cplusplus
}
#endif

#endif	// LIB_STRING_UTF_H
