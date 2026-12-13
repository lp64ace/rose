#ifndef INTERFACE_INTERN_H
#define INTERFACE_INTERN_H

#include "DNA_userdef_types.h"
#include "DNA_vector_types.h"

#include "UI_interface.h"

#include "LIB_utildefines.h"

#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ARegion;
struct Screen;
struct GPUBatch;
struct rContext;
struct uiBlock;
struct uiBut;
struct uiLayout;
struct uiPopupBlockCreate;
struct uiPopupBlockHandle;
struct uiSafetyRect;
struct uiUndoStack_Text;

/* -------------------------------------------------------------------- */
/** \name Drawing
 * \{ */

/**
 * Widget shader parameters, must match the shader layout.
 */
typedef struct uiWidgetBaseParameters {
	rctf recti, rect;
	float radi, rad;
	float facxi, facyi;
	float round_corners[4];
	float color_inner1[4], color_inner2[4];
	float color_outline[4], color_emboss[4];
	float color_tria[4];
	float tria1_center[2], tria2_center[2];
	float tria1_size, tria2_size;
	float shade_dir;
	/* We pack alpha check and discard factor in alpha_discard.
	 * If the value is negative then we do alpha check.
	 * The absolute value itself is the discard factor.
	 * Initialize value to 1.0f if you don't want discard. */
	float alpha_discard;
	float tria_type;
	float _pad[3];
} uiWidgetBaseParameters;

enum {
	ROUNDBOX_TRIA_NONE = 0,
	ROUNDBOX_TRIA_ARROWS,
	ROUNDBOX_TRIA_SCROLL,
	ROUNDBOX_TRIA_MENU,
	ROUNDBOX_TRIA_CHECK,
	ROUNDBOX_TRIA_HOLD_ACTION_ARROW,
	ROUNDBOX_TRIA_DASH,

	ROUNDBOX_TRIA_MAX, /* don't use */
};

struct GPUBatch *ui_batch_roundbox_widget_get();
struct GPUBatch *ui_batch_roundbox_shadow_get();

