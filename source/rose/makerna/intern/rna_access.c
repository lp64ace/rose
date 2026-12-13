#include "MEM_guardedalloc.h"

#include "LIB_string.h"

#include "KER_context.h"
#include "KER_idtype.h"
#include "KER_idprop.h"
#include "KER_lib_id.h"
#include "KER_main.h"
#include "KER_scene.h"

#include "RNA_access.h"
#include "RNA_types.h"

#ifdef RNA_RUNTIME
#	include "RNA_prototypes.h"
#endif

#include "DEG_depsgraph.h"

#include "rna_internal_types.h"
#include "rna_internal.h"

#include <limits.h>
#include <stdio.h>

/* NOTE: Initializing this object here is find for now, as it should not allocate any memory. */
const PointerRNA PointerRNA_NULL = {
	NULL,
	NULL,
	NULL,
};

ROSE_STATIC void rna_pointer_refine(PointerRNA *ptr) {
	while (ptr->type->refine) {
		StructRNA *type = ptr->type->refine(ptr);
		if (type == ptr->type) {
			break;
		}
		ptr->type = type;
	}
}

/* -------------------------------------------------------------------- */
/** \name Public API
 * \{ */

PointerRNA RNA_id_pointer_create(ID *id) {
	if (id) {
		PointerRNA ptr = {
			.data = id,
			.owner = id,
			.type = rna_ID_code_to_rna(GS(id->name)),
		};

		rna_pointer_refine(&ptr);
		return ptr;
	}

	return PointerRNA_NULL;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Private API
 * \{ */

IDProperty **RNA_struct_system_idprops_p(PointerRNA *ptr) {
	StructRNA *type = ptr->type;
	if (type == NULL) {
		return NULL;
	}
	if (type->system_idproperties == NULL) {
		return NULL;
	}

	return type->system_idproperties(ptr);
}

IDProperty *RNA_struct_system_idprops(PointerRNA *ptr, bool create) {
	IDProperty **property_ptr = RNA_struct_system_idprops_p(ptr);
	if (property_ptr == NULL) {
		return NULL;
	}

	if (create && *property_ptr == NULL) {
		*property_ptr = IDP_New(IDP_GROUP, NULL, 0, "system_properties", 0);
	}

	return *property_ptr;
}

IDProperty *rna_system_idproperty_find(PointerRNA *ptr, const char *name) {
	IDProperty *group = RNA_struct_system_idprops(ptr, false);

	if (group == NULL) {
		return NULL;
	}

	if (group->type == IDP_GROUP) {
		return IDP_GetPropertyFromGroup(group, name);
	}

	return NULL;
}

ROSE_INLINE void rna_system_idproperty_free(PointerRNA *ptr, const char *name) {
	IDProperty *group = RNA_struct_system_idprops(ptr, false);

	if (group) {
		IDProperty *idprop = IDP_GetPropertyFromGroup(group, name);
		if (idprop) {
			IDP_FreeFromGroup(group, idprop);
		}
	}
}

ROSE_INLINE int rna_ensure_property_array_length(const PointerRNA *ptr, PropertyRNA *property) {
	if (property->magic == RNA_MAGIC) {
		/** We need to add custom get length here if one is implemented! */
		return property->totarraylength;
	}

	/**
	 * We ought to map IDProperty too!
	 */
	ROSE_assert_unreachable();

	return 0;
}

ROSE_INLINE bool rna_idproperty_verify_valid(PointerRNA *ptr, PropertyRNA *prop, IDProperty *idprop) {
	/* this verifies if the idproperty actually matches the property
	 * description and otherwise removes it. this is to ensure that
	 * rna property access is type safe, e.g. if you defined the rna
	 * to have a certain array length you can count on that staying so */

	switch (idprop->type) {
		case IDP_IDPARRAY:
			if (prop->type != PROP_COLLECTION) {
				return false;
			}
			break;
		case IDP_ARRAY:
			if (rna_ensure_property_array_length(ptr, prop) != idprop->length) {
				return false;
			}

			if (idprop->subtype == IDP_FLOAT && prop->type != PROP_FLOAT) {
				return false;
			}
			if (idprop->subtype == IDP_BOOLEAN && prop->type != PROP_BOOLEAN) {
				return false;
			}
			if (idprop->subtype == IDP_INT && !ELEM(prop->type, PROP_BOOLEAN, PROP_INT, PROP_ENUM)) {
				return false;
			}

			break;
		case IDP_INT:
			if (!ELEM(prop->type, PROP_BOOLEAN, PROP_INT, PROP_ENUM)) {
				return false;
			}
			break;
		case IDP_BOOLEAN:
			if (prop->type != PROP_BOOLEAN) {
				return false;
			}
			break;
		case IDP_FLOAT:
		case IDP_DOUBLE:
			if (prop->type != PROP_FLOAT) {
				return false;
			}
			break;
		case IDP_STRING:
			if (prop->type != PROP_STRING) {
				return false;
			}
			break;
		case IDP_GROUP:
		case IDP_ID:
			if (prop->type != PROP_POINTER) {
				return false;
			}
			break;
		default:
			return false;
	}

	return true;
}

void rna_property_rna_or_id_get(PropertyRNA *prop, PointerRNA *ptr, PropertyRNAorID *r_info) {
	memset(r_info, 0, sizeof(PropertyRNAorID));

	r_info->ptr = ptr;
	r_info->rawprop = prop;

	if (prop->magic == RNA_MAGIC) {
		r_info->rnaprop = prop;
		r_info->identifier = prop->identifier;
		r_info->is_array = prop->totarraylength > 0;

		if (r_info->is_array) {
			r_info->length = prop->totarraylength;
		}

		if (prop->flag & PROP_IDPROPERTY) {
			IDProperty *idprop = rna_system_idproperty_find(ptr, prop->identifier);

			if (idprop != NULL && !rna_idproperty_verify_valid(ptr, prop, idprop)) {
				IDProperty *group = RNA_struct_system_idprops(ptr, false);

				IDP_FreeFromGroup(group, idprop);
				idprop = NULL;
			}

			r_info->idprop = idprop;
			r_info->is_rna_storage_idprop = true;
			r_info->is_set = (idprop != NULL);
		}
		else {
			r_info->is_set = true;
		}
	}
	else {
		ROSE_assert_unreachable();
	}
}

IDProperty *rna_idproperty_check(PropertyRNA **prop, PointerRNA *ptr) {
	PropertyRNAorID info;
	rna_property_rna_or_id_get(*prop, ptr, &info);
	*prop = info.rnaprop;
	return info.idprop;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Path API
 * \{ */

char *rna_path_token(const char **path, char *fixedbuf, size_t fixedlen) {
	size_t length = 0;

	const char *p = *path;
	while (*p && !ELEM(*p, '.', '[')) {
		length++;
		p++;
	}

	if (length == 0) {
		return NULL;
	}

	char *buf = (length + 1 < fixedlen) ? fixedbuf : MEM_mallocN(length + 1, __func__);
	memcpy(buf, *path, length);
	buf[length] = '\0';

	if (*p == '.') {
		p++;
	}
	*path = p;

	return buf;
}

char *rna_path_token_in_brackets(const char **path, char *fixedbuf, size_t fixedlen, bool *quoted) {
	size_t length = 0;

	ROSE_assert(quoted != NULL);
	*quoted = false;

	if (**path != '[') {
		return NULL;
	}

	(*path)++;
	const char *p = *path;

	/* 2 kinds of look-ups now, quoted or unquoted. */
	if (*p == '\"') {
		(*path)++;
		p = *path;
		const char *end = LIB_str_escape_find_quote(p);
		if (end == NULL) {
			return NULL;
		}

		length += (end - p);

		end++;
		p = end;
		*quoted = true;
	}
	else {
		while (*p && (*p != ']')) {
			length++;
			p++;
		}
	}

	if (*p != ']') {
		return NULL;
	}

	if (!quoted) {
		if (length == 0) {
			return NULL;
		}
	}

	char *buf = (length + 1 < fixedlen) ? fixedbuf : MEM_mallocN(length + 1, __func__);

	if (quoted) {
		LIB_strcpy_unescape_ex(buf, *path, length);
		p = (*path) + length + 1;
	}
	else {
		memcpy(buf, *path, length);
		buf[length] = '\0';
	}

	if (*p == ']') {
		p++;
	}
	if (*p == '.') {
		p++;
	}

	*path = p;

	return buf;
}

typedef bool (*PathResolveCb)(const PointerRNA *ptr, PropertyRNA *property, const char *token, bool quoted, void *userdata);

bool rna_path_parse_collection_key_callback(const char **path, PointerRNA *ptr, PropertyRNA *prop, PointerRNA *r_nextptr, PathResolveCb callback, void *userdata) {
	char fixedbuf[256];
	int intkey;

	*r_nextptr = *ptr;

	/* end of path, ok */
	if (!(**path)) {
		return true;
	}

	bool found = false;
	if (**path == '[') {
		bool quoted;
		char *token;

		/* resolve the lookup with [] brackets */
		token = rna_path_token_in_brackets(path, fixedbuf, ARRAY_SIZE(fixedbuf), &quoted);

		if (!token) {
			return false;
		}

		/* check for "" to see if it is a string */
		if (quoted) {
			if (RNA_property_collection_lookup_string(ptr, prop, token, r_nextptr)) {
				found = true;

				if (callback) {
					found &= callback(r_nextptr, prop, token, quoted, userdata);
				}
			}
			else {
				r_nextptr->data = NULL;
			}
		}
		else {
			/* otherwise do int lookup */
			intkey = atoi(token);
			if (intkey == 0 && (token[0] != '0' || token[1] != '\0')) {
				return false; /* we can be sure the fixedbuf was used in this case */
			}
			if (RNA_property_collection_lookup_int(ptr, prop, intkey, r_nextptr)) {
				found = true;

				if (callback) {
					found &= callback(r_nextptr, prop, token, quoted, userdata);
				}
			}
			else {
				r_nextptr->data = NULL;
			}
		}

		if (token != fixedbuf) {
			MEM_freeN(token);
		}
	}
	else {
		if (RNA_property_collection_type_get(ptr, prop, r_nextptr)) {
			found = true;

			if (callback) {
				found &= callback(r_nextptr, prop, NULL, false, userdata);
			}
		}
		else {
			/* ensure we quit on invalid values */
			r_nextptr->data = NULL;
		}
	}

	return found;
}

ROSE_INLINE bool rna_path_parse_callback(const PointerRNA *ptr, const char *path, PathResolveCb callback, void *userdata, PointerRNA *r_ptr, PropertyRNA **r_property) {
	PointerRNA curptr, nextptr;
	PropertyRNA *property = NULL;

	curptr = *ptr;

	/* look up property name in current struct */
	bool quoted = false;

	char fixedbuf[256];
	while (*path) {
		const bool brackets = (*path == '[');

		char *token;
		if (brackets) {
			token = rna_path_token_in_brackets(&path, fixedbuf, ARRAY_SIZE(fixedbuf), &quoted);
		}
		else {
			token = rna_path_token(&path, fixedbuf, ARRAY_SIZE(fixedbuf));
		}

		if (!token) {
			return false;
		}

		if (brackets) {
			/** Look up property name in current struct. */
			IDProperty *group = RNA_struct_idprops(&curptr, false);

			if (group && quoted) {
				property = (PropertyRNA *)IDP_GetPropertyFromGroup(group, token);
			}
		}
		else {
			property = RNA_struct_find_property(&curptr, token);
		}

		if (!property) {
			return false;
		}

		ePropertyType type = RNA_property_type(property);

		if (token != fixedbuf) {
			MEM_freeN(token);
		}

		switch (type) {
			case PROP_POINTER: {
				if (*path != '\0') {
					curptr = RNA_property_pointer_get(&curptr, property);

					if (callback) {
						if (!callback(&curptr, property, NULL, false, userdata)) {
							return false;
						}
					}

					/* now we have a PointerRNA, the #property is our parent so forget it */
					property = NULL;
				}
			} break;
			case PROP_COLLECTION: {
				/* Resolve pointer if further path elements follow.
				 * Note that if path is empty, rna_path_parse_collection_key will do nothing anyway,
				 * so do_item_ptr is of no use in that case.
				 */
				if (*path) {
					if (!rna_path_parse_collection_key_callback(&path, &curptr, property, &nextptr, callback, userdata)) {
						return false;
					}

					if (*path != '\0') {
						curptr = nextptr;

						/* now we have a PointerRNA, the prop is our parent so forget it */
						property = NULL;
					}
				}
			} break;
		}
	}

	if (r_ptr) {
		*r_ptr = curptr;
	}
	if (r_property) {
		*r_property = property;
	}

	if (callback) {
		if (!callback(&curptr, property, NULL, false, userdata)) {
			return false;
		}
	}

	return true;
}

typedef struct StaticPathComponentRNA {
	struct StructRNA *type;
	struct PropertyRNA *property;

	/** This token is only used for collection properties. */
	char *token;

	int flag;
} StaticPathComponentRNA;

enum {
	STATIC_PATH_COMPONENT_USE_TOKEN = 1 << 0,
	STATIC_PATH_COMPONENT_HAS_QUOTE = 1 << 1,
};

typedef struct StaticPathRNA {
	StructRNA *type;

	struct StaticPathComponentRNA *components;
	int totcomponents;
} StaticPathRNA;

bool RNA_path_resolve_property(const PointerRNA *ptr, const char *path, PointerRNA *r_ptr, PropertyRNA **r_property) {
	if (!rna_path_parse_callback(ptr, path, NULL, NULL, r_ptr, r_property)) {
		return false;
	}

	return r_ptr->data != NULL && *r_property != NULL;
}

bool RNA_static_path_resolve_property(const struct PointerRNA *ptr, const struct StaticPathRNA *path, struct PointerRNA *r_ptr, struct PropertyRNA **r_property) {
	PointerRNA curptr, nextptr = PointerRNA_NULL;
	PropertyRNA *property = NULL;

	curptr = *ptr;

	ROSE_assert(path->type == ptr->type);

	for (StaticPathComponentRNA *component = path->components; component != path->components + path->totcomponents; component++) {
		property = component->property;

		if (!component->property) {
			return false;
		}

		ePropertyType type = RNA_property_type(property);

		switch (type) {
			case PROP_POINTER: {
				curptr = RNA_property_pointer_get(&curptr, property);

				/* now we have a PointerRNA, the #property is our parent so forget it */
				property = NULL;
			} break;
			case PROP_COLLECTION: {
				if (component->flag & STATIC_PATH_COMPONENT_USE_TOKEN) {
					if (component->flag & STATIC_PATH_COMPONENT_HAS_QUOTE) {
						if (!RNA_property_collection_lookup_string(&curptr, property, component->token, &nextptr)) {
							return false;
						}
					}
					else {
						int intkey = atoi(component->token);
						if (!RNA_property_collection_lookup_int(&curptr, property, intkey, &nextptr)) {
							return false;
						}
					}
				}
				else {
					if (!RNA_property_collection_type_get(&curptr, property, &nextptr)) {
						return false;
					}
				}

				curptr = nextptr;

				/* now we have a PointerRNA, the prop is our parent so forget it */
				property = NULL;
			} break;
		}
	}

	*r_ptr = curptr;
	*r_property = property;

	return r_ptr->data != NULL && *r_property != NULL;
}

ROSE_INLINE bool rna_path_property_can_do_static_compilation(const PointerRNA *ptr, PropertyRNA *property, const char *token, bool quoted, void *userdata) {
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

ROSE_INLINE bool rna_path_property_do_static_compilation(const PointerRNA *ptr, PropertyRNA *property, const char *token, bool quoted, void *userdata) {
	StaticPathRNA *newpath = (StaticPathRNA *)userdata;

	if (!rna_path_property_can_do_static_compilation(ptr, property, token, quoted, NULL)) {
		return false;
	}

	newpath->totcomponents++;
	newpath->components = MEM_reallocN_id(newpath->components, sizeof(StaticPathComponentRNA) * newpath->totcomponents, "StaticPathComponentRNA");

	StaticPathComponentRNA *component = &newpath->components[newpath->totcomponents - 1];

	component->type = ptr->type;
	component->property = property;
	component->flag = 0;

	component->token = NULL;
	
	if (token) {
		component->token = LIB_strdupN(token);
		if (quoted) {
			component->flag |= STATIC_PATH_COMPONENT_HAS_QUOTE;
		}
		component->flag |= STATIC_PATH_COMPONENT_USE_TOKEN;
	}

	return true;
}

StaticPathRNA *RNA_path_new(const PointerRNA *ptr, const char *path, PointerRNA *r_ptr, PropertyRNA **r_property) {
	StaticPathRNA *newpath = MEM_mallocN(sizeof(StaticPathRNA), "StaticPathRNA");

	newpath->type = ptr->type;
	newpath->components = NULL;
	newpath->totcomponents = 0;

	if (!rna_path_parse_callback(ptr, path, rna_path_property_do_static_compilation, (void *)newpath, r_ptr, r_property)) {
		RNA_path_free(newpath);
		newpath = NULL;
	}

	return newpath;
}

StaticPathRNA *RNA_path_copy(const StaticPathRNA *src) {
	StaticPathRNA *newpath = MEM_mallocN(sizeof(StaticPathRNA), "StaticPathRNA");

	newpath->type = src->type;
	newpath->components = MEM_mallocN(sizeof(StaticPathComponentRNA) * src->totcomponents, "StaticPathComponentRNA");
	for (size_t index = 0; index < src->totcomponents; index++) {
		newpath->components[index].type = src->components[index].type;
		newpath->components[index].property = src->components[index].property;

		if (src->components[index].token) {
			newpath->components[index].token = LIB_strdupN(src->components[index].token);
		}
		else {
			newpath->components[index].token = NULL;
		}

		newpath->components[index].flag = src->components[index].flag;
	}
	newpath->totcomponents = src->totcomponents;

	return newpath;
}

void RNA_path_free(StaticPathRNA *path) {
	for (StaticPathComponentRNA *component = path->components; component != path->components + path->totcomponents; component++) {
		MEM_SAFE_FREE(component->token);
	}
	MEM_SAFE_FREE(path->components);

	path->totcomponents = 0;

	MEM_freeN(path);
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name StringPropertyRNA
 * \{ */

ROSE_INLINE size_t property_string_length_storage(PointerRNA *ptr, PropertyRNAorID prop_rna_or_id) {
	if (prop_rna_or_id.idprop) {
		IDProperty *idprop = prop_rna_or_id.idprop;
		ROSE_assert(LIB_strlen(IDP_String(idprop)) == idprop->length - 1);
		return (size_t)(idprop->length - 1);
	}
	
	StringPropertyRNA *sproperty = (StringPropertyRNA *)prop_rna_or_id.rnaprop;
	if (sproperty->length) {
		return sproperty->length(ptr);
	}
	if (sproperty->length_ex) {
		return sproperty->length_ex(ptr, &sproperty->property);
	}

	return LIB_strlen(sproperty->defaultvalue);
}

char *RNA_property_string_get_alloc(PointerRNA *ptr, PropertyRNA *property, char *fixedbuf, size_t fixedlen, int *r_length) {
	PropertyRNAorID prop_rna_or_id;
	rna_property_rna_or_id_get(property, ptr, &prop_rna_or_id);
	
	/* Make initial `prop` pointer invalid, to ensure that it is not used anywhere below. */
	property = NULL;

	const size_t length = property_string_length_storage(ptr, prop_rna_or_id);

	if (r_length) {
		*r_length = length;
	}

	char *buf = (length + 1 < fixedlen) ? fixedbuf : MEM_mallocN(length + 1, __func__);

	if (prop_rna_or_id.idprop) {
		LIB_strncpy(buf, length + 1, IDP_String(prop_rna_or_id.idprop), length);
		return buf;
	}
	else {
		StringPropertyRNA *sproperty = (StringPropertyRNA *)prop_rna_or_id.rnaprop;

		if (sproperty->get) {
			sproperty->get(ptr, buf);
			return buf;
		}
		if (sproperty->get_ex) {
			sproperty->get_ex(ptr, &sproperty->property, buf);
			return buf;
		}

		LIB_strncpy(buf, length + 1, sproperty->defaultvalue, length);
		return buf;
	}

	return NULL;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name PropertyRNA
 * \{ */

#ifdef RNA_RUNTIME
static PropertyRNA *typemap[IDP_NUMTYPES] = {
	&rna_PropertyGroupItem_string_.property,
	&rna_PropertyGroupItem_int_.property,
	&rna_PropertyGroupItem_float_.property,
	&rna_PropertyGroupItem_idp_array_.property,
	&rna_PropertyGroupItem_id_.property,
	&rna_PropertyGroupItem_double_.property,
	&rna_PropertyGroupItem_group_.property,
	&rna_PropertyGroupItem_bool_.property,
};

static PropertyRNA *arraytypemap[IDP_NUMTYPES] = {
	NULL,
	&rna_PropertyGroupItem_int_array_.property,
	&rna_PropertyGroupItem_float_array_.property,
	NULL,
	NULL,
	NULL,
	&rna_PropertyGroupItem_double_array_.property,
	&rna_PropertyGroupItem_bool_array_.property,
	&rna_PropertyGroupItem_collection_.property,
};
#else
static PropertyRNA *typemap[IDP_NUMTYPES] = {
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
};

static PropertyRNA *arraytypemap[IDP_NUMTYPES] = {
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
};
#endif

ROSE_INLINE PropertyRNA *rna_ensure_property(PropertyRNA *original) {
	if (original->magic == RNA_MAGIC) {
		return original;
	}

	{
		IDProperty *idprop = (IDProperty *)original;

		if (idprop->type == IDP_ARRAY) {
			return arraytypemap[idprop->subtype];
		}
		return typemap[idprop->type];
	}

	return NULL;
}

ROSE_INLINE bool id_type_can_have_animdata(const short id_type) {
	const IDTypeInfo *typeinfo = KER_idtype_get_info_from_idcode(id_type);
	if (typeinfo != NULL) {
		return (typeinfo->flag & IDTYPE_FLAGS_NO_ANIMDATA) == 0;
	}
	return false;
}

ROSE_INLINE bool id_can_have_animdata(ID *id) {
	if (id == NULL) {
		return false;
	}

	return id_type_can_have_animdata(GS(id->name));
}

bool RNA_property_animateable(const PointerRNA *ptr, PropertyRNA *property) {
	if (!id_can_have_animdata(ptr->owner)) {
		return false;
	}

	PropertyRNA *p = rna_ensure_property(property);

	if (!(p->flag & PROP_ANIMATABLE)) {
		return false;
	}

	return true;
}

ROSE_INLINE void rna_property_update(rContext *C, Main *main, Scene *scene, PointerRNA *ptr, PropertyRNA *property) {
	const bool is_rna = (property->magic == RNA_MAGIC);
	property = rna_ensure_property(property);

	if (is_rna) {
		if (property->update) {
			if ((property->flag & PROP_CONTEXT_UPDATE) != 0) {
				PropertyUpdateContextFunc fn = (PropertyUpdateContextFunc)property->update;
				fn(C, ptr);
			}
			else {
				property->update(main, scene, ptr);
			}
		}
	}

	if (!is_rna || (property->flag & PROP_IDPROPERTY)) {
		DEG_id_tag_update(ptr->owner, ID_RECALC_TRANSFORM | ID_RECALC_GEOMETRY | ID_RECALC_PARAMETERS);
	}
}

void rna_idproperty_touch(IDProperty *idprop) {
	/* so the property is seen as 'set' by rna */
	idprop->flag &= ~IDP_FLAG_GHOST;
}

bool RNA_property_is_set_ex(PointerRNA *ptr, PropertyRNA *prop, bool use_ghost) {
	prop = rna_ensure_property(prop);
	if (prop->flag & PROP_IDPROPERTY) {
		IDProperty *idprop = rna_system_idproperty_find(ptr, prop->identifier);
		return ((idprop != NULL) && (use_ghost == false || !(idprop->flag & IDP_FLAG_GHOST)));
	}
	return true;
}

bool RNA_property_is_set(PointerRNA *ptr, PropertyRNA *prop) {
	prop = rna_ensure_property(prop);
	if (prop->flag & PROP_IDPROPERTY) {
		IDProperty *idprop = rna_system_idproperty_find(ptr, prop->identifier);
		return ((idprop != NULL) && !(idprop->flag & IDP_FLAG_GHOST));
	}
	return true;
}

void RNA_property_unset(PointerRNA *ptr, PropertyRNA *prop) {
	prop = rna_ensure_property(prop);
	if (prop->flag & PROP_IDPROPERTY) {
		rna_system_idproperty_free(ptr, prop->identifier);
	}
}

bool RNA_property_reset(PointerRNA *ptr, PropertyRNA *prop, int index) {
	int len;

	/* get the length of the array to work with */
	len = RNA_property_array_length(ptr, prop);

	/* get and set the default values as appropriate for the various types */
	switch (RNA_property_type(prop)) {
		case PROP_BOOLEAN:
			if (len) {
				if (index == -1) {
					bool *tmparray = MEM_callocN(sizeof(bool) * len, "reset_defaults - boolean");

					RNA_property_boolean_get_default_array(ptr, prop, tmparray);
					RNA_property_boolean_set_array(ptr, prop, tmparray);

					MEM_freeN(tmparray);
				}
				else {
					int value = RNA_property_boolean_get_default_index(ptr, prop, index);
					RNA_property_boolean_set_index(ptr, prop, index, value);
				}
			}
			else {
				int value = RNA_property_boolean_get_default(ptr, prop);
				RNA_property_boolean_set(ptr, prop, value);
			}
			return true;
		case PROP_INT:
			if (len) {
				if (index == -1) {
					int *tmparray = MEM_callocN(sizeof(int) * len, "reset_defaults - int");

					RNA_property_int_get_default_array(ptr, prop, tmparray);
					RNA_property_int_set_array(ptr, prop, tmparray);

					MEM_freeN(tmparray);
				}
				else {
					int value = RNA_property_int_get_default_index(ptr, prop, index);
					RNA_property_int_set_index(ptr, prop, index, value);
				}
			}
			else {
				int value = RNA_property_int_get_default(ptr, prop);
				RNA_property_int_set(ptr, prop, value);
			}
			return true;
		case PROP_FLOAT:
			if (len) {
				if (index == -1) {
					float *tmparray = MEM_callocN(sizeof(float) * len, "reset_defaults - float");

					RNA_property_float_get_default_array(ptr, prop, tmparray);
					RNA_property_float_set_array(ptr, prop, tmparray);

					MEM_freeN(tmparray);
				}
				else {
					float value = RNA_property_float_get_default_index(ptr, prop, index);
					RNA_property_float_set_index(ptr, prop, index, value);
				}
			}
			else {
				float value = RNA_property_float_get_default(ptr, prop);
				RNA_property_float_set(ptr, prop, value);
			}
			return true;
		case PROP_ENUM: {
			int value = RNA_property_enum_get_default(ptr, prop);
			RNA_property_enum_set(ptr, prop, value);
			return true;
		}

		case PROP_STRING: {
			char *value = RNA_property_string_get_default_alloc(prop, NULL, 0, NULL);
			RNA_property_string_set(ptr, prop, value);
			MEM_freeN(value);
			return true;
		}

		case PROP_POINTER: {
			PointerRNA value = RNA_property_pointer_get_default(prop);
			RNA_property_pointer_set(ptr, prop, value);
			return true;
		}

		default:
			/* FIXME: are there still any cases that haven't been handled?
			 * comment out "default" block to check :) */
			return false;
	}
}

void RNA_property_update(rContext *C, PointerRNA *ptr, PropertyRNA *prop) {
	rna_property_update(C, CTX_data_main(C), CTX_data_scene(C), ptr, prop);
}

bool RNA_property_update_check(PropertyRNA *prop) {
	return (prop->magic != RNA_MAGIC || prop->update);
}

void RNA_property_update_main(Main *main, Scene *scene, PointerRNA *ptr, PropertyRNA *prop) {
	ROSE_assert(main != NULL);
	rna_property_update(NULL, main, scene, ptr, prop);
}

ROSE_INLINE bool rna_property_editable_do(const PointerRNA *ptr, PropertyRNA *original, const int index) {
	ID *id = ptr->owner;

	PropertyRNA *property = rna_ensure_property(original);

	/* Early return if the property itself is not editable. */
	if ((property->flag & PROP_EDITABLE) == 0) {
		return false;
	}

	/* If there is no owning ID, the property is editable at this point. */
	if (id == NULL) {
		return true;
	}

	/* At this point, property is owned by a local ID and therefore fully editable. */
	return true;
}

bool RNA_property_editable(const PointerRNA *ptr, PropertyRNA *property) {
	return rna_property_editable_do(ptr, property, -1);
}

ePropertyType RNA_property_type(const PropertyRNA *property) {
	PropertyRNA *p = rna_ensure_property((PropertyRNA *)property);

	return p->type;
}

ePropertySubType RNA_property_subtype(const PropertyRNA *property) {
	PropertyRNA *p = rna_ensure_property((PropertyRNA *)property);

	return p->subtype;
}

bool RNA_property_is_idprop(const PropertyRNA *property) {
	return (property->magic != RNA_MAGIC);
}

int RNA_property_array_length(const PointerRNA *ptr, PropertyRNA *property) {
	return rna_ensure_property_array_length(ptr, property);
}

bool RNA_property_array_check(const PropertyRNA *property) {
	if (property->magic == RNA_MAGIC) {
		return property->totarraylength > 0;
	}
	IDProperty *idprop = (IDProperty *)property;

	return (idprop->type == IDP_ARRAY);
}

void RNA_property_collection_begin(PointerRNA *ptr, PropertyRNA *property, CollectionPropertyIterator *iter) {
	ROSE_assert(RNA_property_type(property) == PROP_COLLECTION);

	memset(iter, 0, sizeof(CollectionPropertyIterator));

	IDProperty *idprop;
	if ((idprop = rna_idproperty_check(&property, ptr)) || (property->flag & PROP_IDPROPERTY)) {
		iter->parent = *ptr;
		iter->property = property;

		if (idprop) {
			ROSE_assert_unreachable();
		}
	}
	else {
		CollectionPropertyRNA *cproperty = (CollectionPropertyRNA *)property;

		cproperty->begin(iter, ptr);
	}
}

void RNA_property_collection_next(CollectionPropertyIterator *iter) {
	CollectionPropertyRNA *cproperty = (CollectionPropertyRNA *)rna_ensure_property(iter->property);

	cproperty->next(iter);
}

void RNA_property_collection_end(CollectionPropertyIterator *iter) {
	CollectionPropertyRNA *cprop = (CollectionPropertyRNA *)rna_ensure_property(iter->property);

	cprop->end(iter);
}

bool RNA_property_collection_lookup_string_ex(PointerRNA *ptr, PropertyRNA *property, const char *key, PointerRNA *r_ptr, int *r_index) {
	CollectionPropertyRNA *cproperty = (CollectionPropertyRNA *)rna_ensure_property(property);

	ROSE_assert(RNA_property_type(property) == PROP_COLLECTION);

	if (!key) {
		*r_ptr = PointerRNA_NULL;
		return false;
	}

	if (cproperty->lookupstring) {
		return cproperty->lookupstring(ptr, key, r_ptr);
	}

	CollectionPropertyIterator iter;

	int index = 0;

	int keylength = LIB_strlen(key);
	int vallength = 0;

	RNA_property_collection_begin(ptr, property, &iter);
	for (; iter.valid; RNA_property_collection_next(&iter)) {
		if (iter.ptr.data && iter.ptr.type->nameproperty) {
			PropertyRNA *name = iter.ptr.type->nameproperty;

			char inlinebuf[256];

			char *namebuf = RNA_property_string_get_alloc(&iter.ptr, name, inlinebuf, ARRAY_SIZE(inlinebuf), &vallength);

			bool found = false;
			if ((keylength == vallength) && STREQ(namebuf, key)) {
				*r_ptr = iter.ptr;
				found = true;
			}

			if (namebuf != inlinebuf) {
				MEM_freeN(namebuf);
			}

			if (found) {
				break;
			}
		}
	}
	RNA_property_collection_end(&iter);

	if (!iter.valid) {
		*r_ptr = PointerRNA_NULL;
		*r_index = -1;
	}
	else {
		*r_index = index;
	}

	return iter.valid;
}

bool RNA_property_collection_lookup_string(PointerRNA *ptr, PropertyRNA *property, const char *key, PointerRNA *r_ptr) {
	int index;
	return RNA_property_collection_lookup_string_ex(ptr, property, key, r_ptr, &index);
}

bool RNA_property_collection_lookup_int(PointerRNA *ptr, PropertyRNA *property, int key, PointerRNA *r_ptr) {
	CollectionPropertyRNA *cprop = (CollectionPropertyRNA *)rna_ensure_property(property);

	ROSE_assert(RNA_property_type(property) == PROP_COLLECTION);

	if (cprop->lookupint) {
		/* we have a callback defined, use it */
		return cprop->lookupint(ptr, key, r_ptr);
	}
	/* no callback defined, just iterate and find the nth item */
	CollectionPropertyIterator iter;
	int i;

	RNA_property_collection_begin(ptr, property, &iter);
	for (i = 0; iter.valid; RNA_property_collection_next(&iter), i++) {
		if (i == key) {
			*r_ptr = iter.ptr;
			break;
		}
	}
	RNA_property_collection_end(&iter);

	if (!iter.valid) {
		*r_ptr = PointerRNA_NULL;
	}

	return iter.valid;
}

bool RNA_property_collection_type_get(PointerRNA *ptr, PropertyRNA *property, PointerRNA *r_ptr) {
	ROSE_assert(RNA_property_type(property) == PROP_COLLECTION);

	*r_ptr = *ptr;
	return ((r_ptr->type = rna_ensure_property(property)->srna) ? 1 : 0);
}

const char *RNA_property_identifier(const PropertyRNA *property) {
	return property->identifier;
}

const char *RNA_property_name(const PropertyRNA *property) {
	return property->name;
}

const char *RNA_property_description(const PropertyRNA *property) {
	return property->description;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name PropertyRNA Data
 * \{ */

/* boolean */

bool RNA_property_boolean_get(struct PointerRNA *ptr, struct PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_BOOLEAN);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	if (p.idprop) {
		IDProperty *idproperty = p.idprop;
		return IDP_Bool(idproperty);
	}

	BoolPropertyRNA *bproperty = (BoolPropertyRNA *)p.rnaprop;

	if (bproperty->get) {
		return bproperty->get(ptr);
	}
	if (bproperty->get_ex) {
		return bproperty->get_ex(ptr, p.rnaprop);
	}
	return bproperty->defaultvalue;
}

void RNA_property_boolean_set(PointerRNA *ptr, PropertyRNA *property, bool value) {
	ROSE_assert(RNA_property_type(property) == PROP_BOOLEAN);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	BoolPropertyRNA *bproperty = (BoolPropertyRNA *)p.rnaprop;

	if (p.idprop) {
		IDProperty *idproperty = p.idprop;
		IDP_Bool(idproperty) = value;
		rna_idproperty_touch(idproperty);
	}
	else if (bproperty->set) {
		bproperty->set(ptr, value);
	}
	else if (bproperty->set_ex) {
		bproperty->set_ex(ptr, &bproperty->property, value);
	}
	else if (bproperty->property.flag & PROP_EDITABLE) {
		IDProperty *group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			IDP_AddToGroup(group, IDP_New(IDP_BOOLEAN, &value, 0, p.identifier, 0));
		}
	}
}

void RNA_property_boolean_set_index(struct PointerRNA *ptr, struct PropertyRNA *property, int index, bool value) {
	bool tmp[RNA_MAX_ARRAY_LENGTH];
	int len = rna_ensure_property_array_length(ptr, property);

	ROSE_assert(RNA_property_type(property) == PROP_BOOLEAN);
	ROSE_assert(RNA_property_array_check(property) != false);
	ROSE_assert(index >= 0);
	ROSE_assert(index < len);
	ROSE_assert(ELEM(value, false, true));

	if (len <= RNA_MAX_ARRAY_LENGTH) {
		RNA_property_boolean_get_array(ptr, property, tmp);
		tmp[index] = value;
		RNA_property_boolean_set_array(ptr, property, tmp);
	}
	else {
		bool *tmparray;

		tmparray = MEM_mallocN(sizeof(bool) * len, __func__);
		RNA_property_boolean_get_array(ptr, property, tmparray);
		tmparray[index] = value;
		RNA_property_boolean_set_array(ptr, property, tmparray);
		MEM_freeN(tmparray);
	}
}

ROSE_STATIC void rna_property_boolean_fill_default_array_values(const bool *defarr, int defarr_length, bool defvalue, int out_length, bool *r_values) {
	if (defarr && defarr_length > 0) {
		defarr_length = ROSE_MIN(defarr_length, out_length);
		memcpy(r_values, defarr, sizeof(bool) * defarr_length);
	}
	else {
		defarr_length = 0;
	}

	for (int i = defarr_length; i < out_length; i++) {
		r_values[i] = defvalue;
	}
}

ROSE_STATIC void rna_property_boolean_get_default_array_values(PointerRNA *ptr, BoolPropertyRNA *bproperty, bool *r_value) {
	int length = bproperty->property.totarraylength;
	int out = RNA_property_array_length(ptr, &bproperty->property);

	rna_property_boolean_fill_default_array_values(bproperty->defaultarray, length, bproperty->defaultvalue, out, r_value);
}

void RNA_property_boolean_get_array(PointerRNA *ptr, PropertyRNA *property, bool *r_value) {
	ROSE_assert(RNA_property_type(property) == PROP_BOOLEAN);
	ROSE_assert(RNA_property_array_check(property) != false);

	BoolPropertyRNA *bproperty = (BoolPropertyRNA *)property;
	IDProperty *idprop;

	if ((idprop = rna_idproperty_check(&property, ptr))) {
		if (property->arraydimension == 0) {
			r_value[0] = RNA_property_boolean_get(ptr, property);
		}
		else {
			int *values_src = IDP_Array(idprop);
			for (int i = 0; i < idprop->length; i++) {
				r_value[i] = (bool)values_src[i];
			}
		}
	}
	else if (property->arraydimension == 0) {
		r_value[0] = RNA_property_boolean_get(ptr, property);
	}
	else if (bproperty->getarray) {
		bproperty->getarray(ptr, r_value);
	}
	else if (bproperty->getarray_ex) {
		bproperty->getarray_ex(ptr, property, r_value);
	}
	else {
		rna_property_boolean_get_default_array_values(ptr, bproperty, r_value);
	}
}

void RNA_property_boolean_set_array(PointerRNA *ptr, PropertyRNA *property, const bool *r_value) {
	BoolPropertyRNA *bprop = (BoolPropertyRNA *)property;
	IDProperty *idprop;

	ROSE_assert(RNA_property_type(property) == PROP_BOOLEAN);
	ROSE_assert(RNA_property_array_check(property) != false);

	if ((idprop = rna_idproperty_check(&property, ptr))) {
		if (property->arraydimension == 0) {
			IDP_Int(idprop) = r_value[0];
		}
		else {
			int *values_dst = IDP_Array(idprop);
			for (uint i = 0; i < idprop->length; i++) {
				values_dst[i] = (int)r_value[i];
			}
		}
		rna_idproperty_touch(idprop);
	}
	else if (property->arraydimension == 0) {
		RNA_property_boolean_set(ptr, property, r_value[0]);
	}
	else if (bprop->setarray) {
		bprop->setarray(ptr, r_value);
	}
	else if (bprop->setarray_ex) {
		bprop->setarray_ex(ptr, property, r_value);
	}
	else if (property->flag & PROP_EDITABLE) {
		IDProperty *group;

		group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			idprop = IDP_New(IDP_ARRAY, (const void *)IDP_INT, idprop->length, property->identifier, 0);
			IDP_AddToGroup(group, idprop);
			int *values_dst = IDP_Array(idprop);
			for (uint i = 0; i < idprop->length; i++) {
				values_dst[i] = (int)r_value[i];
			}
		}
	}
}

bool RNA_property_boolean_get_default(PointerRNA *ptr, PropertyRNA *property) {
	BoolPropertyRNA *bproperty = (BoolPropertyRNA *)rna_ensure_property(property);

	ROSE_assert(RNA_property_type(property) == PROP_BOOLEAN);
	ROSE_assert(RNA_property_array_check(property) == false);
	ROSE_assert(ELEM(bproperty->defaultvalue, false, true));

	return bproperty->defaultvalue;
}

void RNA_property_boolean_get_default_array(PointerRNA *ptr, PropertyRNA *property, bool *r_value) {
	ROSE_assert(RNA_property_type(property) == PROP_BOOLEAN);
	ROSE_assert(RNA_property_array_check(property) != false);

	BoolPropertyRNA *bproperty = (BoolPropertyRNA *)rna_ensure_property(property);


	if (property->arraydimension == 0) {
		r_value[0] = bproperty->defaultvalue;
	}
	else {
		rna_property_boolean_get_default_array_values(ptr, bproperty, r_value);
	}
}

bool RNA_property_boolean_get_default_index(PointerRNA *ptr, PropertyRNA *prop, int index) {
	bool tmp[RNA_MAX_ARRAY_LENGTH];
	int length = rna_ensure_property_array_length(ptr, prop);

	ROSE_assert(RNA_property_type(prop) == PROP_BOOLEAN);
	ROSE_assert(RNA_property_array_check(prop) != false);
	ROSE_assert(index >= 0);
	ROSE_assert(index < length);


	if (length <= RNA_MAX_ARRAY_LENGTH) {
		RNA_property_boolean_get_default_array(ptr, prop, tmp);
		return tmp[index];
	}
	bool *tmparray, value;

	tmparray = MEM_mallocN(sizeof(bool) * length, __func__);
	RNA_property_boolean_get_default_array(ptr, prop, tmparray);
	value = tmparray[index];
	MEM_freeN(tmparray);

	return value;
}

bool RNA_boolean_get(PointerRNA *ptr, const char *name) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		return RNA_property_boolean_get(ptr, property);
	}
	fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	return false;
}

void RNA_boolean_set(PointerRNA *ptr, const char *name, bool value) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		RNA_property_boolean_set(ptr, property, value);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

/* int */

int RNA_property_int_get(PointerRNA *ptr, PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_INT);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	if (p.idprop) {
		IDProperty *idproperty = p.idprop;
		return IDP_Int(idproperty);
	}

	IntPropertyRNA *iproperty = (IntPropertyRNA *)p.rnaprop;

	if (iproperty->get) {
		return iproperty->get(ptr);
	}
	if (iproperty->get_ex) {
		return iproperty->get_ex(ptr, p.rnaprop);
	}
	return iproperty->defaultvalue;
}

void RNA_property_int_set(PointerRNA *ptr, PropertyRNA *property, int value) {
	ROSE_assert(RNA_property_type(property) == PROP_INT);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	IntPropertyRNA *iproperty = (IntPropertyRNA *)p.rnaprop;

	if (p.idprop) {
		RNA_property_int_clamp(ptr, &iproperty->property, &value);

		IDProperty *idproperty = p.idprop;
		IDP_Int(idproperty) = (int)value;
		rna_idproperty_touch(idproperty);
	}
	else if (iproperty->set) {
		iproperty->set(ptr, value);
	}
	else if (iproperty->set_ex) {
		iproperty->set_ex(ptr, &iproperty->property, value);
	}
	else if (iproperty->property.flag & PROP_EDITABLE) {
		IDProperty *group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			IDP_AddToGroup(group, IDP_New(IDP_INT, &value, 0, p.identifier, 0));
		}
	}
}

void RNA_property_int_set_index(struct PointerRNA *ptr, struct PropertyRNA *property, int index, int value) {
	ROSE_assert(RNA_property_type(property) == PROP_INT);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);
	ROSE_assert(index >= 0);
	ROSE_assert(index < p.length);

	IntPropertyRNA *iproperty = (IntPropertyRNA *)p.rnaprop;

	int tmp[RNA_MAX_ARRAY_LENGTH];

	if (p.length <= RNA_MAX_ARRAY_LENGTH) {
		RNA_property_int_get_array(ptr, property, tmp);
		tmp[index] = value;
		RNA_property_int_set_array(ptr, property, tmp);
	}
	else {
		int *tmparray = MEM_mallocN(sizeof(int) * p.length, __func__);
		RNA_property_int_get_array(ptr, property, tmparray);
		tmparray[index] = value;
		RNA_property_int_set_array(ptr, property, tmparray);
		MEM_freeN(tmparray);
	}
}

void RNA_property_int_get_array(PointerRNA *ptr, PropertyRNA *property, int *r_value) {
	ROSE_assert(RNA_property_type(property) == PROP_INT);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return;
	}

	IntPropertyRNA *iproperty = (IntPropertyRNA *)p.rnaprop;

	if (iproperty->getarray) {
		iproperty->getarray(ptr, r_value);

		return;
	}
	if (iproperty->get_ex) {
		iproperty->getarray_ex(ptr, property, r_value);

		return;
	}
	if (iproperty->get_default_array) {
		iproperty->get_default_array(ptr, property, r_value);

		return;
	}

	int length = RNA_property_array_length(ptr, property);

	if (length) {
		memcpy(r_value, iproperty->defaultarray, length * sizeof(int));

		return;
	}
}

void RNA_property_int_set_array(PointerRNA *ptr, PropertyRNA *property, const int *i_value) {
	ROSE_assert(RNA_property_type(property) == PROP_INT);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);

	if (p.idprop) {
		memcpy(IDP_Array(p.idprop), i_value, sizeof(int) * p.length);

		rna_idproperty_touch(p.idprop);
		return;
	}

	IntPropertyRNA *iproperty = (IntPropertyRNA *)p.rnaprop;

	if (iproperty->setarray) {
		iproperty->setarray(ptr, i_value);

		return;
	}
	if (iproperty->setarray_ex) {
		iproperty->setarray_ex(ptr, property, i_value);

		return;
	}
	if (iproperty->property.flag & PROP_EDITABLE) {
		IDProperty *group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			IDProperty *idprop = IDP_New(IDP_ARRAY, (const void *)IDP_INT, p.length, property->identifier, 0);
			IDP_AddToGroup(group, idprop);
			int *values_dst = IDP_Array(idprop);
			for (uint i = 0; i < p.length; i++) {
				values_dst[i] = (int)i_value[i];
			}
			rna_idproperty_touch(idprop);
		}
		return;
	}
}

