/* Minimal SDL3 declarations for host tests of backend-neutral code. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int SDL_SetHint(const char *name, const char *value);
const char *SDL_GetHint(const char *name);
int SDL_SetError(const char *fmt, ...);
#ifdef __cplusplus
}
#endif
