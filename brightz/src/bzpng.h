#ifndef BZPNG_H
#define BZPNG_H

int bzpng_write(const char *path, const unsigned *pix,
                const unsigned char *alpha, int w, int h);

#endif
