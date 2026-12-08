#include "WM_api.h"

#include "interface_intern.h"

bool ui_but_drag_is_draggable(const uiBut *but) {
	return but->drag_pointer != NULL;
}
