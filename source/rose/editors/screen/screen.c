#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_space_types.h"
#include "DNA_vector_types.h"

#include "ED_screen.h"

#include "UI_interface.h"

#include "LIB_assert.h"
#include "LIB_listbase.h"
#include "LIB_utildefines.h"

#include "KER_lib_id.h"
#include "KER_main.h"
#include "KER_screen.h"

#include "WM_api.h"
#include "WM_draw.h"
#include "WM_window.h"

#include "screen_intern.h"

/* -------------------------------------------------------------------- */
/** \name Screen Creation
 * \{ */

ScrArea *screen_addarea_ex(ScrAreaMap *areamap, ScrVert *v1, ScrVert *v2, ScrVert *v3, ScrVert *v4, int spacetype) {
	ScrArea *area = MEM_callocN(sizeof(ScrArea), "ScrArea");

	area->spacetype = spacetype;

	area->v1 = v1;
	area->v2 = v2;
	area->v3 = v3;
	area->v4 = v4;

	LIB_addtail(&areamap->areabase, area);
	return area;
}
ScrArea *screen_addarea(Screen *screen, ScrVert *v1, ScrVert *v2, ScrVert *v3, ScrVert *v4, int spacetype) {
	return screen_addarea_ex(AREAMAP_FROM_SCREEN(screen), v1, v2, v3, v4, spacetype);
}

void screen_delarea(rContext *C, Screen *screen, ScrArea *area) {
	ED_area_exit(C, area);

	KER_screen_area_free(area);

	LIB_remlink(&screen->areabase, area);
	MEM_freeN(area);
}

Screen *ED_screen_add_ex(Main *main, const char *name, const rcti *rect, const int *space_types, int totspaces) {
	Screen *screen = KER_libblock_alloc(main, ID_SCR, name, 0);

	ScrVert *sv1 = screen_geom_vertex_add(screen, rect->xmin, rect->ymin);
	ScrVert *sv2 = screen_geom_vertex_add(screen, rect->xmin, rect->ymax);

	for (int i = 1; i <= totspaces; i++) {
		ScrVert *sv3 = screen_geom_vertex_add(screen, (rect->xmax * i) / totspaces, rect->ymax);
		ScrVert *sv4 = screen_geom_vertex_add(screen, (rect->xmax * i) / totspaces, rect->ymin);

		screen_geom_edge_add(screen, sv1, sv2);
		screen_geom_edge_add(screen, sv2, sv3);
		screen_geom_edge_add(screen, sv3, sv4);
		screen_geom_edge_add(screen, sv4, sv1);

		int spacetype = space_types ? space_types[i - 1] : SPACE_EMPTY;

		ScrArea *area = screen_addarea(screen, sv1, sv2, sv3, sv4, spacetype);
		if (area->spacetype != SPACE_EMPTY) {
			screen_area_spacelink_add(area, area->spacetype);
		}

		sv1 = sv4;
		sv2 = sv3;
	}

	KER_screen_remove_double_scrverts(screen);
	KER_screen_remove_double_scredges(screen);

	return screen;
}

Screen *ED_screen_add(Main *main, const char *name, const rcti *rect) {
	return ED_screen_add_ex(main, name, rect, NULL, 1);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Screen Utils
 * \{ */

ROSE_INLINE void region_cursor_set_ex(wmWindow *window, ScrArea *area, ARegion *region, bool changed) {
	if ((window->flag & WINDOW_TAG_MOUSE_CURSOR) != 0 || changed) {
		ED_region_cursor_set(window, area, region);
		window->flag &= ~WINDOW_TAG_MOUSE_CURSOR;
	}
}

void ED_screen_set_active_region(rContext *C, wmWindow *window, const int xy[2]) {
	Screen *screen = WM_window_get_active_screen(window);
	if (screen == NULL) {
		return;
	}

	ScrArea *area = NULL;
	ARegion *region_prev = screen->active_region;

	ED_screen_areas_iter(window, screen, area_iter) {
		if (xy[0] > (area_iter->totrct.xmin + BORDERPADDING) && xy[0] < (area_iter->totrct.xmax - BORDERPADDING)) {
			if (xy[1] > (area_iter->totrct.ymin + BORDERPADDING) && xy[1] < (area_iter->totrct.ymax - BORDERPADDING)) {
				if (ED_area_azones_update(area_iter, xy) == NULL) {
					area = area_iter;
					break;
				}
			}
		}
	}

	if (area) {
		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			if (ED_region_contains_xy(region, xy)) {
				screen->active_region = region;
				break;
			}
		}
	}
	else {
		screen->active_region = NULL;
	}

	if (region_prev != screen->active_region) {
		ED_screen_areas_iter(window, screen, area_iter) {
			bool do_draw = false;

			if (area == area_iter) {
				// Do not deactivate the area if it is the same as the old one.
				continue;
			}

			LISTBASE_FOREACH(ARegion *, region, &area_iter->regionbase) {
				if (region == region_prev) {
					ED_area_tag_redraw(area_iter);
					if (area_iter->type && area_iter->type->deactivate) {
						area_iter->type->deactivate(area_iter);
					}
				}

				if (ELEM(region, region_prev, screen->active_region)) {
					do_draw = true;
				}
			}

			if (do_draw) {
				LISTBASE_FOREACH(ARegion *, region, &area_iter->regionbase) {
					if (ELEM(region->regiontype, RGN_TYPE_HEADER)) {
						ED_region_tag_redraw_no_rebuild(region);
					}
				}
			}
		}
	}

	if (screen->active_region == NULL) {
		screen_cursor_set(window, xy);
	}
	else {
		region_cursor_set_ex(window, area, screen->active_region, region_prev != screen->active_region);

		if (region_prev != screen->active_region) {
			UI_screen_free_active_but_highlight(C, screen);
		}
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Screen Exit
 * \{ */

void ED_screen_exit(rContext *C, wmWindow *window, Screen *screen) {
	WindowManager *wm = CTX_wm_manager(C);
	wmWindow *prevwin = CTX_wm_window(C);

	CTX_wm_window_set(C, window);

	if (screen->animtimer) {
		WM_event_timer_remove(wm, window, screen->animtimer);
	}
	screen->animtimer = NULL;

	LISTBASE_FOREACH(ARegion *, region, &screen->regionbase) {
		ED_region_exit(C, region);
	}
	LISTBASE_FOREACH(ScrArea *, area, &screen->areabase) {
		ED_area_exit(C, area);
	}
	/* Don't use ED_screen_areas_iter here, it skips hidden areas. */
	LISTBASE_FOREACH(ScrArea *, area, &window->global_areas.areabase) {
		ED_area_exit(C, area);
	}

	CTX_wm_window_set(C, prevwin);
}

/** \} */
