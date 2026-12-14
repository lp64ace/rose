#ifndef FILE_INTERN_H
#define FILE_INTERN_H

#include "DNA_space_types.h"

#include "ED_fileselect.h"

struct rContext;
struct ARegionType;
struct wmOperatorType;

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------- */
/** \name File Draw
 * \{ */

/**
 * For use with; #block_func_set.
 */
void file_draw_check_cb(struct rContext *C, void *arg1, void *arg2);
void file_draw_check(struct rContext *C);

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Panels
 * \{ */

void file_execute_region_panels_register(struct ARegionType *art);

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Panels (Directory Path)
 * \{ */

void file_header_region_panels_register(struct ARegionType *art);

/** \} */

/* -------------------------------------------------------------------- */
/** \name File Operators
 * \{ */

void FILE_OT_execute(struct wmOperatorType *ot);
void FILE_OT_cancel(struct wmOperatorType *ot);

void file_operatortypes();

/** \} */

#ifdef __cplusplus
}
#endif	//  __cplusplus


#endif // FILE_INTERN_H
