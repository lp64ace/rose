#include "MEM_guardedalloc.h"

#include "DNA_screen_types.h"

#include "RFT_api.h"

#include "LIB_math_base.h"
#include "LIB_math_color.h"
#include "LIB_math_vector.h"
#include "LIB_rect.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "GPU_batch.h"
#include "GPU_batch_presets.h"
#include "GPU_context.h"
#include "GPU_immediate.h"
#include "GPU_immediate_util.h"
#include "GPU_matrix.h"
#include "GPU_state.h"

#include "UI_interface.h"

#include "interface_intern.h"

void widgetbase_draw_cache_flush();

static int roundboxtype = UI_CNR_ALL;

void UI_draw_roundbox_corner_set(int type) {
	/* Not sure the roundbox function is the best place to change this
	 * if this is undone, it's not that big a deal, only makes curves edges square. */
	roundboxtype = type;
}

void UI_draw_roundbox_4fv_ex(const rctf *rect, const float inner1[4], const float inner2[4], float shade_dir, const float outline[4], float outline_width, float rad) {
	/* WATCH: This is assuming the ModelViewProjectionMatrix is area pixel space.
	 * If it has been scaled, then it's no longer valid. */
	uiWidgetBaseParameters widget_params;
	memset(&widget_params, 0, sizeof(uiWidgetBaseParameters));
	widget_params.recti.xmin = rect->xmin + outline_width;
	widget_params.recti.ymin = rect->ymin + outline_width;
	widget_params.recti.xmax = rect->xmax - outline_width;
	widget_params.recti.ymax = rect->ymax - outline_width;
	widget_params.rect = *rect;
	widget_params.radi = rad;
	widget_params.rad = rad;
	widget_params.round_corners[0] = (roundboxtype & UI_CNR_BOTTOM_LEFT) ? 1.0f : 0.0f;
	widget_params.round_corners[1] = (roundboxtype & UI_CNR_BOTTOM_RIGHT) ? 1.0f : 0.0f;
	widget_params.round_corners[2] = (roundboxtype & UI_CNR_TOP_RIGHT) ? 1.0f : 0.0f;
	widget_params.round_corners[3] = (roundboxtype & UI_CNR_TOP_LEFT) ? 1.0f : 0.0f;
	widget_params.color_inner1[0] = inner1 ? inner1[0] : 0.0f;
	widget_params.color_inner1[1] = inner1 ? inner1[1] : 0.0f;
	widget_params.color_inner1[2] = inner1 ? inner1[2] : 0.0f;
	widget_params.color_inner1[3] = inner1 ? inner1[3] : 0.0f;
	widget_params.color_inner2[0] = inner2 ? inner2[0] : inner1 ? inner1[0] : 0.0f;
	widget_params.color_inner2[1] = inner2 ? inner2[1] : inner1 ? inner1[1] : 0.0f;
	widget_params.color_inner2[2] = inner2 ? inner2[2] : inner1 ? inner1[2] : 0.0f;
	widget_params.color_inner2[3] = inner2 ? inner2[3] : inner1 ? inner1[3] : 0.0f;
	widget_params.color_outline[0] = outline ? outline[0] : inner1 ? inner1[0] : 0.0f;
	widget_params.color_outline[1] = outline ? outline[1] : inner1 ? inner1[1] : 0.0f;
	widget_params.color_outline[2] = outline ? outline[2] : inner1 ? inner1[2] : 0.0f;
	widget_params.color_outline[3] = outline ? outline[3] : inner1 ? inner1[3] : 0.0f;
	widget_params.tria1_size = 0.0f;
	widget_params.tria2_size = 0.0f;
	widget_params.shade_dir = shade_dir;
	widget_params.alpha_discard = 1.0f;
	widget_params.tria_type = ROUNDBOX_TRIA_NONE;

	GPUBatch *batch = ui_batch_roundbox_widget_get();
	GPU_batch_program_set_builtin(batch, GPU_SHADER_2D_WIDGET_BASE);
	GPU_batch_uniform_4fv_array(batch, "parameters", 12, (const float(*)[4]) & widget_params);
	GPU_blend(GPU_BLEND_ALPHA);
	GPU_batch_draw(batch);
	GPU_blend(GPU_BLEND_NONE);
}

