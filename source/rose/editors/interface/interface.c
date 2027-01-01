#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_userdef_types.h"
#include "DNA_vector_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"

#include "UI_interface.h"
#include "UI_resource.h"
#include "UI_view2d.h"

#include "KER_context.h"
#include "KER_screen.h"

#include "GPU_framebuffer.h"
#include "GPU_matrix.h"
#include "GPU_state.h"

#include "LIB_ghash.h"
#include "LIB_listbase.h"
#include "LIB_math_base.h"
#include "LIB_math_vector.h"
#include "LIB_rect.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "WM_api.h"
#include "WM_handler.h"
#include "WM_window.h"

#include "RFT_api.h"

#include "interface_intern.h"

#include <stdlib.h>
#include <ctype.h>
#include <stdio.h>

static void ui_def_but_rna__menu(struct rContext *C, uiLayout *layout, void *but_p);
static void ui_def_but_rna__panel_type(struct rContext *c, uiLayout *layout, void *arg);
static void ui_def_but_rna__menu_type(struct rContext *c, uiLayout *layout, void *but_p);

/* -------------------------------------------------------------------- */
/** \name UI Style
 * \{ */

static uiStyle GStyleDefault;

ROSE_INLINE uiStyle *ui_style_new(const char *name, int uifont, void *vmem) {
	uiStyle *style = vmem ? (uiStyle *)vmem : (uiStyle *)MEM_mallocN(sizeof(uiStyle), "uiStyle");
	memset(style, 0, sizeof(uiStyle));

	LIB_strcpy(style->name, sizeof(style->name), name);

	style->widget.fontid = uifont;
	style->widget.points = 11.0f;
	style->widget.weight = 1.0f;
	style->widget.shadow = 1;
	style->widget.shadow_alpha = 0.5f;
	style->widget.shadow_color = 0.0f;

	RFT_cache_flush_set_fn(widgetbase_draw_cache_flush);

	return style;
}

ROSE_INLINE uiStyle *ui_style_default(void) {
	uiStyle *style = ui_style_new("Default Style", RFT_default(), &GStyleDefault);
	RFT_default_size(style->widget.points);
	return style;
}

