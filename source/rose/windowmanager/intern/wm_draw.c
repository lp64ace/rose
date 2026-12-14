#include "MEM_guardedalloc.h"

#include "ED_screen.h"

#include "GPU_batch.h"
#include "GPU_batch_presets.h"
#include "GPU_batch_utils.h"
#include "GPU_compute.h"
#include "GPU_context.h"
#include "GPU_framebuffer.h"
#include "GPU_matrix.h"
#include "GPU_shader.h"
#include "GPU_state.h"
#include "GPU_viewport.h"

#include "LIB_listbase.h"
#include "LIB_math_base.h"
#include "LIB_math_geom.h"
#include "LIB_math_matrix.h"
#include "LIB_rect.h"
#include "LIB_utildefines.h"

#include "KER_object.h"
#include "KER_idtype.h"
#include "KER_layer.h"
#include "KER_lib_id.h"
#include "KER_main.h"
#include "KER_scene.h"
#include "KER_screen.h"

#include "WM_draw.h"
#include "WM_window.h"

#include "DEG_depsgraph.h"

#include <GTK_api.h>

#include <stdio.h>

/* -------------------------------------------------------------------- */
/** \name Region Drawing
 *
 * Each region draws into its own frame-buffer, which is then blit on the
 * window draw buffer. This helps with fast redrawing if only some regions
 * change. It also means we can share a single context for multiple windows,
 * so that for example VAOs can be shared between windows.
 * \{ */

ROSE_INLINE void wm_draw_region_buffer_free(ARegion *region) {
	if (region->draw_buffer) {
		if (region->draw_buffer->viewport) {
			GPU_viewport_free(region->draw_buffer->viewport);
		}
		if (region->draw_buffer->offscreen) {
			GPU_offscreen_free(region->draw_buffer->offscreen);
		}

		MEM_freeN(region->draw_buffer);
		region->draw_buffer = NULL;
	}
}

ROSE_INLINE void wm_draw_offscreen_texture_parameters(GPUOffScreen *offscreen) {
	GPUTexture *texture = GPU_offscreen_color_texture(offscreen);
	/** No mipmaps or filtering. */
	GPU_texture_mipmap_mode(texture, false, false);
}

ROSE_INLINE void wm_draw_region_buffer_create(ARegion *region, bool viewport) {
	if (region->draw_buffer) {
		/** Free offscreen buffer on size changes. Viewport auto resizes. */
		GPUOffScreen *offscreen = region->draw_buffer->offscreen;
		if (offscreen) {
			const bool changed_x = GPU_offscreen_width(offscreen) != region->sizex;
			const bool changed_y = GPU_offscreen_height(offscreen) != region->sizey;
			if (changed_x || changed_y) {
				wm_draw_region_buffer_free(region);
			}
		}
	}
	if (!region->draw_buffer) {
		if (viewport) {
			region->draw_buffer = MEM_callocN(sizeof(wmDrawBuffer), "wmDrawBuffer");
			region->draw_buffer->viewport = GPU_viewport_create();
		}
		else {
			const TextureUsage usage = GPU_TEXTURE_USAGE_SHADER_READ;
			GPUOffScreen *offscreen = GPU_offscreen_create(region->sizex, region->sizey, false, GPU_RGBA8, usage, NULL);
			if (!offscreen) {
				return;
			}
			wm_draw_offscreen_texture_parameters(offscreen);

			region->draw_buffer = MEM_callocN(sizeof(wmDrawBuffer), "wmDrawBuffer");
			region->draw_buffer->offscreen = offscreen;
		}

		region->draw_buffer->bound = -1;
	}
}

