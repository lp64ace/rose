#include "MEM_guardedalloc.h"

#include "LIB_string.h"
#include "LIB_function_ref.hh"
#include "LIB_vector_set.hh"
#include "LIB_vector.hh"

#include "KER_idtype.h"
#include "KER_idprop.h"
#include "KER_lib_id.h"

#include "RNA_access.h"
#include "RNA_types.h"

#ifdef RNA_RUNTIME
#	include "RNA_prototypes.h"
#endif

#include "rna_internal_types.h"
#include "rna_internal.h"

#include <functional>

/* Types */
extern "C" RoseRNA ROSE_RNA;

void RNA_init() {
	/** These are only computed during definition so we are storing them in DefRNA */
	ROSE_RNA.srnahash = LIB_ghash_str_new(__func__);
	ROSE_RNA.totsrna = 0;

	LISTBASE_FOREACH(StructRNA *, nstruct, &ROSE_RNA.srnabase) {
		size_t nproperties = LIB_listbase_count(&nstruct->container.properties);

		if (!nstruct->container.property_identifier_lookup_set) {
			rose::CustomIDVectorSet<PropertyRNA *, PropertyRNAIdentifierGetter> *identifier_lookup = MEM_new<rose::CustomIDVectorSet<PropertyRNA *, PropertyRNAIdentifierGetter>>(__func__);

			LISTBASE_FOREACH(PropertyRNA *, property, &nstruct->container.properties) {
				if (!(property->flagex & PROP_INTERN_BUILTIN)) {
					identifier_lookup->add(property);
				}
			}

			nstruct->container.property_identifier_lookup_set = (void *)identifier_lookup;
		}

		LIB_ghash_insert(ROSE_RNA.srnahash, (void *)nstruct->identifier, nstruct);
		ROSE_RNA.totsrna++;
	}
}

void RNA_exit() {
	LISTBASE_FOREACH(StructRNA *, nstruct, &ROSE_RNA.srnabase) {
		rose::CustomIDVectorSet<PropertyRNA *, PropertyRNAIdentifierGetter> *identifier_lookup = static_cast<rose::CustomIDVectorSet<PropertyRNA *, PropertyRNAIdentifierGetter> *>(nstruct->container.property_identifier_lookup_set);
		if (identifier_lookup) {
			MEM_delete<rose::CustomIDVectorSet<PropertyRNA *, PropertyRNAIdentifierGetter>>(identifier_lookup);
			nstruct->container.property_identifier_lookup_set = NULL;
		}
	}

	LIB_ghash_free(ROSE_RNA.srnahash, NULL, NULL);
}

/* -------------------------------------------------------------------- */
/** \name Static Path API
 * \{ */

using StaticPathEvalFn = std::function<bool(PointerRNA &, PointerRNA &, PropertyRNA *&)>;

struct StaticPathRNA {
	StructRNA *type;
	StaticPathEvalFn eval;
};

ROSE_INLINE bool rna_path_property_can_do_static_compilation(const PointerRNA *ptr, PropertyRNA *property, const char *token, bool quoted, int event, void *userdata) {
	if (ptr->type->refine || (RNA_property_type(property) == PROP_COLLECTION && token == NULL)) {
		return false;
	}

	return true;
}

bool RNA_path_can_do_static_compilation(const struct PointerRNA *ptr, const char *path) {
	if (!rna_path_parse_callback(ptr, path, rna_path_property_can_do_static_compilation, NULL, NULL, NULL)) {
		return false;
	}

	return true;
}

struct StaticPathEvalUserdata {
	rose::Vector<StaticPathEvalFn> iterations;
	PropertyRNA *property = NULL;
};

ROSE_INLINE bool rna_path_property_do_static_compilation(const PointerRNA *ptr, PropertyRNA *property, const char *token, bool quoted, int event, void *userdata) {
	if (!rna_path_property_can_do_static_compilation(ptr, property, token, quoted, event, NULL)) {
		return false;
	}

	StaticPathEvalUserdata *self = static_cast<StaticPathEvalUserdata *>(userdata);

	switch (event) {
		case PATH_RESOLVE_POINTER: {
			self->iterations.append([property](PointerRNA &src, PointerRNA &dst, PropertyRNA *&r_property) -> bool {
				dst = RNA_property_pointer_get(&src, property);
				r_property = NULL;
				return dst.data != NULL;
			});
		} break;
		case PATH_RESOLVE_COLLECTION: {
			if (token) {
				const std::string key(token);

				if (quoted) {
					self->iterations.append([property, key](PointerRNA &src, PointerRNA &dst, PropertyRNA *&r_property) -> bool {
						r_property = NULL;
						return RNA_property_collection_lookup_string(&src, property, key.c_str(), &dst);
					});
				}
				else {
					const int ikey = atoi(key.c_str());

					self->iterations.append([property, ikey](PointerRNA &src, PointerRNA &dst, PropertyRNA *&r_property) -> bool {
						r_property = NULL;
						return RNA_property_collection_lookup_int(&src, property, ikey, &dst);
					});
				}
			}
			else {
				self->iterations.append([property](PointerRNA &src, PointerRNA &dst, PropertyRNA *&r_property) -> bool {
					r_property = NULL;
					return RNA_property_collection_type_get(&src, property, &dst);
				});
			}
		} break;
		case PATH_RESOLVE_FINAL: {
			self->property = property;
		} break;
	}

	return true;
}

StaticPathRNA *RNA_path_new(const PointerRNA *ptr, const char *path, PointerRNA *r_ptr, PropertyRNA **r_property) {
	StaticPathEvalUserdata userdata;
	if (!rna_path_parse_callback(ptr, path, rna_path_property_do_static_compilation, (void *)&userdata, r_ptr, r_property)) {
		return NULL;
	}

	StaticPathEvalFn eval = [property = userdata.property](PointerRNA &src, PointerRNA &dst, PropertyRNA *&r_property) -> bool {
		dst = src;
		r_property = property;
		return dst.data != NULL && r_property != NULL;
	};

	for (auto itr = userdata.iterations.rbegin(); itr != userdata.iterations.rend(); itr++) {
		StaticPathEvalFn next = eval;
		StaticPathEvalFn step = *itr;

		eval = [recurse = step, finally = next](PointerRNA &src, PointerRNA &dst, PropertyRNA *&r_property) -> bool {
			PointerRNA nextptr;
			PropertyRNA *property = nullptr;
			if (!recurse(src, nextptr, property)) {
				return false;
			}
			return finally(nextptr, dst, r_property);
		};
	}

	StaticPathRNA *newpath = MEM_new<StaticPathRNA>("StaticPathRNA");

	newpath->type = ptr->type;
	newpath->eval = std::move(eval);

	return newpath;
}

StaticPathRNA *RNA_path_copy(const StaticPathRNA *src) {
	StaticPathRNA *newpath = MEM_new<StaticPathRNA>("StaticPathRNA");

	newpath->type = src->type;
	newpath->eval = src->eval;

	return newpath;
}

void RNA_path_free(StaticPathRNA *path) {
	MEM_delete(path);
}

bool RNA_static_path_resolve_property(const struct PointerRNA *ptr, const struct StaticPathRNA *path, struct PointerRNA *r_ptr, struct PropertyRNA **r_property) {
	ROSE_assert(path->type == ptr->type);
	return path->eval(*const_cast<PointerRNA *>(ptr), *r_ptr, *r_property);
}

/** \} */
