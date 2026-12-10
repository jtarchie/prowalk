// Writes an RGBA PNG; returns nonzero on success.
#ifndef PROWALK_PNG_WRITE_H
#define PROWALK_PNG_WRITE_H
int png_write(const char *path, int w, int h, const void *rgba, int stride);
#endif