ROSE_INLINE void wm_draw_region_bind(ARegion *region, int view) {
	if (!region->draw_buffer) {
		return;
	}

	// Maybe viewport would be more suited for the matrix update!
	GPU_viewport(region->winrct.xmin, region->winrct.ymin, region->sizex, region->sizey);

	if (region->draw_buffer->viewport) {
		GPU_viewport_bind(region->draw_buffer->viewport, view, &region->winrct);
	}
	else {
		GPU_offscreen_bind(region->draw_buffer->offscreen, false);

		GPU_scissor_test(true);
		GPU_scissor(0, 0, region->sizex, region->sizey);
	}

	region->draw_buffer->bound = view;
}

ROSE_INLINE void wm_draw_region_unbind(ARegion *region) {
	if (!region->draw_buffer) {
		return;
	}

	region->draw_buffer->bound = -1;

	if (region->draw_buffer->viewport) {
		GPU_viewport_unbind(region->draw_buffer->viewport);
	}
	else {
		GPU_offscreen_unbind(region->draw_buffer->offscreen, false);

		GPU_scissor_test(false);
	}
}

ROSE_INLINE void wm_draw_region_blit(ARegion *region, int view) {
	if (!region->draw_buffer) {
		return;
	}

	if (view == -1) {
		view = 0;
	}
	else if (view > 0) {
		if (region->draw_buffer->viewport == NULL) {
			view = 0;
		}
	}

	GPU_viewport(region->winrct.xmin, region->winrct.ymin, region->sizex, region->sizey);

	if (region->draw_buffer->viewport) {
		GPU_matrix_push();
		GPU_matrix_push_projection();

		GPU_matrix_ortho_2d_set(region->winrct.xmin, region->winrct.xmax, region->winrct.ymin, region->winrct.ymax);

		GPU_viewport_draw_to_screen(region->draw_buffer->viewport, view, &region->winrct);
		
		GPU_matrix_pop_projection();
		GPU_matrix_pop();
	}
	else {
		GPU_offscreen_draw_to_screen(region->draw_buffer->offscreen, region->winrct.xmin, region->winrct.ymin);
	}
}

ROSE_INLINE void wm_draw_region_blend(ARegion *region, int view, bool blend) {
	if (!region->draw_buffer) {
		return;
	}

	/* Alpha is always 1, except when blend timer is running. */
	float alpha = 1.0f;
	if (alpha <= 0.0f) {
		return;
	}

	if (!blend) {
		alpha = 1.0f;
	}

	/* #wmOrtho for the screen has this same offset. */
	const float halfx = GLA_PIXEL_OFS / (LIB_rcti_size_x(&region->winrct) + 1);
	const float halfy = GLA_PIXEL_OFS / (LIB_rcti_size_y(&region->winrct) + 1);

	rcti rect_geo = region->winrct;
	rect_geo.xmax += 1;
	rect_geo.ymax += 1;

	rctf rect_tex;
	rect_tex.xmin = halfx;
	rect_tex.ymin = halfy;
	rect_tex.xmax = 1.0f + halfx;
	rect_tex.ymax = 1.0f + halfy;

	float alpha_easing = 1.0f - alpha;
	alpha_easing = 1.0f - alpha_easing * alpha_easing;

	/* Slide vertical panels. */
	float ofs_x = LIB_rcti_size_x(&region->winrct) * (1.0f - alpha_easing);
	if (RGN_ALIGN_ENUM_FROM_MASK(region->alignment) == RGN_ALIGN_RIGHT) {
		rect_geo.xmin += ofs_x;
		rect_tex.xmax *= alpha_easing;
		alpha = 1.0f;
	}
	else if (RGN_ALIGN_ENUM_FROM_MASK(region->alignment) == RGN_ALIGN_LEFT) {
		rect_geo.xmax -= ofs_x;
		rect_tex.xmin += 1.0f - alpha_easing;
		alpha = 1.0f;
	}

	/* Not the same layout as #rctf/#rcti. */
	const float rectt[4] = {rect_tex.xmin, rect_tex.ymin, rect_tex.xmax, rect_tex.ymax};
	const float rectg[4] = {rect_geo.xmin, rect_geo.ymin, rect_geo.xmax, rect_geo.ymax};

	if (blend) {
		GPU_blend(GPU_BLEND_ALPHA);
	}

	/* Setup actual texture. */
	GPUTexture *texture = WM_draw_region_texture(region, view);

	GPUShader *shader = GPU_shader_get_builtin_shader(GPU_SHADER_2D_IMAGE_RECT_COLOR);
	GPU_shader_bind(shader);

	int color_loc = GPU_shader_get_builtin_uniform(shader, GPU_UNIFORM_COLOR);
	int rect_tex_loc = GPU_shader_get_uniform(shader, "rect_icon");
	int rect_geo_loc = GPU_shader_get_uniform(shader, "rect_geom");
	int texture_bind_loc = GPU_shader_get_sampler_binding(shader, "image");

	GPU_texture_bind(texture, texture_bind_loc);

	GPU_shader_uniform_float_ex(shader, rect_tex_loc, 4, 1, rectt);
	GPU_shader_uniform_float_ex(shader, rect_geo_loc, 4, 1, rectg);
	GPU_shader_uniform_float_ex(shader, color_loc, 4, 1, (const float[4]){1, 1, 1, 1});

	GPUBatch *quad = GPU_batch_preset_quad();
	GPU_batch_set_shader(quad, shader);
	GPU_batch_draw(quad);

	GPU_texture_unbind(texture);

	if (blend) {
		GPU_blend(GPU_BLEND_NONE);
	}
}

