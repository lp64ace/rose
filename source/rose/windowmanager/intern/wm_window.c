#include "MEM_guardedalloc.h"

#include "DRW_cache.h"

#include "ED_screen.h"

#include "KER_layer.h"
#include "KER_lib_id.h"
#include "KER_main.h"
#include "KER_screen.h"
#include "KER_scene.h"

#include "WM_api.h"
#include "WM_draw.h"
#include "WM_handler.h"
#include "WM_window.h"

#include "GPU_context.h"

#include "LIB_listbase.h"
#include "LIB_rect.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "RFT_api.h"

#include <GTK_api.h>

/* -------------------------------------------------------------------- */
/** \name Create/Destroy Methods
 * \{ */

ROSE_STATIC void wm_window_ensure_event_state(wmWindow *window) {
	if (window->event_state) {
		return;
	}

	window->event_state = MEM_callocN(sizeof(wmEvent), "wmWindow::event_state");
}

ROSE_STATIC void wm_window_ensure_winid(WindowManager *wm, wmWindow *window) {
	int winid = 1;
	LISTBASE_FOREACH(wmWindow *, other, &wm->windows) {
		if (window != other && other->winid <= winid) {
			winid = other->winid + 1;
		}
	}
	window->winid = winid;
}

ROSE_STATIC void wm_window_tiny_window_ensure(WindowManager *wm, wmWindow *window, const char *name, int width, int height) {
	if (window->handle) {
		return;
	}
	wm_window_clear_drawable(wm);

	window->handle = GTK_create_window_ex(wm->handle, name, width, height, GTK_STATE_HIDDEN);
	ROSE_assert(window->handle);

	window->context = GPU_context_create(window->handle, NULL);

	/** Windows have the habbit of setting the swap interval to one by default. */
	GTK_window_set_swap_interval(window->handle, 0);
	GTK_window_pos(window->handle, &window->posx, &window->posy);
	GTK_window_size(window->handle, &window->sizex, &window->sizey);
	GTK_window_show(window->handle);
}

ROSE_STATIC void wm_window_draw_window_destroy(WindowManager *wm, wmWindow *window) {
	DRW_global_cache_free();
	RFT_cache_clear();
}

ROSE_STATIC void wm_window_tiny_window_destroy(WindowManager *wm, wmWindow *window) {
	if (!window->handle) {
		return;
	}

	if (window->context) {
		GTK_window_make_context_current(window->handle);
		GPU_context_active_set(window->context);
		/**
		 * We are destroying a drawing context, this could be the last one but 
		 * it could also own batches within the DRAW module, reset them!
		 */
		wm_window_draw_window_destroy(wm, window);
		GPU_context_discard(window->context);
		window->context = NULL;
	}
	wm->windrawable = NULL;

	GTK_window_free(wm->handle, window->handle);
	window->handle = NULL;
}

ROSE_INLINE wmWindow *wm_window_new(rContext *C, wmWindow *parent, const char *name, int width, int height) {
	WindowManager *wm = CTX_wm_manager(C);
	wmWindow *window = MEM_callocN(sizeof(wmWindow), "wmWindow");
	window->parent = parent;
	wm_window_tiny_window_ensure(wm, window, name, width, height);
	wm_window_ensure_winid(wm, window);
	wm_window_ensure_event_state(window);
	LIB_addtail(&wm->windows, window);
	return window;
}