ROSE_STATIC void rna_property_int_fill_default_array_values(const int *defarr, int defarr_length, int defvalue, int out_length, int *r_values) {
	if (defarr && defarr_length > 0) {
		defarr_length = ROSE_MIN(defarr_length, out_length);
		memcpy(r_values, defarr, sizeof(int) * defarr_length);
	}
	else {
		defarr_length = 0;
	}

	for (int i = defarr_length; i < out_length; i++) {
		r_values[i] = defvalue;
	}
}

ROSE_STATIC void rna_property_int_get_default_array_values(PointerRNA *ptr, IntPropertyRNA *iprop, int *r_values) {
	int length = iprop->property.totarraylength;
	int out_length = RNA_property_array_length(ptr, (PropertyRNA *)iprop);

	rna_property_int_fill_default_array_values(iprop->defaultarray, length, iprop->defaultvalue, out_length, r_values);
}

void RNA_property_int_get_default_array(PointerRNA *ptr, PropertyRNA *property, int *r_value) {
	IntPropertyRNA *iprop = (IntPropertyRNA *)rna_ensure_property(property);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return;
	}

	rna_property_int_get_default_array_values(ptr, iprop, r_value);
}

int RNA_property_int_get_default_index(PointerRNA *ptr, PropertyRNA *property, int index) {
	IntPropertyRNA *iprop = (IntPropertyRNA *)rna_ensure_property(property);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return 0;
	}

	int tmp[RNA_MAX_ARRAY_LENGTH];

	if (p.length <= RNA_MAX_ARRAY_LENGTH) {
		RNA_property_int_get_default_array(ptr, property, tmp);
		return tmp[index];
	}

	int *tmparray, value;
	tmparray = MEM_mallocN(sizeof(int) * p.length, __func__);
	RNA_property_int_get_default_array(ptr, property, tmparray);
	value = tmparray[index];
	MEM_freeN(tmparray);

	return value;
}