struct GPUViewport *WM_draw_region_get_bound_viewport(struct ARegion *region) {
	if (!region->draw_buffer) {
		return NULL;
	}

	/** Since we are rendering the viewport should be used instead of the offscreen drawing. */
	ROSE_assert(region->draw_buffer->viewport);
	return region->draw_buffer->viewport;
}

GPUTexture *WM_draw_region_texture(ARegion *region, int view) {
	if (!region->draw_buffer) {
		return NULL;
	}

	GPUViewport *viewport = region->draw_buffer->viewport;
	if (viewport) {
		return GPU_viewport_color_texture(viewport, view);
	}
	return GPU_offscreen_color_texture(region->draw_buffer->offscreen);
}

void WM_draw_region_free(ARegion *region) {
	wm_draw_region_buffer_free(region);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Window Drawing Matrix)
 * \{ */

void WM_ortho_2d(float x1, float x2, float y1, float y2) {
	/* prevent opengl from generating errors */
	if (x2 == x1) {
		x2 += 1.0f;
	}
	if (y2 == y1) {
		y2 += 1.0f;
	}

	GPU_matrix_ortho_set(x1, x2, y1, y2, GPU_MATRIX_ORTHO_CLIP_NEAR_DEFAULT, GPU_MATRIX_ORTHO_CLIP_FAR_DEFAULT);
}

void WM_ortho_2d_offset(const float x, const float y, const float ofs) {
	WM_ortho_2d(ofs, x + ofs, ofs, y + ofs);
}

void WM_ortho_2d_pixelspace(const float x, const float y) {
	WM_ortho_2d_offset(x, y, -GLA_PIXEL_OFS);
}

void WM_window_viewport(wmWindow *window) {
	int width = WM_window_size_x(window);
	int height = WM_window_size_y(window);

	GPU_viewport(0, 0, width, height);
	GPU_scissor(0, 0, width, height);

	WM_ortho_2d_pixelspace(width, height);
	GPU_matrix_identity_set();
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Window Drawing (Draw All)
 *
 * Reference method, draw all each time.
 * \{ */

typedef struct WindowDrawCB {
	struct WindowDrawCB *next, *prev;

	void (*draw)(const struct wmWindow *, void *);
	void *customdata;

} WindowDrawCB;

void *WM_draw_cb_activate(wmWindow *window, void (*draw)(const struct wmWindow *, void *), void *customdata) {
	WindowDrawCB *wdc = MEM_callocN(sizeof(*wdc), "WindowDrawCB");

	LIB_addtail(&window->drawcalls, wdc);
	wdc->draw = draw;
	wdc->customdata = customdata;

	return wdc;
}

void WM_draw_cb_exit(wmWindow *window, void *handle) {
	LISTBASE_FOREACH(WindowDrawCB *, wdc, &window->drawcalls) {
		if (wdc == (WindowDrawCB *)handle) {
			LIB_remlink(&window->drawcalls, wdc);
			MEM_freeN(wdc);
			return;
		}
	}
}

static void wm_draw_callbacks(wmWindow *window) {
	LISTBASE_FOREACH(WindowDrawCB *, wdc, &window->drawcalls) {
		wdc->draw(window, wdc->customdata);
	}
}

/** \} */

ROSE_INLINE void wm_window_set_drawable(WindowManager *wm, wmWindow *window, bool activate) {
	ROSE_assert(ELEM(wm->windrawable, NULL, window));

	wm->windrawable = window;
	if (activate) {
		GTK_window_make_context_current(window->handle);
	}
	GPU_context_active_set(window->context);
}

void wm_window_clear_drawable(WindowManager *wm) {
	wm->windrawable = NULL;
}

void wm_window_reset_drawable(WindowManager *wm) {
	wmWindow *win = wm->windrawable;

	if (win && win->handle) {
		wm_window_clear_drawable(wm);
		wm_window_set_drawable(wm, win, true);
	}
}

void wm_window_make_drawable(WindowManager *wm, wmWindow *window) {
	if (wm->windrawable != window) {
		wm_window_clear_drawable(wm);
		wm_window_set_drawable(wm, window, true);
	}
}

ROSE_INLINE void wm_draw_window_offscreen(rContext *C, wmWindow *window) {
	Screen *screen = WM_window_get_active_screen(window);
	if (!screen) {
		return;
	}

	WindowManager *wm = CTX_wm_manager(C);

	if (screen->do_refresh) {
		ED_screen_refresh(wm, window);
	}

	CTX_wm_screen_set(C, screen);
	ED_screen_areas_iter(window, screen, area) {
		CTX_wm_area_set(C, area);

		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			const bool ignore_visibility = (region->flag & (RGN_FLAG_DYNAMIC_SIZE | RGN_FLAG_TOO_SMALL | RGN_FLAG_HIDDEN)) != 0;
			if (region->visible || ignore_visibility) {
				CTX_wm_region_set(C, region);
				ED_region_do_layout(C, region);
			}
		}
		CTX_wm_region_set(C, NULL);

		ED_area_update_region_sizes(wm, window, area);

		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			if (!region->visible) {
				continue;
			}

			const bool viewport = ELEM(area->spacetype, SPACE_VIEW3D) && ELEM(region->regiontype, RGN_TYPE_WINDOW);

			CTX_wm_region_set(C, region);
			wm_draw_region_buffer_create(region, viewport);
			wm_draw_region_bind(region, 0);
			ED_region_do_draw(C, region);
			wm_draw_region_unbind(region);
		}
		CTX_wm_region_set(C, NULL);
	}
	CTX_wm_area_set(C, NULL);

	LISTBASE_FOREACH(ARegion *, region, &screen->regionbase) {
		const bool ignore_visibility = (region->flag & (RGN_FLAG_DYNAMIC_SIZE | RGN_FLAG_TOO_SMALL | RGN_FLAG_HIDDEN)) != 0;
		if (region->visible || ignore_visibility) {
			CTX_wm_region_popup_set(C, region);
			ED_region_do_layout(C, region);
		}
	}
	CTX_wm_region_popup_set(C, NULL);

	/** Draw menus into their own frame-buffer. */
	LISTBASE_FOREACH(ARegion *, region, &screen->regionbase) {
		if (!region->visible) {
			continue;
		}

		CTX_wm_region_set(C, region);
		wm_draw_region_buffer_create(region, false);
		wm_draw_region_bind(region, 0);
		ED_region_do_draw(C, region);
		wm_draw_region_unbind(region);
	}
	CTX_wm_region_set(C, NULL);
	CTX_wm_screen_set(C, NULL);

	screen->do_draw = false;
}

ROSE_INLINE void wm_draw_window_onscreen(rContext *C, wmWindow *window, int view) {
	Screen *screen = WM_window_get_active_screen(window);

	GPU_matrix_push();
	GPU_matrix_push_projection();

	GPU_clear_color(0.0f, 0.0f, 0.0f, 1.0f);

	WM_window_viewport(window);

	/** A #ED_screen_areas_iter gives us the global areas first! */
	LISTBASE_FOREACH(ScrArea *, area, &screen->areabase) {
		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			if (!region->visible) {
				continue;
			}
			if (!region->overlap) {
				wm_draw_region_blit(region, view);
			}
		}
	}

	WM_window_viewport(window);

	LISTBASE_FOREACH(ScrArea *, area, &window->global_areas.areabase) {
		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			if (!region->visible) {
				continue;
			}
			if (!region->overlap) {
				wm_draw_region_blit(region, view);
			}
		}
	}

