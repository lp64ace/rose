#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_vector_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"

#include "UI_interface.h"
#include "UI_resource.h"

#include "KER_context.h"
#include "KER_screen.h"

#include "LIB_ghash.h"
#include "LIB_hash.h"
#include "LIB_listbase.h"
#include "LIB_math_vector.h"
#include "LIB_rect.h"
#include "LIB_string.h"
#include "LIB_string_utf.h"
#include "LIB_utildefines.h"

#include "GPU_framebuffer.h"

#include "WM_api.h"
#include "WM_draw.h"
#include "WM_handler.h"
#include "WM_window.h"

#include "interface_intern.h"

/* -------------------------------------------------------------------- */
/** \name Utility Functions
 * \{ */

ROSE_STATIC void ui_popup_block_position(wmWindow *window, ARegion *butregion, uiBut *but, uiBlock *block) {
	uiPopupBlockHandle *handle = block->handle;

	rctf butrct;
	ui_block_to_window_rctf(butregion, but->block, &butrct, &but->rect);

	if (block->rect.xmin == 0.0f && block->rect.xmax == 0.0f) {
		if (!LIB_listbase_is_empty(&block->buttons)) {
			LIB_rctf_init_minmax(&block->rect);

			LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
				LIB_rctf_union(&block->rect, &bt->rect);
			}
		}
		else {
			/* we're nice and allow empty blocks too */
			block->rect.xmin = block->rect.ymin = 0;
			block->rect.xmax = block->rect.ymax = 20;
		}
	}

	int delta = LIB_rctf_size_x(&block->rect) - LIB_rctf_size_x(&butrct);

	const float max_radius = (0.5f * WIDGET_UNIT);
	if (delta > 0 && delta < max_radius) {
		LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
			/* Only trim the right most buttons in multi-column popovers. */
			if (bt->rect.xmax == block->rect.xmax) {
				bt->rect.xmax -= delta;
			}
		}
		block->rect.xmax -= delta;
	}

	ui_block_to_window_rctf(butregion, but->block, &block->rect, &block->rect);

	const int size_x = LIB_rctf_size_x(&block->rect);
	const int size_y = LIB_rctf_size_y(&block->rect);
	const int center_x = (block->direction & UI_DIR_CENTER_X) ? size_x / 2 : 0;
	const int center_y = (block->direction & UI_DIR_CENTER_Y) ? size_y / 2 : 0;

	const int win_x = WM_window_size_x(window);
	const int win_y = WM_window_size_y(window);

	const int max_size_x = handle->sizex ? handle->sizex : size_x;
	const int max_size_y = handle->sizey ? handle->sizey : size_y;

	int dir1 = 0, dir2 = 0;

	bool left = false, right = false, top = false, down = false;

	/* check if there's space at all */
	if (butrct.xmin - max_size_x + center_x > 0.0f) {
		left = true;
	}
	if (butrct.xmax + max_size_x - center_x < win_x) {
		right = true;
	}
	if (butrct.ymin - max_size_y + center_y > 0.0f) {
		down = true;
	}
	if (butrct.ymax + max_size_y - center_y < win_y) {
		top = true;
	}

	if (top == 0 && down == 0) {
		if (butrct.ymin - max_size_y < win_y - butrct.ymax - max_size_y) {
			top = true;
		}
		else {
			down = true;
		}
	}

	dir1 = (block->direction & UI_DIR_ALL);

	if (dir1 & (UI_DIR_UP | UI_DIR_DOWN)) {
		if (dir1 & UI_DIR_LEFT) {
			dir2 = UI_DIR_LEFT;
		}
		else if (dir1 & UI_DIR_RIGHT) {
			dir2 = UI_DIR_RIGHT;
		}
		dir1 &= (UI_DIR_UP | UI_DIR_DOWN);
	}

	if ((dir2 == 0) && ELEM(dir1, UI_DIR_LEFT, UI_DIR_RIGHT)) {
		dir2 = UI_DIR_DOWN;
	}
	if ((dir2 == 0) && ELEM(dir1, UI_DIR_UP, UI_DIR_DOWN)) {
		dir2 = UI_DIR_LEFT;
	}

	/* no space at all? don't change */
	if (left || right) {
		if (dir1 == UI_DIR_LEFT && left == 0) {
			dir1 = UI_DIR_RIGHT;
		}
		if (dir1 == UI_DIR_RIGHT && right == 0) {
			dir1 = UI_DIR_LEFT;
		}
		/* this is aligning, not append! */
		if (dir2 == UI_DIR_LEFT && right == 0) {
			dir2 = UI_DIR_RIGHT;
		}
		if (dir2 == UI_DIR_RIGHT && left == 0) {
			dir2 = UI_DIR_LEFT;
		}
	}

	if (down || top) {
		if (dir1 == UI_DIR_UP && top == 0) {
			dir1 = UI_DIR_DOWN;
		}
		if (dir1 == UI_DIR_DOWN && down == 0) {
			dir1 = UI_DIR_UP;
		}
		if (dir2 == UI_DIR_UP && top == 0) {
			dir2 = UI_DIR_DOWN;
		}
		if (dir2 == UI_DIR_DOWN && down == 0) {
			dir2 = UI_DIR_UP;
		}
	}

	/* Compute offset based on direction. */
	float offset_x = 0, offset_y = 0;

	if (dir1 == UI_DIR_LEFT) {
		offset_x = (butrct.xmin - block->rect.xmax);
		if (dir2 == UI_DIR_UP) {
			offset_y = butrct.ymin - block->rect.ymin - center_y - UI_MENU_PADDING;
		}
		else {
			offset_y = butrct.ymax - block->rect.ymax + center_y + UI_MENU_PADDING;
		}
	}
	else if (dir1 == UI_DIR_RIGHT) {
		offset_x = (butrct.xmax - block->rect.xmin);
		if (dir2 == UI_DIR_UP) {
			offset_y = butrct.ymin - block->rect.ymin - center_y - UI_MENU_PADDING;
		}
		else {
			offset_y = butrct.ymax - block->rect.ymax + center_y + UI_MENU_PADDING;
		}
	}
	else if (dir1 == UI_DIR_UP) {
		offset_y = (butrct.ymax - block->rect.ymin);
		if (dir2 == UI_DIR_RIGHT) {
			offset_x = butrct.xmax - block->rect.xmax + center_x;
		}
		else {
			offset_x = butrct.xmin - block->rect.xmin - center_x;
		}
	}
	else if (dir1 == UI_DIR_DOWN) {
		offset_y = (butrct.ymin - block->rect.ymax);
		if (dir2 == UI_DIR_RIGHT) {
			offset_x = butrct.xmax - block->rect.xmax + center_x;
		}
		else {
			offset_x = butrct.xmin - block->rect.xmin - center_x;
		}
	}

	/* Center over popovers for eg. */
	if (block->direction & UI_DIR_CENTER_X) {
		offset_x += LIB_rctf_size_x(&butrct) / ((dir2 == UI_DIR_LEFT) ? 2 : -2);
	}

	/* Apply offset, buttons in window coords. */
	LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
		ui_block_to_window_rctf(butregion, but->block, &bt->rect, &bt->rect);
		LIB_rctf_translate(&bt->rect, offset_x, offset_y);
		ui_but_update(bt, false);
	}

	LIB_rctf_translate(&block->rect, offset_x, offset_y);

	/* Keep a list of these, needed for pull-down menus. */
	uiSafetyRect *saferct = MEM_callocN(sizeof(uiSafetyRect), __func__);
	saferct->parent = butrct;
	saferct->safety = block->safety;
	LIB_freelistN(&block->saferct);
	LIB_duplicatelist(&block->saferct, &but->block->saferct);
	LIB_addhead(&block->saferct, saferct);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Popup Menu Memory
 *
 * Support menu-memory, a feature that positions the cursor
 * over the previously used menu item.
 *
 * \note This is stored for each unique menu title.
 * \{ */

static uint ui_popup_string_hash(const char *str, const bool use_sep) {
	/* sometimes button contains hotkey, sometimes not, strip for proper compare */
	const char *sep = (use_sep) ? strchr(str, UI_SEP_CHAR) : NULL;
	return LIB_hash_string_ex(str, (sep) ? sep - str : -1);
}

uint ui_popup_menu_hash(const char *str) {
	return LIB_hash_string(str);
}

/* but == nullptr read, otherwise set */
static uiBut *ui_popup_menu_memory__internal(uiBlock *block, uiBut *but) {
	static uint mem[256];
	static bool first = true;

	const uint hash = block->puphash;
	const uint hash_mod = hash & 255;

	if (first) {
		/* init */
		memset(mem, -1, sizeof(mem));
		first = false;
	}

	if (but) {
		/* set */
		mem[hash_mod] = ui_popup_string_hash(but->str, but->flag & UI_HAS_SEP_CHAR);
		return NULL;
	}

	/* get */
	LISTBASE_FOREACH (uiBut *, but_iter, &block->buttons) {
		/* Prevent labels (typically headings), from being returned in the case the text
		 * happens to matches one of the menu items.
		 * Skip separators too as checking them is redundant. */
		if (ELEM(but_iter->type, UI_BTYPE_LABEL, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE)) {
			continue;
		}
		if (mem[hash_mod] == ui_popup_string_hash(but_iter->str, but_iter->flag & UI_HAS_SEP_CHAR)) {
			return but_iter;
		}
	}

	return NULL;
}

uiBut *ui_popup_menu_memory_get(uiBlock *block) {
	return ui_popup_menu_memory__internal(block, NULL);
}

void ui_popup_menu_memory_set(uiBlock *block, uiBut *but) {
	ui_popup_menu_memory__internal(block, but);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Popup Menu with Callback or String
 * \{ */

typedef struct uiPopupMenu {
	uiBlock *block;
	uiLayout *layout;
	uiBut *but;
	ARegion *butregion;

	/* Menu hash is created from this, to keep a memory of recently opened menus. */
	const char *title;

	int x;
	int y;
	bool popup;
	bool slideout;

	uiMenuCreateFunc menu_func;
	void *arg;
} uiPopupMenu;

/**
 * \param title: Optional. If set, it will be used to store recently opened menus so they can be
 *               opened with the mouse over the last chosen entry again.
 */
static void ui_popup_menu_create_block(rContext *C, uiPopupMenu *pup, const char *title, const char *block_name) {
	pup->block = UI_block_begin(C, NULL, block_name, UI_EMBOSS_PULLDOWN);

	/* A title is only provided when a Menu has a label, this is not always the case, see e.g.
	 * `VIEW3D_MT_edit_mesh_context_menu` -- this specifies its own label inside the draw function
	 * depending on vertex/edge/face mode. We still want to flag the Block (but only insert into
	 * the `puphash` if we have a title provided). Choosing an entry in a menu will still handle
	 * `puphash` later (see `button_activate_exit`) though multiple menus without a label might fight
	 * for the same storage of the menu memory. Using `idname` instead (or in combination with the
	 * label) for the hash could be investigated to solve this. */
	pup->block->flag |= UI_BLOCK_POPUP_MEMORY;
	if (title && title[0] != '\0') {
		pup->block->puphash = ui_popup_menu_hash(title);
	}
	pup->layout = UI_block_layout(pup->block, UI_LAYOUT_VERTICAL, ITEM_LAYOUT_COL, 0, 0, 200, UI_MENU_PADDING);
}

/**
 * \param title: Optional. If set, it will be used to store recently opened menus so they can be
 *               opened with the mouse over the last chosen entry again.
 */
static uiBlock *popup_block_func(rContext *C, uiPopupBlockHandle *handle, void *arg) {
	uiPopupMenu *pup = (uiPopupMenu *)(arg);

	int minwidth = 0;

	if (!pup->layout) {
		ui_popup_menu_create_block(C, pup, pup->title, __func__);

		if (pup->menu_func) {
			pup->block->handle = handle;
			pup->menu_func(C, pup->layout, pup->arg);
			pup->block->handle = NULL;
		}

		if (UI_layout_unit_x_get(pup->layout) != 0.0f) {
			minwidth = UI_layout_unit_x_get(pup->layout) * UI_UNIT_X;
		}

		pup->layout = NULL;
	}

	/* Find block minimum width. */
	if (minwidth) {
	}
	else if (pup->but) {
		/* Minimum width to enforce. */
		if (pup->but->drawstr[0] != '\0') {
			minwidth = LIB_rctf_size_x(&pup->but->rect);
		}
		else {
			/* For buttons with no text, use the minimum (typically icon only). */
			minwidth = 9 * UI_UNIT_X;
		}
	}
	else {
		minwidth = 9 * UI_UNIT_X;
	}

	/* Find block direction. */
	int direction;
	if (pup->but) {
		if (pup->block->direction != 0) {
			/* allow overriding the direction from menu_func */
			direction = pup->block->direction;
		}
		else {
			direction = UI_DIR_DOWN;
		}
	}
	else {
		direction = UI_DIR_DOWN;
	}

	bool flip = (direction == UI_DIR_DOWN);

	uiBlock *block = pup->block;

	/* in some cases we create the block before the region,
	 * so we set it delayed here if necessary */
	if (!LIB_haslink(&handle->region->uiblocks, block)) {
		UI_block_region_set(block, handle->region);
	}

	block->direction = direction;

	UI_block_layout_resolve(block, NULL, NULL);

	block->flag |= UI_BLOCK_MOVEMOUSE_QUIT;

	if (pup->popup) {
		int offset[2] = {0, 0};

		uiBut *but_activate = NULL;
		block->flag |= UI_BLOCK_LOOP;
		block->direction = direction;

		/* offset the mouse position, possibly based on earlier selection */
		if (!handle->refresh) {
			uiBut *bt;
			if ((block->flag & UI_BLOCK_POPUP_MEMORY) && (bt = ui_popup_menu_memory_get(block))) {
				/* position mouse on last clicked item, at 0.8*width of the
				 * button, so it doesn't overlap the text too much, also note
				 * the offset is negative because we are inverse moving the
				 * block to be under the mouse */
				offset[0] = -(bt->rect.xmin + 0.8f * LIB_rctf_size_x(&bt->rect));
				offset[1] = -(bt->rect.ymin + 0.5f * UI_UNIT_Y);

				if (ui_but_is_editable(bt)) {
					but_activate = bt;
				}
			}
			else {
				/* position mouse at 0.8*width of the button and below the tile
				 * on the first item */
				offset[0] = 0;
				LISTBASE_FOREACH (uiBut *, but_iter, &block->buttons) {
					offset[0] = ROSE_MIN(offset[0], -(but_iter->rect.xmin + 0.8f * LIB_rctf_size_x(&but_iter->rect)));
				}

				offset[1] = 2.1 * UI_UNIT_Y;

				LISTBASE_FOREACH(uiBut *, but_iter, &block->buttons) {
					if (ui_but_is_editable(but_iter)) {
						but_activate = but_iter;
						break;
					}
				}
			}
			copy_v2_v2_int(handle->prev_bounds_offset, offset);
		}
		else {
			copy_v2_v2_int(offset, handle->prev_bounds_offset);
		}

		/* in rare cases this is needed since moving the popup
		 * to be within the window bounds may move it away from the mouse,
		 * This ensures we set an item to be active. */
		if (but_activate) {
			ARegion *region = CTX_wm_region(C);
			if (region && region->regiontype == RGN_TYPE_TOOLS && but_activate->block && (but_activate->block->flag & UI_BLOCK_POPUP_HOLD)) {
				/* In Toolbars, highlight the button with select color. */
				but_activate->flag |= UI_SELECT_DRAW;
			}
			// button_activate_over(C, handle->region, but_activate);
		}

		block->minbounds = minwidth;
		UI_block_bounds_set_menu(block, 1, offset);
	}
	else {
		/* for a header menu we set the direction automatic */
		if (!pup->slideout && flip) {
			ARegion *region = CTX_wm_region(C);
			if (region) {
				if (ELEM(region->regiontype, RGN_TYPE_HEADER, RGN_TYPE_FOOTER)) {
					if (RGN_ALIGN_ENUM_FROM_MASK(region->alignment) == RGN_ALIGN_BOTTOM) {
						block->direction = UI_DIR_UP;
					}
				}
			}
		}

		block->minbounds = minwidth;
		UI_block_bounds_set_text(block, 3.0f * UI_UNIT_X);
	}

	/* if menu slides out of other menu, override direction */
	if (pup->slideout) {
		block->direction = UI_DIR_RIGHT;
	}

	return pup->block;
}

static void popup_block_free_arg(void *pup) {
	MEM_freeN((uiPopupMenu *)pup);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Menu Block Creation
 * \{ */

ROSE_STATIC void ui_block_region_draw(rContext *C, ARegion *region) {
	ED_region_clear(C, region, TH_BACK);

	UI_blocklist_draw(C, region);
}

ROSE_STATIC void ui_popup_block_clip(wmWindow *window, uiBlock *block) {
	const float xmin_orig = block->rect.xmin;
	const int margin = UI_SCREEN_MARGIN;

	const int win_size[2] = {
		WM_window_size_x(window),
		WM_window_size_y(window),
	};

	/* shift to left if outside of view */
	if (block->rect.xmax > win_size[0] - margin) {
		const float xofs = win_size[0] - margin - block->rect.xmax;
		block->rect.xmin += xofs;
		block->rect.xmax += xofs;
	}
	/* shift menus to right if outside of view */
	if (block->rect.xmin < margin) {
		const float xofs = (margin - block->rect.xmin);
		block->rect.xmin += xofs;
		block->rect.xmax += xofs;
	}

	block->rect.ymin = ROSE_MAX(block->rect.ymin, margin);
	block->rect.ymax = ROSE_MIN(block->rect.ymax, win_size[1] - UI_POPUP_MENU_TOP);

	/* ensure menu items draw inside left/right boundary */
	const float xofs = block->rect.xmin - xmin_orig;
	LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
		bt->rect.xmin += xofs;
		bt->rect.xmax += xofs;
	}
}

ROSE_STATIC void ui_popup_block_remove(rContext *C, uiPopupBlockHandle *handle) {
	wmWindow *ctx_win = CTX_wm_window(C);
	ScrArea *ctx_area = CTX_wm_area(C);
	ARegion *ctx_region = CTX_wm_region(C);

	Screen *screen = WM_window_get_active_screen(ctx_win);

	WindowManager *wm = CTX_wm_manager(C);
	wmWindow *win = ctx_win;

	if (!LIB_haslink(&screen->regionbase, handle->region)) {
		LISTBASE_FOREACH(wmWindow *, win_iter, &wm->windows) {
			screen = WM_window_get_active_screen(win_iter);
			if (LIB_haslink(&screen->regionbase, handle->region)) {
				win = win_iter;
				break;
			}
		}
	}

	ROSE_assert(win && screen);

	CTX_wm_window_set(C, win);
	ui_region_temp_remove(C, screen, handle->region);

	CTX_wm_window_set(C, ctx_win);
	CTX_wm_area_set(C, ctx_area);
	CTX_wm_region_set(C, ctx_region);

	/* reset to region cursor (only if there's not another menu open) */
	if (LIB_listbase_is_empty(&screen->regionbase)) {
		win->flag |= WINDOW_TAG_MOUSE_CURSOR;
	}
}

ROSE_STATIC uiBlock *ui_popup_block_refresh(rContext *C, uiPopupBlockHandle *handle, ARegion *butregion, uiBut *but) {
	const int margin = 0.6 * WIDGET_UNIT;
	wmWindow *window = CTX_wm_window(C);
	ARegion *region = handle->region;

	uiBlock *block_old = (uiBlock *)region->uiblocks.first;

	handle->refresh = (block_old != NULL);

	uiBlock *block = NULL;
	if (!block) {
		if (handle->popup_create_vars.block_create_func) {
			block = handle->popup_create_vars.block_create_func(C, region, but, handle->popup_create_vars.arg);

			handle->sizex = region->sizex;
			handle->sizey = region->sizey;
		}
		else {
			block = handle->popup_create_vars.handle_create_func(C, handle, handle->popup_create_vars.arg);
		}
	}

	if (block->handle) {
		memcpy(block->handle, handle, sizeof(uiPopupBlockHandle));
		MEM_freeN(handle);
		handle = block->handle;
	}
	else {
		block->handle = handle;
	}

	if (but == NULL) {
		block->flag |= UI_BLOCK_POPUP;
	}

	block->flag |= UI_BLOCK_LOOP;
	block->oldblock = NULL;

	if (!block->closed) {
		UI_block_end_ex(C, block, handle->popup_create_vars.event_xy, handle->popup_create_vars.event_xy);
	}

	if (but) {
		block->aspect = but->block->aspect;
		ui_popup_block_position(window, butregion, but, block);
		handle->direction = block->direction;
	}
	else {
		/* Keep a list of these, needed for pull-down menus. */
		uiSafetyRect *saferct = MEM_callocN(sizeof(uiSafetyRect), __func__);
		saferct->safety = block->safety;
		LIB_addhead(&block->saferct, saferct);
	}

	 /* Add an offset to draw the popover arrow. */
	if ((block->flag & UI_BLOCK_POPOVER) && ELEM(block->direction, UI_DIR_UP, UI_DIR_DOWN)) {
		/* Keep sync with 'ui_draw_popover_back_impl'. */
		const float unit_size = WIDGET_UNIT / block->aspect;
		const float unit_half = unit_size * (block->direction == UI_DIR_DOWN ? 0.5 : -0.5);

		UI_block_translate(block, 0, -unit_half);
	}

	/* clip block with window boundary */
	ui_popup_block_clip(window, block);

	/* region has to be bigger than the block, for shadow. */
	region->winrct.xmin = block->rect.xmin - margin;
	region->winrct.xmax = block->rect.xmax + margin;
	region->winrct.ymin = block->rect.ymin - margin;
	region->winrct.ymax = block->rect.ymax + margin;

	switch (block->direction) {
		case UI_DIR_LEFT: {
			if (handle->sizex) {
				region->winrct.xmax = region->winrct.xmin + handle->sizex;
			}
		} break;
		case UI_DIR_RIGHT: {
			if (handle->sizex) {
				region->winrct.xmin = region->winrct.xmax - handle->sizex;
			}
		} break;
		case UI_DIR_UP: {
			if (handle->sizey) {
				region->winrct.ymax = region->winrct.ymin + handle->sizey;
			}
		} break;
		case UI_DIR_DOWN: {
			if (handle->sizey) {
				region->winrct.ymin = region->winrct.ymax - handle->sizey;
			}
		} break;
	}

	handle->direction = block->direction;

	UI_block_translate(block, -region->winrct.xmin, -region->winrct.ymin);

	if (block_old) {
		block->oldblock = block_old;
		UI_blocklist_free_inactive(C, region);
	}

	ED_region_floating_init(region);
	ED_region_update_rect(region);

	WM_get_projection_matrix(block->winmat, &region->winrct);

	ED_region_tag_redraw(region);
	ED_region_update_rect(region);

	return block;
}

ROSE_STATIC void ui_block_region_refresh(rContext *C, ARegion *region) {
	ROSE_assert(region->regiontype == RGN_TYPE_TEMPORARY);

	ScrArea *prev_area = CTX_wm_area(C);
	ARegion *prev_region = CTX_wm_region(C);

	LISTBASE_FOREACH_MUTABLE(uiBlock *, block, &region->uiblocks) {
		uiPopupBlockHandle *handle = block->handle;

		if (handle->context.area) {
			CTX_wm_area_set(C, handle->context.area);
		}
		if (handle->context.region) {
			CTX_wm_region_set(C, handle->context.region);
		}

		ui_popup_block_refresh(C, handle, handle->popup_create_vars.butregion, handle->popup_create_vars.but);
	}

	CTX_wm_region_set(C, prev_region);
	CTX_wm_area_set(C, prev_area);
}

uiPopupBlockHandle *ui_popup_block_create(rContext *C, ARegion *butregion, uiBut *but, uiBlockCreateFunc block_create_fn, uiBlockHandleCreateFunc handle_create_fn, void *arg, uiButtonArgNFree arg_free, const bool refresh) {
	wmWindow *window = CTX_wm_window(C);

	WM_cursor_set(window, WM_CURSOR_DEFAULT);

	uiPopupBlockHandle *handle = MEM_callocN(sizeof(uiPopupBlockHandle), "uiPopupBlockHandle");

	handle->context.area = CTX_wm_area(C);
	handle->context.region = CTX_wm_region(C);
	handle->context.refresh = refresh;

	handle->popup_create_vars.block_create_func = block_create_fn;
	handle->popup_create_vars.handle_create_func = handle_create_fn;
	handle->popup_create_vars.arg = arg;
	handle->popup_create_vars.arg_free_func = arg_free;
	handle->popup_create_vars.but = but;
	handle->popup_create_vars.butregion = but ? butregion : NULL;
	copy_v2_v2_int(handle->popup_create_vars.event_xy, window->event_state->mouse_xy);

	ARegion *region = ui_region_temp_add(CTX_wm_screen(C));
	handle->region = region;

	static ARegionType type;
	memset(&type, 0, sizeof(ARegionType));
	type.draw = ui_block_region_draw;
	type.layout = ui_block_region_refresh;
	type.regionid = RGN_TYPE_TEMPORARY;
	region->type = &type;

	UI_region_handlers_add(&region->handlers);

	ARegion *region_popup_prev = NULL;
	if (refresh) {
		region_popup_prev = CTX_wm_region_popup(C);
		CTX_wm_region_popup_set(C, region);
	}

	uiBlock *block = ui_popup_block_refresh(C, handle, butregion, but);
	handle = block->handle;

	if (refresh) {
		CTX_wm_region_popup_set(C, region_popup_prev);
	}

	return handle;
}

uiPopupBlockHandle *ui_popup_menu_create(rContext *C, ARegion *butregion, uiBut *but, uiMenuCreateFunc menu_func, void *arg) {
	wmWindow *window = CTX_wm_window(C);

	uiPopupMenu *pup = MEM_callocN(sizeof(uiPopupMenu), "uiPopupMenu");
	pup->title = NULL;
	pup->menu_func = menu_func;
	pup->arg = arg;
	if (but) {
		pup->slideout = ui_block_is_menu(but->block);
		pup->but = but;

		if (but->type == UI_BTYPE_PULLDOWN) {
		}
	}

	if (!but) {
		pup->x = window->event_state->mouse_xy[0];
		pup->y = window->event_state->mouse_xy[1];
		pup->popup = true;
	}

	uiPopupBlockHandle *handle = ui_popup_block_create(C, butregion, but, NULL, popup_block_func, pup, popup_block_free_arg, false);

	if (!but) {
		handle->popup = true;

		// ui_popup_handlers_add(C, &window->modalhandlers, handle, 0);
		ROSE_assert_unreachable();
		WM_event_add_mouse_move(window);
	}

	return handle;
}

void ui_popup_block_free(rContext *C, uiPopupBlockHandle *handle) {
	bool is_submenu = false;

	/* If this popup is created from a popover which does NOT have keep-open flag set,
	 * then close the popover too. We could extend this to other popup types too. */
	ARegion *region = handle->popup_create_vars.butregion;
	if (region != NULL) {
		LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
			if (block->handle && (block->flag & UI_BLOCK_POPOVER) && (block->flag & UI_BLOCK_KEEP_OPEN) == 0) {
				uiPopupBlockHandle *menu = block->handle;
				menu->menuretval = RETURN_OK;
			}

			if (ui_block_is_menu(block)) {
				is_submenu = true;
			}
		}
	}

	/* Clear the status bar text that is set when opening a menu. */
	if (!is_submenu) {
	}

	if (handle->popup_create_vars.arg_free_func) {
		handle->popup_create_vars.arg_free_func(handle->popup_create_vars.arg);
	}

	ui_popup_block_remove(C, handle);

	MEM_freeN(handle);
}

/** \} */
