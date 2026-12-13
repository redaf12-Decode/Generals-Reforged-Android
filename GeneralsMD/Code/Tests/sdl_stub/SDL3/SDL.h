/* Minimal SDL3 declarations for host tests of backend-neutral code. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int SDL_SetHint(const char *name, const char *value);
const char *SDL_GetHint(const char *name);
int SDL_SetError(const char *fmt, ...);
typedef unsigned long long SDL_Uint64;
typedef unsigned long long Uint64;
SDL_Uint64 SDL_GetPerformanceCounter(void);
SDL_Uint64 SDL_GetPerformanceFrequency(void);
Uint64 SDL_GetTicksNS(void);
char *SDL_GetPrefPath(const char *org, const char *app);
void SDL_free(void *mem);
#ifdef __cplusplus
}
#endif