const uiStyle *UI_style_get() {
	return ui_style_default();
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button (#Button) State
 * \{ */

bool ui_but_is_editable(const uiBut *but) {
	return !ELEM(but->type, UI_BTYPE_LABEL, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE);
}

bool ui_but_is_editable_as_text(const uiBut *but) {
	return ELEM(but->type, UI_BTYPE_TEXT, UI_BTYPE_NUM);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Region (#ARegion) Spatial
 * \{ */

void ui_region_winrct_get_no_margin(const ARegion *region, rcti *r_rect) {
	uiBlock *block = (uiBlock *)region->uiblocks.first;
	if (block && (block->flag & UI_BLOCK_LOOP)) {
		LIB_rcti_rctf_copy_floor(r_rect, &block->rect);
		LIB_rcti_translate(r_rect, region->winrct.xmin, region->winrct.ymin);
	}
	else {
		*r_rect = region->winrct;
	}
}

void ui_window_to_region(const ARegion *region, int *x, int *y) {
	*x -= region->winrct.xmin;
	*y -= region->winrct.ymin;
}

uiBut *ui_region_find_first_but_test_flag(ARegion *region, int flag_include, int flag_exclude) {
	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
			if (((but->flag & flag_include) == flag_include) && ((but->flag & flag_exclude) == 0)) {
				return but;
			}
		}
	}

	return NULL;
}

bool ui_region_contains_point_px(const ARegion *region, const int xy[2]) {
	rcti winrct;
	ui_region_winrct_get_no_margin(region, &winrct);
	if (!LIB_rcti_isect_pt_v(&winrct, xy)) {
		return false;
	}

	/* also, check that with view2d, that the mouse is not over the scroll-bars
	 * NOTE: care is needed here, since the mask rect may include the scroll-bars
	 * even when they are not visible, so we need to make a copy of the mask to
	 * use to check
	 */
	if (region->v2d.mask.xmin != region->v2d.mask.xmax) {
		const View2D *v2d = &region->v2d;
		int mx = xy[0], my = xy[1];

		ui_window_to_region(region, &mx, &my);
		if (!LIB_rcti_isect_pt(&v2d->mask, mx, my)) {
			return false;
		}
	}

	return true;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Button
 * \{ */

ROSE_STATIC void ui_but_free(rContext *C, uiBut *but);

ROSE_INLINE bool ui_but_equals_old(const uiBut *but_new, const uiBut *but_old) {
	if (but_new->type != but_old->type) {
		return false;
	}
	if (but_new->retval != but_old->retval) {
		return false;
	}
	if (but_new->rna_pointer.data != but_old->rna_pointer.data || but_new->rna_property != but_old->rna_property || but_new->rna_index != but_old->rna_index) {
		return false;
	}
	if (but_new->poin != but_old->poin || but_new->pointype != but_old->pointype) {
		return false;
	}
	if (but_new->op_type != but_old->op_type || but_new->op_context != but_old->op_context || but_new->op_pointer != but_old->op_pointer) {
		return false;
	}
	if (but_new->func != but_old->func) {
		return false;
	}
	if (but_new->funcN != but_old->funcN) {
		return false;
	}
	if (but_new->block_create_func != but_old->block_create_func) {
		return false;
	}
	return true;
}

ROSE_INLINE uiBut *ui_but_find_old(uiBlock *block_old, const uiBut *but_new) {
	LISTBASE_FOREACH(uiBut *, but, &block_old->buttons) {
		if (ui_but_equals_old(but_new, but)) {
			return but;
		}
	}
	return NULL;
}

ROSE_INLINE void ui_but_update_old_active_from_new(uiBut *old, uiBut *but) {
	memcpy(&old->rect, &but->rect, sizeof(rctf));

	old->rect = but->rect;
	old->icon = but->icon;
	
	switch (old->type) {
		default: {
			/** Nothing to do here, this is button specific updates. */
		} break;
	}
}

ROSE_STATIC bool ui_but_update_from_old_block(rContext *C, uiBlock *block, uiBut **but_p, uiBut **old_p) {
	uiBlock *oldblock = block->oldblock;

	uiBut *but = *but_p;
	uiBut *old = *old_p;

	if (old == NULL || !ui_but_equals_old(but, old)) {
		old = ui_but_find_old(oldblock, but);
	}
	*old_p = (old) ? old->next : NULL;

	if (!old) {
		return false;
	}

	bool was_active = (old->active != NULL);
	if (was_active || old->semi_modal_state) {
		LIB_remlink(&oldblock->buttons, old);
		LIB_insertlinkafter(&block->buttons, but, old);
		old->block = block;

		*but_p = old;

		ui_but_update_old_active_from_new(old, but);

		LIB_remlink(&block->buttons, but);
		ui_but_free(C, but);
	}
	else {
		LIB_remlink(&oldblock->buttons, old);
		
		ui_but_free(C, old);
	}
	return was_active;
}

ROSE_STATIC void ui_but_mem_delete(uiBut *but) {
	if (but->op_pointer) {
		WM_operator_properties_free(but->op_pointer);
		MEM_freeN(but->op_pointer);
	}

	if (but->argN) {
		but->free_argN_func(but->argN);
	}

	MEM_SAFE_FREE(but->placeholder);
	MEM_freeN(but);
}

ROSE_STATIC void ui_but_free(rContext *C, uiBut *but) {
	if (but->active) {
		if (C) {
			ui_but_active_free(C, but);
		}
		else {
			MEM_freeN(but->active);
		}
	}
	ui_but_mem_delete(but);
}

bool ui_block_is_menu(const uiBlock *block) {
	return ((block->flag & UI_BLOCK_LOOP) != 0) && ((block->flag & UI_BLOCK_KEEP_OPEN) == 0);
}

bool ui_block_is_popover(const uiBlock *block) {
	return (block->flag & UI_BLOCK_POPOVER) != 0;
}

bool ui_block_is_popup_any(const uiBlock *block) {
	return (ui_block_is_menu(block) || ui_block_is_popover(block));
}

void ui_block_to_region_fl(const ARegion *region, const uiBlock *block, float *x, float *y) {
	const int getsizex = LIB_rcti_size_x(&region->winrct) + 1;
	const int getsizey = LIB_rcti_size_y(&region->winrct) + 1;

	float gx = *x;
	float gy = *y;

	if (block->panel) {
		gx += block->panel->ofsx;
		gy += block->panel->ofsy;
	}

	*x = ((float)getsizex) * (0.5f + 0.5f * (gx * block->winmat[0][0] + gy * block->winmat[1][0] + block->winmat[3][0]));
	*y = ((float)getsizey) * (0.5f + 0.5f * (gx * block->winmat[0][1] + gy * block->winmat[1][1] + block->winmat[3][1]));
}

void ui_block_to_window_fl(const ARegion *region, const uiBlock *block, float *x, float *y) {
	ui_block_to_region_fl(region, block, x, y);
	*x += region->winrct.xmin;
	*y += region->winrct.ymin;
}

void ui_block_to_window_rctf(const ARegion *region, const uiBlock *block, rctf *dst, const rctf *src) {
	memcpy(dst, src, sizeof(rctf));
	ui_block_to_window_fl(region, block, &dst->xmin, &dst->ymin);
	ui_block_to_window_fl(region, block, &dst->xmax, &dst->ymax);
}

void ui_window_to_block_rctf(const ARegion *region, const uiBlock *block, rctf *dst, const rctf *src) {
	memcpy(dst, src, sizeof(rctf));
	ui_window_to_block_fl(region, block, &dst->xmin, &dst->ymin);
	ui_window_to_block_fl(region, block, &dst->xmax, &dst->ymax);
}

void ui_window_to_block_fl(const ARegion *region, const uiBlock *block, float *x, float *y) {
	const float getsizex = (float)LIB_rcti_size_x(&region->winrct) + 1;
	const float getsizey = (float)LIB_rcti_size_y(&region->winrct) + 1;
	const int sx = region->winrct.xmin;
	const int sy = region->winrct.ymin;

	const float a = 0.5f * getsizex * block->winmat[0][0];
	const float b = 0.5f * getsizex * block->winmat[1][0];
	const float c = 0.5f * getsizex * (1.0f + block->winmat[3][0]);

	const float d = 0.5f * getsizey * block->winmat[0][1];
	const float e = 0.5f * getsizey * block->winmat[1][1];
	const float f = 0.5f * getsizey * (1.0f + block->winmat[3][1]);

	const float px = *x - sx;
	const float py = *y - sy;

	*y = (a * (py - f) + d * (c - px)) / (a * e - d * b);
	*x = (px - b * (*y) - c) / a;

	if (block->panel) {
		*x -= block->panel->ofsx;
		*y -= block->panel->ofsy;
	}
}

ROSE_INLINE void ui_but_to_pixelrect(rcti *rect, const ARegion *region, const uiBlock *block, const uiBut *but) {
	rctf rectf;
	rcti recti;

	ui_block_to_window_rctf(region, block, &rectf, (but) ? &but->rect : &block->rect);
	LIB_rcti_rctf_copy_round(&recti, &rectf);
	LIB_rcti_translate(&recti, -region->winrct.xmin, -region->winrct.ymin);
	memcpy(rect, &recti, sizeof(recti));
}

ROSE_INLINE uiBut *ui_but_new(int button_type) {
	uiBut *but = NULL;

	switch (button_type) {
		case UI_BTYPE_SEPR_LINE: {
			but = (uiBut *)MEM_callocN(sizeof(uiButSeprLine), "uiButSeprLine");
		} break;
		default: {
			but = (uiBut *)MEM_callocN(sizeof(uiBut), "uiBut");
		} break;
	}

	but->type = button_type;
	return but;
}

ROSE_STATIC void ui_but_icon(uiBut *but, int icon, const int flag) {
	but->icon = icon;
	but->flag |= flag;

	if (but->str[0]) {
		but->draw |= UI_BUT_ICON_LEFT;
	}
}

ROSE_INLINE void ui_but_submenu_enable(uiBlock *block, uiBut *but) {
	but->flag |= UI_ICON_SUBMENU;
	block->hints |= UI_BLOCK_CONTAINS_SUBMENU_HINT;
}

ROSE_STATIC uiBut *ui_def_but(uiBlock *block, uiButtonTypeWithPointerType descr, const char *str, int x, int y, int width, int height, void *pointer, float min, float max) {
	ROSE_assert((width >= 0 && height >= 0) || (descr.button_type == UI_BTYPE_SEPR));

	if ((descr.pointer_type & UI_POINTER_TYPES) != 0) {
		if (pointer == NULL) {
			ROSE_assert(0);
			return NULL;
		}
	}

	LIB_addtail(&block->buttons, ui_but_new(descr.button_type));
	uiBut *but = (uiBut *)block->buttons.last;

	but->pointype = descr.pointer_type & UI_POINTER_TYPES;
	but->bit = (descr.pointer_type & UI_POINTER_BIT) != 0;
	but->bitnr = descr.bit_index;
	but->retval = 0;
	LIB_strcpy(but->str, ARRAY_SIZE(but->str), str);
	but->rect.xmin = x;
	but->rect.ymin = y;
	but->rect.xmax = but->rect.xmin + width;
	but->rect.ymax = but->rect.ymin + height;

	but->poin = (char *)pointer;
	but->hardmin = but->softmin = min;
	but->hardmax = but->softmax = max;

	but->emboss = block->emboss;
	but->block = block;

	but->func = block->func;
	but->func_arg1 = block->func_arg1;
	but->func_arg2 = block->func_arg2;

	but->position = -1;

	const bool text_left = ELEM(but->type, UI_BTYPE_MENU, UI_BTYPE_TEXT, UI_BTYPE_LABEL);
	if ((block->flag & UI_BLOCK_LOOP) && !ui_block_is_popover(block) || text_left) {
		but->draw |= (UI_BUT_TEXT_LEFT | UI_BUT_ICON_LEFT);
	}

	if (!ELEM(but->type, UI_BTYPE_BUT, UI_BTYPE_LABEL, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE, UI_BTYPE_BUT_MENU, UI_BTYPE_PULLDOWN)) {
		but->flag |= UI_UNDO;
	}

	if (block->layout) {
		ui_layout_add_but(block->layout, but);
	}

	return but;
}

ROSE_STATIC uiBut *ui_def_but_rna(uiBlock *block, int type, const char *str, int x, int y, int width, int height, PointerRNA *ptr, PropertyRNA *property, int index, float min, float max) {
	ePropertyType proptype = RNA_property_type(property);
	int icon = 0;
	uiMenuCreateFunc func = NULL;

	if ((proptype == PROP_ENUM) && ELEM(type, UI_BTYPE_MENU)) {
		bool free;
		const EnumPropertyItem *item;
		RNA_property_enum_items(NULL, ptr, property, &item, NULL, &free);

		int value;
		if (type == UI_BTYPE_MENU) {
			value = RNA_property_enum_get(ptr, property);
		}
		else {
			value = (int)max;
		}

		const int i = RNA_enum_from_value(item, value);
		if (i != -1) {
			if (!str) {
				str = item[i].name;
			}
			icon = item[i].icon;
		}
		else {
			if (!str) {
				if (type == UI_BTYPE_MENU) {
					str = "";
				}
				else {
					str = RNA_property_name(property);
				}
			}
		}

		if (type == UI_BTYPE_MENU) {
			func = ui_def_but_rna__menu;
		}

		if (free) {
			MEM_freeN(item);
		}
	}
	else {
		if (!str) {
			str = RNA_property_name(property);
		}
	}

	float step = -1.0f;
	float precision = -1.0f;
	if (proptype == PROP_INT) {
		int hardmin, hardmax, softmin, softmax, int_step;

		RNA_property_int_range(ptr, property, &hardmin, &hardmax);
		RNA_property_int_ui_range(ptr, property, &softmin, &softmax, &int_step);

		if (min == max) {
			min = hardmin;
			max = hardmax;
		}
		step = int_step;
		precision = 0;
	}
	else if (proptype == PROP_FLOAT) {
		float hardmin, hardmax, softmin, softmax;

		RNA_property_float_range(ptr, property, &hardmin, &hardmax);
		RNA_property_float_ui_range(ptr, property, &softmin, &softmax, &step, &precision);

		if (min == max) {
			min = hardmin;
			max = hardmax;
		}
	}
	else if (proptype == PROP_STRING) {
		min = 0;
		max = RNA_property_string_max_length(property);
		/* NOTE: 'max' may be zero (code for dynamically resized array). */
	}

	uiBut *but = ui_def_but(block, BUTTP1(type), str, x, y, width, height, NULL, min ,max);

	but->rna_pointer = *ptr;
	but->rna_property = property;

	if (RNA_property_array_check(but->rna_property)) {
		but->rna_index = index;
	}
	else {
		but->rna_index = 0;
	}

	if (icon) {
		ui_but_icon(but, icon, UI_HAS_ICON);
	}

	if (type == UI_BTYPE_MENU) {
		if (but->emboss == UI_EMBOSS_PULLDOWN) {
			ui_but_submenu_enable(block, but);
		}
	}

	if (func) {
		but->menu_create_func = func;
		but->poin = (void *)but;
	}

	return but;
}

ROSE_STATIC uiBut *ui_def_but_rna_propname(uiBlock *block, int type, const char *str, int x, int y, int width, int height, PointerRNA *ptr, const char *propname, int index, float min, float max) {
	PropertyRNA *property = RNA_struct_find_property(ptr, propname);

	uiBut *but = NULL;
	if (property) {
		but = ui_def_but_rna(block, type, str, x, y, width, height, ptr, property, index, min, max);
	}
	else {
		but = ui_def_but(block, BUTTP1(type), str, x, y, width, height, NULL, min, max);
		but->flag |= UI_DISABLED;
	}

	return but;
}

uiBut *uiDefButEx_RNA(uiBlock *block, int type, const char *str, int x, int y, int width, int height, PointerRNA *ptr, PropertyRNA *property, int index, float min, float max) {
	uiBut *but = ui_def_but_rna(block, type, str, x, y, width, height, ptr, property, index, min, max);
	ui_but_update(but, false);
	return but;
}

uiBut *uiDefBut_RNA(uiBlock *block, int type, const char *str, int x, int y, int width, int height, PointerRNA *ptr, const char *propname, int index, float min, float max) {
	uiBut *but = ui_def_but_rna_propname(block, type, str, x, y, width, height, ptr, propname, index, min, max);
	ui_but_update(but, false);
	return but;
}

uiBut *uiDefAutoBut_RNA(uiBlock *block, PointerRNA *ptr, PropertyRNA *property, int index, const char *name, int icon, int x, int y, int width, int height) {
	uiBut *but;

	switch (RNA_property_type(property)) {
		case PROP_INT:
		case PROP_FLOAT: {
			if (RNA_property_array_check(property) && index == -1) {
				if (ELEM(RNA_property_subtype(property), PROP_COLOR)) {
					// but = uiDefButEx_RNA(block, UI_BTYPE_COLOR, name, x, y, width, height, ptr, property, -1, 0, 0);
				}
				else {
					return NULL;
				}
			}
			else {
				const int button_type = UI_BTYPE_NUM;
				// ROSE_assert(ELEM(button_type, UI_BTYPE_NUM, UI_BTYPE_NUM_SLIDER));

				but = uiDefButEx_RNA(block, button_type, name, x, y, width, height, ptr, property, index, 0, 0);
			}
		} break;
		default: {
			but = NULL;
		} break;
	}

	return but;
}

uiBut *uiDefBut(uiBlock *block, uiButtonTypeWithPointerType descr, const char *str, int x, int y, int width, int height, void *pointer, float min, float max) {
	uiBut *but = ui_def_but(block, descr, str, x, y, width, height, pointer, min, max);
	ui_but_update(but, false);
	return but;
}

uiBut *uiDefMenuBut(uiBlock *block, uiMenuCreateFunc func, void *arg, const char *str, int x, int y, int width, int height) {
	uiBut *but = ui_def_but(block, BUTTP1(UI_BTYPE_PULLDOWN), str, x, y, width, height, arg, 0, 0);
	but->menu_create_func = func;
	ui_but_update(but, false);
	return but;
}

uiBut *uiDefIconTextMenuBut(uiBlock *block, uiMenuCreateFunc func, void *arg, int icon, const char *str, int x, int y, int width, int height) {
	uiBut *but = ui_def_but(block, BUTTP1(UI_BTYPE_PULLDOWN), str, x, y, width, height, arg, 0, 0);
	
	ui_but_icon(but, icon, UI_HAS_ICON);
	ui_but_submenu_enable(block, but);
	but->draw |= UI_BUT_ICON_LEFT;

	but->menu_create_func = func;
	ui_but_update(but, false);
	return but;
}

uiBut *uiDefIconBut(uiBlock *block, uiButtonTypeWithPointerType descr, int icon, int x, int y, int width, int height, void *pointer, float min, float max) {
	uiBut *but = ui_def_but(block, descr, "", x, y, width, height, pointer, 0, 0);
	if (icon) {
		ui_but_icon(but, icon, UI_HAS_ICON);
	}
	ui_but_update(but, false);
	return but;
}

uiBut *uiDefIconTextBut(uiBlock *block, uiButtonTypeWithPointerType descr, int icon, const char *str, int x, int y, int width, int height, void *pointer, float min, float max) {
	uiBut *but = ui_def_but(block, descr, str, x, y, width, height, pointer, 0, 0);
	ui_but_icon(but, icon, UI_HAS_ICON);
	ui_but_update(but, false);
	but->draw |= UI_BUT_ICON_LEFT;
	return but;
}

void UI_but_operator_set(struct uiBut *but, struct wmOperatorType *ot, eOpCallContext opcontext, const struct PointerRNA *ptr) {
	but->op_type = ot;
	but->op_context = opcontext;
	
	if (but->op_pointer) {
		WM_operator_properties_free(but->op_pointer);
		but->op_pointer = NULL;
	}

	if (ptr) {
		but->op_pointer = (PointerRNA *)MEM_mallocN(sizeof(PointerRNA), __func__);
		memcpy(but->op_pointer, ptr, sizeof(PointerRNA));
	}
}

void uiButEnableFlag(uiBut *but, int flag) {
	but->flag |= flag;
}
void uiButDisableFlag(uiBut *but, int flag) {
	but->flag &= flag;
}

void uiButEnableDrawFlag(uiBut *but, int flag) {
	but->draw |= flag;
}

void uiButDisableDrawFlag(uiBut *but, int flag) {
	but->draw &= flag;
}

void UI_but_row_set(uiBut *but, int row) {
	but->draw |= UI_BUT_GRID;
	but->draw |= UI_BUT_ROW;
	but->draw |= DRAW_INDX(row);
}

void UI_but_execute(rContext *C, ARegion *region, uiBut *but) {
	void *active_back;
	ui_but_execute_begin(C, region, but, &active_back);
	/* Value is applied in begin. No further action required. */
	ui_but_execute_end(C, region, but, active_back);
}

void UI_but_funcN_set(uiBut *but, uiButHandleNFunc funcN, void *argN, void *arg2, uiButtonArgNFree free_fn, uiButtonArgNCopy copy_fn) {
	if (but->argN) {
		but->free_argN_func(but->argN);
	}

	but->funcN = funcN;
	but->argN = argN;
	but->free_argN_func = free_fn;
	but->copy_argN_func = copy_fn;
	but->func_arg2 = arg2;
}

void UI_but_add_shortcut(uiBut *but, const char *shortcut_str, const bool do_strip) {
	if (do_strip && (but->flag & UI_HAS_SEP_CHAR)) {
		const char *end = but->str + ARRAY_SIZE(but->str);
		const char *itr = LIB_strnext(but->str, end, but->str, UI_SEP_CHAR);
		if (itr != end) {
			but->str[itr - but->str] = '\0';
		}
		but->flag &= ~UI_HAS_SEP_CHAR;
	}

	/* without this, just allow stripping of the shortcut */
	if (shortcut_str == NULL) {
		return;
	}

	LIB_strnformat(but->str, ARRAY_SIZE(but->str), "%s" UI_SEP_CHAR_S "%s", but->str, shortcut_str);
	but->flag |= UI_HAS_SEP_CHAR;
	ui_but_update(but, false);
}

ROSE_STATIC char *ui_but_event_operator_string_from_operator(const rContext *C, wmOperatorType *ot, PointerRNA *ptr, eOpCallContext context) {
	ROSE_assert(ot != NULL);
	return WM_key_event_operator_string(C, ot->idname, context, ptr ? ptr->data : NULL, true);
}

ROSE_STATIC char *ui_but_event_operator_string(const rContext *C, uiBut *but) {
	if (but->op_type != NULL) {
		return ui_but_event_operator_string_from_operator(C, but->op_type, but->op_pointer, but->op_context);
	}

	return NULL;
}

ROSE_STATIC char *ui_but_event_property_operator_string(const rContext *C, uiBut *but) {
	return NULL;
}

ROSE_STATIC void ui_menu_block_set_keymaps(const rContext *C, uiBlock *block) {
	ROSE_assert(block->flag & (UI_BLOCK_LOOP | UI_BLOCK_SHOW_SHORTCUT_ALWAYS));

	/* only do it before bounding */
	if (block->rect.xmin != block->rect.xmax) {
		return;
	}

	LISTBASE_FOREACH (uiBut *, but, &block->buttons) {
		if (block->flag & UI_BLOCK_SHOW_SHORTCUT_ALWAYS) {
			/* Skip icon-only buttons (as used in the toolbar). */
			if (but->drawstr[0] == '\0') {
				continue;
			}
			if (((block->flag & UI_BLOCK_POPOVER) == 0) && ui_but_is_tool(but)) {
				/* For non-popovers, shown in shortcut only
				 * (has special shortcut handling code). */
				continue;
			}
		}
		else if (but->emboss != UI_EMBOSS_PULLDOWN) {
			continue;
		}

		char *shortcut = NULL;
		if ((shortcut = ui_but_event_operator_string(C, but))) {
			UI_but_add_shortcut(but, shortcut, false);
			MEM_freeN(shortcut);
		}
		else if ((shortcut = ui_but_event_property_operator_string(C, but))) {
			UI_but_add_shortcut(but, shortcut, false);
			MEM_freeN(shortcut);
		}
	}
}

const char *UI_but_placeholder_get(const uiBut *but) {
	const char *placeholder = (but->placeholder) ? but->placeholder : NULL;

	if (!placeholder && but->rna_property) {
		// Extract from PropertyRNA ?
	}

	return placeholder;
}

bool ui_but_contains_px_icon(const struct uiBut *but, const struct ARegion *region, const wmEvent *evt) {
	rcti rect;
	float x = evt->mouse_xy[0], y = evt->mouse_xy[1];
	ui_window_to_block_fl(region, but->block, &x, &y);
	LIB_rcti_rctf_copy(&rect, &but->rect);

	if (but->drag & UI_DRAG_FULL_BUT) {
		/* use button size itself */
	}
	else if (but->draw & UI_BUT_ICON_LEFT) {
		rect.xmax = rect.xmin + LIB_rcti_size_y(&rect);
	}
	else {
		const int delta = LIB_rcti_size_x(&rect) - LIB_rcti_size_y(&rect);
		rect.xmin += delta / 2;
		rect.xmax -= delta / 2;
	}

	return LIB_rcti_isect_pt(&rect, x, y);
}

bool ui_but_contains_px(const uiBut *but, const ARegion *region, const int xy[2]) {
	uiBlock *block = but->block;
	if (!ui_region_contains_point_px(region, xy)) {
		return false;
	}

	float mx = xy[0], my = xy[1];
	ui_window_to_block_fl(region, block, &mx, &my);

	if (!ui_but_contains_pt(but, mx, my)) {
		return false;
	}

	return true;
}

bool ui_but_contains_pt(const uiBut *but, float mx, float my) {
	return LIB_rctf_isect_pt(&but->rect, mx, my);
}

bool ui_but_contains_rect(const uiBut *but, const rctf *rect) {
	return LIB_rctf_isect(&but->rect, rect, NULL);
}

uiBut *ui_block_active_but_get(const uiBlock *block) {
	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		if (but->active) {
			return but;
		}
	}
	return NULL;
}

uiBut *ui_region_find_active_but(const ARegion *region) {
	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		uiBut *but = ui_block_active_but_get(block);
		if (but) {
			return but;
		}
	}
	return NULL;
}

uiBut *ui_context_find_active_but(const rContext *C) {
	return ui_context_find_active_but_ex(CTX_wm_region(C));
}

ROSE_INLINE bool ui_but_is_interactive_ex(const uiBut *but, const bool labeledit, const bool for_tooltip) {
	/* NOTE: #UI_BTYPE_LABEL is included for highlights, this allows drags. */
	if (ELEM(but->type, UI_BTYPE_LABEL)) {
		if (for_tooltip) {
			/* It's important labels are considered interactive for the purpose of showing tooltip. */
			if (!ui_but_drag_is_draggable(but)) {
				return false;
			}
		}
		else {
			if (!ui_but_drag_is_draggable(but)) {
				return false;
			}
		}
	}

	if (ELEM(but->type, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE)) {
		return false;
	}
	if (but->flag & UI_HIDDEN) {
		return false;
	}
	if (but->flag & UI_SCROLLED) {
		return false;
	}
	if ((but->type == UI_BTYPE_TEXT) && ELEM(but->emboss, UI_EMBOSS_NONE, UI_EMBOSS_NONE_OR_STATUS) && !labeledit) {
		return false;
	}
	return true;
}

uiBut *ui_but_find_mouse_over_ex(const ARegion *region, const int xy[2]) {
	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		float x = xy[0], y = xy[1];
		ui_window_to_block_fl(region, block, &x, &y);
		LISTBASE_FOREACH_BACKWARD(uiBut *, but, &block->buttons) {
			if (but->flag & UI_DISABLED || ELEM(but->type, UI_BTYPE_SEPR)) {
				continue;
			}
			if (ui_but_is_interactive_ex(but, true, false)) {
				if (ui_but_contains_pt(but, x, y)) {
					return but;
				}
			}
		}
	}
	return NULL;
}

uiBut *ui_but_drag_multi_edit_get(uiBut *but) {
	uiBut *return_but = NULL;

	ROSE_assert(but->flag & UI_DRAG_MULTI);

	LISTBASE_FOREACH (uiBut *, but_iter, &but->block->buttons) {
		if (but_iter->editstr) {
			return_but = but_iter;
			break;
		}
	}

	return return_but;
}

bool ui_but_is_editing(const uiBut *but) {
	return but->editstr != NULL;
}

bool ui_but_is_tool(const uiBut *but) {
	if (but->op_type) {
		if (but->op_type == WM_operatortype_find("WM_OT_tool_set_by_id", true)) {
			return true;
		}
	}
	return false;
}

bool ui_but_is_float(const uiBut *but) {
	if (but->pointype == UI_POINTER_FLOAT && but->poin) {
		return true;
	}
	if (but->rna_property && RNA_property_type(but->rna_property) == PROP_FLOAT) {
		return true;
	}

	return false;
}

int ui_but_unit_type_get(const uiBut *but) {
	if (but->rna_property == NULL) {
		return 0;
	}
	return RNA_SUBTYPE_UNIT(RNA_property_subtype(but->rna_property));
}

bool ui_but_is_unit(const uiBut *but) {
	const int unit_type = ui_but_unit_type_get(but);

	if (unit_type == PROP_UNIT_NONE) {
		return false;
	}

	return true;
}

/**
 * \param float_precision: Override the button precision.
 */
static void ui_get_but_string_unit(uiBut *but, char *str, int str_maxncpy, double value, bool pad, int float_precision) {
	const int unit_type = ui_but_unit_type_get(but);
	int precision;

	ROSE_assert(0 /* unit->scale_length > 0.0f */);

	/* Use precision override? */
	if (float_precision == -1) {
		/* Sanity checks */
		precision = ui_but_get_float_precision(but);
		if (precision > 6) {
			precision = 6;
		}
		else if (precision == -1) {
			precision = 2;
		}
	}
	else {
		precision = float_precision;
	}

	ROSE_assert_unreachable();
}

/* Maximum number of digits of precision (not number of decimal places)
 * to display for float values. Note that the UI_FLOAT_VALUE_DISPLAY_*
 * defines that follow depend on this. */
#define UI_PRECISION_FLOAT_MAX 6

/* Values exceeding this range are displayed as "inf" / "-inf".
 * This range is almost FLT_MAX to -FLT_MAX, but each is truncated
 * to our display precision, set by UI_PRECISION_FLOAT_MAX. Each
 * is approximately `FLT_MAX / 1.000001` but that calculation does
 * not give us the explicit zeros needed for this exact range. */
#define UI_FLOAT_VALUE_DISPLAY_MAX 3.402820000e+38F
#define UI_FLOAT_VALUE_DISPLAY_MIN -3.402820000e+38F

int ui_calc_float_precision(int precision, double value) {
	static const double pow10_neg[UI_PRECISION_FLOAT_MAX + 1] = {1e0, 1e-1, 1e-2, 1e-3, 1e-4, 1e-5, 1e-6};
	static const double max_pow = 10000000.0; /* pow(10, UI_PRECISION_FLOAT_MAX) */

	ROSE_assert(precision <= UI_PRECISION_FLOAT_MAX);
	ROSE_assert(fabs(pow10_neg[precision] - pow(10, -precision)) < 1e-16);

	/* Check on the number of decimal places need to display the number,
	 * this is so 0.00001 is not displayed as 0.00,
	 * _but_, this is only for small values as 10.0001 will not get the same treatment.
	 */
	value = fabs(value);
	if ((value < pow10_neg[precision]) && (value > (1.0 / max_pow))) {
		int value_i = round(value * max_pow);
		if (value_i != 0) {
			const int prec_span = 3; /* show: 0.01001, 5 would allow 0.0100001 for eg. */
			int test_prec;
			int prec_min = -1;
			int dec_flag = 0;
			int i = UI_PRECISION_FLOAT_MAX;
			while (i && value_i) {
				if (value_i % 10) {
					dec_flag |= 1 << i;
					prec_min = i;
				}
				value_i /= 10;
				i--;
			}

			/* even though its a small value, if the second last digit is not 0, use it */
			test_prec = prec_min;

			dec_flag = (dec_flag >> (prec_min + 1)) & ((1 << prec_span) - 1);

			while (dec_flag) {
				test_prec++;
				dec_flag = dec_flag >> 1;
			}

			precision = ROSE_MAX(test_prec, precision);
		}
	}

	CLAMP(precision, 0, UI_PRECISION_FLOAT_MAX);

	return precision;
}

ROSE_INLINE int ui_but_get_float_precision(uiBut *but) {
	return 1.0f;
}

ROSE_INLINE float ui_but_get_float_step_size(uiBut *but) {

	return 1.0f;
}

ROSE_INLINE bool ui_but_hide_fraction(uiBut *but, double value) {
	/* Hide the fraction if both the value and the step are exact integers. */
	if (floor(value) == value) {
		const float step = ui_but_get_float_step_size(but) * 1e-2f;

		if (floorf(step) == step) {
			/* Don't hide if it has any unit except frame count. */
			switch (ui_but_unit_type_get(but)) {
				case PROP_UNIT_NONE:
					return true;

				default:
					return false;
			}
		}
	}

	return false;
}

ROSE_INLINE int ui_but_calc_float_precision(uiBut *but, double value) {
	int precision = ui_but_get_float_precision(but);

	if (precision < 0) {
		precision = (but->hardmax < 10) ? 3 : 2;
	}
	return ui_calc_float_precision(precision, value);
}

bool ui_but_string_set(rContext *C, uiBut *but, const char *str) {
	if (but->rna_property && but->rna_pointer.data && ELEM(but->type, UI_BTYPE_TEXT)) {
		if (RNA_property_editable(&but->rna_pointer, but->rna_property)) {
			const ePropertyType type = RNA_property_type(but->rna_property);

			switch (type) {
				case PROP_STRING: {
					RNA_property_string_set(&but->rna_pointer, but->rna_property, str);
				} break;
				default: {
					ROSE_assert_unreachable();
				} break;
			}

			return true;
		}

		return false;
	}

	ROSE_assert_unreachable();
	return false;
}

static int ui_but_is_pushed_ex(uiBut *but, double *value) {
	int is_push = 0;

	switch (but->type) {
		case UI_BTYPE_BUT:
			is_push = -1;
			break;
		default:
			is_push = -1;
			break;
	}

	return is_push;
}

static void ui_but_update_select_flag(uiBut *but, double *value) {
	switch (ui_but_is_pushed_ex(but, value)) {
		case true:
			but->flag |= UI_SELECT;
			break;
		case false:
			but->flag &= ~UI_SELECT;
			break;
	}
}

/* avoid unneeded calls to ui_but_value_get */
#define UI_BUT_VALUE_UNSET DBL_MAX
#define UI_GET_BUT_VALUE_INIT(_but, _value) \
	if (_value == DBL_MAX) {                \
		ui_but_value_get(_but, &(_value));  \
	}                                       \
	((void)0)

#define B_NOP -1

void ui_but_value_set(uiBut *but, double value) {
	if (but->rna_property) {
		PropertyRNA *property = but->rna_property;

		if (RNA_property_editable(&but->rna_pointer, property)) {
			switch (RNA_property_type(property)) {
				case PROP_BOOLEAN: {
					if (RNA_property_array_check(property)) {
						RNA_property_boolean_set_index(&but->rna_pointer, property, but->rna_index, (bool)value);
					}
					else {
						RNA_property_boolean_set(&but->rna_pointer, property, (bool)value);
					}
				} break;
				case PROP_INT: {
					if (RNA_property_array_check(property)) {
						RNA_property_int_set_index(&but->rna_pointer, property, but->rna_index, (int)value);
					}
					else {
						RNA_property_int_set(&but->rna_pointer, property, (int)value);
					}
				} break;
				case PROP_FLOAT: {
					if (RNA_property_array_check(property)) {
						RNA_property_float_set_index(&but->rna_pointer, property, but->rna_index, (float)value);
					}
					else {
						RNA_property_float_set(&but->rna_pointer, property, (float)value);
					}
				} break;
				case PROP_ENUM: {
					RNA_property_enum_set(&but->rna_pointer, property, value);
				} break;
				default: {
					ROSE_assert_unreachable();
				} break;
			}
		}

		value = UI_BUT_VALUE_UNSET;
	}
	else if (but->pointype != UI_POINTER_NONE) {
		switch (but->pointype) {
			case UI_POINTER_CHAR: {
				value = round_db_to_uchar_clamp(value);
			} break;
			case UI_POINTER_SHORT: {
				value = round_db_to_short_clamp(value);
			} break;
			case UI_POINTER_INT: {
				value = round_db_to_int_clamp(value);
			} break;
			case UI_POINTER_FLOAT: {
				float fval = value;
				if (fval >= -0.00001f && fval <= 0.00001f) {
					/* prevent negative zero */
					fval = 0.0f;
				}
				value = fval;
			} break;
		}

		if (but->editval) {
			value = *but->editval = value;
		}
		else {
			switch (but->pointype) {
				case UI_POINTER_CHAR: {
					*((char *)but->poin) = (char)(value);
				} break;
				case UI_POINTER_SHORT: {
					*((short *)but->poin) = (short)(value);
				} break;
				case UI_POINTER_INT: {
					*((int *)but->poin) = (int)(value);
				} break;
				case UI_POINTER_FLOAT: {
					*((float *)but->poin) = (float)(value);
				} break;
			}
		}
	}

	ui_but_update_select_flag(but, &value);
}

void ui_but_value_get(uiBut *but, double *r_value) {
	double value = 0.0;

	if (but->poin == NULL && but->rna_pointer.data == NULL) {
		if (r_value) {
			*r_value = value;
		}
		return;
	}

	if (but->rna_pointer.data) {
		PropertyRNA *property = but->rna_property;

		ROSE_assert(but->rna_index != -1);

		switch (RNA_property_type(property)) {
			case PROP_INT: {
				if (RNA_property_array_check(property)) {
					value = RNA_property_int_get_index(&but->rna_pointer, property, but->rna_index);
				}
				else {
					value = RNA_property_int_get(&but->rna_pointer, property);
				}
			} break;
			case PROP_FLOAT: {
				if (RNA_property_array_check(property)) {
					value = RNA_property_float_get_index(&but->rna_pointer, property, but->rna_index);
				}
				else {
					value = RNA_property_float_get(&but->rna_pointer, property);
				}
			} break;
			default: {
				ROSE_assert_unreachable();
			} break;
		}
	}
	else if (but->pointype == UI_POINTER_CHAR) {
		value = *(char *)but->poin;
	}
	else if (but->pointype == UI_POINTER_SHORT) {
		value = *(short *)but->poin;
	}
	else if (but->pointype == UI_POINTER_INT) {
		value = *(int *)but->poin;
	}
	else if (but->pointype == UI_POINTER_FLOAT) {
		value = *(float *)but->poin;
	}

	if (r_value) {
		*r_value = value;
	}
}

PropertyScaleType ui_but_scale_type(const uiBut *but) {
	if (but->rna_property) {
		// return RNA_property_ui_scale(but->rna_property);
		return PROP_SCALE_LINEAR;
	}
	return PROP_SCALE_LINEAR;
}

static void ui_but_build_drawstr_float(uiBut *but, double value) {
	ePropertySubType subtype = PROP_NONE;
	if (but->rna_property) {
		subtype = RNA_property_subtype(but->rna_property);
	}

	/* Change negative zero to regular zero, without altering anything else. */
	value += +0.0f;

	if (value >= (double)UI_FLOAT_VALUE_DISPLAY_MAX) {
		LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%sinf", but->str);
	}
	else if (value <= (double)UI_FLOAT_VALUE_DISPLAY_MIN) {
		LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%s-inf", but->str);
	}
	else if (ELEM(subtype, PROP_PIXEL)) {
		const int prec = ui_but_calc_float_precision(but, value);
		LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%s%.*lf", but->str, prec, value);
	}
	else if (subtype == PROP_FACTOR) {
		const int precision = ui_but_calc_float_precision(but, value);

		LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%s%.*lf", but->str, precision, value);
	}
	else if (ui_but_is_unit(but)) {
		char new_str[UI_MAX_DRAW_STR];
		ui_get_but_string_unit(but, new_str, sizeof(new_str), value, true, -1);
		LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%s%s", but->str, new_str);
	}
	else {
		const int prec = ui_but_calc_float_precision(but, value);
		LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%s%.*lf", but->str, prec, value);
	}
}

static void ui_but_build_drawstr_int(uiBut *but, int value) {
	ePropertySubType subtype = PROP_NONE;
	if (but->rna_property) {
		subtype = RNA_property_subtype(but->rna_property);
	}

	LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%s%d", but->str, value);

	if (ELEM(subtype, PROP_PIXEL)) {
		LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%spx", but->drawstr);
	}
}

void ui_but_update(uiBut *but, bool validate) {
	double value = UI_BUT_VALUE_UNSET;

	ui_but_update_select_flag(but, &value);

	/* test for min and max, icon sliders, etc */
	switch (but->type) {
		case UI_BTYPE_NUM:
		case UI_BTYPE_SCROLL: {
			if (validate) {
				UI_GET_BUT_VALUE_INIT(but, value);
				if (value < but->hardmin) {
					ui_but_value_set(but, but->hardmin);
				}
				else if (value > but->hardmax) {
					ui_but_value_set(but, but->hardmax);
				}

				/* max must never be smaller than min! Both being equal is allowed though */
				ROSE_assert(but->softmin <= but->softmax && but->hardmin <= but->hardmax);
			}
		} break;
	}

	switch (but->type) {
		case UI_BTYPE_MENU: {
			if (LIB_rctf_size_x(&but->rect) >= (UI_UNIT_X * 2)) {
				/* only needed for menus in popup blocks that don't recreate buttons on redraw */
				if (but->block->flag & UI_BLOCK_LOOP) {
					if (but->rna_property && (RNA_property_type(but->rna_property) == PROP_ENUM)) {
						const int value_enum = RNA_property_enum_get(&but->rna_pointer, but->rna_property);

						EnumPropertyItem item;
						if (RNA_property_enum_item_from_value_get(NULL, &but->rna_pointer, but->rna_property, value_enum, &item)) {
							LIB_strcpy(but->str, ARRAY_SIZE(but->str), item.name);
							but->icon = item.icon;
						}
					}
				}
				LIB_strcpy(but->drawstr, sizeof(but->drawstr), but->str);
			}
		} break;
		case UI_BTYPE_NUM: {
			if (ui_but_is_editing(but)) {
				break;
			}
			UI_GET_BUT_VALUE_INIT(but, value);
			if (ui_but_is_float(but)) {
				ui_but_build_drawstr_float(but, value);
			}
			else {
				ui_but_build_drawstr_int(but, (int)value);
			}
		} break;
		case UI_BTYPE_LABEL: {
			if (ui_but_is_float(but)) {
				UI_GET_BUT_VALUE_INIT(but, value);
				const int precision = ui_but_calc_float_precision(but, value);

				if ((but->draw & UI_BUT_TEXT_FORMAT) != 0) {
					LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), but->str, precision, (float)value);
				}
				else {
					LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%.*f", precision, (float)value);
				}
			}
			else {
				LIB_strcpy(but->drawstr, ARRAY_SIZE(but->drawstr), but->str);
			}
		} break;
		case UI_BTYPE_TEXT: {
			if (!ui_but_is_editing(but)) {
				char str[UI_MAX_DRAW_STR];
				ui_but_string_get(but, str, UI_MAX_DRAW_STR);
				LIB_strnformat(but->drawstr, ARRAY_SIZE(but->drawstr), "%s%s", but->str, str);
			}
		} break;
		default: {
			if (!ELEM(but->type, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE)) {
				LIB_strcpy(but->drawstr, sizeof(but->drawstr), but->str);
			}
		} break;
	}

	/* if we are doing text editing, this will override the drawstr */
	if (ui_but_is_editing(but)) {
		LIB_strcpy(but->drawstr, sizeof(but->drawstr), "");
	}
}

int ui_but_string_get_maxncpy(uiBut *but) {
	if (ELEM(but->type, UI_BTYPE_TEXT)) {
		return but->hardmax;
	}
	return UI_MAX_DRAW_STR;
}

void ui_but_string_get_ex(uiBut *but, char *str, size_t maxncpy, int float_precision, bool use_exp_float, bool *r_use_exp_float) {
	if (r_use_exp_float) {
		*r_use_exp_float = false;
	}

	if (but->rna_property && ELEM(but->type, UI_BTYPE_TEXT)) {
		const ePropertyType type = RNA_property_type(but->rna_property);

		int buf_len;
		const char *buf = NULL;
		if (type == PROP_STRING) {
			/* RNA string */
			buf = RNA_property_string_get_alloc(&but->rna_pointer, but->rna_property, str, maxncpy, &buf_len);
		}
		else if (type == PROP_ENUM) {
			/* RNA enum */
			const int value = RNA_property_enum_get(&but->rna_pointer, but->rna_property);
			if (RNA_property_enum_name(NULL, &but->rna_pointer, but->rna_property, value, &buf)) {
				LIB_strcpy(str, maxncpy, buf);
				buf = str;
			}
		}
		else if (type == PROP_POINTER) {
			/* RNA pointer */
			PointerRNA ptr = RNA_property_pointer_get(&but->rna_pointer, but->rna_property);
			buf = RNA_struct_name_get_alloc(&ptr, str, maxncpy, &buf_len);
		}
		else {
			ROSE_assert(0);
		}

		if (buf == NULL) {
			str[0] = '\0';
		}
		else if (buf != str) {
			ROSE_assert(maxncpy <= buf_len + 1);
			/* string was too long, we have to truncate */
			LIB_strcpy(str, maxncpy, buf);
			MEM_freeN(buf);
		}
	}
	else if (ELEM(but->type, UI_BTYPE_TEXT)) {
		/* string */
		LIB_strcpy(str, maxncpy, but->poin);
		return;
	}
	else {
		/* number editing */
		double value;
		ui_but_value_get(but, &value);

		ePropertySubType subtype = PROP_NONE;
		if (but->rna_property) {
			subtype = RNA_property_subtype(but->rna_property);
		}

		if (ui_but_is_float(but)) {
			int prec = float_precision;

			if (float_precision == -1) {
				prec = ui_but_calc_float_precision(but, value);
			}
			else if (!use_exp_float && ui_but_hide_fraction(but, value)) {
				prec = 0;
			}

			if (ui_but_is_unit(but)) {
				ui_get_but_string_unit(but, str, maxncpy, value, false, prec);
			}
			else if (subtype == PROP_FACTOR) {
				LIB_strnformat(str, maxncpy, "%.*f", prec, value);
			}
			else {
				const int int_digits_num = fnumdigits(value);
				if (use_exp_float) {
					if (int_digits_num < -6 || int_digits_num > 12) {
						LIB_strnformat(str, maxncpy, "%.*g", prec, value);
						if (r_use_exp_float) {
							*r_use_exp_float = true;
						}
					}
					else {
						prec -= int_digits_num;
						CLAMP(prec, 0, UI_PRECISION_FLOAT_MAX);
						LIB_strnformat(str, maxncpy, "%.*f", prec, value);
					}
				}
				else {
					prec -= int_digits_num;
					CLAMP(prec, 0, UI_PRECISION_FLOAT_MAX);
					LIB_strnformat(str, maxncpy, "%.*f", prec, value);
				}
			}
		}
		else {
			LIB_strnformat(str, maxncpy, "%d", (int)value);
		}
	}
}

void ui_but_string_get(uiBut *but, char *str, size_t maxncpy) {
	ui_but_string_get_ex(but, str, maxncpy, -1, false, NULL);
}

char *ui_but_string_get_dynamic(uiBut *but, int *r_length) {
	char *str = NULL;
	*r_length = 1;

	if (but->rna_property && ELEM(but->type, UI_BTYPE_TEXT)) {
		const ePropertyType type = RNA_property_type(but->rna_property);

		if (type == PROP_STRING) {
			/* RNA string */
			str = RNA_property_string_get_alloc(&but->rna_pointer, but->rna_property, NULL, 0, r_length);
			(*r_length) += 1;
		}
		else if (type == PROP_ENUM) {
			/* RNA enum */
			const int value = RNA_property_enum_get(&but->rna_pointer, but->rna_property);
			const char *value_id;
			if (!RNA_property_enum_name(NULL, &but->rna_pointer, but->rna_property, value, &value_id)) {
				value_id = "";
			}

			*r_length = LIB_strlen(value_id) + 1;
			str = LIB_strndupN(value_id, *r_length);
		}
		else if (type == PROP_POINTER) {
			/* RNA pointer */
			PointerRNA ptr = RNA_property_pointer_get(&but->rna_pointer, but->rna_property);
			str = RNA_struct_name_get_alloc(&ptr, NULL, 0, r_length);
			(*r_length) += 1;
		}
		else {
			ROSE_assert(0);
		}
	}
	else {
		ROSE_assert(0);
	}

	if (str == NULL) {
		/* should never happen, paranoid check */
		*r_length = 1;
		str = LIB_strdupN("");
		ROSE_assert(0);
	}

	return str;
}

uiBut *ui_but_next_editable(uiBut *but) {
	for (uiBut *itr = but->next; itr; itr = itr->next) {
		if (ui_but_is_editable(itr)) {
			return itr;
		}
	}
	return NULL;
}

uiBut *ui_but_prev_editable(uiBut *but) {
	for (uiBut *itr = but->prev; itr; itr = itr->prev) {
		if (ui_but_is_editable(itr)) {
			return itr;
		}
	}
	return NULL;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Builtin UI Functions
 * \{ */

bool uiButHandleTextFunc_Integer(rContext *C, uiBut *but, const char *edit) {
	char *end;
	if (but->hardmin < 0) {
		long long value = strtoll(edit, &end, (but->flag & UI_BUT_HEX) ? 16 : 0);
		while (isspace((unsigned char)*end)) {
			end++;
		}
		return ELEM(*end, '\0') && (value >= (long long)but->softmin && value <= (long long)but->softmax);
	}
	else {
		unsigned long long value = strtoull(edit, &end, (but->flag & UI_BUT_HEX) ? 16 : 0);
		while (isspace((unsigned char)*end)) {
			end++;
		}
		return ELEM(*end, '\0') && (value >= (unsigned long long)but->softmin && value <= (unsigned long long)but->softmax);
	}
	return false;
}

bool uiButHandleTextFunc_Decimal(rContext *C, uiBut *but, const char *edit) {
	char *end;
	long double value = strtold(edit, &end);
	while (isspace((unsigned char)*end)) {
		end++;
	}
	return ELEM(*end, '\0') && (value >= (double)but->softmin && value <= (double)but->softmax);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Block
 * \{ */

ROSE_INLINE void ui_update_flexible_spacing(const ARegion *region, uiBlock *block) {
	int sepr_flex_len = 0, i = 0;
	LISTBASE_FOREACH (uiBut *, but, &block->buttons) {
		if (but->type == UI_BTYPE_SEPR_SPACER) {
			sepr_flex_len++;
		}
	}

	if (sepr_flex_len == 0) {
		return;
	}

	rcti rect;
	ui_but_to_pixelrect(&rect, region, block, (uiBut *)block->buttons.last);
	const float buttons_width = ceilf(rect.xmax + 8.0f);
	const float region_width = region->sizex;

	if (region_width <= buttons_width) {
		return;
	}

	/* We could get rid of this loop if we agree on a max number of spacer */
	int *spacers_pos = (int *)MEM_mallocN(sizeof(int) * sepr_flex_len, "ui_update_flexible_spacing::pos");

	i = 0;
	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		if (but->type == UI_BTYPE_SEPR_SPACER) {
			ui_but_to_pixelrect(&rect, region, block, but);
			spacers_pos[i++] = rect.xmax + 8.0f;
		}
	}

	const float view_scale_x = view2d_scale_get_x(&region->v2d);
	const float segment_width = region_width / (float)sepr_flex_len;
	float offset = 0, remaining_space = region_width - buttons_width;
	i = 0;
	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		LIB_rctf_translate(&but->rect, floorf(offset / view_scale_x), 0.0f);
		if (but->type == UI_BTYPE_SEPR_SPACER) {
			/* How much the next block overlap with the current segment */
			int overlap = ((i == sepr_flex_len - 1) ? buttons_width - spacers_pos[i] : (spacers_pos[i + 1] - spacers_pos[i]) / 2);
			const int segment_end = segment_width * (i + 1);
			const int spacer_end = segment_end - overlap;
			const int spacer_sta = spacers_pos[i] + offset;
			if (spacer_end > spacer_sta) {
				const float step = ROSE_MIN(remaining_space, spacer_end - spacer_sta);
				remaining_space -= step;
				offset += step;
			}
			i++;
		}
	}

	MEM_freeN(spacers_pos);

	UI_block_bounds_calc(block);
}

ROSE_INLINE void ui_update_window_matrix(wmWindow *window, ARegion *region, uiBlock *block) {
	if (region && region->visible) {
		GPU_matrix_projection_get(block->winmat);
		block->aspect = 2.0f / fabsf(region->sizex * block->winmat[0][0]);
	}
	else {
		const int sizex = WM_window_size_x(window);
		const int sizey = WM_window_size_y(window);
		const rcti winrct = {
			.xmin = 0,
			.xmax = sizex - 1,
			.ymin = 0,
			.ymax = sizey - 1,
		};
		WM_get_projection_matrix(block->winmat, &winrct);
		block->aspect = 2.0f / fabsf(sizex * block->winmat[0][0]);
	}
}

uiBlock *UI_block_begin(rContext *C, ARegion *region, const char *name, int emboss) {
	wmWindow *window = CTX_wm_window(C);

	uiBlock *block = (uiBlock *)MEM_callocN(sizeof(uiBlock), "uiBlock");
	block->oldblock = NULL;

	block->name = LIB_strdupN(name);
	block->active = true;
	block->emboss = emboss;

	block->layout = NULL;
	LIB_listbase_clear(&block->buttons);
	LIB_listbase_clear(&block->layouts);

	if (region) {
		UI_block_region_set(block, region);
	}

	ui_update_window_matrix(window, region, block);

	/* Tag as popup menu if not created within a region. */
	if (!(region && region->visible)) {
		block->auto_open = true;
		block->flag |= UI_BLOCK_LOOP;
	}

	return block;
}

void UI_block_update_from_old(rContext *C, uiBlock *block) {
	if (!block->oldblock) {
		return;
	}

	uiBut *but_old = (uiBut *)block->oldblock->buttons.first;

	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		if (ui_but_update_from_old_block(C, block, &but, &but_old)) {
			ui_but_update(but, false);
		}
	}

	block->auto_open = block->oldblock->auto_open;

	block->oldblock = NULL;
}

ROSE_INLINE void ui_offset_panel_block(uiBlock *block) {
	/* Compute bounds and offset. */
	UI_block_bounds_calc(block);

	const int ofsy = block->panel->sizey;

	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		but->rect.ymin += ofsy;
		but->rect.ymax += ofsy;
	}

	block->rect.xmax = block->panel->sizex;
	block->rect.ymax = block->panel->sizey;
	block->rect.xmin = block->rect.ymin = 0.0;
}

static void ui_block_bounds_calc_text(uiBlock *block, float offset);
static void ui_block_bounds_calc_post_centered(uiBlock *block);
static void ui_block_bounds_calc_popup(wmWindow *window, uiBlock *block, eBlockBoundsCalc bounds_calc, const int xy[2], int r_xy[2]);
static void ui_block_bounds_calc_centered(wmWindow *window, uiBlock *block);

void UI_block_end_ex(rContext *C, uiBlock *block, const int xy[2], int r_xy[2]) {
	wmWindow *window = CTX_wm_window(C);
	ARegion *region = CTX_wm_region(C);

	ROSE_assert(block->active);

	if (block->layouts.first) {
		UI_block_layout_resolve(block, NULL, NULL);
	}

	UI_block_update_from_old(C, block);

	if (block->flag & (UI_BLOCK_LOOP | UI_BLOCK_SHOW_SHORTCUT_ALWAYS)) {
		ui_menu_block_set_keymaps(C, block);
	}

	switch (block->bounds_type) {
		case BLOCK_BOUNDS_NONE:
			break;
		case BLOCK_BOUNDS:
			UI_block_bounds_calc(block);
			break;
		case BLOCK_BOUNDS_TEXT:
			ui_block_bounds_calc_text(block, 0.0f);
			break;
		case BLOCK_BOUNDS_POPUP_CENTER:
			ui_block_bounds_calc_centered(window, block);
			break;
			/* fallback */
		case BLOCK_BOUNDS_POPUP_MOUSE:
		case BLOCK_BOUNDS_POPUP_MENU:
			ui_block_bounds_calc_popup(window, block, block->bounds_type, xy, r_xy);
			break;
	}

	ui_update_flexible_spacing(region, block);

	block->closed = true;
}

void UI_block_end(rContext *C, uiBlock *block) {
	wmWindow *window = CTX_wm_window(C);

	UI_block_end_ex(C, block, window->event_state->mouse_xy, NULL);
}

void UI_block_draw(const rContext *C, uiBlock *block) {
	ARegion *region = CTX_wm_region(C);

	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		/** Before drawing we update the buttons so that all the content is curernt. */
		ui_but_update(but, false);
	}

	const uiStyle *style = UI_style_get();

	GPU_blend(GPU_BLEND_ALPHA);

	GPU_matrix_push_projection();
	GPU_matrix_push();

	ED_region_pixelspace(region);

	rcti rect;
	ui_but_to_pixelrect(&rect, region, block, NULL);

	if (block->flag & UI_BLOCK_POPOVER) {
		ui_draw_popover_back(region, style, block, &rect);
	}
	else if (block->flag & UI_BLOCK_LOOP) {
		ui_draw_menu_back(style, block, &rect);
	}

	RFT_batch_draw_begin();
	widgetbase_draw_cache_begin();

	const int width = LIB_rctf_size_x(&block->rect), height = LIB_rctf_size_y(&block->rect);
	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		ui_but_to_pixelrect(&rect, region, block, but);

		if (rect.xmin < rect.xmax && rect.ymin < rect.ymax) {
			ui_draw_but(C, region, style, but, &rect);
		}
	}

	widgetbase_draw_cache_end();
	RFT_batch_draw_end();

	GPU_matrix_pop();
	GPU_matrix_pop_projection();
}