int RNA_property_int_get_default(PointerRNA *ptr, PropertyRNA *property) {
	IntPropertyRNA *iprop = (IntPropertyRNA *)rna_ensure_property(property);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return 0;
	}

	return iprop->defaultvalue;
}

int RNA_int_get(PointerRNA *ptr, const char *name) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		return RNA_property_int_get(ptr, property);
	}
	fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	return 0;
}

void RNA_int_set(PointerRNA *ptr, const char *name, int value) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		RNA_property_int_set(ptr, property, value);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

void RNA_int_get_array(struct PointerRNA *ptr, const char *name, int *values) {
	PropertyRNA *prop = RNA_struct_find_property(ptr, name);

	if (prop) {
		RNA_property_int_get_array(ptr, prop, values);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

void RNA_int_set_array(struct PointerRNA *ptr, const char *name, const int *values) {
	PropertyRNA *prop = RNA_struct_find_property(ptr, name);

	if (prop) {
		RNA_property_int_set_array(ptr, prop, values);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

void RNA_property_int_range(PointerRNA *ptr, PropertyRNA *property, int *r_hardmin, int *r_hardmax) {
	IntPropertyRNA *iproperty = (IntPropertyRNA *)rna_ensure_property(property);
	int softmin, softmax;

	if (property->magic != RNA_MAGIC) {
		const IDProperty *idprop = (IDProperty *)property;

		*r_hardmin = INT_MIN;
		*r_hardmax = INT_MAX;
		return;
	}

	if (iproperty->range) {
		*r_hardmin = INT_MIN;
		*r_hardmax = INT_MAX;

		iproperty->range(ptr, r_hardmin, r_hardmax, &softmin, &softmax);
	}
	else if (iproperty->range_ex) {
		*r_hardmin = INT_MIN;
		*r_hardmax = INT_MAX;

		iproperty->range_ex(ptr, property, r_hardmin, r_hardmax, &softmin, &softmax);
	}
	else {
		*r_hardmin = iproperty->hardmin;
		*r_hardmax = iproperty->hardmax;
	}
}

void RNA_property_int_ui_range(PointerRNA *ptr, PropertyRNA *property, int *r_softmin, int *r_softmax, int *r_step) {
	IntPropertyRNA *iproperty = (IntPropertyRNA *)rna_ensure_property(property);
	int hardmin, hardmax;

	if (property->magic != RNA_MAGIC) {
		const IDProperty *idprop = (IDProperty *)property;
		*r_softmin = INT_MIN;
		*r_softmax = INT_MAX;
		*r_step = 1;
		return;
	}

	*r_softmin = iproperty->softmin;
	*r_softmax = iproperty->softmax;

	if (iproperty->range) {
		hardmin = INT_MIN;
		hardmax = INT_MAX;

		iproperty->range(ptr, &hardmin, &hardmax, r_softmin, r_softmax);

		*r_softmin = ROSE_MAX(*r_softmin, hardmin);
		*r_softmax = ROSE_MIN(*r_softmax, hardmax);
	}
	else if (iproperty->range_ex) {
		hardmin = INT_MIN;
		hardmax = INT_MAX;

		iproperty->range_ex(ptr, property, &hardmin, &hardmax, r_softmin, r_softmax);

		*r_softmin = ROSE_MAX(*r_softmin, hardmin);
		*r_softmax = ROSE_MIN(*r_softmax, hardmax);
	}

	*r_step = iproperty->step;
}

int RNA_property_int_clamp(PointerRNA *ptr, PropertyRNA *property, int *value) {
	int min, max;

	RNA_property_int_range(ptr, property, &min, &max);

	if (*value < min) {
		*value = min;
		return -1;
	}
	if (*value > max) {
		*value = max;
		return 1;
	}
	return 0;
}

/* float */

float RNA_property_float_get(PointerRNA *ptr, PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	if (p.idprop) {
		IDProperty *idproperty = p.idprop;
		if (idproperty->type == IDP_FLOAT) {
			return IDP_Float(idproperty);
		}
		return IDP_Double(idproperty);
	}

	FloatPropertyRNA *fproperty = (FloatPropertyRNA *)p.rnaprop;

	if (fproperty->get) {
		return fproperty->get(ptr);
	}
	if (fproperty->get_ex) {
		return fproperty->get_ex(ptr, p.rnaprop);
	}
	return fproperty->defaultvalue;
}

void RNA_property_float_set(PointerRNA *ptr, PropertyRNA *property, float value) {
	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	FloatPropertyRNA *fproperty = (FloatPropertyRNA *)p.rnaprop;

	if (p.idprop) {
		RNA_property_float_clamp(ptr, &fproperty->property, &value);

		IDProperty *idproperty = p.idprop;
		if (idproperty->type == IDP_FLOAT) {
			IDP_Float(idproperty) = (float)value;
		}
		else {
			IDP_Double(idproperty) = (double)value;
		}
		rna_idproperty_touch(idproperty);
	}
	else if (fproperty->set) {
		fproperty->set(ptr, value);
	}
	else if (fproperty->set_ex) {
		fproperty->set_ex(ptr, &fproperty->property, value);
	}
	else if (fproperty->property.flag & PROP_EDITABLE) {
		IDProperty *group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			IDP_AddToGroup(group, IDP_New(IDP_FLOAT, &value, 0, p.identifier, 0));
		}
	}
}

void RNA_property_float_get_array(PointerRNA *ptr, PropertyRNA *property, float *r_value) {
	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) == true);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);

	if (p.idprop) {
		IDProperty *idprop = p.idprop;

		ROSE_assert(idprop->length == RNA_property_array_length(ptr, property) || (property->flag & PROP_IDPROPERTY));

		if (idprop->subtype == IDP_FLOAT) {
			memcpy(r_value, IDP_Array(idprop), sizeof(float) * p.length);
		}
		else {
			for (int i = 0; i < p.length; i++) {
				r_value[i] = (float)(((double *)IDP_Array(idprop))[i]);
			}
		}

		return;
	}

	FloatPropertyRNA *fproperty = (FloatPropertyRNA *)p.rnaprop;

	if (fproperty->getarray) {
		fproperty->getarray(ptr, r_value);

		return;
	}
	if (fproperty->get_ex) {
		fproperty->getarray_ex(ptr, property, r_value);

		return;
	}
	if (fproperty->get_default_array) {
		fproperty->get_default_array(ptr, property, r_value);

		return;
	}
	
	int length = RNA_property_array_length(ptr, property);

	if (length) {
		memcpy(r_value, fproperty->defaultarray, length * sizeof(float));

		return;
	}
}

