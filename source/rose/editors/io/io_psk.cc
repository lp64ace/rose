#include "MEM_guardedalloc.h"

#include "KER_context.h"

#include "LIB_vector.hh"

#include "IO_psk.h"

#include "WM_api.h"
#include "WM_handler.h"

#include "io_utils.hh"

/* -------------------------------------------------------------------- */
/** \name IO PSK Operators
 * \{ */

ROSE_STATIC wmOperatorStatus wm_psk_import_exec(rContext *C, wmOperator *op) {
	rose::Vector<std::string> paths = rose::editors::io::paths_from_operator_properties(op->ptr);
	if (paths.is_empty()) {
		return OPERATOR_CANCELLED;
	}

	for (const std::string &path : paths) {
		PSK_import(C, &path[0]);
	}

	return OPERATOR_FINISHED;
}

ROSE_STATIC bool wm_psk_import_check(rContext *C, wmOperator *op) {
	return false;
}

ROSE_STATIC bool wm_psk_import_poll(rContext *C) {
	if (!CTX_wm_window(C)) {
		return false;
	}
	return true;
}

void WM_OT_psk_import(wmOperatorType *ot) {
	ot->name = "Import PSK";
	ot->description = "Import PSK file into current scene";
	ot->idname = "WM_OT_psk_import";

	ot->invoke = rose::editors::io::filesel_drop_import_invoke;
	ot->exec = wm_psk_import_exec;
	ot->check = wm_psk_import_check;
	ot->poll = wm_psk_import_poll;

	WM_operator_properties_filesel(ot, FILE_TYPE_FOLDER, FILE_ROSE, FILE_OPENFILE, WM_FILESEL_FILEPATH | WM_FILESEL_DIRECTORY | WM_FILESEL_FILES);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name IO PSA Operators
 * \{ */

ROSE_STATIC wmOperatorStatus wm_psa_import_exec(rContext *C, wmOperator *op) {
	rose::Vector<std::string> paths = rose::editors::io::paths_from_operator_properties(op->ptr);
	if (paths.is_empty()) {
		return OPERATOR_CANCELLED;
	}

	for (const std::string &path : paths) {
		PSA_import(C, &path[0]);
	}

	return OPERATOR_FINISHED;
}

void WM_OT_psa_import(wmOperatorType *ot) {
	ot->name = "Import PSA";
	ot->description = "Import PSA file into current scene";
	ot->idname = "WM_OT_psa_import";

	ot->invoke = rose::editors::io::filesel_drop_import_invoke;
	ot->exec = wm_psa_import_exec;
	ot->check = wm_psk_import_check;
	ot->poll = wm_psk_import_poll;

	WM_operator_properties_filesel(ot, FILE_TYPE_FOLDER, FILE_ROSE, FILE_OPENFILE, WM_FILESEL_FILEPATH | WM_FILESEL_DIRECTORY | WM_FILESEL_FILES);
}

/** \} */