wmWindow *WM_window_open(rContext *C, const char *name, int space_type, bool temp) {
	Main *main = CTX_data_main(C);
	WindowManager *wm = CTX_wm_manager(C);
	
	wmWindow *parent = CTX_wm_window(C);
	wmWindow *window = NULL;

	LISTBASE_FOREACH(wmWindow *, win_iter, &wm->windows) {
		if (win_iter->handle) {
			continue;
		}

		Screen *screen = WM_window_get_active_screen(win_iter);
		if (screen && screen->temp && LIB_listbase_is_single(&screen->areabase)) {
			window = win_iter;
			break;
		}
	}
	
	if (!window) {
		if (!parent) {
			window = wm_window_new(C, parent, name, 1600, 900);
		}
		else {
			window = wm_window_new(C, parent, name, 1024, 768);
		}

		rcti rect;
		LIB_rcti_init(&rect, 0, window->sizex, 0, window->sizey);

		window->screen = ED_screen_add(main, name, &rect);
	}
	
	wm_window_tiny_window_ensure(wm, window, name, window->sizex, window->sizey);

	wmKeyMap *keymap;

	keymap = WM_keymap_ensure(wm->runtime->defaultconf, "Screen Editing", SPACE_EMPTY, RGN_TYPE_WINDOW);
	WM_event_add_keymap_handler(&window->handlers, keymap);

	keymap = WM_keymap_ensure(wm->runtime->defaultconf, "Window", SPACE_EMPTY, RGN_TYPE_WINDOW);
	WM_event_add_keymap_handler(&window->handlers, keymap);
	
	Screen *screen = WM_window_get_active_screen(window);

	CTX_wm_window_set(C, window);
	CTX_wm_screen_set(C, screen);

	if (space_type != SPACE_EMPTY) {
		/* Ensure it shows the right space-type editor. */
		ScrArea *area = (ScrArea *)(screen->areabase.first);
		CTX_wm_area_set(C, area);
		ED_area_newspace(C, area, space_type);
		CTX_wm_area_set(C, NULL);
	}
	
	/** Update the screen to be temporary if set! */
	screen->temp = temp;

	screen->do_refresh = true;

	if (parent) {
		CTX_wm_window_set(C, parent);
		CTX_wm_screen_set(C, WM_window_get_active_screen(parent));
	}
	else {
		CTX_wm_window_set(C, NULL);
		CTX_wm_screen_set(C, NULL);
	}

	return window;
}

/**
 * Properly closes the window by clearing all draw buffers from the screen regions.
 * This is achieved by calling #WM_window_screen_set and setting the screen to NULL.
 *
 * Attempting to delete a #Main database while it is in use by an active window will fail.
 * Deleting data blocks with active windows is prohibited because draw buffers, owned by the windows,
 * require active graphics contexts to be properly released.
 *
 * Note: Kernel code does not handle GPU contexts, #WM_window_free does not handle draw buffers either.
 */
void WM_window_close(rContext *C, wmWindow *window, bool do_free) {
	WindowManager *wm = CTX_wm_manager(C);

	CTX_wm_window_set(C, window);
	WM_event_remove_handlers(C, &window->handlers);
	WM_event_remove_handlers(C, &window->modalhandlers);

	LISTBASE_FOREACH_MUTABLE(wmWindow *, iter, &wm->windows) {
		if (iter != window && iter->parent == window) {
			WM_window_close(C, iter, true);
		}
	}

	Screen *screen = WM_window_get_active_screen(window);
	if (!do_free && screen->temp) {
		wm_window_make_drawable(wm, window);
		ED_screen_exit(C, window, screen);
		wm_window_tiny_window_destroy(wm, window);
		wm_window_clear_drawable(wm);
	}
	else {
		WM_window_set_active_screen(C, window, NULL);
		WM_window_free(wm, window);
	}

	CTX_wm_window_set(C, NULL);

	if (LIB_listbase_is_empty(&wm->windows)) {
		WM_exit(C);
	}
}

void wm_window_timers_delete_removed(WindowManager *wm) {
	LISTBASE_FOREACH_MUTABLE(wmTimer *, wt, &wm->runtime->timers) {
		if ((wt->flag & WM_TIMER_TAGGED_FOR_REMOVAL) == 0) {
			continue;
		}

		LIB_remlink(&wm->runtime->timers, wt);
		MEM_freeN(wt);
	}
}