void RNA_property_float_set_array(PointerRNA *ptr, PropertyRNA *property, const float *f_value) {
	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) == true);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);

	if (p.idprop) {
		if (p.idprop->subtype == IDP_FLOAT) {
			memcpy(IDP_Array(p.idprop), f_value, sizeof(float) * p.length);
		}
		else {
			for (int i = 0; i < p.length; i++) {
				((double *)IDP_Array(p.idprop))[i] = f_value[i];
			}
		}

		rna_idproperty_touch(p.idprop);
		return;
	}

	FloatPropertyRNA *fproperty = (FloatPropertyRNA *)p.rnaprop;

	if (fproperty->setarray) {
		fproperty->setarray(ptr, f_value);

		return;
	}
	if (fproperty->setarray_ex) {
		fproperty->setarray_ex(ptr, property, f_value);

		return;
	}

	if (fproperty->property.flag & PROP_EDITABLE) {
		IDProperty *group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			IDProperty *idprop = IDP_New(IDP_ARRAY, (const void *)IDP_FLOAT, p.length, property->identifier, 0);
			IDP_AddToGroup(group, idprop);
			float *values_dst = IDP_Array(idprop);
			for (uint i = 0; i < p.length; i++) {
				values_dst[i] = (int)f_value[i];
			}
			rna_idproperty_touch(idprop);
		}
		return;
	}
}

