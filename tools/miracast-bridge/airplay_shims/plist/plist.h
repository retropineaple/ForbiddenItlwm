#ifndef SHIM_PLIST_H
#define SHIM_PLIST_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void *plist_t;

int plist_is_dict(plist_t node);
int plist_is_array(plist_t node);
int plist_is_string(plist_t node);
int plist_is_data(plist_t node);
int plist_is_uint(plist_t node);
int plist_is_bool(plist_t node);
int plist_is_real(plist_t node);

#define PLIST_IS_DICT(x)   plist_is_dict(x)
#define PLIST_IS_ARRAY(x)  plist_is_array(x)
#define PLIST_IS_STRING(x) plist_is_string(x)
#define PLIST_IS_DATA(x)   plist_is_data(x)
#define PLIST_IS_UINT(x)   plist_is_uint(x)
#define PLIST_IS_BOOL(x)   plist_is_bool(x)
#define PLIST_IS_REAL(x)   plist_is_real(x)

plist_t plist_new_dict(void);
plist_t plist_new_array(void);
plist_t plist_new_string(const char *val);
plist_t plist_new_bool(uint8_t val);
plist_t plist_new_uint(uint64_t val);
plist_t plist_new_real(double val);
plist_t plist_new_data(const char *val, uint64_t length);

void plist_free(plist_t plist);
void plist_mem_free(void *ptr);

plist_t plist_dict_get_item(plist_t node, const char *key);
void plist_dict_set_item(plist_t node, const char *key, plist_t item);

uint32_t plist_array_get_size(plist_t node);
plist_t plist_array_get_item(plist_t node, uint32_t n);
void plist_array_append_item(plist_t node, plist_t item);

void plist_get_string_val(plist_t node, char **val);
void plist_get_bool_val(plist_t node, uint8_t *val);
void plist_get_uint_val(plist_t node, uint64_t *val);
void plist_get_real_val(plist_t node, double *val);
void plist_get_data_val(plist_t node, char **val, uint64_t *length);
const char *plist_get_data_ptr(plist_t node, uint64_t *length);

void plist_from_bin(const char *plist_bin, uint32_t length, plist_t *plist);
void plist_to_bin(plist_t plist, char **plist_bin, uint32_t *length);
void plist_to_xml(plist_t plist, char **plist_xml, uint32_t *length);

#ifdef __cplusplus
}
#endif

#endif /* SHIM_PLIST_H */
