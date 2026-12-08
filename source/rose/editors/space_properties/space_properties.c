#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_space_types.h"
#include "DNA_windowmanager_types.h"

#include "GPU_framebuffer.h"
#include "GPU_texture.h"
#include "GPU_matrix.h"
#include "GPU_viewport.h"

#include "DRW_engine.h"

#include "ED_screen.h"
#include "ED_space_api.h"

#include "UI_interface.h"
#include "UI_resource.h"

#include "LIB_listbase.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "WM_draw.h"

#include "KER_screen.h"

/* -------------------------------------------------------------------- */
/** \name View3D SpaceType Methods
 * \{ */

ROSE_INLINE SpaceLink *properties_create(const ScrArea *area) {
	SpacePropeties *properties = MEM_callocN(sizeof(SpacePropeties), "SpaceLink::SpacePropeties");

	// Main Region
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpacePropeties::Main");
		LIB_addtail(&properties->regionbase, region);
		region->regiontype = RGN_TYPE_WINDOW;

		region->flag |= RGN_FLAG_ALWAYS_REDRAW;
	}
	properties->spacetype = SPACE_PROPERTIES;

	return (SpaceLink *)properties;
}

ROSE_INLINE void properties_free(SpaceLink *link) {
}

ROSE_INLINE void properties_init(WindowManager *wm, ScrArea *area) {
}

ROSE_INLINE void properties_exit(WindowManager *wm, ScrArea *area) {
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Properties Main Region Methods
 * \{ */

/** \} */

void ED_spacetype_properties() {
	SpaceType *st = MEM_callocN(sizeof(SpaceType), "SpaceType::SpacePropeties");

	st->spaceid = SPACE_PROPERTIES;
	LIB_strcpy(st->name, ARRAY_SIZE(st->name), "SpacePropeties");

	st->create = properties_create;
	st->free = properties_free;
	st->init = properties_init;
	st->exit = properties_exit;

	// Main Region
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "SpacePropeties::ARegionType::Main");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_WINDOW;
		art->layout = NULL;
		art->draw = NULL;
		art->init = ED_region_default_init;
		art->exit = ED_region_default_exit;
	}

	KER_spacetype_register(st);
}

/* -------------------------------------------------------------------- */
/** \name Helper Routines
 * \{ */

bool ED_operator_areaactive(rContext *C) {
	if (CTX_wm_window(C) == NULL) {
		return false;
	}
	if (CTX_wm_screen(C) == NULL) {
		return false;
	}
	if (CTX_wm_area(C) == NULL) {
		return false;
	}
	return true;
}

ROSE_INLINE bool ed_spacetype_test(rContext *C, int spacetype) {
	if (ED_operator_areaactive(C)) {
		SpaceLink *sl = (SpaceLink *)CTX_wm_space_data(C);
		return sl && (sl->spacetype == spacetype);
	}
	return false;
}

bool ED_operator_file_browsing_active(rContext *C) {
	if (ed_spacetype_test(C, SPACE_FILE)) {
		return CTX_wm_space_file(C) != NULL;
	}
	return false;
}

/** \} */
