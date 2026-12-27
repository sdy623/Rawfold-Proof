/* SPDX-License-Identifier: GPL-3.0-only
   C client for the shared library. Nothing is extracted to a disk path. */
#include "rawfold.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int inspect(const uint8_t *data,size_t size) {
    rf_result *preview=NULL,*files=NULL;
    rf_error error;
    rf_file file;
    if (rf_version()!=RF_ABI_VERSION) return 2;
    if (rf_preview(data,size,&preview,&error)!=RF_OK) {
        fprintf(stderr,"%s\n",error.message);
        return 1;
    }
    int ok=rf_count(preview)==1 && rf_get(preview,0,&file)==RF_OK &&
        file.role==RF_PREVIEW && file.size<size && memcmp(file.data,data,file.size)==0;
    if (ok) printf("%s preview: %zu bytes\n",
                   rf_preview_media(preview)==RF_HEIC?"HEIC":"JPEG", file.size);
    rf_release(preview);
    if (!ok) return 1;
    /* Recovery is for an explicit user action, not the directory scan. */
    if (rf_restore(data,size,&files,&error)!=RF_OK) {
        fprintf(stderr,"%s\n",error.message);
        return 1;
    }
    for (size_t i=0;i<rf_count(files);++i) {
        if (rf_get(files,i,&file)!=RF_OK) { ok=0; break; }
        printf("role %u: %zu bytes\n",(unsigned)file.role,file.size);
    }
    rf_release(files);
    return ok?0:1;
}

int main(int argc,char **argv) {
    if (argc!=2) { fputs("usage: restore_check ARCHIVE\n",stderr); return 2; }
    FILE *src=fopen(argv[1],"rb");
    if (!src) return 2;
    if (fseek(src,0,SEEK_END)) { fclose(src); return 2; }
    long n=ftell(src);
    if (n<=0 || n>(long)RF_MAX_FILE || fseek(src,0,SEEK_SET)) { fclose(src); return 2; }
    uint8_t *data=(uint8_t *)malloc((size_t)n);
    int read_ok=data && fread(data,1,(size_t)n,src)==(size_t)n;
    fclose(src);
    int status=read_ok ? inspect(data,(size_t)n) : 2;
    free(data);
    return status;
}
