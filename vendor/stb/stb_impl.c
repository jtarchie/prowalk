// The one translation unit that compiles stb_image_write, static so it can't clash with the copy inside raylib.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include "png_write.h"

int png_write(const char *path, int w, int h, const void *rgba, int stride) {
    return stbi_write_png(path, w, h, 4, rgba, stride);
}