void UI_block_region_set(uiBlock *block, ARegion *region) {
	ListBase *lb = &region->uiblocks;
	uiBlock *oldblock = NULL;
	if (lb) {
		if (region->runtime.block_name_map == NULL) {
			region->runtime.block_name_map = LIB_ghash_str_new(__func__);
		}
		oldblock = (uiBlock *)LIB_ghash_lookup(region->runtime.block_name_map, block->name);

		if (oldblock) {
			oldblock->active = false;
		}

		LIB_addhead(lb, block);
		LIB_ghash_reinsert(region->runtime.block_name_map, block->name, block, NULL, NULL);
	}
	block->oldblock = oldblock;
}

void UI_block_func_set(uiBlock *block, uiButHandleFunc func, void *arg1, void *arg2) {
	block->func = func;
	block->func_arg1 = arg1;
	block->func_arg2 = arg2;
}

void UI_block_translate(uiBlock *block, float dx, float dy) {
	LISTBASE_FOREACH(uiBut *, but, &block->buttons) {
		LIB_rctf_translate(&but->rect, dx, dy);
	}
	LIB_rctf_translate(&block->rect, dx, dy);
}

static void ui_block_bounds_calc_text(uiBlock *block, float offset) {
	if (LIB_listbase_is_empty(&block->buttons)) {
		return;
	}
	const uiStyle *style = UI_style_get();
	uiBut *col_bt = NULL;
	int i = 0, j = 0, x1addval = offset;

	uiBut *init_col_bt = (uiBut *)block->buttons.first;
	LISTBASE_FOREACH (uiBut *, bt, &block->buttons) {
		if (!ELEM(bt->type, UI_BTYPE_SEPR, UI_BTYPE_SEPR_LINE)) {
			j = RFT_width(style->widget.fontid, bt->drawstr, LIB_strlen(bt->drawstr));
			i = ROSE_MAX(j, i);
		}

		if (bt->next && bt->next->next && bt->rect.xmin < bt->next->rect.xmin) {
			/* End of this column, and it's not the last one. */
			for (col_bt = init_col_bt; col_bt->prev != bt; col_bt = col_bt->next) {
				col_bt->rect.xmin = x1addval;
				col_bt->rect.xmax = x1addval + i + block->bounds;

				ui_but_update(col_bt, false); /* clips text again */
			}

			/* And we prepare next column. */
			x1addval += i + block->bounds;
			i = 0;
			init_col_bt = col_bt;
		}
	}

	/* Last column. */
	for (col_bt = init_col_bt; col_bt->next; col_bt = col_bt->next) {
		if (col_bt->next == NULL) {
			break;
		}

		col_bt->rect.xmin = x1addval;
		col_bt->rect.xmax = ROSE_MAX(x1addval + i + block->bounds, offset + block->minbounds);

		ui_but_update(col_bt, false); /* clips text again */
	}
}

