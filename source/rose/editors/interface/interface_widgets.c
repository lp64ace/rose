#include "GPU_batch.h"
#include "GPU_batch_presets.h"
#include "GPU_context.h"
#include "GPU_immediate.h"
#include "GPU_immediate_util.h"
#include "GPU_state.h"
#include "GPU_vertex_buffer.h"
#include "GPU_vertex_format.h"

#include "KER_context.h"

#include "RFT_api.h"

#include "UI_interface.h"

#include "LIB_math_base.h"
#include "LIB_math_color.h"
#include "LIB_math_matrix.h"
#include "LIB_math_vector.h"
#include "LIB_string.h"
#include "LIB_string_utils.h"
#include "LIB_string_utf.h"
#include "LIB_listbase.h"
#include "LIB_utildefines.h"

#include "interface_intern.h"

#define WIDGET_CURVE_RESOLU 9
#define WIDGET_SIZE_MAX (WIDGET_CURVE_RESOLU * 4)

/* -------------------------------------------------------------------- */
/** \name #GPU_Batch Creation
 *
 * In order to speed up UI drawing we create some batches that are then
 * modified by specialized shaders to draw certain elements really fast.
 * TODO: find a better place. Maybe its own file?
 *
 * \{ */

static struct {
	GPUBatch *roundbox_widget;
	GPUBatch *roundbox_shadow;

	/* TODO: remove. */
	GPUVertFormat format;
	unsigned int vflag_id;
} g_ui_batch_cache;

static GPUVertFormat *vflag_format() {
	if (g_ui_batch_cache.format.attr_len == 0) {
		GPUVertFormat *format = &g_ui_batch_cache.format;
		g_ui_batch_cache.vflag_id = GPU_vertformat_add(format, "vflag", GPU_COMP_U32, 1, GPU_FETCH_INT);
	}
	return &g_ui_batch_cache.format;
}

#define INNER 0
#define OUTLINE 1
#define EMBOSS 2
#define NO_AA 0

static void set_roundbox_vertex_data(GPUVertBufRaw *vflag_step, uint32_t d) {
	uint32_t *data = GPU_vertbuf_raw_step(vflag_step);
	*data = d;
}

static uint32_t set_roundbox_vertex(GPUVertBufRaw *vflag_step, int corner_id, int corner_v, int jit_v, bool inner, bool emboss, int color) {
	uint32_t *data = GPU_vertbuf_raw_step(vflag_step);
	*data = corner_id;
	*data |= corner_v << 2;
	*data |= jit_v << 6;
	*data |= color << 12;
	*data |= (inner) ? (1 << 10) : 0;  /* is inner vert */
	*data |= (emboss) ? (1 << 11) : 0; /* is emboss vert */
	return *data;
}

GPUBatch *ui_batch_roundbox_widget_get() {
	if (g_ui_batch_cache.roundbox_widget == NULL) {
		GPUVertBuf *vbo = GPU_vertbuf_create_with_format(vflag_format());

		GPU_vertbuf_data_alloc(vbo, 12);

		GPUIndexBufBuilder ibuf;
		GPU_indexbuf_init(&ibuf, GPU_PRIM_TRIS, 6, 12);
		/* Widget */
		GPU_indexbuf_add_tri_verts(&ibuf, 0, 1, 2);
		GPU_indexbuf_add_tri_verts(&ibuf, 2, 1, 3);
		/* Trias */
		GPU_indexbuf_add_tri_verts(&ibuf, 4, 5, 6);
		GPU_indexbuf_add_tri_verts(&ibuf, 6, 5, 7);

		GPU_indexbuf_add_tri_verts(&ibuf, 8, 9, 10);
		GPU_indexbuf_add_tri_verts(&ibuf, 10, 9, 11);

		g_ui_batch_cache.roundbox_widget = GPU_batch_create_ex(GPU_PRIM_TRIS, vbo, GPU_indexbuf_build(&ibuf), GPU_BATCH_OWNS_INDEX | GPU_BATCH_OWNS_VBO);
		gpu_batch_presets_register(g_ui_batch_cache.roundbox_widget);
	}
	return g_ui_batch_cache.roundbox_widget;
}

GPUBatch *ui_batch_roundbox_shadow_get() {
	if (g_ui_batch_cache.roundbox_shadow == NULL) {
		uint32_t last_data;
		GPUVertBufRaw vflag_step;
		GPUVertBuf *vbo = GPU_vertbuf_create_with_format(vflag_format());
		const int vcount = (WIDGET_SIZE_MAX + 1) * 2 + 2 + WIDGET_SIZE_MAX;
		GPU_vertbuf_data_alloc(vbo, vcount);
		GPU_vertbuf_attr_get_raw_data(vbo, g_ui_batch_cache.vflag_id, &vflag_step);

		for (int c = 0; c < 4; c++) {
			for (int a = 0; a < WIDGET_CURVE_RESOLU; a++) {
				set_roundbox_vertex(&vflag_step, c, a, NO_AA, true, false, INNER);
				set_roundbox_vertex(&vflag_step, c, a, NO_AA, false, false, INNER);
			}
		}
		/* close loop */
		last_data = set_roundbox_vertex(&vflag_step, 0, 0, NO_AA, true, false, INNER);
		last_data = set_roundbox_vertex(&vflag_step, 0, 0, NO_AA, false, false, INNER);
		/* restart */
		set_roundbox_vertex_data(&vflag_step, last_data);
		set_roundbox_vertex(&vflag_step, 0, 0, NO_AA, true, false, INNER);
		/* filled */
		for (int c1 = 0, c2 = 3; c1 < 2; c1++, c2--) {
			for (int a1 = 0, a2 = WIDGET_CURVE_RESOLU - 1; a2 >= 0; a1++, a2--) {
				set_roundbox_vertex(&vflag_step, c1, a1, NO_AA, true, false, INNER);
				set_roundbox_vertex(&vflag_step, c2, a2, NO_AA, true, false, INNER);
			}
		}
		g_ui_batch_cache.roundbox_shadow = GPU_batch_create_ex(GPU_PRIM_TRI_STRIP, vbo, NULL, GPU_BATCH_OWNS_VBO);
		gpu_batch_presets_register(g_ui_batch_cache.roundbox_shadow);
	}
	return g_ui_batch_cache.roundbox_shadow;
}

#undef INNER
#undef OUTLINE
#undef EMBOSS
#undef NO_AA

/** \} */

/* -------------------------------------------------------------------- */
/** \name Local Enums/Defines
 * \{ */

/* icons are 80% of height of button (16 pixels inside 20 height) */
#define ICON_SIZE_FROM_BUTRECT(rect) (0.8f * LIB_rcti_size_y(rect))

#define WIDGET_CURVE_RESOLU 9
#define WIDGET_SIZE_MAX (WIDGET_CURVE_RESOLU * 4)

typedef struct WidgetTrias {
	unsigned int length;
	int type;
	float size, center[2];

	float vec[16][2];
	const unsigned int (*index)[3];
} WidgetTrias;

typedef struct WidgetBase {
	int totvert;
	int halfwayvert;
	float outer_v[WIDGET_SIZE_MAX][2];
	float inner_v[WIDGET_SIZE_MAX][2];
	float inner_uv[WIDGET_SIZE_MAX][2];

	unsigned int draw_inner : 1;
	unsigned int draw_outline : 1;
	unsigned int draw_emboss : 1;

	WidgetTrias tria1;
	WidgetTrias tria2;

	uiWidgetBaseParameters uniform_parameters;
} WidgetBase;

typedef struct uiWidgetStateInfo {
	int flag;
	int draw;
	int emboss;

	/** Show that holding the button opens a menu. */
	unsigned int has_hold_action : 1;
	/** The button is in text input mode. */
	unsigned int is_text_input : 1;
} uiWidgetStateInfo;

static const uiWidgetStateInfo StateInfo_NULL;

/* visual types for drawing */
/* for time being separated from functional types */
typedef enum WidgetTypeEnum {
	/* default */
	UI_WTYPE_REGULAR,

	/* standard set */
	UI_WTYPE_LABEL,
	UI_WTYPE_NUMBER,
	UI_WTYPE_SLIDER,
	UI_WTYPE_EXEC,

	/* strings */
	UI_WTYPE_NAME,

	/* menus */
	UI_WTYPE_PULLDOWN,
	UI_WTYPE_MENU_ITEM,
	UI_WTYPE_MENU_BACK,

	/* specials */
	UI_WTYPE_ICON,
	UI_WTYPE_ICON_LABEL,
	UI_WTYPE_SCROLL,

	/* menus */
	UI_WTYPE_MENU_RADIO,
	UI_WTYPE_MENU_ICON_RADIO,
} WidgetTypeEnum;

/** \} */

/* -------------------------------------------------------------------- */
/** \name Internal Color Utilities
 * \{ */

static void color_blend_v3_v3(unsigned char cp[3], const unsigned char cpstate[3], const float fac) {
	if (fac != 0.0f) {
		cp[0] = (int)((1.0f - fac) * cp[0] + fac * cpstate[0]);
		cp[1] = (int)((1.0f - fac) * cp[1] + fac * cpstate[1]);
		cp[2] = (int)((1.0f - fac) * cp[2] + fac * cpstate[2]);
	}
}

static void color_blend_v4_v4v4(unsigned char r_col[4], const unsigned char col1[4], const unsigned char col2[4], const float fac) {
	const int faci = unit_float_to_uchar_clamp(fac);
	const int facm = 255 - faci;

	r_col[0] = (faci * col1[0] + facm * col2[0]) / 256;
	r_col[1] = (faci * col1[1] + facm * col2[1]) / 256;
	r_col[2] = (faci * col1[2] + facm * col2[2]) / 256;
	r_col[3] = (faci * col1[3] + facm * col2[3]) / 256;
}

static void color_ensure_contrast_v3(unsigned char cp[3], const unsigned char cp_other[3], int contrast) {
	ROSE_assert(contrast > 0);
	const int item_value = rgb_to_grayscale_byte(cp);
	const int inner_value = rgb_to_grayscale_byte(cp_other);
	const int delta = item_value - inner_value;
	if (delta >= 0) {
		if (contrast > delta) {
			add_v3_uchar_clamped(cp, contrast - delta);
		}
	}
	else {
		if (contrast > -delta) {
			add_v3_uchar_clamped(cp, -contrast - delta);
		}
	}
}

