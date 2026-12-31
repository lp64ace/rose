#ifndef DNA_USERDEF_TYPES_H
#define DNA_USERDEF_TYPES_H

#include "DNA_listbase.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct uiFontStyle {
	int fontid;
	float points;
	int italic;
	int bold;
	int weight;
	int shadow;
	int shadow_offset_x;
	int shadow_offset_y;
	float shadow_alpha;
	float shadow_color;
} uiFontStyle;

typedef struct uiStyle {
	struct uiStyle *prev, *next;

	char name[64];

	uiFontStyle widget;
} uiStyle;

typedef struct uiWidgetColors {
	unsigned char outline[4];
	unsigned char outline_selected[4];
	unsigned char inner[4];
	unsigned char inner_selected[4];
	unsigned char item[4];
	unsigned char text[4];
	unsigned char text_selected[4];
	unsigned char shaded;
	unsigned char shadetop;
	unsigned char shadedown;
	float roundness;
} uiWidgetColors;

typedef struct uiWidgetStateColors {
	unsigned char error[4];
	unsigned char warning[4];
	unsigned char info[4];
	unsigned char success[4];
	float blend;
} uiWidgetStateColors;

typedef struct ThemeUI {
	uiWidgetColors wcol_regular;
	uiWidgetColors wcol_tool;
	uiWidgetColors wcol_text;
	
	uiWidgetColors wcol_radio;
	
	uiWidgetColors wcol_num;
	uiWidgetColors wcol_numslider;
	uiWidgetColors wcol_tab;

	uiWidgetColors wcol_list_item;

	uiWidgetColors wcol_menu;
	uiWidgetColors wcol_pulldown;
	uiWidgetColors wcol_menu_back;
	uiWidgetColors wcol_menu_item;
	uiWidgetColors wcol_menu_tooltip;

	uiWidgetColors wcol_box;
	uiWidgetColors wcol_scroll;
	uiWidgetColors wcol_progress;

	uiWidgetStateColors wcol_state;

	unsigned char widget_emboss[4];

	float menu_shadow_fac;
	float menu_shadow_width;

	unsigned char editor_border[4];
	unsigned char editor_outline[4];
	unsigned char editor_outline_active[4];

	unsigned char text_shadow_type;
	unsigned char text_shadow_color[4];
	int text_shadow_offset[2];

	float icon_alpha;
	float icon_saturation;
	unsigned char widget_text_cursor[4];
} ThemeUI;

typedef struct ThemeSpace {
	unsigned char back[4];
	unsigned char text[4];
	unsigned char text_hi[4];
	unsigned char header[4];
} ThemeSpace;

typedef struct Theme {
	struct Theme *prev, *next;

	char name[64];

	ThemeUI tui;

	ThemeSpace space_empty;
	ThemeSpace space_action;
	ThemeSpace space_file;
	ThemeSpace space_view3d;
	ThemeSpace space_topbar;
	ThemeSpace space_statusbar;
	ThemeSpace space_properties;
} Theme;

typedef struct UserDef {
	char engine[64];

	int flag_ui;

	float view_rotate_sensitivity_turntable;

	ListBase themes;
} UserDef;

/** #UserDef->flag_ui */
enum {
	/**
	 * Controls whether menus close when clicking outside or when the mouse leaves the region:
	 *  - ON  | The menu region will exit when the mouse leaves the region.
	 *  - OFF | The menu region will exit only on mouse button press outside the region.
	 */
	UI_MENU_EXIT_AUTO = 1 << 0,
};

extern UserDef U;

#ifdef __cplusplus
}
#endif

#endif	// DNA_USERDEF_TYPES_H