void UI_block_bounds_calc(uiBlock *block) {
	if (LIB_listbase_is_empty(&block->buttons)) {
		if (block->panel) {
			block->rect.xmin = 0.0;
			block->rect.xmax = block->panel->sizex;
			block->rect.ymin = 0.0;
			block->rect.ymax = block->panel->sizey;
		}
	}
	else {
		LIB_rctf_init_minmax(&block->rect);

		LISTBASE_FOREACH(uiBut *, bt, &block->buttons) {
			LIB_rctf_union(&block->rect, &bt->rect);
		}

		block->rect.xmin -= block->bounds;
		block->rect.ymin -= block->bounds;
		block->rect.xmax += block->bounds;
		block->rect.ymax += block->bounds;
	}

	block->rect.xmax = block->rect.xmin + ROSE_MAX(LIB_rctf_size_x(&block->rect), block->minbounds);

	/* hardcoded exception... but that one is annoying with larger safety */
	uiBut *bt = (uiBut *)block->buttons.first;
	const int xof = ((bt && STRPREFIX(bt->str, "ERROR")) ? 10 : 40);

	block->safety.xmin = block->rect.xmin - xof;
	block->safety.ymin = block->rect.ymin - xof;
	block->safety.xmax = block->rect.xmax + xof;
	block->safety.ymax = block->rect.ymax + xof;
}

