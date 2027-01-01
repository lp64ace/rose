#ifndef WM_API_H
#define WM_API_H

#include "DNA_windowmanager_types.h"

#include "LIB_utildefines.h"

#include "WM_handler.h"

#ifdef __cplusplus
extern "C" {
#endif

struct rContext;
struct PanelType;
struct EnumPropertyItem;
struct wmTimer;

/* -------------------------------------------------------------------- */
/** \name Main Loop
 * \{ */

void WM_init(struct rContext *C);
void WM_main(struct rContext *C);
void WM_exit(struct rContext *C);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Projection
 * \{ */

void WM_get_projection_matrix(float r_mat[4][4], const struct rcti *rect);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Clipboard
 * \{ */

char *WM_clipboard_text_get_firstline(struct rContext *C, bool selection, unsigned int *r_len);
void WM_clipboard_text_set(struct rContext *C, const char *buf, bool selection);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Time
 * \{ */

typedef struct wmTimer {
	struct wmTimer *prev, *next;

	/** Window this timer is attached to (optional). */
	struct wmWindow *window;

	/** Set by timer user. */
	double time_step;
	/** Set by timer user, goes to event system. */
	int event_type;
	/** Various flags controlling timer options, see below. */
	int flag;
	/** Set by timer user, to allow custom values. */
	void *customdata;

	/** Total running time in seconds. */
	double time_duration;
	/** Time since previous step in seconds. */
	double time_delta;

	/** Internal, last time timer was activated. */
	double time_last;
	/** Internal, next time we want to activate the timer. */
	double time_next;
	/** Internal, when the timer started. */
	double time_start;
	/** Internal, put timers to sleep when needed. */
	bool sleep;
} wmTimer;

/** #wmTimer->flag */
enum {
	/** Do not attempt to free custom-data pointer even if non-NULL. */
	WM_TIMER_NO_FREE_CUSTOM_DATA = 1 << 0,

	/* Internal flags, should not be used outside of WM code. */
	/**
	 * This timer has been tagged for removal and deletion, handled by WM code to ensure timers are
	 * deleted in a safe context.
	 */
	WM_TIMER_TAGGED_FOR_REMOVAL = 1 << 16,
};

double WM_time(struct rContext *C);
/**
 * This timer system only gives maximum 1 timer event per redraw cycle,
 * to prevent queues to get overloaded.
 * - Timer handlers should check for delta to decide if they just update, or follow real time.
 * - Timer handlers can also set duration to match frames passed.
 *
 * \param sleep_us_p: The number of microseconds to sleep which may be reduced by this function
 * to account for timers that would run during the anticipated sleep period.
 */
bool WM_window_timers_process(struct rContext *C, int *r_sleep_us);

/**
 * At maximum, every time_step seconds it triggers `event_type` events.
 */
struct wmTimer *WM_event_timer_add(struct WindowManager *wm, struct wmWindow *window, int event_type, double time_step);
void WM_event_timer_free_data(struct wmTimer *timer);

/**
 * Mark the given `timer` to be removed, actual removal and deletion is deferred and handled
 * internally by the window manager code.
 */
void WM_event_timer_remove(struct WindowManager *wm, struct wmWindow *win, struct wmTimer *timer);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Render Context
 * \{ */

void *WM_render_context_create(struct WindowManager *wm);
void WM_render_context_activate(void *render);
void WM_render_context_release(void *render);
void WM_render_context_destroy(struct WindowManager *wm, void *render);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Worker
 * \{ */

/**
 * Communication/status data owned by the wmJob, and passed to the worker code when calling
 * `startjob` callback.
 *
 * `OUTPUT` members mean that they are defined by the worker thread, and read/used by the wmJob
 * management code from the main thread. And vice-versa for `INPUT` members.
 *
 * \warning There is currently no thread-safety or synchronization when accessing these values.
 * This is fine as long as:
 *   - All members are independent of each other, value-wise.
 *   - Each member is 'simple enough' that accessing it or setting it can be considered as atomic.
 *   - There is no requirement of immediate synchronization of these values between the main
 *     controlling thread (i.e. wmJob management code) and the worker thread.
 */
typedef struct wmJobWorkerStatus {
	/**
	 * OUTPUT - Set to true by the worker to request update processing from the main thread (as part
	 * of the wmJob 'event loop', see #wm_jobs_timer).
	 */
	bool do_update;

	/**
	 * INPUT - Set by the wmJob management code to request a worker to stop/abort its processing.
	 *
	 * \note Some job types (rendering or baking ones e.g.) also use the #Global.is_break flag to
	 * cancel their processing.
	 */
	bool stop;

	/** OUTPUT - Progress as reported by the worker, from `0.0f` to `1.0f`. */
	float progress;
} wmJobWorkerStatus;

/** \} */

/* -------------------------------------------------------------------- */
/** \name Operator Type
 * \{ */

typedef struct wmOperatorType {
	struct wmOperatorType *prev, *next;

	const char *name;
	const char *idname;
	const char *description;

	int flag;

	/**
	 * This callback executes the operator without any interactive input,
	 * parameters may be provided through operator properties. cannot use
	 * any interface code or input device state.
	 * See defines below for return values.
	 */
	wmOperatorStatus (*exec)(struct rContext *C, struct wmOperator *op);

	/**
	 * For modal temporary operators, initially invoke is called, then
	 * any further events are handled in #modal. If the operation is
	 * canceled due to some external reason, cancel is called
	 * See defines below for return values.
	 */
	wmOperatorStatus (*invoke)(struct rContext *C, struct wmOperator *op, const struct wmEvent *event);

	/**
	 * This callback executes on a running operator whenever as property
	 * is changed. It can correct its own properties or report errors for
	 * invalid settings in exceptional cases.
	 * Boolean return value, True denotes a change has been made and to redraw.
	 */
	bool (*check)(struct rContext *C, struct wmOperator *op);

	/**
	 * Called when a modal operator is canceled (not used often).
	 * Internal cleanup can be done here if needed.
	 */
	void (*cancel)(struct rContext *C, struct wmOperator *op);

	/**
	 * Modal is used for operators which continuously run. Fly mode, knife tool, circle select are
	 * all examples of modal operators. Modal operators can handle events which would normally invoke
	 * or execute other operators. They keep running until they don't return
	 * `OPERATOR_RUNNING_MODAL`.
	 */
	wmOperatorStatus (*modal)(struct rContext *C, struct wmOperator *op, const struct wmEvent *event);

	/** Verify if enabled in the current context, use #WM_keymap_poll instead of direct calls. */
	bool (*poll)(struct rContext *);

	/** RNA for properties. */
	struct StructRNA *srna;
	/** Pointer to modal keymap, do not free! */
	struct wmKeyMap *modalkeymap;
} wmOperatorType;

enum {
	OPTYPE_BLOCKING = 1 << 0,
	OPTYPE_INTERNAL = 1 << 1,
	OPTYPE_MODAL_PRIORITY = 1 << 2,
};

bool WM_operator_last_properties_init(struct wmOperator *op);
bool WM_operator_last_properties_store(struct wmOperator *op);

const char *WM_operatortype_name(struct wmOperatorType *ot, struct PointerRNA *pointer);

void WM_operatortype_append(void (*opfunc)(struct wmOperatorType *ot));
void WM_operatortype_clear(void);
void WM_operatortypes_register();

void WM_OT_open_mainfile(struct wmOperatorType *ot);
void WM_OT_save_mainfile(struct wmOperatorType *ot);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Notifier
 * \{ */

void WM_event_add_notifier_ex(struct WindowManager *wm, const struct wmWindow *win, unsigned int type, void *reference);
void WM_event_add_notifier(const struct rContext *C, unsigned int type, void *reference);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Operator
 * \{ */

wmOperatorStatus WM_operator_name_call_ptr(struct rContext *C, struct wmOperatorType *ot, eOpCallContext context, struct PointerRNA *ptr, const struct wmEvent *event);

struct wmOperatorType *WM_operatortype_find(const char *idname, bool quiet);

bool WM_operator_poll(struct rContext *C, struct wmOperatorType *ot);

void WM_operator_type_set(struct wmOperator *op, struct wmOperatorType *ot);
void WM_operator_properties_filesel(struct wmOperatorType *ot, int filter, int type, int action, int flag);
void WM_operator_properties_alloc(struct PointerRNA **ptr, struct IDProperty **properties, const char *opstring);
bool WM_operator_properties_default(struct PointerRNA *ptr, bool do_update);
void WM_operator_properties_free(struct PointerRNA *ptr);
void WM_operator_free(struct wmOperator *op);

/** \} */

/* -------------------------------------------------------------------- */
/** \name PanelType
 * \{ */

void WM_panel_type_init();
void WM_panel_type_exit();
void WM_panel_type_add(struct PanelType *pt);
void WM_panel_type_remove(struct PanelType *pt);

struct PanelType *WM_panel_type_find(const char *idname, bool quiet);

/** \} */

/* -------------------------------------------------------------------- */
/** \name KeyMap
 * \{ */

typedef struct wmEventHandler_KeymapResult {
	struct wmKeyMap *keymaps[3];
	int totkeymaps;
} wmEventHandler_KeymapResult;

struct wmKeyMap *WM_keymap_ensure(struct wmKeyConfig *keyconf, const char *idname, int spaceid, int regionid);
struct wmKeyMap *WM_keymap_active(struct WindowManager *wm, struct wmKeyMap *keymap);
struct wmKeyMap *WM_modalkeymap_ensure(struct wmKeyConfig *keyconf, const char *idname, const struct EnumPropertyItem *items);

bool WM_keymap_poll(struct rContext *C, struct wmKeyMap *keymap);

/** Parameters for matching events, passed into functions that create key-map items. */
typedef struct KeyMapItem_Params {
	/** #wmKeyMapItem.type. */
	int type;
	/** #wmKeyMapItem.val. */
	int value;
	/**
	 * This value is used to initialize #wmKeyMapItem `ctrl, shift, alt, oskey, hyper`.
	 *
	 * Valid values:
	 *
	 * - Combinations of: #KM_SHIFT, #KM_CTRL, #KM_ALT, #KM_OSKEY, #KM_HYPER.
	 *   Are mapped to #KM_MOD_HELD.
	 * - Combinations of the modifier flags bit-shifted using #KMI_PARAMS_MOD_TO_ANY.
	 *   Are mapped to #KM_ANY.
	 * - The value #KM_ANY is represents all modifiers being set to #KM_ANY.
	 */
	int modifier;
} KeyMapItem_Params;

/**
 * Use to assign modifiers to #KeyMapItem_Params::modifier
 * which can have any state (held or released).
 */
#define KMI_PARAMS_MOD_TO_ANY(mod) ((mod) << 8)
/**
 * Use to read modifiers from #KeyMapItem_Params::modifier
 * which can have any state (held or released).
 */
#define KMI_PARAMS_MOD_FROM_ANY(mod) ((mod) >> 8)

struct wmKeyMapItem *WM_modalkeymap_add_item(struct wmKeyMap *km, const KeyMapItem_Params *params, int value);
struct wmKeyMapItem *WM_keymap_add_item(struct wmKeyMap *keymap, const char *idname, const KeyMapItem_Params *params);
struct wmKeyConfig *WM_keyconfig_new(struct WindowManager *wm, const char *idname);

char *WM_key_event_operator_string(const struct rContext *C, const char *opname, eOpCallContext context, struct IDProperty *properties, bool is_strict);

void WM_modalkeymap_assign(struct wmKeyMap *km, const char *opname);
void WM_keyconfig_free(struct wmKeyConfig *keyconf);

/** \} */

/* -------------------------------------------------------------------- */
/** \name Event
 * \{ */

int WM_userdef_event_type_from_keymap_type(int kmitype);

void WM_event_get_keymaps_from_handler(struct WindowManager *wm, struct wmWindow *win, struct wmEventHandler_Keymap *handler, struct wmEventHandler_KeymapResult *km_result);

void WM_event_drag_start_mval(const struct wmEvent *event, const struct ARegion *region, int r_mval[2]);
void WM_event_drag_start_mval_fl(const struct wmEvent *event, const struct ARegion *region, float r_mval[2]);

int WM_event_key(struct rContext *C, int key);

/** \} */

#ifdef __cplusplus
}
#endif

#endif	// WM_API_H