void UI_draw_roundbox_3ub_alpha(const rctf *rect, bool filled, float rad, const unsigned char col[3], unsigned char alpha) {
	const float colv[4] = {
		((float)col[0]) / 255.0f,
		((float)col[1]) / 255.0f,
		((float)col[2]) / 255.0f,
		((float)alpha) / 255.0f,
	};
	UI_draw_roundbox_4fv_ex(rect, (filled) ? colv : NULL, NULL, 1.0f, colv, 1.0f, rad);
}

void UI_draw_roundbox_3fv_alpha(const rctf *rect, bool filled, float rad, const float col[3], float alpha) {
	const float colv[4] = {col[0], col[1], col[2], alpha};
	UI_draw_roundbox_4fv_ex(rect, (filled) ? colv : NULL, NULL, 1.0f, colv, PIXELSIZE, rad);
}

void UI_draw_roundbox_aa(const rctf *rect, bool filled, float rad, const float color[4]) {
	/* XXX this is to emulate previous behavior of semitransparent fills but that's was a side
	 * effect of the previous AA method. Better fix the callers. */
	float colv[4] = {color[0], color[1], color[2], color[3]};
	if (filled) {
		colv[3] *= 0.65f;
	}

	UI_draw_roundbox_4fv_ex(rect, (filled) ? colv : NULL, NULL, 1.0f, colv, PIXELSIZE, rad);
}

void UI_draw_roundbox_4fv(const rctf *rect, bool filled, float rad, const float col[4]) {
	/* Exactly the same as UI_draw_roundbox_aa but does not do the legacy transparency. */
	UI_draw_roundbox_4fv_ex(rect, (filled) ? col : NULL, NULL, 1.0f, col, PIXELSIZE, rad);
}

void UI_draw_icon_size(float x, float y, int size, int icon, float aspect, float alpha, float desaturate, const unsigned char mono[4], const bool border, const bool inverted) {
	if (icon == ICON_NONE) {
		return;
	}

	Theme *theme = UI_GetTheme();
	const float fsize = (float)size;

	/* scale width and height according to aspect */
	int w = (int)(fsize / aspect + 0.5f);
	int h = (int)(fsize / aspect + 0.5f);

	/* We need to flush widget base first to ensure correct ordering. */
	widgetbase_draw_cache_flush();

	if (true /* Icon is SVG Color/Mono */) {
		const float outline_intensity = border ? alpha : 0.0f;

		unsigned char color[4];
		if (mono) {
			memcpy(color, mono, sizeof(color));
		}
		else {
			UI_GetThemeColor4ubv(TH_TEXT, color);
		}
		color[3] *= alpha;

		RFT_draw_svg_icon(icon, x, y, size / aspect, color, outline_intensity, false);
	}
}

void UI_draw_icon_ex(float x, float y, int icon, float aspect, float alpha, float desaturate, const unsigned char mono[4], const bool border, const bool inverted) {
	UI_draw_icon_size(x, y, ICON_DEFAULT_HEIGHT, icon, aspect, alpha, desaturate, mono, border, inverted);
}

ROSE_INLINE void fontstyle_set_ex(const uiFontStyle *fs, const float dpi_fac) {
	RFT_size(fs->fontid, fs->points * dpi_fac);
	// RFT_charachter_weight(fs->fontid, fs->character_weight);
}

void UI_fontstyle_set(const uiFontStyle *fs) {
	fontstyle_set_ex(fs, 1.0f);
}

