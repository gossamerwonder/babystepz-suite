#pragma once

#define CT_COLORS     12
#define CT_MAX_CATS   8
#define CT_CAT_LEN    48

extern const char *const CT_COLOR_NAME[CT_COLORS];

struct ClothesTags {
	unsigned char nColors;
	unsigned char color[CT_COLORS];
	unsigned char nCats;
	char          cat[CT_MAX_CATS][CT_CAT_LEN];
	int           badColors;
	char          firstBad[32];
	int           catsLeftOut;
};

int closettags_color(const char *word, unsigned len);

void closettags_parse(const char *text, unsigned len, ClothesTags *out);

bool closettags_read(const char *path, ClothesTags *out, char *why, unsigned cap);

bool closettags_has_cat(const ClothesTags &t, const char *cat);
int  closettags_color_at(const ClothesTags &t, int color);
