#include "KER_screen.h"

#include "ED_screen.h"
#include "ED_fileselect.h"

#include "WM_api.h"
#include "WM_window.h"

void ED_fileselect_set_params_from_userdef(SpaceFile *sfile) {
	// TODO
}

void ED_fileselect_params_to_userdef(SpaceFile *sfile) {
	// TODO
}

ScrArea *ED_fileselect_handler_area_find(const wmWindow *win, const wmOperator *file_operator) {
	Screen *screen = WM_window_get_active_screen(win);

	ED_screen_areas_iter(win, screen, area) {
		if (area->spacetype == SPACE_FILE) {
			SpaceFile *sfile = static_cast<SpaceFile *>(area->spacedata.first);

			if (sfile->op == file_operator) {
				return area;
			}
		}
	}

	return NULL;
}

ScrArea *ED_fileselect_handler_area_find_any_with_op(const wmWindow *win) {
	const Screen *screen = WM_window_get_active_screen(win);

	ED_screen_areas_iter(win, screen, area) {
		if (area->spacetype != SPACE_FILE) {
			continue;
		}

		const SpaceFile *sfile = static_cast<SpaceFile *>(area->spacedata.first);
		if (sfile->op) {
			return area;
		}
	}

	return NULL;
}
