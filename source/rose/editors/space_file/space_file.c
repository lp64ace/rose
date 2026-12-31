#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_space_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"
#include "ED_space_api.h"

#include "UI_resource.h"
#include "UI_interface.h"
#include "UI_view2d.h"

#include "RNA_prototypes.h"

#include "LIB_listbase.h"
#include "LIB_string.h"
#include "LIB_string_utils.h"
#include "LIB_path_utils.h"
#include "LIB_utildefines.h"

#include "KER_context.h"
#include "KER_main.h"
#include "KER_screen.h"

#include "WM_api.h"

#include "file_intern.h"
#include "filelist.h"

/* -------------------------------------------------------------------- */
/** \name SpaceFile SpaceType Methods
 * \{ */

ROSE_INLINE SpaceLink *file_create(const ScrArea *area) {
	SpaceFile *file = MEM_callocN(sizeof(SpaceFile), "SpaceLink::SpaceFile");

	// Tools Region
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpaceFile::Tools");
		LIB_addtail(&file->regionbase, region);
		region->regiontype = RGN_TYPE_TOOLS;
		region->alignment = RGN_ALIGN_LEFT;
	}
	// Header
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpaceFile::Header");
		LIB_addtail(&file->regionbase, region);
		region->regiontype = RGN_TYPE_HEADER;
		region->alignment = RGN_ALIGN_TOP;
	}
	// UI List Region
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpaceFile::UI");
		LIB_addtail(&file->regionbase, region);
		region->regiontype = RGN_TYPE_UI;
		region->alignment = RGN_ALIGN_TOP;
		region->flag = RGN_FLAG_DYNAMIC_SIZE | RGN_FLAG_NO_USER_RESIZE;
	}
	// Execute Region
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpaceFile::Execute");
		LIB_addtail(&file->regionbase, region);
		region->regiontype = RGN_TYPE_EXECUTE;
		region->alignment = RGN_ALIGN_BOTTOM;
		region->flag = RGN_FLAG_DYNAMIC_SIZE | RGN_FLAG_NO_USER_RESIZE;
	}
	// Main Region
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpaceFile::Main");
		LIB_addtail(&file->regionbase, region);
		region->regiontype = RGN_TYPE_WINDOW;
		region->v2d.scroll = (V2D_SCROLL_RIGHT | V2D_SCROLL_BOTTOM);
		region->v2d.align = (V2D_ALIGN_NO_NEG_X | V2D_ALIGN_NO_POS_Y);
		region->v2d.keepzoom = (V2D_LOCKZOOM_X | V2D_LOCKZOOM_Y | V2D_LIMITZOOM | V2D_KEEPASPECT);
		region->v2d.keeptot = V2D_KEEPTOT_STRICT;
		region->v2d.minzoom = region->v2d.maxzoom = 1.0f;
	}
	file->spacetype = SPACE_FILE;

	return (SpaceLink *)file;
}

ROSE_INLINE void file_free(SpaceLink *link) {
	SpaceFile *sfile = (SpaceFile*)link;

	if (sfile->files) {
		filelist_free(sfile->files);
		sfile->files = NULL;
	}

	MEM_SAFE_FREE(sfile->params);
}

ROSE_INLINE void file_init(WindowManager *wm, ScrArea *area) {
	ED_area_tag_refresh(area);
}

ROSE_INLINE void file_refresh(const rContext *C, ScrArea *area) {
	WindowManager *wm = CTX_wm_manager(C);
	wmWindow *win = CTX_wm_window(C);
	SpaceFile *sfile = CTX_wm_space_file(C);
	FileSelectParams *params = ED_fileselect_ensure_active_params(sfile);

	if (!sfile->files) {
		sfile->files = filelist_new(params->type);
	}

	filelist_settype(sfile->files, params->type);
	filelist_setdir(sfile->files, params->dir);

	ED_area_tag_redraw(area);
}

