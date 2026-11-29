#include "DualScreenHUD.h"

#include "fast/Fast3dWindow.h"
#include "libultraship/bridge/consolevariablebridge.h"
#include "ship/Context.h"
#include "soh/cvar_prefixes.h"
#include "soh/frame_interpolation.h"

#include "global.h"

#include <cstdlib>
#include <cstring>
#include <memory>

namespace {

constexpr uint32_t kHudWidth = 320;
constexpr uint32_t kHudHeight = 240;

int32_t sHudFramebufferId = -1;
bool sHudPassActive = false;
bool sHudPassPaused = false;
float sSavedAspectRatio = 4.0f / 3.0f;

std::shared_ptr<Fast::Interpreter> GetInterpreter() {
    auto context = Ship::Context::GetRawInstance();
    if (context == nullptr) {
        return nullptr;
    }

    auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(context->GetWindow());
    return window == nullptr ? nullptr : window->GetInterpreterWeak().lock();
}

} // namespace

void DualScreenHUD_InitFramebuffer(void) {
    if (sHudFramebufferId >= 0) {
        return;
    }

    auto interpreter = GetInterpreter();
    if (interpreter != nullptr) {
        // Fixed 320x240 4:3 HUD framebuffer (resize=false, forceFixedAspect=true)
        // so it never scales to the stacked window dimensions.
        sHudFramebufferId = interpreter->CreateFrameBuffer(kHudWidth, kHudHeight, kHudWidth, kHudHeight, false, true);
        interpreter->SetSecondaryFrameBuffer(DualScreenHUD_IsActive() ? sHudFramebufferId : -1);
    }
}

bool DualScreenHUD_BeginHudPass(void) {
    if (sHudPassActive) {
        return true;
    }
    if (!DualScreenHUD_IsActive() || gPlayState == nullptr) {
        auto interpreter = GetInterpreter();
        if (interpreter != nullptr) {
            interpreter->SetSecondaryFrameBuffer(-1);
        }
        return false;
    }

    DualScreenHUD_InitFramebuffer();
    auto interpreter = GetInterpreter();
    if (interpreter == nullptr || sHudFramebufferId < 0) {
        return false;
    }
    interpreter->SetSecondaryFrameBuffer(sHudFramebufferId);

    sSavedAspectRatio = interpreter->mCurDimensions.aspect_ratio;
    interpreter->mCurDimensions.aspect_ratio = static_cast<float>(kHudWidth) / static_cast<float>(kHudHeight);

    GraphicsContext* gfxCtx = gPlayState->state.gfxCtx;
    OPEN_DISPS(gfxCtx);
    gsSPSetFB(OVERLAY_DISP++, sHudFramebufferId);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCycleType(OVERLAY_DISP++, G_CYC_FILL);
    gDPSetRenderMode(OVERLAY_DISP++, G_RM_NOOP, G_RM_NOOP2);
    gDPSetFillColor(OVERLAY_DISP++, 0);
    gDPSetScissor(OVERLAY_DISP++, G_SC_NON_INTERLACE, 0, 0, kHudWidth, kHudHeight);
    gDPFillRectangle(OVERLAY_DISP++, 0, 0, kHudWidth - 1, kHudHeight - 1);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCycleType(OVERLAY_DISP++, G_CYC_1CYCLE);
    CLOSE_DISPS(gfxCtx);

    sHudPassActive = true;
    sHudPassPaused = false;
    return true;
}

bool DualScreenHUD_PauseHudPass(void) {
    if (!sHudPassActive || sHudPassPaused || gPlayState == nullptr) {
        return false;
    }

    GraphicsContext* gfxCtx = gPlayState->state.gfxCtx;
    OPEN_DISPS(gfxCtx);
    gsSPResetFB(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);

    auto interpreter = GetInterpreter();
    if (interpreter != nullptr) {
        interpreter->mCurDimensions.aspect_ratio = sSavedAspectRatio;
    }
    sHudPassPaused = true;
    return true;
}

bool DualScreenHUD_ResumeHudPass(void) {
    if (!sHudPassActive || !sHudPassPaused || gPlayState == nullptr || sHudFramebufferId < 0) {
        return false;
    }

    auto interpreter = GetInterpreter();
    if (interpreter == nullptr) {
        return false;
    }
    interpreter->mCurDimensions.aspect_ratio = static_cast<float>(kHudWidth) / static_cast<float>(kHudHeight);

    GraphicsContext* gfxCtx = gPlayState->state.gfxCtx;
    OPEN_DISPS(gfxCtx);
    gsSPSetFB(OVERLAY_DISP++, sHudFramebufferId);
    CLOSE_DISPS(gfxCtx);

    sHudPassPaused = false;
    return true;
}

void DualScreenHUD_EndHudPass(void) {
    if (!sHudPassActive) {
        return;
    }

    if (!sHudPassPaused && gPlayState != nullptr) {
        GraphicsContext* gfxCtx = gPlayState->state.gfxCtx;
        OPEN_DISPS(gfxCtx);
        gsSPResetFB(OVERLAY_DISP++);
        CLOSE_DISPS(gfxCtx);
    }

    auto interpreter = GetInterpreter();
    if (interpreter != nullptr) {
        interpreter->mCurDimensions.aspect_ratio = sSavedAspectRatio;
    }
    sHudPassActive = false;
    sHudPassPaused = false;
}

bool DualScreenHUD_HasStackedPanels(void) {
    const char* panels = std::getenv("SDL_BANANA_PANELS");
    return panels != nullptr && std::strcmp(panels, "stack") == 0;
}

bool DualScreenHUD_IsActive(void) {
    return DualScreenHUD_HasStackedPanels() && CVarGetInteger(CVAR_ENHANCEMENT("DualScreenHUD"), 1) != 0;
}

int32_t DualScreenHUD_GetFramebufferId(void) {
    return sHudFramebufferId;
}

void DualScreenHUD_PresentFrame(void) {
    // Presentation on BananaOS Method B is handled by libultraship's stacked
    // viewport/compositor before SDL_GL_SwapWindow().
}
