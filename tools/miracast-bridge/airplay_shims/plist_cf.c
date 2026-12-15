#include "plist/plist.h"
#include <CoreFoundation/CoreFoundation.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

/* CoreFoundation internal 128-bit integer representation used for bplist00 0x14 (uint64 > INT64_MAX) */
typedef struct {
    int64_t high;
    uint64_t low;
} cf_sint128_t;

#ifndef kCFNumberSInt128Type_Compat
#define kCFNumberSInt128Type_Compat ((CFNumberType)17)
#endif

int plist_is_dict(plist_t node) {
    return node != NULL && CFGetTypeID((CFTypeRef)node) == CFDictionaryGetTypeID();
}

int plist_is_array(plist_t node) {
    return node != NULL && CFGetTypeID((CFTypeRef)node) == CFArrayGetTypeID();
}

int plist_is_string(plist_t node) {
    return node != NULL && CFGetTypeID((CFTypeRef)node) == CFStringGetTypeID();
}

int plist_is_data(plist_t node) {
    return node != NULL && CFGetTypeID((CFTypeRef)node) == CFDataGetTypeID();
}

int plist_is_bool(plist_t node) {
    return node != NULL && CFGetTypeID((CFTypeRef)node) == CFBooleanGetTypeID();
}

int plist_is_uint(plist_t node) {
    return node != NULL &&
           CFGetTypeID((CFTypeRef)node) == CFNumberGetTypeID() &&
           !CFNumberIsFloatType((CFNumberRef)node);
}

int plist_is_real(plist_t node) {
    return node != NULL &&
           CFGetTypeID((CFTypeRef)node) == CFNumberGetTypeID() &&
           CFNumberIsFloatType((CFNumberRef)node);
}

plist_t plist_new_dict(void) {
    return (plist_t)CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
}

plist_t plist_new_array(void) {
    return (plist_t)CFArrayCreateMutable(
        kCFAllocatorDefault, 0,
        &kCFTypeArrayCallBacks);
}

plist_t plist_new_string(const char *val) {
    if (!val) val = "";
    CFStringRef s = CFStringCreateWithCString(kCFAllocatorDefault, val, kCFStringEncodingUTF8);
    if (!s) {
        s = CFStringCreateWithCString(kCFAllocatorDefault, val, kCFStringEncodingISOLatin1);
    }
    return (plist_t)s;
}

plist_t plist_new_bool(uint8_t val) {
    CFBooleanRef b = val ? kCFBooleanTrue : kCFBooleanFalse;
    CFRetain(b);
    return (plist_t)b;
}

plist_t plist_new_uint(uint64_t val) {
    if (val <= (uint64_t)INT64_MAX) {
        int64_t s64 = (int64_t)val;
        return (plist_t)CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt64Type, &s64);
    }
    /* For uint64 > INT64_MAX, create 128-bit positive CFNumber so bplist00 writes 0x14 unsigned */
    cf_sint128_t s128;
    s128.high = 0;
    s128.low = val;
    CFNumberRef num = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt128Type_Compat, &s128);
    if (num) return (plist_t)num;
    int64_t fallback = (int64_t)val;
    return (plist_t)CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt64Type, &fallback);
}

plist_t plist_new_real(double val) {
    return (plist_t)CFNumberCreate(kCFAllocatorDefault, kCFNumberFloat64Type, &val);
}

plist_t plist_new_data(const char *val, uint64_t length) {
    return (plist_t)CFDataCreate(kCFAllocatorDefault, (const UInt8 *)(val ? val : ""), (CFIndex)length);
}

void plist_free(plist_t plist) {
    if (plist) {
        CFRelease((CFTypeRef)plist);
    }
}

void plist_mem_free(void *ptr) {
    if (ptr) {
        free(ptr);
    }
}

plist_t plist_dict_get_item(plist_t node, const char *key) {
    if (!plist_is_dict(node) || !key) return NULL;
    CFStringRef cfKey = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    if (!cfKey) return NULL;
    const void *val = CFDictionaryGetValue((CFDictionaryRef)node, cfKey);
    CFRelease(cfKey);
    return (plist_t)val;
}

void plist_dict_set_item(plist_t node, const char *key, plist_t item) {
    if (!plist_is_dict(node) || !key) {
        if (item) CFRelease((CFTypeRef)item);
        return;
    }
    CFStringRef cfKey = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    if (!cfKey) {
        if (item) CFRelease((CFTypeRef)item);
        return;
    }
    if (item) {
        CFDictionarySetValue((CFMutableDictionaryRef)node, cfKey, (CFTypeRef)item);
        /* libplist transfers ownership of item into the dictionary */
        CFRelease((CFTypeRef)item);
    } else {
        CFDictionaryRemoveValue((CFMutableDictionaryRef)node, cfKey);
    }
    CFRelease(cfKey);
}

uint32_t plist_array_get_size(plist_t node) {
    if (!plist_is_array(node)) return 0;
    return (uint32_t)CFArrayGetCount((CFArrayRef)node);
}

plist_t plist_array_get_item(plist_t node, uint32_t n) {
    if (!plist_is_array(node)) return NULL;
    CFIndex cnt = CFArrayGetCount((CFArrayRef)node);
    if ((CFIndex)n >= cnt) return NULL;
    return (plist_t)CFArrayGetValueAtIndex((CFArrayRef)node, (CFIndex)n);
}

