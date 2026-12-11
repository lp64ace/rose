#ifndef FILE_INTERN_H
#define FILE_INTERN_H

#include "DNA_space_types.h"

#include "ED_fileselect.h"

struct ARegionType;

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------- */
/** \name File Panels
 * \{ */

void file_execute_region_panels_register(struct ARegionType *art);

/** \} */

#ifdef __cplusplus
}
#endif	//  __cplusplus


#endif // FILE_INTERN_H