static void ui_block_bounds_calc_centered(wmWindow *window, uiBlock *block) {
	/* NOTE: this is used for the splash where window bounds event has not been
	 * updated by ghost, get the window bounds from ghost directly */

	/* Clamp to the window size. */
	const int win_size[2] = {
		WM_window_size_x(window),
		WM_window_size_y(window),
	};

	UI_block_bounds_calc(block);

	const int width = LIB_rctf_size_x(&block->rect);
	const int height = LIB_rctf_size_y(&block->rect);

	const int startx = (win_size[0] * 0.5f) - (width * 0.5f);
	const int starty = (win_size[1] * 0.5f) - (height * 0.5f);

	UI_block_translate(block, startx - block->rect.xmin, starty - block->rect.ymin);

	/* now recompute bounds and safety */
	UI_block_bounds_calc(block);
}

static void ui_block_bounds_calc_post_centered(uiBlock *block) {
	const int xy[2] = {block->handle->region->winrct.xmin, block->handle->region->winrct.ymin};
	const int margin = 12;
	UI_block_bounds_calc(block);
	UI_block_translate(block, xy[0] - block->rect.xmin + margin, xy[1] - block->rect.ymin + margin);
	UI_block_bounds_calc(block);
}

static void ui_block_bounds_calc_popup(wmWindow *window, uiBlock *block, eBlockBoundsCalc bounds_calc, const int xy[2], int r_xy[2]) {
	const int oldbounds = block->bounds;

	/* compute mouse position with user defined offset */
	UI_block_bounds_calc(block);

	/* Clamp to the window size. */
	const int win_size[2] = {
		WM_window_size_x(window),
		WM_window_size_y(window),
	};

	int oldwidth = LIB_rctf_size_x(&block->rect);
	int oldheight = LIB_rctf_size_y(&block->rect);

	/* first we ensure wide enough text bounds */
	if (bounds_calc == BLOCK_BOUNDS_POPUP_MENU) {
		if (block->flag & UI_BLOCK_LOOP) {
			block->bounds = 2.5f * UI_UNIT_X;
			ui_block_bounds_calc_text(block, block->rect.xmin);
		}
	}

	/* next we recompute bounds */
	block->bounds = oldbounds;
	UI_block_bounds_calc(block);

	/* and we adjust the position to fit within window */
	const int width = LIB_rctf_size_x(&block->rect);
	const int height = LIB_rctf_size_y(&block->rect);

	/* avoid divide by zero below, caused by calling with no UI, but better not crash */
	oldwidth = oldwidth > 0 ? oldwidth : ROSE_MAX(1, width);
	oldheight = oldheight > 0 ? oldheight : ROSE_MAX(1, height);

	/* offset block based on mouse position, user offset is scaled
	 * along in case we resized the block in block_bounds_calc_text */
	rcti rect;
	const int raw_x = rect.xmin = xy[0] + block->rect.xmin + (block->bounds_offset[0] * width) / oldwidth;
	int raw_y = rect.ymin = xy[1] + block->rect.ymin + (block->bounds_offset[1] * height) / oldheight;
	rect.xmax = rect.xmin + width;
	rect.ymax = rect.ymin + height;

	rcti rect_bounds;
	const int margin = UI_SCREEN_MARGIN;
	rect_bounds.xmin = margin;
	rect_bounds.ymin = margin;
	rect_bounds.xmax = win_size[0] - margin;
	rect_bounds.ymax = win_size[1] - UI_POPUP_MENU_TOP;

	int ofs_dummy[2];
	LIB_rcti_clamp(&rect, &rect_bounds, ofs_dummy);
	UI_block_translate(block, rect.xmin - block->rect.xmin, rect.ymin - block->rect.ymin);

	/* now recompute bounds and safety */
	UI_block_bounds_calc(block);

	/* If given, adjust input coordinates such that they would generate real final popup position.
	 * Needed to handle correctly floating panels once they have been dragged around,
	 * see #52999. */
	if (r_xy) {
		r_xy[0] = xy[0] + block->rect.xmin - raw_x;
		r_xy[1] = xy[1] + block->rect.ymin - raw_y;
	}
}

