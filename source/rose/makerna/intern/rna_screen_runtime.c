#include "DNA_screen_types.h"
#include "DNA_space_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"

#include "KER_context.h"
#include "KER_screen.h"

#include "RNA_access.h"
#include "RNA_define.h"
#include "RNA_enum_types.h"
#include "RNA_prototypes.h"

#include "WM_api.h"
#include "WM_window.h"

#include "rna_internal.h"
#include "rna_internal_types.h"

/* -------------------------------------------------------------------- */
/** \name Area RNA Definition Functions
 * \{ */

/* type */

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

/* ui_type */

int rna_Area_ui_type_get(PointerRNA *ptr) {
	ScrArea *area = (ScrArea *)(ptr->data);
	/* This is for the Python API which may inspect empty areas. */
	if (area->spacetype == SPACE_EMPTY) {
		return SPACE_EMPTY;
	}
	const int area_type = rna_Area_type_get(ptr);
	const bool area_changing = area->butspacetype != SPACE_EMPTY;
	int value = area_type << 16;

	/* Area->type can be nullptr when not yet initialized (for example when accessed
	 * through the outliner or API when not visible), or it can be wrong while
	 * the area type is changing.
	 * So manually do the lookup in those cases, but do not actually change area->type
	 * since that prevents a proper exit when the area type is changing.
	 * Logic copied from `ED_area_init()`. */
	SpaceType *type = area->type;
	if (type == NULL || area_changing) {
		type = KER_spacetype_from_id(area_type);
		if (type == NULL) {
			type = KER_spacetype_from_id(SPACE_VIEW3D);
		}
		ROSE_assert(type != NULL);
	}
	return value;
}

void rna_Area_ui_type_set(PointerRNA *ptr, int value) {
	ScrArea *area = (ScrArea *)(ptr->data);
	const int space_type = value >> 16;
	/* Empty areas are locked. */
	if ((space_type == SPACE_EMPTY) || (area->spacetype == SPACE_EMPTY)) {
		return;
	}
	SpaceType *st = KER_spacetype_from_id(space_type);

	rna_Area_type_set(ptr, space_type);
}

void rna_Area_ui_type_update(rContext *C, PointerRNA *ptr) {
	ScrArea *area = (ScrArea *)(ptr->data);
	rna_Area_type_update(C, ptr);
	ED_area_tag_refresh(area);
}

const EnumPropertyItem *rna_Area_ui_type_itemf(rContext *C, PointerRNA *ptr, PropertyRNA *property, bool *r_free) {
	EnumPropertyItem *item = NULL;
	int totitem = 0;

	ScrArea *area = (ScrArea *)(ptr->data);
	const EnumPropertyItem *item_from = rna_enum_space_type_items;
	if (area->spacetype != SPACE_EMPTY) {
		item_from += 1; /* +1 to skip SPACE_EMPTY */
	}

	for (; item_from->identifier; item_from++) {
		if (ELEM(item_from->value, SPACE_TOPBAR, SPACE_STATUSBAR)) {
			continue;
		}

		SpaceType *st = item_from->identifier[0] ? KER_spacetype_from_id(item_from->value) : NULL;
		int totitem_prev = totitem;
		RNA_enum_item_add(&item, &totitem, item_from);
		item[totitem_prev++].value = item_from->value << 16;
	}
	RNA_enum_item_end(&item, &totitem);
	*r_free = true;

	return item;
}

/** \} */
