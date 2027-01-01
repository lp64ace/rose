#ifndef DNA_WINDOWMANAGER_TYPES_H
#define DNA_WINDOWMANAGER_TYPES_H

#include "DNA_ID.h"
#include "DNA_listbase.h"
#include "DNA_screen_types.h"

struct IDProperty;

#ifdef __cplusplus
extern "C" {
#endif

struct rContext;
struct wmEvent;

typedef struct wmWindow_Runtime {
	struct statistics {
		float frames_per_second;
		float frame_min_time;  // ms
		float frame_max_time;  // ms
	} last, next;

	float last_frame_statistics_reset_time;
} wmWindow_Runtime;

typedef struct wmWindow {
	struct wmWindow *prev, *next;

	/**
	 * This is the handle of the backend system that we are using,
	 * this handle does not belong to us but is the linking part between TinyWindow and WindowManager.
	 */
	void *handle;
	void *context;

	struct wmWindow *parent;
	struct Screen *screen;
	struct Scene *scene;
	/** Global areas aren't part of the screen, but part of the window directly. */
	struct ScrAreaMap global_areas;

	char view_layer_name[64];

	int flag;
	int posx;
	int posy;
	int sizex;
	int sizey;

	double last_draw;
	float delta_time;
	float fps;
	float maxfps;

	/** Internal window id, used for matching screens, greater than 0. */
	int winid;

	int cursor;

	/** Event state regarding information about the previous events, managed by WindowManager. */
	struct wmEvent *event_state;
	struct wmEvent *event_last_handled;
	/** The time when the key is pressed, used to detect double-click events. */
	double prev_press_event_time;
	/**
	 * The queue of all the WindowManager processed events, these may include non-os related events.
	 * These will be dispatched to handlers, managed by WindowManager.
	 */
	ListBase event_queue;
	ListBase modalhandlers;
	ListBase handlers;
	ListBase drawcalls;

	wmWindow_Runtime runtime;
} wmWindow;

/** #wmWindow->flag */
enum {
	WINDOW_ADD_MOUSE_MOVE = 1 << 0,
	WINDOW_TAG_MOUSE_CURSOR = 1 << 1,
};

typedef struct Report {
	struct Report *prev, *next;

	int type;
	int flag;

	/** `LIB_strlen(message)`, saves some time calculating the word wrap. */
	int length;
	const char *typestr;
	const char *message;
} Report;

/** #Report->type */
enum {
	RPT_DEBUG = 1 << 0,
	RPT_INFO = 1 << 1,
	RPT_WARNING = 1 << 2,
	RPT_ERROR = 1 << 3,
};

typedef struct ReportList {
	int printlevel;
	int storelevel;
	int flag;

	ListBase reports;

	/** Mutex for thread-safety, runtime only. */
	void *lock;
} ReportList;

/** #ReportList->flag */
enum {
	RPT_PRINT = 1 << 0,
	RPT_STORE = 1 << 1,
	RPT_FREE = 1 << 2,

	/** Don't print (the owner of the #ReportList will handle printing to the `stdout`). */
	RPT_PRINT_HANDLED_BY_OWNER = 1 << 30,
};

typedef struct WindowManager_Runtime {
	struct wmKeyConfig *defaultconf;

	ListBase timers;
	ListBase operators;
	ListBase keymaps;
	ListBase keyconfigs;

	ReportList reports;
} WindowManager_Runtime;

typedef struct WindowManager {
	ID id;

	struct wmWindow *windrawable;

	/**
	 * This is the handle of the backend system that we are using,
	 * this handle does not belong to us but is the linking part between TinyWindow and WindowManager.
	 */
	void *handle;

	/** A list of all #wmWindow links that are allocated. */
	ListBase windows;
	ListBase notifier_queue;

	WindowManager_Runtime *runtime;
} WindowManager;

typedef struct wmNotifier {
	struct wmNotifier *prev, *next;

	const wmWindow *window;

	unsigned int category;
	unsigned int data;
	unsigned int subtype;
	unsigned int action;

	void *reference;
} wmNotifier;

/* Category type, 256 entries is enough, it can overlap. */
#define NOTE_CATEGORY 0xFF000000
/* Data type, 256 entries is enough, it can overlap. */
#define NOTE_DATA 0x00FF0000
/* Subtype, 256 entries too. */
#define NOTE_SUBTYPE 0x0000FF00
/* Action classification. */
#define NOTE_ACTION 0x000000FF

/** wmNotifier->category */
enum {
	NC_WM = 1 << 24,
	NC_WINDOW = 2 << 24,
	NC_SCREEN = 3 << 24,
	NC_SCENE = 4 << 24,
};

/** wmNotifier->data */
enum {
	/* NC_WM (window-manager). */
	ND_FILEREAD = 1 << 16,
	ND_FILESAVE = 2 << 16,

	/* NC_SCENE Scene. */
	ND_FRAME = 1 << 16,
	ND_FRAME_RANGE = 2 << 16,
};

typedef struct wmKeyMapItem {
	struct wmKeyMapItem *prev, *next;

	int flag;

	/* operator */

	/** Used to retrieve operator type pointer. */
	char idname[64];
	/** Operator properties, assigned to ptr->data and can be written to a file. */
	struct IDProperty *properties;

	/** If used, the item is from modal map. */
	int propvalue;

	/* event */

	/** Event code itself (#EVT_LEFTCTRLKEY, #LEFTMOUSE etc). */
	int type;
	/** Button state (#KM_ANY, #KM_PRESS, #KM_DBL_CLICK, #KM_PRESS_DRAG, #KM_NOTHING etc). */
	int value;

	/* Modifier keys:
	 * Valid values:
	 * - #KM_ANY
	 * - #KM_NOTHING
	 * - #KM_MOD_HELD (not #KM_PRESS even though the values match).
	 */

	int shift;
	int ctrl;
	int alt;
	/** Also known as "Apple", "Windows-Key" or "Super". */
	int oskey;

	/* runtime */

	int maptype;

	struct PointerRNA *ptr;
} wmKeyMapItem;

/** #wmKeyMapItem->flag */
enum {
	KMI_INACTIVE = (1 << 0),
	KMI_EXPANDED = (1 << 1),
	KMI_USER_MODIFIED = (1 << 2),
	KMI_UPDATE = (1 << 3),
	/**
	 * When set, ignore events with `wmEvent.flag & WM_EVENT_IS_REPEAT` enabled.
	 *
	 * \note this flag isn't cleared when editing/loading the key-map items,
	 * so it may be set in cases which don't make sense (modifier-keys or mouse-motion for example).
	 *
	 * Knowing if an event may repeat is something set at the operating-systems event handling level
	 * so rely on #WM_EVENT_IS_REPEAT being false non keyboard events instead of checking if this
	 * flag makes sense.
	 *
	 * Only used when: `ISKEYBOARD(kmi->type) || (kmi->type == KM_TEXTINPUT)`
	 * as mouse, 3d-mouse, timer... etc never repeat.
	 */
	KMI_REPEAT_IGNORE = (1 << 4),
};

/** #wmKeyMapItem->maptype */
enum {
	KMI_TYPE_KEYBOARD = 0,
	KMI_TYPE_MOUSE = 1,
};

typedef struct wmKeyMap {
	struct wmKeyMap *prev, *next;

	ListBase items;

	/** Global editor keymaps, or for more per space/region. */
	char idname[64];
	char owner[64];

	int spaceid;
	int regionid;
	int flag;

	int (*poll)(struct rContext *C);
	int (*poll_modal_item)(const struct wmOperator *op, int value);

	/** For modal, #EnumPropertyItem for now. */
	const void *modal_items;
} wmKeyMap;

/** #wmKeyMap->flag */
enum {
	KEYMAP_MODAL = 1 << 0,
};

typedef struct wmKeyConfig {
	struct wmKeyConfig *prev, *next;

	/** Unique name. */
	char idname[64];
	/** ID-name of configuration this is derives from, "" if none. */
	char basename[64];

	ListBase keymaps;
} wmKeyConfig;

typedef struct wmOperator {
	struct wmOperator *prev, *next;

	char idname[64];

	struct IDProperty *properties;

	/** Operator type definition from idname. */
	struct wmOperatorType *type;
	/** Custom storage, only while operator runs. */
	void *customdata;

	int flag;

	/** Rna pointer to access properties. */
	struct PointerRNA *ptr;
	/** Errors and warnings storage. */
	struct ReportList *reports;
} wmOperator;

typedef enum eOpCallContext {
	/* If there's invoke, call it, otherwise exec. */
	OP_INVOKE_DEFAULT,
	OP_INVOKE_REGION_WIN,
	OP_INVOKE_AREA,
	OP_INVOKE_SCREEN,
	/* Only call exec. */
	OP_EXEC_DEFAULT,
	OP_EXEC_REGION_WIN,
	OP_EXEC_AREA,
	OP_EXEC_SCREEN,
} eOpCallContext;

enum {
	OP_IS_INVOKE = (1 << 0),
	OP_IS_MODAL_CURSOR_REGION = (1 << 1),
};

typedef enum wmOperatorStatus {
	OPERATOR_RUNNING_MODAL = (1 << 0),
	OPERATOR_CANCELLED = (1 << 1),
	OPERATOR_FINISHED = (1 << 2),
	/** Add this flag if the event should pass through. */
	OPERATOR_PASS_THROUGH = (1 << 3),
	/** In case operator got executed outside WM code (like via file-select). */
	OPERATOR_HANDLED = (1 << 4),
	/**
	 * Used for operators that act indirectly (eg. popup menu).
	 * \note this isn't great design (using operators to trigger UI) avoid where possible.
	 */
	OPERATOR_INTERFACE = (1 << 5),
} wmOperatorStatus;

typedef enum eFileSel_Filter {
	FILE_TYPE_FOLDER = 1 << 0,
} eFileSel_Filter;

typedef enum eFileSel_Type {
	FILE_LOADLIB = 1,
	FILE_ROSE = 2, /* don't display relative paths */
	FILE_SPECIAL = 3,
} eFileSel_Type;

typedef enum eFileSel_FileType {
	FILE_TYPE_FBX = 1 << 0,
	FILE_TYPE_ROSE = 1 << 1,
	FILE_TYPE_HIDDEN = 1 << 29,
	FILE_TYPE_DIR = 1 << 30,
} eFileSel_FileType;

typedef enum eFileSel_Action {
	FILE_OPENFILE = 0,
	FILE_SAVE = 1,
} eFileSel_Action;

typedef enum eFileSel_Flag {
	WM_FILESEL_RELPATH = 1 << 0,
	WM_FILESEL_DIRECTORY = 1 << 1,
	WM_FILESEL_FILENAME = 1 << 2,
	WM_FILESEL_FILEPATH = 1 << 3,
	WM_FILESEL_FILES = 1 << 4,
} eFileSel_Flag;

#ifdef __cplusplus
}
#endif

#endif	// DNA_WINDOWMANAGER_TYPES_H