void widgetbase_draw_cache_begin();
void widgetbase_draw_cache_end();
void widgetbase_draw_cache_flush();

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Block
 * \{ */

#define UI_POPUP_MENU_TOP 10

typedef struct uiSafetyRect {
	struct uiSafetyRect *prev, *next;
	rctf parent;
	rctf safety;
} uiSafetyRect;

bool ui_block_is_menu(const uiBlock *block);
bool ui_block_is_popup_any(const uiBlock *block);

void ui_block_to_window_fl(const struct ARegion *region, const struct uiBlock *block, float *x, float *y);
void ui_window_to_block_fl(const struct ARegion *region, const struct uiBlock *block, float *x, float *y);

void ui_block_to_window_rctf(const struct ARegion *region, const struct uiBlock *block, rctf *dst, const rctf *src);
void ui_window_to_block_rctf(const struct ARegion *region, const struct uiBlock *block, rctf *dst, const rctf *src);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Region
 * \{ */

/** Creates a new temporary region that can be used to show popups. */
struct ARegion *ui_region_temp_add(struct Screen *screen);
void ui_region_temp_remove(struct rContext *C, struct Screen *screen, struct ARegion *region);

struct uiBut *ui_region_find_first_but_test_flag(struct ARegion *region, int flag_include, int flag_exclude);
bool ui_region_contains_point_px(const ARegion *region, const int xy[2]);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Style
 * \{ */

const struct uiStyle *UI_style_get();

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Popup
 * \{ */

/* menu scrolling */
#define UI_MENU_SCROLL_ARROW (12 * PIXELSIZE)
#define UI_MENU_SCROLL_MOUSE (UI_MENU_SCROLL_ARROW + 2 * PIXELSIZE)
#define UI_MENU_SCROLL_PAD (4 * PIXELSIZE)

typedef struct uiBlock *(*uiBlockHandleCreateFunc)(struct rContext *C, struct uiPopupBlockHandle *handle, void *arg);

typedef struct uiPopupBlockCreate {
	uiBlockCreateFunc block_create_func;
	uiBlockHandleCreateFunc handle_create_func;
	void *arg;

	uiButtonArgNFree arg_free_func;

	int event_xy[2];

	/** Set when popup is initialized from a button. */
	struct ARegion *butregion;
	struct uiBut *but;
} uiPopupBlockCreate;

typedef struct uiKeyNavLock {
	/** Only used to check if we've moved the cursor. */
	int event_xy[2];
	/** Set when we're using keyboard-input. */
	bool is_keynav;
} uiKeyNavLock;

typedef struct uiPopupBlockHandle {
	struct ARegion *region;

	bool popup;
	void (*popup_fn)(struct rContext *C, void *arg, int event);
	void (*cancel_fn)(struct rContext *C, void *arg);
	void *popup_arg;

	uiPopupBlockCreate popup_create_vars;

	int sizex;
	int sizey;
	int direction;
	int menuretval;
	int butretval;
	int retval;

	bool refresh;

	int prev_dir1;
	int prev_dir2;
	int prev_bounds_offset[2];

	uiKeyNavLock keynav_state;

	struct {
		struct ScrArea *area;
		struct ARegion *region;
		bool refresh;
	} context;
} uiPopupBlockHandle;

struct uiPopupBlockHandle *ui_popup_block_create(struct rContext *C, struct ARegion *butregion, struct uiBut *but, uiBlockCreateFunc block_create_fn, uiBlockHandleCreateFunc handle_create_fn, void *arg, uiButtonArgNFree arg_free, bool can_refresh);
struct uiPopupBlockHandle *ui_popup_menu_create(struct rContext *C, struct ARegion *butregion, struct uiBut *but, uiMenuCreateFunc menu_func, void *arg);
void ui_popup_block_free(struct rContext *C, struct uiPopupBlockHandle *handle);

struct uiBut *ui_popup_menu_memory_get(struct uiBlock *block);
void ui_popup_menu_memory_set(struct uiBlock *block, struct uiBut *but);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Button
 * \{ */

/** #uiBut->flag_ex */
enum {
	UI_FLAG_ACTIVATE_ON_INIT_NO_SELECT = 1 << 29,
	UI_FLAG_FORCE_SEMI_MODAL_ACTIVE = 1 << 30,
};

/** Returns a handle to the font that the button is using. */
int ui_but_text_font(struct uiBut *but);

void ui_draw_but(const struct rContext *C, struct ARegion *region, const struct uiStyle *style, struct uiBut *but, rcti *rect);
void ui_draw_popover_back(struct ARegion *region, const struct uiStyle *style, struct uiBlock *block, const struct rcti *rect);
void ui_draw_menu_back(const struct uiStyle *style, struct uiBlock *block, const struct rcti *rect);

bool ui_but_contains_px_icon(const struct uiBut *but, const struct ARegion *region, const struct wmEvent *evt);
bool ui_but_contains_px(const struct uiBut *but, const struct ARegion *region, const int xy[2]);
bool ui_but_contains_pt(const struct uiBut *but, float mx, float my);
bool ui_but_contains_rect(const struct uiBut *but, const rctf *rect);

struct uiBut *ui_block_active_but_get(const struct uiBlock *block);
struct uiBut *ui_region_find_active_but(const struct ARegion *region);
struct uiBut *ui_context_find_active_but_ex(const ARegion *region);
struct uiBut *ui_context_find_active_but(const struct rContext *C);
struct uiBut *ui_but_find_mouse_over_ex(const struct ARegion *region, const int xy[2]);
struct uiBut *ui_but_drag_multi_edit_get(struct uiBut *but);

void ui_but_execute_begin(struct rContext *C, struct ARegion *region, struct uiBut *but, void **active_back);
void ui_but_execute_end(struct rContext *C, struct ARegion *region, struct uiBut *but, void *active_back);

void ui_do_but_activate_init(struct rContext *C, struct ARegion *region, struct uiBut *but, int state);
void ui_do_but_activate_exit(struct rContext *C, struct ARegion *region, struct uiBut *but);
void ui_but_active_free(struct rContext *C, struct uiBut *but);

int ui_but_menu_direction(const struct uiBut *but);

bool ui_but_is_editing(const struct uiBut *but);
bool ui_but_is_tool(const struct uiBut *but);
bool ui_but_is_float(const struct uiBut *but);
bool ui_but_is_editable(const struct uiBut *but);
bool ui_but_is_editable_as_text(const struct uiBut *but);
bool ui_but_drag_is_draggable(const struct uiBut *but);
bool ui_but_is_unit(const struct uiBut *but);

bool ui_but_menu_draw_as_popover(const struct uiBut *but);

void ui_but_value_set(struct uiBut *but, double value);
void ui_but_value_get(struct uiBut *but, double *r_value);
void ui_but_update(struct uiBut *but, bool validate);

bool ui_but_string_set(struct rContext *C, struct uiBut *but, const char *str);

/**
 * \param float_precision: For number buttons the precision
 * to use or -1 to fall back to the button default.
 * \param use_exp_float: Use exponent representation of floats
 * when out of reasonable range (outside of 1e3/1e-3).
 */
void ui_but_string_get_ex(struct uiBut *but, char *str, size_t maxncpy, int float_precision, bool use_exp_float, bool *r_use_exp_float);
void ui_but_string_get(struct uiBut *but, char *str, size_t maxncpy);
/**
 * A version of #button_string_get_ex for dynamic buffer sizes
 * (where #button_string_get_maxncpy returns 0).
 *
 * \param r_str_size: size of the returned string (including terminator).
 */
char *ui_but_string_get_dynamic(struct uiBut *but, int *r_length);

int ui_but_string_get_maxncpy(struct uiBut *but);

struct uiBut *ui_but_next_editable(struct uiBut *but);
struct uiBut *ui_but_prev_editable(struct uiBut *but);

PropertyScaleType ui_but_scale_type(const struct uiBut *but);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Undo
 * \{ */

void ui_textedit_undo_push(struct uiUndoStack_Text *stack, const char *text, int cursor_index);
const char *ui_textedit_undo(struct uiUndoStack_Text *stack, int direction, int *cursor_index);

struct uiUndoStack_Text *ui_textedit_undo_stack_create(void);
void ui_textedit_undo_stack_destroy(struct uiUndoStack_Text *stack);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Layout
 * \{ */

bool ui_layout_replace_but_ptr(struct uiLayout *layout, const void *old, struct uiBut *but);

void ui_layout_add_but(struct uiLayout *layout, struct uiBut *but);
void ui_layout_free(struct uiLayout *layout);

/** \} */

#ifdef __cplusplus
}
#endif

#endif	// INTERFACE_INTERN_H