ROSE_STATIC void rna_property_float_fill_default_array_values(const float *defarr, int defarr_length, float defvalue, int out_length, float *r_values) {
	if (defarr && defarr_length > 0) {
		defarr_length = ROSE_MIN(defarr_length, out_length);
		memcpy(r_values, defarr, sizeof(float) * defarr_length);
	}
	else {
		defarr_length = 0;
	}

	for (int i = defarr_length; i < out_length; i++) {
		r_values[i] = defvalue;
	}
}

ROSE_STATIC void rna_property_float_get_default_array_values(PointerRNA *ptr, FloatPropertyRNA *fproperty, float *r_values) {
	int length = fproperty->property.totarraylength;
	int out_length = RNA_property_array_length(ptr, (PropertyRNA *)fproperty);

	rna_property_float_fill_default_array_values(fproperty->defaultarray, length, fproperty->defaultvalue, out_length, r_values);
}

void RNA_property_float_get_default_array(struct PointerRNA *ptr, struct PropertyRNA *property, float *r_value) {
	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) == true);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(p.is_array);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return;
	}

	rna_property_float_get_default_array_values(ptr, (FloatPropertyRNA *)property, r_value);
}

float RNA_property_float_get_default_index(struct PointerRNA *ptr, struct PropertyRNA *property, int index) {
	float tmp[RNA_MAX_ARRAY_LENGTH];
	int len = rna_ensure_property_array_length(ptr, property);

	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) != false);
	ROSE_assert(index >= 0);
	ROSE_assert(index < len);

	if (len <= RNA_MAX_ARRAY_LENGTH) {
		RNA_property_float_get_default_array(ptr, property, tmp);
		return tmp[index];
	}
	float *tmparray, value;

	tmparray = MEM_mallocN(sizeof(float) * len, __func__);
	RNA_property_float_get_default_array(ptr, property, tmparray);
	value = tmparray[index];
	MEM_freeN(tmparray);

	return value;
}

