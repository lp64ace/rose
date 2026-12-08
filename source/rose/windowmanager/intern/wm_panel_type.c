#include "MEM_guardedalloc.h"

#include "KER_screen.h"

#include "LIB_ghash.h"

#include "WM_api.h"

#include <stdio.h>

static GHash *GPanelTypeHash;

void WM_panel_type_init() {
	GPanelTypeHash = LIB_ghash_str_new_ex("GPanelTypeMap", 512);
}

void WM_panel_type_exit() {
	LIB_ghash_free(GPanelTypeHash, NULL, NULL);
}

void WM_panel_type_add(PanelType *pt) {
	LIB_ghash_insert(GPanelTypeHash, pt->idname, pt);
}

void WM_panel_type_remove(PanelType *pt) {
	bool removed = LIB_ghash_remove(GPanelTypeHash, pt->idname, NULL, NULL);
	ROSE_assert(removed);
}

PanelType *WM_panel_type_find(const char *idname, bool quiet) {
	if (idname[0]) {
		PanelType *pt = LIB_ghash_lookup(GPanelTypeHash, idname);
		if (pt) {
			return pt;
		}
	}

	if (!quiet) {
		fprintf(stderr, "[WindowManager] Search for unknown paneltype \"%s\".\n", idname);
	}

	return NULL;
}