ROSE_INLINE void file_exit(WindowManager *wm, ScrArea *area) {
	SpaceFile *sfile = (SpaceFile *)area->spacedata.first;

	ED_fileselect_exit(wm, sfile);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Header Region Methods
 * \{ */

ROSE_INLINE void file_header_region_init(WindowManager *wm, ARegion *region) {
	wmKeyMap *keymap;

	ED_region_header_init(wm, region);

	keymap = WM_keymap_ensure(wm->runtime->defaultconf, "File Browser", SPACE_FILE, RGN_TYPE_WINDOW);
	// WM_event_add_keymap_handler_v2d_mask(&region->handlers, keymap);
}

ROSE_INLINE void file_header_region_draw(const rContext *C, ARegion *region) {
	ED_region_header_draw(C, region);
}

ROSE_INLINE void file_header_region_layout(const rContext *C, ARegion *region) {
	SpaceFile *sfile = (SpaceFile *)CTX_wm_space_data(C);

	uiBlock *block;
	if ((block = UI_block_begin(C, region, "FILEBROWSER_HT_header", UI_EMBOSS_EMBOSS))) {
		uiLayout *layout = UI_block_layout(block, UI_LAYOUT_HORIZONTAL, ITEM_LAYOUT_COL, 0, 0, region->sizex, 0);
		if (sfile->op == NULL) {
			template_header(layout, C);
		}
		UI_block_end(C, block);
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Execute Region Methods
 * \{ */

ROSE_INLINE void file_execution_region_init(WindowManager *wm, ARegion *region) {
	wmKeyMap *keymap;

	ED_region_panels_init(wm, region);
	region->v2d.keepzoom |= V2D_LOCKZOOM_X | V2D_LOCKZOOM_Y;

	/* own keymap */
	keymap = WM_keymap_ensure(wm->runtime->defaultconf, "File Browser", SPACE_FILE, RGN_TYPE_WINDOW);
	// WM_event_add_keymap_handler_v2d_mask(&region->handlers, keymap);
}

ROSE_INLINE void file_execution_region_draw(const rContext *C, ARegion *region) {
	ED_region_panels_do_draw(C, region);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name File UI Region Methods
 * \{ */

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Main Region Methods
 * \{ */

/** \} */

void ED_spacetype_file() {
	SpaceType *st = MEM_callocN(sizeof(SpaceType), "SpaceType::File");

	st->spaceid = SPACE_FILE;
	LIB_strcpy(st->name, ARRAY_SIZE(st->name), "File");

	st->create = file_create;
	st->free = file_free;
	st->init = file_init;
	st->exit = file_exit;
	st->refresh = file_refresh;
	st->operatortypes = file_operatortypes;
	st->keymapflag = ED_KEYMAP_UI;

	// Main
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "File::ARegionType::Main");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_WINDOW;
		art->init = ED_region_default_init;
		art->exit = ED_region_default_exit;
		art->keymapflag = ED_KEYMAP_UI | ED_KEYMAP_VIEW2D;
	}
	// Header
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "File::ARegionType::Header");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_HEADER;
		art->layout = file_header_region_layout;
		art->draw = file_header_region_draw;
		art->init = file_header_region_init;
		art->exit = ED_region_header_exit;
		art->keymapflag = ED_KEYMAP_UI;
		file_header_region_panels_register(art);
	}
	// Execute
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "File::ARegionType::Execute");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_EXECUTE;
		art->draw = file_execution_region_draw;
		art->init = file_execution_region_init;
		art->exit = ED_region_default_exit;
		art->keymapflag = ED_KEYMAP_UI;
		file_execute_region_panels_register(art);
	}
	// UI
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "File::ARegionType::UI");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_UI;
		art->init = ED_region_default_init;
		art->exit = ED_region_default_exit;
		art->keymapflag = ED_KEYMAP_UI;
	}
	// Tools
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "File::ARegionType::Tools");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_TOOLS;
		art->prefsizex = 240;
		art->prefsizey = 60;
		art->init = ED_region_default_init;
		art->exit = ED_region_default_exit;
		art->keymapflag = ED_KEYMAP_UI;
	}

	KER_spacetype_register(st);
}
