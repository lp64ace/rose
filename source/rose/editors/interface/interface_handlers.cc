#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_vector_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"

#include "UI_interface.h"

#include "RNA_access.h"

#include "KER_context.h"
#include "KER_screen.h"

#include "LIB_function_ref.hh"
#include "LIB_ghash.h"
#include "LIB_listbase.h"
#include "LIB_math_base.h"
#include "LIB_math_vector.h"
#include "LIB_rect.h"
#include "LIB_path_utils.h"
#include "LIB_string.h"
#include "LIB_string_utf.h"
#include "LIB_utildefines.h"

#include "WM_api.h"
#include "WM_handler.h"
#include "WM_window.h"

#include "interface_intern.h"

#include "RFT_api.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

ROSE_STATIC int ui_region_handler(rContext *C, const wmEvent *evt, void *user_data);
ROSE_STATIC int ui_handler_region_menu(rContext *C, const wmEvent *evt, void *user_data);

/* -------------------------------------------------------------------- */
/** \name Button State Data
 * \{ */

enum eButtonActivateType {
	BUTTON_ACTIVATE_OVER,
	BUTTON_ACTIVATE,
	BUTTON_ACTIVATE_APPLY,
	BUTTON_ACTIVATE_TEXT_EDITING,
	BUTTON_ACTIVATE_OPEN,
};

/** #uiHandleButtonData->state */
enum eHandleButtonState {
	BUTTON_STATE_INIT,
	BUTTON_STATE_HIGHLIGHT,
	BUTTON_STATE_WAIT_RELEASE,
	BUTTON_STATE_WAIT_KEY_EVENT,
	BUTTON_STATE_NUM_EDITING,
	BUTTON_STATE_TEXT_EDITING,
	BUTTON_STATE_TEXT_SELECTING,
	BUTTON_STATE_MENU_OPEN,
	BUTTON_STATE_WAIT_DRAG,
	BUTTON_STATE_EXIT,
};

enum MenuScrollType {
	MENU_SCROLL_UP,
	MENU_SCROLL_DOWN,
	MENU_SCROLL_TOP,
	MENU_SCROLL_BOTTOM,
};

/**
 * Data for editing the value of the button as text.
 */
struct TextEdit {
	/** The currently displayed/edited string, use 'ui_textedit_string_set' to assign new strings. */
	char *edit_string = NULL;
	/* Maximum string size the button accepts, and as such the maximum size for #edit_string
	 * (including terminator). */
	int max_string_size = 0;
	/* Allow reallocating #edit_string and using #max_string_size to track alloc size (maxlen + 1) */
	bool is_str_dynamic = false;
	char *original_string = NULL;

	/* Button text selection:
	 * extension direction, selextend, inside ui_do_but_TEX */
	int sel_pos_init = 0;

	/* Text field undo. */
	struct uiUndoStack_Text *undo_stack_text;
};

struct uiHandleButtonData {
	struct WindowManager *manager;
	struct wmWindow *window;
	struct ScrArea *area;
	struct ARegion *region;

	bool interactive;

	eHandleButtonState state;

	int retval;

	bool cancel;
	bool escapecancel;
	bool applied;
	bool applied_interactive;

	float value;
	float origvalue;
	float startvalue;
	float vec[3];
	float origvec[3];

	/**
	 * Behave as if #UI_DISABLED is set (without drawing grayed out).
	 * Needed so non-interactive labels can be activated for the purpose of showing tool-tips,
	 * without them blocking interaction with nodes, see: #97386.
	 */
	bool disable_force;

	/* auto open */
	bool used_mouse;

	bool is_semi_modal;

	float dragstartx;
	float dragstarty;
	float draglastx;
	float draglasty;
	bool dragchange;
	bool draglock;
	int dragsel;

	struct uiPopupBlockHandle *menu;

	int selini;

	TextEdit text_edit;

	/* post activate */
	eButtonActivateType post_type;
	uiBut *post_button;
};

ROSE_STATIC void ui_handle_button_activate(rContext *C, ARegion *region, uiBut *but, eButtonActivateType type);
ROSE_STATIC void button_activate_init(rContext *C, ARegion *region, uiBut *but, eButtonActivateType type);
ROSE_STATIC void button_activate_exit(rContext *C, uiBut *but, uiHandleButtonData *data, const bool mousemove, const bool onfree);
ROSE_STATIC void button_activate_state(rContext *C, uiBut *but, eHandleButtonState state);

ROSE_STATIC void ui_apply_but(rContext *C, uiBlock *block, uiBut *but, uiHandleButtonData *data, const bool interactive);

void ui_but_execute_begin(rContext *C, ARegion *region, uiBut *but, void **active_back) {
	ROSE_assert(region != NULL);
	ROSE_assert(LIB_haslink(&region->uiblocks, but->block));
	/* NOTE: ideally we would not have to change 'but->active' however
	 * some functions we call don't use data (as they should be doing) */
	uiHandleButtonData *data;
	*active_back = but->active;
	data = static_cast<uiHandleButtonData *>(MEM_mallocN(sizeof(uiHandleButtonData), __func__));
	but->active = data;
	ROSE_assert(region != NULL);
	data->region = region;
}

