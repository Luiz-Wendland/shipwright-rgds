#ifndef DUAL_SCREEN_HUD_H
#define DUAL_SCREEN_HUD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void DualScreenHUD_InitFramebuffer(void);
bool DualScreenHUD_BeginHudPass(void);
bool DualScreenHUD_PauseHudPass(void);
bool DualScreenHUD_ResumeHudPass(void);
void DualScreenHUD_EndHudPass(void);
void DualScreenHUD_PresentFrame(void);
bool DualScreenHUD_HasStackedPanels(void);
bool DualScreenHUD_IsActive(void);
int32_t DualScreenHUD_GetFramebufferId(void);

#ifdef __cplusplus
}
#endif

#endif