void UI_block_bounds_set_normal(uiBlock *block, int addval) {
	if (block == NULL) {
		return;
	}

	block->bounds = addval;
	block->bounds_type = BLOCK_BOUNDS;
}

void UI_block_bounds_set_text(uiBlock *block, int addval) {
	block->bounds = addval;
	block->bounds_type = BLOCK_BOUNDS_TEXT;
}

void UI_block_bounds_set_popup(uiBlock *block, int addval, const int bounds_offset[2]) {
	block->bounds = addval;
	block->bounds_type = BLOCK_BOUNDS_POPUP_MOUSE;
	if (bounds_offset != NULL) {
		block->bounds_offset[0] = bounds_offset[0];
		block->bounds_offset[1] = bounds_offset[1];
	}
	else {
		block->bounds_offset[0] = 0;
		block->bounds_offset[1] = 0;
	}
}

void UI_block_bounds_set_menu(uiBlock *block, int addval, const int bounds_offset[2]) {
	block->bounds = addval;
	block->bounds_type = BLOCK_BOUNDS_POPUP_MENU;
	if (bounds_offset != NULL) {
		copy_v2_v2_int(block->bounds_offset, bounds_offset);
	}
	else {
		zero_v2_int(block->bounds_offset);
	}
}

void UI_block_bounds_set_centered(uiBlock *block, int addval) {
	block->bounds = addval;
	block->bounds_type = BLOCK_BOUNDS_POPUP_CENTER;
}

