/* SPDX-License-Identifier: GPL-3.0-only
   Header-only, C99/C++. No dependency on the compressor. */
#ifndef RAWFOLD_PROBE_H
#define RAWFOLD_PROBE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define RF_TAIL_BYTES 124u
enum rf_hint { RF_NO_HINT=0, RF_CR2C=1, RF_RARC1=2, RF_RARC2=3 };

/* Pass the last min(file size, 124) bytes, or the whole buffer.
   A marker is only a hint for read-only handling, never validation.
   RF_NO_HINT is NOT permission to rewrite or truncate a file. */
static inline enum rf_hint rf_probe_tail(const uint8_t *tail, size_t size) {
    static const uint8_t old[8] = {'C','R','2','C',13,10,26,10};
    if (!tail || size < 120) return RF_NO_HINT;
    const uint8_t *p = tail + (size - 40);
    if (!memcmp(p,"RARC",4) && p[5]==13 && p[6]==10 && p[7]==26) {
        if (p[4]==1) return RF_RARC1;
        if (p[4]==2) return RF_RARC2;
    }
    if (size>=RF_TAIL_BYTES && !memcmp(tail+(size-RF_TAIL_BYTES),old,8)) return RF_CR2C;
    return RF_NO_HINT;
}
#endif