void UI_draw_font_ex(const uiFontStyle *fs, const rcti *rect, const char *str, size_t length, const unsigned char color[4], const FontStyleDrawParams *fs_params, int *r_xofs, int *r_yofs) {
	int xofs = 0, yofs = 0;
	int flag = RFT_CLIPPING;

	UI_fontstyle_set(fs);

	if (fs->shadow) {
		flag |= RFT_SHADOW;
		const float shadow_color[4] = {
			fs->shadow_color,
			fs->shadow_color,
			fs->shadow_color,
			fs->shadow_alpha,
		};
		RFT_shadow(fs->fontid, 3, shadow_color);
		RFT_shadow_offset(fs->fontid, fs->shadow_offset_x, fs->shadow_offset_y);
	}

	if (fs_params->word_wrap == 1) {
		flag |= RFT_WORD_WRAP;
	}
	if (fs->bold) {
		flag |= RFT_BOLD;
	}
	if (fs->italic) {
		flag |= RFT_ITALIC;
	}

	RFT_enable(fs->fontid, flag);

	if (fs_params->word_wrap == 1) {
		yofs = LIB_rcti_size_y(rect) - RFT_height_max(fs->fontid);
	}
	else {
		const int height = RFT_ascender(fs->fontid) + RFT_descender(fs->fontid);
		yofs = ceilf(0.5f * (LIB_rcti_size_y(rect) - height));
	}

	if (fs_params->align == UI_STYLE_TEXT_CENTER) {
		xofs = floor(0.5f * (LIB_rcti_size_x(rect) - RFT_width(fs->fontid, str, length)));
	}
	else if (fs_params->align == UI_STYLE_TEXT_RIGHT) {
		xofs = LIB_rcti_size_x(rect) - RFT_width(fs->fontid, str, length);
	}

	xofs = ROSE_MAX(0, xofs);
	yofs = ROSE_MAX(0, yofs);

	RFT_clipping(fs->fontid, rect->xmin, rect->ymin, rect->xmax, rect->ymax);
	RFT_position(fs->fontid, rect->xmin + xofs, rect->ymin + yofs, 0.0f);
	RFT_color4ubv(fs->fontid, color);
	RFT_draw(fs->fontid, str, length);
	RFT_disable(fs->fontid, flag);

	if (r_xofs) {
		*r_xofs = xofs;
	}
	if (r_yofs) {
		*r_yofs = yofs;
	}
}

void UI_draw_dropshadow(const rctf *rct, const float radius, const float width, const float aspect, const float alpha) {
	if (width == 0.0f) {
		return;
	}

	/* This undoes the scale of the view for higher zoom factors to clamp the shadow size. */
	const float clamped_aspect = smoothminf(aspect, 1.0f, 0.5f);
	const float shadow_width = width * clamped_aspect;
	const float shadow_offset = ROSE_MIN(shadow_width, LIB_rctf_size_y(rct) - 2.0f * radius);

	const float inner_radius = ROSE_MAX(radius - PIXELSIZE, 0.0);
	const float shadow_radius = radius + shadow_width - PIXELSIZE;

	GPU_blend(GPU_BLEND_ALPHA);

	uiWidgetBaseParameters widget_params;
	widget_params.recti.xmin = rct->xmin;
	widget_params.recti.ymin = rct->ymin;
	widget_params.recti.xmax = rct->xmax;
	widget_params.recti.ymax = rct->ymax;
	widget_params.rect.xmin = rct->xmin - shadow_width;
	widget_params.rect.ymin = rct->ymin - shadow_width;
	widget_params.rect.xmax = rct->xmax + shadow_width;
	widget_params.rect.ymax = rct->ymax + shadow_width - shadow_offset;
	widget_params.radi = inner_radius;
	widget_params.rad = shadow_radius;
	widget_params.round_corners[0] = (roundboxtype & UI_CNR_BOTTOM_LEFT) ? 1.0f : 0.0f;
	widget_params.round_corners[1] = (roundboxtype & UI_CNR_BOTTOM_RIGHT) ? 1.0f : 0.0f;
	widget_params.round_corners[2] = (roundboxtype & UI_CNR_TOP_RIGHT) ? 1.0f : 0.0f;
	widget_params.round_corners[3] = (roundboxtype & UI_CNR_TOP_LEFT) ? 1.0f : 0.0f;
	widget_params.alpha_discard = 1.0f;

	GPUBatch *batch = ui_batch_roundbox_shadow_get();
	GPU_batch_program_set_builtin(batch, GPU_SHADER_2D_WIDGET_SHADOW);
	GPU_batch_uniform_4fv_array(batch, "parameters", 4, (const float (*)[4]) & widget_params);
	GPU_batch_uniform_1f(batch, "alpha", alpha);
	GPU_batch_draw(batch);

	GPU_blend(GPU_BLEND_NONE);
}
