#include "DNA_screen_types.h"
#include "DNA_space_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"

#include "KER_context.h"

#include "RNA_access.h"
#include "RNA_define.h"
#include "RNA_prototypes.h"

#include "WM_api.h"
#include "WM_window.h"

#include "rna_internal.h"
#include "rna_internal_types.h"

/* -------------------------------------------------------------------- */
/** \name Area RNA Definition Functions
 * \{ */

int rna_Area_type_get(PointerRNA *ptr) {
	ScrArea *area = (ScrArea *)(ptr->data);
	/* Usually 'spacetype' is used. It lags behind a bit while switching area
	 * type though, then we use 'butspacetype' instead (#41435). */
	return (area->butspacetype == SPACE_EMPTY) ? area->spacetype : area->butspacetype;
}

void rna_Area_type_set(PointerRNA *ptr, int value) {
	if (ELEM(value, SPACE_TOPBAR, SPACE_STATUSBAR)) {
		/* Special case: An area can not be set to show the top-bar editor (or
		 * other global areas). However it should still be possible to identify
		 * its type from Python. */
		return;
	}

	ScrArea *area = (ScrArea *)(ptr->data);
	/* Empty areas are locked. */
	if ((value == SPACE_EMPTY) || (area->spacetype == SPACE_EMPTY)) {
		return;
	}

	area->butspacetype = value;
}

void rna_Area_type_update(rContext *C, PointerRNA *ptr) {
	Screen *screen = (Screen *)ptr->owner;
	ScrArea *area = (ScrArea *)ptr->data;

	/* Running update without having called 'set' */
	if (area->butspacetype == SPACE_EMPTY) {
		return;
	}

	WindowManager *wm = CTX_wm_manager(C);
	LISTBASE_FOREACH(wmWindow *, window, &wm->windows) {
		if (screen == WM_window_get_active_screen(window)) {
			wmWindow *ctx_window = CTX_wm_window(C);
			ScrArea *ctx_area = CTX_wm_area(C);
			ARegion *ctx_region = CTX_wm_region(C);

			CTX_wm_window_set(C, window);
			CTX_wm_area_set(C, area);
			CTX_wm_region_set(C, NULL);

			ED_area_newspace(C, area, area->butspacetype);
			ED_area_tag_redraw(area);

			area->butspacetype = SPACE_EMPTY;

			CTX_wm_region_set(C, ctx_region);
			CTX_wm_area_set(C, ctx_area);
			CTX_wm_window_set(C, ctx_window);
		}
	}
}

/** \} */
