#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_space_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"
#include "ED_space_api.h"

#include "UI_interface.h"

#include "LIB_listbase.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "RLO_readfile.h"
#include "RLO_writefile.h"

#include "KER_context.h"
#include "KER_screen.h"

#include "WM_api.h"
#include "WM_window.h"

#include <stdio.h>

/* -------------------------------------------------------------------- */
/** \name TopBar SpaceType Methods
 * \{ */

ROSE_INLINE SpaceLink *topbar_create(const ScrArea *area) {
	SpaceTopBar *topbar = MEM_callocN(sizeof(SpaceTopBar), "SpaceLink::SpaceTopBar");

	// Header
	{
		ARegion *region = MEM_callocN(sizeof(ARegion), "SpaceTopBar::Header");
		LIB_addtail(&topbar->regionbase, region);
		region->regiontype = RGN_TYPE_HEADER;
		region->alignment = RGN_ALIGN_TOP;
	}
	topbar->spacetype = SPACE_TOPBAR;

	return (SpaceLink *)topbar;
}

ROSE_INLINE void topbar_free(SpaceLink *link) {
}

ROSE_INLINE void topbar_init(WindowManager *wm, ScrArea *area) {
}

ROSE_INLINE void topbar_exit(WindowManager *wm, ScrArea *area) {
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name TopBar Header Region Methods
 * \{ */

void topbar_menu_create_file_import(rContext *C, uiLayout *layout, void *arg1) {
	uiBlock *block = UI_layout_block(layout);

	wmOperatorType *ot_fbx = WM_operatortype_find("WM_OT_fbx_import", false);
	wmOperatorType *ot_psk = WM_operatortype_find("WM_OT_psk_import", false);
	wmOperatorType *ot_psa = WM_operatortype_find("WM_OT_psa_import", false);

	uiBut *but;

	but = uiDefBut(block, BUTTP1(UI_BTYPE_BUT), "Autodesk FBX", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	UI_but_operator_set(but, ot_fbx, OP_INVOKE_DEFAULT, NULL);
	but = uiDefBut(block, BUTTP1(UI_BTYPE_BUT), "Unreal Engine Mesh (.psk)", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	UI_but_operator_set(but, ot_psk, OP_INVOKE_DEFAULT, NULL);
	but = uiDefBut(block, BUTTP1(UI_BTYPE_BUT), "Unreal Engine Animation (.psa)", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	UI_but_operator_set(but, ot_psa, OP_INVOKE_DEFAULT, NULL);
	uiButEnableFlag(but, UI_DISABLED);

	block->flag |= UI_BLOCK_SHOW_SHORTCUT_ALWAYS;
}

void topbar_menu_create_file(rContext *C, uiLayout *layout, void *arg1) {
	uiBlock *block = UI_layout_block(layout);

	wmOperatorType *ot_open = WM_operatortype_find("WM_OT_open_mainfile", false);
	wmOperatorType *ot_save = WM_operatortype_find("WM_OT_save_mainfile", false);
	wmOperatorType *ot_quit = WM_operatortype_find("WM_OT_quit_rose", false);

	UI_layout_unit_x_set(layout, 10);

	uiBut *but;
	
	but = uiDefIconTextBut(block, BUTTP1(UI_BTYPE_BUT), ICON_FILE_NEW, "New", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	uiButEnableFlag(but, UI_DISABLED);
	but = uiDefIconTextBut(block, BUTTP1(UI_BTYPE_BUT), ICON_FILE_FOLDER, "Open", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	UI_but_operator_set(but, ot_open, OP_INVOKE_DEFAULT, NULL);
	UI_layout_separator(layout, 1.0f, UI_BTYPE_SEPR_LINE);
	but = uiDefIconTextBut(block, BUTTP1(UI_BTYPE_BUT), ICON_FILE_TICK, "Save", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	uiButEnableFlag(but, UI_DISABLED);
	but = uiDefIconTextBut(block, BUTTP1(UI_BTYPE_BUT), ICON_NONE, "Save As...", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	UI_but_operator_set(but, ot_save, OP_INVOKE_DEFAULT, NULL);
	UI_layout_separator(layout, 1.0f, UI_BTYPE_SEPR_LINE);
	but = uiDefIconTextMenuBut(block, topbar_menu_create_file_import, NULL, ICON_IMPORT, "Import", 0, 0, 0, UI_UNIT_Y);
	UI_layout_separator(layout, 1.0f, UI_BTYPE_SEPR_LINE);
	but = uiDefIconTextBut(block, BUTTP1(UI_BTYPE_BUT), ICON_QUIT, "Quit", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);
	UI_but_operator_set(but, ot_quit, OP_INVOKE_DEFAULT, NULL);

	block->flag |= UI_BLOCK_SHOW_SHORTCUT_ALWAYS;
}

void topbar_menu_create_edit(rContext *C, uiLayout *layout, void *arg1) {
	uiBlock *block = UI_layout_block(layout);

	UI_layout_unit_x_set(layout, 10);

	uiBut *but;

	but = uiDefIconTextBut(block, BUTTP1(UI_BTYPE_BUT), ICON_SETTINGS, "Settings", 0, 0, 0, UI_UNIT_Y, NULL, 0, 0);

	block->flag |= UI_BLOCK_SHOW_SHORTCUT_ALWAYS;
}

ROSE_INLINE void topbar_header_region_layout(rContext *C, ARegion *region) {
	uiBlock *block;
	uiBut *but;
	if ((block = UI_block_begin(C, region, "TOPBAR_menu", UI_EMBOSS_PULLDOWN))) {
		uiLayout *root = UI_block_layout(block, UI_LAYOUT_HORIZONTAL, ITEM_LAYOUT_COL, 0, region->sizey, 0, 1);
		uiLayout *layout = UI_layout_row(root, PIXELSIZE);

		but = uiDefIconBut(block, BUTTP1(UI_BTYPE_BUT), ICON_ROSE, 0, 0, UI_UNIT_X, UI_UNIT_Y, NULL, 0, 0);
		uiButEnableFlag(but, UI_DISABLED);

		but = uiDefMenuBut(block, topbar_menu_create_file, NULL, "File", 0, 0, 2 * UI_UNIT_X, UI_UNIT_Y);
		but = uiDefMenuBut(block, topbar_menu_create_edit, NULL, "Edit", 0, 0, 2 * UI_UNIT_X, UI_UNIT_Y);
		UI_block_end(C, block);
	}
}

ROSE_INLINE void topbar_header_region_draw(rContext *C, ARegion *region) {
	ED_region_clear(C, region, TH_BACK);

	UI_blocklist_draw(C, region);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name TopBar Main Region Methods
 * \{ */

void topbar_main_region_draw(rContext *C, ARegion *region) {
}

void topbar_main_region_init(ARegion *region) {
}
void topbar_main_region_exit(ARegion *region) {
}

/** \} */

void ED_spacetype_topbar() {
	SpaceType *st = MEM_callocN(sizeof(SpaceType), "SpaceType::TopBar");

	st->spaceid = SPACE_TOPBAR;
	LIB_strcpy(st->name, ARRAY_SIZE(st->name), "TopBar");

	st->create = topbar_create;
	st->free = topbar_free;
	st->init = topbar_init;
	st->exit = topbar_exit;
	st->keymapflag = ED_KEYMAP_UI;

	// Header
	{
		ARegionType *art = MEM_callocN(sizeof(ARegionType), "SpaceTopBar::ARegionType::Header");
		LIB_addtail(&st->regiontypes, art);
		art->regionid = RGN_TYPE_HEADER;
		art->layout = topbar_header_region_layout;
		art->draw = topbar_header_region_draw;
		art->init = ED_region_header_init;
		art->exit = ED_region_header_exit;
		art->keymapflag = ED_KEYMAP_UI;
	}

	KER_spacetype_register(st);
}
