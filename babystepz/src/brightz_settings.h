#ifndef BRIGHTZ_SETTINGS_H
#define BRIGHTZ_SETTINGS_H

#define BZS_CHECK 1

typedef struct BrightzSetting {
    int size;
    int kind;
    int value;
    int enabled;
    const char *key;
    const char *label;
    const char *help;
} BrightzSetting;

#define BZS_TEXTURED_IRISES "textured_irises"

typedef int (__cdecl *BrightzGetSetting_t)(int index, BrightzSetting *out);
#define BRIGHTZ_GET_SETTING "Brightz_GetSetting"

typedef int (__cdecl *BrightzSetSetting_t)(const char *key, int value, char *why, int cap);
#define BRIGHTZ_SET_SETTING "Brightz_SetSetting"

#endif
