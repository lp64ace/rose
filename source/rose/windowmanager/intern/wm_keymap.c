#include "MEM_guardedalloc.h"

#include "LIB_string.h"

#include "KER_context.h"
#include "KER_idprop.h"
#include "KER_global.h"
#include "KER_main.h"
#include "KER_screen.h"

#include "RNA_access.h"
#include "RNA_define.h"
#include "RNA_enum_types.h"
#include "RNA_prototypes.h"

#include "WM_api.h"

typedef struct wmKeyMapItemFind_Params {
	bool (*filter_fn)(const wmKeyMap *km, const wmKeyMapItem *kmi, void *user_data);
	void *user_data;
} wmKeyMapItemFind_Params;

/* -------------------------------------------------------------------- */
/** \name Event Handling
 *
 * Handlers have pointers to the keymap in the default configuration.
 * During event handling this function is called to get the keymap from the final configuration.
 * \{ */

wmKeyMap *WM_keymap_list_find(ListBase *lb, const char *idname, int spaceid, int regionid) {
	LISTBASE_FOREACH(wmKeyMap *, km, lb) {
		if (km->spaceid == spaceid && km->regionid == regionid) {
			if (STREQLEN(idname, km->idname, ARRAY_SIZE(km->idname))) {
				return km;
			}
		}
	}

	return NULL;
}

ROSE_INLINE wmKeyMap *wm_keymap_new(const char *idname, int spaceid, int regionid) {
	wmKeyMap *km = MEM_callocN(sizeof(wmKeyMap), "wmKeyMap");

	LIB_strcpy(km->idname, ARRAY_SIZE(km->idname), idname);
	km->spaceid = spaceid;
	km->regionid = regionid;

	return km;
}

wmKeyMap *WM_keymap_ensure(wmKeyConfig *keyconf, const char *idname, int spaceid, int regionid) {
	wmKeyMap *km = WM_keymap_list_find(&keyconf->keymaps, idname, spaceid, regionid);

	if (km == NULL) {
		km = wm_keymap_new(idname, spaceid, regionid);
		LIB_addtail(&keyconf->keymaps, km);
	}

	return km;
}

wmKeyMap *WM_keymap_active(WindowManager *wm, wmKeyMap *keymap) {
	if (!keymap) {
		return NULL;
	}

	/* First user defined keymaps. */
	wmKeyMap *km = WM_keymap_list_find(&wm->runtime->keymaps, keymap->idname, keymap->spaceid, keymap->regionid);

	if (km) {
		return km;
	}

	return keymap;
}

struct wmKeyMap *WM_modalkeymap_ensure(struct wmKeyConfig *keyconf, const char *idname, const struct EnumPropertyItem *items) {
	wmKeyMap *km = WM_keymap_ensure(keyconf, idname, 0, 0);
	km->flag |= KEYMAP_MODAL;

	/* init modal items from default config */
	WindowManager *wm = (WindowManager *)G_MAIN->wm.first;
	if (wm->runtime->defaultconf && wm->runtime->defaultconf != keyconf) {
		wmKeyMap *defaultkm = WM_keymap_list_find(&wm->runtime->defaultconf->keymaps, km->idname, 0, 0);

		if (defaultkm) {
			km->modal_items = defaultkm->modal_items;
			km->poll = defaultkm->poll;
		}
	}

	if (items) {
		km->modal_items = items;
	}

