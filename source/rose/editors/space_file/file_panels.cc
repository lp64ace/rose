#include "MEM_guardedalloc.h"

#include "RNA_access.h"
#include "RNA_prototypes.h"

#include "ED_screen.h"
#include "ED_fileselect.h"
#include "UI_interface.h"

#include "LIB_listbase.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "KER_screen.h"

#include "WM_api.h"

#include "file_intern.h"

/* -------------------------------------------------------------------- */
/** \name File Panels Common Utils
 * \{ */

ROSE_INLINE bool file_panel_operator_poll(const rContext *C, PanelType * /*pt*/) {
	SpaceFile *sfile = CTX_wm_space_file(C);
	return (sfile && sfile->op);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Panels (Execute)
 * \{ */

ROSE_INLINE void file_panel_execution_cancel_button(uiLayout *layout) {
	uiLayout *row = UI_layout_row(layout, false);

	uiBlock *block;
	if ((block = UI_layout_block(row))) {
		UI_layout_scale_x_set(row, 0.8f);

		wmOperatorType *ot = WM_operatortype_find("FILE_OT_cancel", false);

		uiBut *but = uiDefBut(block, BUTTP1(UI_BTYPE_BUT), "Cancel", 0, 0, 5 * UI_UNIT_X, UI_UNIT_Y, NULL, 0, 0);
		UI_but_operator_set(but, ot, OP_EXEC_DEFAULT, NULL);
	}
}

ROSE_INLINE void file_panel_execution_execute_button(uiLayout *layout, const char *name) {
	uiLayout *row = UI_layout_row(layout, false);

	uiBlock *block;
	if ((block = UI_layout_block(row))) {
		UI_layout_scale_x_set(row, 0.8f);

		wmOperatorType *ot = WM_operatortype_find("FILE_OT_execute", false);

		uiBut *but = uiDefBut(block, BUTTP1(UI_BTYPE_BUT), name, 0, 0, 5 * UI_UNIT_X, UI_UNIT_Y, NULL, 0, 0);
		UI_but_operator_set(but, ot, OP_EXEC_DEFAULT, NULL);
	}
}

ROSE_INLINE void file_panel_execution_buttons_draw(const rContext *C, Panel *panel) {
	Screen *screen = CTX_wm_screen(C);
	ScrArea *area = CTX_wm_area(C);
	ARegion *region = CTX_wm_region(C);

	SpaceFile *file = CTX_wm_space_file(C);
	FileSelectParams *params = ED_fileselect_get_active_params(file);
	PointerRNA ptr = RNA_pointer_create_discrete(&screen->id, &RNA_FileSelectParams, params);

	uiBut *but;
	uiBlock *block;
	if ((block = UI_layout_block(panel->layout))) {
		uiLayout *col = UI_layout_col(panel->layout, 0);

		UI_layout_separator(col, 1.0f, UI_BTYPE_SEPR);

		uiLayout *row;
		if ((row = UI_layout_row(col, 0))) {
			UI_layout_separator(row, 1.0f, UI_BTYPE_SEPR);

			UI_block_func_set(block, file_draw_check_cb, NULL, NULL);
			but = uiDefBut_RNA(block, UI_BTYPE_TEXT, "", 0, 0, 0, UI_UNIT_Y, &ptr, "filename", 0, 0, 0);
			UI_block_func_set(block, NULL, NULL, NULL);

			UI_layout_separator(row, 1.0f, UI_BTYPE_SEPR);

			uiLayout *subrow;
			if ((subrow = UI_layout_row(row, BORDERPADDING))) {
				file_panel_execution_execute_button(subrow, "Done");
				file_panel_execution_cancel_button(subrow);
			}

			UI_layout_separator(row, 1.0f, UI_BTYPE_SEPR);
		}
	}
}

void file_execute_region_panels_register(ARegionType *art) {
	PanelType *pt = static_cast<PanelType *>(MEM_callocN(sizeof(PanelType), "SpaceFile::PanelType::Execute"));
	LIB_strcpy(pt->idname, ARRAY_SIZE(pt->idname), "FILE_PT_execution_buttons");
	LIB_strcpy(pt->label, ARRAY_SIZE(pt->label), "Execute Buttons");
	pt->flag = PANEL_TYPE_NO_HEADER;
	pt->poll = file_panel_operator_poll;
	pt->draw = file_panel_execution_buttons_draw;
	LIB_addtail(&art->paneltypes, pt);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Panels (Directory Path)
 * \{ */

ROSE_INLINE void file_panel_header_buttons_draw(const rContext *C, Panel *panel) {
	Screen *screen = CTX_wm_screen(C);
	ScrArea *area = CTX_wm_area(C);
	ARegion *region = CTX_wm_region(C);

	wmOperatorType *ot_prev = WM_operatortype_find("FILE_OT_previous", true);
	wmOperatorType *ot_next = WM_operatortype_find("FILE_OT_next", true);
	wmOperatorType *ot_parent = WM_operatortype_find("FILE_OT_parent", false);
	wmOperatorType *ot_refresh = WM_operatortype_find("FILE_OT_refresh", true);

	SpaceFile *file = CTX_wm_space_file(C);
	FileSelectParams *params = ED_fileselect_get_active_params(file);
	PointerRNA ptr = RNA_pointer_create_discrete(&screen->id, &RNA_FileSelectParams, params);

	uiBut *but;
	uiBlock *block;
	if ((block = UI_layout_block(panel->layout))) {
		uiLayout *col = UI_layout_col(panel->layout, 0);

		UI_layout_separator(col, 1.0f, UI_BTYPE_SEPR);

		if (uiLayout *row = UI_layout_row(col, 0)) {
			UI_layout_separator(row, 1.0f, UI_BTYPE_SEPR);

			if (uiLayout *subrow = UI_layout_row(row, 0)) {
				but = uiDefIconBut(block, BUTTP1(UI_BTYPE_BUT), ICON_BACK, 0, 0, UI_UNIT_X, UI_UNIT_Y, NULL, 0, 0);
				UI_but_operator_set(but, ot_prev, OP_EXEC_DEFAULT, NULL);
				but = uiDefIconBut(block, BUTTP1(UI_BTYPE_BUT), ICON_FORWARD, 0, 0, UI_UNIT_X, UI_UNIT_Y, NULL, 0, 0);
				UI_but_operator_set(but, ot_next, OP_EXEC_DEFAULT, NULL);
				but = uiDefIconBut(block, BUTTP1(UI_BTYPE_BUT), ICON_FILE_PARENT, 0, 0, UI_UNIT_X, UI_UNIT_Y, NULL, 0, 0);
				UI_but_operator_set(but, ot_parent, OP_EXEC_DEFAULT, NULL);
				but = uiDefIconBut(block, BUTTP1(UI_BTYPE_BUT), ICON_FILE_REFRESH, 0, 0, UI_UNIT_X, UI_UNIT_Y, NULL, 0, 0);
				UI_but_operator_set(but, ot_refresh, OP_EXEC_DEFAULT, NULL);
			}

			UI_layout_separator(row, 1.0f, UI_BTYPE_SEPR);
			UI_block_func_set(block, file_draw_check_cb, NULL, NULL);
			but = uiDefBut_RNA(block, UI_BTYPE_TEXT, "", 0, 0, 0, UI_UNIT_Y, &ptr, "directory", 0, 0, 0);
			UI_but_funcN_set(but, file_directory_enter_handle, NULL, but, MEM_freeN, MEM_dupallocN);
			UI_block_func_set(block, NULL, NULL, NULL);
			UI_layout_separator(row, 1.0f, UI_BTYPE_SEPR);
		}
	}
}

void file_header_region_panels_register(ARegionType *art) {
	PanelType *pt = static_cast<PanelType *>(MEM_callocN(sizeof(PanelType), "SpaceFile::PanelType::Header"));
	LIB_strcpy(pt->idname, ARRAY_SIZE(pt->idname), "FILE_PT_directory_path");
	LIB_strcpy(pt->label, ARRAY_SIZE(pt->label), "Directory Path");
	pt->flag = PANEL_TYPE_NO_HEADER;
	pt->poll = file_panel_operator_poll;
	pt->draw = file_panel_header_buttons_draw;
	LIB_addtail(&art->paneltypes, pt);
}

/** \} */
