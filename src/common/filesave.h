#pragma once
/* Writes n bytes to <path>.tmp, then puts it in place of path, so a failed save leaves the old file as it was.
 * Returns 1 on success. */
int file_save(const char *path, const void *data, long n);