void ui_but_execute_end(rContext *C, ARegion *region, uiBut *but, void *active_back) {
	ui_apply_but(C, but->block, but, but->active, true);

	if ((but->flag & UI_DRAG_MULTI) == 0) {
		// ui_apply_but_autokey(C, but);
	}
	/* use onfree event so undo is handled by caller and apply is already done above */
	button_activate_exit(C, but, but->active, false, true);
	but->active = (uiHandleButtonData *)active_back;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button Apply/Revert
 * \{ */

typedef struct uiAfterFunc {
	struct uiAfterFunc *prev, *next;

	char *rename_orig;

	int retval;

	uiButHandleFunc func;
	void *func_arg1;
	void *func_arg2;

	uiButHandleNFunc funcN;
	void *argN;

	uiButtonArgNFree free_argN_func;

	wmOperatorType *op_type;
	PointerRNA *op_ptr;
	eOpCallContext op_ctx;

	PointerRNA rna_pointer;
	PropertyRNA *rna_property;
} uiAfterFunc;

ROSE_STATIC ListBase UIAfterFuncs = {.first = NULL, .last = NULL};

ROSE_INLINE uiAfterFunc *ui_afterfunc_new() {
	uiAfterFunc *after = (uiAfterFunc *)MEM_callocN(sizeof(uiAfterFunc), "uiAfterFunc");
	LIB_addtail(&UIAfterFuncs, after);
	return after;
}

ROSE_INLINE void ui_handle_afterfunc_add_operator_ex(wmOperatorType *ot, PointerRNA **properties, eOpCallContext opcontext, const uiBut *but) {
	uiAfterFunc *after = ui_afterfunc_new();

	after->op_type = ot;
	after->op_ctx = opcontext;
	if (properties) {
		after->op_ptr = *properties;
		*properties = NULL;
	}
}

ROSE_INLINE void ui_handle_afterfunc_add_operator(wmOperatorType *ot, eOpCallContext opcontext) {
	ui_handle_afterfunc_add_operator_ex(ot, NULL, opcontext, NULL);
}

ROSE_INLINE void ui_apply_but_funcs_after(rContext *C) {
	ListBase copy = UIAfterFuncs;

	LIB_listbase_clear(&UIAfterFuncs);

	LISTBASE_FOREACH_MUTABLE(uiAfterFunc *, after_func, &copy) {
		uiAfterFunc after;
		memcpy(&after, after_func, sizeof(uiAfterFunc));
		LIB_remlink(&copy, after_func);
		MEM_freeN(after_func);

		PointerRNA op_ptr = PointerRNA_NULL;
		if (after.op_ptr) {
			memcpy(&op_ptr, after.op_ptr, sizeof(PointerRNA));
			MEM_freeN(after.op_ptr);
		}

		if (after.op_type) {
			WM_operator_name_call_ptr(C, after.op_type, after.op_ctx, after.op_ptr ? &op_ptr : NULL, NULL);
		}

		if (after.op_ptr) {
			WM_operator_properties_free(&op_ptr);
		}

		if (after.rna_pointer.data) {
			RNA_property_update(C, &after.rna_pointer, after.rna_property);
		}

		if (after.func) {
			after.func(C, after.func_arg1, after.func_arg2);
		}
		if (after.funcN) {
			after.funcN(C, after.argN, after.func_arg2);
		}
		if (after.argN) {
			after.free_argN_func(after.argN);
		}

		if (after.rename_orig) {
			MEM_freeN(after.rename_orig);
		}
	}
}

/**
 * Check if a #uiAfterFunc is needed for this button.
 */
static bool ui_afterfunc_check(const uiBlock *block, const uiBut *but) {
	return (but->op_type || but->rna_property || but->func || but->funcN);
}

/**
 * These functions are postponed and only executed after all other
 * handling is done, i.e. menus are closed, in order to avoid conflicts
 * with these functions removing the buttons we are working with.
 */
static void ui_apply_but_func(rContext *C, uiBut *but) {
	uiBlock *block = but->block;
	if (!ui_afterfunc_check(block, but)) {
		return;
	}

	uiAfterFunc *after = ui_afterfunc_new();

	if (but->func && ELEM(but, but->func_arg1, but->func_arg2)) {
		/* exception, this will crash due to removed button otherwise */
		but->func(C, but->func_arg1, but->func_arg2);
	}
	else {
		after->func = but->func;
	}

	after->func_arg1 = but->func_arg1;
	after->func_arg2 = but->func_arg2;

	after->funcN = but->funcN;
	after->argN = (but->argN) ? but->copy_argN_func(but->argN) : NULL;
	after->free_argN_func = but->free_argN_func;

	after->rename_orig = but->rename_orig;

	after->retval = but->retval;

	if (true) {
		after->op_type = but->op_type;
		after->op_ctx = but->op_context;
		after->op_ptr = but->op_pointer;

		but->op_type = NULL;
		but->op_context = OP_INVOKE_DEFAULT;
		but->op_pointer = NULL;
	}

	after->rna_pointer = but->rna_pointer;
	after->rna_property = but->rna_property;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button Apply
 * \{ */

ROSE_INLINE void ui_apply_but_BUT(rContext *C, uiBut *but, uiHandleButtonData *data) {
	ui_apply_but_func(C, but);

	data->retval = but->retval;
	data->applied = true;
}

static void ui_apply_but_BUTM(rContext *C, uiBut *but, uiHandleButtonData *data) {
	ui_but_value_set(but, but->hardmin);
	ui_apply_but_func(C, but);

	data->retval = but->retval;
	data->applied = true;
}

ROSE_INLINE void ui_apply_but_BLOCK(rContext *C, uiBut *but, uiHandleButtonData *data) {
	if (but->type == UI_BTYPE_MENU) {
		ui_but_value_set(but, data->value);
	}

	ui_but_update(but, true);
	ui_apply_but_func(C, but);
	data->retval = but->retval;
	data->applied = true;
}

ROSE_STATIC void ui_apply_but_TEXT(rContext *C, uiBut *but, uiHandleButtonData *data) {
	if (!data->text_edit.edit_string) {
		return;
	}

	ui_but_string_set(C, but, data->text_edit.edit_string);
	ui_but_update(but, true);

	/* only if there are afterfuncs, otherwise 'renam_orig' isn't freed */
	if (ui_afterfunc_check(but->block, but)) {
		/* give butfunc a copy of the original text too.
		 * feature used for bone renaming, channels, etc.
		 * afterfunc frees rename_orig */
		if (data->text_edit.original_string && (but->flag & UI_TEXTEDIT_UPDATE)) {
			/* In this case, we need to keep `original_string` available,
			 * to restore real org string in case we cancel after having typed something already. */
			but->rename_orig = LIB_strdupN(data->text_edit.original_string);
		}
		else {
			but->rename_orig = data->text_edit.original_string;
			data->text_edit.original_string = NULL;
		}
	}

	ui_apply_but_func(C, but);

	data->retval = but->retval;
	data->applied = true;
}

ROSE_STATIC void ui_apply_but(rContext *C, uiBlock *block, uiBut *but, uiHandleButtonData *data, const bool interactive) {
	const int type = but->type;

	data->retval = 0;

	if (data->cancel) {
		if (!data->applied) {
			return;
		}

		if (data->text_edit.edit_string) {
			MEM_freeN(data->text_edit.edit_string);
		}

		data->text_edit.edit_string = data->text_edit.original_string;
		data->text_edit.original_string = NULL;
		data->value = data->origvalue;
		copy_v3_v3(data->vec, data->origvec);
	}
	else {
		if (interactive) {
			data->applied_interactive = true;
		}
		else if (data->applied_interactive) {
			return;
		}
	}

	/* ensures we are writing actual values */
	char *editstr = but->editstr;
	float *editval = but->editval;
	float *editvec = but->editvec;

	switch (type) {
		case UI_BTYPE_BUT: {
			ui_apply_but_BUT(C, but, data);
		} break;
		case UI_BTYPE_MENU:
		case UI_BTYPE_PULLDOWN: {
			ui_apply_but_BLOCK(C, but, data);
		} break;
		case UI_BTYPE_BUT_MENU: {
			ui_apply_but_BUTM(C, but, data);
		} break;
		case UI_BTYPE_TEXT: {
			ui_apply_but_TEXT(C, but, data);
		} break;
	}

	if (data->cancel) {
		data->origvalue = 0.0;
		zero_v3(data->origvec);
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button Text Selection/Editing
 * \{ */

static void ui_textedit_string_set(uiBut *but, TextEdit &text_edit, const char *str);

void button_set_string_interactive(rContext *C, uiBut *but, const char *value) {
	/* Caller should check. */
	ROSE_assert((but->flag & UI_DISABLED) == 0);

	button_activate_state(C, but, BUTTON_STATE_TEXT_EDITING);
	ui_textedit_string_set(but, but->active->text_edit, value);
	button_activate_state(C, but, BUTTON_STATE_EXIT);
}

void button_active_string_clear_and_exit(rContext *C, uiBut *but) {
	if (!but->active) {
		return;
	}

	/* most likely NULL, but let's check, and give it temp zero string */
	if (!but->active->text_edit.edit_string) {
		but->active->text_edit.edit_string = (char *)MEM_callocN(1, "temp str");
	}
	but->active->text_edit.edit_string[0] = '\0';

	ui_apply_but_TEXT(C, but, but->active);
	button_activate_state(C, but, BUTTON_STATE_EXIT);
}

static void ui_textedit_string_ensure_max_length(uiBut *but, TextEdit &text_edit, int str_maxncpy) {
	ROSE_assert(text_edit.is_str_dynamic);
	ROSE_assert(text_edit.edit_string == but->editstr);

	if (str_maxncpy > text_edit.max_string_size) {
		text_edit.edit_string = but->editstr = static_cast<char *>(MEM_reallocN(text_edit.edit_string, sizeof(char) * str_maxncpy));
		text_edit.max_string_size = str_maxncpy;
	}
}

static void ui_textedit_string_set(uiBut *but, TextEdit &text_edit, const char *str) {
	if (text_edit.is_str_dynamic) {
		ui_textedit_string_ensure_max_length(but, text_edit, strlen(str) + 1);
	}

	LIB_strcpy(text_edit.edit_string, text_edit.max_string_size, str);
}

static bool ui_textedit_delete_selection(uiBut *but, TextEdit &text_edit) {
	char *str = text_edit.edit_string;
	const int len = strlen(str);
	bool changed = false;
	if (but->selection_start != but->selection_end && len) {
		memmove(str + but->selection_start, str + but->selection_end, (len - but->selection_end) + 1);
		changed = true;
	}

	if (but->offset > but->selection_start) {
		/* Decrease the offset by the amount of the selection that is hidden. Without
		 * this adjustment, pasting text that doesn't fit in the text field would leave
		 * the pasted text scrolled out of the view (to the left), see: #134491. */
		but->offset -= (but->offset - but->selection_start);
	}

	but->position = but->selection_end = but->selection_start;
	return changed;
}

/**
 * \param x: Screen space cursor location - #wmEvent.x
 *
 * \note `but->block->aspect` is used here, so drawing button style is getting scaled too.
 */
static void ui_textedit_set_cursor_pos(uiBut *but, const ARegion *region, const float x) {
	/* XXX pass on as arg. */
	uiFontStyle fstyle = UI_style_get()->widget;
	const float aspect = but->block->aspect;

	float startx = but->rect.xmin;
	float starty_dummy = 0.0f;
	/* treat 'str_last' as null terminator for str, no need to modify in-place */
	const char *str = but->editstr, *str_last;

	ui_block_to_window_fl(region, but->block, &startx, &starty_dummy);

	if (ELEM(but->type, UI_BTYPE_TEXT)) {
		if (but->flag & UI_HAS_ICON) {
			startx += ICON_DEFAULT_WIDTH / aspect;
		}
	}
	startx -= PIXELSIZE / aspect;
	if (!(but->draw & UI_BUT_TEXT_NO_PADDING)) {
		startx += UI_TEXT_MARGIN_X * UI_UNIT_X / aspect;
	}

	/* mouse dragged outside the widget to the left */
	if (x < startx) {
		int i = but->offset;

		str_last = &str[but->offset];

		while (i > 0) {
			if (LIB_str_cursor_step_prev_utf8(str, but->offset, &i)) {
				/* 0.25 == scale factor for less sensitivity */
				if (RFT_width(fstyle.fontid, str + i, (str_last - str) - i) > (startx - x) * 0.25f) {
					break;
				}
			}
			else {
				break; /* unlikely but possible */
			}
		}
		but->offset = i;
		but->position = but->offset;
	}
	/* mouse inside the widget, mouse coords mapped in widget space */
	else {
		but->position = but->offset + RFT_str_offset_from_cursor_position(fstyle.fontid, str + but->offset, strlen(str + but->offset), int(x - startx));
	}
}

static void ui_textedit_set_cursor_select(uiBut *but, uiHandleButtonData *data, const float x) {
	ui_textedit_set_cursor_pos(but, data->region, x);

	but->selection_start = but->position;
	but->selection_end = data->text_edit.sel_pos_init;
	if (but->selection_end < but->selection_start) {
		SWAP(int, but->selection_start, but->selection_end);
	}

	ui_but_update(but, false);
}

/**
 * This is used for both UTF8 and ASCII.
 *
 * For unicode buttons, \a buf is treated as unicode.
 */
static bool ui_textedit_insert_buf(uiBut *but, TextEdit &text_edit, const char *buf, int buf_len) {
	int len = strlen(text_edit.edit_string);
	const int str_maxncpy_new = len - (but->selection_end - but->selection_start) + 1;
	bool changed = false;

	if (text_edit.is_str_dynamic) {
		ui_textedit_string_ensure_max_length(but, text_edit, str_maxncpy_new + buf_len);
	}

	if (str_maxncpy_new <= text_edit.max_string_size) {
		char *str = text_edit.edit_string;
		size_t step = buf_len;

		/* type over the current selection */
		if ((but->selection_end - but->selection_start) > 0) {
			changed = ui_textedit_delete_selection(but, text_edit);
			len = strlen(str);
		}

		if ((len + step >= text_edit.max_string_size) && (text_edit.max_string_size - (len + 1) > 0)) {
			step = text_edit.max_string_size - (len + 1);
		}

		if (step && (len + step < text_edit.max_string_size)) {
			memmove(&str[but->position + step], &str[but->position], (len + 1) - but->position);
			memcpy(&str[but->position], buf, step * sizeof(char));
			but->position += step;
			changed = true;
		}
	}

	return changed;
}

static void ui_textedit_move(uiBut *but, TextEdit &text_edit, eStrCursorJumpDirection direction, const bool select, eStrCursorJumpType jump) {
	const char *str = text_edit.edit_string;
	const int len = strlen(str);
	const int pos_prev = but->position;
	const bool has_sel = (but->selection_end - but->selection_start) > 0;

	ui_but_update(but, false);

	/* special case, quit selection and set cursor */
	if (has_sel && !select) {
		if (jump == STRCUR_JUMP_ALL) {
			but->selection_start = but->selection_end = but->position = direction ? len : 0;
		}
		else {
			if (direction) {
				but->selection_start = but->position = but->selection_end;
			}
			else {
				but->position = but->selection_end = but->selection_start;
			}
		}
		text_edit.sel_pos_init = but->position;
	}
	else {
		int pos_i = but->position;
		LIB_str_cursor_step_utf8(str, len, &pos_i, direction, jump, true);
		but->position = pos_i;

		if (select) {
			if (has_sel == false) {
				/* Holding shift but with no previous selection. */
				but->selection_start = but->position;
				but->selection_end = pos_prev;
			}
			else if (but->selection_start == pos_prev) {
				/* Previous selection, extending start position. */
				but->selection_start = but->position;
			}
			else {
				/* Previous selection, extending end position. */
				but->selection_end = but->position;
			}
		}
		if (but->selection_end < but->selection_start) {
			SWAP(int, but->selection_start, but->selection_end);
		}
	}
}

static bool ui_textedit_delete(uiBut *but, TextEdit &text_edit, eStrCursorJumpDirection direction, eStrCursorJumpType jump) {
	char *str = text_edit.edit_string;
	const int len = strlen(str);

	bool changed = false;

	if (jump == STRCUR_JUMP_ALL) {
		if (len) {
			changed = true;
		}
		str[0] = '\0';
		but->position = 0;
	}
	else if (direction) { /* delete */
		if ((but->selection_end - but->selection_start) > 0) {
			changed = ui_textedit_delete_selection(but, text_edit);
		}
		else if (but->position >= 0 && but->position < len) {
			int pos = but->position;
			int step;
			LIB_str_cursor_step_utf8(str, len, &pos, direction, jump, true);
			step = pos - but->position;
			memmove(&str[but->position], &str[but->position + step], (len + 1) - (but->position + step));
			changed = true;
		}
	}
	else { /* backspace */
		if (len != 0) {
			if ((but->selection_end - but->selection_start) > 0) {
				changed = ui_textedit_delete_selection(but, text_edit);
			}
			else if (but->position > 0) {
				int pos = but->position;
				int step;

				LIB_str_cursor_step_utf8(str, len, &pos, direction, jump, true);
				step = but->position - pos;
				memmove(&str[but->position - step], &str[but->position], (len + 1) - but->position);
				but->position -= step;
				changed = true;
			}
		}
	}

	return changed;
}

static int ui_textedit_autocomplete(rContext *C, uiBut *but, uiHandleButtonData *data) {
	char *str = data->text_edit.edit_string;

	int changed = false; // ...

	but->position = LIB_strlen(str);
	but->selection_start = but->selection_end = but->position;

	return changed;
}

/* mode for ui_textedit_copypaste() */
enum {
	UI_TEXTEDIT_PASTE = 1,
	UI_TEXTEDIT_COPY,
	UI_TEXTEDIT_CUT,
};

static bool ui_textedit_copypaste(rContext *C, uiBut *but, TextEdit &text_edit, const int mode) {
	bool changed = false;

	/* paste */
	if (mode == UI_TEXTEDIT_PASTE) {
		/* extract the first line from the clipboard */
		unsigned int buf_len;
		char *pbuf = WM_clipboard_text_get_firstline(C, false, &buf_len);

		if (pbuf) {
			ui_textedit_insert_buf(but, text_edit, pbuf, buf_len);

			changed = true;

			MEM_freeN(pbuf);
		}
	}
	/* cut & copy */
	else if (ELEM(mode, UI_TEXTEDIT_COPY, UI_TEXTEDIT_CUT)) {
		/* copy the contents to the copypaste buffer */
		const int sellen = but->selection_end - but->selection_start;
		char *buf = (char *)MEM_mallocN((sellen + 1), "ui_textedit_copypaste");

		memcpy(buf, text_edit.edit_string + but->selection_start, sellen);
		buf[sellen] = '\0';

		WM_clipboard_text_set(C, buf, false);
		MEM_freeN(buf);

		/* for cut only, delete the selection afterwards */
		if (mode == UI_TEXTEDIT_CUT) {
			if ((but->selection_end - but->selection_start) > 0) {
				changed = ui_textedit_delete_selection(but, text_edit);
			}
		}
	}

	return changed;
}

ROSE_STATIC void ui_textedit_begin(rContext *C, uiBut *but, uiHandleButtonData *data) {
	TextEdit &text_edit = data->text_edit;
	wmWindow *win = data->window;
	const bool is_num_but = false; // FIX ME!
	bool no_zero_strip = false;

	MEM_SAFE_FREE(text_edit.edit_string);

	/* retrieve string */
	text_edit.max_string_size = ui_but_string_get_maxncpy(but);
	if (text_edit.max_string_size != 0) {
		text_edit.edit_string = (char *)MEM_callocN(text_edit.max_string_size, "textedit str");
		/* We do not want to truncate precision to default here, it's nice to show value,
		 * not to edit it - way too much precision is lost then. */
		ui_but_string_get_ex(but, text_edit.edit_string, text_edit.max_string_size, 6, true, &no_zero_strip);
	}
	else {
		text_edit.is_str_dynamic = true;
		text_edit.edit_string = ui_but_string_get_dynamic(but, &text_edit.max_string_size);
	}

	if (ui_but_is_float(but) && !ui_but_is_unit(but) && !no_zero_strip) {
		LIB_str_rstrip_float_zero(text_edit.edit_string, '\0');
	}

	if (is_num_but) {
		ROSE_assert(text_edit.is_str_dynamic == false);
		ROSE_assert_unreachable(); // FIX ME!
	}

	/* won't change from now on */
	const size_t len = LIB_strlen(text_edit.edit_string);

	text_edit.original_string = LIB_strndupN(text_edit.edit_string, len);
	text_edit.sel_pos_init = 0;

	/* set cursor pos to the end of the text */
	but->editstr = text_edit.edit_string;
	but->position = len;
	if (but->flag_ex & UI_FLAG_ACTIVATE_ON_INIT_NO_SELECT) {
		but->selection_start = len;
	}
	else {
		but->selection_start = 0;
	}
	but->selection_end = len;

	/* Initialize undo history tracking. */
	text_edit.undo_stack_text = ui_textedit_undo_stack_create();
	ui_textedit_undo_push(text_edit.undo_stack_text, but->editstr, but->position);

	/* reset alert flag (avoid confusion, will refresh on exit) */
	but->flag &= ~UI_REDALERT;

	ui_but_update(but, false);
}

ROSE_STATIC void ui_textedit_end(rContext *C, uiBut *but, uiHandleButtonData *data) {
	TextEdit &text_edit = data->text_edit;
	wmWindow *win = data->window;

	if (but) {
		// LIB_str_utf8_invalid_strip(but->editstr, strlen(but->editstr));

		but->editstr = NULL;
		but->position = -1;
	}

	/* Free text undo history text blocks. */
	ui_textedit_undo_stack_destroy(text_edit.undo_stack_text);
	text_edit.undo_stack_text = NULL;
}

ROSE_STATIC void ui_textedit_next_but(uiBlock *block, uiBut *actbut, uiHandleButtonData *data) {
	/* Label and round-box can overlap real buttons (backdrops...). */
	if (ELEM(actbut->type, UI_BTYPE_LABEL, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE)) {
		return;
	}

	for (uiBut *but = actbut->next; but; but = but->next) {
		if (ui_but_is_editable_as_text(but)) {
			if (!(but->flag & (UI_DISABLED | UI_HIDDEN))) {
				data->post_button = but;
				data->post_type = BUTTON_ACTIVATE_TEXT_EDITING;
				return;
			}
		}
	}

	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		if (but == actbut) {
			break;
		}
		if (ui_but_is_editable_as_text(but)) {
			if (!(but->flag & (UI_DISABLED | UI_HIDDEN))) {
				data->post_button = but;
				data->post_type = BUTTON_ACTIVATE_TEXT_EDITING;
				return;
			}
		}
	}
}

ROSE_STATIC void ui_textedit_prev_but(uiBlock *block, uiBut *actbut, uiHandleButtonData *data) {
	/* Label and round-box can overlap real buttons (backdrops...). */
	if (ELEM(actbut->type, UI_BTYPE_LABEL, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE)) {
		return;
	}

	for (uiBut *but = actbut->prev; but; but = but->prev) {
		if (ui_but_is_editable_as_text(but)) {
			if (!(but->flag & (UI_DISABLED | UI_HIDDEN))) {
				data->post_button = but;
				data->post_type = BUTTON_ACTIVATE_TEXT_EDITING;
				return;
			}
		}
	}

	LISTBASE_FOREACH_BACKWARD(uiBut *, but, &block->buttons) {
		if (but == actbut) {
			break;
		}
		if (ui_but_is_editable_as_text(but)) {
			if (!(but->flag & (UI_DISABLED | UI_HIDDEN))) {
				data->post_button = but;
				data->post_type = BUTTON_ACTIVATE_TEXT_EDITING;
				return;
			}
		}
	}
}

/**
 * Return the jump type used for cursor motion & back-space/delete actions.
 */
ROSE_STATIC eStrCursorJumpType ui_textedit_jump_type_from_event(const wmEvent *event) {
#if defined(__APPLE__)
	if (event->modifier & KM_OSKEY) {
		return STRCUR_JUMP_ALL;
	}
	if (event->modifier & KM_ALT) {
		return STRCUR_JUMP_DELIM;
	}
#else
	if (event->modifier & KM_CTRL) {
		return STRCUR_JUMP_DELIM;
	}
#endif
	return STRCUR_JUMP_NONE;
}

ROSE_STATIC int ui_do_but_textedit(rContext *C, uiBlock *block, uiBut *but, uiHandleButtonData *data, const wmEvent *event) {
	TextEdit &text_edit = data->text_edit;
	int retval = WM_UI_HANDLER_CONTINUE;
	bool changed = false, inbox = false, update = false, skip_undo_push = false;

	switch (event->type) {
		case MOUSEMOVE:
		case MOUSEPAN:
			break;
		case RIGHTMOUSE:
		case EVT_ESCKEY:
			/* Don't consume cancel events (would usually end text editing), let menu code handle it. */
			if (data->is_semi_modal) {
				break;
			}
			if (event->value == KM_PRESS) {
				data->cancel = true;
				data->escapecancel = true;
				button_activate_state(C, but, BUTTON_STATE_EXIT);
				retval = WM_UI_HANDLER_BREAK;
			}
			break;
		case LEFTMOUSE: {
			const bool had_selection = but->selection_start != but->selection_end;

			bool is_press_in_button = false;
			if (ELEM(event->value, KM_PRESS, KM_DBL_CLICK)) {
				float mx = event->mouse_xy[0];
				float my = event->mouse_xy[1];
				ui_window_to_block_fl(data->region, block, &mx, &my);

				if (ui_but_contains_pt(but, mx, my)) {
					is_press_in_button = true;
				}
			}

			/* for double click: we do a press again for when you first click on button
			 * (selects all text, no cursor pos) */
			if (ELEM(event->value, KM_PRESS, KM_DBL_CLICK)) {
				if (is_press_in_button) {
					ui_textedit_set_cursor_pos(but, data->region, event->mouse_xy[0]);
					but->selection_start = but->selection_end = but->position;
					text_edit.sel_pos_init = but->position;

					button_activate_state(C, but, BUTTON_STATE_TEXT_SELECTING);
					retval = WM_UI_HANDLER_BREAK;
				}
				else if (inbox == false && !data->is_semi_modal) {
					button_activate_state(C, but, BUTTON_STATE_EXIT);
					retval = WM_UI_HANDLER_BREAK;
				}
			}

			/* only select a word in button if there was no selection before */
			if (event->value == KM_DBL_CLICK && had_selection == false) {
				if (is_press_in_button) {
					const int str_len = strlen(text_edit.edit_string);
					/* This may not be necessary, additional check to ensure `pos` is never out of range,
					 * since negative values aren't acceptable, see: #113154. */
					CLAMP(but->position, 0, str_len);

					int selsta, selend;
					LIB_str_cursor_step_bounds_utf8(text_edit.edit_string, str_len, but->position, &selsta, &selend);
					but->position = short(selend);
					but->selection_start = short(selsta);
					but->selection_end = short(selend);
					/* Anchor selection to the left side unless the last word. */
					text_edit.sel_pos_init = ((selend == str_len) && (selsta != 0)) ? selend : selsta;
					retval = WM_UI_HANDLER_BREAK;
					changed = true;
				}
			}
			else if (inbox && !data->is_semi_modal) {
				/* if we allow activation on key press,
				 * it gives problems launching operators #35713. */
				if (event->value == KM_RELEASE) {
					button_activate_state(C, but, BUTTON_STATE_EXIT);
					retval = WM_UI_HANDLER_BREAK;
				}
			}
			break;
		}
		default: {
			break;
		}
	}

	if (event->value == KM_PRESS) {
		switch (event->type) {
			case EVT_VKEY:
			case EVT_XKEY:
			case EVT_CKEY:
#if defined(__APPLE__)
				if (ELEM(event->modifier, KM_OSKEY, KM_CTRL))
#else
				if (event->modifier == KM_CTRL)
#endif
				{
					if (event->type == EVT_VKEY) {
						changed = ui_textedit_copypaste(C, but, text_edit, UI_TEXTEDIT_PASTE);
					}
					else if (event->type == EVT_CKEY) {
						changed = ui_textedit_copypaste(C, but, text_edit, UI_TEXTEDIT_COPY);
					}
					else if (event->type == EVT_XKEY) {
						changed = ui_textedit_copypaste(C, but, text_edit, UI_TEXTEDIT_CUT);
					}

					retval = WM_UI_HANDLER_BREAK;
				}
				break;
			case EVT_RIGHTARROWKEY:
			case EVT_LEFTARROWKEY: {
				const eStrCursorJumpDirection direction = (event->type == EVT_RIGHTARROWKEY) ? STRCUR_DIR_NEXT : STRCUR_DIR_PREV;
				const eStrCursorJumpType jump = ui_textedit_jump_type_from_event(event);
				ui_textedit_move(but, text_edit, direction, event->modifier & KM_SHIFT, jump);
				retval = WM_UI_HANDLER_BREAK;
				break;
			}
			case WHEELDOWNMOUSE:
			case EVT_DOWNARROWKEY:
				if (event->type == WHEELDOWNMOUSE) {
					break;
				}
			case EVT_ENDKEY:
				ui_textedit_move(but, text_edit, STRCUR_DIR_NEXT, event->modifier & KM_SHIFT, STRCUR_JUMP_ALL);
				retval = WM_UI_HANDLER_BREAK;
				break;
			case WHEELUPMOUSE:
			case EVT_UPARROWKEY:
				if (event->type == WHEELUPMOUSE) {
					break;
				}
			case EVT_HOMEKEY:
				ui_textedit_move(but, text_edit, STRCUR_DIR_PREV, event->modifier & KM_SHIFT, STRCUR_JUMP_ALL);
				retval = WM_UI_HANDLER_BREAK;
				break;
			case EVT_PADENTER:
			case EVT_RETKEY:
				button_activate_state(C, but, BUTTON_STATE_EXIT);
				retval = WM_UI_HANDLER_BREAK;
				break;
			case EVT_DELKEY:
			case EVT_BACKSPACEKEY: {
				const eStrCursorJumpDirection direction = (event->type == EVT_DELKEY) ? STRCUR_DIR_NEXT : STRCUR_DIR_PREV;
				const eStrCursorJumpType jump = ui_textedit_jump_type_from_event(event);
				changed = ui_textedit_delete(but, text_edit, direction, jump);
				retval = WM_UI_HANDLER_BREAK;
				break;
			}

			case EVT_AKEY:
				/* Ctrl-A: Select all. */
#if defined(__APPLE__)
				/* OSX uses Command-A system-wide, so add it. */
				if (ELEM(event->modifier, KM_OSKEY, KM_CTRL))
#else
				if (event->modifier == KM_CTRL)
#endif
				{
					ui_textedit_move(but, text_edit, STRCUR_DIR_PREV, false, STRCUR_JUMP_ALL);
					ui_textedit_move(but, text_edit, STRCUR_DIR_NEXT, true, STRCUR_JUMP_ALL);
					retval = WM_UI_HANDLER_BREAK;
				}
				break;

			case EVT_TABKEY:
				if ((event->modifier & ~KM_SHIFT) == 0) {
					/* Use standard keys for cycling through buttons Tab, Shift-Tab to reverse. */
					if (event->modifier & KM_SHIFT) {
						ui_textedit_prev_but(block, but, data);
					}
					else {
						ui_textedit_next_but(block, but, data);
					}
					button_activate_state(C, but, BUTTON_STATE_EXIT);
				}
				retval = WM_UI_HANDLER_BREAK;
				break;
			case EVT_ZKEY: {
				/* Ctrl-Z or Ctrl-Shift-Z: Undo/Redo (allowing for OS-Key on Apple). */

				const bool is_redo = (event->modifier & KM_SHIFT);
				if (((event->modifier & KM_CTRL) && ((event->modifier & (KM_ALT | KM_OSKEY)) == 0))) {
					int undo_pos;
					const char *undo_str = ui_textedit_undo(text_edit.undo_stack_text, is_redo ? 1 : -1, &undo_pos);
					if (undo_str != nullptr) {
						ui_textedit_string_set(but, text_edit, undo_str);

						/* Set the cursor & clear selection. */
						but->position = undo_pos;
						but->selection_start = but->position;
						but->selection_end = but->position;
						changed = true;
					}
					retval = WM_UI_HANDLER_BREAK;
					skip_undo_push = true;
				}
				break;
			}
			default: {
				break;
			}
		}

		if ((event->input[0]) && (retval == WM_UI_HANDLER_CONTINUE)) {
			char utf8_buf_override[2] = {'\0', '\0'};
			const char *utf8_buf = event->input;

			if (utf8_buf[0]) {
				const int utf8_buf_len = LIB_str_utf8_size_or_error(utf8_buf);
				ROSE_assert(utf8_buf_len != -1);
				changed = ui_textedit_insert_buf(but, text_edit, utf8_buf, utf8_buf_len);
			}

			retval = WM_UI_HANDLER_BREAK;
		}
		/* textbutton with this flag: do live update (e.g. for search buttons) */
		if (but->flag & UI_TEXTEDIT_UPDATE) {
			update = true;
		}
	}

	if (changed) {
		/* The undo stack may be nullptr if an event exits editing. */
		if ((skip_undo_push == false) && (text_edit.undo_stack_text != nullptr)) {
			ui_textedit_undo_push(text_edit.undo_stack_text, text_edit.edit_string, but->position);
		}

		/* only do live update when but flag request it (UI_TEXTEDIT_UPDATE). */
		if (update && data->interactive) {
			ui_apply_but(C, block, but, data, true);
		}
		else {
			ui_but_update(but, true);
		}
	}

	if (changed || (retval == WM_UI_HANDLER_BREAK)) {
		ED_region_tag_redraw(data->region);
	}

	/* Swallow all events unless semi-modal handling is requested. */
	return data->is_semi_modal ? retval : WM_UI_HANDLER_BREAK;
}

ROSE_STATIC int ui_do_but_textedit_select(rContext *C, uiBlock *block, uiBut *but, uiHandleButtonData *data, const wmEvent *event) {
	int retval = WM_UI_HANDLER_CONTINUE;

	switch (event->type) {
		case MOUSEMOVE: {
			float mx = event->mouse_xy[0];
			float my = event->mouse_xy[1];
			ui_window_to_block_fl(data->region, block, &mx, &my);
			ui_textedit_set_cursor_select(but, data, event->mouse_xy[0]);
			retval = WM_UI_HANDLER_BREAK;
			break;
		}
		case LEFTMOUSE:
			if (event->value == KM_RELEASE) {
				button_activate_state(C, but, BUTTON_STATE_TEXT_EDITING);
			}
			retval = WM_UI_HANDLER_BREAK;
			break;
		default: {
			break;
		}
	}

	if (retval == WM_UI_HANDLER_BREAK) {
		ui_but_update(but, false);
		ED_region_tag_redraw(data->region);
	}

	return retval;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button Drag
 * \{ */

ROSE_STATIC bool ui_but_drag_init(rContext *C, uiBut *but, uiHandleButtonData *data, const wmEvent *event) {
	return false;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Events for Various Button Types
 * \{ */

ROSE_STATIC int ui_do_but_BUT(rContext *C, uiBut *but, uiHandleButtonData *data, const wmEvent *event) {
	if (data->state == BUTTON_STATE_HIGHLIGHT) {
		if (event->type == LEFTMOUSE && event->value == KM_PRESS) {
			button_activate_state(C, but, BUTTON_STATE_WAIT_RELEASE);
			return WM_UI_HANDLER_BREAK;
		}
		if (event->type == LEFTMOUSE && event->value == KM_RELEASE && but->block->handle) {
			/* regular buttons will be 'UI_SELECT', menu items 'UI_HOVER' */
			if (!(but->flag & (UI_SELECT | UI_HOVER))) {
				data->cancel = true;
			}
			button_activate_state(C, but, BUTTON_STATE_EXIT);
			return WM_UI_HANDLER_BREAK;
		}
		if (ELEM(event->type, EVT_PADENTER, EVT_RETKEY) && event->value == KM_PRESS) {
			button_activate_state(C, but, BUTTON_STATE_EXIT);
			return WM_UI_HANDLER_BREAK;
		}
	}
	else if (data->state == BUTTON_STATE_WAIT_RELEASE) {
		if (event->type == LEFTMOUSE && event->value == KM_RELEASE) {
			if (!(but->flag & UI_SELECT)) {
				data->cancel = true;
			}
			button_activate_state(C, but, BUTTON_STATE_EXIT);
			return WM_UI_HANDLER_BREAK;
		}
	}

	return WM_UI_HANDLER_CONTINUE;
}

/**
 * Increment or decrement an integer value within
 * the text of a button while hovering over it.
 */
ROSE_STATIC int ui_do_but_text_value_cycle(rContext *C, uiBut *but, uiHandleButtonData *data, const int inc_value) {
	/* The allocated string only increases in length by 1,
	 * only support incrementing by one. */
	ROSE_assert(ELEM(inc_value, -1, 1));

	if (data->state != BUTTON_STATE_HIGHLIGHT) {
		/* This function assumes the mouse is only hovering over the input. */
		return WM_UI_HANDLER_CONTINUE;
	}

	/* Retrieve the string. */
	char *but_string;
	int str_maxncpy = ui_but_string_get_maxncpy(but);
	bool no_zero_strip = false;
	if (str_maxncpy != 0) {
		but_string = (char *)MEM_callocN(str_maxncpy, __func__);
		ui_but_string_get_ex(but, but_string, str_maxncpy, 6, true, &no_zero_strip);
	}
	else {
		but_string = ui_but_string_get_dynamic(but, &str_maxncpy);
	}

	if (but_string[0] == '\0') {
		/* Don't append a number to an empty string. */
		MEM_freeN(but_string);
		return WM_UI_HANDLER_CONTINUE;
	}

	/* More space needed for an added digit. */
	str_maxncpy += 1;
	char *head = (char *)MEM_callocN(str_maxncpy, __func__);
	char *tail = (char *)MEM_callocN(str_maxncpy, __func__);
	ushort digits;

	/* Decode the string, parsing head, digits, tail. */
	int num = LIB_path_sequence_decode(but_string, head, str_maxncpy, tail, str_maxncpy, &digits);
	MEM_freeN(but_string);
	if (num == 0 && digits == 0) {
		LIB_str_rstrip_digits(head);
	}

	/* Increase or decrease the value. */
	num += inc_value;

	/* Encode the new string with the changed value. */
	char *string = (char *)MEM_callocN(str_maxncpy, __func__);
	LIB_path_sequence_encode(string, str_maxncpy, head, tail, digits, num);

	/* Save this new string to the button. */
	button_set_string_interactive(C, but, string);

	/* Free the strings. */
	MEM_freeN(string);
	MEM_freeN(head);
	MEM_freeN(tail);

	return WM_UI_HANDLER_BREAK;
}

ROSE_STATIC int ui_do_but_TEXT(rContext *C, uiBlock *block, uiBut *but, uiHandleButtonData *data, const wmEvent *event) {
	if (data->state == BUTTON_STATE_HIGHLIGHT) {
		if (ELEM(event->type, LEFTMOUSE, EVT_BUT_OPEN, EVT_PADENTER, EVT_RETKEY) && event->value == KM_PRESS) {
			if (ELEM(but->emboss, UI_EMBOSS_NONE, UI_EMBOSS_NONE_OR_STATUS) && (event->modifier != KM_CTRL)) {
				/* Pass. */
			}
			else {
				button_activate_state(C, but, BUTTON_STATE_TEXT_EDITING);
				return WM_UI_HANDLER_BREAK;
			}
		}
		else if (ELEM(event->type, WHEELUPMOUSE, WHEELDOWNMOUSE) && (event->modifier & KM_CTRL)) {
			const int inc_value = (event->type == WHEELUPMOUSE) ? 1 : -1;
			return ui_do_but_text_value_cycle(C, but, data, inc_value);
		}
	}
	else if (data->state == BUTTON_STATE_TEXT_EDITING) {
		return ui_do_but_textedit(C, block, but, data, event);
	}
	else if (data->state == BUTTON_STATE_TEXT_SELECTING) {
		return ui_do_but_textedit_select(C, block, but, data, event);
	}

	return WM_UI_HANDLER_CONTINUE;
}

ROSE_STATIC int ui_do_but_EXIT(rContext *C, uiBut *but, uiHandleButtonData *data, const wmEvent *event) {
	if (data->state == BUTTON_STATE_HIGHLIGHT) {
		/* First handle click on icon-drag type button. */
		if ((event->type == LEFTMOUSE) && (event->value == KM_PRESS) && ui_but_drag_is_draggable(but)) {
			if (ui_but_contains_px_icon(but, data->region, event)) {
				/* tell the button to wait and keep checking further events to
				 * see if it should start dragging */
				button_activate_state(C, but, BUTTON_STATE_WAIT_DRAG);
				data->dragstartx = event->mouse_xy[0];
				data->dragstarty = event->mouse_xy[1];
				return WM_UI_HANDLER_CONTINUE;
			}
		}

		if (ELEM(event->type, LEFTMOUSE, EVT_PADENTER, EVT_RETKEY) && event->value == KM_PRESS) {
			int ret = WM_UI_HANDLER_BREAK;
			if (ui_but_drag_is_draggable(but) && ui_but_contains_px_icon(but, data->region, event)) {
				ret = WM_UI_HANDLER_CONTINUE;
			}
			button_activate_state(C, but, BUTTON_STATE_EXIT);
			return ret;
		}
	}
	else if (data->state == BUTTON_STATE_WAIT_DRAG) {
		/* this function also ends state */
		if (ui_but_drag_init(C, but, data, event)) {
			return WM_UI_HANDLER_BREAK;
		}

		/* If the mouse has been pressed and released, getting to
		 * this point without triggering a drag, then clear the
		 * drag state for this button and continue to pass on the event */
		if (event->type == LEFTMOUSE && event->value == KM_RELEASE) {
			button_activate_state(C, but, BUTTON_STATE_EXIT);
			return WM_UI_HANDLER_CONTINUE;
		}

		/* while waiting for a drag to be triggered, always block
		 * other events from getting handled */
		return WM_UI_HANDLER_BREAK;
	}

	return WM_UI_HANDLER_CONTINUE;
}

ROSE_STATIC int ui_do_but_BLOCK(rContext *C, uiBut *but, uiHandleButtonData *data, const wmEvent *event) {
	if (data->state == BUTTON_STATE_HIGHLIGHT) {
		/* First handle click on icon-drag type button. */
		if (event->type == LEFTMOUSE && ui_but_drag_is_draggable(but) && event->value == KM_PRESS) {
			if (ui_but_contains_px_icon(but, data->region, event)) {
				button_activate_state(C, but, BUTTON_STATE_WAIT_DRAG);
				data->dragstartx = event->mouse_xy[0];
				data->dragstarty = event->mouse_xy[1];
				return WM_UI_HANDLER_BREAK;
			}
		}
		/* regular open menu */
		if (ELEM(event->type, LEFTMOUSE, EVT_PADENTER, EVT_RETKEY) && event->value == KM_PRESS) {
			button_activate_state(C, but, BUTTON_STATE_MENU_OPEN);
			return WM_UI_HANDLER_BREAK;
		}
	}
	else if (data->state == BUTTON_STATE_WAIT_DRAG) {
		/* this function also ends state */
		if (ui_but_drag_init(C, but, data, event)) {
			return WM_UI_HANDLER_BREAK;
		}

		/* outside icon quit, not needed if drag activated */
		if (!ui_but_contains_px_icon(but, data->region, event)) {
			button_activate_state(C, but, BUTTON_STATE_EXIT);
			data->cancel = true;
			return WM_UI_HANDLER_BREAK;
		}

		if (event->type == LEFTMOUSE && event->value == KM_RELEASE) {
			button_activate_state(C, but, BUTTON_STATE_MENU_OPEN);
			return WM_UI_HANDLER_BREAK;
		}
	}

	return WM_UI_HANDLER_CONTINUE;
}

ROSE_STATIC int ui_do_button(rContext *C, uiBlock *block, uiBut *but, const wmEvent *event) {
	uiHandleButtonData *data = but->active;
	int retval = WM_UI_HANDLER_CONTINUE;

	const bool is_disabled = but->flag & UI_DISABLED || data->disable_force;

	/* If `but->pointype` is set, `but->poin` should be too. */
	ROSE_assert(!bool(but->pointype) || but->poin);

	if (data->state == BUTTON_STATE_HIGHLIGHT) {
		if (is_disabled) {
			return WM_UI_HANDLER_CONTINUE;
		}
	}

	if (but->flag & UI_DISABLED) {
		/**
		 * It's important to continue here instead of breaking since breaking causes the event to be
		 * considered "handled", preventing further click/drag events from being generated.
		 */
		return WM_UI_HANDLER_CONTINUE;
	}

	switch (but->type) {
		case UI_BTYPE_BUT:
			retval = ui_do_but_BUT(C, but, data, event);
			break;
		case UI_BTYPE_SCROLL:
			// retval = ui_do_but_SCROLL(C, block, but, data, event);
			break;
		case UI_BTYPE_NUM:
			// retval = ui_do_but_NUM(C, block, but, data, event);
			break;
		case UI_BTYPE_LABEL:
			retval = ui_do_but_EXIT(C, but, data, event);
			break;
		case UI_BTYPE_TEXT:
			retval = ui_do_but_TEXT(C, block, but, data, event);
			break;
		case UI_BTYPE_MENU:
		case UI_BTYPE_PULLDOWN:
			retval = ui_do_but_BLOCK(C, but, data, event);
			break;
		case UI_BTYPE_BUT_MENU:
			retval = ui_do_but_BUT(C, but, data, event);
			break;

		/* quiet warnings for unhandled types */
		case UI_BTYPE_SEPR:
		case UI_BTYPE_SEPR_LINE:
			break;
	}

	return retval;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Menu/Popup Begin/End (various popup types)
 * \{ */

uiBut *ui_context_find_active_but_ex(const ARegion *region) {
	uiBut *but_found = NULL;

	while (region) {
		/* Follow this exact priority (from highest to lowest priority):
		 * 1) Active-override button (#BUT_ACTIVE_OVERRIDE).
		 * 2) The real active button.
		 * 3) The previously active button (#BUT_LAST_ACTIVE).
		 */
		uiBut *active_but_override = NULL;
		uiBut *active_but_real = NULL;
		uiBut *active_but_last = NULL;

		/* find active button */
		LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
			LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
				if (but->flag & UI_ACTIVE_OVERRIDE) {
					active_but_override = but;
				}
				if (but->active) {
					active_but_real = but;
				}
				if (but->flag & UI_LAST_ACTIVE) {
					active_but_last = but;
				}
			}
		}

		uiBut *activebut = active_but_override;
		if (!activebut) {
			activebut = active_but_real;
		}
		if (!activebut) {
			activebut = active_but_last;
		}

		if (activebut) {
			uiHandleButtonData *data = activebut->active;

			but_found = activebut;

			/* Recurse into opened menu, like color-picker case. */
			if (data && data->menu && (region != data->menu->region)) {
				region = data->menu->region;
			}
			else {
				return but_found;
			}
		}
		else {
			/* no active button */
			return but_found;
		}
	}

	return but_found;
}

ROSE_STATIC void block_open_begin(rContext *C, uiBut *but, uiHandleButtonData *data) {
	uiBlockCreateFunc func = NULL;
	uiBlockHandleCreateFunc handlefunc = NULL;
	uiMenuCreateFunc menufunc = NULL;
	uiMenuCreateFunc popoverfunc = NULL;

	PanelType *popover_panel_type = NULL;
	void *arg = NULL;

	switch (but->type) {
		case UI_BTYPE_PULLDOWN: {
			if (but->menu_create_func) {
				menufunc = but->menu_create_func;
				arg = but->poin ? but->poin : but->argN;
			}
			else {
				func = but->block_create_func;
				arg = but->poin ? but->poin : but->argN;
			}
		} break;
		case UI_BTYPE_MENU: {
			ROSE_assert(but->menu_create_func);
			if (ui_but_menu_draw_as_popover(but)) {
				const char *idname = (const char *)but->argN;
				popover_panel_type = WM_panel_type_find(idname, false);
			}

			if (popover_panel_type) {
				popoverfunc = but->menu_create_func;
			}
			else {
				menufunc = but->menu_create_func;
				arg = but->poin ? but->poin : but->argN;
			}
		} break;
	}

	if (func || handlefunc) {
		data->menu = ui_popup_block_create(C, data->region, but, func, handlefunc, arg, NULL, false);
		if (but->block->handle) {
			data->menu->popup = but->block->handle->popup;
		}
	}
	else if (menufunc) {
		data->menu = ui_popup_menu_create(C, data->region, but, menufunc, arg);
		if (but->block->handle) {
			data->menu->popup = but->block->handle->popup;
		}
	}
	else if (popoverfunc) {
		// data->menu = popover_panel_create(C, data->region, but, popoverfunc, popover_panel_type);
		// if (but->block->handle) {
		// 	data->menu->popup = but->block->handle->popup;
		// }
		ROSE_assert_unreachable();
	}

	WM_event_add_mouse_move(data->window);
}

ROSE_STATIC void block_open_end(rContext *C, uiBut *but, uiHandleButtonData *data) {
	if (but) {
		but->editval = NULL;
		but->editvec = NULL;
	}

	if (data->menu) {
		ui_popup_block_free(C, data->menu);
		data->menu = NULL;
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button State Handling
 * \{ */

ROSE_STATIC bool ui_but_modal_state(eHandleButtonState state) {
	return ELEM(state, BUTTON_STATE_WAIT_RELEASE, BUTTON_STATE_WAIT_KEY_EVENT, BUTTON_STATE_NUM_EDITING, BUTTON_STATE_TEXT_EDITING, BUTTON_STATE_TEXT_SELECTING, BUTTON_STATE_MENU_OPEN);
}

ROSE_STATIC void button_activate_state(rContext *C, uiBut *but, eHandleButtonState state) {
	uiHandleButtonData *data = but->active;
	if (data->state == state) {
		return;
	}

	if (state == BUTTON_STATE_HIGHLIGHT) {
		but->flag &= ~UI_SELECT;

		// Handle auto open for menu buttons here!
	}
	else {
		but->flag |= UI_SELECT;
	}

	/* text editing */
	if (state == BUTTON_STATE_TEXT_EDITING && data->state != BUTTON_STATE_TEXT_SELECTING) {
		ui_textedit_begin(C, but, data);
	}
	else if (data->state == BUTTON_STATE_TEXT_EDITING && state != BUTTON_STATE_TEXT_SELECTING) {
		ui_textedit_end(C, but, data);
	}
	else if (data->state == BUTTON_STATE_TEXT_SELECTING && state != BUTTON_STATE_TEXT_EDITING) {
		ui_textedit_end(C, but, data);
	}

	/* number editing */
	if (state == BUTTON_STATE_NUM_EDITING) {
		// ui_numedit_begin(but, data);
	}
	else if (data->state == BUTTON_STATE_NUM_EDITING) {
		// ui_numedit_end(but, data);
	}

	/* menu open */
	if (state == BUTTON_STATE_MENU_OPEN) {
		block_open_begin(C, but, data);
	}
	else if (data->state == BUTTON_STATE_MENU_OPEN) {
		block_open_end(C, but, data);
	}

	/**
	 * Add a blocking ui handler at the window handler for blocking, modal states
	 * but not for popups, because we already have a window level handler.
	 */
	if (!(but->block->handle && but->block->handle->popup)) {
		if (ui_but_modal_state(state)) {
			if (!ui_but_modal_state(data->state)) {
				WM_event_add_ui_handler(C, &data->window->modalhandlers, ui_handler_region_menu, NULL, data, 0);
			}
		}
		else {
			if (ui_but_modal_state(data->state)) {
				/* true = postpone free */
				WM_event_remove_ui_handler(&data->window->modalhandlers, ui_handler_region_menu, NULL, data, true);
			}
		}
	}

	/* Wait for mouse-move to enable drag. */
	if (state == BUTTON_STATE_WAIT_DRAG) {
		but->flag &= ~UI_SELECT;
	}

	if (state == BUTTON_STATE_TEXT_EDITING) {
		// block_interaction_begin_ensure(C, but->block, data, true);
	}
	else if (state == BUTTON_STATE_EXIT) {
		if (data->state == BUTTON_STATE_NUM_EDITING) {
			/* This happens on pasting values for example. */
			// block_interaction_begin_ensure(C, but->block, data, true);
		}
	}

	data->state = state;

	if (state != BUTTON_STATE_EXIT) {
		if (state != BUTTON_STATE_HIGHLIGHT || (but->block->flag & UI_BLOCK_LOOP)) {
			ui_but_update(but, false);
		}
	}

	/* redraw */
	ED_region_tag_redraw_no_rebuild(data->region);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button State Interface
 * \{ */

int ui_but_menu_direction(const uiBut *but) {
	struct uiHandleButtonData *data = but->active;

	if (data && data->menu) {
		return data->menu->direction;
	}

	return 0;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button Activation Handling
 * \{ */

ROSE_STATIC void ui_handle_button_activate(rContext *C, ARegion *region, uiBut *but, eButtonActivateType type) {
	uiBut *oldbut = ui_region_find_active_but(region);
	if (oldbut) {
		uiHandleButtonData *data = oldbut->active;
		data->cancel = true;
		button_activate_exit(C, oldbut, data, false, false);
	}

	button_activate_init(C, region, but, type);
}

ROSE_STATIC void button_activate_init(rContext *C, ARegion *region, uiBut *but, eButtonActivateType type) {
	/* Don't activate semi-modal buttons the normal way, they have special activation handling. */
	if (but->semi_modal_state) {
		return;
	}
	/* Only ever one active button! */
	ROSE_assert(ui_region_find_active_but(region) == NULL);

	/* setup struct */
	uiHandleButtonData *data = static_cast<uiHandleButtonData *>(MEM_callocN(sizeof(uiHandleButtonData), __func__));
	data->manager = CTX_wm_manager(C);
	data->window = CTX_wm_window(C);
	data->area = CTX_wm_area(C);
	ROSE_assert(region != NULL);
	data->region = region;

#ifdef USE_CONT_MOUSE_CORRECT
	copy_v2_fl(data->ungrab_mval, FLT_MAX);
#endif

	data->state = BUTTON_STATE_INIT;

	/* Activate button. Sets the hover flag to enable button highlights, usually the button is
	 * initially activated because it's hovered. */
	but->flag |= UI_HOVER;
	but->active = data;

	if (type == BUTTON_ACTIVATE_OVER) {
		data->used_mouse = true;
	}
	button_activate_state(C, but, BUTTON_STATE_HIGHLIGHT);

	if (type == BUTTON_ACTIVATE_OPEN) {
		button_activate_state(C, but, BUTTON_STATE_MENU_OPEN);

		/* activate first button in submenu */
		if (data->menu && data->menu->region) {
			ARegion *subar = data->menu->region;
			uiBlock *subblock = static_cast<uiBlock *>(subar->uiblocks.first);
			uiBut *subbut;

			if (subblock) {
				subbut = ui_but_next_editable(static_cast<uiBut *>(subblock->buttons.first));

				if (subbut) {
					ui_handle_button_activate(C, subar, subbut, BUTTON_ACTIVATE);
				}
			}
		}
	}
	else if (type == BUTTON_ACTIVATE_TEXT_EDITING) {
		button_activate_state(C, but, BUTTON_STATE_TEXT_EDITING);
	}
	else if (type == BUTTON_ACTIVATE_APPLY) {
		button_activate_state(C, but, BUTTON_STATE_EXIT);
	}
}

ROSE_STATIC void button_activate_exit(rContext *C, uiBut *but, uiHandleButtonData *data, const bool mousemove, const bool onfree) {
	wmWindow *win = data->window;
	uiBlock *block = but->block;

	/* ensure we are in the exit state */
	if (data->state != BUTTON_STATE_EXIT) {
		button_activate_state(C, but, BUTTON_STATE_EXIT);
	}

	/* apply the button action or value */
	if (!onfree) {
		ui_apply_but(C, block, but, data, false);
	}

	/* if this button is in a menu, this will set the button return
	 * value to the button value and the menu return value to ok, the
	 * menu return value will be picked up and the menu will close */
	if (block->handle && !(block->flag & UI_BLOCK_KEEP_OPEN)) {
		if (!data->cancel || data->escapecancel) {
			uiPopupBlockHandle *menu;

			menu = block->handle;
			menu->butretval = data->retval;
			menu->menuretval = (data->cancel) ? RETURN_CANCEL : RETURN_OK;
		}
	}

	if (!onfree && !data->cancel) {
		/* autokey & undo push */
		// ui_apply_but_undo(but);
		// ui_apply_but_autokey(C, but);

		/* popup menu memory */
		if (block->flag & UI_BLOCK_POPUP_MEMORY) {
			ui_popup_menu_memory_set(block, but);
		}
	}

	/* Disable tool-tips until mouse-move + last active flag. */
	LISTBASE_FOREACH(uiBlock *, block_iter, &data->region->uiblocks) {
		LISTBASE_FOREACH(uiBut *, but_iter, &block_iter->buttons) {
			but_iter->flag &= ~UI_LAST_ACTIVE;
		}
	}

	/* clean up */
	if (data->text_edit.edit_string) {
	 	MEM_freeN(data->text_edit.edit_string);
	}
	if (data->text_edit.original_string) {
	 	MEM_freeN(data->text_edit.original_string);
	}

	/* redraw and refresh (for popups) */
	ED_region_tag_redraw_no_rebuild(data->region);

	if ((but->flag & UI_DRAG_MULTI) == 0) {
		
	}

	ROSE_assert(!but->semi_modal_state || but->semi_modal_state == but->active);
	but->semi_modal_state = NULL;
	/* clean up button */
	MEM_SAFE_FREE(but->active);

	but->flag &= ~(UI_HOVER | UI_SELECT);
	but->flag |= UI_LAST_ACTIVE;
	if (!onfree) {
		ui_but_update(but, false);
	}

	/* Adds empty mouse-move in queue for re-initialize handler, in case mouse is
	 * still over a button. We cannot just check for this ourselves because
	 * at this point the mouse may be over a button in another region. */
	if (mousemove) {
		WM_event_add_mouse_move(CTX_wm_window(C));
	}
}

void ui_but_active_free(rContext *C, uiBut *but) {
	if (but->active) {
		uiHandleButtonData *data = but->active;
		data->cancel = true;
		button_activate_exit(C, but, data, false, true);
	}
}

ROSE_STATIC uiBut *ui_but_find_open_event(ARegion *region, const wmEvent *event) {
	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
			if (but == event->customdata) {
				return but;
			}
		}
	}
	return NULL;
}

ROSE_STATIC int ui_handle_button_over(rContext *C, const wmEvent *event, ARegion *region) {
	if (event->type == MOUSEMOVE) {
		uiBut *but = ui_but_find_mouse_over_ex(region, event->mouse_xy);
		if (but) {
			button_activate_init(C, region, but, BUTTON_ACTIVATE_OVER);
		}
	}
	else if (event->type == EVT_BUT_OPEN) {
		uiBut *but = ui_but_find_open_event(region, event);
		if (but) {
			button_activate_init(C, region, but, BUTTON_ACTIVATE_OVER);
			ui_do_button(C, but->block, but, event);
		}
	}

	return WM_UI_HANDLER_CONTINUE;
}

void button_activate_event(rContext *C, ARegion *region, uiBut *but) {
	wmWindow *window = CTX_wm_window(C);

	button_activate_init(C, region, but, BUTTON_ACTIVATE_OVER);

	wmEvent event;
	memcpy(&event, window->event_state, sizeof(wmEvent));
	event.type = EVT_BUT_OPEN;
	event.value = KM_PRESS;
	event.flag = 0;
	event.customdata = but;

	ui_do_button(C, but->block, but, &event);
}

/**
 * Calls \a fn with \a but activated for semi-modal handling.
 *
 * Button handling code requires the button to be active, but at the same time only one active
 * button per region is supported. So if there's a different active button already, it needs to be
 * deactivated temporarily (by unsetting its #Button.active member and restoring it when done).
 *
 * During the \fn call, the passed \a but will appear to be the active button of the region, i.e.
 * #region_find_active_but() will return \a but.
 */
ROSE_STATIC void with_but_active_as_semi_modal(rContext *C, ARegion *region, uiBut *but, rose::FunctionRef<void()> fn) {
	ROSE_assert(but->active == NULL);

	uiBut *prev_active_but = ui_region_find_active_but(region);
	uiHandleButtonData *prev_active_data = prev_active_but ? prev_active_but->active : NULL;
	if (prev_active_but) {
		prev_active_but->active = NULL;
	}

	/* Enforce the button to actually be active, using #Button.semi_modal_state to store its handling
	 * state. */
	if (!but->semi_modal_state) {
		button_activate_event(C, region, but);
		but->semi_modal_state = but->active;
		but->semi_modal_state->is_semi_modal = true;
	}

	/* Activate the button using the previously created/stored semi-modal state. */
	but->active = but->semi_modal_state;
	fn();
	but->active = NULL;

	if (prev_active_but) {
		prev_active_but->active = prev_active_data;
	}
}

/**
 * Calls \a fn for all buttons that are either already semi-modal active or should be made to be
 * because the #BUT2_FORCE_SEMI_MODAL_ACTIVE flag is set. During the \a fn call, the button will
 * appear to be the active button, i.e. #region_find_active_but() will return this button.
 */
ROSE_STATIC void foreach_semi_modal_but_as_active(rContext *C, ARegion *region, rose::FunctionRef<void(uiBut *semi_modal_but)> fn) {
	/* Might want to have some way to define which order these should be handled in - if there's
	 * every actually a use-case for multiple semi-active buttons at the same time. */

	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
			if ((but->flag_ex & UI_FLAG_FORCE_SEMI_MODAL_ACTIVE) || but->semi_modal_state) {
				with_but_active_as_semi_modal(C, region, but, [&]() { fn(but); });
			}
		}
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Menu Scroll
 * \{ */

ROSE_STATIC void ui_mouse_motion_keynav_init(uiKeyNavLock *keynav, const wmEvent *event) {
	keynav->is_keynav = true;
	copy_v2_v2_int(keynav->event_xy, event->mouse_xy);
}

ROSE_STATIC bool ui_mouse_motion_keynav_test(uiKeyNavLock *keynav, const wmEvent *event) {
	if (keynav->is_keynav && (len_v2v2_int(keynav->event_xy, event->mouse_xy) > 8)) {
		keynav->is_keynav = false;
	}

	return keynav->is_keynav;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Menu Scroll
 * \{ */

ROSE_STATIC char ui_menu_scroll_test(uiBlock *block, int my) {
	if (block->flag & (UI_BLOCK_CLIPTOP | UI_BLOCK_CLIPBOTTOM)) {
		if (block->flag & UI_BLOCK_CLIPTOP) {
			if (my > block->rect.ymax - UI_MENU_SCROLL_MOUSE) {
				return 't';
			}
		}
		if (block->flag & UI_BLOCK_CLIPBOTTOM) {
			if (my < block->rect.ymin + UI_MENU_SCROLL_MOUSE) {
				return 'b';
			}
		}
	}
	return 0;
}

static void ui_menu_scroll_apply_offset_y(ARegion *region, uiBlock *block, float dy) {
	ROSE_assert(dy != 0.0f);

	const int scroll_pad = ui_block_is_menu(block) ? UI_MENU_SCROLL_PAD : UI_UNIT_Y * 0.5f;

	if (dy < 0.0f) {
		/* Stop at top item, extra 0.5 UI_UNIT_Y makes it snap nicer. */
		float ymax = -FLT_MAX;
		LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
			ymax = ROSE_MAX(ymax, bt->rect.ymax);
		}
		if (ymax + dy - UI_UNIT_Y * 0.5f < block->rect.ymax - scroll_pad) {
			dy = block->rect.ymax - ymax - scroll_pad;
		}
	}
	else {
		/* Stop at bottom item, extra 0.5 UI_UNIT_Y makes it snap nicer. */
		float ymin = FLT_MAX;
		LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
			ymin = ROSE_MIN(ymin, bt->rect.ymin);
		}
		if (ymin + dy + UI_UNIT_Y * 0.5f > block->rect.ymin + scroll_pad) {
			dy = block->rect.ymin - ymin + scroll_pad;
		}
	}

	/* remember scroll offset for refreshes */
	// block->handle->scrolloffset += dy;
	/* Apply popup scroll delta to layout panels too. */
	// layout_panel_popup_scroll_apply(block->panel, dy);

	/* apply scroll offset */
	LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
		bt->rect.ymin += dy;
		bt->rect.ymax += dy;
	}

	ED_region_tag_redraw(region);
}

/** Scroll to activated button. */
static bool ui_menu_scroll_to_but(ARegion *region, uiBlock *block, uiBut *but_target) {
	float dy = 0.0;
	if (block->flag & UI_BLOCK_CLIPTOP) {
		if (but_target->rect.ymax > block->rect.ymax - UI_MENU_SCROLL_ARROW) {
			dy = block->rect.ymax - but_target->rect.ymax - UI_MENU_SCROLL_ARROW;
		}
	}
	if (block->flag & UI_BLOCK_CLIPBOTTOM) {
		if (but_target->rect.ymin < block->rect.ymin + UI_MENU_SCROLL_ARROW) {
			dy = block->rect.ymin - but_target->rect.ymin + UI_MENU_SCROLL_ARROW;
		}
	}
	if (dy != 0.0f) {
		ui_menu_scroll_apply_offset_y(region, block, dy);
		return true;
	}
	return false;
}

/** Scroll to y location (in block space, see #window_to_block). */
static bool ui_menu_scroll_to_y(ARegion *region, uiBlock *block, int y) {
	const char test = ui_menu_scroll_test(block, y);
	float dy = 0.0f;
	if (test == 't') {
		dy = -UI_UNIT_Y; /* scroll to the top */
	}
	else if (test == 'b') {
		dy = UI_UNIT_Y; /* scroll to the bottom */
	}
	if (dy != 0.0f) {
		ui_menu_scroll_apply_offset_y(region, block, dy);
		return true;
	}
	return false;
}

static bool ui_menu_scroll_step(ARegion *region, uiBlock *block, const int scroll_dir) {
	int my;
	if (scroll_dir == 1) {
		if ((block->flag & UI_BLOCK_CLIPTOP) == 0) {
			return false;
		}
		my = block->rect.ymax + UI_UNIT_Y;
	}
	else if (scroll_dir == -1) {
		if ((block->flag & UI_BLOCK_CLIPBOTTOM) == 0) {
			return false;
		}
		my = block->rect.ymin - UI_UNIT_Y;
	}
	else {
		ROSE_assert(0);
		return false;
	}

	return ui_menu_scroll_to_y(region, block, my);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Event Handlers
 * \{ */

ROSE_STATIC int ui_handle_region_semi_modal_buttons(rContext *C, const wmEvent *event, ARegion *region);
ROSE_STATIC int ui_handle_menus_recursive(rContext *C, const wmEvent *event, uiPopupBlockHandle *menu, int level, const bool is_parent_inside, const bool is_parent_menu, const bool is_floating);
ROSE_STATIC int ui_handle_menu_event(rContext *C, const wmEvent *event, uiPopupBlockHandle *menu, int level, const bool is_parent_inside, const bool is_parent_menu, const bool is_floating);

ROSE_STATIC int ui_handle_button_event(rContext *C, const wmEvent *evt, uiBut *but) {
	int retval = WM_UI_HANDLER_CONTINUE;

	uiHandleButtonData *data = but->active;
	const eHandleButtonState state = data->state;

	uiBlock *block = but->block;
	ARegion *region = data->region;

	switch (data->state) {
		case BUTTON_STATE_HIGHLIGHT: {
			switch (evt->type) {
				case WINDEACTIVATE:
				case EVT_BUT_CANCEL: {
					data->cancel = true;
					button_activate_state(C, but, BUTTON_STATE_EXIT);
				} break;
				case MOUSEMOVE: {
					uiBut *but_other = ui_but_find_mouse_over_ex(region, evt->mouse_xy);
					bool exit = false;

					if (!ui_block_is_menu(block) && !ui_but_contains_px(but, region, evt->mouse_xy)) {
						exit = true;
					}
					else if (but_other && ui_but_is_editable(but_other) && (but_other != but)) {
						exit = true;
					}

					if (exit) {
						data->cancel = true;
						button_activate_state(C, but, BUTTON_STATE_EXIT);
					}

					/* Update extra icons states. */
					// ui_do_but_extra_operator_icons_mousemove(but, data, evt);

					break;
				}
				default:
					break;
			}

			/* handle button type specific events */
			retval = ui_do_button(C, block, but, evt);
		} break;
		case BUTTON_STATE_WAIT_RELEASE: {
			switch (evt->type) {
				case WINDEACTIVATE: {
					data->cancel = true;
					button_activate_state(C, but, BUTTON_STATE_EXIT);
				} break;
				case MOUSEMOVE: {
					/* deselect the button when moving the mouse away */
					/* also de-activate for buttons that only show highlights */
					if (ui_but_contains_px(but, region, evt->mouse_xy)) {
						if (!(but->flag & UI_SELECT)) {
							but->flag |= (UI_SELECT | UI_HOVER);
							data->cancel = false;
							ED_region_tag_redraw_no_rebuild(data->region);
						}
					}
					else {
						if (but->flag & UI_SELECT) {
							but->flag &= ~(UI_SELECT | UI_HOVER);
							data->cancel = true;
							ED_region_tag_redraw_no_rebuild(data->region);
						}
					}
				} break;
				default: {
					/* otherwise catch mouse release event */
					ui_do_button(C, block, but, evt);
				} break;
			}

			retval = WM_UI_HANDLER_BREAK;
		} break;
		case BUTTON_STATE_MENU_OPEN: {
			/* check for exit because of mouse-over another button */
			switch (evt->type) {
				case MOUSEMOVE: {
					if (data->menu && data->menu->region) {
						if (ui_region_contains_point_px(data->menu->region, evt->mouse_xy)) {
							break;
						}
					}

					uiBut *over = ui_but_find_mouse_over_ex(region, evt->mouse_xy);

					if (over && over->active != data) {
						data->cancel = true;
						button_activate_state(C, but, BUTTON_STATE_EXIT);
					}
					break;
				}
				case RIGHTMOUSE: {
					if (evt->value == KM_PRESS) {
						uiBut *over = ui_but_find_mouse_over_ex(region, evt->mouse_xy);
						if (over && over->active == data) {
							button_activate_state(C, over, BUTTON_STATE_HIGHLIGHT);
						}
					}
					break;
				}
				default: {
					break;
				}
			}

			ui_do_button(C, block, but, evt);
			retval = WM_UI_HANDLER_CONTINUE;
		} break;
		default: {
			retval = ui_do_button(C, block, but, evt);
		} break;
	}

	/* may have been re-allocated above (eyedropper for eg) */
	data = but->active;
	if (data && data->state == BUTTON_STATE_EXIT) {
		uiBut *post_but = data->post_button;
		const eButtonActivateType post_type = data->post_type;

		/* Reset the button value when empty text is typed. */
		if ((data->cancel == false) && (data->text_edit.edit_string != NULL) && (data->text_edit.edit_string[0] == '\0') && (but->rna_property && ELEM(RNA_property_type(but->rna_property), PROP_FLOAT, PROP_INT))) {
			MEM_SAFE_FREE(data->text_edit.edit_string);
			// ui_but_value_default(but, &data->value);
		}

		button_activate_exit(C, but, data, (post_but == NULL), false);

		/* for jumping to the next button with tab while text editing */
		if (post_but) {
			/* The post_but still has previous ranges (without the changes in active button considered),
			 * needs refreshing the ranges. */
			// ui_but_range_set_soft(post_but);
			// ui_but_range_set_hard(post_but);

			button_activate_init(C, region, post_but, post_type);
		}
		else if (!((evt->type == EVT_BUT_CANCEL) && (evt->value == 1))) {
			/* XXX issue is because WM_event_add_mousemove(wm) is a bad hack and not reliable,
			 * if that gets coded better this bypass can go away too.
			 *
			 * This is needed to make sure if a button was active,
			 * it stays active while the mouse is over it.
			 * This avoids adding mouse-moves, see: #33466. */
			if (ELEM(state, BUTTON_STATE_INIT, BUTTON_STATE_HIGHLIGHT, BUTTON_STATE_WAIT_DRAG)) {
				if (ui_but_find_mouse_over_ex(region, evt->mouse_xy) == but) {
					button_activate_init(C, region, but, BUTTON_ACTIVATE_OVER);
				}
			}
		}
	}

	return retval;
}

/* Return true if we should open another menu while one is already open. */
ROSE_STATIC bool ui_can_activate_other_menu(uiBut *but, uiBut *but_other, const wmEvent *event) {
	if (but == but_other || but_other->flag & UI_DISABLED) {
		return false;
	}

	if (!ELEM(but_other->type, UI_BTYPE_PULLDOWN, UI_BTYPE_MENU)) {
		return false;
	}

	if (!ELEM(but->type, UI_BTYPE_PULLDOWN, UI_BTYPE_MENU)) {
		return false;
	}

	uiHandleButtonData *data = but->active;
	if (!(data->menu->direction & (UI_DIR_DOWN | UI_DIR_UP))) {
		return true;
	}

	if (data->menu && data->menu->region && (LIB_rcti_size_x(&data->menu->region->winrct) > 600.0f)) {
		/* If the open menu is super wide then don't switch to any neighbors. */
		return false;
	}

	float safety = 4.0f;
	if (but_other->str[0]) {
		safety += 4.0f;
	}

	float left, right;
	if (but_other->rect.xmin < but->rect.xmin) {
		/* Right to Left. */
		if (but->rect.xmin - but_other->rect.xmax > 24.0f) {
			/* If they are far enough part just switch. */
			return true;
		}
		right = but->rect.xmax;
		left = but_other->rect.xmax;
		if (ELEM(but_other->type, UI_BTYPE_MENU)) {
			/* Skip the drop-down arrow on the right of it. */
			safety += 8.0f;
		}
		left -= safety;
	}
	else {
		/* Left to Right. */
		if (but_other->rect.xmin - but->rect.xmax > 24.0f) {
			/* If they are far enough part just switch. */
			return true;
		}
		left = but->rect.xmin;
		right = but_other->rect.xmin;
		if (but_other->icon && but_other->str[0]) {
			/* Skip the icon on the left of it. */
			safety += 16.0f;
		}
		right += safety;
	}

	return (event->mouse_local[0] < int(left) || event->mouse_local[0] > int(right));
}

static void ui_handle_button_return_submenu(rContext *C, const wmEvent *evt, uiBut *but) {
	uiHandleButtonData *data = but->active;
	uiPopupBlockHandle *menu = data->menu;

	/* copy over return values from the closing menu */
	if ((menu->menuretval & RETURN_OK) || (menu->menuretval & RETURN_UPDATE)) {
		if (but->type == UI_BTYPE_MENU) {
			data->value = menu->retval;
		}
	}

	if (menu->menuretval & RETURN_UPDATE) {
		ui_but_update(but, false);

		menu->menuretval = 0;
	}

	/* now change button state or exit, which will close the submenu */
	if ((menu->menuretval & RETURN_OK) || (menu->menuretval & RETURN_CANCEL)) {
		if (menu->menuretval != RETURN_OK) {
			data->cancel = true;
		}

		button_activate_exit(C, but, data, true, false);
	}
	else if (menu->menuretval & RETURN_OUT) {
		if (evt->type == MOUSEMOVE && ui_but_contains_px(but, data->region, evt->mouse_xy)) {
			button_activate_state(C, but, BUTTON_STATE_HIGHLIGHT);
		}
		else {
			if (ISKEYBOARD(evt->type)) {
				/* keyboard menu hierarchy navigation, going back to previous level */
				but->active->used_mouse = false;
				button_activate_state(C, but, BUTTON_STATE_HIGHLIGHT);
			}
			else {
				data->cancel = true;
				button_activate_exit(C, but, data, true, false);
			}
		}
	}
}

ROSE_STATIC int ui_handler_region_menu(rContext *C, const wmEvent *evt, void *user_data) {
	ARegion *region_popup = CTX_wm_region_popup(C);
	ARegion *region = region_popup ? region_popup : CTX_wm_region(C);

	int retval = WM_UI_HANDLER_CONTINUE;

	uiBut *but = ui_region_find_active_but(region);

	if (but) {
		Screen *screen = CTX_wm_screen(C);
		uiBut *but_other = ui_but_find_mouse_over_ex(region, evt->mouse_xy);

		uiHandleButtonData *data = but->active;

		bool activate_other = but_other && ui_can_activate_other_menu(but, but_other, evt);
		bool special_x = activate_other && ((data->menu->direction & (UI_DIR_LEFT | UI_DIR_RIGHT)) && LIB_rctf_isect_rect_x(&but->rect, &but_other->rect, NULL));
		bool special_y = activate_other && ((data->menu->direction & (UI_DIR_DOWN | UI_DIR_UP)) && LIB_rctf_isect_rect_y(&but->rect, &but_other->rect, NULL));
		if ((data->state == BUTTON_STATE_MENU_OPEN) && !ui_region_find_active_but(data->menu->region) && activate_other && (special_x || special_y)) {
			ui_handle_button_activate(C, region, but_other, BUTTON_ACTIVATE_OVER);
			button_activate_state(C, but_other, BUTTON_STATE_MENU_OPEN);
			retval = WM_UI_HANDLER_BREAK;
		}
		else if (data->state == BUTTON_STATE_MENU_OPEN) {
			if (data->menu) {
				retval = ui_handle_menus_recursive(C, evt, data->menu, 0, false, false, false);
			}

			/* handle events for the activated button */
			if ((data->menu && (retval == WM_UI_HANDLER_CONTINUE))) {
				if (data->menu && data->menu->menuretval) {
					ui_handle_button_return_submenu(C, evt, but);
					retval = WM_UI_HANDLER_BREAK;
				}
				else {
					retval = ui_handle_button_event(C, evt, but);
				}
			}
		}
		else {
			/* handle events for the activated button */
			retval = ui_handle_button_event(C, evt, but);
		}
	}

	if (but && but->active && but->active->menu) {
		/* Set correct context popup-region. The handling button above breaks if we set the region
		 * first, so only set it for executing the #uiAfterFunc. */
		CTX_wm_region_popup_set(C, but->active->menu->region);
	}

	/* delayed apply callbacks */
	ui_apply_but_funcs_after(C);

	/* Reset to previous context region. */
	CTX_wm_region_popup_set(C, region_popup);

	/* Don't handle double-click events, these will be converted into regular clicks which we handle. */
	if (retval == WM_UI_HANDLER_CONTINUE) {
		if (evt->value == KM_DBL_CLICK) {
			return WM_UI_HANDLER_CONTINUE;
		}
	}

	/* we block all events, this is modal interaction */
	return WM_UI_HANDLER_BREAK;
}

ROSE_STATIC int ui_handle_menu_return_submenu(rContext *C, const wmEvent *event, uiPopupBlockHandle *menu) {
	ARegion *region = menu->region;
	uiBlock *block = (uiBlock *)region->uiblocks.first;

	uiBut *but = ui_region_find_active_but(region);

	ROSE_assert(but);

	uiHandleButtonData *data = but->active;
	uiPopupBlockHandle *submenu = data->menu;

	if (submenu->menuretval) {
		bool update;

		/* first decide if we want to close our own menu cascading, if
		 * so pass on the sub menu return value to our own menu handle */
		if ((submenu->menuretval & RETURN_OK) || (submenu->menuretval & RETURN_CANCEL)) {
			if (!(block->flag & UI_BLOCK_KEEP_OPEN)) {
				menu->menuretval = submenu->menuretval;
				menu->butretval = data->retval;
			}
		}

		update = (submenu->menuretval & RETURN_UPDATE) != 0;

		/* now let activated button in this menu exit, which
		 * will actually close the submenu too */
		ui_handle_button_return_submenu(C, event, but);

		if (update) {
			submenu->menuretval = 0;
		}
	}

	if (menu->menuretval) {
		return WM_UI_HANDLER_CONTINUE;
	}
	return WM_UI_HANDLER_BREAK;
}

ROSE_STATIC int ui_handle_menus_recursive(rContext *C, const wmEvent *event, uiPopupBlockHandle *menu, int level, const bool is_parent_inside, const bool is_parent_menu, const bool is_floating) {
	int retval = WM_UI_HANDLER_CONTINUE;

	/* check if we have a submenu, and handle events for it first */
	uiBut *but = ui_region_find_active_but(menu->region);
	uiHandleButtonData *data = (but) ? but->active : NULL;
	uiPopupBlockHandle *submenu = (data) ? data->menu : NULL;

	if (submenu) {
		uiBlock *block = (uiBlock *)menu->region->uiblocks.first;
		const bool is_menu = ui_block_is_menu(block);
		bool inside = false;

		if (is_parent_inside == false) {
			float mx = event->mouse_xy[0];
			float my = event->mouse_xy[1];
			ui_window_to_block_fl(menu->region, block, &mx, &my);
			inside = LIB_rctf_isect_pt(&block->rect, mx, my);
		}

		retval = ui_handle_menus_recursive(C, event, submenu, level + 1, is_parent_inside || inside, is_menu, false);
	}
	else if (!but && event->value == KM_PRESS && event->type == LEFTMOUSE) {
		LISTBASE_FOREACH(uiBlock *, block, &menu->region->uiblocks) {
			if (block->panel) {
				float mx = event->mouse_xy[0];
				float my = event->mouse_xy[1];
				ui_window_to_block_fl(menu->region, block, &mx, &my);
				if (!IN_RANGE(mx, block->rect.xmin, block->rect.xmax)) {
					break;
				}
				ROSE_assert_unreachable();
			}
		}
	}

	/* now handle events for our own menu */

	if (retval == WM_UI_HANDLER_CONTINUE) {
		retval = ui_handle_region_semi_modal_buttons(C, event, menu->region);
	}

	if (retval == WM_UI_HANDLER_CONTINUE) {
		if (submenu && submenu->menuretval) {
			const bool do_ret_out_parent = (submenu->menuretval & RETURN_OUT_PARENT) != 0;
			retval = ui_handle_menu_return_submenu(C, event, menu);
			submenu = NULL; /* hint not to use this, it may be freed by call above */
			(void)submenu;
			/* we may want to quit the submenu and handle the even in this menu,
			 * if its important to use it, check 'data->menu' first */
			if (((retval == WM_UI_HANDLER_BREAK) && do_ret_out_parent) == false) {
				/* skip applying the event */
				return retval;
			}
		}

		uiBlock *block = (uiBlock *)menu->region->uiblocks.first;

		if (event->type == LEFTMOUSE || event->value != KM_DBL_CLICK) {
			retval = ui_handle_menu_event(C, event, menu, level, is_parent_inside, is_parent_menu, is_floating);
		}
	}

	return retval;
}

ROSE_STATIC void region_auto_open_clear(ARegion *region) {
	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		block->auto_open = false;
	}
}

/**
 * Special function to handle nested menus.
 * let the parent menu get the event.
 *
 * This allows a menu to be open,
 * but send key events to the parent if there's no active buttons.
 *
 * Without this keyboard navigation from menus won't work.
 */
ROSE_STATIC bool ui_menu_pass_event_to_parent_if_nonactive(uiPopupBlockHandle *menu, const uiBut *but, const int level, const bool is_parent_menu, const int retval) {
	/* NOTE(@ideasman42): For `menu->popup` (not a nested tree of menus), don't pass events parents.
	 * This is needed because enum popups (for example) aren't created with an active button.
	 * Otherwise opening a popup & pressing the accelerator key would fail, see: #107838. */
	if ((level != 0) && (but == NULL) && (is_parent_menu || menu->popup == false)) {
		menu->menuretval = RETURN_OUT | RETURN_OUT_PARENT;
		(void)retval; /* so release builds with strict flags are happy as well */
		ROSE_assert(retval == WM_UI_HANDLER_CONTINUE);
		return true;
	}
	return false;
}

ROSE_STATIC int ui_handle_menu_button(rContext *C, const wmEvent *event, uiPopupBlockHandle *menu) {
	ARegion *region = menu->region;
	uiBut *but = ui_region_find_active_but(region);

	if (but) {
		/* Its possible there is an active menu item NOT under the mouse,
		 * in this case ignore mouse clicks outside the button (but Enter etc is accepted) */
		if (event->value == KM_RELEASE) {
			/* pass, needed so we can exit active menu-items when click-dragging out of them */
		}
		else if (!ui_block_is_menu(but->block)) {
			/* pass, skip for dialogs */
		}
		else if (!ui_region_contains_point_px(but->active->region, event->mouse_xy)) {
			/* Pass, needed to click-exit outside of non-floating menus. */
			region_auto_open_clear(but->active->region);
		}
		else if (ISMOUSE_BUTTON(event->type)) {
			if (!ui_but_contains_px(but, but->active->region, event->mouse_xy)) {
				but = NULL;
			}
		}
	}

	int retval;
	if (but) {
		ScrArea *ctx_area = CTX_wm_area(C);
		ARegion *ctx_region = CTX_wm_region(C);

		if (menu->context.area) {
			CTX_wm_area_set(C, menu->context.area);
		}
		if (menu->context.region) {
			CTX_wm_region_set(C, menu->context.region);
		}

		retval = ui_handle_button_event(C, event, but);

		if (menu->context.area) {
			CTX_wm_area_set(C, ctx_area);
		}
		if (menu->context.region) {
			CTX_wm_region_set(C, ctx_region);
		}
	}
	else {
		retval = ui_handle_button_over(C, event, region);
	}

	return retval;
}

ROSE_STATIC int ui_handle_menu_event(rContext *C, const wmEvent *event, uiPopupBlockHandle *menu, int level, const bool is_parent_inside, const bool is_parent_menu, const bool is_floating) {
	uiBut *but;
	ARegion *region = menu->region;
	uiBlock *block = (uiBlock *)region->uiblocks.first;

	int retval = WM_UI_HANDLER_CONTINUE;

	float mx = event->mouse_xy[0];
	float my = event->mouse_xy[1];
	ui_window_to_block_fl(region, block, &mx, &my);

	/* check if mouse is inside block */
	const bool inside = LIB_rctf_isect_pt(&block->rect, mx, my);
	/* check for title dragging */
	const bool inside_title = inside && ((my + (UI_UNIT_Y * 1.4f)) > block->rect.ymax);

	/* if there's an active modal button, don't check events or outside, except for search menu */
	but = ui_region_find_active_but(region);

	if (retval == WM_UI_HANDLER_CONTINUE) {
		// retval = handle_menu_mmb_event(C, event, menu, level, is_parent_menu);
	}
	if (retval != WM_UI_HANDLER_CONTINUE) {
	}
	else if (but && ui_but_modal_state(but->active->state)) {
		if (block->flag & (UI_BLOCK_MOVEMOUSE_QUIT | UI_BLOCK_POPOVER)) {
			/**
			 * if a button is activated modal, always reset the start mouse
			 * position of the towards mechanism to avoid losing focus,
			 * and don't handle events
			 */
			// mouse_motion_towards_reinit(menu, event->mouse_xy);
		}
	}
	else {
		/* for mouse_motion_towards_block */
		if (event->type == MOUSEMOVE) {
			if (block->flag & (UI_BLOCK_MOVEMOUSE_QUIT | UI_BLOCK_POPOVER)) {
				// mouse_motion_towards_reinit(menu, event->mouse_xy);
			}
		}

		/* first block own event func */
		if (block->block_event_func && block->block_event_func(C, block, event)) {
			/* pass */
		}
		else {
			int act = 0;

			switch (event->type) {
				/* Closing sub-levels of pull-downs.
				 *
				 * The actual event is handled by the button under the cursor.
				 * This is done so we can right click on menu items even when they have sub-menus open.
				 */
				case RIGHTMOUSE: {
					if (inside == false) {
						if (event->value == KM_PRESS && (block->flag & UI_BLOCK_LOOP)) {
							if (block->saferct.first) {
								/* Currently right clicking on a top level pull-down (typically in the header)
								 * just closes the menu and doesn't support immediately handling the RMB event.
								 *
								 * To support we would need RETURN_OUT_PARENT to be handled by
								 * top-level buttons, not just menus. Note that this isn't very important
								 * since it's easy to manually close these menus by clicking on them. */
								menu->menuretval = (level > 0 && is_parent_inside) ? RETURN_OUT_PARENT : RETURN_OUT;
							}
						}
						retval = WM_UI_HANDLER_BREAK;
					}
				} break;
				/* Closing sub-levels of pull-downs. */
				case EVT_LEFTARROWKEY: {
					if (event->value == KM_PRESS && (block->flag & UI_BLOCK_LOOP)) {
						if (block->saferct.first) {
							menu->menuretval = RETURN_OUT;
						}
					}

					retval = WM_UI_HANDLER_BREAK;
				} break;
				/* Opening sub-levels of pull-downs. */
				case EVT_RIGHTARROWKEY: {
					if (event->value == KM_PRESS && (block->flag & UI_BLOCK_LOOP)) {
						if (ui_menu_pass_event_to_parent_if_nonactive(menu, but, level, is_parent_menu, retval)) {
							break;
						}

						but = ui_region_find_active_but(region);

						if (!but) {
							/* no item active, we make first active */
							if (block->direction & UI_DIR_UP) {
								but = ui_but_prev_editable((uiBut *)block->buttons.last);
							}
							else {
								but = ui_but_next_editable((uiBut *)block->buttons.first);
							}
						}

						if (but && ELEM(but->type, UI_BTYPE_PULLDOWN)) {
							ui_handle_button_activate(C, region, but, BUTTON_ACTIVATE_OPEN);
						}
					}

					retval = WM_UI_HANDLER_BREAK;
				} break;
				case WHEELUPMOUSE:
				case WHEELDOWNMOUSE: {
					if (event->modifier) {
						/* pass */
					}
					else if (!ui_block_is_menu(block)) {
						const int scroll_dir = (event->type == WHEELUPMOUSE) ? 1 : -1;
						if (ui_menu_scroll_step(region, block, scroll_dir)) {
							if (but) {
								but->active->cancel = true;
								button_activate_exit(C, but, but->active, false, false);
							}
							WM_event_add_mouse_move(CTX_wm_window(C));
						}
						break;
					}
				}
				case EVT_UPARROWKEY:
				case EVT_DOWNARROWKEY:
				case EVT_PAGEUPKEY:
				case EVT_PAGEDOWNKEY:
				case EVT_HOMEKEY:
				case EVT_ENDKEY: {
					/* Arrow-keys: only handle for block_loop blocks. */
					if (event->modifier) {
						/* pass */
					}
					else if (inside || (block->flag & UI_BLOCK_LOOP)) {
						int type = event->type;
						int value = event->value;

						if (value == KM_PRESS) {
							/* Determine scroll operation. */
							MenuScrollType scrolltype;

							if (ELEM(type, EVT_PAGEUPKEY, EVT_HOMEKEY)) {
								scrolltype = MENU_SCROLL_TOP;
							}
							else if (ELEM(type, EVT_PAGEDOWNKEY, EVT_ENDKEY)) {
								scrolltype = MENU_SCROLL_BOTTOM;
							}
							else if (ELEM(type, EVT_UPARROWKEY, WHEELUPMOUSE)) {
								scrolltype = MENU_SCROLL_UP;
							}
							else {
								scrolltype = MENU_SCROLL_DOWN;
							}

							if (ui_menu_pass_event_to_parent_if_nonactive(menu, but, level, is_parent_menu, retval)) {
								break;
							}

							ui_mouse_motion_keynav_init(&menu->keynav_state, event);

							but = ui_region_find_active_but(region);
							if (but) {
								/* Apply scroll operation. */
								if (scrolltype == MENU_SCROLL_DOWN) {
									but = ui_but_next_editable(but);
								}
								else if (scrolltype == MENU_SCROLL_UP) {
									but = ui_but_prev_editable(but);
								}
								else if (scrolltype == MENU_SCROLL_TOP) {
									but = ui_but_next_editable((uiBut *) block->buttons.first);
								}
								else if (scrolltype == MENU_SCROLL_BOTTOM) {
									but = ui_but_prev_editable((uiBut *)block->buttons.last);
								}
							}

							if (!but) {
								/* Wrap button or no active button. */
								uiBut *but_wrap = NULL;
								if (ELEM(scrolltype, MENU_SCROLL_UP, MENU_SCROLL_BOTTOM)) {
									but = ui_but_prev_editable((uiBut *) block->buttons.last);
								}
								else if (ELEM(scrolltype, MENU_SCROLL_DOWN, MENU_SCROLL_TOP)) {
									but = ui_but_next_editable((uiBut *)block->buttons.first);
								}
								if (but_wrap) {
									but = but_wrap;
								}
							}

							if (but) {
								ui_handle_button_activate(C, region, but, BUTTON_ACTIVATE);
								ui_menu_scroll_to_but(region, block, but);
							}
						}

						retval = WM_UI_HANDLER_BREAK;
					}
				} break;
			}
		}

		/* here we check return conditions for menus */
		if (block->flag & UI_BLOCK_LOOP) {
			/* If we click outside the block, verify if we clicked on the
			 * button that opened us, otherwise we need to close,
			 *
			 * note that there is an exception for root level menus and
			 * popups which you can click again to close.
			 *
			 * Events handled above may have already set the return value,
			 * don't overwrite them, see: #61015.
			 */
			if ((inside == false) && (menu->menuretval == 0)) {
				uiSafetyRect *saferct = (uiSafetyRect *)block->saferct.first;

				if (ELEM(event->type, LEFTMOUSE, MIDDLEMOUSE, RIGHTMOUSE)) {
					if (ELEM(event->value, KM_PRESS, KM_DBL_CLICK)) {
						if (is_parent_menu == false) {
							/* for root menus, allow clicking to close */
							if (block->flag & UI_BLOCK_OUT_1) {
								menu->menuretval = RETURN_OK;
							}
							else {
								menu->menuretval = RETURN_OUT;
							}
						}
						else if (saferct && !LIB_rctf_isect_pt(&saferct->parent, float(event->mouse_xy[0]), float(event->mouse_xy[1]))) {
							if (block->flag & UI_BLOCK_OUT_1) {
								menu->menuretval = RETURN_OK;
							}
							else {
								menu->menuretval = RETURN_OUT;
							}
						}
					}
					else if (ELEM(event->value, KM_RELEASE, KM_CLICK)) {
						/* For buttons that use a hold function,
						 * exit when mouse-up outside the menu. */
						if (block->flag & UI_BLOCK_POPUP_HOLD) {
							/* NOTE: we could check the cursor is over the parent button. */
							menu->menuretval = RETURN_CANCEL;
							retval = WM_UI_HANDLER_CONTINUE;
						}
					}
				}
			}

			if (menu->menuretval) {
				/* pass */
			}
			else if ((event->type == MOUSEMOVE) && ui_mouse_motion_keynav_test(&menu->keynav_state, event)) {
				/* Don't handle the mouse-move if we're using key-navigation. */
				retval = WM_UI_HANDLER_BREAK;
			}
			else if (event->type == EVT_ESCKEY && event->value == KM_PRESS) {
				/* Escape cancels this and all preceding menus. */
				menu->menuretval = RETURN_CANCEL;
			}
			else if (ELEM(event->type, EVT_RETKEY, EVT_PADENTER) && event->value == KM_PRESS) {
				uiBut *but_active = ui_region_find_active_but(region);
				uiBut *but_default = ui_region_find_first_but_test_flag(region, UI_ACTIVE_DEFAULT, UI_HIDDEN);
				if (but_active && menu->keynav_state.is_keynav) {
					/* Key-navigation activates the button navigated onto, not the default. */
				}
				else if ((but_default != NULL) && ((but_default->type == UI_BTYPE_BUT) && ((but_default->active == NULL) || (but_default->active->state == BUTTON_STATE_HIGHLIGHT)))) {
					/* Regarding the #BUTTON_STATE_HIGHLIGHT check above.
					 * It's important to run immediately in this case. Letting the button flash first
					 * (see #BUTTON_STATE_WAIT_FLASH) delays running it until a timer fires,
					 * so events after "Return" reach the popup while it's still open and are lost.
					 * This can happen while typing quickly or a slow redraw.
					 * It also happens during tests that use simulated events. */
					UI_but_execute(C, region, but_default);
					retval = WM_UI_HANDLER_BREAK;
				}
				else if ((but_default != NULL) && (but_default->active == NULL)) {
					// ui_handle_button_activate_by_type(C, region, but_default);
				}
				/* enter will always close this block, we let the event
				 * get handled by the button if it is activated, otherwise we cancel */
				else if (but_active == NULL) {
					menu->menuretval = RETURN_CANCEL | RETURN_POPUP_OK;
				}
			}
			else {
				/* check mouse moving outside of the menu */
				if (inside == false && (block->flag & (UI_BLOCK_MOVEMOUSE_QUIT | UI_BLOCK_POPOVER))) {
					uiSafetyRect *saferct;

					// mouse_motion_towards_check(block, menu, event->mouse_xy, is_parent_inside == false);

					/* Check for all parent rects, enables arrow-keys to be used. */
					for (saferct = (uiSafetyRect *)block->saferct.first; saferct; saferct = (uiSafetyRect *)saferct->next) {
						/* for mouse move we only check our own rect, for other
						 * events we check all preceding block rects too to make
						 * arrow keys navigation work */
						if (event->type != MOUSEMOVE || saferct == (uiSafetyRect *)block->saferct.first) {
							if (LIB_rctf_isect_pt(&saferct->parent, float(event->mouse_xy[0]), float(event->mouse_xy[1]))) {
								break;
							}
							if (LIB_rctf_isect_pt(&saferct->safety, float(event->mouse_xy[0]), float(event->mouse_xy[1]))) {
								break;
							}
						}
					}

					/* strict check, and include the parent rect */
					if (!saferct && level > 0) {
						if (block->flag & UI_BLOCK_OUT_1) {
							menu->menuretval = RETURN_OK;
						}
						else {
							menu->menuretval = RETURN_OUT;
						}
					}
				}
			}

			/* end switch */
		}
	}

	/* if we are didn't handle the event yet, lets pass it on to
	 * buttons inside this region. disabled inside check .. not sure
	 * anymore why it was there? but it meant enter didn't work
	 * for example when mouse was not over submenu */
	if ((/* inside && */ (!menu->menuretval || (menu->menuretval & RETURN_UPDATE)) && retval == WM_UI_HANDLER_CONTINUE)) {
		retval = ui_handle_menu_button(C, event, menu);
	}

	/* Don't handle double click events, re-handle as regular press/release. */
	if (retval == WM_UI_HANDLER_CONTINUE && event->value == KM_DBL_CLICK) {
		return retval;
	}

	/* if we set a menu return value, ensure we continue passing this on to
	 * lower menus and buttons, so always set continue then, and if we are
	 * inside the region otherwise, ensure we swallow the event */
	if (menu->menuretval) {
		return WM_UI_HANDLER_CONTINUE;
	}
	if (inside) {
		return WM_UI_HANDLER_BREAK;
	}
	return retval;
}

ROSE_STATIC int ui_handle_region_semi_modal_buttons(rContext *C, const wmEvent *event, ARegion *region) {
	const uiBut *active_but = ui_region_find_active_but(region);
	/* If there's a fully modal button, it has priority. */
	if (active_but) {
		ROSE_assert(active_but->semi_modal_state == NULL);
		if (ui_but_modal_state(active_but->active->state)) {
			return WM_UI_HANDLER_CONTINUE;
		}
	}

	int retval = WM_UI_HANDLER_CONTINUE;

	foreach_semi_modal_but_as_active(C, region, [&](uiBut *semi_modal_but) {
		if (retval == WM_UI_HANDLER_CONTINUE) {
			retval = ui_handle_button_event(C, event, semi_modal_but);
		}
	});

	return retval;
}

ROSE_STATIC int ui_region_handler(rContext *C, const wmEvent *evt, void *user_data) {
	wmWindow *window = CTX_wm_window(C);
	ARegion *region = CTX_wm_region(C);
	int retval = WM_UI_HANDLER_CONTINUE;

	if (region == NULL || LIB_listbase_is_empty(&region->uiblocks)) {
		return retval;
	}

	/* either handle events for already activated button or try to activate */
	uiBut *but = ui_region_find_active_but(region);
	
	if (retval == WM_UI_HANDLER_CONTINUE) {
		// retval = handler_panel_region(C, evt, region, but);
	}

	if (retval == WM_UI_HANDLER_CONTINUE) {
		retval = ui_handle_region_semi_modal_buttons(C, evt, region);
	}

	if (retval == WM_UI_HANDLER_CONTINUE) {
		if (but) {
			retval = ui_handle_button_event(C, evt, but);
		}
		else {
			retval = ui_handle_button_over(C, evt, region);
		}
	}

	/* delayed apply callbacks */
	ui_apply_but_funcs_after(C);

	return retval;
}

ROSE_STATIC void ui_region_handler_remove(rContext *C, void *user_data) {
	ARegion *region = CTX_wm_region(C);
	if (region == NULL) {
		return;
	}

	UI_blocklist_free(C, region);
	Screen *screen = CTX_wm_screen(C);
	if (screen == NULL) {
		return;
	}

	/* delayed apply callbacks, but not for screen level regions, those
	 * we rather do at the very end after closing them all, which will
	 * be done in ui_region_handler/window */
	if (!LIB_haslink(&screen->regionbase, region)) {
		ui_apply_but_funcs_after(C);
	}
}

void UI_region_handlers_add(ListBase *handlers) {
	/** We just ensure the handler in the listbase, we don't need to call #ui_region_handler_remove. */
	WM_event_remove_ui_handler(handlers, ui_region_handler, ui_region_handler_remove, NULL, false);
	WM_event_add_ui_handler(NULL, handlers, ui_region_handler, ui_region_handler_remove, NULL, 0);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Public Utilities
 * \{ */

void UI_region_free_active_but_all(rContext *C, ARegion *region) {
	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
			if (but->active == NULL) {
				continue;
			}
			ui_but_active_free(C, but);
		}
	}
}

void UI_screen_free_active_but_highlight(rContext *C, Screen *screen) {
	wmWindow *win = CTX_wm_window(C);

	ED_screen_areas_iter(win, screen, area) {
		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			uiBut *but = ui_region_find_active_but(region);
			if (but) {
				uiHandleButtonData *data = but->active;

				if (data->menu == NULL) {
					if (data->state == BUTTON_STATE_HIGHLIGHT) {
						ui_but_active_free(C, but);
					}
				}
			}
		}
	}
}

/** \} */
