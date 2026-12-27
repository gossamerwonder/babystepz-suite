#pragma once

struct EmbeddedFile {
	const char          *name;
	const unsigned char *data;
	unsigned             size;
};

bool embedded_split(const char *fileName, char *stem, unsigned stemCap, char *type, unsigned typeCap);

bool embedded_get(void *module, const char *fileName, EmbeddedFile *out);

bool embedded_make_dir(const char *dir, char *why, unsigned cap);

bool embedded_materialize(const char *path, const EmbeddedFile *f, bool *wrote, char *why, unsigned cap);