#if 0
	ED_screen_areas_iter(window, screen, area) {
		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			if (!region->visible) {
				continue;
			}
			if (region->overlap) {
				// wm_draw_region_blend(region, 0, true);
			}
		}
	}
#endif

	WM_window_viewport(window);

	LISTBASE_FOREACH(ARegion *, region, &screen->regionbase) {
		if (!region->visible) {
			continue;
		}
		wm_draw_region_blend(region, 0, true);
	}

	WM_window_viewport(window);

	wm_draw_callbacks(window);

	GPU_matrix_pop_projection();
	GPU_matrix_pop();
}

void wm_window_draw(rContext *C, wmWindow *window) {
	wm_draw_window_offscreen(C, window);
	wm_draw_window_onscreen(C, window, -1);
}

void wm_window_update_animation_time(WindowManager *wm, wmWindow *window) {
	Screen *screen = WM_window_get_active_screen(window);

	double t = GTK_elapsed_time(wm->handle);
	double dt = t - window->last_draw;

	window->delta_time = (float)dt;
	window->fps = 1.0f / (float)dt;

	/** 30 frames per second updates for the statistics. */
	if (t - window->runtime.last_frame_statistics_reset_time >= 0.5f) {
		double duration = t - window->runtime.last_frame_statistics_reset_time;
		memcpy(&window->runtime.last, &window->runtime.next, sizeof(window->runtime.last));
		window->runtime.last_frame_statistics_reset_time = t;

		// last
		window->runtime.last.frames_per_second /= duration;

		// next
		window->runtime.next.frames_per_second = 0;
		window->runtime.next.frame_min_time = INFINITY;
		window->runtime.next.frame_max_time = -INFINITY;

		ED_screen_areas_iter(window, screen, area) {
			if (area->spacetype == SPACE_STATUSBAR) {
				ED_area_tag_redraw_no_rebuild(area);
			}
		}
	}
	window->runtime.next.frames_per_second++;
	window->runtime.next.frame_min_time = ROSE_MIN(window->runtime.next.frame_min_time, 1e3f * dt);
	window->runtime.next.frame_max_time = ROSE_MAX(window->runtime.next.frame_max_time, 1e3f * dt);

	Scene *scene;
	if ((scene = WM_window_get_active_scene(window))) {
		KER_scene_time_step(scene, dt);
	}

	window->last_draw += dt;
}

