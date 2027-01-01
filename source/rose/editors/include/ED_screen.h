#ifndef ED_SCREEN_H
#define ED_SCREEN_H

#include "DNA_vector_types.h"

#include "LIB_utildefines.h"

#ifdef __cplusplus
extern "C" {
#endif

struct ARegion;
struct AZone;
struct Main;
struct ScrArea;
struct Screen;
struct Scene;
struct WindowManager;
struct rContext;
struct uiBlock;
struct wmRegionListenerParams;
struct wmKeyConfig;
struct wmWindow;

/* -------------------------------------------------------------------- */
/** \name Common Operator Utilities
 * \{ */

/**
 * For animation playback operator, stored in #bScreen.animtimer.customdata.
 */
typedef struct ScreenAnimData {
	struct ARegion *region;		/* do not read from this, only for comparing if region exists */
	int redraws;				/* flags for redrawing */
	int flag;					/* flags for playback */
	int frame_start;			/* frame that playback was started from */
	int frame_next;				/* next frame to go to (when ANIMPLAY_FLAG_USE_NEXT_FRAME is set) */
	double lagging_frame_count; /* used for frame dropping */
	bool from_anim_edit;		/* playback was invoked from animation editor */
} ScreenAnimData;

/** #ScreenAnimData.flag */
enum {
	/* user-setting - frame range is played backwards */
	ANIMPLAY_FLAG_REVERSE = (1 << 0),
	/* temporary - playback just jumped to the start/end */
	ANIMPLAY_FLAG_JUMPED = (1 << 1),
	/* drop frames as needed to maintain framerate */
	ANIMPLAY_FLAG_SYNC = (1 << 2),
	/* don't drop frames (and ignore SCE_FRAME_DROP flag) */
	ANIMPLAY_FLAG_NO_SYNC = (1 << 3),
	/* use nextfra at next timer update */
	ANIMPLAY_FLAG_USE_NEXT_FRAME = (1 << 4),
};

bool ED_operator_screen_active(struct rContext *C);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Screen Creation
 * \{ */

/**
 * Creates a new empty screen, with a single area initialzed as SPACE_EMPTY.
 */
struct Screen *ED_screen_add(struct Main *main, const char *name, const struct rcti *rect);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Region
 * \{ */

void ED_region_floating_init(struct ARegion *region);
void ED_region_pixelspace(struct ARegion *region);

void ED_region_clear(struct rContext *C, struct ARegion *region, const int colorid);
void ED_region_exit(struct rContext *C, struct ARegion *region);
void ED_region_do_layout(struct rContext *C, struct ARegion *region);
void ED_region_do_listen(struct wmRegionListenerParams *params);
void ED_region_do_draw(struct rContext *C, struct ARegion *region);
void ED_region_panels_do_draw(struct rContext *C, struct ARegion *region);

/**
 * If the region has tag RGN_FLAG_INDICATE_OVERFLOW then draw
 * a line or gradient on edges if there is content overflowing.
 */
void ED_region_draw_overflow_indication(const struct ScrArea *area, const struct ARegion *region, const struct rcti *mask);

void ED_region_update_rect(struct ARegion *region);

void ED_region_tag_redraw(struct ARegion *region);
void ED_region_tag_redraw_no_rebuild(struct ARegion *region);

void ED_region_header_init(struct WindowManager *wm, struct ARegion *region);
void ED_region_header_exit(struct WindowManager *wm, struct ARegion *region);
void ED_region_header_draw(struct rContext *C, struct ARegion *region);

void ED_region_default_init(struct WindowManager *wm, struct ARegion *region);
void ED_region_default_exit(struct WindowManager *wm, struct ARegion *region);

void ED_region_cursor_set(struct wmWindow *window, struct ScrArea *area, struct ARegion *region);

/**
 * \note This may return true for multiple overlapping regions.
 * If it matters, check overlapped regions first (#ARegion.overlap).
 */
bool ED_region_contains_xy(const struct ARegion *region, const int event_xy[2]);
/**
 * Similar to #KER_area_find_region_xy() but when \a event_xy intersects an overlapping region,
 * this returns the region that is visually under the cursor. E.g. when over the
 * transparent part of the region, it returns the region underneath.
 *
 * The overlapping region is determined using the #ED_region_contains_xy() query.
 */
struct ARegion *ED_area_find_region_xy_visual(const struct ScrArea *area, int regiontype, const int event_xy[2]);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Area
 * \{ */

struct ScrArea *ED_screen_temp_space_open(struct rContext *C, const char *title, const struct rcti *rect, int space_type);

void ED_area_newspace(struct rContext *C, struct ScrArea *area, int space_type);
void ED_area_prevspace(struct rContext *C, struct ScrArea *area);
void ED_area_init(struct WindowManager *wm, struct wmWindow *window, struct ScrArea *area);
void ED_area_exit(struct rContext *C, struct ScrArea *area);
void ED_area_data_copy(struct ScrArea *area_dst, struct ScrArea *area_src, const bool do_free);

void ED_area_status_text(struct ScrArea *area, const char *str);

void ED_area_tag_refresh(struct ScrArea *area);
void ED_area_do_refresh(struct rContext *C, struct ScrArea *area);
void ED_area_do_listen(struct wmSpaceTypeListenerParams *params);

void ED_area_tag_redraw(struct ScrArea *area);
void ED_area_tag_redraw_no_rebuild(struct ScrArea *area);

bool ED_area_is_global(const struct ScrArea *area);
int ED_area_global_size_y(const struct ScrArea *area);
int ED_area_header_size_y(const struct ScrArea *area);

/** Returns offset for next button in header. */
int ED_area_header_switch_button(const struct rContext *C, struct uiBlock *block, int yco);

struct AZone *ED_area_actionzone_find_xy(struct ScrArea *area, const int xy[2]);
struct AZone *ED_area_azones_update(struct ScrArea *area, const int xy[2]);

struct ScrArea *ED_screen_areas_iter_first(const struct wmWindow *win, const struct Screen *screen);
struct ScrArea *ED_screen_areas_iter_next(const struct Screen *screen, const struct ScrArea *area);

/* clang-format off */

/**
 * Iterate over all areas visible in the screen (screen as in everything
 * visible in the window, not just bScreen).
 * \note Skips global areas with flag GLOBAL_AREA_IS_HIDDEN.
 */
#define ED_screen_areas_iter(win, screen, area) \
	for (ScrArea *area = ED_screen_areas_iter_first(win, screen); area != NULL; area = ED_screen_areas_iter_next(screen, area))

#define ED_screen_verts_first(win, screen) \
	((win)->global_areas.vertbase.first ? (ScrVert *)(win)->global_areas.vertbase.first : (ScrVert *)(screen)->vertbase.first)
#define ED_screen_verts_next(win, screen, vert) \
	((vert == (ScrVert *)(win)->global_areas.vertbase.last) ? (ScrVert *)(screen)->vertbase.first : vert->next)
#define ED_screen_verts_iter(win, screen, vert) \
	for (ScrVert *vert = ED_screen_verts_first(win, screen); vert != NULL; vert = ED_screen_verts_next(win, screen, vert))

/* clang-format on */

void ED_area_update_region_sizes(struct WindowManager *wm, struct wmWindow *window, struct ScrArea *area);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Panel
 * \{ */

void ED_region_panels_init(struct WindowManager *wm, struct ARegion *region);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Screen
 * \{ */

/**
 * Default key-maps, bit-flags (matches order of evaluation).
 */
enum {
	ED_KEYMAP_UI = (1 << 1),
	ED_KEYMAP_VIEW2D = (1 << 4),
};

void ED_screen_set_active_region(struct rContext *C, struct wmWindow *window, const int xy[2]);
void ED_screen_exit(struct rContext *C, struct wmWindow *window, struct Screen *screen);

void ED_screen_refresh(struct WindowManager *wm, struct wmWindow *window);
void ED_screen_global_areas_refresh(struct wmWindow *window);
void ED_screen_full_prevspace(struct rContext *C, struct ScrArea *area);

bool ED_screen_area_active(struct rContext *C);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Scene
 * \{ */

void ED_screen_scene_change(struct rContext *C, struct wmWindow *window, struct Scene *scene);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Scene Animation
 * \{ */

/**
 * redraws: uses defines from `stime->redraws`
 * \param enable: 1 - forward on, -1 - backwards on, 0 - off.
 */
void ED_screen_animation_timer(struct rContext *C, int redraws, int sync, int enable);
void ED_screen_animation_timer_update(struct Screen *screen, int redraws);

void ED_update_for_newframe(struct Main *main, struct Depsgraph *depsgraph);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Screen Operators
 * \{ */

struct Screen *ED_screen_animation_playing(const struct WindowManager *wm);

void ED_operatortypes_screen(void);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Screen KeyMaps
 * \{ */

void ED_spacetypes_keymap(struct wmKeyConfig *keyconf);

void ED_keymap_screen(struct wmKeyConfig *keyconf);

/** \} */

#ifdef __cplusplus
}
#endif

#endif	// ED_SCREEN_H