float RNA_property_float_get_default(struct PointerRNA *ptr, struct PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) == false);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return 0.0f;
	}

	FloatPropertyRNA *fproperty = (FloatPropertyRNA *)property;

	return fproperty->defaultvalue;
}

float RNA_property_float_get_index(PointerRNA *ptr, PropertyRNA *property, int index) {
	float tmp[RNA_MAX_ARRAY_LENGTH];
	int len = rna_ensure_property_array_length(ptr, property);

	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) != false);
	ROSE_assert(index >= 0);
	ROSE_assert(index < len);

	if (len <= RNA_MAX_ARRAY_LENGTH) {
		RNA_property_float_get_array(ptr, property, tmp);
		return tmp[index];
	}
	float *tmparray, value;

	tmparray = MEM_mallocN(sizeof(float) * len, __func__);
	RNA_property_float_get_array(ptr, property, tmparray);
	value = tmparray[index];
	MEM_freeN(tmparray);

	return value;
}

float RNA_float_get(PointerRNA *ptr, const char *name) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		return RNA_property_float_get(ptr, property);
	}
	fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	return 0;
}

void RNA_float_set(PointerRNA *ptr, const char *name, float value) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		RNA_property_float_set(ptr, property, value);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

void RNA_float_get_array(PointerRNA *ptr, const char *name, float *values) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		RNA_property_float_get_array(ptr, property, values);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

void RNA_float_set_array(PointerRNA *ptr, const char *name, const float *values) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		RNA_property_float_set_array(ptr, property, values);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

void RNA_property_float_set_index(PointerRNA *ptr, PropertyRNA *property, int index, float value) {
	float tmp[RNA_MAX_ARRAY_LENGTH];
	int len = rna_ensure_property_array_length(ptr, property);

	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) != false);
	ROSE_assert(index >= 0);
	ROSE_assert(index < len);

	if (len <= RNA_MAX_ARRAY_LENGTH) {
		RNA_property_float_get_array(ptr, property, tmp);
		tmp[index] = value;
		RNA_property_float_set_array(ptr, property, tmp);
	}
	else {
		float *tmparray;

		tmparray = MEM_mallocN(sizeof(float) * len, __func__);
		RNA_property_float_get_array(ptr, property, tmparray);
		tmparray[index] = value;
		RNA_property_float_set_array(ptr, property, tmparray);
		MEM_freeN(tmparray);
	}
}

void RNA_property_float_range(PointerRNA *ptr, PropertyRNA *property, float *r_hardmin, float *r_hardmax) {
	FloatPropertyRNA *fproperty = (FloatPropertyRNA *)rna_ensure_property(property);
	float softmin, softmax;

	if (property->magic != RNA_MAGIC) {
		const IDProperty *idprop = (IDProperty *)property;
		*r_hardmin = -FLT_MAX;
		*r_hardmax = FLT_MAX;
		return;
	}

	if (fproperty->range) {
		*r_hardmin = -FLT_MAX;
		*r_hardmax = FLT_MAX;

		fproperty->range(ptr, r_hardmin, r_hardmax, &softmin, &softmax);
	}
	else if (fproperty->range_ex) {
		*r_hardmin = -FLT_MAX;
		*r_hardmax = FLT_MAX;

		fproperty->range_ex(ptr, property, r_hardmin, r_hardmax, &softmin, &softmax);
	}
	else {
		*r_hardmin = fproperty->hardmin;
		*r_hardmax = fproperty->hardmax;
	}
}

void RNA_property_float_ui_range(PointerRNA *ptr, PropertyRNA *property, float *r_softmin, float *r_softmax, float *r_step, float *r_precision) {
	FloatPropertyRNA *fproperty = (FloatPropertyRNA *)rna_ensure_property(property);
	float hardmin, hardmax;

	if (property->magic != RNA_MAGIC) {
		const IDProperty *idprop = (IDProperty *)property;
		*r_softmin = -FLT_MAX;
		*r_softmax = FLT_MAX;
		*r_step = 1.0f;
		*r_precision = 3.0f;
		return;
	}

	*r_softmin = fproperty->softmin;
	*r_softmax = fproperty->softmax;

	if (fproperty->range) {
		hardmin = -FLT_MAX;
		hardmax = FLT_MAX;

		fproperty->range(ptr, &hardmin, &hardmax, r_softmin, r_softmax);

		*r_softmin = ROSE_MAX(*r_softmin, hardmin);
		*r_softmax = ROSE_MIN(*r_softmax, hardmax);
	}
	else if (fproperty->range_ex) {
		hardmin = -FLT_MAX;
		hardmax = FLT_MAX;

		fproperty->range_ex(ptr, property, &hardmin, &hardmax, r_softmin, r_softmax);

		*r_softmin = ROSE_MAX(*r_softmin, hardmin);
		*r_softmax = ROSE_MIN(*r_softmax, hardmax);
	}

	*r_step = fproperty->step;
	*r_precision = (float)fproperty->precision;
}

int RNA_property_float_clamp(PointerRNA *ptr, PropertyRNA *property, float *value) {
	float min, max;

	RNA_property_float_range(ptr, property, &min, &max);

	if (*value < min) {
		*value = min;
		return -1;
	}
	if (*value > max) {
		*value = max;
		return 1;
	}
	return 0;
}

/* enum */

int RNA_property_enum_get(PointerRNA *ptr, PropertyRNA *prop) {
	EnumPropertyRNA *eprop = (EnumPropertyRNA *)prop;
	IDProperty *idprop;

	ROSE_assert(RNA_property_type(prop) == PROP_ENUM);

	if ((idprop = rna_idproperty_check(&prop, ptr))) {
		return IDP_Int(idprop);
	}
	if (eprop->get) {
		return eprop->get(ptr);
	}
	if (eprop->get_ex) {
		return eprop->get_ex(ptr, prop);
	}
	return eprop->defaultvalue;
}

void RNA_property_enum_set(PointerRNA *ptr, PropertyRNA *prop, int value) {
	EnumPropertyRNA *eprop = (EnumPropertyRNA *)prop;
	IDProperty *idprop;

	ROSE_assert(RNA_property_type(prop) == PROP_ENUM);

	if ((idprop = rna_idproperty_check(&prop, ptr))) {
		IDP_Int(idprop) = value;
		rna_idproperty_touch(idprop);
	}
	else if (eprop->set) {
		eprop->set(ptr, value);
	}
	else if (eprop->set_ex) {
		eprop->set_ex(ptr, prop, value);
	}
	else if (prop->flag & PROP_EDITABLE) {
		IDPropertyData val = {0};
		IDProperty *group;

		val.value1 = value;

		group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			IDP_AddToGroup(group, IDP_New(IDP_INT, &val, 0, prop->identifier, 0));
		}
	}
}

int RNA_property_enum_get_default(PointerRNA *ptr, PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_FLOAT);
	ROSE_assert(RNA_property_array_check(property) == false);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	ROSE_assert(!p.is_array);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return 0;
	}

	EnumPropertyRNA *eproperty = (EnumPropertyRNA *)property;

	return eproperty->defaultvalue;
}

void RNA_property_enum_items_ex(rContext *C, PointerRNA *ptr, PropertyRNA *property, const bool use_static, const EnumPropertyItem **r_item, int *r_total, bool *r_free) {
	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	if (p.idprop) {
		ROSE_assert_unreachable();

		return;
	}

	EnumPropertyRNA *eproperty = (EnumPropertyRNA *)property;

	*r_free = false;

	if (!use_static && (eproperty->item_fn != NULL)) {
		const EnumPropertyItem *item = eproperty->item_fn(C, ptr, property, r_free);

		ROSE_assert(item != NULL);

		if (r_total) {
			for (int total = 0; item[total].identifier; total++) {
				*r_total = total;
			}
		}

		*r_item = item;
		return;
	}

	*r_item = eproperty->item;
	if (r_total) {
		*r_total = eproperty->count;
	}
}

