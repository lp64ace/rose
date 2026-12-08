#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"
#include "DNA_userdef_types.h"
#include "DNA_vector_types.h"
#include "DNA_windowmanager_types.h"

#include "ED_screen.h"

#include "UI_interface.h"
#include "UI_resource.h"

#include "KER_context.h"

#include "GPU_framebuffer.h"
#include "GPU_immediate.h"
#include "GPU_matrix.h"
#include "GPU_state.h"
#include "GPU_vertex_format.h"

#include "LIB_ghash.h"
#include "LIB_listbase.h"
#include "LIB_math_base.h"
#include "LIB_math_color.h"
#include "LIB_math_matrix.h"
#include "LIB_math_vector.h"
#include "LIB_rect.h"
#include "LIB_string.h"
#include "LIB_string_utf.h"
#include "LIB_utildefines.h"

#include "WM_api.h"
#include "WM_handler.h"
#include "WM_window.h"

#include "RFT_api.h"

#include "interface_intern.h"

#include <stdio.h>

/* -------------------------------------------------------------------- */
/** \name UI Button Draw
 * \{ */

void UI_draw_widget_scroll(const struct uiWidgetColors *wcol, const struct rcti *rect, const struct rcti *slider, int state) {
	/* determine horizontal/vertical */
	const bool horizontal = (LIB_rcti_size_x(rect) > LIB_rcti_size_y(rect));
	const float rad = (horizontal) ? wcol->roundness * LIB_rcti_size_y(rect) : wcol->roundness * LIB_rcti_size_x(rect);

	rctf frect;
	LIB_rctf_rcti_copy(&frect, rect);

	if (state & UI_SCROLL_PRESSED != 0) {
		UI_draw_roundbox_3ub_alpha(&frect, true, rad, wcol->inner_selected, wcol->inner_selected[3]);
	}
	else {
		UI_draw_roundbox_3ub_alpha(&frect, true, rad, wcol->inner, wcol->inner[3]);
	}

	/* slider */
	if ((LIB_rcti_size_x(slider) < 2) || (LIB_rcti_size_y(slider) < 2)) {
		/* pass */
	}
	else {
		unsigned char thumb[4];
		if (state & UI_SCROLL_PRESSED != 0) {
			memcpy(thumb, wcol->text_selected, sizeof(unsigned char[4]));
		}
		else {
			memcpy(thumb, wcol->text, sizeof(unsigned char[4]));
		}

		rctf fslider;
		LIB_rctf_rcti_copy(&fslider, slider);

		UI_draw_roundbox_3ub_alpha(&fslider, true, rad, thumb, thumb[3]);

		if (state & UI_SCROLL_ARROWS) {
			if (horizontal) {
				rcti slider_inset = *slider;
				slider_inset.xmin += 0.05 * WIDGET_UNIT;
				slider_inset.xmax -= 0.05 * WIDGET_UNIT;
				ROSE_assert_unreachable(); // TODO!
			}
			else {
				ROSE_assert_unreachable(); // TODO!
			}
		}
	}
}

/** \} */
