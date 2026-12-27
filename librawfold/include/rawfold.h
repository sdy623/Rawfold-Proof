/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef RAWFOLD_H
#define RAWFOLD_H
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(RAWFOLD_BUILD)
# define RF_API __declspec(dllexport)
#elif defined(_WIN32)
# define RF_API __declspec(dllimport)
#elif defined(__GNUC__)
# define RF_API __attribute__((visibility("default")))
#else
# define RF_API
#endif

#ifdef __cplusplus
extern "C" {
#endif
#define RF_ABI_VERSION 1
#define RF_MAX_FILE (96u * 1024u * 1024u)
#define RF_MAX_XMP (16u * 1024u * 1024u)
enum rf_status { RF_OK=0, RF_ARGUMENT=1, RF_REJECTED=2, RF_MEMORY=3, RF_INTERNAL=4 };
enum rf_profile { RF_STANDARD=0, RF_HIGH=1 };
enum rf_role { RF_RAW=0, RF_XMP_STEM=1, RF_XMP_FULL=2, RF_ARCHIVE=3, RF_PREVIEW=4 };
enum rf_media { RF_JPEG=1, RF_HEIC=2 };

/* Windows FILETIME ticks, then the subset of attributes masked by 0x2023.
   Zero stamp on output means there was no recorded file information. */
typedef struct rf_stamp {
    uint64_t created, modified, accessed;
    uint32_t attributes;
} rf_stamp;

typedef struct rf_file {
    const char *name;       /* NUL-terminated UTF-8 leaf; output is metadata, NEVER a path */
    const uint8_t *data;
    size_t size;
    rf_stamp stamp;
    uint32_t role;
} rf_file;

typedef struct rf_result rf_result;
typedef struct rf_error { char message[256]; } rf_error;

RF_API uint32_t rf_version(void);
/* Calls are synchronous. Inputs borrowed for this call only. Pass a fresh
   out pointer. Success transfers one handle; failure sets *out to NULL.
   error may be NULL. No file is opened, renamed or removed by this API. */
RF_API int rf_archive(const rf_file *files, size_t count, uint32_t profile,
                      rf_result **out, rf_error *error);
RF_API int rf_restore(const uint8_t *archive, size_t size, rf_result **out, rf_error *error);
RF_API int rf_preview(const uint8_t *archive, size_t size, rf_result **out, rf_error *error);
/* The following accessors borrow the handle. File data and name remain
   valid until rf_release. The media describes the visible archive prefix. */
RF_API size_t rf_count(const rf_result *result);
RF_API uint32_t rf_preview_media(const rf_result *result);
RF_API int rf_get(const rf_result *result, size_t index, rf_file *file);
RF_API void rf_release(rf_result *result);
#ifdef __cplusplus
}
#endif
#endif