void RNA_property_enum_items(rContext *C, PointerRNA *ptr, PropertyRNA *prop, const EnumPropertyItem **r_item, int *r_total, bool *r_free) {
	RNA_property_enum_items_ex(C, ptr, prop, false, r_item, r_total, r_free);
}

bool RNA_property_enum_name(rContext *C, PointerRNA *ptr, PropertyRNA *prop, const int value, const char **r_name) {
	const EnumPropertyItem *item = NULL;
	bool free;

	RNA_property_enum_items(C, ptr, prop, &item, NULL, &free);
	if (item) {
		bool result;
		result = RNA_enum_name(item, value, r_name);
		if (free) {
			MEM_freeN(item);
		}

		return result;
	}
	return false;
}

bool RNA_property_enum_item_from_value_get(rContext *C, PointerRNA *ptr, PropertyRNA *prop, const int value, EnumPropertyItem *r_item) {
	EnumPropertyItem *const item = NULL;
	bool free;

	RNA_property_enum_items(C, ptr, prop, &item, NULL, &free);

	if (item) {
		const int i = RNA_enum_from_value(item, value);
		bool result;

		if (i != -1) {
			*r_item = item[i];
			result = true;
		}
		else {
			result = false;
		}

		if (free) {
			MEM_freeN(item);
		}

		return result;
	}

	return false;
}

int RNA_enum_get(struct PointerRNA *ptr, const char *name) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		return RNA_property_enum_get(ptr, property);
	}
	fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	return 0;
}

int RNA_enum_from_value(const EnumPropertyItem *item, int value) {
	for (int i = 0; item[i].identifier; i++) {
		if (item[i].identifier[0] && item[i].value == value) {
			return i;
		}
	}

	return -1;
}

void RNA_enum_set(struct PointerRNA *ptr, const char *name, int value) {
	PropertyRNA *prop = RNA_struct_find_property(ptr, name);

	if (prop) {
		RNA_property_enum_set(ptr, prop, value);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

bool RNA_enum_name(const EnumPropertyItem *item, const int value, const char **r_name) {
	const int i = RNA_enum_from_value(item, value);
	if (i != -1) {
		*r_name = item[i].name;
		return true;
	}
	return false;
}

/* string */

void RNA_property_string_get(PointerRNA *ptr, PropertyRNA *property, char *value) {
	ROSE_assert(RNA_property_type(property) == PROP_STRING);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	if (p.idprop) {
		const size_t length = property_string_length_storage(ptr, p);

		LIB_strcpy(value, length + 1, IDP_String(p.idprop));
		return;
	}

	StringPropertyRNA *sproperty = (StringPropertyRNA *)property;

	if (sproperty->get) {
		sproperty->get(ptr, value);
		return;
	}
	if (sproperty->get_ex) {
		sproperty->get_ex(ptr, &sproperty->property, value);
		return;
	}

	LIB_strcpy(value, sproperty->maxlength, sproperty->defaultvalue);
}

void RNA_property_string_set(PointerRNA *ptr, PropertyRNA *property, const char *value) {
	ROSE_assert(RNA_property_type(property) == PROP_STRING);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	if (p.idprop) {
		IDP_AssignString(p.idprop, value);
		rna_idproperty_touch(p.idprop);
		return;
	}
	
	StringPropertyRNA *sproperty = (StringPropertyRNA *)p.rnaprop;
	if (sproperty->set) {
		sproperty->set(ptr, value);
		return;
	}
	if (sproperty->set_ex) {
		sproperty->set_ex(ptr, property, value);
		return;
	}

	if (sproperty->property.flag & PROP_EDITABLE) {
		IDProperty *group;
		if ((group = RNA_struct_system_idprops(ptr, true))) {
			IDP_AddToGroup(group, IDP_NewString(value, p.identifier, 0));
		}
	}
}

int RNA_property_string_length(PointerRNA *ptr, PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_STRING);

	PropertyRNAorID p;
	rna_property_rna_or_id_get(property, ptr, &p);

	return property_string_length_storage(ptr, p);
}

void RNA_property_string_get_default(PropertyRNA *property, char *buffer, int maxlen) {
	ROSE_assert(RNA_property_type(property) == PROP_STRING);

	if (property->magic != RNA_MAGIC) {
		ROSE_assert_unreachable();

		return;
	}

	StringPropertyRNA *sproperty = (StringPropertyRNA *)property;

	LIB_strcpy(buffer, maxlen, sproperty->defaultvalue);
}

char *RNA_property_string_get_default_alloc(PropertyRNA *property, char *buffer, int maxlen, int *r_length) {
	ROSE_assert(RNA_property_type(property) == PROP_STRING);

	int length = RNA_property_string_default_length(property);

	char *buf;
	if (length + 1 < maxlen) {
		buf = buffer;
	}
	else {
		buf = MEM_callocN(sizeof(char) * (length + 1), __func__);
	}

	RNA_property_string_get_default(property, buf, length + 1);

	if (r_length) {
		*r_length = length;
	}

	return buf;
}

int RNA_property_string_default_length(PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_STRING);

	if (property->magic != RNA_MAGIC) {
		ROSE_assert_unreachable();

		return 0;
	}

	StringPropertyRNA *sproperty = (StringPropertyRNA *)property;

	return LIB_strlen(sproperty->defaultvalue);
}

void RNA_string_get(PointerRNA *ptr, const char *name, char *value) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		RNA_property_string_get(ptr, property, value);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
		value[0] = '\0';
	}
}

void RNA_string_set(PointerRNA *ptr, const char *name, const char *value) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		RNA_property_string_set(ptr, property, value);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}
}

int RNA_string_length(PointerRNA *ptr, const char *name) {
	PropertyRNA *property = RNA_struct_find_property(ptr, name);

	if (property) {
		return RNA_property_string_length(ptr, property);
	}
	else {
		fprintf(stderr, "[RNA] %s: \"%s.%s\" not found.\n", __func__, ptr->type->identifier, name);
	}

	return 0;
}

