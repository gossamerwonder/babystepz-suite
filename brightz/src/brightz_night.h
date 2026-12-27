#ifndef BRIGHTZ_NIGHT_H
#define BRIGHTZ_NIGHT_H

typedef int (__cdecl *BrightzSetNight_t)(int percent, int scene);
#define BRIGHTZ_SET_NIGHT "Brightz_SetNight"

typedef int (__cdecl *BrightzSetNightTint_t)(int scene, int rest, unsigned tint);
#define BRIGHTZ_SET_NIGHT_TINT "Brightz_SetNightTint"
#define BRIGHTZ_NIGHT_TINT 0x007080BAu

#endif
