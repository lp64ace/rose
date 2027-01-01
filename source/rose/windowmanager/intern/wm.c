#include "MEM_guardedalloc.h"

#include "DNA_mesh_types.h"
#include "DNA_space_types.h"

#include "RNA_access.h"

#include "DRW_engine.h"

#include "KER_action.h"
#include "KER_anim_data.h"
#include "KER_camera.h"
#include "KER_collection.h"
#include "KER_context.h"
#include "KER_cpp_types.h"
#include "KER_idtype.h"
#include "KER_layer.h"
#include "KER_lib_id.h"
#include "KER_lib_query.h"
#include "KER_main.h"
#include "KER_mesh.h"
#include "KER_modifier.h"
#include "KER_nla.h"
#include "KER_object.h"
#include "KER_report.h"
#include "KER_rose.h"
#include "KER_rosefile.h"
#include "KER_scene.h"

#include "WM_api.h"
#include "WM_draw.h"
#include "WM_event.h"
#include "WM_handler.h"
#include "WM_window.h"

#include "ED_screen.h"
#include "ED_space_api.h"

#include "GPU_context.h"
#include "GPU_init_exit.h"

#include "LIB_listbase.h"
#include "LIB_math_base.h"
#include "LIB_math_geom.h"
#include "LIB_math_matrix.h"
#include "LIB_string.h"
#include "LIB_utildefines.h"

#include "IO_fbx.h"

#include "GTK_api.h"
#include "RFT_api.h"

#include "DEG_depsgraph.h"
#include "DEG_depsgraph_build.h"

#include "RLO_readfile.h"
#include "RLO_writefile.h"

#include <stdio.h>

/* -------------------------------------------------------------------- */
/** \name Window Updates
 * \{ */

ROSE_INLINE bool wm_window_update_pos(wmWindow *window, int x, int y) {
	if (window->posx != x || window->posy != y) {
		window->posx = x;
		window->posy = y;
		return true;
	}
	return false;
}