static void color_mul_hsl_v3(unsigned char ch[3], float h_factor, float s_factor, float l_factor) {
	float rgb[3], hsl[3];
	rgb_uchar_to_float(rgb, ch);
	rgb_to_hsl_v(rgb, hsl);
	hsl[0] *= h_factor;
	hsl[1] *= s_factor;
	hsl[2] *= l_factor;
	hsl_to_rgb_v(hsl, rgb);
	rgb_float_to_uchar(ch, rgb);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Internal Color Utilities
 * \{ */

struct WidgetType;

typedef struct WidgetType {
	const uiWidgetColors *wcol_theme;
	uiWidgetStateColors *wcol_state;

	uiWidgetColors colors;

	void (*state)(struct WidgetType *wt, const struct uiWidgetStateInfo *state, const int emboss);
	void (*draw)(struct uiWidgetColors *colors, rcti *rect, const struct uiWidgetStateInfo *state, int align, const float zoom);
	void (*custom)(uiBut *but, struct uiWidgetColors *colors, rcti *rect, const uiWidgetStateInfo *state, int align, const float zoom);
	void (*draw_block)(struct uiWidgetColors *colors, const rcti *rect, int flag, int align, const float zoom);
	void (*text)(const uiFontStyle *fstyle, const struct uiWidgetColors *colors, uiBut *but, rcti *rect);
} WidgetType;

/** \} */

/* -------------------------------------------------------------------- */
/** \name Shape Preset Data
 * \{ */

static const float cornervec[WIDGET_CURVE_RESOLU][2] = {
	{0.000, 0.000},
	{0.195, 0.020},
	{0.383, 0.067},
	{0.550, 0.169},
	{0.707, 0.293},
	{0.831, 0.450},
	{0.924, 0.617},
	{0.980, 0.805},
	{1.000, 1.000},
};

static const float ui_pixel_jitter[][2] = {
	{0.468813, -0.481430},
	{-0.155755, -0.352820},
	{0.219306, -0.238501},
	{-0.393286, -0.110949},
	{-0.024699, 0.013908},
	{0.343805, 0.147431},
	{-0.272855, 0.269918},
	{0.095909, 0.388710},
};

/** \} */

/* -------------------------------------------------------------------- */
/** \name Draw Triangle Arrow
 * \{ */

ROSE_STATIC void draw_anti_tria(float x1, float y1, float x2, float y2, float x3, float y3, const float color[4]) {
	const float tri[3][2] = {
		{x1, y1},
		{x2, y2},
		{x3, y3},
	};

	float final[4];
	copy_v4_v4(final, color);
	final[3] *= 1.0f / ARRAY_SIZE(ui_pixel_jitter);

	GPU_blend(GPU_BLEND_ALPHA);
	const unsigned int pos = GPU_vertformat_add(immVertexFormat(), "pos", GPU_COMP_F32, 2, GPU_FETCH_FLOAT);
	immBindBuiltinProgram(GPU_SHADER_3D_UNIFORM_COLOR);
	immUniformColor4fv(color);
	immBegin(GPU_PRIM_TRIS, 3 * ARRAY_SIZE(ui_pixel_jitter));
	for (size_t index = 0; index < ARRAY_SIZE(ui_pixel_jitter); index++) {
		immVertex2f(pos, tri[0][0] + ui_pixel_jitter[index][0], tri[0][1] + ui_pixel_jitter[index][1]);
		immVertex2f(pos, tri[1][0] + ui_pixel_jitter[index][0], tri[1][1] + ui_pixel_jitter[index][1]);
		immVertex2f(pos, tri[2][0] + ui_pixel_jitter[index][0], tri[2][1] + ui_pixel_jitter[index][1]);
	}
	immEnd();
	immUnbindProgram();
	GPU_blend(GPU_BLEND_NONE);
}

void draw_icon_tri(float x, float y, char direction, const float color[4]) {
	const float f3 = 0.05 * PIXELSIZE;
	const float f5 = 0.15 * PIXELSIZE;
	const float f7 = 0.25 * PIXELSIZE;

	switch (direction) {
		case 'h': {
			draw_anti_tria(x - f3, y - f5, x - f3, y + f5, x + f7, y, color);
		} break;
		case 't': {
			draw_anti_tria(x - f5, y - f7, x + f5, y - f7, x, y + f3, color);
		} break;
		default:
		case 'v': {
			draw_anti_tria(x - f5, y + f3, x + f5, y + f3, x, y - f7, color);
		} break;
	}
}

ROSE_INLINE void draw_anti_tria_rect(const rctf *rect, char direction, const float color[4]) {
	switch (direction) {
		case 'h': {
			const float half = 0.5f * LIB_rctf_size_y(rect);
			draw_anti_tria(rect->xmin, rect->ymin, rect->xmin, rect->ymax, rect->xmax, rect->ymin + half, color);
		} break;
		default:
		case 'v': {
			const float half = 0.5f * LIB_rctf_size_x(rect);
			draw_anti_tria(rect->xmin, rect->ymax, rect->xmax, rect->ymax, rect->xmin + half, rect->ymin, color);
		} break;
	}
}

ROSE_INLINE void widget_init(WidgetBase *wtb) {
	wtb->totvert = wtb->halfwayvert = 0;
	wtb->tria1.length = 0;
	wtb->tria2.length = 0;
	wtb->tria1.type = ROUNDBOX_TRIA_NONE;
	wtb->tria2.type = ROUNDBOX_TRIA_NONE;
	wtb->tria1.size = 0;
	wtb->tria2.size = 0;
	wtb->draw_inner = true;
	wtb->draw_outline = true;
	wtb->draw_emboss = true;
	wtb->uniform_parameters.shade_dir = 1.0f;
	wtb->uniform_parameters.alpha_discard = 1.0f;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Draw Round Box
 * \{ */

ROSE_INLINE void round_box_edges_ex(WidgetBase *wtb, int align, const rcti *rect, float rad, float radi) {
	float vec[WIDGET_CURVE_RESOLU][2], veci[WIDGET_CURVE_RESOLU][2];
	const float minx = rect->xmin, miny = rect->ymin, maxx = rect->xmax, maxy = rect->ymax;
	const float minxi = minx + PIXELSIZE;
	const float maxxi = maxx - PIXELSIZE;
	const float minyi = miny + PIXELSIZE;
	const float maxyi = maxy - PIXELSIZE;
	const float facxi = (maxxi != minxi) ? 1.0f / (maxxi - minxi) : 0.0f;
	const float facyi = (maxyi != minyi) ? 1.0f / (maxyi - minyi) : 0.0f;
	int total = 0;
	const int hnum = ((align & (UI_CNR_TOP_LEFT | UI_CNR_TOP_RIGHT)) == (UI_CNR_TOP_LEFT | UI_CNR_TOP_RIGHT) || (align & (UI_CNR_BOTTOM_RIGHT | UI_CNR_BOTTOM_LEFT)) == (UI_CNR_BOTTOM_RIGHT | UI_CNR_BOTTOM_LEFT)) ? 1 : 2;
	const int vnum = ((align & (UI_CNR_TOP_LEFT | UI_CNR_BOTTOM_LEFT)) == (UI_CNR_TOP_LEFT | UI_CNR_BOTTOM_LEFT) || (align & (UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT)) == (UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT)) ? 1 : 2;
	const int minsize = ROSE_MIN(LIB_rcti_size_x(rect) * hnum, LIB_rcti_size_y(rect) * vnum);
	
	if (2.0f * rad > minsize) {
		rad = 0.5f * minsize;
	}
	if (2.0f * (radi + 1.0f) > minsize) {
		radi = 0.5f * minsize - PIXELSIZE;
	}

	wtb->uniform_parameters.rad = rad;
	wtb->uniform_parameters.radi = radi;
	wtb->uniform_parameters.facxi = facxi;
	wtb->uniform_parameters.facyi = facyi;
	wtb->uniform_parameters.round_corners[0] = (align & UI_CNR_BOTTOM_LEFT) ? 1.0f : 0.0f;
	wtb->uniform_parameters.round_corners[1] = (align & UI_CNR_BOTTOM_RIGHT) ? 1.0f : 0.0f;
	wtb->uniform_parameters.round_corners[2] = (align & UI_CNR_TOP_RIGHT) ? 1.0f : 0.0f;
	wtb->uniform_parameters.round_corners[3] = (align & UI_CNR_TOP_LEFT) ? 1.0f : 0.0f;
	LIB_rctf_rcti_copy(&wtb->uniform_parameters.rect, rect);
	LIB_rctf_init(&wtb->uniform_parameters.recti, minxi, maxxi, minyi, maxyi);

	for (int a = 0; a < WIDGET_CURVE_RESOLU; a++) {
		veci[a][0] = radi * cornervec[a][0];
		veci[a][1] = radi * cornervec[a][1];
		vec[a][0] = rad * cornervec[a][0];
		vec[a][1] = rad * cornervec[a][1];
	}

	/* corner left-bottom */
	if (align & UI_CNR_BOTTOM_LEFT) {
		for (int a = 0; a < WIDGET_CURVE_RESOLU; a++, total++) {
			wtb->inner_v[total][0] = minxi + veci[a][1];
			wtb->inner_v[total][1] = minyi + radi - veci[a][0];

			wtb->outer_v[total][0] = minx + vec[a][1];
			wtb->outer_v[total][1] = miny + rad - vec[a][0];

			wtb->inner_uv[total][0] = facxi * (wtb->inner_v[total][0] - minxi);
			wtb->inner_uv[total][1] = facyi * (wtb->inner_v[total][1] - minyi);
		}
	}
	else {
		wtb->inner_v[total][0] = minxi;
		wtb->inner_v[total][1] = minyi;

		wtb->outer_v[total][0] = minx;
		wtb->outer_v[total][1] = miny;

		wtb->inner_uv[total][0] = 0.0f;
		wtb->inner_uv[total][1] = 0.0f;

		total++;
	}

	/* corner right-bottom */
	if (align & UI_CNR_BOTTOM_RIGHT) {
		for (int a = 0; a < WIDGET_CURVE_RESOLU; a++, total++) {
			wtb->inner_v[total][0] = maxxi - radi + veci[a][0];
			wtb->inner_v[total][1] = minyi + veci[a][1];

			wtb->outer_v[total][0] = maxx - rad + vec[a][0];
			wtb->outer_v[total][1] = miny + vec[a][1];

			wtb->inner_uv[total][0] = facxi * (wtb->inner_v[total][0] - minxi);
			wtb->inner_uv[total][1] = facyi * (wtb->inner_v[total][1] - minyi);
		}
	}
	else {
		wtb->inner_v[total][0] = maxxi;
		wtb->inner_v[total][1] = minyi;

		wtb->outer_v[total][0] = maxx;
		wtb->outer_v[total][1] = miny;

		wtb->inner_uv[total][0] = 1.0f;
		wtb->inner_uv[total][1] = 0.0f;

		total++;
	}

	wtb->halfwayvert = total;

	/* corner right-top */
	if (align & UI_CNR_TOP_RIGHT) {
		for (int a = 0; a < WIDGET_CURVE_RESOLU; a++, total++) {
			wtb->inner_v[total][0] = maxxi - veci[a][1];
			wtb->inner_v[total][1] = maxyi - radi + veci[a][0];

			wtb->outer_v[total][0] = maxx - vec[a][1];
			wtb->outer_v[total][1] = maxy - rad + vec[a][0];

			wtb->inner_uv[total][0] = facxi * (wtb->inner_v[total][0] - minxi);
			wtb->inner_uv[total][1] = facyi * (wtb->inner_v[total][1] - minyi);
		}
	}
	else {
		wtb->inner_v[total][0] = maxxi;
		wtb->inner_v[total][1] = maxyi;

		wtb->outer_v[total][0] = maxx;
		wtb->outer_v[total][1] = maxy;

		wtb->inner_uv[total][0] = 1.0f;
		wtb->inner_uv[total][1] = 1.0f;

		total++;
	}

	/* corner left-top */
	if (align & UI_CNR_TOP_LEFT) {
		for (int a = 0; a < WIDGET_CURVE_RESOLU; a++, total++) {
			wtb->inner_v[total][0] = minxi + radi - veci[a][0];
			wtb->inner_v[total][1] = maxyi - veci[a][1];

			wtb->outer_v[total][0] = minx + rad - vec[a][0];
			wtb->outer_v[total][1] = maxy - vec[a][1];

			wtb->inner_uv[total][0] = facxi * (wtb->inner_v[total][0] - minxi);
			wtb->inner_uv[total][1] = facyi * (wtb->inner_v[total][1] - minyi);
		}
	}
	else {
		wtb->inner_v[total][0] = minxi;
		wtb->inner_v[total][1] = maxyi;

		wtb->outer_v[total][0] = minx;
		wtb->outer_v[total][1] = maxy;

		wtb->inner_uv[total][0] = 0.0f;
		wtb->inner_uv[total][1] = 1.0f;

		total++;
	}

	ROSE_assert(total <= WIDGET_SIZE_MAX);

	wtb->totvert = total;
}

static void round_box_edges(WidgetBase *wt, int align, const rcti *rect, float rad) {
	round_box_edges_ex(wt, align, rect, rad, rad - PIXELSIZE);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Shape Preset Mini API
 * \{ */

static void shape_preset_init_trias_ex(WidgetTrias *tria, const rcti *rect, float triasize, char where, const float verts[][2], const int totverts, const unsigned int tris[][3], const int tottris) {
	float sizex, sizey;
	int i1 = 0, i2 = 1;

	const float minsize = ELEM(where, 'r', 'l') ? LIB_rcti_size_y(rect) : LIB_rcti_size_x(rect);

	/* center position and size */
	float centx = ((float)rect->xmin) + 0.4f * minsize;
	float centy = ((float)rect->ymin) + 0.5f * minsize;
	tria->size = sizex = sizey = -0.5f * triasize * minsize;

	switch (where) {
		case 'r': {
			centx = ((float)rect->xmax) - 0.4f * minsize;
			sizex -= sizex;
		} break;
		case 't': {
			centx = ((float)rect->xmin) + 0.5f * minsize;
			centy = ((float)rect->ymax) - 0.5f * minsize;
			sizey = -sizey;
			i2 = 0;
			i1 = 1;
		} break;
		case 'b': {
			centx = ((float)rect->xmin) + 0.5f * minsize;
			sizex = -sizex;
			i2 = 0;
			i1 = 1;
		} break;
	}

	for (int a = 0; a < totverts; a++) {
		tria->vec[a][0] = sizex * verts[a][i1] + centx;
		tria->vec[a][1] = sizey * verts[a][i2] + centy;
	}

	tria->center[0] = centx;
	tria->center[1] = centy;
	tria->length = tottris;
	tria->index = tris;
}

static const float g_shape_preset_number_arrow_vert[3][2] = {
	{-0.352077,  0.532607},
	{-0.352077, -0.549313},
	{ 0.330000, -0.008353},
};
static const uint g_shape_preset_number_arrow_face[1][3] = {
	{0, 1, 2},
};

static void shape_preset_init_number_arrows(WidgetTrias *tria, const rcti *rect, float triasize, char where) {
	tria->type = ROUNDBOX_TRIA_ARROWS;
	shape_preset_init_trias_ex(tria, rect, triasize, where, g_shape_preset_number_arrow_vert, ARRAY_SIZE(g_shape_preset_number_arrow_vert), g_shape_preset_number_arrow_face, ARRAY_SIZE(g_shape_preset_number_arrow_face));
}

#define OY (-0.2 / 2)
#define SC (0.35 * 2)
static const float g_shape_preset_hold_action_vert[6][2] = {
	{-0.5 + SC, 1.0 + OY     },
	{ 0.5     , 1.0 + OY     },
	{ 0.5     , 0.0 + OY + SC},
};
static const uint g_shape_preset_hold_action_face[2][3] = {
	{2, 0, 1},
	{3, 5, 4},
};
#undef OY
#undef SC

static void shape_preset_init_hold_action(WidgetTrias *tria, const rcti *rect, float triasize, char where) {
	tria->type = ROUNDBOX_TRIA_HOLD_ACTION_ARROW;
	/* With the current changes to use batches for widget drawing, the code
	 * below is doing almost nothing effectively. 'where' doesn't work either,
	 * shader is currently hardcoded to work for the button triangle pointing
	 * at the lower right. The same limitation applies to other trias as well.
	 * XXX Should be addressed. */
	shape_preset_init_trias_ex(tria, rect, triasize, where, g_shape_preset_hold_action_vert, ARRAY_SIZE(g_shape_preset_hold_action_vert), g_shape_preset_hold_action_face, ARRAY_SIZE(g_shape_preset_hold_action_face));
}

static const float g_shape_preset_scroll_circle_vert[16][2] = {
	{ 0.382684,  0.923879},
	{ 0.000001,  1.000000},
	{-0.382683,  0.923880},
	{-0.707107,  0.707107},
	{-0.923879,  0.382684},
	{-1.000000,  0.000000},
	{-0.923880, -0.382684},
	{-0.707107, -0.707107},
	{-0.382683, -0.923880},
	{ 0.000000, -1.000000},
	{ 0.382684, -0.923880},
	{ 0.707107, -0.707107},
	{ 0.923880, -0.382684},
	{ 1.000000, -0.000000},
	{ 0.923880,  0.382683},
	{ 0.707107,  0.707107},
};
static const uint g_shape_preset_scroll_circle_face[14][3] = {
	{ 0,  1,  2},
	{ 2,  0,  3},
	{ 3,  0, 15},
	{ 3, 15,  4},
	{ 4, 15, 14},
	{ 4, 14,  5},
	{ 5, 14, 13},
	{ 5, 13,  6},
	{ 6, 13, 12},
	{ 6, 12,  7},
	{ 7, 12, 11},
	{ 7, 11,  8},
	{ 8, 11, 10},
	{ 8, 10,  9},
};

static void shape_preset_init_scroll_circle(WidgetTrias *tria, const rcti *rect, float triasize, char where) {
	tria->type = ROUNDBOX_TRIA_SCROLL;
	shape_preset_init_trias_ex(tria, rect, triasize, where, g_shape_preset_scroll_circle_vert, ARRAY_SIZE(g_shape_preset_scroll_circle_vert), g_shape_preset_scroll_circle_face, ARRAY_SIZE(g_shape_preset_scroll_circle_face));
}

static void widget_draw_vertex_buffer(unsigned int pos, unsigned int col, int mode, const float quads_pos[WIDGET_SIZE_MAX][2], const unsigned char quads_col[WIDGET_SIZE_MAX][4], unsigned int totvert) {
	immBegin(mode, totvert);
	for (int i = 0; i < totvert; i++) {
		if (quads_col) {
			immAttr4ubv(col, quads_col[i]);
		}
		immVertex2fv(pos, quads_pos[i]);
	}
	immEnd();
}

static const float g_shape_preset_menu_arrow_vert[6][2] = {
	{-0.33,  0.16},
	{ 0.33,  0.16},
	{    0,  0.82},
	{    0, -0.82},
	{-0.33, -0.16},
	{ 0.33, -0.16},
};
static const uint g_shape_preset_menu_arrow_face[2][3] = {
	{2, 0, 1},
	{3, 5, 4},
};

static void shape_preset_trias_from_rect_menu(WidgetTrias *tria, const rcti *rect) {
	const float width = LIB_rcti_size_x(rect);
	const float height = LIB_rcti_size_y(rect);
	if ((width / height) < 0.5f) {
		/* Too narrow to fit. */
		return;
	}
	float centx, centy, size;

	tria->type = ROUNDBOX_TRIA_MENU;

	/* Center position and size. */
	tria->center[0] = centx = rect->xmin + 0.52f * LIB_rcti_size_y(rect);
	tria->center[1] = centy = rect->ymin + 0.52f * LIB_rcti_size_y(rect);
	tria->size = size = 0.4f * height;

	if (width > height * 1.1f) {
		/* For wider buttons align tighter to the right. */
		tria->center[0] = centx = rect->xmax - 0.32f * height;
	}

	for (int a = 0; a < 6; a++) {
		tria->vec[a][0] = size * g_shape_preset_menu_arrow_vert[a][0] + centx;
		tria->vec[a][1] = size * g_shape_preset_menu_arrow_vert[a][1] + centy;
	}

	tria->length = 2;
	tria->index = g_shape_preset_menu_arrow_face;
}

static const float g_shape_preset_checkmark_vert[6][2] = {
	{-0.578579,  0.253369},
	{-0.392773,  0.412794},
	{-0.004241, -0.328551},
	{-0.003001,  0.034320},
	{ 1.055313,  0.864744},
	{ 0.866408,  1.026895},
};

static const uint g_shape_preset_checkmark_face[4][3] = {
	{3, 2, 4},
	{3, 4, 5},
	{1, 0, 3},
	{0, 2, 3},
};

static void shape_preset_trias_from_rect_checkmark(WidgetTrias *tria, const rcti *rect) {
	float centx, centy, size;

	tria->type = ROUNDBOX_TRIA_CHECK;

	/* Center position and size. */
	tria->center[0] = centx = rect->xmin + 0.5f * LIB_rcti_size_y(rect);
	tria->center[1] = centy = rect->ymin + 0.5f * LIB_rcti_size_y(rect);
	tria->size = size = 0.5f * LIB_rcti_size_y(rect);

	for (int a = 0; a < 6; a++) {
		tria->vec[a][0] = size * g_shape_preset_checkmark_vert[a][0] + centx;
		tria->vec[a][1] = size * g_shape_preset_checkmark_vert[a][1] + centy;
	}

	tria->length = 4;
	tria->index = g_shape_preset_checkmark_face;
}

static void shape_preset_trias_from_rect_dash(WidgetTrias *tria, const rcti *rect) {
	tria->type = ROUNDBOX_TRIA_DASH;

	/* Center position and size. */
	tria->center[0] = rect->xmin + 0.5f * LIB_rcti_size_y(rect);
	tria->center[1] = rect->ymin + 0.5f * LIB_rcti_size_y(rect);
	tria->size = 0.5f * LIB_rcti_size_y(rect);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Widget Base Drawing
 * \{ */

/* prepares shade colors */
static void shadecolors4(const unsigned char *color, short shadetop, short shadedown, unsigned char r_coltop[4], unsigned char r_coldown[4]) {
	r_coltop[0] = ROSE_MIN(ROSE_MAX(color[0] + shadetop, 0), 255);
	r_coltop[1] = ROSE_MIN(ROSE_MAX(color[1] + shadetop, 0), 255);
	r_coltop[2] = ROSE_MIN(ROSE_MAX(color[2] + shadetop, 0), 255);
	r_coltop[3] = color[3];

	r_coldown[0] = ROSE_MIN(ROSE_MAX(color[0] + shadedown, 0), 255);
	r_coldown[1] = ROSE_MIN(ROSE_MAX(color[1] + shadedown, 0), 255);
	r_coldown[2] = ROSE_MIN(ROSE_MAX(color[2] + shadedown, 0), 255);
	r_coldown[3] = color[3];
}

static void widget_verts_to_triangle_strip(WidgetBase *wtb, const int totvert, float triangle_strip[WIDGET_SIZE_MAX * 2 + 2][2]) {
	int a;
	for (a = 0; a < totvert; a++) {
		copy_v2_v2(triangle_strip[a * 2], wtb->outer_v[a]);
		copy_v2_v2(triangle_strip[a * 2 + 1], wtb->inner_v[a]);
	}
	copy_v2_v2(triangle_strip[a * 2], wtb->outer_v[0]);
	copy_v2_v2(triangle_strip[a * 2 + 1], wtb->inner_v[0]);
}

static void widgetbase_outline(WidgetBase *wtb, uint pos) {
	float triangle_strip[WIDGET_SIZE_MAX * 2 + 2][2]; /* + 2 because the last pair is wrapped */
	widget_verts_to_triangle_strip(wtb, wtb->totvert, triangle_strip);
	widget_draw_vertex_buffer(pos, 0, GPU_PRIM_TRI_STRIP, triangle_strip, NULL, wtb->totvert * 2 + 2);
}

static void widgetbase_set_uniform_alpha_discard(WidgetBase *wtb, const bool alpha_check, const float discard_factor) {
	if (alpha_check) {
		wtb->uniform_parameters.alpha_discard = -discard_factor;
	}
	else {
		wtb->uniform_parameters.alpha_discard = discard_factor;
	}
}

static void widgetbase_set_uniform_alpha_check(WidgetBase *wtb, const bool alpha_check) {
	const float discard_factor = fabs(wtb->uniform_parameters.alpha_discard);
	widgetbase_set_uniform_alpha_discard(wtb, alpha_check, discard_factor);
}

static void widgetbase_set_uniform_discard_factor(WidgetBase *wtb, const float discard_factor) {
	const bool alpha_check = wtb->uniform_parameters.alpha_discard < 0.0f;
	widgetbase_set_uniform_alpha_discard(wtb, alpha_check, discard_factor);
}

static void widgetbase_set_uniform_colors_ubv(WidgetBase *wtb, const unsigned char *col1, const unsigned char *col2, const unsigned char *outline, const unsigned char *emboss, const unsigned char *tria) {
	rgba_float_args_set_ch(wtb->uniform_parameters.color_inner1, col1[0], col1[1], col1[2], col1[3]);
	rgba_float_args_set_ch(wtb->uniform_parameters.color_inner2, col2[0], col2[1], col2[2], col2[3]);
	rgba_float_args_set_ch(wtb->uniform_parameters.color_outline, outline[0], outline[1], outline[2], outline[3]);
	rgba_float_args_set_ch(wtb->uniform_parameters.color_emboss, emboss[0], emboss[1], emboss[2], emboss[3]);
	rgba_float_args_set_ch(wtb->uniform_parameters.color_tria, tria[0], tria[1], tria[2], tria[3]);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Widget Base Drawing #GPUBatch Cache
 * \{ */

/* keep in sync with shader */
#define MAX_WIDGET_BASE_BATCH 6
#define MAX_WIDGET_PARAMETERS 12

static struct {
	uiWidgetBaseParameters params[MAX_WIDGET_BASE_BATCH];
	int count;
	bool enabled;
} GWidgetBaseBatch = {{{{0}}}};

#include <stdio.h>

void widgetbase_draw_cache_flush(void) {
	const float checker_params[3] = {UI_ALPHA_CHECKER_DARK / 255.0f, UI_ALPHA_CHECKER_LIGHT / 255.0f, 8.0f};

	if (GWidgetBaseBatch.count == 0) {
		return;
	}

	GPUBatch *batch = ui_batch_roundbox_widget_get();
	if (GWidgetBaseBatch.count == 1) {
		/* draw single */
		GPU_batch_program_set_builtin(batch, GPU_SHADER_2D_WIDGET_BASE);
		GPU_batch_uniform_4fv_array(batch, "parameters", MAX_WIDGET_PARAMETERS, (const float (*)[4])GWidgetBaseBatch.params);
		GPU_batch_uniform_3fv(batch, "checkerColorAndSize", checker_params);
		GPU_batch_draw(batch);
	}
	else {
		GPU_batch_program_set_builtin(batch, GPU_SHADER_2D_WIDGET_BASE_INST);
		GPU_batch_uniform_4fv_array(batch, "parameters", MAX_WIDGET_PARAMETERS * MAX_WIDGET_BASE_BATCH, (float (*)[4])GWidgetBaseBatch.params);
		GPU_batch_uniform_3fv(batch, "checkerColorAndSize", checker_params);
		GPU_batch_draw_instance_range(batch, 0, GWidgetBaseBatch.count);
	}
	GWidgetBaseBatch.count = 0;
}

void widgetbase_draw_cache_begin() {
	ROSE_assert(GWidgetBaseBatch.enabled == false);
	GWidgetBaseBatch.enabled = true;
}

void widgetbase_draw_cache_end() {
	ROSE_assert(GWidgetBaseBatch.enabled == true);
	GWidgetBaseBatch.enabled = false;

	GPU_blend(GPU_BLEND_ALPHA);
	widgetbase_draw_cache_flush();
	GPU_blend(GPU_BLEND_NONE);
}

static void draw_widgetbase_batch(WidgetBase *wtb) {
	wtb->uniform_parameters.tria_type = wtb->tria1.type;
	wtb->uniform_parameters.tria1_size = wtb->tria1.size;
	wtb->uniform_parameters.tria2_size = wtb->tria2.size;
	copy_v2_v2(wtb->uniform_parameters.tria1_center, wtb->tria1.center);
	copy_v2_v2(wtb->uniform_parameters.tria2_center, wtb->tria2.center);

	if (GWidgetBaseBatch.enabled) {
		GWidgetBaseBatch.params[GWidgetBaseBatch.count] = wtb->uniform_parameters;
		GWidgetBaseBatch.count++;

		if (GWidgetBaseBatch.count == MAX_WIDGET_BASE_BATCH) {
			widgetbase_draw_cache_flush();
		}
	}
	else {
		const float checker_params[3] = {UI_ALPHA_CHECKER_DARK / 255.0f, UI_ALPHA_CHECKER_LIGHT / 255.0f, 8.0f};
		/* draw single */
		GPUBatch *batch = ui_batch_roundbox_widget_get();
		GPU_batch_program_set_builtin(batch, GPU_SHADER_2D_WIDGET_BASE);
		GPU_batch_uniform_4fv_array(batch, "parameters", MAX_WIDGET_PARAMETERS, (float (*)[4]) & wtb->uniform_parameters);
		GPU_batch_uniform_3fv(batch, "checkerColorAndSize", checker_params);
		GPU_batch_draw(batch);
	}
}

static void widgetbase_draw(WidgetBase *wtb, const uiWidgetColors *wcol) {
	unsigned char inner_col1[4] = {0};
	unsigned char inner_col2[4] = {0};
	unsigned char emboss_col[4] = {0};
	unsigned char outline_col[4] = {0};
	unsigned char tria_col[4] = {0};

	/* backdrop non AA */
	if (wtb->draw_inner) {
		if (wcol->shaded == 0) {
			/* simple fill */
			inner_col1[0] = inner_col2[0] = wcol->inner[0];
			inner_col1[1] = inner_col2[1] = wcol->inner[1];
			inner_col1[2] = inner_col2[2] = wcol->inner[2];
			inner_col1[3] = inner_col2[3] = wcol->inner[3];
		}
		else {
			/* gradient fill */
			shadecolors4(wcol->inner, wcol->shadetop, wcol->shadedown, inner_col1, inner_col2);
		}
	}

	if (wtb->draw_outline) {
		outline_col[0] = wcol->outline[0];
		outline_col[1] = wcol->outline[1];
		outline_col[2] = wcol->outline[2];
		outline_col[3] = wcol->outline[3];
	}

	/* Draw emboss only if the outline is not fully transparent, it looks like a gap otherwise. */
	if (wtb->draw_emboss && wcol->outline[3] != 0.0f) {
		UI_GetThemeColor4ubv(TH_WIDGET_EMBOSS, emboss_col);
	}

	if (wtb->tria1.type != ROUNDBOX_TRIA_NONE) {
		tria_col[0] = wcol->item[0];
		tria_col[1] = wcol->item[1];
		tria_col[2] = wcol->item[2];
		tria_col[3] = wcol->item[3];
	}

	/* Draw everything in one draw-call. */
	if (inner_col1[3] || inner_col2[3] || outline_col[3] || emboss_col[3] || tria_col[3]) {
		widgetbase_set_uniform_colors_ubv(wtb, inner_col1, inner_col2, outline_col, emboss_col, tria_col);

		GPU_blend(GPU_BLEND_ALPHA);
		draw_widgetbase_batch(wtb);
		GPU_blend(GPU_BLEND_NONE);
	}
}

/* widgetbase_draw variation for drawing colors, with full float color for wide gamut. */
static void widgetbase_draw_color(WidgetBase *wtb, const uiWidgetColors *wcol, float color[4], bool show_alpha_checkers) {
	const unsigned char unused_col[4] = {0};
	unsigned char emboss_col[4] = {0};
	unsigned char outline_col[4] = {0};

	if (wtb->draw_outline) {
		outline_col[0] = wcol->outline[0];
		outline_col[1] = wcol->outline[1];
		outline_col[2] = wcol->outline[2];
		outline_col[3] = wcol->outline[3];

		/* Emboss shadow if enabled, and inner and outline colors are not fully transparent. */
		if ((wtb->draw_emboss) && (wcol->inner[3] != 0.0f || wcol->outline[3] != 0.0f)) {
			UI_GetThemeColor4ubv(TH_WIDGET_EMBOSS, emboss_col);
		}
	}

	/* Draw everything in one draw-call. */
	widgetbase_set_uniform_alpha_check(wtb, show_alpha_checkers);
	widgetbase_set_uniform_colors_ubv(wtb, unused_col, unused_col, outline_col, emboss_col, unused_col);
	copy_v4_v4(wtb->uniform_parameters.color_inner1, color);
	copy_v4_v4(wtb->uniform_parameters.color_inner2, color);

	GPU_blend(GPU_BLEND_ALPHA);
	draw_widgetbase_batch(wtb);
	GPU_blend(GPU_BLEND_NONE);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Text/Icon Drawing
 * \{ */

#define UI_TEXT_CLIP_MARGIN (0.25f * WIDGET_UNIT / but->block->aspect)
#define PREVIEW_PAD (0.15f * UI_UNIT_X)

static float widget_alpha_factor(const uiWidgetStateInfo *state) {
	if (state->flag & (UI_INACTIVE | UI_DISABLED)) {
		if (state->flag & UI_SEARCH_FILTER_NO_MATCH) {
			return 0.25f;
		}
		return 0.5f;
	}

	if (state->flag & UI_SEARCH_FILTER_NO_MATCH) {
		return 0.5f;
	}

	return 1.0f;
}

static void widget_draw_icon_centered(const int icon, const float aspect, const float alpha, const rcti *rect, const unsigned char mono[4]) {
	if (icon == ICON_NONE) {
		return;
	}

	const float size = ICON_DEFAULT_HEIGHT / aspect;

	if (size > 0) {
		const int x = LIB_rcti_cent_x(rect) - size / 2;
		const int y = LIB_rcti_cent_y(rect) - size / 2;
		const Theme *theme = UI_GetTheme();
		const float desaturate = 1.0f - theme->tui.icon_saturation;
		unsigned char color[4] = {mono[0], mono[1], mono[2], mono[3]};
		
		UI_draw_icon_ex(x, y, icon, aspect, alpha, desaturate, color, false, false);
	}
}

/**
 * \param aspect: The inverse zoom factor (typically #Block.aspect), with DPI applied (i.e. not
 * multiplied by #UI_INV_SCALE_FAC).
 * \param mono_color: Only for drawing monochrome icons.
 */
static void widget_draw_preview_icon(int icon, float alpha, float aspect, const bool add_padding, const rcti *rect, const unsigned char mono[4]) {
	if (icon == ICON_NONE) {
		return;
	}

	if (icon < NUM_ICONS) {
		widget_draw_icon_centered(icon, aspect, alpha, rect, mono);
		return;
	}

	const int w = LIB_rcti_size_x(rect);
	const int h = LIB_rcti_size_y(rect);
	const int size = ROSE_MIN(w, h) - (add_padding ? (PREVIEW_PAD * 2) : 0);

	if (size > 0) {
		const int x = rect->xmin + w / 2 - size / 2;
		const int y = rect->ymin + h / 2 - size / 2;

		icon_draw_preview(x, y, icon, 1.0f, alpha, size);
	}
}

static int ui_but_draw_menu_icon(const uiBut *but) {
	return (but->flag & UI_ICON_SUBMENU) && (but->emboss == UI_EMBOSS_PULLDOWN);
}

static void widget_draw_icon(const uiBut *but, int icon, float alpha, const rcti *rect, const unsigned char mono_color[4]) {
	if (but->flag & UI_ICON_PREVIEW) {
		GPU_blend(GPU_BLEND_ALPHA);
		widget_draw_preview_icon(icon, alpha, but->block->aspect, !(but->draw & UI_BUT_PREVIEW_NO_PADDING), rect, mono_color);
		GPU_blend(GPU_BLEND_NONE);
		return;
	}

	/* this icon doesn't need draw... */
	if (icon == ICON_BLANK1 && (but->flag & UI_ICON_SUBMENU) == 0) {
		return;
	}

	const float aspect = but->block->aspect;
	const float height = ICON_DEFAULT_HEIGHT / aspect;

	/* Dim the icon as its space is reduced to zero. */
	if (height > (rect->xmax - rect->xmin)) {
		alpha *= ROSE_MAX((float)(rect->xmax - rect->xmin) / height, 0.0f);
	}

	GPU_blend(GPU_BLEND_ALPHA);

	if (icon && icon != ICON_BLANK1) {
		const float ofs = 1.0f / aspect;
		float xs, ys;

		if (but->draw & UI_BUT_ICON_LEFT) {
			if (but->emboss == UI_EMBOSS_NONE || but->type == UI_BTYPE_LABEL) {
				xs = rect->xmin + 2.0f * ofs;
			}
			else {
				xs = rect->xmin + 4.0f * ofs;
			}
		}
		else {
			xs = (rect->xmin + rect->xmax - height) / 2.0f;
		}
		ys = (rect->ymin + rect->ymax - height) / 2.0f;

		/* force positions to integers, for zoom levels near 1. draws icons crisp. */
		if (aspect > 0.95f && aspect < 1.05f) {
			xs = roundf(xs);
			ys = roundf(ys);
		}

		/* Get theme color. */
		unsigned char color[4] = {mono_color[0], mono_color[1], mono_color[2], mono_color[3]};

		if (but->flag & (UI_HOVER | UI_SELECT | UI_SELECT_DRAW)) {
			UI_draw_icon_ex(xs, ys, icon, aspect, alpha, 0.0f, color, 0.0f, false);
		}
		else if (!((but->icon != ICON_NONE) && ui_but_is_tool(but))) {
			UI_draw_icon_ex(xs, ys, icon, aspect, alpha, 0.0f, color, 0.0f, false);
		}
		else {
			UI_draw_icon_ex(xs, ys, icon, aspect, alpha, 1.0f, color, 0.0f, false);
		}
	}

	GPU_blend(GPU_BLEND_NONE);
}

static void widget_draw_submenu_tria(const uiBut *but, const rcti *rect, const uiWidgetColors *wcol) {
	const float aspect = 1.0f; // but->block->aspect;
	const int tria_height = (int)(ICON_DEFAULT_HEIGHT / aspect);
	const int tria_width = (int)(ICON_DEFAULT_WIDTH / aspect) - 2 * PIXELSIZE;
	const int xs = rect->xmax - tria_width;
	const int ys = (rect->ymin + rect->ymax - tria_height) / 2.0f;

	float col[4];
	rgba_uchar_to_float(col, wcol->text);
	col[3] *= 0.8f;

	rctf tria_rect;
	LIB_rctf_init(&tria_rect, xs, xs + tria_width, ys, ys + tria_height);
	LIB_rctf_scale(&tria_rect, 0.4f);

	GPU_blend(GPU_BLEND_ALPHA);
	widgetbase_draw_cache_flush();
	GPU_blend(GPU_BLEND_NONE);
	draw_anti_tria_rect(&tria_rect, 'h', col);
}

static void ui_text_clip_give_prev_off(uiBut *but, const char *str) {
	const char *prev_utf8 = LIB_str_find_prev_char_utf8(str + but->offset, str);
	const int bytes = str + but->offset - prev_utf8;
	but->offset -= bytes;
}

static void ui_text_clip_give_next_off(uiBut *but, const char *str, const char *str_end) {
	const char *next_utf8 = LIB_str_find_next_char_utf8(str + but->offset, str_end);
	const int bytes = next_utf8 - (str + but->offset);
	but->offset += bytes;
}

/**
 * Helper.
 * This func assumes things like kerning handling have already been handled!
 * Return the length of modified (right-clipped + ellipsis) string.
 */
static void ui_text_clip_right_ex(const uiFontStyle *fs, char *str, const size_t max_len, const float okwidth, const char *sep, const int sep_len, const float sep_strwidth, size_t *r_final_len) {
	ROSE_assert(str[0]);

	/* How many BYTES (not characters) of this UTF8 string can fit, along with appended ellipsis. */
	int l_end = RFT_width_to_strlen(fs->fontid, str, max_len, okwidth - sep_strwidth, NULL);
	if (l_end > 0) {
		/* At least one character, so clip and add the ellipsis. */
		memcpy(str + l_end, sep, sep_len + 1); /* +1 for trailing '\0'. */
		if (r_final_len) {
			*r_final_len = ((size_t)l_end) + sep_len;
		}
	}
	else {
		/* Otherwise fit as much as we can without adding an ellipsis. */
		l_end = RFT_width_to_strlen(fs->fontid, str, max_len, okwidth, NULL);
		str[l_end] = '\0';
		if (r_final_len) {
			*r_final_len = ((size_t)l_end);
		}
	}
}

float text_clip_middle_ex(const uiFontStyle *fs, char *str, float okwidth, const float minwidth, const size_t max_len, const char rpart_sep, const bool clip_right_if_tight) {
	ROSE_assert(str[0]);

	UI_fontstyle_set(fs);

	/* need to set this first */
	float strwidth = RFT_width(fs->fontid, str, max_len);

	if ((okwidth > 0.0f) && (strwidth > okwidth)) {
		const char sep[] = ROSE_STR_UTF8_HORIZONTAL_ELLIPSIS;
		const int sep_len = sizeof(sep) - 1;
		const float sep_strwidth = RFT_width(fs->fontid, sep, sep_len + 1);

		char *rpart = NULL, rpart_buf[UI_MAX_DRAW_STR];
		float rpart_width = 0.0f;
		size_t rpart_len = 0;
		size_t final_lpart_len;

		if (rpart_sep) {
			rpart = strrchr(str, rpart_sep);

			if (rpart) {
				rpart_len = strlen(rpart);
				rpart_width = RFT_width(fs->fontid, rpart, rpart_len);
				okwidth -= rpart_width;
				strwidth -= rpart_width;

				if (okwidth < 0.0f) {
					/* Not enough place for actual label, just display protected right part.
					 * Here just for safety, should never happen in real life! */
					memmove(str, rpart, rpart_len + 1);
					rpart = NULL;
					okwidth += rpart_width;
					strwidth = rpart_width;
				}
			}
		}

		const float parts_strwidth = (okwidth - sep_strwidth) / 2.0f;

		if (rpart) {
			LIB_strcpy(rpart_buf, sizeof(rpart_buf), rpart);
			*rpart = '\0';
			rpart = rpart_buf;
		}

		const size_t l_end = RFT_width_to_strlen(fs->fontid, str, max_len, parts_strwidth, NULL);
		if (clip_right_if_tight && (l_end < 10 || ROSE_MIN(parts_strwidth, strwidth - okwidth) < minwidth)) {
			/* If we really have no place, or we would clip a very small piece of string in the middle,
			 * only show start of string.
			 */
			ui_text_clip_right_ex(fs, str, max_len, okwidth, sep, sep_len, sep_strwidth, &final_lpart_len);
		}
		else {
			size_t r_offset, r_len;

			r_offset = RFT_width_to_rstrlen(fs->fontid, str, max_len, parts_strwidth, NULL);
			r_len = strlen(str + r_offset) + 1; /* +1 for the trailing '\0'. */

			if (l_end + sep_len + r_len + rpart_len > max_len) {
				/* Corner case, the str already takes all available mem,
				 * and the ellipsis chars would actually add more chars.
				 * Better to just trim one or two letters to the right in this case...
				 * NOTE: with a single-char ellipsis, this should never happen! But better be safe
				 * here...
				 */
				ui_text_clip_right_ex(fs, str, max_len, okwidth, sep, sep_len, sep_strwidth, &final_lpart_len);
			}
			else {
				memmove(str + l_end + sep_len, str + r_offset, r_len);
				memcpy(str + l_end, sep, sep_len);
				/* -1 to remove trailing '\0'! */
				final_lpart_len = ((size_t)l_end + sep_len + r_len - 1);
			}
		}

		if (rpart) {
			/* Add back preserved right part to our shorten str. */
			memcpy(str + final_lpart_len, rpart, rpart_len + 1); /* +1 for trailing '\0'. */
			okwidth += rpart_width;
		}

		strwidth = RFT_width(fs->fontid, str, max_len);
	}

	/* The following assert is meant to catch code changes that break this function's result, but
	 * some wriggle room is fine and needed. Just a couple pixels for large sizes and with some
	 * settings like "Full" hinting which can move features both left and right a pixel. We could
	 * probably reduce this to one pixel if we consolidate text output with length measuring. But
	 * our text string lengths include the last character's right-side bearing anyway, so a string
	 * can be longer by that amount and still fit visibly in the required space. */
	ROSE_assert((strwidth <= (okwidth + 2)) || (okwidth <= 0.0f) || (LIB_str_utf8_invalid_byte(str, max_len) != -1));
	UNUSED_VARS_NDEBUG(okwidth);

	return strwidth;
}

/**
 * Wrapper around text_clip_middle_ex.
 */
static void ui_text_clip_middle(const uiFontStyle *fs, uiBut *but, const rcti *rect) {
	/* No margin for labels! */
	const int border = ELEM(but->type, UI_BTYPE_TEXT, UI_BTYPE_MENU) ? 0 : UI_TEXT_CLIP_MARGIN + 0.5f;
	const float okwidth = ROSE_MAX(LIB_rcti_size_x(rect) - border, 0);
	const float minwidth = 16.0f / 2.0f;

	but->offset = 0;
	char new_drawstr[UI_MAX_DRAW_STR];
	LIB_strcpy(new_drawstr, sizeof(new_drawstr), but->drawstr);
	const size_t max_len = sizeof(new_drawstr);
	but->strwidth = text_clip_middle_ex(fs, new_drawstr, okwidth, minwidth, max_len, '\0', true);
	LIB_strcpy(but->drawstr, ARRAY_SIZE(but->drawstr), new_drawstr);
}

/**
 * Like #ui_text_clip_middle(), but protect/preserve at all cost
 * the right part of the string after sep.
 * Useful for strings with shortcuts
 * (like 'AVeryLongFooBarLabelForMenuEntry|Ctrl O' -> 'AVeryLong...MenuEntry|Ctrl O').
 */
static void ui_text_clip_middle_protect_right(const uiFontStyle *fs, uiBut *but, const rcti *rect, const char rsep) {
	/* No margin for labels! */
	const int border = ELEM(but->type, UI_BTYPE_TEXT, UI_BTYPE_MENU) ? 0 : UI_TEXT_CLIP_MARGIN + 0.5f;
	const float okwidth = ROSE_MAX(LIB_rcti_size_x(rect) - border, 0);
	const float minwidth = 16.0f / 2.0f;

	but->offset = 0;
	char new_drawstr[UI_MAX_DRAW_STR];
	LIB_strcpy(new_drawstr, sizeof(new_drawstr), but->drawstr);
	const size_t max_len = sizeof(new_drawstr);
	but->strwidth = text_clip_middle_ex(fs, new_drawstr, okwidth, minwidth, max_len, rsep, true);
	LIB_strcpy(but->drawstr, ARRAY_SIZE(but->drawstr), new_drawstr);
}

/**
 * Cut off the text, taking into account the cursor location (text display while editing).
 */
static void ui_text_clip_cursor(const uiFontStyle *fs, uiBut *but, const rcti *rect) {
	const int border = UI_TEXT_CLIP_MARGIN + 0.5f;
	const int okwidth = ROSE_MAX(LIB_rcti_size_x(rect) - border, 0);

	ROSE_assert(but->editstr && but->position >= 0);

	UI_fontstyle_set(fs);

	/* define ofs dynamically */
	but->offset = ROSE_MIN(but->offset, but->position);

	if (RFT_width(fs->fontid, but->editstr, INT_MAX) <= okwidth) {
		but->offset = 0;
	}

	but->strwidth = RFT_width(fs->fontid, but->editstr + but->offset, INT_MAX);

	if (but->strwidth > okwidth) {
		const int editstr_len = strlen(but->editstr);
		int len = editstr_len;

		while (but->strwidth > okwidth) {
			float width;

			/* string position of cursor */
			width = RFT_width(fs->fontid, but->editstr + but->offset, (but->position - but->offset));

			/* if cursor is at 20 pixels of right side button we clip left */
			if (width > okwidth - 20) {
				ui_text_clip_give_next_off(but, but->editstr, but->editstr + editstr_len);
			}
			else {
				/* shift string to the left */
				if (width < 20 && but->offset > 0) {
					ui_text_clip_give_prev_off(but, but->editstr);
				}
				len -= LIB_str_utf8_size_safe(LIB_str_find_prev_char_utf8(but->editstr + len, but->editstr));
			}

			but->strwidth = RFT_width(fs->fontid, but->editstr + but->offset, len - but->offset);

			if (but->strwidth < 10) {
				break;
			}
		}
	}
}

/**
 * Cut off the end of text to fit into the width of \a rect.
 *
 * \note deals with ': ' especially for number buttons
 */
static void ui_text_clip_right_label(const uiFontStyle *fs, uiBut *but, const rcti *rect) {
	const int border = UI_TEXT_CLIP_MARGIN + 1;
	const int okwidth = ROSE_MAX(LIB_rcti_size_x(rect) - border, 0);

	int drawstr_len = LIB_strlen(but->drawstr);
	char new_drawstr[UI_MAX_DRAW_STR];
	LIB_strcpy(new_drawstr, sizeof(new_drawstr), but->drawstr);

	const char *cpend = new_drawstr + drawstr_len;

	UI_fontstyle_set(fs);

	but->strwidth = RFT_width(fs->fontid, new_drawstr, drawstr_len);

	/* The string already fits, so do nothing. */
	if (but->strwidth <= okwidth) {
		return;
	}

	const char sep[] = ROSE_STR_UTF8_HORIZONTAL_ELLIPSIS;
	const int sep_len = sizeof(sep) - 1;
	const float sep_strwidth = RFT_width(fs->fontid, sep, sep_len + 1);

	/* Assume the string will have an ellipsis for initial tests. */
	but->strwidth += sep_strwidth;

	but->offset = 0;

	/* First shorten number-buttons eg,
	 *   Translucency: 0.000
	 * becomes
	 *   Trans: 0.000
	 */

	/* find the space after ':' separator */
	char *cpoin = strrchr(new_drawstr, ':');

	if (cpoin && (cpoin < cpend - 2)) {
		char *cp2 = cpoin;

		/* chop off the leading text, starting from the right */
		while (but->strwidth > okwidth && cp2 > new_drawstr) {
			const char *prev_utf8 = LIB_str_find_prev_char_utf8(cp2, new_drawstr);
			const int bytes = cp2 - prev_utf8;

			/* shift the text after and including cp2 back by 1 char,
			 * +1 to include null terminator */
			memmove(cp2 - bytes, cp2, drawstr_len + 1);
			cp2 -= bytes;

			drawstr_len -= bytes;

			but->strwidth = RFT_width(fs->fontid, new_drawstr + but->offset, sizeof(new_drawstr) - but->offset) + sep_strwidth;
			if (but->strwidth < sep_strwidth) {
				break;
			}
		}

		/* after the leading text is gone, chop off the : and following space, with ofs */
		while ((but->strwidth > okwidth) && (but->offset < 2)) {
			ui_text_clip_give_next_off(but, new_drawstr, new_drawstr + drawstr_len);
			but->strwidth = RFT_width(fs->fontid, new_drawstr + but->offset, sizeof(new_drawstr) - but->offset);
			if (but->strwidth < 10) {
				break;
			}
		}
	}

	/* Now just remove trailing chars */
	/* once the label's gone, chop off the least significant digits */
	if (but->strwidth > okwidth) {
		float strwidth;
		drawstr_len = RFT_width_to_strlen(fs->fontid, new_drawstr + but->offset, drawstr_len - but->offset, okwidth, &strwidth) + but->offset;
		but->strwidth = strwidth;
		new_drawstr[drawstr_len] = 0;
	}

	cpoin = strrchr(new_drawstr, ':');
	if (cpoin && (cpoin - new_drawstr > 0) && (drawstr_len < (sizeof(new_drawstr) - sep_len))) {
		/* We shortened the string and still have a colon, so insert ellipsis. */
		memmove(cpoin + sep_len, cpoin, cpend - cpoin);
		memcpy(cpoin, sep, sep_len);
		but->strwidth = RFT_width(fs->fontid, new_drawstr + but->offset, sizeof(new_drawstr) - but->offset);
	}

	LIB_strcpy(but->drawstr, ARRAY_SIZE(but->drawstr), new_drawstr);
}

static void widget_draw_text(const uiFontStyle *fs, const uiWidgetColors *wcol, uiBut *but, rcti *rect) {
	int drawstr_left_len = UI_MAX_DRAW_STR;
	const char *drawstr = but->drawstr;
	const char *drawstr_right = NULL;
	bool use_right_only = false;
	const char *indeterminate_str = ROSE_STR_UTF8_EM_DASH;

	UI_fontstyle_set(fs);

	int font_align = UI_STYLE_TEXT_CENTER;
	if (but->editstr || (but->draw & UI_BUT_TEXT_LEFT)) {
		font_align = UI_STYLE_TEXT_LEFT;
	}
	else if (but->draw & UI_BUT_TEXT_RIGHT) {
		font_align = UI_STYLE_TEXT_RIGHT;
	}
	else {
		font_align = UI_STYLE_TEXT_CENTER;
	}

	if (but->editstr) {
		/* The maximum length isn't used in this case,
		 * we rely on string being null terminated. */
		drawstr_left_len = INT_MAX;
		drawstr = but->editstr;
	}

	/* If not editing and indeterminate, show dash. */
	if (but->draw & UI_BUT_INDETERMINATE && !but->editstr && ELEM(but->type, UI_BTYPE_MENU, UI_BTYPE_TEXT, UI_BTYPE_NUM)) {
		drawstr = indeterminate_str;
		drawstr_left_len = strlen(drawstr);
		font_align = UI_STYLE_TEXT_CENTER;
	}

	/* text button selection, cursor, composite underline */
	if (but->editstr && but->position != -1) {
		int but_pos_ofs;

		/* text button selection */
		if ((but->selection_end - but->selection_start) != 0 && drawstr[0] != 0) {
			/* We are drawing on top of widget bases. Flush cache. */
			GPU_blend(GPU_BLEND_ALPHA);
			widgetbase_draw_cache_flush();
			uint pos = GPU_vertformat_add(immVertexFormat(), "pos", GPU_COMP_F32, 2, GPU_FETCH_FLOAT);
			immBindBuiltinProgram(GPU_SHADER_3D_UNIFORM_COLOR);
			immUniformColor4ubv(wcol->item);
			ListBase boxes = RFT_str_selection_boxes(fs->fontid, drawstr + but->offset, strlen(drawstr + but->offset), (but->selection_start >= but->offset) ? but->selection_start - but->offset : 0, but->selection_end - ROSE_MAX(but->offset, but->selection_start));
			LISTBASE_FOREACH (BoundsRFT *, bounds, &boxes) {
				immRectf(pos, rect->xmin + bounds->min, rect->ymin + PIXELSIZE, ROSE_MIN(rect->xmin + bounds->max, rect->xmax - 2), rect->ymax - PIXELSIZE);
			}
			LIB_freelistN(&boxes);
			immUnbindProgram();
			GPU_blend(GPU_BLEND_NONE);
		}

		/* Text cursor position. */
		but_pos_ofs = but->position;

		/* Draw text cursor (caret). */
		if (but->position >= but->offset) {
			int t = RFT_str_offset_to_cursor(fs->fontid, drawstr + but->offset, UI_MAX_DRAW_STR, but_pos_ofs - but->offset, ROSE_MAX(1, PIXELSIZE * 2));

			/* We are drawing on top of widget bases. Flush cache. */
			GPU_blend(GPU_BLEND_ALPHA);
			widgetbase_draw_cache_flush();
			GPU_blend(GPU_BLEND_NONE);

			uint pos = GPU_vertformat_add(immVertexFormat(), "pos", GPU_COMP_F32, 2, GPU_FETCH_FLOAT);
			immBindBuiltinProgram(GPU_SHADER_3D_UNIFORM_COLOR);
			immUniformThemeColor(TH_WIDGET_TEXT_CURSOR);

			/* draw cursor */
			immRectf(pos, rect->xmin + t, rect->ymin + PIXELSIZE, rect->xmin + t + 2.0f * PIXELSIZE, rect->ymax - PIXELSIZE);

			immUnbindProgram();
		}
	}

	bool use_drawstr_right_as_hint = false;

	/* cut string in 2 parts - only for menu entries */
	if (but->flag & UI_HAS_SEP_CHAR && (but->editstr == NULL)) {
		drawstr_right = strrchr(drawstr, UI_SEP_CHAR);
		if (drawstr_right) {
			use_drawstr_right_as_hint = true;
			drawstr_left_len = (drawstr_right - drawstr);
			drawstr_right++;
		}
	}

	if (!use_right_only) {
		/* for underline drawing */
		int font_xofs, font_yofs;

		int drawlen = (drawstr_left_len == INT_MAX) ? LIB_strlen(drawstr + but->offset) : (drawstr_left_len - but->offset);

		if (drawlen > 0) {
			FontStyleDrawParams params;
			memset(&params, 0, sizeof(params));
			params.align = font_align;
			UI_draw_font_ex(fs, rect, drawstr + but->offset, drawlen, wcol->text, &params, &font_xofs, &font_yofs);

			if (but->menu_key != '\0') {
				const char *drawstr_ofs = drawstr + but->offset;
				int ul_index = -1;

				{
					/* Find upper case, fall back to lower case. */
					const char *drawstr_end = drawstr_ofs + drawlen;
					const char keys[] = {(char)(but->menu_key - 32), but->menu_key};
					for (int i = 0; i < ARRAY_SIZE(keys); i++) {
						const char *drawstr_menu = strchr(drawstr_ofs, keys[i]);
						if (drawstr_menu != NULL && drawstr_menu < drawstr_end) {
							ul_index = (int)(drawstr_menu - drawstr_ofs);
							break;
						}
					}
				}

				if (ul_index != -1) {
					rcti bounds;
					if (RFT_str_offset_to_glyph_bounds(fs->fontid, drawstr_ofs, ul_index, &bounds) && !LIB_rcti_is_empty(&bounds)) {
						int ul_width = round_fl_to_int(RFT_width(fs->fontid, "_", 2));
						int pos_x = rect->xmin + font_xofs + bounds.xmin + (bounds.xmax - bounds.xmin - ul_width) / 2;
						int pos_y = rect->ymin + font_yofs + bounds.ymin - PIXELSIZE;
						/* Use text output because direct drawing doesn't always work. See #89246. */
						RFT_position(fs->fontid, pos_x, pos_y, 0.0f);
						RFT_color4ubv(fs->fontid, wcol->text);
						RFT_draw(fs->fontid, "_", 2);
					}
				}
			}
		}
	}

	/* Show placeholder text if the input is empty and not being edited. */
	if (!drawstr[0] && !but->editstr && ELEM(but->type, UI_BTYPE_TEXT)) {
		const char *placeholder = UI_but_placeholder_get(but);
		if (placeholder && placeholder[0]) {
			
			FontStyleDrawParams params;
			memset(&params, 0, sizeof(params));
			params.align = font_align;

			uiFontStyle style;
			memcpy(&style, fs, sizeof(uiFontStyle));
			style.shadow = 0;
			
			unsigned char col[4];
			copy_v4_v4_uchar(col, wcol->text);
			col[3] *= 0.33f;
			UI_draw_font_ex(&style, rect, placeholder, strlen(placeholder), col, &params, NULL, NULL);
		}
	}

	/* part text right aligned */
	if (drawstr_right) {
		unsigned char col[4];
		copy_v4_v4_uchar(col, wcol->text);
		if (use_drawstr_right_as_hint) {
			col[3] *= 0.5f;
		}

		rect->xmax -= UI_TEXT_CLIP_MARGIN;
		FontStyleDrawParams params;
		memset(&params, 0, sizeof(params));
		params.align = UI_STYLE_TEXT_RIGHT;
		UI_draw_font_ex(fs, rect, drawstr_right, UI_MAX_DRAW_STR, col, &params, NULL, NULL);
	}
}

static void widget_draw_extra_icons(const uiWidgetColors *wcol, uiBut *but, rcti *rect, float alpha) {
	/* No-op */
}

static void widget_draw_text_icon(const uiFontStyle *fstyle, const uiWidgetColors *wcol, uiBut *but, rcti *rect) {
	const bool show_menu_icon = ui_but_draw_menu_icon(but);
	const float alpha = ((float)wcol->text[3]) / 255.0f;
	bool no_text_padding = but->draw & UI_BUT_TEXT_NO_PADDING;

	const unsigned char *icon_color = wcol->text;

	if ((but->flag & UI_ICON_PREVIEW) != 0 && ui_block_is_menu(but->block)) {
		int icon_size = LIB_rcti_size_y(rect);
		int text_size = 0;

		if (icon_size > LIB_rcti_size_x(rect)) {
			text_size = UI_UNIT_Y;
			icon_size -= text_size;
		}

		rect->ymin += text_size;
		GPU_blend(GPU_BLEND_ALPHA);
		widget_draw_preview_icon(but->icon, alpha, but->block->aspect, !(but->draw & UI_BUT_PREVIEW_NO_PADDING), rect, icon_color);
		GPU_blend(GPU_BLEND_NONE);

		rect->ymin -= text_size;
		rect->ymax -= icon_size;

		rect->ymin += UI_UNIT_Y / 2;
	}
	else if (but->flag & UI_HAS_ICON || show_menu_icon) {
		const bool is_tool = ((but->icon != ICON_NONE) && ui_but_is_tool(but));

		const int icon_size_init = is_tool ? ICON_DEFAULT_HEIGHT : ICON_DEFAULT_HEIGHT;
		const float icon_size = icon_size_init / (but->block->aspect);
		const float icon_padding = 2.0f;

		if (is_tool) {
			/* pass (even if its a menu toolbar) */
		}
		/* Menu items, but only if they are not icon-only (rare). */
		else if (ui_block_is_menu(but->block) && but->drawstr[0]) {
			rect->xmin += 0.2f * WIDGET_UNIT;
		}

		widget_draw_icon(but, but->icon, alpha, rect, icon_color);

		if (show_menu_icon) {
			ROSE_assert(but->block->hints & UI_BLOCK_CONTAINS_SUBMENU_HINT);
			widget_draw_submenu_tria(but, rect, wcol);
		}

		rect->xmin += round_fl_to_int(icon_size + icon_padding);
	}

	if (!no_text_padding) {
		const int text_padding = round_fl_to_int((UI_TEXT_MARGIN_X * WIDGET_UNIT) / but->block->aspect);
		if (but->editstr) {
			rect->xmin += text_padding;
		}
		else if (but->draw & UI_BUT_TEXT_LEFT) {
			rect->xmin += text_padding;
		}
		else if (but->draw & UI_BUT_TEXT_RIGHT) {
			rect->xmax -= text_padding;
		}
	}
	else {
		/* In case a separate text label and some other button are placed under each other,
		 * and the outline of the button does not contrast with the background.
		 * Add an offset (thickness of the outline) so that the text does not stick out visually. */
		if (but->draw & UI_BUT_TEXT_LEFT) {
			rect->xmin += PIXELSIZE;
		}
		else if (but->draw & UI_BUT_TEXT_RIGHT) {
			rect->xmax -= PIXELSIZE;
		}
	}

	/* Menu contains sub-menu items with triangle icon on their right. Shortcut
	 * strings should be drawn with some padding to the right then. */
	if (ui_block_is_menu(but->block) && (but->block->hints & UI_BLOCK_CONTAINS_SUBMENU_HINT)) {
		rect->xmax -= WIDGET_UNIT;
	}

	widget_draw_extra_icons(wcol, but, rect, alpha);

	/* clip but->drawstr to fit in available space */
	if (but->editstr && but->position >= 0) {
		ui_text_clip_cursor(fstyle, but, rect);
	}
	else if (but->drawstr[0] == '\0') {
		/* bypass text clipping on icon buttons */
		but->offset = 0;
		but->strwidth = 0;
	}
	else if (ELEM(but->type, UI_BTYPE_NUM)) {
		ui_text_clip_right_label(fstyle, but, rect);
	}
	else if (but->flag & UI_HAS_SEP_CHAR) {
		/* Clip middle, but protect in all case right part containing the shortcut, if any. */
		ui_text_clip_middle_protect_right(fstyle, but, rect, UI_SEP_CHAR);
	}
	else {
		ui_text_clip_middle(fstyle, but, rect);
	}

	/* Always draw text for text-button cursor. */
	widget_draw_text(fstyle, wcol, but, rect);

	/* if a widget uses font shadow it has to be deactivated now */
	RFT_disable(fstyle->fontid, RFT_SHADOW);
}

#undef UI_TEXT_CLIP_MARGIN

/** \} */

/* -------------------------------------------------------------------- */
/** \name Widget State Management
 *
 * Adjust widget display based on animated, driven, overridden ... etc.
 * \{ */

/* put all widget colors on half alpha, use local storage */
static void ui_widget_color_disabled(WidgetType *wt, const uiWidgetStateInfo *state) {
	static uiWidgetColors wcol_theme_s;

	wcol_theme_s = *wt->wcol_theme;

	const float factor = widget_alpha_factor(state);

	wcol_theme_s.outline[3] *= factor;
	wcol_theme_s.inner[3] *= factor;
	wcol_theme_s.inner_selected[3] *= factor;
	wcol_theme_s.item[3] *= factor;
	wcol_theme_s.text[3] *= factor;
	wcol_theme_s.text_selected[3] *= factor;

	wt->wcol_theme = &wcol_theme_s;
}

static void widget_active_color(uiWidgetColors *wcol) {
	const bool dark = (rgb_to_grayscale_byte(wcol->text) > rgb_to_grayscale_byte(wcol->inner));
	color_mul_hsl_v3(wcol->inner, 1.0f, 1.15f, dark ? 1.2f : 1.1f);
	color_mul_hsl_v3(wcol->outline, 1.0f, 1.15f, 1.15f);
	color_mul_hsl_v3(wcol->text, 1.0f, 1.15f, dark ? 1.25f : 0.8f);
}

static const unsigned char *widget_color_blend_from_flags(const uiWidgetStateColors *wcol_state, const uiWidgetStateInfo *state, int emboss) {
	/* Explicitly require #UI_EMBOSS_NONE_OR_STATUS for color blending with no emboss. */
	if (emboss == UI_EMBOSS_NONE) {
		return NULL;
	}

	return NULL;
}

/* copy colors from theme, and set changes in it based on state */
static void widget_state(WidgetType *wt, const uiWidgetStateInfo *state, int emboss) {
	uiWidgetStateColors *wcol_state = wt->wcol_state;

	if (state->flag & UI_LIST_ITEM) {
		/* Override default widget's colors. */
		Theme *theme = UI_GetTheme();
		wt->wcol_theme = &theme->tui.wcol_list_item;

		if (state->flag & (UI_DISABLED | UI_INACTIVE | UI_SEARCH_FILTER_NO_MATCH)) {
			ui_widget_color_disabled(wt, state);
		}
	}

	wt->colors = *(wt->wcol_theme);

	const unsigned char *color_blend = widget_color_blend_from_flags(wcol_state, state, emboss);

	if (state->flag & UI_SELECT) {
		copy_v4_v4_uchar(wt->colors.inner, wt->colors.inner_selected);
		if (color_blend != NULL) {
			color_blend_v3_v3(wt->colors.inner, color_blend, wcol_state->blend);
		}

		copy_v3_v3_uchar(wt->colors.text, wt->colors.text_selected);

		SWAP(short, wt->colors.shadetop, wt->colors.shadedown);
	}
	else {
		if (state->flag & UI_ACTIVE_DEFAULT) {
			copy_v4_v4_uchar(wt->colors.inner, wt->colors.inner_selected);
			copy_v4_v4_uchar(wt->colors.text, wt->colors.text_selected);
		}
		if (color_blend != NULL) {
			color_blend_v3_v3(wt->colors.inner, color_blend, wcol_state->blend);
		}

		/* Add "hover" highlight. Ideally this could apply in all cases,
		 * even if UI_SELECT. But currently this causes some flickering
		 * as buttons can be created and updated without respect to mouse
		 * position and so can draw without UI_HOVER set.  See D6503. */
		if (state->flag & UI_HOVER) {
			widget_active_color(&wt->colors);
		}
	}

	if (state->flag & UI_REDALERT) {
		const unsigned char red[4] = {255, 0, 0};
		if (wt->draw && emboss != UI_EMBOSS_NONE) {
			color_blend_v3_v3(wt->colors.inner, red, 0.4f);
		}
		else {
			color_blend_v3_v3(wt->colors.text, red, 0.4f);
		}
	}

	if (state->flag & UI_DRAG_MULTI) {
		/* the button isn't SELECT but we're editing this so draw with sel color */
		copy_v4_v4_uchar(wt->colors.inner, wt->colors.inner_selected);
		SWAP(short, wt->colors.shadetop, wt->colors.shadedown);
		color_blend_v3_v3(wt->colors.text, wt->colors.text_selected, 0.85f);
	}

	if (state->flag & UI_NODE_ACTIVE) {
		const unsigned char blue[4] = {86, 128, 194};
		color_blend_v3_v3(wt->colors.inner, blue, 0.3f);
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Widget Corner Radius Calculation
 *
 * A lot of places of the UI like the Node Editor or panels are zoomable. In most cases we can
 * get the zoom factor from the aspect, but in some cases like popups we need to fall back to
 * using the size of the element. The latter method relies on the element always being the same
 * size.
 * \{ */

static float widget_radius_from_zoom(const float zoom, const uiWidgetColors *wcol) {
	return wcol->roundness * WIDGET_UNIT * zoom;
}

static float widget_radius_from_rcti(const rcti *rect, const uiWidgetColors *wcol) {
	return wcol->roundness * LIB_rcti_size_y(rect);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Widget Types
 * \{ */

static void widget_state_nothing(WidgetType *wt, const uiWidgetStateInfo *state, int emboss) {
	memcpy(&wt->colors, wt->wcol_theme, sizeof(wt->colors));
}

/* special case, button that calls pulldown */
static void widget_state_pulldown(WidgetType *wt, const uiWidgetStateInfo *state, int emboss) {
	memcpy(&wt->colors, wt->wcol_theme, sizeof(wt->colors));
}

/* special case, menu items */
static void widget_state_menu_item(WidgetType *wt, const uiWidgetStateInfo *state, int emboss) {
	memcpy(&wt->colors, wt->wcol_theme, sizeof(wt->colors));

	if ((state->flag & UI_DISABLED) && (state->flag & UI_HOVER)) {
		/* Hovering over disabled item. */
		wt->colors.text[3] = 128;
		color_blend_v3_v3(wt->colors.inner, wt->colors.text, 0.5f);
		wt->colors.inner[3] = 64;
	}
	else if (state->flag & UI_DISABLED) {
		/* Regular disabled. */
		wt->colors.text[3] = 128;
	}
	else if (state->flag & UI_INACTIVE) {
		/* Inactive. */
		if (state->flag & UI_HOVER) {
			color_blend_v3_v3(wt->colors.inner, wt->colors.text, 0.2f);
			copy_v3_v3_uchar(wt->colors.text, wt->colors.text_selected);
			wt->colors.inner[3] = 255;
		}
		color_blend_v3_v3(wt->colors.text, wt->colors.inner, 0.5f);
	}
	else if (state->flag & (UI_ACTIVE_DEFAULT | UI_SELECT_DRAW)) {
		/* Currently-selected item. */
		copy_v4_v4_uchar(wt->colors.inner, wt->colors.inner_selected);
		copy_v4_v4_uchar(wt->colors.outline, wt->colors.outline_selected);
		copy_v4_v4_uchar(wt->colors.text, wt->colors.text_selected);
	}
	else if ((state->flag & (UI_SELECT | UI_ICON_PREVIEW)) == (UI_SELECT | UI_ICON_PREVIEW)) {
		/* Currently-selected list or menu item that is large icon preview. */
		copy_v4_v4_uchar(wt->colors.inner, wt->colors.inner_selected);
		copy_v4_v4_uchar(wt->colors.outline, wt->colors.outline_selected);
		copy_v4_v4_uchar(wt->colors.text, wt->colors.text_selected);
	}
	else if (state->flag & UI_HOVER) {
		/* Regular hover. */
		color_blend_v3_v3(wt->colors.inner, wt->colors.text, 0.2f);
		color_blend_v3_v3(wt->colors.outline, wt->colors.outline_selected, 0.5f);
		copy_v3_v3_uchar(wt->colors.text, wt->colors.text_selected);
		wt->colors.inner[3] = 255;
		wt->colors.text[3] = 255;
	}
	/* Subtle background for larger preview buttons, so text and icons feel connected (esp. for while
	 * previews are loading still and a loading icon is displayed). */
	else if (state->flag & UI_ICON_PREVIEW) {
		copy_v3_v3_uchar(wt->colors.inner, wt->colors.text);
		wt->colors.inner[3] = 11;
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Draw Menu Backdrop
 * \{ */

/* outside of rect, rad to left/bottom/right */
/* outside of rect, rad to left/bottom/right */
static void widget_softshadow(const rcti *rect, int roundboxalign, const float radin) {
	const float outline = PIXELSIZE;

	rctf shadow_rect;
	LIB_rctf_rcti_copy(&shadow_rect, rect);
	LIB_rctf_pad(&shadow_rect, -outline, -outline);

	UI_draw_roundbox_corner_set(roundboxalign);

	const Theme *theme = UI_GetTheme();
	const float shadow_alpha = theme->tui.menu_shadow_fac;
	const float shadow_width = theme->tui.menu_shadow_width;

	UI_draw_dropshadow(&shadow_rect, radin, shadow_width, 1.0f, shadow_alpha);
}

static void widget_menu_back(uiWidgetColors *wcol, const rcti *rect, const int block_flag, const int direction, const float zoom) {
	WidgetBase wtb;
	int roundboxalign = UI_CNR_ALL;

	widget_init(&wtb);

	if (direction & (UI_DIR_DOWN | UI_DIR_UP)) {
		if (direction & UI_DIR_DOWN) {
			roundboxalign = (UI_CNR_BOTTOM_RIGHT | UI_CNR_BOTTOM_LEFT);
		}
		else {
			roundboxalign = (UI_CNR_TOP_LEFT | UI_CNR_TOP_RIGHT);
		}
		/* Corner rounding based on secondary direction. */
		if (direction & UI_DIR_LEFT) {
			roundboxalign |= (UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT);
		}
		if (direction & UI_DIR_RIGHT) {
			roundboxalign |= (UI_CNR_TOP_LEFT | UI_CNR_BOTTOM_LEFT);
		}
	}

	GPU_blend(GPU_BLEND_ALPHA);
	const float radius = widget_radius_from_zoom(zoom, wcol);
	widget_softshadow(rect, roundboxalign, radius);

	round_box_edges(&wtb, roundboxalign, rect, radius);
	wtb.draw_emboss = false;
	widgetbase_draw(&wtb, wcol);

	GPU_blend(GPU_BLEND_NONE);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Draw Custom Buttons
 * \{ */

/** Separator line. */
static void ui_draw_separator(const uiWidgetColors *wcol, uiBut *but, const rcti *rect) {
	uiButSeprLine *but_sepr = (uiButSeprLine *)but;
	const bool vertical = but_sepr->line & UI_BUT_LINE_VERTICAL;
	const int mid = vertical ? LIB_rcti_cent_x(rect) : LIB_rcti_cent_y(rect);
	const unsigned char col[4] = {
		wcol->text[0],
		wcol->text[1],
		wcol->text[2],
		30,
	};

	const uint pos = GPU_vertformat_add(immVertexFormat(), "pos", GPU_COMP_F32, 2, GPU_FETCH_FLOAT);
	immBindBuiltinProgram(GPU_SHADER_3D_UNIFORM_COLOR);

	GPU_blend(GPU_BLEND_ALPHA);
	immUniformColor4ubv(col);
	GPU_line_width(1.0f);

	immBegin(GPU_PRIM_LINES, 2);

	if (vertical) {
		immVertex2f(pos, mid, rect->ymin);
		immVertex2f(pos, mid, rect->ymax);
	}
	else {
		immVertex2f(pos, rect->xmin, mid);
		immVertex2f(pos, rect->xmax, mid);
	}

	immEnd();

	GPU_blend(GPU_BLEND_NONE);

	immUnbindProgram();
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Widget Emboss Helper
 *
 * Emboss is an (optional) shadow shown under the bottom edge of buttons. For
 * vertically-aligned stacks of buttons it should only be shown under the bottom one.
 * \{ */

static bool draw_emboss(const uiBut *but) {
	return true;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Button Draw Callbacks
 * \{ */

#define NUM_BUT_PADDING_FACTOR 0.425f

static void widget_numbut_draw(const uiBut *but, uiWidgetColors *wcol, rcti *rect, const float zoom, const uiWidgetStateInfo *state, int roundboxalign, bool emboss) {
	const float rad = widget_radius_from_zoom(zoom, wcol);
	const int handle_width = ROSE_MIN(LIB_rcti_size_x(rect) / 3, LIB_rcti_size_y(rect) * 0.7f);

	if (state->flag & UI_SELECT) {
		SWAP(short, wcol->shadetop, wcol->shadedown);
	}

	WidgetBase wtb;
	widget_init(&wtb);

	if (!emboss) {
		round_box_edges(&wtb, roundboxalign, rect, rad);
	}
	else {
		wtb.draw_inner = false;
		wtb.draw_outline = false;
	}

	const bool always_show_number_arrows = true;

	/* decoration */
	if (((state->flag & UI_HOVER) || always_show_number_arrows) && !state->is_text_input) {
		uiWidgetColors wcol_zone;
		WidgetBase wtb_zone;
		rcti rect_zone;
		int roundboxalign_zone;

		/* left arrow zone */
		widget_init(&wtb_zone);
		wtb_zone.draw_outline = false;
		wtb_zone.draw_emboss = false;

		wcol_zone = *wcol;
		copy_v3_v3_uchar(wcol_zone.item, wcol->text);
		if (!(state->flag & UI_HOVER)) {
			wcol_zone.item[3] = 180;
		}
		if (state->draw & UI_BUT_HOVER_LEFT) {
			widget_active_color(&wcol_zone);
		}

		rect_zone = *rect;
		rect_zone.xmax = rect->xmin + handle_width + PIXELSIZE;
		roundboxalign_zone = roundboxalign & ~(UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT);
		round_box_edges(&wtb_zone, roundboxalign_zone, &rect_zone, rad);

		shape_preset_init_number_arrows(&wtb_zone.tria1, &rect_zone, 0.6f, 'l');
		widgetbase_draw(&wtb_zone, &wcol_zone);

		/* right arrow zone */
		widget_init(&wtb_zone);
		wtb_zone.draw_outline = false;
		wtb_zone.draw_emboss = false;
		wtb_zone.tria1.type = ROUNDBOX_TRIA_ARROWS;

		wcol_zone = *wcol;
		copy_v3_v3_uchar(wcol_zone.item, wcol->text);
		if (!(state->flag & UI_HOVER)) {
			wcol_zone.item[3] = 180;
		}
		if (state->draw & UI_BUT_HOVER_RIGHT) {
			widget_active_color(&wcol_zone);
		}

		rect_zone = *rect;
		rect_zone.xmin = rect->xmax - handle_width - PIXELSIZE;
		roundboxalign_zone = roundboxalign & ~(UI_CNR_TOP_LEFT | UI_CNR_BOTTOM_LEFT);
		round_box_edges(&wtb_zone, roundboxalign_zone, &rect_zone, rad);

		shape_preset_init_number_arrows(&wtb_zone.tria2, &rect_zone, 0.6f, 'r');
		widgetbase_draw(&wtb_zone, &wcol_zone);

		/* middle highlight zone */
		widget_init(&wtb_zone);
		wtb_zone.draw_outline = false;
		wtb_zone.draw_emboss = false;

		wcol_zone = *wcol;
		copy_v3_v3_uchar(wcol_zone.item, wcol->text);
		if (!(state->flag & UI_HOVER)) {
			wcol_zone.item[3] = 180;
		}
		if (!(state->draw & (UI_BUT_HOVER_LEFT | UI_BUT_HOVER_RIGHT))) {
			widget_active_color(&wcol_zone);
		}

		rect_zone = *rect;
		rect_zone.xmin = rect->xmin + handle_width - PIXELSIZE;
		rect_zone.xmax = rect->xmax - handle_width + PIXELSIZE;
		round_box_edges(&wtb_zone, 0, &rect_zone, 0);
		widgetbase_draw(&wtb_zone, &wcol_zone);

		/* outline */
		wtb.draw_inner = false;
		wtb.draw_emboss = draw_emboss(but);
		widgetbase_draw(&wtb, wcol);
	}
	else {
		/* inner and outline */
		wtb.draw_emboss = draw_emboss(but);
		widgetbase_draw(&wtb, wcol);
	}

	if (!state->is_text_input) {
		const float text_padding = NUM_BUT_PADDING_FACTOR * LIB_rcti_size_y(rect);

		rect->xmin += text_padding;
		rect->xmax -= text_padding;
	}
}

static void widget_numbut(uiBut *but, uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	widget_numbut_draw(but, wcol, rect, zoom, state, roundboxalign, false);
}

static void widget_menubut(uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	WidgetBase wtb;
	widget_init(&wtb);

	const float rad = widget_radius_from_zoom(zoom, wcol);
	round_box_edges(&wtb, roundboxalign, rect, rad);

	/* decoration */
	shape_preset_trias_from_rect_menu(&wtb.tria1, rect);
	/* copy size and center to 2nd tria */
	wtb.tria2 = wtb.tria1;

	widgetbase_draw(&wtb, wcol);

	/* text space, arrows are about 0.6 height of button */
	rect->xmax -= (6 * LIB_rcti_size_y(rect)) / 10;
}

/**
 * Draw menu buttons still with triangles when field is not embossed
 */
static void widget_menubut_embossn(const uiBut *UNUSED(but), uiWidgetColors *wcol, rcti *rect, int UNUSED(state), int UNUSED(roundboxalign)) {
	WidgetBase wtb;
	widget_init(&wtb);
	wtb.draw_inner = false;
	wtb.draw_outline = false;

	/* decoration */
	shape_preset_trias_from_rect_menu(&wtb.tria1, rect);
	/* copy size and center to 2nd tria */
	wtb.tria2 = wtb.tria1;

	widgetbase_draw(&wtb, wcol);
}

/**
 * Draw number buttons still with triangles when field is not embossed
 */
static void widget_numbut_embossn(const uiBut *but, uiWidgetColors *wcol, rcti *rect, int state, int roundboxalign, const float zoom) {
	widget_numbut_draw(but, wcol, rect, zoom, state, roundboxalign, true);
}

static void widget_scroll(uiBut *but, uiWidgetColors *wcol, rcti *rect, int state, int UNUSED(roundboxalign), const float UNUSED(zoom)) {
	/* calculate slider part */
	double value;
	ui_but_value_get(but, &value);

	const float size = ROSE_MAX((but->softmax - but->softmin), 2.0f);

	/* position */
	rcti rect1 = *rect;

	/* determine horizontal/vertical */
	const bool horizontal = (LIB_rcti_size_x(rect) > LIB_rcti_size_y(rect));

	if (horizontal) {
		const float fac = LIB_rcti_size_x(rect) / size;
		rect1.xmin = rect1.xmin + ceilf(fac * (value - but->softmin));
		rect1.xmax = rect1.xmin + ceilf(fac * (but->a1 - but->softmin));

		/* Ensure minimum size. */
		const float min = LIB_rcti_size_y(rect);

		if (LIB_rcti_size_x(&rect1) < min) {
			rect1.xmax = rect1.xmin + min;

			if (rect1.xmax > rect->xmax) {
				rect1.xmax = rect->xmax;
				rect1.xmin = ROSE_MAX(rect1.xmax - min, rect->xmin);
			}
		}
	}
	else {
		const float fac = LIB_rcti_size_y(rect) / size;
		rect1.ymax = rect1.ymax - ceilf(fac * (value - but->softmin));
		rect1.ymin = rect1.ymax - ceilf(fac * (but->a1 - but->softmin));

		/* Ensure minimum size. */
		const float min = LIB_rcti_size_x(rect);

		if (LIB_rcti_size_y(&rect1) < min) {
			rect1.ymax = rect1.ymin + min;

			if (rect1.ymax > rect->ymax) {
				rect1.ymax = rect->ymax;
				rect1.ymin = ROSE_MAX(rect1.ymax - min, rect->ymin);
			}
		}
	}

	if (state & UI_SELECT) {
		state = UI_SCROLL_PRESSED;
	}
	else {
		state = 0;
	}
	UI_draw_widget_scroll(wcol, rect, &rect1, state);
}

static void widget_numslider(uiBut *but, uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	WidgetBase wtb, wtb1;
	widget_init(&wtb);
	widget_init(&wtb1);

	/* Backdrop first. */
	const float rad = widget_radius_from_zoom(zoom, wcol);
	round_box_edges(&wtb, roundboxalign, rect, rad);

	wtb.draw_outline = false;
	widgetbase_draw(&wtb, wcol);

	/* Draw slider part only when not in text editing. */
	if (!state->is_text_input) {
		int roundboxalign_slider = roundboxalign;

		unsigned char outline[3];
		copy_v3_v3_uchar(outline, wcol->outline);
		copy_v3_v3_uchar(wcol->outline, wcol->item);
		copy_v3_v3_uchar(wcol->inner, wcol->item);

		if (!(state->flag & UI_SELECT)) {
			SWAP(short, wcol->shadetop, wcol->shadedown);
		}

		rcti rect1 = *rect;
		float factor, factor_ui;
		float factor_discard = 1.0f; /* No discard. */
		double value;
		ui_but_value_get(but, &value);
		const float softmin = but->softmin;
		const float softmax = but->softmax;
		const float softrange = softmax - softmin;
		const PropertyScaleType scale_type = ui_but_scale_type(but);

		switch (scale_type) {
			case PROP_SCALE_LINEAR: {
				factor = (value - softmin) / softrange;
				break;
			}
			case PROP_SCALE_LOG: {
				const float logmin = fmaxf(softmin, 0.5e-8f);
				const float base = softmax / logmin;
				factor = logf(value / logmin) / logf(base);
				break;
			}
			case PROP_SCALE_CUBIC: {
				const float cubicmin = cube_f(softmin);
				const float cubicmax = cube_f(softmax);
				const float cubicrange = cubicmax - cubicmin;
				const float f = (value - softmin) * cubicrange / softrange + cubicmin;
				factor = (cbrtf(f) - softmin) / softrange;
				break;
			}
		}

		const float width = (float)LIB_rcti_size_x(rect);
		factor_ui = factor * width;
		/* The rectangle width needs to be at least twice the corner radius for the round corners
		 * to be drawn properly. */
		const float min_width = 2.0f * rad;

		if (factor_ui > width - rad) {
			/* Left part + middle part + right part. */
			factor_discard = factor;
		}
		else if (factor_ui > min_width) {
			/* Left part + middle part. */
			roundboxalign_slider &= ~(UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT);
			rect1.xmax = rect1.xmin + factor_ui;
		}
		else {
			/* Left part */
			roundboxalign_slider &= ~(UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT);
			rect1.xmax = rect1.xmin + min_width;
			factor_discard = factor_ui / min_width;
		}

		round_box_edges(&wtb1, roundboxalign_slider, &rect1, rad);
		wtb1.draw_outline = false;
		widgetbase_set_uniform_discard_factor(&wtb1, factor_discard);
		widgetbase_draw(&wtb1, wcol);

		copy_v3_v3_uchar(wcol->outline, outline);

		if (!(state->flag & UI_SELECT)) {
			SWAP(short, wcol->shadetop, wcol->shadedown);
		}
	}

	/* Outline. */
	wtb.draw_outline = true;
	wtb.draw_inner = false;
	widgetbase_draw(&wtb, wcol);

	/* Add space at either side of the button so text aligns with number-buttons
	 * (which have arrow icons). */
	if (!state->is_text_input) {
		const float text_padding = NUM_BUT_PADDING_FACTOR * LIB_rcti_size_y(rect);
		rect->xmax -= text_padding;
		rect->xmin += text_padding;
	}
}

static void widget_textbut(uiWidgetColors *wcol, rcti *rect, int state, int roundboxalign, const float zoom) {
	if (state & UI_SELECT) {
		SWAP(short, wcol->shadetop, wcol->shadedown);
	}

	WidgetBase wtb;
	widget_init(&wtb);

	const float rad = widget_radius_from_zoom(zoom, wcol);
	round_box_edges(&wtb, roundboxalign, rect, rad);

	widgetbase_draw(&wtb, wcol);
}

static void widget_menuiconbut(uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	WidgetBase wtb;
	widget_init(&wtb);

	const float rad = widget_radius_from_zoom(zoom, wcol);
	round_box_edges(&wtb, roundboxalign, rect, rad);

	/* decoration */
	widgetbase_draw(&wtb, wcol);
}

static void widget_pulldownbut(uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	float back[4];
	UI_GetThemeColor4fv(TH_BACK, back);

	if ((state->flag & UI_HOVER) || (back[3] < 1.0f)) {
		WidgetBase wtb;
		const float rad = widget_radius_from_zoom(zoom, wcol);

		if (state->flag & UI_HOVER) {
			copy_v4_v4_uchar(wcol->inner, wcol->inner_selected);
			copy_v3_v3_uchar(wcol->text, wcol->text_selected);
		}
		else {
			wcol->inner[3] *= 1.0f - back[3];
			wcol->outline[3] = 0.0f;
		}

		widget_init(&wtb);

		/* half rounded */
		round_box_edges(&wtb, roundboxalign, rect, rad);

		widgetbase_draw(&wtb, wcol);
	}
}

static void widget_menu_itembut(uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	WidgetBase wtb;
	widget_init(&wtb);

	/* Padding on the sides. */
	const float padding = zoom * 0.125f * WIDGET_UNIT;
	rect->xmin += padding;
	rect->xmax -= padding;

	const float rad = widget_radius_from_zoom(zoom, wcol);

	round_box_edges(&wtb, UI_CNR_ALL, rect, rad);

	widgetbase_draw(&wtb, wcol);
}

static void widget_box(uiBut *but, uiWidgetColors *wcol, rcti *rect, int UNUSED(state), int roundboxalign, const float zoom) {
	WidgetBase wtb;
	widget_init(&wtb);

	unsigned char old_col[3];
	copy_v3_v3_uchar(old_col, wcol->inner);

	/* abuse but->hsv - if it's non-zero, use this color as the box's background */
	if (but != NULL && but->color[3]) {
		wcol->inner[0] = but->color[0];
		wcol->inner[1] = but->color[1];
		wcol->inner[2] = but->color[2];
		wcol->inner[3] = but->color[3];
	}

	const float rad = widget_radius_from_zoom(zoom, wcol);
	round_box_edges(&wtb, roundboxalign, rect, rad);

	widgetbase_draw(&wtb, wcol);

	copy_v3_v3_uchar(wcol->inner, old_col);
}

static void widget_but(uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	WidgetBase wtb;
	widget_init(&wtb);

	const float rad = widget_radius_from_zoom(zoom, wcol);
	round_box_edges(&wtb, roundboxalign, rect, rad);

	widgetbase_draw(&wtb, wcol);
}

static void widget_roundbut_exec(uiBut *but, uiWidgetColors *wcol, rcti *rect, const uiWidgetStateInfo *state, int roundboxalign, const float zoom) {
	WidgetBase wtb;
	widget_init(&wtb);

	if (state->has_hold_action) {
		/* Show that keeping pressed performs another action (typically a menu). */
		shape_preset_init_hold_action(&wtb.tria1, rect, 0.75f, 'r');
	}

	const float rad = widget_radius_from_zoom(zoom, wcol);

	/* half rounded */
	round_box_edges(&wtb, roundboxalign, rect, rad);
	wtb.draw_emboss = draw_emboss(but);
	widgetbase_draw(&wtb, wcol);
}

/* labels use Editor theme colors for text */
static void widget_state_label(WidgetType *wt, const uiWidgetStateInfo *state, int emboss) {
	if (state->flag & UI_LIST_ITEM) {
		/* Override default label theme's colors. */
		Theme *btheme = UI_GetTheme();
		wt->wcol_theme = &btheme->tui.wcol_list_item;
		/* call this for option button */
		widget_state(wt, state, emboss);
	}
	else {
		/* call this for option button */
		widget_state(wt, state, emboss);
		if (state->flag & UI_SELECT) {
			UI_GetThemeColor4ubv(TH_TEXT_HI, wt->colors.text);
		}
		else {
			UI_GetThemeColor4ubv(TH_TEXT, wt->colors.text);
		}
	}

	if (state->flag & UI_REDALERT) {
		unsigned char red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
		color_mul_hsl_v3(red, 1.0f, 1.5f, 1.5f);
		color_blend_v3_v3(wt->colors.text, red, 0.5f);
	}
}

static WidgetType *widget_type(WidgetTypeEnum type) {
	Theme *theme = UI_GetTheme();

	/* defaults */
	static WidgetType wt;
	wt.wcol_theme = &theme->tui.wcol_regular;
	wt.wcol_state = &theme->tui.wcol_state;
	wt.state = widget_state;
	wt.draw = widget_but;
	wt.custom = NULL;
	wt.text = widget_draw_text_icon;

	switch (type) {
		case UI_WTYPE_REGULAR:
			break;
		case UI_WTYPE_LABEL:
			wt.draw = NULL;
			wt.state = widget_state_label;
			break;
		case UI_WTYPE_NAME:
			wt.wcol_theme = &theme->tui.wcol_text;
			wt.draw = widget_textbut;
			break;
		case UI_WTYPE_NUMBER:
			wt.wcol_theme = &theme->tui.wcol_num;
			wt.custom = widget_numbut;
			break;
		case UI_WTYPE_EXEC:
			wt.wcol_theme = &theme->tui.wcol_pulldown;
			wt.custom = widget_roundbut_exec;
			break;
		case UI_WTYPE_MENU_ITEM:
			wt.wcol_theme = &theme->tui.wcol_menu_item;
			wt.draw = widget_menu_itembut;
			wt.state = widget_state_menu_item;
			break;
		case UI_WTYPE_MENU_RADIO:
			wt.wcol_theme = &theme->tui.wcol_menu;
			wt.draw = widget_menubut;
			break;
		case UI_WTYPE_MENU_ICON_RADIO:
			wt.wcol_theme = &theme->tui.wcol_menu;
			wt.draw = widget_menuiconbut;
			break;
		case UI_WTYPE_PULLDOWN:
			wt.wcol_theme = &theme->tui.wcol_pulldown;
			wt.draw = widget_pulldownbut;
			wt.state = widget_state_pulldown;
			break;
		case UI_WTYPE_MENU_BACK:
			wt.wcol_theme = &theme->tui.wcol_menu_back;
			wt.draw_block = widget_menu_back;
			break;
		default:
			ROSE_assert_unreachable();
			break;
	}

	return &wt;
}

ROSE_INLINE int widget_roundbox_set(uiBut *but, rcti *rect) {
	int roundbox = UI_CNR_ALL;

	/* align with open menu */
	if (but->active && !ui_but_menu_draw_as_popover(but)) {
		const int direction = ui_but_menu_direction(but);

		/* Pull-down menus that open above or below a button can have more than one direction. */
		if (direction & UI_DIR_UP) {
			roundbox &= ~(UI_CNR_TOP_RIGHT | UI_CNR_TOP_LEFT);
		}
		else if (direction & UI_DIR_DOWN) {
			roundbox &= ~(UI_CNR_BOTTOM_RIGHT | UI_CNR_BOTTOM_LEFT);
		}
		else if (direction == UI_DIR_LEFT) {
			roundbox &= ~(UI_CNR_TOP_LEFT | UI_CNR_BOTTOM_LEFT);
		}
		else if (direction == UI_DIR_RIGHT) {
			roundbox &= ~(UI_CNR_TOP_RIGHT | UI_CNR_BOTTOM_RIGHT);
		}
	}

	return roundbox;
}

ROSE_STATIC WidgetType *popover_widget_type(uiBut *but, rcti *rect) {
	/* We could use a flag for this, but for now just check size,
	 * add up/down arrows if there is room. */
	if ((but->str[0] && but->icon != ICON_NONE && (LIB_rcti_size_x(rect) < LIB_rcti_size_y(rect) + 2)) || (but->flag & UI_ICON_PREVIEW)) {
		/* No arrows. */
		return widget_type(UI_WTYPE_MENU_ICON_RADIO);
	}

	/* With menu arrows. */
	return widget_type(UI_WTYPE_MENU_RADIO);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Public API
 * \{ */

void ui_draw_but(const rContext *C, ARegion *region, const uiStyle *style, uiBut *but, rcti *rect) {
	Theme *theme = UI_GetTheme();
	const ThemeUI *tui = &theme->tui;
	WidgetType *wt = NULL;

	if (but->emboss == UI_EMBOSS_PULLDOWN) {
		switch (but->type) {
			case UI_BTYPE_TEXT: {
				widget_draw_text_icon(&style->widget, &tui->wcol_menu_back, but, rect);
			} break;
			case UI_BTYPE_SEPR: {
			} break;
			case UI_BTYPE_SEPR_LINE: {
				ui_draw_separator(&tui->wcol_menu_item, but, rect);
			} break;
			default: {
				wt = widget_type(UI_WTYPE_MENU_ITEM);
			} break;
		}
	}
	else if (ELEM(but->emboss, UI_EMBOSS_NONE, UI_EMBOSS_NONE_OR_STATUS)) {
		switch (but->type) {
			case UI_BTYPE_TEXT:
			case UI_BTYPE_LABEL:
				if ((but->flag & UI_HAS_ICON) == 0) {
					but->draw |= UI_BUT_TEXT_NO_PADDING;
				}
				break;
			default:
				wt = widget_type(UI_WTYPE_ICON);
				break;
		}
	}
	else {
		ROSE_assert(but->emboss == UI_EMBOSS_EMBOSS);

		switch (but->type) {
			case UI_BTYPE_LABEL: {
				wt = widget_type(UI_WTYPE_LABEL);
				if (but->draw & UI_BUT_BOX_ITEM) {
					wt->wcol_theme = &tui->wcol_box;
					wt->state = widget_state;
				}
				if (!(but->flag & UI_HAS_ICON)) {
					but->draw |= UI_BUT_TEXT_NO_PADDING;
				}
			} break;
			// case UI_BTYPE_SEPR:
			case UI_BTYPE_SEPR_LINE: {
				ui_draw_separator(&tui->wcol_menu_item, but, rect);
			} break;
			case UI_BTYPE_TEXT:
				wt = widget_type(UI_WTYPE_NAME);
				break;
			case UI_BTYPE_MENU: {
				wt = popover_widget_type(but, rect);
			} break;
			case UI_BTYPE_PULLDOWN: {
				wt = widget_type(UI_WTYPE_PULLDOWN);
			} break;
			case UI_BTYPE_BUT: {
				wt = widget_type(UI_WTYPE_EXEC);
			} break;
			case UI_BTYPE_NUM: {
				wt = widget_type(UI_WTYPE_NUMBER);
			} break;
		}
	}
	
	if (wt == NULL) {
		return;
	}

	const int roundboxalign = UI_CNR_ALL;

	uiWidgetStateInfo state = {0};
	state.flag = but->flag;
	state.draw = but->draw;
	state.emboss = but->emboss;

	/* Override selected flag for drawing. */
	if (but->flag & UI_SELECT_DRAW) {
		state.flag |= UI_SELECT;
	}

	if ((but->editstr) || ((but->flag & UI_DRAG_MULTI) && ui_but_drag_multi_edit_get(but))) {
		state.is_text_input = true;
	}

	bool use_alpha_blend = false;
	if (but->emboss != UI_EMBOSS_PULLDOWN) {
		if (but->flag & (UI_DISABLED | UI_INACTIVE | UI_SEARCH_FILTER_NO_MATCH)) {
			use_alpha_blend = true;
			ui_widget_color_disabled(wt, &state);
		}
	}

	if (state.draw & UI_BUT_INDETERMINATE) {
		state.flag &= ~UI_SELECT;
	}

	const float zoom = 1.0f / but->block->aspect;
	wt->state(wt, &state, but->emboss);
	if (wt->custom) {
		wt->custom(but, &wt->colors, rect, &state, roundboxalign, zoom);
	}
	else if (wt->draw) {
		wt->draw(&wt->colors, rect, &state, roundboxalign, zoom);
	}

	if (wt->text) {
		if (use_alpha_blend) {
			GPU_blend(GPU_BLEND_ALPHA);
		}

		if (but->type == UI_BTYPE_LABEL && !(but->flag & UI_HAS_ICON) && but->color[3] != 0) {
			/* Optionally use button color for text color if label without icon.
			 * For example, ensuring that the Splash version text is always white. */
			copy_v4_v4_uchar(wt->colors.text, but->color);
		}

		wt->text(&style->widget, &wt->colors, but, rect);
		if (use_alpha_blend) {
			GPU_blend(GPU_BLEND_NONE);
		}
	}
}

static void ui_draw_clip_tri(uiBlock *block, const rcti *rect, WidgetType *wt) {
	if (block) {
		float draw_color[4];
		const unsigned char *color = wt->colors.text;

		draw_color[0] = ((float)color[0]) / 255.0f;
		draw_color[1] = ((float)color[1]) / 255.0f;
		draw_color[2] = ((float)color[2]) / 255.0f;
		draw_color[3] = 1.0f;

		if (block->flag & UI_BLOCK_CLIPTOP) {
			draw_icon_tri(LIB_rcti_cent_x(rect), rect->ymax - 6, 't', draw_color);
		}
		if (block->flag & UI_BLOCK_CLIPBOTTOM) {
			draw_icon_tri(LIB_rcti_cent_x(rect), rect->ymin + 10, 'v', draw_color);
		}
	}
}

void ui_draw_menu_back(const uiStyle *style, uiBlock *block, const rcti *rect) {
	WidgetType *wt = widget_type(UI_WTYPE_MENU_BACK);

	wt->state(wt, &StateInfo_NULL, UI_EMBOSS_UNDEFINED);
	if (block) {
		const float zoom = 1.0f / block->aspect;
		wt->draw_block(&wt->colors, rect, block->flag, block->direction, zoom);
	}
	else {
		wt->draw_block(&wt->colors, rect, 0, 0, 1.0f);
	}

	ui_draw_clip_tri(block, rect, wt);
}

/**
 * Similar to 'widget_menu_back', however we can't use the widget preset system
 * because we need to pass in the original location so we know where to show the arrow.
 */
static void ui_draw_popover_back_impl(const uiWidgetColors *wcol, const rcti *rect, int direction, const float unit_size, const float mval_origin[2]) {
	/* Alas, this isn't nice. */
	const float unit_half = unit_size / 2;
	const float cent_x = mval_origin ? clampf(mval_origin[0], rect->xmin + unit_size, rect->xmax - unit_size) : LIB_rcti_cent_x(rect);

	GPU_blend(GPU_BLEND_ALPHA);

	/* Extracted from 'widget_menu_back', keep separate to avoid menu changes breaking popovers */
	{
		WidgetBase wtb;
		widget_init(&wtb);

		const int roundboxalign = UI_CNR_ALL;
		widget_softshadow(rect, roundboxalign, wcol->roundness * WIDGET_UNIT);

		round_box_edges(&wtb, roundboxalign, rect, wcol->roundness * WIDGET_UNIT);
		wtb.draw_emboss = false;
		widgetbase_draw(&wtb, wcol);
	}

	/* Draw popover arrow (top/bottom) */
	if (ELEM(direction, UI_DIR_UP, UI_DIR_DOWN)) {
		const uint pos = GPU_vertformat_add(immVertexFormat(), "pos", GPU_COMP_F32, 2, GPU_FETCH_FLOAT);
		immBindBuiltinProgram(GPU_SHADER_3D_UNIFORM_COLOR);

		const bool is_down = (direction == UI_DIR_DOWN);
		const int sign = is_down ? 1 : -1;
		float y = is_down ? rect->ymax : rect->ymin;

		GPU_blend(GPU_BLEND_ALPHA);
		immBegin(GPU_PRIM_TRIS, 3);
		immUniformColor4ubv(wcol->outline);
		immVertex2f(pos, cent_x - unit_half, y);
		immVertex2f(pos, cent_x + unit_half, y);
		immVertex2f(pos, cent_x, y + sign * unit_half);
		immEnd();

		y = y - sign * round(PIXELSIZE * 1.41);

		GPU_blend(GPU_BLEND_NONE);
		immBegin(GPU_PRIM_TRIS, 3);
		immUniformColor4ub(0, 0, 0, 0);
		immVertex2f(pos, cent_x - unit_half, y);
		immVertex2f(pos, cent_x + unit_half, y);
		immVertex2f(pos, cent_x, y + sign * unit_half);
		immEnd();

		GPU_blend(GPU_BLEND_ALPHA);
		immBegin(GPU_PRIM_TRIS, 3);
		immUniformColor4ubv(wcol->inner);
		immVertex2f(pos, cent_x - unit_half, y);
		immVertex2f(pos, cent_x + unit_half, y);
		immVertex2f(pos, cent_x, y + sign * unit_half);
		immEnd();

		immUnbindProgram();
	}

	GPU_blend(GPU_BLEND_NONE);
}

void ui_draw_popover_back(ARegion *region, const uiStyle *style, uiBlock *block, const rcti *rect) {
	WidgetType *wt = widget_type(UI_WTYPE_MENU_BACK);

	float mval_origin[2] = {block->bounds_offset[0], block->bounds_offset[1]};
	ui_window_to_block_fl(region, block, &mval_origin[0], &mval_origin[1]);
	ui_draw_popover_back_impl(wt->wcol_theme, rect, block->direction, WIDGET_UNIT / block->aspect, mval_origin);

	ui_draw_clip_tri(block, rect, wt);
}

/** \} */