static bool wm_draw_update_test_window_internal(Main *main, rContext *C, WindowManager *wm, wmWindow *win, bool allow_always_redraw) {
	Screen *screen = WM_window_get_active_screen(win);
	bool do_draw = false;
	bool do_time = false;

	double t = GTK_elapsed_time(wm->handle);

	if (win->maxfps != 0.0f) {
		do_time = t - win->last_draw >= 1.0f / win->maxfps;
	}
	else {
		do_time = true;
	}

	LISTBASE_FOREACH(ARegion *, region, &screen->regionbase) {
		if (region->visible && (region->flag & RGN_FLAG_REDRAW) != 0) {
			do_draw = do_time;
		}
		if (region->visible && (region->flag & RGN_FLAG_ALWAYS_REDRAW) != 0) {
			if (allow_always_redraw) {
				do_draw = do_time;
			}
		}
	}

	ED_screen_areas_iter(win, screen, area) {
		LISTBASE_FOREACH(ARegion *, region, &area->regionbase) {
			if (region->visible && (region->flag & RGN_FLAG_REDRAW) != 0) {
				do_draw = do_time;
			}
			if (region->visible && (region->flag & RGN_FLAG_ALWAYS_REDRAW) != 0) {
				if (allow_always_redraw) {
					do_draw = do_time;
				}
			}
		}
	}

	if (screen->do_refresh) {
		return true;
	}
	if (screen->do_draw) {
		return true;
	}

	return do_draw;
}