void UI_block_bounds_set_explicit(uiBlock *block, int minx, int miny, int maxx, int maxy) {
	block->rect.xmin = minx;
	block->rect.ymin = miny;
	block->rect.xmax = maxx;
	block->rect.ymax = maxy;
	block->bounds_type = BLOCK_BOUNDS_NONE;
}

void UI_blocklist_update_window_matrix(rContext *C, ARegion *region) {
	wmWindow *window = CTX_wm_window(C);

	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		if (block->active) {
			ui_update_window_matrix(window, region, block);
		}
	}
}

void UI_blocklist_draw_ex(rContext *C, ListBase *blocks) {
	LISTBASE_FOREACH(uiBlock *, block, blocks) {
		if (block->active) {
			UI_block_draw(C, block);
		}
	}
}

void UI_blocklist_draw(rContext *C, ARegion *region) {
	UI_blocklist_draw_ex(C, &region->uiblocks);
}

void UI_blocklist_free(rContext *C, ARegion *region) {
	ListBase *lb = &region->uiblocks;
	for (uiBlock *block; block = (uiBlock *)LIB_pophead(lb);) {
		UI_block_free(C, block);
	}
	if (region->runtime.block_name_map != NULL) {
		LIB_ghash_free(region->runtime.block_name_map, NULL, NULL);
		region->runtime.block_name_map = NULL;
	}
}

void UI_blocklist_free_inactive(rContext *C, ARegion *region) {
	ListBase *lb = &region->uiblocks;

	LISTBASE_FOREACH_MUTABLE(uiBlock *, block, lb) {
		if (!block->handle) {
			if (block->active) {
				block->active = false;
			}
			else {
				if (region->runtime.block_name_map != NULL) {
					uiBlock *b = (uiBlock *)LIB_ghash_lookup(region->runtime.block_name_map, block->name);
					if (b == block) {
						LIB_ghash_remove(region->runtime.block_name_map, block->name, NULL, NULL);
					}
				}
				LIB_remlink(lb, block);
				UI_block_free(C, block);
			}
		}
	}
}