	return km;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name KeyMap
 * \{ */

ROSE_INLINE void keymap_event_set(wmKeyMapItem *kmi, const KeyMapItem_Params *params) {
	kmi->type = params->type;
	kmi->value = params->value;

	if (params->modifier == KM_ANY) {
		kmi->shift = kmi->ctrl = kmi->alt = kmi->oskey = KM_ANY;
	}
	else {
		const int mod = params->modifier & 0xff;
		const int mod_any = KMI_PARAMS_MOD_FROM_ANY(params->modifier);

		/* Only one of the flags should be set. */
		ROSE_assert((mod & mod_any) == 0);

		kmi->shift = ((mod & KM_SHIFT) ? KM_MOD_HELD : ((mod_any & KM_SHIFT) ? KM_ANY : KM_NOTHING));
		kmi->ctrl = ((mod & KM_CTRL) ? KM_MOD_HELD : ((mod_any & KM_CTRL) ? KM_ANY : KM_NOTHING));
		kmi->alt = ((mod & KM_ALT) ? KM_MOD_HELD : ((mod_any & KM_ALT) ? KM_ANY : KM_NOTHING));
		kmi->oskey = ((mod & KM_OSKEY) ? KM_MOD_HELD : ((mod_any & KM_OSKEY) ? KM_ANY : KM_NOTHING));
	}
}

ROSE_STATIC void keymap_item_properties_set(wmKeyMapItem *kmi) {
	WM_operator_properties_alloc(&(kmi->ptr), &(kmi->properties), kmi->idname);
}

wmKeyMapItem *WM_modalkeymap_add_item(wmKeyMap *km, const KeyMapItem_Params *params, int value) {
	wmKeyMapItem *kmi = MEM_callocN(sizeof(wmKeyMapItem), "keymap entry");

	keymap_event_set(kmi, params);
	kmi->propvalue = value;

	LIB_addtail(&km->items, kmi);
	return kmi;
}

wmKeyMapItem *WM_keymap_add_item(wmKeyMap *keymap, const char *idname, const KeyMapItem_Params *params) {
	wmKeyMapItem *kmi = MEM_callocN(sizeof(wmKeyMapItem), "wmKeyMapItem");
	LIB_strcpy(kmi->idname, ARRAY_SIZE(kmi->idname), idname);
	
	keymap_event_set(kmi, params);
	keymap_item_properties_set(kmi);

	LIB_addtail(&keymap->items, kmi);
	return kmi;
}

void wm_keymap_item_free_data(wmKeyMapItem *kmi) {
	if (kmi->ptr) {
		WM_operator_properties_free(kmi->ptr);
		MEM_freeN(kmi->ptr);
		kmi->ptr = NULL;
		kmi->properties = NULL;
	}
	else if (kmi->properties) {
		IDP_FreeProperty(kmi->properties);
		kmi->properties = NULL;
	}
}

void WM_keymap_clear(wmKeyMap *keymap) {
	LISTBASE_FOREACH_MUTABLE(wmKeyMapItem *, kmi, &keymap->items) {
		wm_keymap_item_free_data(kmi);
		MEM_freeN(kmi);
	}

	LIB_listbase_clear(&keymap->items);
}

bool WM_keymap_poll(rContext *C, wmKeyMap *keymap) {
	if (keymap->poll != NULL) {
		return keymap->poll(C);
	}

	return true;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name KeyConfig
 * \{ */

wmKeyConfig *WM_keyconfig_new(WindowManager *wm, const char *idname) {
	ROSE_assert(!LIB_findstr(&wm->runtime->keyconfigs, idname, offsetof(wmKeyConfig, idname)));
	/* Create new configuration. */
	wmKeyConfig *keyconf = MEM_callocN(sizeof(wmKeyConfig), "wmKeyConfig");
	LIB_strcpy(keyconf->idname, ARRAY_SIZE(keyconf->idname), idname);
	LIB_addtail(&wm->runtime->keyconfigs, keyconf);

	return keyconf;
}

void WM_keyconfig_clear(wmKeyConfig *keyconf) {
	LISTBASE_FOREACH_MUTABLE(wmKeyMap *, km, &keyconf->keymaps) {
		WM_keymap_clear(km);
		MEM_freeN(km);
	}

	LIB_listbase_clear(&keyconf->keymaps);
}

const char *WM_key_event_string(const short type, const bool compact) {
	if (compact) {
		const char *single_glyph = NULL;

		switch (type) {
			case EVT_LEFTSHIFTKEY:
			case EVT_RIGHTSHIFTKEY: {
				return "Shift";
			}
			case EVT_LEFTCTRLKEY:
			case EVT_RIGHTCTRLKEY: {
				return "Ctrl";
			}
			case EVT_LEFTALTKEY:
			case EVT_RIGHTALTKEY: {
				return "Alt";
			}
			case EVT_TABKEY: {
				return "Tab";
			}
			case EVT_BACKSPACEKEY: {
				return "Bksp";
			}
			case EVT_ESCKEY: {
				return "Esc";
			}
			case EVT_RETKEY: {
				return "Enter";
			}
			case EVT_SPACEKEY: {
				return "Space";
			}
			case EVT_LEFTARROWKEY: {
				return "Left";
			}
			case EVT_UPARROWKEY: {
				return "Up";
			}
			case EVT_RIGHTARROWKEY: {
				return "Left";
			}
			case EVT_DOWNARROWKEY: {
				return "Down";
			}
		}
	}

	const EnumPropertyItem *it;
	const int index = RNA_enum_from_value(rna_enum_event_type_items, type);

	if (index == -1) {
		return "";
	}

	it = &rna_enum_event_type_items[index];

	if (compact && it->description[0]) {
		return it->description;
	}

	return it->name;
}

char *WM_keymap_item_raw_to_string(const bool shift, const bool ctrl, const bool alt, const bool oskey, const int value, const int type, const bool compact) {
	const char *array[16];
	const char *space = " ";

	int index = 0;
	if (shift == KM_MOD_HELD) {
		array[index++] = WM_key_event_string(EVT_LEFTSHIFTKEY, true);
		array[index++] = space;
	}
	if (ctrl == KM_MOD_HELD) {
		array[index++] = WM_key_event_string(EVT_LEFTCTRLKEY, true);
		array[index++] = space;
	}
	if (alt == KM_MOD_HELD) {
		array[index++] = WM_key_event_string(EVT_LEFTALTKEY, true);
		array[index++] = space;
	}
	if (oskey == KM_MOD_HELD) {
		array[index++] = WM_key_event_string(EVT_OSKEY, true);
		array[index++] = space;
	}

	if (type) {
		if (value == KM_DBL_CLICK) {
			array[index++] = "dbl-";
		}
		array[index++] = WM_key_event_string(type, compact);
	}

	if (index && array[index - 1] == space) {
		index--;
	}

	return LIB_string_join_arrayN(array, index);
}

char *WM_keymap_item_to_string(const wmKeyMapItem *kmi, const bool compact) {
	return WM_keymap_item_raw_to_string(kmi->shift, kmi->ctrl, kmi->alt, kmi->oskey, kmi->value, kmi->type, compact);
}

ROSE_STATIC wmKeyMapItem *wm_keymap_item_find_in_keymap(wmKeyMap *keymap, const char *opname, const IDProperty *properties, const bool is_strict, const wmKeyMapItemFind_Params *params) {
	LISTBASE_FOREACH(wmKeyMapItem *, kmi, &keymap->items) {
		if (kmi->flag & KMI_INACTIVE) {
			continue;
		}
		if (!STREQ(kmi->idname, opname)) {
			continue;
		}

		bool kmi_match = false;
		if (properties) {
			if (kmi->ptr && IDP_EqualsProperties_ex(properties, (const IDProperty *)kmi->ptr->data, is_strict)) {
				kmi_match = true;
			}
		}
		else {
			kmi_match = true;
		}

		if (kmi_match) {
			if ((params == NULL) || params->filter_fn(keymap, kmi, params->user_data)) {
				return kmi;
			}
		}
	}

	return NULL;
}

ROSE_STATIC wmKeyMapItem *wm_keymap_item_find_handlers(const rContext *C, WindowManager *wm, wmWindow *window, ListBase *handlers, const char *opname, eOpCallContext context, const IDProperty *properties, const bool is_strict, const wmKeyMapItemFind_Params *params, wmKeyMap **r_keymap) {
	LISTBASE_FOREACH(wmEventHandler *, handler, handlers) {
		if (handler->type == WM_HANDLER_TYPE_KEYMAP) {
			wmEventHandler_Keymap *hkeymap = (wmEventHandler_Keymap *)handler;
			wmEventHandler_KeymapResult km_result;
			
			WM_event_get_keymaps_from_handler(wm, window, hkeymap, &km_result);
			for (int km_index = 0; km_index < km_result.totkeymaps; km_index++) {
				wmKeyMap *keymap = km_result.keymaps[km_index];
				if (WM_keymap_poll(C, keymap)) {
					wmKeyMapItem *kmi = wm_keymap_item_find_in_keymap(keymap, opname, properties, is_strict, params);
					if (kmi != NULL) {
						if (r_keymap) {
							*r_keymap = keymap;
						}
						return kmi;
					}
				}
			}
		}
	}
	if (r_keymap) {
		*r_keymap = NULL;
	}
	return NULL;
}

ROSE_STATIC wmKeyMapItem *wm_keymap_item_find_props(const rContext *C, const char *opname, eOpCallContext context, const IDProperty *properties, const bool is_strict, const wmKeyMapItemFind_Params *params, wmKeyMap **r_keymap) {
	WindowManager *wm = CTX_wm_manager(C);
	wmWindow *window = CTX_wm_window(C);
	ScrArea *area = CTX_wm_area(C);
	ARegion *region = CTX_wm_region(C);
	wmKeyMapItem *found = NULL;

	if (window) {
		if (!found) {
			found = wm_keymap_item_find_handlers(C, wm, window, &window->modalhandlers, opname, context, properties, is_strict, params, r_keymap);
		}

		if (!found) {
			found = wm_keymap_item_find_handlers(C, wm, window, &window->handlers, opname, context, properties, is_strict, params, r_keymap);
		}
	}

	if (area && !found) {
		found = wm_keymap_item_find_handlers(C, wm, window, &area->handlers, opname, context, properties, is_strict, params, r_keymap);
	}

	if (!found) {
		if (ELEM(context, OP_EXEC_REGION_WIN, OP_INVOKE_REGION_WIN)) {
			if (area) {
				if (!(region && region->regiontype == RGN_TYPE_WINDOW)) {
					region = KER_area_find_region_type(area, RGN_TYPE_WINDOW);
				}

				if (region) {
					found = wm_keymap_item_find_handlers(C, wm, window, &region->handlers, opname, context, properties, is_strict, params, r_keymap);
				}
			}
		}
		else {
			if (region) {
				found = wm_keymap_item_find_handlers(C, wm, window, &region->handlers, opname, context, properties, is_strict, params, r_keymap);
			}
		}
	}

	return found;
}

ROSE_STATIC wmKeyMapItem *wm_keymap_item_find(const rContext *C, const char *opname, eOpCallContext context, IDProperty *properties, bool is_strict, const wmKeyMapItemFind_Params *params, wmKeyMap **r_keymap) {
	wmOperatorType *ot = WM_operatortype_find(opname, true);
	wmKeyMapItem *found = wm_keymap_item_find_props(C, opname, context, properties, is_strict, params, r_keymap);

	// Search IDProperty array?

	return found;
}

ROSE_INLINE bool kmi_filter_is_visible(const wmKeyMap *km, const wmKeyMapItem *kmi, void *useR_data) {
	return ((WM_key_event_string(kmi->type, false)[0] != '\0') && (IS_EVENT_ACTIONZONE(kmi->type) == false));
}

char *WM_key_event_operator_string(const rContext *C, const char *opname, eOpCallContext context, IDProperty *properties, bool is_strict) {
	wmKeyMapItemFind_Params params;
	params.filter_fn = kmi_filter_is_visible;
	params.user_data = NULL;
	wmKeyMapItem *kmi = wm_keymap_item_find(C, opname, context, properties, is_strict, &params, NULL);
	if (kmi) {
		return WM_keymap_item_to_string(kmi, false);
	}

	return NULL;
}

void WM_modalkeymap_assign(wmKeyMap *km, const char *opname) {
	wmOperatorType *ot = WM_operatortype_find(opname, 0);

	if (ot) {
		ot->modalkeymap = km;
	}
}

void WM_keyconfig_free(wmKeyConfig *keyconf) {
	WM_keyconfig_clear(keyconf);
	MEM_freeN(keyconf);
}

/** \} */
