#ifndef ED_INTERFACE_H
#define ED_INTERFACE_H

#include "DNA_windowmanager_types.h"

#include "RNA_access.h"
#include "RNA_types.h"

#include "UI_resource.h"

#include "LIB_listbase.h"
#include "LIB_rect.h"
#include "LIB_utildefines.h"
#include "LIB_bitmap.h"

#define UI_MAX_DRAW_STR 256

#ifdef __cplusplus
extern "C" {
#endif

struct ARegion;
struct rContext;
struct uiBlock;
struct uiBut;
struct uiLayout;
struct uiPopupBlockHandle;
struct uiHandleButtonData;
struct uiSafetyRect;
struct PointerRNA;
struct PropertyRNA;
struct wmOperatorType;

/* -------------------------------------------------------------------- */
/** \name UI Enums
 * \{ */

enum {
	UI_CNR_TOP_LEFT = 1 << 0,
	UI_CNR_TOP_RIGHT = 1 << 1,
	UI_CNR_BOTTOM_RIGHT = 1 << 2,
	UI_CNR_BOTTOM_LEFT = 1 << 3,
	/* just for convenience */
	UI_CNR_NONE = 0,
	UI_CNR_ALL = (UI_CNR_TOP_LEFT | UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT | UI_CNR_BOTTOM_LEFT),
};

/* Used for transparent checkers shown under color buttons that have an alpha component. */
#define UI_ALPHA_CHECKER_DARK 100
#define UI_ALPHA_CHECKER_LIGHT 160

/**
 * Character used for splitting labels (right align text after this character).
 * Users should never see this character.
 * Only applied when #UI_HAS_SEP_CHAR flag is enabled, see it's doc-string for details.
 */
#define UI_SEP_CHAR '|'
#define UI_SEP_CHAR_S "|"

/** Use for clamping popups within the screen. */
#define UI_SCREEN_MARGIN 10

/** \} */

typedef void (*uiMenuCreateFunc)(struct rContext *C, struct uiLayout *layout, void *arg1);
typedef void (*uiMenuHandleFunc)(struct rContext *C, void *arg, int event);

typedef void (*uiButHandleFunc)(struct rContext *C, void *arg1, void *arg2);
typedef void (*uiButHandleNFunc)(struct rContext *C, void *argN, void *arg2);
typedef bool (*uiButHandleTextFunc)(struct rContext *C, struct uiBut *but, const char *edit);

/* -------------------------------------------------------------------- */
/** \name Drawing
 * Functions to draw various shapes, taking theme settings into account.
 * Used for code that draws its own UI style elements.
 * \{ */

void UI_draw_roundbox_corner_set(int type);
void UI_draw_roundbox_aa(const struct rctf *rect, bool filled, float rad, const float color[4]);
void UI_draw_roundbox_4fv(const struct rctf *rect, bool filled, float rad, const float col[4]);
void UI_draw_roundbox_3ub_alpha(const struct rctf *rect, bool filled, float rad, const unsigned char col[3], unsigned char alpha);
void UI_draw_roundbox_3fv_alpha(const struct rctf *rect, bool filled, float rad, const float col[3], float alpha);
void UI_draw_roundbox_4fv_ex(const struct rctf *rect, const float inner1[4], const float inner2[4], float shade_dir, const float outline[4], float outline_width, float rad);
void UI_draw_dropshadow(const struct rctf *rct, const float radius, const float width, const float aspect, const float alpha);

typedef struct FontStyleDrawParams {
	int align;
	unsigned int word_wrap : 1;
} FontStyleDrawParams;

/** #FontStyleDrawParams->align */
enum {
	UI_STYLE_TEXT_LEFT = 0,
	UI_STYLE_TEXT_CENTER = 1,
	UI_STYLE_TEXT_RIGHT = 2,
};

void UI_draw_icon_ex(float x, float y, int icon, float aspect, float alpha, float desaturate, const unsigned char mono[4], const bool border, const bool inverted);

void UI_fontstyle_set(const uiFontStyle *fs);
void UI_draw_font_ex(const uiFontStyle *fs, const rcti *rect, const char *str, size_t length, const unsigned char color[4], const FontStyleDrawParams *fs_params, int *r_xofs, int *r_yofs);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Block
 * \{ */

typedef struct uiBlock {
	struct uiBlock *prev, *next;
	struct uiBlock *oldblock;
	struct Panel *panel;

	uiButHandleFunc func;
	void *func_arg1;
	void *func_arg2;

	char *name;
	bool active;
	bool closed;
	bool auto_open;

	rctf rect;
	int flag;
	int bounds;
	int bounds_type;
	int bounds_offset[2];
	int minbounds;
	int direction;
	int hints;
	int emboss;

	unsigned int puphash;

	float aspect;

	/** Pull-downs, to detect outside, can differ per case how it is created. */
	rctf safety;
	ListBase saferct;

	float winmat[4][4];

	/** Custom extra event handling. */
	int (*block_event_func)(const struct rContext *C, struct uiBlock *, const struct wmEvent *);

	struct uiLayout *layout;
	struct uiPopupBlockHandle *handle;

	ListBase buttons;
	ListBase layouts;
} uiBlock;

/** #uiBlock->flag */
enum {
	UI_BLOCK_MOVEMOUSE_QUIT = 1 << 0,
	UI_BLOCK_LOOP = 1 << 1,
	UI_BLOCK_POPOVER = 1 << 3,
	UI_BLOCK_POPUP = 1 << 4,
	UI_BLOCK_KEEP_OPEN = 1 << 5,
	UI_BLOCK_POPUP_MEMORY = 1 << 6,
	UI_BLOCK_OUT_1 = 1 << 7,
	UI_BLOCK_POPUP_HOLD = 1 << 8,
	UI_BLOCK_SHOW_SHORTCUT_ALWAYS = 1 << 9,
	UI_BLOCK_CLIPTOP = 1 << 10,
	UI_BLOCK_CLIPBOTTOM = 1 << 11,
};

/** #uiBlock->direction */
enum {
	UI_DIR_UP = 1 << 0,
	UI_DIR_DOWN = 1 << 1,
	UI_DIR_LEFT = 1 << 2,
	UI_DIR_RIGHT = 1 << 3,
	UI_DIR_CENTER_X = 1 << 4,
	UI_DIR_CENTER_Y = 1 << 5,
};
#define UI_DIR_ALL (UI_DIR_UP | UI_DIR_DOWN | UI_DIR_LEFT | UI_DIR_RIGHT)

/** #uiBlock->hints */
enum {
	UI_BLOCK_CONTAINS_SUBMENU_HINT = 1 << 0,
};

struct uiBlock *UI_block_begin(struct rContext *C, struct ARegion *region, const char *name, int emboss);
void UI_block_end_ex(struct rContext *C, struct uiBlock *block, const int xy[2], int r_xy[2]);
void UI_block_end(struct rContext *C, struct uiBlock *block);
void UI_block_draw(const struct rContext *C, struct uiBlock *block);
void UI_block_region_set(struct uiBlock *block, struct ARegion *region);

void UI_block_func_set(struct uiBlock *block, uiButHandleFunc func, void *arg1, void *arg2);

void UI_block_translate(struct uiBlock *block, float dx, float dy);

void UI_blocklist_update_window_matrix(struct rContext *C, struct ARegion *region);
void UI_blocklist_draw_ex(struct rContext *C, struct ListBase *blocks);
void UI_blocklist_draw(struct rContext *C, struct ARegion *region);
void UI_blocklist_free(struct rContext *C, struct ARegion *region);
void UI_region_free_active_but_all(struct rContext *C, struct ARegion *region);
void UI_blocklist_free_inactive(struct rContext *C, struct ARegion *region);
void UI_block_free(struct rContext *C, struct uiBlock *block);

void UI_paneltype_draw(struct rContext *C, struct PanelType *pt, struct uiLayout *layout);

/** Block bounds/position calculation. */
typedef enum eBlockBoundsCalc {
	BLOCK_BOUNDS_NONE = 0,
	BLOCK_BOUNDS = 1,
	BLOCK_BOUNDS_TEXT,
	BLOCK_BOUNDS_POPUP_MOUSE,
	BLOCK_BOUNDS_POPUP_MENU,
	BLOCK_BOUNDS_POPUP_CENTER,
} eBlockBoundsCalc;

/**
 * Automatic aligning, horizontal or vertical.
 */
void UI_block_align_begin(struct uiBlock *block);
void UI_block_align_end(struct uiBlock *block);

void UI_block_bounds_calc(struct uiBlock *block);
/**
 * Used for various cases.
 */
void UI_block_bounds_set_normal(struct uiBlock *block, int addval);
/**
 * Used for pull-downs.
 */
void UI_block_bounds_set_text(struct uiBlock *block, int addval);
/**
 * Used for block popups.
 */
void UI_block_bounds_set_popup(struct uiBlock *block, int addval, const int bounds_offset[2]);
/**
 * Used for menu popups.
 */
void UI_block_bounds_set_menu(struct uiBlock *block, int addval, const int bounds_offset[2]);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Panel
 * \{ */

/**
 * Panels
 *
 * Functions for creating, freeing and drawing panels. The API here
 * could use a good cleanup, though how they will function in 2.5 is
 * not clear yet so we postpone that.
 */
void UI_panels_begin(const struct rContext *C, struct ARegion *region);
void UI_panels_end(const struct rContext *C, struct ARegion *region, int *r_x, int *r_y);
/**
 * Draw panels, selected (panels currently being dragged) on top.
 */
void UI_panels_draw(const struct rContext *C, struct ARegion *region);

/**
 * \note \a panel should be return value from #UI_panel_find_by_type and can be NULL.
 */
struct Panel *UI_panel_begin(struct ARegion *region, struct ListBase *lb, struct uiBlock *block, struct PanelType *pt, struct Panel *panel);
/**
 * Create the panel header button group, used to mark which buttons are part of
 * panel headers for the panel search process that happens later. This Should be
 * called before adding buttons for the panel's header layout.
 */
void UI_panel_header_buttons_begin(struct Panel *panel);
/**
 * Finish the button group for the panel header to avoid putting panel body buttons in it.
 */
void UI_panel_header_buttons_end(struct Panel *panel);
void UI_panel_end(struct Panel *panel, int width, int height);

struct Panel *UI_panel_find_by_type(struct ListBase *lb, const struct PanelType *pt);

void UI_panel_label_offset(const struct uiBlock *block, int *r_x, int *r_y);
bool UI_panel_should_show_background(const struct ARegion *region, const struct PanelType *panel_type);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Button
 * \{ */

/** button retval */
enum {
	/** Cancel all menus cascading. */
	RETURN_CANCEL = 1 << 0,
	/** Choice made. */
	RETURN_OK = 1 << 1,
	/** Left the menu. */
	RETURN_OUT = 1 << 2,
	/** Let the parent handle this event. */
	RETURN_OUT_PARENT = 1 << 3,
	/** Update the button that opened. */
	RETURN_UPDATE = 1 << 4,
	/** Popup is ok to be handled. */
	RETURN_POPUP_OK = 1 << 5,
};

typedef struct uiBlock *(*uiBlockCreateFunc)(struct rContext *C, struct ARegion *region, struct uiBut *but, void *arg);

/**
 * Signatures of callbacks used to free or copy some 'owned' void pointer data (like e.g. #argN in #Button or #Block).
 */
typedef void (*uiButtonArgNFree)(void *argN);
typedef void *(*uiButtonArgNCopy)(const void *argN);

typedef struct uiBut {
	struct uiBut *prev, *next;

	/**
	 * Active button data, set when the user is hovering or interacting with a button (#UI_HOVER and
	 * #UI_SELECT state mostly).
	 */
	struct uiHandleButtonData *active;
	/**
	 * Event handling only supports one active button at a time, but there are cases where that's not
	 * enough. A common one is to keep some filter button active to receive text input, while other
	 * buttons remain active for interaction.
	 *
	 * Buttons that have #semi_modal_state set will be temporarily activated for event handling. If
	 * they don't consume the event (for example text input events) the event will be forwarded to
	 * other buttons.
	 *
	 * Currently only text buttons support this well.
	 */
	struct uiHandleButtonData *semi_modal_state;

	struct uiBlock *block;
	struct uiLayout *layout;

	int flag;
	int flag_ex;
	int drag;
	int draw;
	int type;
	int pointype;
	/** 
	 * On radio buttons (toggle) buttons this is used for the index flag.
	 * \note Mostly updated automatically using the #but->pointype (setting to bit).
	 */
	int bit;
	/**
	 * if (but->bit) {
	 *		SET_FLAG_FROM_TEST(flag, but->bitnr, value);
	 * }
	 */
	int bitnr;
	int retval;
	int strwidth;
	/** Text editing mode : The offset from the start to display the text. */
	int offset;
	/** Text editing mode : The position of the cursor in the text (absolute). */
	int position;
	int selection_start;
	int selection_end;

	char str[UI_MAX_DRAW_STR];
	char strdata[UI_MAX_DRAW_STR];
	char drawstr[UI_MAX_DRAW_STR];
	char *rename_orig;
	char *placeholder;

	/* Block relative coords. */
	rctf rect;

	char *poin;
	float hardmin;
	float hardmax;
	float softmin;
	float softmax;

	/**
	 * Depends on #uiBut->type
	 * for UI_BTYPE_LABEL		Use `(a1 == 1.0f)` to use a2 as a blending factor (imaginative!).
	 * for UI_BTYPE_SCROLL		Use as scroll size
	 * for UI_BTYPE_SEARCH_MENU	Use as number or rows
	 */
	float a1;
	/**
	 * For #uiBut->type:
	 * for UI_BTYPE_LABEL		If `(a1 == 1.0f)` use a2 as a blending factor.
	 * for UI_BTYPE_SEARCH_MENU	Use as number or columns.
	 */
	float a2;

	unsigned char color[4];

	int icon;
	int emboss;
	int modifier_key;
	int menu_key;

	/* Operator data */
	struct wmOperatorType *op_type;
	struct PointerRNA *op_pointer;
	enum eOpCallContext op_context;

	/* RNA data */
	struct PointerRNA rna_pointer;
	struct PropertyRNA *rna_property;
	int rna_index;

	char *editstr;
	float *editval;
	float *editvec;

	void *drag_pointer;

	uiMenuCreateFunc menu_create_func;
	uiBlockCreateFunc block_create_func;

	uiButHandleFunc func;
	void *func_arg1;
	void *func_arg2;

	uiButHandleNFunc funcN;

	/** N indicates that this needs to be freed, use #free_argN_func. */
	void *argN;
	uiButtonArgNFree free_argN_func;
	uiButtonArgNCopy copy_argN_func;
} uiBut;

/** #uiBut->pointype */
enum {
	UI_POINTER_NONE = 0,
	UI_POINTER_CHAR,
	UI_POINTER_SHORT,
	UI_POINTER_INT,
	UI_POINTER_FLOAT,
	UI_POINTER_BIT = 1 << 7,
};

/** \note requires `uiBut::pointer != NULL`. */
#define UI_POINTER_TYPES (UI_POINTER_FLOAT | UI_POINTER_SHORT | UI_POINTER_CHAR)

/** #uiBut->type */
enum {
	UI_BTYPE_BUT = 1,
	UI_BTYPE_TEXT = 2,
	UI_BTYPE_MENU = 3,
	UI_BTYPE_PULLDOWN = 4,
	UI_BTYPE_BUT_MENU = 5,
	UI_BTYPE_NUM = 6,
	UI_BTYPE_SCROLL = 7,
	UI_BTYPE_LABEL = 8,
	UI_BTYPE_SEPR = 9,
	UI_BTYPE_SEPR_LINE = 10,
	UI_BTYPE_SEPR_SPACER = 11,
};

/** #uiBut->flag */
enum {
	UI_HOVER = 1 << 0,
	/** Use when the button is pressed. */
	UI_SELECT = 1 << 1,
	/** Temporarily hidden (scrolled out of the view). */
	UI_SCROLLED = 1 << 2,
	UI_ACTIVE = 1 << 3,
	UI_HAS_ICON = 1 << 4,
	UI_HIDDEN = 1 << 5,
	/** Display selected, doesn't impact interaction. */
	UI_SELECT_DRAW = 1 << 6,
	/** Property search filter is active and the button does not match. */
	UI_SEARCH_FILTER_NO_MATCH = 1 << 7,
	/**
	 * Temporarily override the active button for lookups in context, regions, etc. (everything
	 * using #ui_context_button_active()). For example, so that operators normally acting on the
	 * active button can be polled on non-active buttons to (e.g. for disabling).
	 */
	UI_ACTIVE_OVERRIDE = 1 << 8,

	UI_ICON_SUBMENU = 1 << 9,
	UI_ICON_PREVIEW = 1 << 10,
	UI_NODE_LINK = 1 << 11,
	UI_NODE_ACTIVE = 1 << 12,
	UI_DRAG_LOCK = 1 << 13,
	/** Grayed out and un-editable. */
	UI_DISABLED = 1 << 14,
	UI_ANIMATED = 1 << 15,
	UI_REDALERT = 1 << 16,
	/** Grayed out but still editable. */
	UI_INACTIVE = 1 << 17,
	UI_LAST_ACTIVE = 1 << 18,
	UI_UNDO = 1 << 19,
	
	/** 
	 * For popups, pressing return activates this button, overriding the highlighted button.
	 * For non-popups this is just used as a display hint for the user to let them
	 * know the action which is activated when pressing return (file selector for eg).
	 */
	UI_ACTIVE_DEFAULT = 1 << 20,

	/** This but is "inside" a list item (currently used to change theme colors). */
	UI_LIST_ITEM = 1 << 21,
	/** Edit this button as well as the active button (not just dragging). */
	UI_DRAG_MULTI = 1 << 22,
	/** Use for popups to start editing the button on initialization. */
	UI_ACTIVATE_ON_INIT = 1 << 23,

	/** #uiBut.str contains #UI_SEP_CHAR, used for key shortcuts */
	UI_HAS_SEP_CHAR = 1 << 24,
	/** When widget is in textedit mode, update value on each char stroke */
	UI_TEXTEDIT_UPDATE = 1 << 25,
	/** Show 'x' icon to clear/unlink value of text or search button. */
	UI_VALUE_CLEAR = 1 << 26,

	UI_CHANGED = 1 << 27,
};

/** #uiBut->drag */
enum {
	UI_DRAG_FULL_BUT = 1 << 0,
};

/** #uiBut->draw */
enum {
	UI_BUT_TEXT_CENTER = 0,
	UI_BUT_ICON_LEFT = 1 << 16,
	UI_BUT_TEXT_LEFT = 1 << 17,
	UI_BUT_TEXT_RIGHT = 1 << 18,
	UI_BUT_TEXT_NO_PADDING = 1 << 19,
	UI_BUT_PREVIEW_NO_PADDING = 1 << 20,
	UI_BUT_BOX_ITEM = 1 << 21,
	UI_BUT_HEX = 1 << 22,
	UI_BUT_FILTER = 1 << 23,
	/**
	 * The button will use #uiBut->name as the format for displaying the pointer data.
	 * \note That the format will be done using the following arguments; <precision>, <float>, see #ui_but_update!
	 */
	UI_BUT_TEXT_FORMAT = 1 << 24,
	/**
	 * The button is inside a grid layout that has a static number of columns, 
	 * which means that a full rows should be displayed as hovered when a single item in that row is hovered.
	 */
	UI_BUT_GRID = 1 << 25,
	UI_BUT_ROW = 1 << 26,
	/** Mouse is hovering left part of number button */
	UI_BUT_HOVER_LEFT = 1 << 27,
	/** Mouse is hovering right part of number button */
	UI_BUT_HOVER_RIGHT = 1 << 28,
	UI_BUT_INDETERMINATE = 1 << 29,
};

#define DRAW_FLAG(draw) ((draw) & 0xffff0000)
#define DRAW_INDX(draw) ((draw) & 0x0000ffff)

/** #uiBut->emboss */
enum {
	UI_EMBOSS_UNDEFINED = -1,
	UI_EMBOSS_EMBOSS = 0,
	UI_EMBOSS_NONE = 1,
	UI_EMBOSS_PULLDOWN = 2,
	UI_EMBOSS_NONE_OR_STATUS = 3,
};

typedef struct uiButSeprLine {
	uiBut base;

	int line;
} uiButSeprLine;

/** #uiButSeprLine->line */
enum {
	UI_BUT_LINE_VERTICAL = 1 << 0,
};

void UI_but_row_set(struct uiBut *but, int row);

/**
 * Simulate button click.
 */
void UI_but_execute(struct rContext *C, struct ARegion *region, struct uiBut *but);
void UI_but_funcN_set(struct uiBut *but, uiButHandleNFunc funcN, void *argN, void *arg2, uiButtonArgNFree free_fn, uiButtonArgNCopy copy_fn);

const char *UI_but_placeholder_get(const struct uiBut *but);

void uiButEnableFlag(struct uiBut *but, int flag);
void uiButDisableFlag(struct uiBut *but, int flag);

void uiButEnableDrawFlag(struct uiBut *but, int flag);
void uiButDisableDrawFlag(struct uiBut *but, int flag);

/** State for scroll-drawing. */
enum {
	UI_SCROLL_PRESSED = 1 << 0,
	UI_SCROLL_ARROWS = 1 << 1,
};

void UI_draw_widget_scroll(const struct uiWidgetColors *wcol, const struct rcti *rect, const struct rcti *slider, int state);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Button Data
 * \{ */

typedef struct uiButtonTypeWithPointerType {
	int button_type;
	int pointer_type;
	unsigned char bit_index;
} uiButtonTypeWithPointerType;

#ifdef __cplusplus
#	define BUTTP1(type) {type, UI_POINTER_NONE, 0}
#	define BUTTP2(btype, ptype) {btype, ptype, 0}
#	define BUTTP_EX(btype, ptype, bit) {btype, ptype, bit}
#else
#	define BUTTP1(type) (uiButtonTypeWithPointerType){.button_type = type, .pointer_type = UI_POINTER_NONE, .bit_index = 0}
#	define BUTTP2(btype, ptype) (uiButtonTypeWithPointerType){.button_type = btype, .pointer_type = ptype, .bit_index = 0}
#	define BUTTP2_EX(btype, ptype, bit) (uiButtonTypeWithPointerType){.button_type = btype, .pointer_type = ptype, .bit_index = bit}
#endif

struct uiBut *uiDefBut_RNA(struct uiBlock *block, int type, const char *str, int x, int y, int width, int height, PointerRNA *ptr, const char *propname, int index, float min, float max);
struct uiBut *uiDefAutoBut_RNA(struct uiBlock *block, struct PointerRNA *ptr, struct PropertyRNA *property, int index, const char *name, int icon, int x, int y, int width, int height);
struct uiBut *uiDefBut(struct uiBlock *block, struct uiButtonTypeWithPointerType descr, const char *str, int x, int y, int width, int height, void *pointer, float min, float max);
struct uiBut *uiDefMenuBut(struct uiBlock *block, uiMenuCreateFunc func, void *arg, const char *str, int x, int y, int width, int height);
struct uiBut *uiDefIconTextMenuBut(struct uiBlock *block, uiMenuCreateFunc func, void *arg, int icon, const char *str, int x, int y, int width, int height);
struct uiBut *uiDefIconBut(struct uiBlock *block, struct uiButtonTypeWithPointerType descr, int icon, int x, int y, int width, int height, void *pointer, float min, float max);
struct uiBut *uiDefIconTextBut(struct uiBlock *block, struct uiButtonTypeWithPointerType descr, int icon, const char *str, int x, int y, int width, int height, void *pointer, float min, float max);

void UI_but_operator_set(struct uiBut *but, struct wmOperatorType *ot, eOpCallContext opcontext, const struct PointerRNA *ptr);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Builtin UI Functions
 * \{ */

bool uiButHandleTextFunc_Integer(struct rContext *C, struct uiBut *but, const char *edit);
bool uiButHandleTextFunc_Decimal(struct rContext *C, struct uiBut *but, const char *edit);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Layout
 * \{ */

typedef struct uiLayout uiLayout;

/** #uiItem->item */
enum {
	ITEM_BUTTON = 1,
	ITEM_LAYOUT_ABSOLUTE,
	ITEM_LAYOUT_HEADER,
	ITEM_LAYOUT_ROW,
	ITEM_LAYOUT_COL,
	ITEM_LAYOUT_GRID,
	ITEM_LAYOUT_MENU,
	ITEM_LAYOUT_ROOT,
};

enum {
	LAYOUT_ALIGN_EXPAND = 0,
	LAYOUT_ALIGN_LEFT = 1,
	LAYOUT_ALIGN_CENTER = 2,
	LAYOUT_ALIGN_RIGHT = 3,
};

enum {
	UI_LAYOUT_HORIZONTAL = 0,
	UI_LAYOUT_VERTICAL = 1,
};

void UI_layout_estimate(struct uiLayout *block, int *r_w, int *r_h);
struct uiLayout *UI_block_layout(struct uiBlock *block, int dir, int type, int x, int y, int size, int padding);
struct uiLayout *UI_layout_absolute(struct uiLayout *layout, bool align);
struct uiLayout *UI_layout_row(struct uiLayout *layout, int space);
struct uiLayout *UI_layout_col(struct uiLayout *layout, int space);
struct uiLayout *UI_layout_grid(struct uiLayout *layout, int columns, bool evenr, bool evenc);
struct uiBlock *UI_layout_block(struct uiLayout *layout);
void UI_block_layout_set_current(struct uiBlock *block, struct uiLayout *layout);
void UI_block_layout_free(struct uiBlock *block);

struct uiBut *UI_layout_separator(struct uiLayout *layout, float factor, int type);
struct uiBut *UI_layout_separator_spacer(struct uiLayout *layout);
struct uiBut *UI_layout_label(struct uiLayout *layout, const char *name, int icon);
struct uiBut *UI_layout_property(struct uiLayout *layout, struct PointerRNA *ptr, const char *propname);

void UI_layout_scale_x_set(struct uiLayout *layout, float scale);
void UI_layout_scale_y_set(struct uiLayout *layout, float scale);
void UI_layout_unit_x_set(struct uiLayout *layout, float unit);
void UI_layout_unit_y_set(struct uiLayout *layout, float unit);
float UI_layout_unit_x_get(const struct uiLayout *layout);
float UI_layout_unit_y_get(const struct uiLayout *layout);
void UI_layout_fit(struct uiLayout *layout, float x, float y);

void UI_block_layout_resolve(struct uiBlock *block, int *r_x, int *r_y);

/* Templates */

void template_header(struct uiLayout *layout, struct rContext *C);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Helper Functions
 * \{ */

int ui_calc_float_precision(int precision, double value);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Handlers
 * \{ */

void UI_region_handlers_add(struct ListBase *handlers);
void UI_screen_free_active_but_highlight(struct rContext *C, struct Screen *screen);

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Icons
 * \{ */

/**
 * Draws icon with DPI scale factor.
 */
void icon_draw(float x, float y, int icon_id);
void icon_draw_alpha(float x, float y, int icon_id, float alpha);
void icon_draw_preview(float x, float y, int icon_id, float aspect, float alpha, int size);

/** \} */

#ifdef __cplusplus
}
#endif

#endif	// ED_INTERFACE_H
