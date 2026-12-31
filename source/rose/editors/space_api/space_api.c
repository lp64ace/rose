#include "DNA_windowmanager_types.h"

#include "ED_screen.h"
#include "ED_space_api.h"
#include "ED_transform.h"

#include "UI_view2d.h"

#include "KER_screen.h"

#include "io_ops.h"

void ED_spacetypes_init() {
	ED_spacetype_action();
	ED_spacetype_file();
	ED_spacetype_statusbar();
	ED_spacetype_topbar();
	ED_spacetype_view3d();
	ED_spacetype_properties();

	ED_operatortypes_screen();
	ED_operatortypes_view2d();
	ED_operatortypes_io();

	ListBase *lb = KER_spacetype_list();

	/* Register types for operators. */
	LISTBASE_FOREACH(SpaceType *, st, lb) {
		if (st->operatortypes) {
			st->operatortypes();
		}
	}
}

void ED_spacetypes_exit() {
	/** Free all the spacetypes that were registered! */
	KER_spacetype_free();
}

void ED_spacetypes_keymap(wmKeyConfig *keyconf) {
	ED_keymap_screen(keyconf);
	ED_keymap_view2d(keyconf);

	ED_keymap_transform(keyconf);

	ListBase *lb = KER_spacetype_list();

	/* Register types for operators. */
	LISTBASE_FOREACH(SpaceType *, st, lb) {
		if (st->keymap) {
			st->keymap(keyconf);
		}
		LISTBASE_FOREACH(ARegionType *, rt, &st->regiontypes) {
			if (rt->keymap) {
				rt->keymap(keyconf);
			}
		}
	}
}