int RNA_property_string_max_length(PropertyRNA *property) {
	StringPropertyRNA *sproperty = (StringPropertyRNA *)rna_ensure_property(property);
	return sproperty->maxlength;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name PointerRNA
 * \{ */

StructRNA *RNA_property_pointer_type(PointerRNA *ptr, PropertyRNA *property) {
	if (property->magic != RNA_MAGIC) {
		const IDProperty *idprop = (IDProperty *)property;
		if (idprop->type == IDP_ID) {
			return rna_ID_code_to_rna(idprop->type);
		}
	}

	property = rna_ensure_property(property);

	if (property->type == PROP_POINTER) {
		PointerPropertyRNA *pprop = (PointerPropertyRNA *)property;

		if (pprop->type) {
			return pprop->type(ptr);
		}
		if (pprop->srna) {
			return pprop->srna;
		}
	}
	else if (property->type == PROP_COLLECTION) {
		CollectionPropertyRNA *cproperty = (CollectionPropertyRNA *)property;

		if (cproperty->element) {
			return cproperty->element;
		}
	}

	return &RNA_UnkownType;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name StructRNA
 * \{ */

PropertyRNA *RNA_struct_iterator_property(StructRNA *type) {
	return type->iteratorproperty;
}

bool RNA_struct_is_ID(const StructRNA *type) {
	return (type->flag & STRUCT_ID) != 0;
}

bool RNA_struct_is_a(const StructRNA *type, const StructRNA *srna) {
	const StructRNA *base;

	if (srna == &RNA_AnyType) {
		return true;
	}

	if (!type) {
		return false;
	}

	/* ptr->type is always maximally refined */
	for (base = type; base; base = base->base) {
		if (base == srna) {
			return true;
		}
	}

	return false;
}

PropertyRNA *RNA_struct_find_property(PointerRNA *ptr, const char *identifier) {
	if (identifier[0] == '[' && identifier[1] == '"') {
		PropertyRNA *newprop = NULL;

		/* only support single level props */

		PointerRNA newptr;
		if (RNA_path_resolve_property(ptr, identifier, &newptr, &newprop) && (newptr.type == ptr->type) && (newptr.data == ptr->data)) {
			return newprop;
		}
	}
	else {
		/* most common case */
		PropertyRNA *iterprop = RNA_struct_iterator_property(ptr->type);
		PointerRNA propptr;

		if (!iterprop) {
			return NULL;
		}

		if (RNA_property_collection_lookup_string(ptr, iterprop, identifier, &propptr)) {
			return (PropertyRNA *)propptr.data;
		}
	}

	return NULL;
}

PropertyRNA *RNA_struct_type_find_property_no_base(StructRNA *srna, const char *identifier) {
	return LIB_findstr_pointer(&srna->container.properties, identifier, offsetof(PropertyRNA, identifier));
}

PropertyRNA *RNA_struct_type_find_property(StructRNA *srna, const char *identifier) {
	for (; srna; srna = srna->base) {
		PropertyRNA *prop = RNA_struct_type_find_property_no_base(srna, identifier);
		if (prop != NULL) {
			return prop;
		}
	}
	return NULL;
}

PropertyRNA *RNA_struct_find_property_check(PointerRNA *pointer, const char *name, const ePropertyType property_type_check) {
	PropertyRNA *property = RNA_struct_find_property(pointer, name);
	if (!property) {
		return NULL;
	}
	const ePropertyType prop_type = RNA_property_type(property);
	if (prop_type == property_type_check) {
		return property;
	}
	fprintf(stderr, "[RNA] '%s : %s()' expected, got '%s : %s()'\n", name, RNA_property_type_typename(property_type_check), name, RNA_property_type_typename(prop_type));
	return NULL;
}

PropertyRNA *RNA_struct_find_collection_property_check(PointerRNA *pointer, const char *name, const StructRNA *struct_type_check) {
	PropertyRNA *property = RNA_struct_find_property(pointer, name);
	if (!property) {
		return NULL;
	}

	const ePropertyType prop_type = RNA_property_type(property);
	const StructRNA *prop_struct_type = RNA_property_pointer_type(pointer, property);
	if (prop_type == PROP_COLLECTION && prop_struct_type == struct_type_check) {
		return property;
	}

	if (prop_type != PROP_COLLECTION) {
		fprintf(stderr, "[RNA] '%s : %s(type = %s)' expected, got '%s : %s()\n'", name, RNA_property_type_typename(PROP_COLLECTION), RNA_struct_identifier(struct_type_check), name, RNA_property_type_typename(prop_type));
		return NULL;
	}

	fprintf(stderr, "[RNA] '%s : %s(type = %s)' expected, got '%s : %s(type = %s)'\n", name, RNA_property_type_typename(PROP_COLLECTION), RNA_struct_identifier(struct_type_check), name, RNA_property_type_typename(prop_type), RNA_struct_identifier(prop_struct_type));
	return NULL;
}

IDProperty **RNA_struct_idprops_p(PointerRNA *ptr) {
	StructRNA *type = ptr->type;
	if (type == NULL) {
		return NULL;
	}
	if (type->idproperties == NULL) {
		return NULL;
	}

	return type->idproperties(ptr);
}

IDProperty *RNA_struct_idprops(PointerRNA *ptr, bool create) {
	IDProperty **property_ptr = RNA_struct_idprops_p(ptr);
	if (property_ptr == NULL) {
		return NULL;
	}

	if (create && *property_ptr == NULL) {
		*property_ptr = IDP_New(IDP_GROUP, NULL, 0, "RNAStruct->idproperty", 0);
	}

	return *property_ptr;
}

const char *RNA_struct_identifier(const StructRNA *type) {
	return type->identifier;
}

const char *RNA_struct_name(const StructRNA *type) {
	return type->name;
}

PropertyRNA *RNA_struct_name_property(const StructRNA *type) {
	return type->nameproperty;
}

char *RNA_struct_name_get_alloc(struct PointerRNA *ptr, char *fixedbuf, size_t fixedlen, int *r_length) {
	if (ptr->data) {
		PropertyRNA *property = RNA_struct_name_property(ptr->type);
		if (property) {
			return RNA_property_string_get_alloc(ptr, property, fixedbuf, fixedlen, r_length);
		}
	}
	return NULL;
}

bool RNA_struct_property_is_set_ex(PointerRNA *ptr, const char *identifier, bool use_ghost) {
	PropertyRNA *prop = RNA_struct_find_property(ptr, identifier);

	if (prop) {
		return RNA_property_is_set_ex(ptr, prop, use_ghost);
	}
	return false;
}

bool RNA_struct_property_is_set(PointerRNA *ptr, const char *identifier) {
	PropertyRNA *prop = RNA_struct_find_property(ptr, identifier);

	if (prop) {
		return RNA_property_is_set(ptr, prop);
	}
	return false;
}

/** \} */

/* -------------------------------------------------------------------- */
/** \name Iteraton
 * \{ */

void rna_iterator_array_begin(CollectionPropertyIterator *iter, PointerRNA *ptr, void *data, size_t itemsize, int64_t length, bool free_ptr, IteratorSkipFunc skip) {
	iter->parent = *ptr;

	ArrayIterator *internal;

	if (data == NULL) {
		length = 0;
	}
	else if (length == 0) {
		data = NULL;
		itemsize = 0;
	}
	else if (length < 0 || length > INT_MAX / itemsize) {
		/* This path is never expected to execute. Assert and trace if it ever does. */
		ROSE_assert_unreachable();
		data = NULL;
		length = 0;
	}

	internal = &iter->internal.array;
	internal->ptr = (char *)(data);
	internal->free_ptr = free_ptr ? data : NULL;
	internal->endptr = ((char *)data) + itemsize * length;
	internal->itemsize = itemsize;
	internal->skip = skip;
	internal->length = length;

	iter->valid = (internal->ptr != internal->endptr);

	if (skip && iter->valid && skip(iter, internal->ptr)) {
		rna_iterator_array_next(iter);
	}
}

void rna_iterator_array_next(CollectionPropertyIterator *iter) {
	ArrayIterator *internal = &iter->internal.array;

	if (internal->skip) {
		do {
			internal->ptr += internal->itemsize;
			iter->valid = (internal->ptr != internal->endptr);
		} while (iter->valid && internal->skip(iter, internal->ptr));
	}
	else {
		internal->ptr += internal->itemsize;
		iter->valid = (internal->ptr != internal->endptr);
	}
}

void rna_iterator_array_end(CollectionPropertyIterator *iter) {
	ArrayIterator *internal = &iter->internal.array;

	MEM_SAFE_FREE(internal->free_ptr);
}

void *rna_iterator_array_get(CollectionPropertyIterator *iter) {
	ArrayIterator *internal = &iter->internal.array;

	return internal->ptr;
}

void rna_iterator_listbase_begin(CollectionPropertyIterator *iter, PointerRNA *ptr, ListBase *lb, IteratorSkipFunc skip) {
	iter->parent = *ptr;

	ListBaseIterator *internal = &iter->internal.listbase;

	internal->link = (lb) ? (Link *)(lb->first) : NULL;
	internal->skip = skip;

	iter->valid = (internal->link != NULL);

	if (skip && iter->valid && skip(iter, internal->link)) {
		rna_iterator_listbase_next(iter);
	}
}

void rna_iterator_listbase_next(CollectionPropertyIterator *iter) {
	ListBaseIterator *internal = &iter->internal.listbase;

	if (internal->skip) {
		do {
			internal->link = internal->link->next;
			iter->valid = (internal->link != NULL);
		} while (iter->valid && internal->skip(iter, internal->link));
	}
	else {
		internal->link = internal->link->next;
		iter->valid = (internal->link != NULL);
	}
}

void rna_iterator_listbase_end(CollectionPropertyIterator *iter) {
}

void *rna_iterator_listbase_get(CollectionPropertyIterator *iter) {
	ListBaseIterator *internal = &iter->internal.listbase;

	return internal->link;
}

#ifdef RNA_RUNTIME

void rna_builtin_properties_begin(CollectionPropertyIterator *iter, PointerRNA *ptr) {
	PointerRNA newptr;

	/* we create a new pointer with the type as the data */
	newptr.type = &RNA_Struct;
	newptr.data = ptr->type;

	if (ptr->type->flag & STRUCT_ID) {
		newptr.owner = (ID *)(ptr->data);
	}
	else {
		newptr.owner = NULL;
	}

	iter->parent = newptr;
	iter->builtin_parent = *ptr;

	rna_Struct_properties_begin(iter, &newptr);
}

void rna_builtin_properties_next(CollectionPropertyIterator *iter) {
	rna_Struct_properties_next(iter);
}

void rna_builtin_properties_end(CollectionPropertyIterator *iter) {
}

PointerRNA rna_builtin_properties_get(CollectionPropertyIterator *iter) {
	return rna_Struct_properties_get(iter);
}

#endif

/** \} */

/* -------------------------------------------------------------------- */
/** \name Pointer Handling
 * \{ */

void rna_pointer_create_with_ancestors(const PointerRNA *parent, StructRNA *type, void *data, PointerRNA *r_ptr) {
	if (data) {
		if (type && type->flag & STRUCT_ID) {
			/* Currently, assume that an ID PointerRNA never has an ancestor.
			 * NOTE: This may become an issue for embedded IDs in the future, see also
			 * #PointerRNA::ancestors docs. */
			r_ptr->owner = data;
			r_ptr->type = type;
			r_ptr->data = data;
		}
		else {
			r_ptr->owner = parent->owner;
			r_ptr->type = type;
			r_ptr->data = data;
		}
		rna_pointer_refine(r_ptr);
	}
	else {
		r_ptr->owner = NULL;
		r_ptr->type = NULL;
		r_ptr->data = NULL;
	}
}

PointerRNA property_pointer_get(PointerRNA *ptr, PropertyRNA *prop) {
	PointerPropertyRNA *pprop = (PointerPropertyRNA *)prop;
	IDProperty *idprop;

	ROSE_assert(RNA_property_type(prop) == PROP_POINTER);

	if ((idprop = rna_idproperty_check(&prop, ptr))) {
		pprop = (PointerPropertyRNA *)prop;

		if (RNA_struct_is_ID(pprop->srna)) {
			/* ID PointerRNA should not have ancestors currently. */
			return RNA_id_pointer_create(idprop->type == IDP_GROUP ? NULL : IDP_Id(idprop));
		}

		/* for groups, data is idprop itself */
		if (pprop->type) {
			return RNA_pointer_create_with_parent(ptr, pprop->type(ptr), idprop);
		}

		return RNA_pointer_create_with_parent(ptr, pprop->srna, idprop);
	}

	if (pprop->get) {
		return pprop->get(ptr);
	}

	return PointerRNA_NULL;
}

PointerRNA RNA_pointer_create_discrete(ID *id, StructRNA *type, void *data) {
	PointerRNA ptr = {
		.owner = id,
		.type = type,
		.data = data,
	};

	if (data) {
		rna_pointer_refine(&ptr);
	}

	return ptr;
}

PointerRNA RNA_pointer_create_with_parent(const PointerRNA *parent, StructRNA *type, void *data) {
	PointerRNA result;
	rna_pointer_create_with_ancestors(parent, type, data, &result);
	return result;
}

PointerRNA RNA_property_pointer_get(PointerRNA *ptr, PropertyRNA *prop) {
	return property_pointer_get(ptr, prop);
}

PointerRNA RNA_property_pointer_get_default(PropertyRNA *property) {
	ROSE_assert(RNA_property_type(property) == PROP_POINTER);

	return PointerRNA_NULL;
}

void RNA_property_pointer_set(struct PointerRNA *ptr, struct PropertyRNA *property, PointerRNA value) {
	/* Detect IDProperty and retrieve the actual PropertyRNA pointer before cast. */
	IDProperty *idprop = rna_idproperty_check(&property, ptr);

	PointerPropertyRNA *pproperty = (PointerPropertyRNA *)property;
	ROSE_assert(RNA_property_type(property) == PROP_POINTER);

	/* Check types. */
	if (pproperty->set != NULL) {
		/* Assigning to a real RNA property. */
		if (value.type != NULL && !RNA_struct_is_a(value.type, pproperty->srna)) {
			fprintf(stderr, "[RNA] %s: expected %s type, not %s\n", __func__, pproperty->srna->identifier, value.type->identifier);
			return;
		}
	}
	else {
		/* Assigning to an IDProperty disguised as RNA one. */
		if (value.type != NULL && !RNA_struct_is_a(value.type, &RNA_ID)) {
			fprintf(stderr, "[RNA] %s: expected ID type, not %s", __func__, pproperty->srna->identifier);
			return;
		}
	}

	/* We got an existing IDProperty. */
	if (idprop != NULL) {
		/* Not-yet-defined ID IDProps have an IDP_GROUP type, not an IDP_ID one - because of reasons?
		 * XXX This has to be investigated fully - there might be a good reason for it, but off hands
		 * this seems really weird... */
		if (idprop->type == IDP_ID) {
			IDP_AssignID(idprop, value.data, 0);
			rna_idproperty_touch(idprop);
		}
		else {
			ROSE_assert(idprop->type == IDP_GROUP);

			IDPropertyData val = {0};
			IDProperty *group = RNA_struct_system_idprops(ptr, true);
			ROSE_assert(group != NULL);

			val.pointer = ptr->data;

			IDP_ReplaceInGroup_ex(group, IDP_New(IDP_ID, &val, 0, idprop->name, 0), idprop);
		}
	}
	/* RNA property. */
	else if (pproperty->set) {
		if (!((property->flag & PROP_NEVER_NULL) && value.data == NULL)) {
			pproperty->set(ptr, value);
		}
	}
	/* IDProperty disguised as RNA property (and not yet defined in ptr). */
	else if (property->flag & PROP_EDITABLE) {
		IDPropertyData val = {0};
		IDProperty *group;

		val.pointer = value.data;

		group = RNA_struct_system_idprops(ptr, true);
		if (group) {
			IDP_ReplaceInGroup(group, IDP_New(IDP_ID, &val, 0, property->identifier, 0));
		}
	}
}

/** \} */
