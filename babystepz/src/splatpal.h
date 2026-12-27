#pragma once

#define SPAL_BYTES 1024
#define SPAL_FIRST 10
#define SPAL_LAST  245

int  spal_nearest(const unsigned char *pal, int b, int g, int r);
int  spal_match(const unsigned char *on, const unsigned char *from, int index);
#define SPAL_LIGHT 15
#define SPAL_DARK  75
int  spal_tone(const unsigned char *on, const unsigned char *from, int index, int step);
void spal_tone_of(int step, int *b, int *g, int *r);
bool spal_same(const unsigned char *a, const unsigned char *b);

enum { SPAL_DIR_NONE = 0, SPAL_DIR_USING_BABYPIC, SPAL_DIR_NAMED, SPAL_DIR_BAD };
int  spal_lnz_directive(const char *text, char *name, unsigned cap);
int  spal_assignment(const unsigned char *b, unsigned len, char *name, unsigned cap);
int  spal_toy_trailer(const unsigned char *b, unsigned len, char *name, unsigned cap);
bool spal_resource_table(const unsigned char *bmp, unsigned size, unsigned char *table);
bool spal_file_table(const unsigned char *head, unsigned got, unsigned size, const unsigned char *stock, unsigned char *table);

enum { SPAL_GAME = 0, SPAL_BABYPIC, SPAL_NAMED, SPAL_OWN };
int  spal_baby(const char *gameDir, const char *name, const char *const *lnz, int nLnz, const unsigned char *stock, unsigned char *table, char *said, unsigned cap);
int  spal_toy(const char *gameDir, const char *toyFile, const unsigned char *stock, unsigned char *table, char *said, unsigned cap);