static bool wm_draw_update_test_window(Main *main, rContext *C, WindowManager *wm, wmWindow *win) {
	Screen *screen = WM_window_get_active_screen(win);
	bool allow_always_redraw = true;

	size_t total_drawable_windows = 0;
	LISTBASE_FOREACH(wmWindow *, window, &wm->windows) {
		if (!window->handle || GTK_window_is_minimized(window->handle)) {
			continue;
		}

		/**
		 * Count how many windows want to be drawn!
		 *
		 * \note If more than one window wants to be drawn we will ONLY allow
		 * the windows that do not have the RGN_FLAG_ALWAYS_REDRAW reason to redraw!
		 */
		if (true || wm_draw_update_test_window_internal(main, C, wm, win, false)) {
			total_drawable_windows++;
		}
	}

	if (total_drawable_windows > 1) {
		allow_always_redraw = false;
	}

	return wm_draw_update_test_window_internal(main, C, wm, win, allow_always_redraw);
}

void WM_do_draw(rContext *C) {
	WindowManager *wm = CTX_wm_manager(C);
	Main *main = CTX_data_main(C);

	GPU_context_main_lock();

	LISTBASE_FOREACH(wmWindow *, window, &wm->windows) {
		/** Do not render windows that are not visible. */
		if (!window->handle || GTK_window_is_minimized(window->handle)) {
			continue;
		}

		CTX_wm_window_set(C, window);

		/* Quick test to prevent changing window drawable. */
		if (wm_draw_update_test_window(main, C, wm, window)) {
			wm_window_update_animation_time(wm, window);
			wm_window_make_drawable(wm, window);
			wm_window_draw(C, window);

			GTK_window_swap_buffers(window->handle);
		}

		CTX_wm_window_set(C, NULL);
	}

	GPU_context_main_unlock();
}

/* -------------------------------------------------------------------- */
/** \name Projection
 * \{ */

void WM_get_projection_matrix(float r_mat[4][4], const rcti *rect) {
	int width = LIB_rcti_size_x(rect) + 1;
	int height = LIB_rcti_size_y(rect) + 1;
	const float near = GPU_MATRIX_ORTHO_CLIP_NEAR_DEFAULT;
	const float far = GPU_MATRIX_ORTHO_CLIP_FAR_DEFAULT;
	orthographic_m4(r_mat, 0.0f, (float)width, 0.0f, (float)height, near, far);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Render Context
 * \{ */

void *WM_render_context_create(struct WindowManager *wm) {
	if (!wm) {
		return NULL;
	}

	return GTK_render_create(wm->handle);
}

void WM_render_context_activate(void *render) {
	GTK_render_make_context_current(render);
}
void WM_render_context_release(void *render) {
	// GTK_render_make_context_current(NULL);
}

void WM_render_context_destroy(struct WindowManager *wm, void *render) {
	if (!wm) {
		return;
	}

	GTK_render_free(wm->handle, (struct GTKRender *)render);
}

/** \} */