void plist_array_append_item(plist_t node, plist_t item) {
    if (!plist_is_array(node) || !item) {
        if (item) CFRelease((CFTypeRef)item);
        return;
    }
    CFArrayAppendValue((CFMutableArrayRef)node, (CFTypeRef)item);
    /* libplist transfers ownership of item into the array */
    CFRelease((CFTypeRef)item);
}

void plist_get_string_val(plist_t node, char **val) {
    if (!val) return;
    *val = NULL;
    if (!plist_is_string(node)) return;
    CFStringRef s = (CFStringRef)node;
    CFIndex len = CFStringGetLength(s);
    CFIndex maxSize = CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
    char *buf = (char *)malloc((size_t)maxSize);
    if (!buf) return;
    if (!CFStringGetCString(s, buf, maxSize, kCFStringEncodingUTF8)) {
        free(buf);
        return;
    }
    *val = buf;
}

void plist_get_bool_val(plist_t node, uint8_t *val) {
    if (!val) return;
    *val = 0;
    if (plist_is_bool(node)) {
        *val = CFBooleanGetValue((CFBooleanRef)node) ? 1 : 0;
    } else if (plist_is_uint(node)) {
        int64_t tmp = 0;
        CFNumberGetValue((CFNumberRef)node, kCFNumberSInt64Type, &tmp);
        *val = tmp ? 1 : 0;
    }
}

void plist_get_uint_val(plist_t node, uint64_t *val) {
    if (!val) return;
    *val = 0;
    if (!node) return;
    if (CFGetTypeID((CFTypeRef)node) == CFNumberGetTypeID()) {
        CFNumberRef num = (CFNumberRef)node;
        cf_sint128_t s128 = {0, 0};
        if (CFNumberGetValue(num, kCFNumberSInt128Type_Compat, &s128)) {
            *val = s128.low;
            return;
        }
        int64_t s64 = 0;
        CFNumberGetValue(num, kCFNumberSInt64Type, &s64);
        *val = (uint64_t)s64;
    } else if (plist_is_bool(node)) {
        *val = CFBooleanGetValue((CFBooleanRef)node) ? 1ULL : 0ULL;
    }
}

void plist_get_real_val(plist_t node, double *val) {
    if (!val) return;
    *val = 0.0;
    if (!node) return;
    if (CFGetTypeID((CFTypeRef)node) == CFNumberGetTypeID()) {
        CFNumberGetValue((CFNumberRef)node, kCFNumberFloat64Type, val);
    }
}

void plist_get_data_val(plist_t node, char **val, uint64_t *length) {
    if (val) *val = NULL;
    if (length) *length = 0;
    if (!plist_is_data(node) || !val || !length) return;
    CFDataRef d = (CFDataRef)node;
    CFIndex len = CFDataGetLength(d);
    char *buf = (char *)malloc((size_t)(len > 0 ? len : 1));
    if (!buf) return;
    if (len > 0) {
        memcpy(buf, CFDataGetBytePtr(d), (size_t)len);
    }
    *val = buf;
    *length = (uint64_t)len;
}

const char *plist_get_data_ptr(plist_t node, uint64_t *length) {
    if (length) *length = 0;
    if (!plist_is_data(node)) return NULL;
    CFDataRef d = (CFDataRef)node;
    if (length) *length = (uint64_t)CFDataGetLength(d);
    return (const char *)CFDataGetBytePtr(d);
}

void plist_from_bin(const char *plist_bin, uint32_t length, plist_t *plist) {
    if (!plist) return;
    *plist = NULL;
    if (!plist_bin || length == 0) return;
    CFDataRef data = CFDataCreateWithBytesNoCopy(
        kCFAllocatorDefault, (const UInt8 *)plist_bin, (CFIndex)length, kCFAllocatorNull);
    if (!data) return;
    CFPropertyListRef parsed = CFPropertyListCreateWithData(
        kCFAllocatorDefault, data, kCFPropertyListMutableContainersAndLeaves, NULL, NULL);
    CFRelease(data);
    *plist = (plist_t)parsed;
}

static void serialize_plist(plist_t plist, CFPropertyListFormat fmt, char **out, uint32_t *length, int nul_term) {
    if (out) *out = NULL;
    if (length) *length = 0;
    if (!plist || !out || !length) return;
    CFDataRef data = CFPropertyListCreateData(kCFAllocatorDefault, (CFPropertyListRef)plist, fmt, 0, NULL);
    if (!data) return;
    CFIndex len = CFDataGetLength(data);
    char *buf = (char *)malloc((size_t)len + (nul_term ? 1 : 0));
    if (!buf) {
        CFRelease(data);
        return;
    }
    if (len > 0) {
        memcpy(buf, CFDataGetBytePtr(data), (size_t)len);
    }
    if (nul_term) {
        buf[len] = '\0';
    }
    CFRelease(data);
    *out = buf;
    *length = (uint32_t)len;
}

void plist_to_bin(plist_t plist, char **plist_bin, uint32_t *length) {
    serialize_plist(plist, kCFPropertyListBinaryFormat_v1_0, plist_bin, length, 0);
}

void plist_to_xml(plist_t plist, char **plist_xml, uint32_t *length) {
    serialize_plist(plist, kCFPropertyListXMLFormat_v1_0, plist_xml, length, 1);
}
