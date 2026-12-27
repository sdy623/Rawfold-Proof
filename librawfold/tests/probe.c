/* SPDX-License-Identifier: GPL-3.0-only */
#include "rawfold_probe.h"
#include <stdio.h>
#define CHECK(expr) do {if (!(expr)) {fprintf(stderr,"failed line %d\n",__LINE__);return 1;}} while(0)

int main(void) {
    uint8_t b[130]={0};
    static const uint8_t rarc[]={'R','A','R','C',1,13,10,26};
    static const uint8_t old[]={'C','R','2','C',13,10,26,10};
    CHECK(rf_probe_tail(NULL,124)==RF_NO_HINT);
    CHECK(rf_probe_tail(b,sizeof b)==RF_NO_HINT);
    memcpy(b+6,old,8);
    CHECK(rf_probe_tail(b,130)==RF_CR2C);
    CHECK(rf_probe_tail(b+6,124)==RF_CR2C);
    CHECK(rf_probe_tail(b+7,123)==RF_NO_HINT);
    b[6]=0;
    memcpy(b+90,rarc,8);
    CHECK(rf_probe_tail(b,130)==RF_RARC1);
    b[94]=2;
    CHECK(rf_probe_tail(b+6,124)==RF_RARC2);
    for (size_t n=0;n<120;++n) CHECK(rf_probe_tail(b+130-n,n)==RF_NO_HINT);
    CHECK(rf_probe_tail(b,129)==RF_NO_HINT);
    b[94]=3;
    CHECK(rf_probe_tail(b,130)==RF_NO_HINT);
    b[94]=2; b[97]=0;
    CHECK(rf_probe_tail(b,130)==RF_NO_HINT);
    puts("PASS: tail probe, legacy, RARC1/2, short and shifted inputs");
    return 0;
}