/** Do not call this for active windows since it will not delete the screen draw buffers. */
void WM_window_free(WindowManager *wm, wmWindow *window) {
	/**
	 * First and foremost we remove this window from the window list,
	 * since we do not want to handle events for this window anymore since we are shuting it down.
	 *
	 * Otherwise, the call to #GTK_window_free later on would trigger a new event,
	 * that would call this function again!
	 */
	LIB_remlink(&wm->windows, window);

	KER_screen_area_map_free(&window->global_areas);

	LISTBASE_FOREACH_MUTABLE(wmTimer *, wt, &wm->runtime->timers) {
		if (wt->flag & WM_TIMER_TAGGED_FOR_REMOVAL) {
			continue;
		}
		if (wt->window == window) {
			WM_event_timer_remove(wm, window, wt);
		}
	}
	wm_window_timers_delete_removed(wm);

	if (window->handle) {
		wm_window_tiny_window_destroy(wm, window);
	}
	/**
	 * TODO(@lp64ace): `window->event_last_handled` is freed by #wm_event_free_all,
	 * maybe this should be freed there too?
	 */
	if (window->event_state) {
		MEM_freeN(window->event_state);
	}

	wm_event_free_all(window);

	MEM_freeN(window);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Window Cursor
 * \{ */

static RCursor *RoseCursor[WM_CURSOR_NUM] = {0};

void WM_init_cursor_data(void) {
	/* WM_CURSOR_N_ARROW */
	do {
		/* clang-format off */
		static char n_bitmap[] = {
			0x00, 0x00, 0x80, 0x00, 0xc0, 0x01, 0xe0, 0x03, 
			0xf0, 0x07, 0xf8, 0x0f, 0x7c, 0x1f, 0x3e, 0x3e, 
			0x1c, 0x1c, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 
			0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		};

		static char n_mask[] = {
			0x80, 0x00, 0xc0, 0x01, 0xe0, 0x03, 0xf0, 0x07, 
			0xf8, 0x0f, 0xfc, 0x1f, 0xfe, 0x3f, 0x7f, 0x7f, 
			0x3e, 0x3e, 0x1c, 0x1c, 0x08, 0x08, 0x00, 0x00, 
			0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		};
		/* clang-format on */

		static RCursor NArrowCursor = {
			n_bitmap,
			n_mask,
			7,
			5,
		};

		RoseCursor[WM_CURSOR_N_ARROW] = &NArrowCursor;
	} while (false);

	/* WM_CURSOR_E_ARROW */
	do {
		/* clang-format off */
		static char e_bitmap[] = {
			0x00, 0x00, 0x00, 0x01, 0x80, 0x03, 0xc0, 0x07, 
			0x80, 0x0f, 0x00, 0x1f, 0x00, 0x3e, 0x00, 0x7c, 
			0x00, 0x3e, 0x00, 0x1f, 0x80, 0x0f, 0xc0, 0x07, 
			0x80, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
		};

		static char e_mask[] = {
			0x00, 0x01, 0x80, 0x03, 0xc0, 0x07, 0xe0, 0x0f, 
			0xc0, 0x1f, 0x80, 0x3f, 0x00, 0x7f, 0x00, 0xfe, 
			0x00, 0x7f, 0x80, 0x3f, 0xc0, 0x1f, 0xe0, 0x0f, 
			0xc0, 0x07, 0x80, 0x03, 0x00, 0x01, 0x00, 0x00,
		};
		/* clang-format on */

		static RCursor EArrowCursor = {
			e_bitmap,
			e_mask,
			10,
			7,
		};

		RoseCursor[WM_CURSOR_E_ARROW] = &EArrowCursor;
	} while (false);

	/* WM_CURSOR_E_ARROW */
	do {
		/* clang-format off */
		static char w_bitmap[] = {
			0x00, 0x00, 0x80, 0x00, 0xc0, 0x01, 0xe0, 0x03, 
			0xf0, 0x01, 0xf8, 0x00, 0x7c, 0x00, 0x3e, 0x00, 
			0x7c, 0x00, 0xf8, 0x00, 0xf0, 0x01, 0xe0, 0x03, 
			0xc0, 0x01, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00,
		};

		static char w_mask[] = {
			0x80, 0x00, 0xc0, 0x01, 0xe0, 0x03, 0xf0, 0x07, 
			0xf8, 0x03, 0xfc, 0x01, 0xfe, 0x00, 0x7f, 0x00, 
			0xfe, 0x00, 0xfc, 0x01, 0xf8, 0x03, 0xf0, 0x07, 
			0xe0, 0x03, 0xc0, 0x01, 0x80, 0x00, 0x00, 0x00,
		};
		/* clang-format on */

		static RCursor WArrowCursor = {
			w_bitmap,
			w_mask,
			5,
			7,
		};

		RoseCursor[WM_CURSOR_W_ARROW] = &WArrowCursor;
	} while (false);

	/* WM_CURSOR_NS_ARROW */
	do {
		/* clang-format off */
		static char ns_bitmap[] = {
			0x00, 0x00, 0x80, 0x00, 0xc0, 0x01, 0xe0, 0x03, 
			0xf0, 0x07, 0x80, 0x00, 0x80, 0x00, 0x80, 0x00, 
			0x80, 0x00, 0x80, 0x00, 0x80, 0x00, 0xf0, 0x07, 
			0xe0, 0x03, 0xc0, 0x01, 0x80, 0x00, 0x00, 0x00,
		};

		static char ns_mask[] = {
			0x80, 0x00, 0xc0, 0x01, 0xe0, 0x03, 0xf0, 0x07, 
			0xf8, 0x0f, 0xfc, 0x1f, 0xc0, 0x01, 0xc0, 0x01, 
			0xc0, 0x01, 0xc0, 0x01, 0xfc, 0x1f, 0xf8, 0x0f, 
			0xf0, 0x07, 0xe0, 0x03, 0xc0, 0x01, 0x80, 0x00,
		};
		/* clang-format on */

		static RCursor NSArrowCursor = {
			ns_bitmap,
			ns_mask,
			7,
			7,
		};

		RoseCursor[WM_CURSOR_Y_MOVE] = &NSArrowCursor;
		RoseCursor[WM_CURSOR_NS_ARROW] = &NSArrowCursor;
	} while (false);

	/* WM_CURSOR_EW_ARROW */
	do {
		/* clang-format off */
		static char ew_bitmap[] = {
			0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
			0x10, 0x08, 0x18, 0x18, 0x1c, 0x38, 0xfe, 0x7f, 
			0x1c, 0x38,  0x18, 0x18, 0x10, 0x08, 0x00, 0x00, 
			0x00, 0x00, 0x00,  0x00, 0x00, 0x00, 0x00, 0x00,
		};

		static char ew_mask[] = {
			0x00, 0x00, 0x00, 0x00, 0x20, 0x04, 0x30, 0x0c, 
			0x38, 0x1c, 0x3c, 0x3c, 0xfe, 0x7f, 0xff, 0xff, 
			0xfe, 0x7f, 0x3c, 0x3c, 0x38, 0x1c, 0x30, 0x0c, 
			0x20, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		};
		/* clang-format on */

		static RCursor EWArrowCursor = {
			ew_bitmap,
			ew_mask,
			7,
			7,
		};

		RoseCursor[WM_CURSOR_X_MOVE] = &EWArrowCursor;
		RoseCursor[WM_CURSOR_EW_ARROW] = &EWArrowCursor;
	} while (false);

	/* WM_CURSOR_CROSS */
	do {
		/* clang-format off */
		static char cross_bitmap[] = {
			0x00, 0x00, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 
			0x80, 0x01, 0x80, 0x01, 0x00, 0x00, 0x3e, 0x7c, 
			0x3e, 0x7c, 0x00, 0x00, 0x80, 0x01, 0x80, 0x01, 
			0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x00, 0x00,
		};

		static char cross_mask[] = {
			0xc0, 0x03, 0xc0, 0x03, 0xc0, 0x03, 0xc0, 0x03, 
			0xc0, 0x03, 0xc0, 0x03, 0x7f, 0xfe, 0x7f, 0xfe, 
			0x7f, 0xfe, 0xff, 0xff, 0xc0, 0x03, 0xc0, 0x03, 
			0xc0, 0x03, 0xc0, 0x03, 0xc0, 0x03, 0xc0, 0x03,
		};
		/* clang-format on */

		static RCursor CrossCursor = {
			cross_bitmap,
			cross_mask,
			7,
			7,
		};

		RoseCursor[WM_CURSOR_EDIT] = &CrossCursor;
		RoseCursor[WM_CURSOR_CROSS] = &CrossCursor;
	} while (false);

	/* WM_CURSOR_STOP */
	do {
		/* clang-format off */
		static char stop_bitmap[] = {
			0x00, 0x00, 0xe0, 0x07, 0xf8, 0x1f, 0x1c, 0x3c, 
			0x3c, 0x30, 0x76, 0x70, 0xe6, 0x60, 0xc6, 0x61, 
			0x86, 0x63, 0x06, 0x67, 0x0e, 0x6e, 0x0c, 0x3c, 
			0x3c, 0x38, 0xf8, 0x1f, 0xe0, 0x07, 0x00, 0x00,
		};

		static char stop_mask[] = {
			0xe0, 0x07, 0xf8, 0x1f, 0xfc, 0x3f, 0xfe, 0x7f, 
			0x7e, 0x7c, 0xff, 0xf8, 0xff, 0xf1, 0xef, 0xf3, 
			0xcf, 0xf7, 0x8f, 0xff, 0x1f, 0xff, 0x3e, 0x7e, 
			0xfe, 0x7f, 0xfc, 0x3f, 0xf8, 0x1f, 0xe0, 0x07,
		};
		/* clang-format on */

		static RCursor StopCursor = {
			stop_bitmap,
			stop_mask,
			7,
			7,
		};

		RoseCursor[WM_CURSOR_STOP] = &StopCursor;
	} while (false);

	/* WM_CURSOR_SWAP_AREA */
	do {
		/* clang-format off */
		static char swap_bitmap[] = {
			0xc0, 0xff, 0x40, 0x80, 0x40, 0xbc, 0x40, 0xb8, 
			0x40, 0xb8, 0x40, 0xa4, 0x00, 0x82, 0xfe, 0x81, 
			0x7e, 0x81, 0xbe, 0xfd, 0xda, 0x01, 0xe2, 0x01, 
			0xe2, 0x01, 0xc2, 0x01, 0xfe, 0x01, 0x00, 0x00,
		};

		static char swap_mask[] = {
			0xc0, 0xff, 0xc0, 0xff, 0xc0, 0xff, 0xc0, 0xff, 
			0xc0, 0xff, 0xc0, 0xff, 0xff, 0xff, 0xff, 0xff, 
			0xff, 0xff, 0xff, 0xff, 0xff, 0x03, 0xff, 0x03, 
			0xff, 0x03, 0xff, 0x03, 0xff, 0x03, 0xff, 0x03,
		};
		/* clang-format on */

		static RCursor SwapCursor = {
			swap_bitmap,
			swap_mask,
			7,
			7,
		};

		RoseCursor[WM_CURSOR_SWAP_AREA] = &SwapCursor;
	} while (false);

	/* WM_CURSOR_H_SPLIT */
	do {
		/* clang-format off */
		static char hsplit_bitmap[] = {
			0x00, 0x00, 0x80, 0x01, 0xc0, 0x03, 0x60, 0x06, 
			0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 
			0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
			0x60, 0x06, 0xc0, 0x03, 0x80, 0x01, 0x00, 0x00,
		};

		static char hsplit_mask[] = {
			0x80, 0x01, 0xc0, 0x03, 0xe0, 0x07, 0xf0, 0x0f, 
			0x60, 0x06, 0x01, 0x80, 0xff, 0xff, 0xff, 0xff, 
			0xff, 0xff, 0xff, 0xff, 0x01, 0x80, 0x60, 0x06, 
			0xf0, 0x0f, 0xe0, 0x07, 0xc0, 0x03, 0x80, 0x01,
		};
		/* clang-format on */

		static RCursor HSplitCursor = {
			hsplit_bitmap,
			hsplit_mask,
			7,
			7,
		};

		RoseCursor[WM_CURSOR_H_SPLIT] = &HSplitCursor;
	} while (false);

	/* WM_CURSOR_V_SPLIT */
	do {
		/* clang-format off */
		static char visplit_bitmap[] = {
			0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 
			0x80, 0x01, 0x88, 0x11, 0x8c, 0x31, 0x86, 0x61, 
			0x86, 0x61, 0x8c, 0x31, 0x88, 0x11, 0x80, 0x01, 
			0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
		};

		static char visplit_mask[] = {
			0xe0, 0x07, 0xc0, 0x03, 0xc0, 0x03, 0xc0, 0x03, 
			0xc8, 0x13, 0xdc, 0x3b, 0xde, 0x7b, 0xcf, 0xf3, 
			0xcf, 0xf3, 0xde, 0x7b, 0xdc, 0x3b, 0xc8, 0x13, 
			0xc0, 0x03, 0xc0, 0x03, 0xc0, 0x03, 0xe0, 0x07,
		};
		/* clang-format on */

		static RCursor VSplitCursor = {
			visplit_bitmap,
			visplit_mask,
			7,
			7,
		};

		RoseCursor[WM_CURSOR_V_SPLIT] = &VSplitCursor;
	} while (false);
}

ROSE_INLINE int convert_to_native_standard_cursor(int shape) {
#define CONVERT(from, to) case from: return to

	switch (shape) {
		CONVERT(WM_CURSOR_DEFAULT, GTK_CURSOR_DEFAULT);
		CONVERT(WM_CURSOR_WAIT, GTK_CURSOR_WAIT);
		CONVERT(WM_CURSOR_HELP, GTK_CURSOR_HELP);
		CONVERT(WM_CURSOR_TEXT, GTK_CURSOR_TEXT);
	}

	return GTK_CURSOR_CUSTOM;
}

void WM_cursor_set(wmWindow *window, int cursor) {
	if (window == NULL) {
		return; // Can't set custom cursor before window init.
	}

	if (cursor == WM_CURSOR_NONE) {
		GTK_cursor_show(window->handle, false);
		return;
	}

	GTK_cursor_show(window->handle, true);

	if (window->cursor == cursor) {
		return; // Cursor is already set
	}

	window->cursor = cursor;

	int native = convert_to_native_standard_cursor(cursor);
	if (native != GTK_CURSOR_CUSTOM) {
		GTK_cursor_set(window->handle, native);
	}
	else {
		RCursor *rcursor = RoseCursor[cursor];
		if (rcursor) {
			/* Use custom bitmap cursor. */
			GTK_cursor_custom_set(window->handle, rcursor->bitmap, rcursor->mask, 16, 16, rcursor->hotx, rcursor->hoty);
		}
		else {
			/* Fallback to default cursor if no bitmap found. */
			GTK_cursor_set(window->handle, GTK_CURSOR_DEFAULT);
		}
	}
}

bool WM_cursor_set_from_tool(wmWindow *window, ScrArea *area, ARegion *region) {
	if (region && (region->regiontype != RGN_TYPE_WINDOW)) {
		return false;
	}

	/** No-op */

	return false;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Window Screen
 * \{ */

void WM_window_set_active_screen(rContext *C, wmWindow *window, Screen *screen) {
	if (window->screen == screen) {
		return;
	}
	WindowManager *wm = CTX_wm_manager(C);

	wm_window_make_drawable(wm, window);

	if (window->screen) {
		ED_screen_exit(C, window, window->screen);
		id_us_rem((ID *)window->screen);
	}
	window->screen = screen;
	if (window->screen) {
		id_us_add((ID *)window->screen);
		ED_screen_refresh(wm, window);
	}
}
Screen *WM_window_get_active_screen(const wmWindow *window) {
	return window->screen;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Query Methods
 * \{ */

int WM_window_size_x(const struct wmWindow *window) {
	return window->sizex;
}

int WM_window_size_y(const struct wmWindow *window) {
	return window->sizey;
}

void WM_window_rect_calc(const wmWindow *window, rcti *r_rect) {
	LIB_rcti_init(r_rect, 0, WM_window_size_x(window), 0, WM_window_size_y(window));
}

void WM_window_screen_rect_calc(const wmWindow *window, rcti *r_rect) {
	WM_window_rect_calc(window, r_rect);
	LISTBASE_FOREACH(ScrArea *, global_area, &window->global_areas.areabase) {
		int height = ED_area_global_size_y(global_area) - 1;

		if ((global_area->global->flag & GLOBAL_AREA_IS_HIDDEN) != 0) {
			continue;
		}

		switch (global_area->global->alignment) {
			case GLOBAL_AREA_ALIGN_TOP: {
				r_rect->ymax -= height;
			} break;
			case GLOBAL_AREA_ALIGN_BOTTOM: {
				r_rect->ymin += height;
			} break;
		}
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Window Scene
 * \{ */

void WM_window_ensure_active_view_layer(wmWindow *window) {
	Scene *scene = WM_window_get_active_scene(window);

	if (scene && KER_view_layer_find(scene, window->view_layer_name) == NULL) {
		ViewLayer *view_layer = KER_view_layer_default_view(scene);
		LIB_strcpy(window->view_layer_name, ARRAY_SIZE(window->view_layer_name), view_layer->name);
	}
}

ViewLayer *WM_window_get_active_view_layer(wmWindow *window) {
	Scene *scene = WM_window_get_active_scene(window);
	if (scene == NULL) {
		return NULL;
	}

	ViewLayer *view_layer = KER_view_layer_find(scene, window->view_layer_name);
	if (view_layer) {
		return view_layer;
	}

	view_layer = KER_view_layer_default_view(scene);
	if (view_layer) {
		LIB_strcpy(window->view_layer_name, ARRAY_SIZE(window->view_layer_name), view_layer->name);
	}

	return view_layer;
}

Scene *WM_window_get_active_scene(wmWindow *window) {
	return window->scene;
}

/** \} */