void UI_block_free(rContext *C, uiBlock *block) {
	for (uiBut *but; but = (uiBut *)LIB_pophead(&block->buttons);) {
		ui_but_free(C, but);
	}

	LIB_freelistN(&block->saferct);

	MEM_freeN(block->name);
	MEM_freeN(block);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Panel
 * \{ */

static void panels_layout_begin_clear_flags(ListBase *lb) {
	LISTBASE_FOREACH(Panel *, panel, lb) {
		/* Flags to copy over to the next layout pass. */
		const short flag_copy = 0;

		const bool was_active = panel->flag_ex & PANEL_ACTIVE;
		panel->flag_ex &= flag_copy;

		panels_layout_begin_clear_flags(&panel->children);
	}
}

static int get_panel_size_y(const Panel *panel) {
	if (panel->type && (panel->type->flag & PANEL_TYPE_NO_HEADER)) {
		return panel->sizey;
	}

	return UI_UNIT_Y + panel->sizey;
}

static int get_panel_real_size_y(const Panel *panel) {
	const int sizey = panel->sizey;

	if (panel->type && (panel->type->flag & PANEL_TYPE_NO_HEADER)) {
		return sizey;
	}

	return UI_UNIT_Y + sizey;
}

static float panel_region_offset_x_get(const ARegion *region) {
	if (RGN_ALIGN_ENUM_FROM_MASK(region->alignment) != RGN_ALIGN_RIGHT) {
		return UI_UNIT_X;
	}

	return 0.0f;
}

/**
 * Starting from the "block size" set in #UI_panel_end, calculate the full size
 * of the panel including the sub-panel headers and buttons.
 */
static void panel_calculate_size_recursive(ARegion *region, Panel *panel) {
	int width = panel->blocksizex;
	int height = panel->blocksizey;

	LISTBASE_FOREACH(Panel *, child_panel, &panel->children) {
		if (child_panel->flag_ex & PANEL_ACTIVE) {
			panel_calculate_size_recursive(region, child_panel);
			width = ROSE_MAX(width, child_panel->sizex);
			height += get_panel_real_size_y(child_panel);
		}
	}

	/* Update total panel size. */
	if (panel->flag_ex & PANEL_NEW_ADDED) {
		panel->flag_ex &= ~PANEL_NEW_ADDED;
		panel->sizex = width;
		panel->sizey = height;
	}
	else {
		const int old_sizex = panel->sizex, old_sizey = panel->sizey;
		const int old_region_ofsx = panel->runtime.region_ofsx;

		/* Update width/height if non-zero. */
		if (width != 0) {
			panel->sizex = width;
		}
		if (height != 0) {
			panel->sizey = height;
		}

		if (panel->sizex != old_sizex || panel->sizey != old_sizey) {
			panel->ofsy += old_sizey - panel->sizey;
		}

		panel->runtime.region_ofsx = panel_region_offset_x_get(region);
	}
}

void UI_panels_begin(const rContext *C, ARegion *region) {
	panels_layout_begin_clear_flags(&region->panels);
}

/**
 * This function is needed because #uiBlock and Panel itself don't
 * change #Panel.sizey or location when closed.
 */
static int get_panel_real_ofsy(Panel *panel) {
	return panel->ofsy + panel->sizey;
}

bool UI_panel_should_show_background(const ARegion *region, const PanelType *panel_type) {
	if (region->alignment == RGN_ALIGN_FLOAT) {
		return false;
	}

	if (panel_type && panel_type->flag & PANEL_TYPE_NO_HEADER) {
		if (region->regiontype == RGN_TYPE_TOOLS) {
			/* We never want a background around active tools. */
			return false;
		}
		/* Without a header there is no background except for region overlap. */
		return region->overlap != 0;
	}

	return true;
}

static void ui_panels_size(ARegion *region, int *r_x, int *r_y) {
	int sizex = 0;
	int sizey = 0;
	bool has_panel_with_background = false;

	/* Compute size taken up by panels, for setting in view2d. */
	LISTBASE_FOREACH(Panel *, panel, &region->panels) {
		if (panel->flag_ex & PANEL_ACTIVE) {
			const int pa_sizex = panel->ofsx + panel->sizex;
			const int pa_sizey = get_panel_real_ofsy(panel);

			sizex = ROSE_MAX(sizex, pa_sizex);
			sizey = ROSE_MAX(sizey, pa_sizey);
			if (UI_panel_should_show_background(region, panel->type)) {
				has_panel_with_background = true;
			}
		}
	}

	if (sizex == 0) {
		sizex = (15 * UI_UNIT_X);
	}
	if (sizey == 0) {
		sizey = -(15 * UI_UNIT_X);
	}
	/* Extra margin after the list so the view scrolls a few pixels further than the panel border.
	 * Also makes the bottom match the top margin. */
	if (has_panel_with_background) {
		sizey -= UI_UNIT_Y;
	}

	*r_x = sizex;
	*r_y = sizey;
}

void UI_panels_end(const rContext *C, ARegion *region, int *r_x, int *r_y) {
	ScrArea *area = CTX_wm_area(C);

	LISTBASE_FOREACH(Panel *, panel, &region->panels) {
		if (panel->flag_ex & PANEL_ACTIVE) {
			ROSE_assert(panel->runtime.block != NULL);
			panel_calculate_size_recursive(region, panel);
		}
	}

	LISTBASE_FOREACH(uiBlock *, block, &region->uiblocks) {
		if (block->panel) {
			ui_offset_panel_block(block);
		}
	}

	/* Compute size taken up by panels. */
	ui_panels_size(region, r_x, r_y);
}

void UI_panels_draw(const rContext *C, ARegion *region) {
	/* Draw in reverse order, because #uiBlocks are added in reverse order
	 * and we need child panels to draw on top. */
	LISTBASE_FOREACH_BACKWARD(uiBlock *, block, &region->uiblocks) {
		if (block->panel) {
			UI_block_draw(C, block);
		}
	}
}

void UI_panel_drawname_set(Panel *panel, const char *drawname) {
	MEM_SAFE_FREE(panel->drawname);
	panel->drawname = LIB_strdupN(drawname);
}

Panel *UI_panel_begin(ARegion *region, ListBase *lb, uiBlock *block, PanelType *pt, Panel *panel) {
	Panel *panel_last;
	const char *drawname = pt->label;
	const bool newpanel = (panel == NULL);

	if (newpanel) {
		panel = KER_panel_new(pt);

		panel->ofsx = 0;
		panel->ofsy = 0;
		panel->sizex = 0;
		panel->sizey = 0;
		panel->blocksizex = 0;
		panel->blocksizey = 0;
		panel->flag_ex |= PANEL_NEW_ADDED;

		LIB_addtail(lb, panel);
	}
	else {
		/* Panel already exists. */
		panel->type = pt;
	}

	panel->runtime.block = block;

	UI_panel_drawname_set(panel, drawname);

	/* If a new panel is added, we insert it right after the panel that was last added.
	 * This way new panels are inserted in the right place between versions. */
	for (panel_last = (Panel *)(lb->first); panel_last; panel_last = panel_last->next) {
		if (panel_last->flag_ex & PANEL_LAST_ADDED) {
			LIB_remlink(lb, panel);
			LIB_insertlinkafter(lb, panel_last, panel);
			break;
		}
	}

	if (newpanel) {
		panel->sortorder = (panel_last) ? panel_last->sortorder + 1 : 0;

		LISTBASE_FOREACH(Panel *, panel_next, lb) {
			if (panel_next != panel && panel_next->sortorder >= panel->sortorder) {
				panel_next->sortorder++;
			}
		}
	}

	if (panel_last) {
		panel_last->flag_ex &= ~PANEL_LAST_ADDED;
	}

	/* Assign the new panel to the block. */
	block->panel = panel;
	panel->flag_ex |= PANEL_ACTIVE | PANEL_LAST_ADDED;

	return panel;
}

void UI_panel_header_buttons_begin(Panel *panel) {
	uiBlock *block = panel->runtime.block;

	// ui_block_new_button_group(block, UI_BUTTON_GROUP_LOCK | UI_BUTTON_GROUP_PANEL_HEADER);
}

void UI_panel_header_buttons_end(Panel *panel) {
	uiBlock *block = panel->runtime.block;

	/* Always add a new button group. Although this may result in many empty groups, without it,
	 * new buttons in the panel body not protected with a #ui_block_new_button_group call would
	 * end up in the panel header group. */
	// ui_block_new_button_group(block, 0);
}

void UI_panel_end(Panel *panel, int width, int height) {
	/* Store the size of the buttons layout in the panel. The actual panel size
	 * (including sub-panels) is calculated in #UI_panels_end. */
	panel->blocksizex = width;
	panel->blocksizey = height;
}

Panel *UI_panel_find_by_type(ListBase *lb, const PanelType *pt) {
	const char *idname = pt->idname;

	LISTBASE_FOREACH(Panel *, panel, lb) {
		if (STREQLEN(panel->name, idname, sizeof(panel->name))) {
			return panel;
		}
	}
	return NULL;
}

void UI_panel_label_offset(const uiBlock *block, int *r_x, int *r_y) {
	Panel *panel = block->panel;
	const bool is_subpanel = (panel->type && panel->type->parent);

	*r_x = UI_UNIT_X * 1.0f;
	*r_y = UI_UNIT_Y * 1.5f;

	if (is_subpanel) {
		*r_x += (0.7f * UI_UNIT_X);
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name UI Button Prototypes
 * \{ */

static void ui_def_but_rna__menu(struct rContext *C, uiLayout *layout, void *but_p) {
	uiBlock *block = UI_layout_block(layout);
	uiPopupBlockHandle *handle = block->handle;
	uiBut *but = (uiBut *)but_p;
	const int current_value = RNA_property_enum_get(&but->rna_pointer, but->rna_property);

	/* see comment in ui_item_enum_expand, re: `uiname`. */
	const EnumPropertyItem *item_array;

	block->flag |= UI_BLOCK_MOVEMOUSE_QUIT;

	bool free;
	RNA_property_enum_items(C, &but->rna_pointer, but->rna_property, &item_array, NULL, &free);

	/* We don't want nested rows, cols in menus. */
	UI_block_layout_set_current(block, layout);

	int totitems = 0;
	int categories = 0;
	bool has_item_with_icon = false;
	int columns = 1;
	int rows = 0;

	const wmWindow *window = CTX_wm_window(C);

	/* Calculate the maximum number of rows that can fit in half the height of this window. */
	const float row_height = (float)UI_UNIT_Y / but->block->aspect;
	const float vertical_space = (float)WM_window_size_y(window) / 2.0f - UI_UNIT_Y * 3.0f;
	const int max_rows = ROSE_MAX((vertical_space / row_height) - 1, 1);

	float text_width = 0.0f;
	RFT_size(RFT_default(), UI_style_get()->widget.points);
	int col_rows = 0;
	float col_width = 0.0f;

	for (const EnumPropertyItem *item = item_array; item->identifier; item++, totitems++) {
		col_rows++;
		if (col_rows > 1 && (col_rows > max_rows || (!item->identifier[0] && item->name))) {
			columns++;
			text_width += col_width;
			col_width = 0;
			col_rows = 0;
		}
		if (!item->identifier[0] && item->name) {
			categories++;
			/* The category name adds to the column length. */
			col_rows++;
		}
		if (item->icon) {
			has_item_with_icon = true;
		}
		if (item->name && item->name[0]) {
			float item_width = RFT_width(RFT_default(), item->name, -1);
			col_width = ROSE_MAX(col_width, item_width + 100.0f);
		}
		rows = ROSE_MAX(rows, col_rows);
	}
	text_width += col_width;
	text_width /= but->block->aspect;

	if (categories == 0) {
		/* Long lists without categories (section titles) can be wrapped
		 * to any nice combination of columns and rows. First use (long-
		 * standing) code that wraps most lists pleasantly. */
		columns = ROSE_MAX((totitems + 20) / 20, 1);
		if (columns > 8) {
			columns = (totitems + 25) / 25;
		}
		/* If above results in more rows than can fit in available vertical
		 * space, then break it into columns of rows of maximum length. */
		if ((totitems / columns) > max_rows) {
			columns = ROSE_MAX((totitems + col_rows) / max_rows, 1);
		}
		rows = ROSE_MAX(totitems / columns, 1);
		while (rows * columns < totitems) {
			rows++;
		}
	}

	/* If the estimated width of the menu is wider than the width of
	 * this window, then we have to collapse it to a single column. */
	if (columns > 1 && text_width > WM_window_size_x(window)) {
		columns = 1;
		rows = totitems;
	}

	const char *title = RNA_property_name(but->rna_property);

	/* Is there a non-blank label before this button on the same row? */
	uiBut *but_prev = ui_but_prev_editable(but);
	const bool prior_label = but_prev && but_prev->type == UI_BTYPE_LABEL && but_prev->str[0];	// && but_prev->alignnr == but->alignnr;

	if (title && title[0] && (categories == 0) && (!but->str[0] || !prior_label)) {
		/* Show title when no categories and calling button has no text or prior label. */
		uiDefBut(block, BUTTP1(UI_BTYPE_LABEL), title, 0, 0, UI_UNIT_X * 5, UI_UNIT_Y, NULL, 0.0, 0.0);
		UI_layout_separator(layout, 0.0f, UI_BTYPE_SEPR);
	}

	/* NOTE: `item_array[...]` is reversed on access. */

	/* create items */
	// uiLayout *split = layout->split(0.0f, false);
	uiLayout *split = UI_layout_row(layout, 0);

	bool new_column;

	int column_end = 0;
	uiLayout *column = NULL;
	for (int a = 0; a < totitems; a++) {
		new_column = (a == column_end);
		if (new_column) {
			/* start new column, and find out where it ends in advance, so we
			 * can flip the order of items properly per column */
			column_end = totitems;

			for (int b = a + 1; b < totitems; b++) {
				const EnumPropertyItem *item = &item_array[b];

				/* new column on N rows or on separation label */
				if (((b - a) % rows == 0) || (columns > 1 && !item->identifier[0] && item->name)) {
					column_end = b;
					break;
				}
			}

			column = UI_layout_col(split, 0);
		}

		const EnumPropertyItem *item = &item_array[a];

		if (new_column && (categories > 0) && (columns > 1) && item->identifier[0]) {
			UI_layout_label(column, "", ICON_NONE);
			UI_layout_separator(column, 0.0f, UI_BTYPE_SEPR_LINE);
		}

		if (!item->identifier[0]) {
			if (item->name || columns > 1) {
				if (item->icon) {
					UI_layout_label(column, item->name, item->icon);
				}
				else if (item->name) {
					/* Do not use Layout::label here, as our root layout is a menu one,
					 * it will add a fake blank icon! */
					uiDefBut(block, BUTTP1(UI_BTYPE_LABEL), item->name, 0, 0, UI_UNIT_X * 5, UI_UNIT_Y, NULL, 0.0, 0.0);
				}
			}
			UI_layout_separator(column, 0.0f, UI_BTYPE_SEPR_LINE);
		}
		else {
			int icon = item->icon;

			/* Use blank icon if there is none for this item (but for some other one) to make sure labels
			 * align. */
			if (icon == ICON_NONE && has_item_with_icon) {
				icon = ICON_BLANK1;
			}

			uiBut *item_but;
			if (icon) {
				item_but = uiDefIconTextBut(block, BUTTP2(UI_BTYPE_BUT_MENU, UI_POINTER_INT), icon, item->name, 0, 0, UI_UNIT_X * 5, UI_UNIT_Y, &handle->retval, INT_MIN, INT_MAX);
				item_but->retval = B_NOP;
			}
			else {
				item_but = uiDefBut(block, BUTTP2(UI_BTYPE_BUT_MENU, UI_POINTER_INT), item->name, 0, 0, UI_UNIT_X * 5, UI_UNIT_X, &handle->retval, item->value, 0.0);
				item_but->retval = B_NOP;
			}
			if (item->value == current_value) {
				item_but->flag |= UI_SELECT_DRAW;
			}

			/* "hardmin" is used to store the value of the enum item. */
			item_but->hardmin = (float)item->value;
		}
	}

	UI_block_layout_set_current(block, layout);

	if (free) {
		MEM_freeN(item_array);
	}
}

static void ui_def_but_rna__panel_type(struct rContext *c, uiLayout *layout, void *arg);
static void ui_def_but_rna__menu_type(struct rContext *c, uiLayout *layout, void *but_p);

bool ui_but_menu_draw_as_popover(const uiBut *but) {
	return (but->menu_create_func == ui_def_but_rna__panel_type);
}

static void ui_def_but_rna__panel_type(rContext *C, uiLayout *layout, void *arg) {
	PanelType *panel_type = (PanelType *)arg;
	if (panel_type) {
		ROSE_assert_unreachable();
	}
}

/** \} */
