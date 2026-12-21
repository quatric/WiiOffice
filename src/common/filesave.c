#include <stdio.h>
#include "filesave.h"

int file_save(const char *path, const void *data, long n)
{
    char tmp[300], bak[300];
    if (n < 0 || snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return 0;
    snprintf(bak, sizeof bak, "%s.bak", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    int ok = !n || fwrite(data, 1, n, f) == (size_t)n;
    if (fclose(f)) ok = 0;
    if (ok) {
        ok = rename(tmp, path) == 0;
        if (!ok) { /* FAT does not rename over a file */
            remove(bak);
            if (rename(path, bak) == 0) {
                ok = rename(tmp, path) == 0;
                if (ok)
                    remove(bak);
                else
                    rename(bak, path);
            }
        }
    }
    if (!ok) remove(tmp);
    return ok;
}
