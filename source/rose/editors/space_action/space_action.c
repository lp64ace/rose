#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_space_types.h"
#include "DNA_windowmanager_types.h"

#include "GPU_framebuffer.h"
#include "GPU_matrix.h"
#include "GPU_texture.h"
#include "GPU_viewport.h"

#include "KER_scene.h"

#include "ED_screen.h"
#include "ED_space_api.h"

#include "UI_interface.h"
#include "UI_view2d.h"
#include "UI_resource.h"

#include "LIB_listbase.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "WM_draw.h"

#include "KER_screen.h"

/* -------------------------------------------------------------------- */
/** \name View3D SpaceType Methods
 * \{ */

ROSE_INLINE SpaceLink *action_create(const ScrArea *area) {
	SpaceAction *action = MEM_callocN(sizeof(SpaceAction), "SpaceLink::SpaceAction");

	// Header Region
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "View3D::Header");
		LIB_addtail(&action->regionbase, region);
		region->regiontype = RGN_TYPE_HEADER;
		region->alignment = RGN_ALIGN_TOP;
	}
	// Main Region
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpaceAction::Main");
		LIB_addtail(&action->regionbase, region);
		region->regiontype = RGN_TYPE_WINDOW;
	}
	action->spacetype = SPACE_ACTION;

	return (SpaceLink *)action;
}

ROSE_INLINE void action_free(SpaceLink *link) {
}

ROSE_INLINE void action_init(WindowManager *wm, ScrArea *area) {
}

ROSE_INLINE void action_exit(WindowManager *wm, ScrArea *area) {
}

ROSE_INLINE void action_listener(wmSpaceTypeListenerParams *params) {
	ScrArea *area = params->area;
	const wmNotifier *wmn = params->notifier;
	SpaceAction *saction = (SpaceAction *)area->spacedata.first;

	/* context changes */
	switch (wmn->category) {
		case NC_SCENE: {
			switch (wmn->data) {
				case ND_FRAME_RANGE: {
					LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
						if (region->regiontype == RGN_TYPE_WINDOW) {
							Scene *scene = (Scene *)(wmn->reference);
							region->v2d.tot.xmin = (float)(scene->r.sframe - 4);
							region->v2d.tot.xmax = (float)(scene->r.eframe + 4);
							break;
						}
					}
				} break;
				default: {
					/* Just redrawing the view will do. */
					ED_area_tag_redraw(area);
				} break;
			}
		} break;
	}
}

ROSE_INLINE SpaceLink *action_duplicate(SpaceLink *sl) {
	SpaceAction *acto = (SpaceAction *)sl;
	SpaceAction *actn = MEM_dupallocN(sl);

	return (SpaceLink *)actn;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Action Header Region Methods
 * \{ */

ROSE_INLINE void action_playback_constrols(rContext *C, uiLayout *layout) {
	SpaceAction *st = (SpaceAction *)CTX_wm_space_data(C);
	Scene *scene = CTX_data_scene(C);

	PointerRNA ptr = RNA_id_pointer_create(&scene->id);
		
	uiBut *but;

	if (scene) {
		uiLayout *row = UI_layout_row(layout, 0);
		
		UI_layout_scale_x_set(row, 0.95);
		but = UI_layout_property(row, &ptr, "frame_current");
		but = UI_layout_property(row, &ptr, "frame_start");
		but = UI_layout_property(row, &ptr, "frame_end");
	}
}

ROSE_INLINE void action_header_region_layout(rContext *C, ARegion *region) {

	uiBlock *block;
	if ((block = UI_block_begin(C, region, "ACTION_HT_header", UI_EMBOSS_EMBOSS))) {
		uiLayout *root = UI_block_layout(block, UI_LAYOUT_HORIZONTAL, ITEM_LAYOUT_HEADER, 0, region->sizey, 0, BORDERPADDING);
		uiLayout *layout = UI_layout_row(root, PIXELSIZE);
		template_header(layout, C);
		UI_layout_separator_spacer(layout);
		action_playback_constrols(C, layout);


		UI_block_end(C, block);
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Action Main Region Methods
 * \{ */

ROSE_INLINE void action_main_region_layout(rContext *C, ARegion *region) {
}

ROSE_INLINE void action_main_region_draw(rContext *C, ARegion *region) {
	View2D *v2d = &region->v2d;

	UI_view2d_view_ortho(v2d);
	ED_region_clear(C, region, TH_BACK);
	UI_view2d_view_ortho(v2d);

	UI_blocklist_draw(C, region);

	UI_view2d_view_restore(C);
}

/** \} */

void ED_spacetype_action() {
	SpaceType *st = MEM_callocN(sizeof(SpaceType), "SpaceType::SpaceAction");

	st->spaceid = SPACE_ACTION;
	LIB_strcpy(st->name, ARRAY_SIZE(st->name), "SpaceAction");

	st->create = action_create;
	st->free = action_free;
	st->init = action_init;
	st->exit = action_exit;
	st->listener = action_listener;
	st->duplicate = action_duplicate;
	st->keymapflag = ED_KEYMAP_UI;

	// Header Region
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "SpaceAction::ARegionType::Header");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_HEADER;
		art->layout = action_header_region_layout;
		art->draw = ED_region_header_draw;
		art->init = ED_region_header_init;
		art->exit = ED_region_header_exit;
		art->keymapflag = ED_KEYMAP_UI;
	}
	// Main Region
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "SpaceAction::ARegionType::Main");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_WINDOW;
		art->layout = action_main_region_layout;
		art->draw = action_main_region_draw;
		art->init = ED_region_default_init;
		art->exit = ED_region_default_exit;
		art->keymapflag = ED_KEYMAP_UI;
	}

	KER_spacetype_register(st);
}