ROSE_INLINE bool wm_window_update_size(wmWindow *window, int x, int y) {
	if (window->sizex != x || window->sizey != y) {
		window->sizex = x;
		window->sizey = y;
		return true;
	}
	return false;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Handle Window Events
 * \{ */

ROSE_INLINE wmWindow *wm_window_find(WindowManager *wm, void *handle) {
	LISTBASE_FOREACH(wmWindow *, window, &wm->windows) {
		if (window->handle == handle) {
			return window;
		}
	}
	return NULL;
}

ROSE_INLINE void wm_handle_destroy_event(struct GTKWindow *handle, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	CTX_wm_window_set(C, window);
	WM_window_close(C, window, false);
	CTX_wm_window_set(C, NULL);
}

ROSE_INLINE void wm_handle_size_event(struct GTKWindow *handle, int x, int y, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	if (GTK_window_is_minimized(handle)) {
		return;
	}

	if (wm_window_update_size(window, x, y)) {
		/** Resize events block the main loop so we need to manually draw the window. */
		ED_screen_refresh(wm, window);
		WM_do_draw(C);
	}
}

ROSE_INLINE void wm_handle_move_event(struct GTKWindow *handle, int x, int y, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	if (GTK_window_is_minimized(handle)) {
		return;
	}

	if (wm_window_update_pos(window, x, y)) {
		/** Move events block the main loop so we need to manually draw the window. */
		ED_screen_refresh(wm, window);
		WM_do_draw(C);
	}
}

ROSE_INLINE void wm_handle_activate_event(struct GTKWindow *handle, bool activate, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	wm_event_add_tiny_window_activate(wm, window, activate);
}

ROSE_INLINE void wm_handle_mouse_event(struct GTKWindow *handle, int x, int y, float time, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	wm_event_add_tiny_window_mouse_button(wm, window, GTK_EVT_MOUSEMOVE, 0, x, y, time);
}

ROSE_INLINE void wm_handle_wheel_event(struct GTKWindow *handle, int dx, int dy, float time, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	wm_event_add_tiny_window_mouse_button(wm, window, GTK_EVT_MOUSESCROLL, 0, dx, dy, time);
}

ROSE_INLINE void wm_handle_button_down_event(struct GTKWindow *handle, int button, int x, int y, float time, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	wm_event_add_tiny_window_mouse_button(wm, window, GTK_EVT_BUTTONDOWN, button, x, y, time);
}

ROSE_INLINE void wm_handle_button_up_event(struct GTKWindow *handle, int button, int x, int y, float time, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	wm_event_add_tiny_window_mouse_button(wm, window, GTK_EVT_BUTTONUP, button, x, y, time);
}

ROSE_INLINE void wm_handle_key_down_event(struct GTKWindow *handle, int key, bool repeat, char utf8[4], float time, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	wm_event_add_tiny_window_key(wm, window, GTK_EVT_KEYDOWN, key, repeat, utf8, time);
}

ROSE_INLINE void wm_handle_key_up_event(struct GTKWindow *handle, int key, float time, void *userdata) {
	rContext *C = (struct rContext *)userdata;

	WindowManager *wm = CTX_wm_manager(C);

	wmWindow *window = wm_window_find(wm, handle);
	if (!window) {
		return;
	}

	wm_event_add_tiny_window_key(wm, window, GTK_EVT_KEYUP, key, false, NULL, time);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Init & Exit Methods
 * \{ */

ROSE_INLINE void wm_init_scene(rContext *C, Main *main, struct wmWindow *window) {
	Scene *scene = KER_scene_new(main, "Scene");

	ED_screen_scene_change(C, window, scene);

	return;

	RoseFileData *rfd = KER_rosefile_read("C:\\Users\\Jim\\Documents\\default15.rose", 0);
	if (rfd) {
		KER_rosefile_read_setup(C, rfd);
	}
}

void WM_keyconfig_init(rContext *C) {
	WindowManager *wm = CTX_wm_manager(C);

	if (wm->runtime->defaultconf == NULL) {
		wm->runtime->defaultconf = WM_keyconfig_new(wm, "Rose");
	}

	WM_keymap_window(wm->runtime->defaultconf);

	ED_spacetypes_keymap(wm->runtime->defaultconf);
}

ROSE_INLINE void wm_init_manager(rContext *C, struct Main *main) {
	WindowManager *wm = (WindowManager *)KER_id_new(main, ID_WM, "WindowManager");
	if (!wm) {
		return;
	}

	CTX_data_main_set(C, main);
	CTX_wm_manager_set(C, wm);

	GTK_window_manager_destroy_callback(wm->handle, wm_handle_destroy_event, C);
	GTK_window_manager_resize_callback(wm->handle, wm_handle_size_event, C);
	GTK_window_manager_move_callback(wm->handle, wm_handle_move_event, C);
	GTK_window_manager_activate_callback(wm->handle, wm_handle_activate_event, C);
	GTK_window_manager_mouse_callback(wm->handle, wm_handle_mouse_event, C);
	GTK_window_manager_wheel_callback(wm->handle, wm_handle_wheel_event, C);
	GTK_window_manager_button_down_callback(wm->handle, wm_handle_button_down_event, C);
	GTK_window_manager_button_up_callback(wm->handle, wm_handle_button_up_event, C);
	GTK_window_manager_key_down_callback(wm->handle, wm_handle_key_down_event, C);
	GTK_window_manager_key_up_callback(wm->handle, wm_handle_key_up_event, C);

	WM_keyconfig_init(C);

	wmWindow *window = WM_window_open(C, "Rose", SPACE_EMPTY, false);
	if (!window) {
		return;
	}

	CTX_wm_window_set(C, window);
	wm_init_scene(C, main, window);
	CTX_wm_window_set(C, NULL);
}

void WM_init(rContext *C) {
	KER_cpp_types_init();
	KER_idtype_init();

	WM_panel_type_init();

	RNA_init();

	Main *main = KER_main_new();
	KER_rose_userdef_init();
	KER_rose_globals_init();
	KER_rose_globals_main_replace(main);

	DRW_engines_register();

	WM_operatortypes_register();

	RFT_init();

	ED_spacetypes_init();

	wm_init_manager(C, main);
}

void WM_main(rContext *C) {
	WindowManager *wm = CTX_wm_manager(C);

	wm_event_do_refresh_wm_and_depsgraph(C);

	const int sleep = 1;
	while (true) {
		bool poll = false;
		if ((poll = (wm->handle && GTK_window_manager_has_events(wm->handle)))) {
			/** Handle all pending operating system events. */
			GTK_window_manager_poll(wm->handle);
		}
		poll |= WM_window_timers_process(C, &sleep);

		/**
		 * This order is strict!
		 * 
		 * 1. Operators
		 * These might update values in the running applications, like RNA properties, etc.
		 * !This generates notifier events!
		 * 
		 * 2. Notifiers
		 * Trigger all the notifiers so that the windows/areas/regions and rest of the UI can 
		 * update to the new values imposed by the operators.
		 * 
		 * 3. Draw
		 * Draw the updated viewport and UI with correct values.
		 * 
		 * Touch this and I will touch you...!
		 */

		WM_do_handlers(C);
		WM_do_notifiers(C);
		WM_do_draw(C);

		if (!poll && /* is not in rendering - we do not throttle render loop */ 0) {
			GTK_sleep(sleep);
		}
	}
}

void WM_exit(rContext *C) {
	KER_rose_globals_clear();
	KER_rose_userdef_clear();

	RFT_exit();

	RNA_exit();

	ED_spacetypes_exit();
	WM_operatortype_clear();

	WM_panel_type_exit();

	CTX_free(C);

	KER_rose_atexit();

	exit(0);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Clipboard
 * \{ */

char *WM_clipboard_text_get_firstline(rContext *C, bool selection, unsigned int *r_len) {
	WindowManager *wm = CTX_wm_manager(C);

	char *ret = NULL;
	if (!GTK_get_clipboard(wm->handle, &ret, r_len, selection)) {
		MEM_SAFE_FREE(ret);
	}
	else {
		const char *itr = LIB_strnext(ret, ret + *r_len, ret, '\n');
		ret[itr - ret] = '\0';
	}
	return ret;
}

void WM_clipboard_text_set(rContext *C, const char *buf, bool selection) {
	WindowManager *wm = CTX_wm_manager(C);

	if (!GTK_set_clipboard(wm->handle, buf, LIB_strlen(buf), selection)) {
		/** Handle error? */
	}
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Clipboard
 * \{ */

double wm_time(WindowManager *wm) {
	return GTK_elapsed_time(wm->handle);
}

double WM_time(rContext *C) {
	WindowManager *wm = CTX_wm_manager(C);

	return wm_time(wm);
}

wmTimer *WM_event_timer_add(WindowManager *wm, wmWindow *window, int event_type, double time_step) {
	ROSE_assert(ISTIMER(event_type));

	wmTimer *wt = (wmTimer *)MEM_callocN(sizeof(wmTimer), "wmTimer");
	ROSE_assert(time_step >= 0.0);

	wt->event_type = event_type;
	wt->time_last = wm_time(wm);
	wt->time_next = wt->time_last + time_step;
	wt->time_start = wt->time_last;
	wt->time_step = time_step;
	wt->window = window;

	LIB_addtail(&wm->runtime->timers, wt);

	return wt;
}

void WM_event_timer_free_data(wmTimer *timer) {
	if (timer->customdata != NULL && (timer->flag & WM_TIMER_NO_FREE_CUSTOM_DATA) == 0) {
		MEM_freeN(timer->customdata);
		timer->customdata = NULL;
	}
}

void WM_event_timer_remove(WindowManager *wm, wmWindow *win, wmTimer *timer) {
	/* Extra security check. */
	if (!LIB_haslink(&wm->runtime->timers, timer)) {
		return;
	}

	timer->flag |= WM_TIMER_TAGGED_FOR_REMOVAL;

	/* There might be events in queue with this timer as customdata. */
	LISTBASE_FOREACH(wmWindow *, win, &wm->windows) {
		LISTBASE_FOREACH(wmEvent *, evt, &win->event_queue) {
			if (evt->customdata == timer) {
				evt->customdata = NULL;
				evt->type = EVENT_NONE; /* Timer users customdata, don't want `nullptr == nullptr`. */
			}
		}
	}

	/* Immediately free `customdata` if requested, so that invalid usages of that data after
	 * calling `WM_event_timer_remove` can be easily spotted (through ASAN errors e.g.). */
	WM_event_timer_free_data(timer);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Window Manage Runtime
 * \{ */

void WM_manager_runtime_init(WindowManager *manager) {
	WindowManager_Runtime *runtime = MEM_callocN(sizeof(WindowManager_Runtime), "WindowManager_Runtime");
	KER_reports_init(&runtime->reports, RPT_STORE);
	manager->runtime = runtime;
}

void WM_manager_runtime_free(WindowManager *manager) {
	if (manager->runtime) {
		WindowManager_Runtime *runtime = manager->runtime;
		KER_reports_free(&runtime->reports);
		MEM_freeN(runtime);
	}
	manager->runtime = NULL;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name WindowManager Data-block definition
 * \{ */

ROSE_INLINE void window_manager_init_data(struct ID *id) {
	WindowManager *wm = (WindowManager *)id;

	WM_manager_runtime_init(wm);

	wm->handle = GTK_window_manager_new(GTK_WINDOW_MANAGER_NONE);
	if (!wm->handle) {
		return;
	}

	WM_init_cursor_data();

	DRW_render_context_create(wm);
}

ROSE_INLINE void window_manager_free_data(struct ID *id) {
	WindowManager *wm = (WindowManager *)id;

	while (!LIB_listbase_is_empty(&wm->windows)) {
		WM_window_free(wm, (wmWindow *)wm->windows.first);
	}

	LIB_freelistN(&wm->notifier_queue);

	wmOperator *op;
	while ((op = LIB_pophead(&wm->runtime->operators))) {
		WM_operator_free(op);
	}

	wmKeyConfig *keyconf;
	while ((keyconf = LIB_pophead(&wm->runtime->keyconfigs))) {
		WM_keyconfig_free(keyconf);
	}

	DRW_render_context_enable();

	DRW_engines_free();

	DRW_render_context_destroy(wm);

	WM_manager_runtime_free(wm);

	if (wm->handle) {
		GTK_window_manager_free(wm->handle);
		wm->handle = NULL;
	}
}

ROSE_INLINE void window_manager_foreach_id(struct ID *id, struct LibraryForeachIDData *data) {
	WindowManager *wm = (WindowManager *)id;

	LISTBASE_FOREACH(wmWindow *, window, &wm->windows) {
		KER_LIB_FOREACHID_PROCESS_ID(data, window->screen, IDWALK_CB_USER);
	}
}

IDTypeInfo IDType_ID_WM = {
	.idcode = ID_WM,

	.filter = FILTER_ID_WM,
	.depends = 0,
	.index = INDEX_ID_WM,
	.size = sizeof(WindowManager),

	.name = "WindowManager",
	.name_plural = "Window Managers",

	.flag = IDTYPE_FLAGS_NO_COPY | IDTYPE_FLAGS_NO_ANIMDATA,

	.init_data = window_manager_init_data,
	.copy_data = NULL,
	.free_data = window_manager_free_data,

	.foreach_id = window_manager_foreach_id,

	.write = NULL,
	.read_data = NULL,
	.read_lib = NULL,
};

/** \} */
