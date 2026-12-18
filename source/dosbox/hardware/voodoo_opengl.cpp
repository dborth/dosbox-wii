/*
 *  Copyright (C) 2026  Baptiste Mazin (https://github.com/Etsitpab)
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifdef __WIIU__
#include "drivers/Platform.h"
#include "drivers/wut/WutEmulatorVideo.h"
#include "drivers/wut/WutVideoDriver.h"
#endif

#include "dosbox.h"
#include <climits>
#include <algorithm>
#include "voodoo_compat.h"
#include "voodoo_emu.h"
#include "voodoo_opengl.h"
#include "voodoo_interface.h"
#include "voodoo_def.h"
#include "voodoo_gx2_cache.h"
#include "voodoo_lfbfill.h"
#include "host_zero.h"

#ifdef __WIIU__

#include <gfd.h>
#include <gx2/draw.h>
#include <gx2/shaders.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/utils.h>
#include <gx2/event.h>
#include <gx2/display.h>
#include <gx2/clear.h>
#include <gx2/state.h>
#include <gx2/swap.h>
#include <gx2/context.h>
#include <gx2r/buffer.h>
#include <coreinit/cache.h>
#include <coreinit/time.h>

#include <math.h>

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <malloc.h>

#include "voodoo_uber_gsh.inc"
#include "voodoo_blit_gsh.inc"
#include "voodoo_lfbcs_gsh.inc"

static const GX2Texture *s_boundTex0, *s_boundTex1;
static UINT32 s_boundSm0 = 0, s_boundSm1 = 0;
struct FFKey {
    uint32_t am, fbz, dsc, clip_lr, clip_tb, w, h;
};
static FFKey s_lastFFKey; static bool s_ffValid;

#define LFBQ_RING        512u
#define FRAME_RING       2
#define LFBQ_VERT_FLOATS 36u
#define GX2_DSC_EPS      7.62939453125e-6f
static float           s_lfbQuadVerts[FRAME_RING][LFBQ_RING][LFBQ_VERT_FLOATS]
                       __attribute__((aligned(GX2_VERTEX_BUFFER_ALIGNMENT)));
static unsigned        s_lfbQuadUsed;
static unsigned        s_lfbDrawTag = 1;

#include "gx2_dfillq.h"
static Gx2DFillQ s_dgpuFill;
static float s_dgpuQuad[6][6]
    __attribute__((aligned(GX2_VERTEX_BUFFER_ALIGNMENT)));
static void lfb_direct_sync(void);
static unsigned s_dirfEpoch, s_dirfFoldEpoch;
static struct {
    unsigned pending, x0, y0, x1, y1;
    uint16_t z;
} s_dfillPend;
static bool s_auxMayFlags;
static int s_auxFx0 = INT_MAX, s_auxFy0 = INT_MAX, s_auxFx1 = -1, s_auxFy1 = -1;
static int s_auxDy0 = INT_MAX, s_auxDy1 = -1;
static inline void aux_dirty_rows(int y0, int y1) {
    if (y0 < s_auxDy0) s_auxDy0 = y0;
    if (y1 > s_auxDy1) s_auxDy1 = y1;
}
static bool s_aoDebt;
static void gx2_auxown_pay_debt(void);
static inline void aux_flag_px(int x, int y) {
    if (s_aoDebt) gx2_auxown_pay_debt();
    if (x < s_auxFx0) s_auxFx0 = x;
    if (x + 1 > s_auxFx1) s_auxFx1 = x + 1;
    if (y < s_auxFy0) s_auxFy0 = y;
    if (y + 1 > s_auxFy1) s_auxFy1 = y + 1;
    aux_dirty_rows(y, y + 1);
}
static inline void aux_track_reset(void) {
    s_auxFx0 = s_auxFy0 = INT_MAX; s_auxFx1 = s_auxFy1 = -1;
    s_auxDy0 = INT_MAX; s_auxDy1 = -1;
}
static void gx2_depth_fill_materialize(void);
static struct {
    unsigned pending, x0, y0, x1, y1;
    uint16_t cs16;
} s_cfillPend[3];
static void gx2_colour_fill_materialize(unsigned idx);
static bool s_presentWanted;

static WutEmulatorVideo *gx2_video(void) {
    return static_cast<WutEmulatorVideo *>(platform->getVideo()->getEmulatorVideo());
}

static bool gx2_foreground(void) {
    return static_cast<WutVideoDriver *>(platform->getVideo())->isForeground();
}

typedef struct {
    float x, y, z, w;
    float r, g, b, a;
    float s0, t0, q0, w0;
    float s1, t1, q1, w1;
    float fogblend;
    float lodblend0;
    float lodblend1;
    float fbx, fby;
    float lodbase0;
    float lodbase1;
    float itw;
} GX2VoodooVertex;

#define MAX_VERTICES    (30000 * 3)

#define VERTEX_SIZE     sizeof(GX2VoodooVertex)
#define NUM_ATTRIBS     11

typedef struct {
    unsigned int vertexStart;
    unsigned int vertexCount;
    UINT32 r_fbzColorPath;
    UINT32 r_alphaMode;
    UINT32 r_fogMode;
    UINT32 r_fbzMode;
    UINT32 r_textureMode0;
    UINT32 r_textureMode1;
    UINT32 r_color0;
    UINT32 r_color1;
    UINT32 r_chromaKey;
    UINT32 r_chromaRange;
    UINT32 r_fogColor;
    UINT32 r_zaColor;
    unsigned int texcount;
    UINT32       texbase0;
    UINT32       texbase1;
    UINT32       r_wmask0, r_hmask0;
    UINT32       r_wmask1, r_hmask1;
    int          texSlot0;
    int          texSlot1;
    unsigned int boundTextures;
    UINT32       r_fogGen;
    UINT8        fogtbl[128];
    UINT32       r_clipLR, r_clipTB;
    UINT8        drawBufIdx;
    INT32        r_lodmin0, r_lodmax0, r_lodbias0;
    UINT32       r_lodmask0;
    INT32        r_lodmin1, r_lodmax1, r_lodbias1;
    UINT32       r_lodmask1;
    int          texMipBase0, texMipCnt0;
    int          texMipBase1, texMipCnt1;
    uint64_t     texPalHash0, texPalHash1;
    int          texPalKind0, texPalKind1;
    UINT32       texDS0, texDS1;
    UINT8        lfbQuad;
    UINT8        lfbTag;
    UINT16       lfbSlot;
    UINT8        lfbFrame;
    int16_t      lfbX0, lfbY0, lfbX1, lfbY1;
} VoodooBatch;

#define FBZ_UBO_BITS 0x003309FAu
static bool gx2_ubo_equal(const VoodooBatch *a, const VoodooBatch *b) {
    return a->r_fbzColorPath == b->r_fbzColorPath &&
           a->r_alphaMode    == b->r_alphaMode &&
           a->r_fogMode      == b->r_fogMode &&
           a->r_textureMode0 == b->r_textureMode0 &&
           a->r_textureMode1 == b->r_textureMode1 &&
           a->r_color0       == b->r_color0 &&
           a->r_color1       == b->r_color1 &&
           a->r_chromaKey    == b->r_chromaKey &&
           a->r_chromaRange  == b->r_chromaRange &&
           a->r_fogColor     == b->r_fogColor &&
           a->r_zaColor      == b->r_zaColor &&
           a->r_fogGen       == b->r_fogGen &&
           a->boundTextures  == b->boundTextures &&
           a->r_lodmin0      == b->r_lodmin0 &&
           a->r_lodmax0      == b->r_lodmax0 &&
           a->r_lodbias0     == b->r_lodbias0 &&
           a->r_lodmask0     == b->r_lodmask0 &&
           a->r_lodmin1      == b->r_lodmin1 &&
           a->r_lodmax1      == b->r_lodmax1 &&
           a->r_lodbias1     == b->r_lodbias1 &&
           a->r_lodmask1     == b->r_lodmask1 &&
           a->texMipBase0    == b->texMipBase0 &&
           a->texMipCnt0     == b->texMipCnt0 &&
           a->texMipBase1    == b->texMipBase1 &&
           a->texMipCnt1     == b->texMipCnt1 &&
           ((a->r_fbzMode ^ b->r_fbzMode) & FBZ_UBO_BITS) == 0;
}

#define MAX_TEXTURES    512
#define TEX_MAX_DIM     256

#define TEX_BUF_PITCH   256
#define TEX_BUF_SIZE    (TEX_BUF_PITCH * TEX_MAX_DIM * 4)
#define TEX_BUF_ALIGN   256

typedef struct {
    bool         valid;
    UINT32       texbase;
    UINT32       format;
    UINT32       wmask;
    UINT32       hmask;
    uint64_t     palHash;
    int          palKind;
    int          tmu;
    UINT32       dirtySeq;
    UINT32       lodmask;
    unsigned int mipBase;
    unsigned int mipCount;
    UINT32       mipOffs[9];
    GX2Texture   texture;
    void        *imageData;
    void        *mipData;
    unsigned int mipBufSize;
    unsigned int width;
    unsigned int height;
    unsigned int lastUsed;
    const rgb_t *lookup;
} VoodooTexture;

#define MAX_BATCHES     2048
#define UBO_SLOT_SIZE   (GX2_UNIFORM_BLOCK_ALIGNMENT * 3)
#define UBO_MODE_OFF    0
#define UBO_DRAW_OFF    (GX2_UNIFORM_BLOCK_ALIGNMENT * 2)
#define UBO_SLOT_COUNT  (MAX_BATCHES * 3)
#define UBO_ALLOC_SLOTS UBO_SLOT_COUNT

static struct {
    bool initialized;

    GX2VertexShader *vertexShader;
    GX2PixelShader  *pixelShader;
    GX2FetchShader   fetchShader;
    void            *fetchShaderProgram;

    GX2VoodooVertex *vertexBuf;
    GX2VoodooVertex *vertexAlloc;
    unsigned int     frameSlot;
    uint64_t         ringFence[FRAME_RING];
    uint32_t         pendingCopy;
    unsigned int     vertexCount;

    uint32_t         modeBlockSize;
    uint32_t         modeBlockLocation;
    uint32_t         drawBlockSize;
    uint32_t         drawBlockLocation;

    uint8_t         *uboPool;
    uint8_t         *uboAlloc;

    VoodooBatch      batches[MAX_BATCHES];
    unsigned int     batchCount;

    unsigned int     frameFlushes;

    VoodooTexture    textures[MAX_TEXTURES];
    GX2Sampler       samplerPoint;
    uint32_t         tex0Location;
    uint32_t         tex1Location;
    uint64_t         palHash[MAX_TMU];
    uint64_t         palaHash[MAX_TMU];
    uint64_t         nccHash[MAX_TMU][2];
    unsigned int     texUseCounter;
    unsigned int     texSafeMark;
    unsigned int     texPrevSwapMark;

    GX2Texture       fallbackTex;
    void            *fallbackTexData;
    GX2Texture       fillTex;
    void            *fillTexData;

    GX2ColorBuffer   sceneCbuf[3];
    void            *sceneImg[3];
    GX2Texture       sceneTex[3];
    GX2DepthBuffer   sceneDepth;
    void            *sceneDepthData;
    unsigned int     sceneW, sceneH;
    bool             sceneReady;

    GX2VertexShader *blitVS;
    GX2PixelShader  *blitPS;
    GX2FetchShader   blitFetch;
    void            *blitFetchProgram;
    GX2Sampler       samplerBlit;
    uint32_t         blitTexLoc;

    GX2PixelShader  *lfbcsPS;
    uint32_t         lfbcsTexLoc;
    uint32_t         lfbcsMaskLoc;

    GX2ContextState *contextState;

    unsigned int     width;
    unsigned int     height;

    voodoo_state    *vstate;
    uint16_t        *lfbDepth;
    unsigned int     lfbDepthW, lfbDepthH;
    uint8_t         *lfbDepthMask;
    GX2Texture       auxTex;
    void            *auxTexData;
    unsigned int     auxTexPitch;
    unsigned int     auxTexW, auxTexH;
    uint32_t         auxLocation;
    GX2Sampler       samplerAux;
    bool             auxActive;
    bool             auxTexDirty;
    GX2ColorBuffer   auxOwnCbuf[2];
    GX2Texture       auxOwnTex[2];
    void            *auxOwnData[2];
    uint8_t         *auxOwnReset;
    unsigned int     auxOwnIdx;
    unsigned int     auxOwnW, auxOwnH;
    size_t           auxOwnPitch;
    unsigned int     auxOwnGW, auxOwnGH;
    unsigned int     auxOwnRstY0, auxOwnRstY1;
    float            auxOwnTM[2], auxOwnTA[2];
    uint32_t         auxOwnLocation;
    GX2Sampler       samplerAuxOwn;
    bool             auxOwnDirty;
    bool             depthPendingGPU;
    int              lfbDirtyX0[3], lfbDirtyY0[3],
                     lfbDirtyX1[3], lfbDirtyY1[3];
    const void      *lfbSyncedImg[8];
    unsigned int     lfbSyncedN;
    struct {
        uint8_t     *pmask;
        uint8_t     *dmask;
        uint8_t     *cmask;
        bool         pending;
        int          dbx0, dby0, dbx1, dby1;
        unsigned     npix;
        unsigned     cpix;
        uint16_t    *cs;
        GX2Texture   csTex;
        int          csPitch;
        uint8_t     *csMask;
        GX2Texture   csMaskTex;
        int          csMaskPitch;
    }                lfbShad[3];
    unsigned int     lfbBackW, lfbBackH;
    uint8_t          lfbDest;

    unsigned int     swapCount;
} gx2;

static void gx2_lfb_flush(void);

static void gx2_lfb_sync(GX2ColorBuffer *cbuf);
static void gx2_lfb_composite(GX2ColorBuffer *cbuf, unsigned int idx,
                              const uint16_t *cs,
                              int csPitch,
                              const uint8_t *mask,
                              const uint8_t *skip, uint8_t *acc,
                              unsigned ry0, unsigned ry1,
                              unsigned rxb0, unsigned rxb1);
static void gx2_lfb_mark(unsigned int idx, int x, int y);
static GX2ColorBuffer *gx2_lfb_cbuf(unsigned int idx);
static bool gx2_lfb_back_ensure(unsigned int w, unsigned int h);
static void gx2_lfb_seed_gaps_depth(void);
static inline void lfbshad_dmark(unsigned int idx, int x, int y);
static void gx2_lfb_commit_back(void);
static void gx2_lfb_commit_pre(void);
static void gx2_lfb_restore_back(void);
static void gx2_depth_readback(void);
static void gx2_lfb_ensure_depth(unsigned int w, unsigned int h);
static bool gx2_auxown_ensure(unsigned int cw, unsigned int ch);
static inline void gx2_auxown_reset_px(int x, int y);
static void gx2_auxown_reset_rect(unsigned x0, unsigned y0,
                                  unsigned x1, unsigned y1);
static void gx2_auxown_swap(void);
static bool gx2_scene_ensure(unsigned int w, unsigned int h);
static GX2ColorBuffer *gx2_scene_cbuf(unsigned int idx);
static unsigned int gx2_draw_buf_idx(UINT32 fbzm);

static GX2VertexShader* loadVertexShader(uint32_t index, const void *file) {
    uint32_t headerSize = GFDGetVertexShaderHeaderSize(index, file);
    uint32_t programSize = GFDGetVertexShaderProgramSize(index, file);
    if (!headerSize || !programSize) return NULL;

    GX2VertexShader *shader = (GX2VertexShader*)memalign(0x40, headerSize);
    if (!shader) return NULL;

    shader->gx2rBuffer.flags = GX2R_RESOURCE_BIND_SHADER_PROGRAM |
                               GX2R_RESOURCE_USAGE_CPU_READ |
                               GX2R_RESOURCE_USAGE_CPU_WRITE |
                               GX2R_RESOURCE_USAGE_GPU_READ;
    shader->gx2rBuffer.elemSize = programSize;
    shader->gx2rBuffer.elemCount = 1;
    shader->gx2rBuffer.buffer = NULL;
    if (!GX2RCreateBuffer(&shader->gx2rBuffer)) {
        free(shader);
        return NULL;
    }

    void *program = GX2RLockBufferEx(&shader->gx2rBuffer, (GX2RResourceFlags)0);
    if (!GFDGetVertexShader(shader, program, index, file)) {
        GX2RUnlockBufferEx(&shader->gx2rBuffer,
            (GX2RResourceFlags)(GX2R_RESOURCE_DISABLE_CPU_INVALIDATE |
                                GX2R_RESOURCE_DISABLE_GPU_INVALIDATE));
        GX2RDestroyBufferEx(&shader->gx2rBuffer, (GX2RResourceFlags)0);
        free(shader);
        return NULL;
    }

    GX2RUnlockBufferEx(&shader->gx2rBuffer, (GX2RResourceFlags)0);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, shader->program, shader->size);
    return shader;
}

static GX2PixelShader* loadPixelShader(uint32_t index, const void *file) {
    uint32_t headerSize = GFDGetPixelShaderHeaderSize(index, file);
    uint32_t programSize = GFDGetPixelShaderProgramSize(index, file);
    if (!headerSize || !programSize) return NULL;

    GX2PixelShader *shader = (GX2PixelShader*)memalign(0x40, headerSize);
    if (!shader) return NULL;

    shader->gx2rBuffer.flags = GX2R_RESOURCE_BIND_SHADER_PROGRAM |
                               GX2R_RESOURCE_USAGE_CPU_READ |
                               GX2R_RESOURCE_USAGE_CPU_WRITE |
                               GX2R_RESOURCE_USAGE_GPU_READ;
    shader->gx2rBuffer.elemSize = programSize;
    shader->gx2rBuffer.elemCount = 1;
    shader->gx2rBuffer.buffer = NULL;
    if (!GX2RCreateBuffer(&shader->gx2rBuffer)) {
        free(shader);
        return NULL;
    }

    void *program = GX2RLockBufferEx(&shader->gx2rBuffer, (GX2RResourceFlags)0);
    if (!GFDGetPixelShader(shader, program, index, file)) {
        GX2RUnlockBufferEx(&shader->gx2rBuffer,
            (GX2RResourceFlags)(GX2R_RESOURCE_DISABLE_CPU_INVALIDATE |
                                GX2R_RESOURCE_DISABLE_GPU_INVALIDATE));
        GX2RDestroyBufferEx(&shader->gx2rBuffer, (GX2RResourceFlags)0);
        free(shader);
        return NULL;
    }

    if ((shader->regs.sq_pgm_resources_ps & 0xFFu) < 12)
        shader->regs.sq_pgm_resources_ps =
            (shader->regs.sq_pgm_resources_ps & ~0xFFu) | 12u;

    GX2RUnlockBufferEx(&shader->gx2rBuffer, (GX2RResourceFlags)0);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, shader->program, shader->size);
    return shader;
}

static inline void gx2_drain_before_free(const void *old) {
    if (old && gx2_foreground()) GX2DrawDone();
}

static bool gx2_scene_ensure(unsigned int w, unsigned int h) {
    if (gx2.sceneReady && gx2.sceneW == w && gx2.sceneH == h)
        return true;
    dfq_on_scene_resize(&s_dgpuFill);

    gx2_drain_before_free(gx2.sceneImg[0] ? gx2.sceneImg[0] : gx2.sceneDepthData);
    for (unsigned int i = 0; i < 3; i++) {
        free(gx2.sceneImg[i]);  gx2.sceneImg[i] = NULL;
    }
    free(gx2.sceneDepthData);  gx2.sceneDepthData = NULL;
    gx2.sceneReady = false;
    gx2.sceneW = w; gx2.sceneH = h;

    for (unsigned int i = 0; i < 3; i++) {
        GX2ColorBuffer *cb = &gx2.sceneCbuf[i];
        memset(cb, 0, sizeof(GX2ColorBuffer));
        cb->surface.dim       = GX2_SURFACE_DIM_TEXTURE_2D;
        cb->surface.width     = w;
        cb->surface.height    = h;
        cb->surface.depth     = 1;
        cb->surface.mipLevels = 1;
        cb->surface.format    = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
        cb->surface.aa        = GX2_AA_MODE1X;
        cb->surface.use       = GX2_SURFACE_USE_COLOR_BUFFER |
                                GX2_SURFACE_USE_TEXTURE;
        cb->surface.tileMode  = GX2_TILE_MODE_LINEAR_ALIGNED;
        cb->viewNumSlices     = 1;
        GX2CalcSurfaceSizeAndAlignment(&cb->surface);

        gx2.sceneImg[i] = memalign(cb->surface.alignment,
                                 cb->surface.imageSize);
        if (!gx2.sceneImg[i]) goto fail;
        host_zero(gx2.sceneImg[i], cb->surface.imageSize);
        cb->surface.image = gx2.sceneImg[i];
        GX2InitColorBufferRegs(cb);

        GX2Texture *tx = &gx2.sceneTex[i];
        memset(tx, 0, sizeof(GX2Texture));
        tx->surface = cb->surface;
        tx->surface.use = GX2_SURFACE_USE_TEXTURE;
        tx->viewNumMips   = 1;
        tx->viewNumSlices = 1;
        tx->compMap = GX2_COMP_MAP(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                   GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
        GX2InitTextureRegs(tx);

        GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_COLOR_BUFFER |
                                          GX2_INVALIDATE_MODE_CPU |
                                          GX2_INVALIDATE_MODE_TEXTURE),
                      gx2.sceneImg[i], cb->surface.imageSize);
        if (gx2.lfbShad[i].cmask && gx2.lfbBackW) {
            memset(gx2.lfbShad[i].cmask, 0,
                   (size_t)gx2.lfbBackH * (gx2.lfbBackW / 8 + 1));
            gx2.lfbShad[i].cpix = 0;
        }
    }

    memset(&gx2.sceneDepth, 0, sizeof(GX2DepthBuffer));
    gx2.sceneDepth.surface.dim       = GX2_SURFACE_DIM_TEXTURE_2D;
    gx2.sceneDepth.surface.width     = w;
    gx2.sceneDepth.surface.height    = h;
    gx2.sceneDepth.surface.depth     = 1;
    gx2.sceneDepth.surface.mipLevels = 1;
    gx2.sceneDepth.surface.format    = GX2_SURFACE_FORMAT_FLOAT_D24_S8;
    gx2.sceneDepth.surface.aa        = GX2_AA_MODE1X;
    gx2.sceneDepth.surface.use       = GX2_SURFACE_USE_DEPTH_BUFFER;
    gx2.sceneDepth.surface.tileMode  = GX2_TILE_MODE_DEFAULT;
    gx2.sceneDepth.viewNumSlices     = 1;
    GX2CalcSurfaceSizeAndAlignment(&gx2.sceneDepth.surface);

    gx2.sceneDepthData = memalign(gx2.sceneDepth.surface.alignment,
                                  gx2.sceneDepth.surface.imageSize);
    if (!gx2.sceneDepthData) goto fail;
    host_zero(gx2.sceneDepthData, gx2.sceneDepth.surface.imageSize);
    gx2.sceneDepth.surface.image = gx2.sceneDepthData;
    GX2InitDepthBufferRegs(&gx2.sceneDepth);
    DCFlushRange(gx2.sceneDepthData, gx2.sceneDepth.surface.imageSize);
    if (gx2.contextState && gx2_foreground()) {
        GX2SetContextState(gx2.contextState);
        GX2SetDepthBuffer(&gx2.sceneDepth);
        GX2SetScissor(0, 0, w, h);
        GX2ClearBuffersEx(&gx2.sceneCbuf[0], &gx2.sceneDepth,
                          0.0f, 0.0f, 0.0f, 0.0f,
                          0.0f, 0, GX2_CLEAR_FLAGS_BOTH);
        GX2DrawDone();
    }
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                      GX2_INVALIDATE_MODE_DEPTH_BUFFER),
                  gx2.sceneDepthData, gx2.sceneDepth.surface.imageSize);


    gx2.sceneReady = true;
    return true;

fail:
    for (unsigned int i = 0; i < 3; i++) {
        free(gx2.sceneImg[i]);  gx2.sceneImg[i] = NULL;
    }
    free(gx2.sceneDepthData);  gx2.sceneDepthData = NULL;
    return false;
}

static GX2ColorBuffer *gx2_scene_cbuf(unsigned int idx) {
    if (!gx2.sceneReady || idx >= 3) return NULL;
    return &gx2.sceneCbuf[idx];
}

static unsigned int gx2_draw_buf_idx(UINT32 fbzm) {
    const unsigned int d = FBZMODE_DRAW_BUFFER(fbzm);
    if (!gx2.vstate) return (d == 0) ? 0 : 1;
    const unsigned int i = (d == 0) ? gx2.vstate->fbi.frontbuf
                                    : gx2.vstate->fbi.backbuf;
    return (i < 3) ? i : 1;
}

static unsigned int gx2_front_buf_idx(void) {
    if (!gx2.vstate) return 0;
    const unsigned int i = gx2.vstate->fbi.frontbuf;
    return (i < 3) ? i : 0;
}

static const float s_blitQuad[6][6]
    __attribute__((aligned(GX2_VERTEX_BUFFER_ALIGNMENT))) = {
    { -1.0f,  1.0f, 0.0f, 1.0f, 0.0f, 0.0f },
    {  1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f },
    {  1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 0.0f },
    { -1.0f,  1.0f, 0.0f, 1.0f, 0.0f, 0.0f },
    { -1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f },
    {  1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f },
};

static GX2ContextState s_blitCtx
    __attribute__((aligned(GX2_CONTEXT_STATE_ALIGNMENT)));

static void gx2_scene_draw(GX2ColorBuffer *target, const VideoRect &rect, void *) {
    const float tw = (float)target->surface.width;
    const float th = (float)target->surface.height;
    const unsigned int sx0 = (unsigned int)std::max(0.0f, std::min(rect.x, tw));
    const unsigned int sy0 = (unsigned int)std::max(0.0f, std::min(rect.y, th));
    const unsigned int sx1 = (unsigned int)std::max(0.0f, std::min(rect.x + rect.w, tw));
    const unsigned int sy1 = (unsigned int)std::max(0.0f, std::min(rect.y + rect.h, th));

    GX2SetContextState(&s_blitCtx);
    GX2SetFetchShader(&gx2.blitFetch);
    GX2SetVertexShader(gx2.blitVS);
    GX2SetPixelShader(gx2.blitPS);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetColorBuffer(target, GX2_RENDER_TARGET_0);
    GX2SetViewport(rect.x, rect.y, rect.w, rect.h, 0.0f, 1.0f);
    GX2SetScissor(sx0, sy0, sx1 - sx0, sy1 - sy0);
    {
        const unsigned int fi = gx2_front_buf_idx();
        GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_TEXTURE |
                                          GX2_INVALIDATE_MODE_COLOR_BUFFER),
                      gx2.sceneImg[fi],
                      gx2.sceneTex[fi].surface.imageSize);
        GX2SetPixelTexture(&gx2.sceneTex[fi], gx2.blitTexLoc);
    }
    GX2SetPixelSampler(&gx2.samplerBlit, gx2.blitTexLoc);
    GX2SetDepthOnlyControl(GX2_DISABLE, GX2_DISABLE, GX2_COMPARE_FUNC_ALWAYS);
    GX2SetDepthStencilControl(GX2_DISABLE, GX2_DISABLE,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_DISABLE, GX2_DISABLE,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP);
    GX2SetStencilMask(0xff, 0xff, 0x00, 0xff, 0xff, 0x00);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, GX2_DISABLE, GX2_DISABLE);
    GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xFF, GX2_DISABLE, GX2_ENABLE);
    GX2SetBlendControl(GX2_RENDER_TARGET_0,
                       GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                       GX2_BLEND_COMBINE_MODE_ADD,
                       GX2_DISABLE,
                       GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                       GX2_BLEND_COMBINE_MODE_ADD);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
                  (void*)s_blitQuad, sizeof(s_blitQuad));
    GX2SetAttribBuffer(0, sizeof(s_blitQuad), sizeof(s_blitQuad[0]),
                       (void*)s_blitQuad);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
}

static void gx2_present(void) {
    if (!gx2.sceneReady) return;
    s_presentWanted = true;
    if (!gx2_video()->presentDrawnFrame(gx2.sceneW, gx2.sceneH, gx2_scene_draw, NULL))
        return;
    uint32_t sc = 0, fc = 0; OSTime lf = 0, lv = 0;
    GX2GetSwapStatus(&sc, &fc, &lf, &lv);
    gx2.pendingCopy = sc;
}

enum {
    MB_tc0_zero_other = 0, MB_tc0a_zero_other,
    MB_tc0_sub_clocal, MB_tc0a_sub_clocal,
    MB_tc0_mselect, MB_tc0a_mselect,
    MB_tc0_reverse_blend, MB_tc0a_reverse_blend,
    MB_tc0_add_aclocal, MB_tc0a_add_aclocal,
    MB_tc0_invert_output, MB_tc0a_invert_output,

    MB_tc1_zero_other, MB_tc1a_zero_other,
    MB_tc1_sub_clocal, MB_tc1a_sub_clocal,
    MB_tc1_mselect, MB_tc1a_mselect,
    MB_tc1_reverse_blend, MB_tc1a_reverse_blend,
    MB_tc1_add_aclocal, MB_tc1a_add_aclocal,
    MB_tc1_invert_output, MB_tc1a_invert_output,

    MB_cc_rgbselect, MB_cc_aselect,
    MB_cc_localselect, MB_cc_localselect_override, MB_cca_localselect,
    MB_cc_zero_other, MB_cca_zero_other,
    MB_cc_sub_clocal, MB_cca_sub_clocal,
    MB_cc_mselect, MB_cca_mselect,
    MB_cc_reverse_blend, MB_cca_reverse_blend,
    MB_cc_add_aclocal, MB_cca_add_aclocal,
    MB_cc_invert_output, MB_cca_invert_output,

    MB_alpha_test_enable, MB_alpha_function,
    MB_chromakey_enable,
    MB_fog_enable, MB_fog_constant, MB_fog_add, MB_fog_mult, MB_fog_zalpha,
    MB_texcount,
    MB_tc0_clamp_negw, MB_tc1_clamp_negw,
    MB_fog_dmask, MB_fog_zones,
    MB_aux_enable, MB_aux_func, MB_aux_w, MB_aux_h,
    MB_tc0_lodbias, MB_tc1_lodbias,
    MB_tc0_lodmin, MB_tc0_lodmax, MB_tc1_lodmin, MB_tc1_lodmax,
    MB_tc0_lodmask, MB_tc1_lodmask,
    MB_tc0_persp, MB_tc1_persp,
    MB_tc0_loddith, MB_tc1_loddith,
    MB_tc0_nlvls, MB_tc1_nlvls,
    MB_tc0_lvlmin, MB_tc1_lvlmin,
    MB_depth_src_za,
    MB_dither_en, MB_dither_2x2,
    MB_aux_req_flag,
    MB_mark_pass,
    MB_pad0,
    MB_auxOwnXform, MB_auxOwnXform_1, MB_auxOwnXform_2, MB_auxOwnXform_3,
    MB_dither_yadj,
    MB_depth_wbuf, MB_depth_bias,
    MB_cc_rgbzw_clamp,
    MB_dsc_pw,
    MB_aux_gen,
    MB_FIELD_COUNT
};

#define DB_color0       0
#define DB_color1       4
#define DB_chromaKey    8
#define DB_chromaRange 12
#define DB_alphaRef    16
#define DB_zaColor     17
#define DB_fogColor    20
#define DB_fogtbl_blend 24
#define DB_fogtbl_delta 40
#define DB_FLOAT_COUNT 56

static bool gx2_init_shaders(void) {
    gx2.vertexShader = loadVertexShader(0, voodoo_uber_gsh);
    if (!gx2.vertexShader) {
        LOG_MSG("VOODOO GX2: failed to load vertex shader");
        return false;
    }

    gx2.pixelShader = loadPixelShader(0, voodoo_uber_gsh);
    if (!gx2.pixelShader) {
        LOG_MSG("VOODOO GX2: failed to load pixel shader");
        return false;
    }

    const GX2UniformBlock *mb =
        GX2GetPixelUniformBlock(gx2.pixelShader, "ModeBlock");
    const GX2UniformBlock *db =
        GX2GetPixelUniformBlock(gx2.pixelShader, "DrawBlock");
    if (!mb || !db) {
        LOG_MSG("VOODOO GX2: uniform block lookup failed (ModeBlock=%p DrawBlock=%p)",
                (const void*)mb, (const void*)db);
        return false;
    }

    gx2.modeBlockSize = mb->size;
    gx2.modeBlockLocation = mb->offset;
    gx2.drawBlockSize = db->size;
    gx2.drawBlockLocation = db->offset;

    if (gx2.modeBlockSize < MB_FIELD_COUNT * 4 ||
        gx2.drawBlockSize < DB_FLOAT_COUNT * 4) {
        LOG_MSG("VOODOO GX2: uniform block smaller than expected layout "
                "(Mode %u < %u, Draw %u < %u)",
                (unsigned)gx2.modeBlockSize, (unsigned)(MB_FIELD_COUNT * 4),
                (unsigned)gx2.drawBlockSize, (unsigned)(DB_FLOAT_COUNT * 4));
        return false;
    }

    gx2.tex0Location = 0;
    gx2.tex1Location = 1;
    gx2.auxLocation  = 0xFFFFFFFFu;
    gx2.auxOwnLocation = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < gx2.pixelShader->samplerVarCount; i++) {
        const GX2SamplerVar *sv = &gx2.pixelShader->samplerVars[i];
        if (!sv->name) continue;
        if (strcmp(sv->name, "tex0") == 0) gx2.tex0Location = sv->location;
        else if (strcmp(sv->name, "tex1") == 0) gx2.tex1Location = sv->location;
        else if (strcmp(sv->name, "lfbAux") == 0) gx2.auxLocation = sv->location;
        else if (strcmp(sv->name, "auxOwn") == 0) gx2.auxOwnLocation = sv->location;
    }

    GX2InitSampler(&gx2.samplerPoint, GX2_TEX_CLAMP_MODE_WRAP,
                   GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSampler(&gx2.samplerAux, GX2_TEX_CLAMP_MODE_CLAMP,
                   GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSampler(&gx2.samplerAuxOwn, GX2_TEX_CLAMP_MODE_CLAMP,
                   GX2_TEX_XY_FILTER_MODE_POINT);

    {
        memset(&gx2.fallbackTex, 0, sizeof(GX2Texture));
        gx2.fallbackTex.surface.dim    = GX2_SURFACE_DIM_TEXTURE_2D;
        gx2.fallbackTex.surface.width  = 4;
        gx2.fallbackTex.surface.height = 4;
        gx2.fallbackTex.surface.depth  = 1;
        gx2.fallbackTex.surface.mipLevels = 1;
        gx2.fallbackTex.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
        gx2.fallbackTex.surface.aa     = GX2_AA_MODE1X;
        gx2.fallbackTex.surface.use    = GX2_SURFACE_USE_TEXTURE;
        gx2.fallbackTex.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
        gx2.fallbackTex.viewNumMips    = 1;
        gx2.fallbackTex.viewNumSlices  = 1;
        gx2.fallbackTex.compMap = GX2_COMP_MAP(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                               GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
        GX2CalcSurfaceSizeAndAlignment(&gx2.fallbackTex.surface);
        gx2.fallbackTexData = memalign(gx2.fallbackTex.surface.alignment,
                                       gx2.fallbackTex.surface.imageSize);
        if (gx2.fallbackTexData) {
            memset(gx2.fallbackTexData, 0xFF,
                   gx2.fallbackTex.surface.imageSize);
            gx2.fallbackTex.surface.image = gx2.fallbackTexData;
            GX2InitTextureRegs(&gx2.fallbackTex);
            GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                              GX2_INVALIDATE_MODE_TEXTURE),
                          gx2.fallbackTexData,
                          gx2.fallbackTex.surface.imageSize);
        }
        gx2.fillTex = gx2.fallbackTex;
        gx2.fillTexData = memalign(gx2.fillTex.surface.alignment,
                                   gx2.fillTex.surface.imageSize);
        if (gx2.fillTexData) {
            memset(gx2.fillTexData, 0, gx2.fillTex.surface.imageSize);
            gx2.fillTex.surface.image = gx2.fillTexData;
            GX2InitTextureRegs(&gx2.fillTex);
        }
    }

    gx2.uboAlloc = (uint8_t *)memalign(GX2_UNIFORM_BLOCK_ALIGNMENT,
                                       (size_t)UBO_ALLOC_SLOTS * UBO_SLOT_SIZE * FRAME_RING);
    if (!gx2.uboAlloc) {
        LOG_MSG("VOODOO GX2: failed to alloc uniform pool (%u bytes)",
                (unsigned)((size_t)UBO_ALLOC_SLOTS * UBO_SLOT_SIZE * FRAME_RING));
        return false;
    }
    memset(gx2.uboAlloc, 0, (size_t)UBO_ALLOC_SLOTS * UBO_SLOT_SIZE * FRAME_RING);
    gx2.uboPool = gx2.uboAlloc;

    GX2AttribStream attribs[NUM_ATTRIBS];
    memset(attribs, 0, sizeof(attribs));

    attribs[0].location = 0;
    attribs[0].buffer = 0;
    attribs[0].offset = offsetof(GX2VoodooVertex, x);
    attribs[0].format = GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32;
    attribs[0].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[0].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                    GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
    attribs[0].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[1].location = 1;
    attribs[1].buffer = 0;
    attribs[1].offset = offsetof(GX2VoodooVertex, r);
    attribs[1].format = GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32;
    attribs[1].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[1].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                    GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
    attribs[1].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[2].location = 2;
    attribs[2].buffer = 0;
    attribs[2].offset = offsetof(GX2VoodooVertex, s0);
    attribs[2].format = GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32;
    attribs[2].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[2].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                    GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
    attribs[2].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[3].location = 3;
    attribs[3].buffer = 0;
    attribs[3].offset = offsetof(GX2VoodooVertex, s1);
    attribs[3].format = GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32;
    attribs[3].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[3].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                    GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
    attribs[3].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[4].location = 4;
    attribs[4].buffer = 0;
    attribs[4].offset = offsetof(GX2VoodooVertex, fogblend);
    attribs[4].format = GX2_ATTRIB_FORMAT_FLOAT_32;
    attribs[4].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[4].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    attribs[4].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[5].location = 5;
    attribs[5].buffer = 0;
    attribs[5].offset = offsetof(GX2VoodooVertex, lodblend0);
    attribs[5].format = GX2_ATTRIB_FORMAT_FLOAT_32;
    attribs[5].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[5].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    attribs[5].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[6].location = 6;
    attribs[6].buffer = 0;
    attribs[6].offset = offsetof(GX2VoodooVertex, lodblend1);
    attribs[6].format = GX2_ATTRIB_FORMAT_FLOAT_32;
    attribs[6].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[6].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    attribs[6].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[7].location = 7;
    attribs[7].buffer = 0;
    attribs[7].offset = offsetof(GX2VoodooVertex, fbx);
    attribs[7].format = GX2_ATTRIB_FORMAT_FLOAT_32_32;
    attribs[7].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[7].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    attribs[7].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[8].location = 8;
    attribs[8].buffer = 0;
    attribs[8].offset = offsetof(GX2VoodooVertex, lodbase0);
    attribs[8].format = GX2_ATTRIB_FORMAT_FLOAT_32;
    attribs[8].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[8].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    attribs[8].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[9].location = 9;
    attribs[9].buffer = 0;
    attribs[9].offset = offsetof(GX2VoodooVertex, lodbase1);
    attribs[9].format = GX2_ATTRIB_FORMAT_FLOAT_32;
    attribs[9].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[9].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    attribs[9].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    attribs[10].location = 10;
    attribs[10].buffer = 0;
    attribs[10].offset = offsetof(GX2VoodooVertex, itw);
    attribs[10].format = GX2_ATTRIB_FORMAT_FLOAT_32;
    attribs[10].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    attribs[10].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    attribs[10].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    uint32_t fetchSize = GX2CalcFetchShaderSizeEx(NUM_ATTRIBS,
        GX2_FETCH_SHADER_TESSELLATION_NONE, GX2_TESSELLATION_MODE_DISCRETE);
    gx2.fetchShaderProgram = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, fetchSize);
    if (!gx2.fetchShaderProgram) return false;

    GX2InitFetchShaderEx(&gx2.fetchShader, (uint8_t*)gx2.fetchShaderProgram,
        NUM_ATTRIBS, attribs, GX2_FETCH_SHADER_TESSELLATION_NONE,
        GX2_TESSELLATION_MODE_DISCRETE);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER,
                  gx2.fetchShaderProgram, fetchSize);

    gx2.blitVS = loadVertexShader(0, voodoo_blit_gsh);
    gx2.blitPS = loadPixelShader(0, voodoo_blit_gsh);
    if (!gx2.blitVS || !gx2.blitPS) {
        LOG_MSG("VOODOO GX2: failed to load blit shaders (vs=%p ps=%p)",
                (const void*)gx2.blitVS, (const void*)gx2.blitPS);
        return false;
    }
    gx2.blitTexLoc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < gx2.blitPS->samplerVarCount; i++) {
        const GX2SamplerVar *sv = &gx2.blitPS->samplerVars[i];
        if (sv->name && strcmp(sv->name, "tex") == 0)
            gx2.blitTexLoc = sv->location;
    }
    if (gx2.blitTexLoc == 0xFFFFFFFFu) {
        LOG_MSG("VOODOO GX2: blit PS has no 'tex' sampler");
        return false;
    }
    GX2InitSampler(&gx2.samplerBlit, GX2_TEX_CLAMP_MODE_CLAMP,
                   GX2_TEX_XY_FILTER_MODE_LINEAR);
    gx2.lfbcsPS = loadPixelShader(0, voodoo_lfbcs_gsh);
    gx2.lfbcsTexLoc = gx2.lfbcsMaskLoc = 0xFFFFFFFFu;
    if (gx2.lfbcsPS) {
        for (uint32_t i = 0; i < gx2.lfbcsPS->samplerVarCount; i++) {
            const GX2SamplerVar *sv = &gx2.lfbcsPS->samplerVars[i];
            if (sv->name && strcmp(sv->name, "csTex") == 0)
                gx2.lfbcsTexLoc = sv->location;
            if (sv->name && strcmp(sv->name, "maskTex") == 0)
                gx2.lfbcsMaskLoc = sv->location;
        }
    }
    if (!gx2.lfbcsPS || gx2.lfbcsTexLoc == 0xFFFFFFFFu ||
        gx2.lfbcsMaskLoc == 0xFFFFFFFFu) {
        LOG_MSG("VOODOO GX2: lfbcs PS/sampler lookup failed (ps=%p)", 
                (const void*)gx2.lfbcsPS);
        return false;
    }

    GX2AttribStream battribs[2];
    memset(battribs, 0, sizeof(battribs));
    battribs[0].location = 0;
    battribs[0].buffer = 0;
    battribs[0].offset = 0;
    battribs[0].format = GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32;
    battribs[0].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    battribs[0].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                    GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
    battribs[0].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;
    battribs[1].location = 1;
    battribs[1].buffer = 0;
    battribs[1].offset = 16;
    battribs[1].format = GX2_ATTRIB_FORMAT_FLOAT_32_32;
    battribs[1].type = GX2_ATTRIB_INDEX_PER_VERTEX;
    battribs[1].mask = GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                    GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    battribs[1].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;

    uint32_t bfetchSize = GX2CalcFetchShaderSizeEx(2,
        GX2_FETCH_SHADER_TESSELLATION_NONE, GX2_TESSELLATION_MODE_DISCRETE);
    gx2.blitFetchProgram = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, bfetchSize);
    if (!gx2.blitFetchProgram) return false;
    GX2InitFetchShaderEx(&gx2.blitFetch, (uint8_t*)gx2.blitFetchProgram,
        2, battribs, GX2_FETCH_SHADER_TESSELLATION_NONE,
        GX2_TESSELLATION_MODE_DISCRETE);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER,
                  gx2.blitFetchProgram, bfetchSize);
    return true;
}


static GX2BlendMode voodoo_src_blend(unsigned int f) {
    switch (f) {
        case 0:  return GX2_BLEND_MODE_ZERO;            /* AZERO */
        case 1:  return GX2_BLEND_MODE_SRC_ALPHA;       /* ASRC_ALPHA */
        case 2:  return GX2_BLEND_MODE_DST_COLOR;       /* A_COLOR */
        case 3:  return GX2_BLEND_MODE_DST_ALPHA;       /* ADST_ALPHA */
        case 4:  return GX2_BLEND_MODE_ONE;             /* AONE */
        case 5:  return GX2_BLEND_MODE_INV_SRC_ALPHA;   /* AOMSRC_ALPHA */
        case 6:  return GX2_BLEND_MODE_INV_DST_COLOR;   /* AOM_COLOR */
        case 7:  return GX2_BLEND_MODE_INV_DST_ALPHA;   /* AOMDST_ALPHA */
        case 15: return GX2_BLEND_MODE_SRC_ALPHA_SAT;   /* ASATURATE */
        default: return GX2_BLEND_MODE_ONE;             /* reserved */
    }
}

static GX2BlendMode voodoo_dst_blend(unsigned int f) {
    switch (f) {
        case 0:  return GX2_BLEND_MODE_ZERO;            /* AZERO */
        case 1:  return GX2_BLEND_MODE_SRC_ALPHA;       /* ASRC_ALPHA */
        case 2:  return GX2_BLEND_MODE_SRC_COLOR;       /* A_COLOR */
        case 3:  return GX2_BLEND_MODE_DST_ALPHA;       /* ADST_ALPHA */
        case 4:  return GX2_BLEND_MODE_ONE;             /* AONE */
        case 5:  return GX2_BLEND_MODE_INV_SRC_ALPHA;   /* AOMSRC_ALPHA */
        case 6:  return GX2_BLEND_MODE_INV_SRC_COLOR;   /* AOM_COLOR */
        case 7:  return GX2_BLEND_MODE_INV_DST_ALPHA;   /* AOMDST_ALPHA */
        case 15: return GX2_BLEND_MODE_SRC_COLOR;
        default: return GX2_BLEND_MODE_ZERO;            /* reserved */
    }
}

static inline int32_t ubo_int(int32_t v) {
    return (int32_t)__builtin_bswap32((uint32_t)v);
}
static inline float ubo_float(float v) {
    union { float f; uint32_t u; } x;
    x.f = v;
    x.u = __builtin_bswap32(x.u);
    return x.f;
}

static void put_rgba(float *dst, UINT32 reg) {
    dst[0] = ubo_float((float)((reg >> 16) & 0xFF) * (1.0f / 255.0f));  /* r */
    dst[1] = ubo_float((float)((reg >>  8) & 0xFF) * (1.0f / 255.0f));
    dst[2] = ubo_float((float)((reg      ) & 0xFF) * (1.0f / 255.0f));  /* b */
    dst[3] = ubo_float((float)((reg >> 24) & 0xFF) * (1.0f / 255.0f));  /* a */
}

static void gx2_write_batch_uniforms(const VoodooBatch *b, unsigned int slot) {
    uint8_t *base = gx2.uboPool + (size_t)slot * UBO_SLOT_SIZE;
    int32_t *m = (int32_t *)(base + UBO_MODE_OFF);
    float   *d = (float *)(base + UBO_DRAW_OFF);

    UINT32 fbzcp = b->r_fbzColorPath;
    UINT32 am    = b->r_alphaMode;
    UINT32 fm    = b->r_fogMode;
    UINT32 fbzm  = b->r_fbzMode;
    UINT32 tm0   = b->r_textureMode0;
    UINT32 tm1   = b->r_textureMode1;

    m[MB_tc0_zero_other]     = ubo_int(TEXMODE_TC_ZERO_OTHER(tm0));
    m[MB_tc0a_zero_other]    = ubo_int(TEXMODE_TCA_ZERO_OTHER(tm0));
    m[MB_tc0_sub_clocal]     = ubo_int(TEXMODE_TC_SUB_CLOCAL(tm0));
    m[MB_tc0a_sub_clocal]    = ubo_int(TEXMODE_TCA_SUB_CLOCAL(tm0));
    m[MB_tc0_mselect]        = ubo_int(TEXMODE_TC_MSELECT(tm0));
    m[MB_tc0a_mselect]       = ubo_int(TEXMODE_TCA_MSELECT(tm0));
    m[MB_tc0_reverse_blend]  = ubo_int(TEXMODE_TC_REVERSE_BLEND(tm0));
    m[MB_tc0a_reverse_blend] = ubo_int(TEXMODE_TCA_REVERSE_BLEND(tm0));
    m[MB_tc0_add_aclocal]    = ubo_int(TEXMODE_TC_ADD_ACLOCAL(tm0));
    m[MB_tc0a_add_aclocal]   = ubo_int(TEXMODE_TCA_ADD_ACLOCAL(tm0));
    m[MB_tc0_invert_output]  = ubo_int(TEXMODE_TC_INVERT_OUTPUT(tm0));
    m[MB_tc0a_invert_output] = ubo_int(TEXMODE_TCA_INVERT_OUTPUT(tm0));

    m[MB_tc1_zero_other]     = ubo_int(TEXMODE_TC_ZERO_OTHER(tm1));
    m[MB_tc1a_zero_other]    = ubo_int(TEXMODE_TCA_ZERO_OTHER(tm1));
    m[MB_tc1_sub_clocal]     = ubo_int(TEXMODE_TC_SUB_CLOCAL(tm1));
    m[MB_tc1a_sub_clocal]    = ubo_int(TEXMODE_TCA_SUB_CLOCAL(tm1));
    m[MB_tc1_mselect]        = ubo_int(TEXMODE_TC_MSELECT(tm1));
    m[MB_tc1a_mselect]       = ubo_int(TEXMODE_TCA_MSELECT(tm1));
    m[MB_tc1_reverse_blend]  = ubo_int(TEXMODE_TC_REVERSE_BLEND(tm1));
    m[MB_tc1a_reverse_blend] = ubo_int(TEXMODE_TCA_REVERSE_BLEND(tm1));
    m[MB_tc1_add_aclocal]    = ubo_int(TEXMODE_TC_ADD_ACLOCAL(tm1));
    m[MB_tc1a_add_aclocal]   = ubo_int(TEXMODE_TCA_ADD_ACLOCAL(tm1));
    m[MB_tc1_invert_output]  = ubo_int(TEXMODE_TC_INVERT_OUTPUT(tm1));
    m[MB_tc1a_invert_output] = ubo_int(TEXMODE_TCA_INVERT_OUTPUT(tm1));

    m[MB_cc_rgbselect]             = ubo_int(FBZCP_CC_RGBSELECT(fbzcp));
    m[MB_cc_aselect]               = ubo_int(FBZCP_CC_ASELECT(fbzcp));
    m[MB_cc_localselect]           = ubo_int(FBZCP_CC_LOCALSELECT(fbzcp));
    m[MB_cc_localselect_override]  = ubo_int(FBZCP_CC_LOCALSELECT_OVERRIDE(fbzcp));
    m[MB_cca_localselect]          = ubo_int(FBZCP_CCA_LOCALSELECT(fbzcp));
    m[MB_cc_zero_other]            = ubo_int(FBZCP_CC_ZERO_OTHER(fbzcp));
    m[MB_cca_zero_other]           = ubo_int(FBZCP_CCA_ZERO_OTHER(fbzcp));
    m[MB_cc_sub_clocal]            = ubo_int(FBZCP_CC_SUB_CLOCAL(fbzcp));
    m[MB_cca_sub_clocal]           = ubo_int(FBZCP_CCA_SUB_CLOCAL(fbzcp));
    m[MB_cc_mselect]               = ubo_int(FBZCP_CC_MSELECT(fbzcp));
    m[MB_cca_mselect]              = ubo_int(FBZCP_CCA_MSELECT(fbzcp));
    m[MB_cc_reverse_blend]         = ubo_int(FBZCP_CC_REVERSE_BLEND(fbzcp));
    m[MB_cca_reverse_blend]        = ubo_int(FBZCP_CCA_REVERSE_BLEND(fbzcp));
    m[MB_cc_add_aclocal]           = ubo_int(FBZCP_CC_ADD_ACLOCAL(fbzcp));
    m[MB_cca_add_aclocal]          = ubo_int(FBZCP_CCA_ADD_ACLOCAL(fbzcp));
    m[MB_cc_invert_output]         = ubo_int(FBZCP_CC_INVERT_OUTPUT(fbzcp));
    m[MB_cca_invert_output]        = ubo_int(FBZCP_CCA_INVERT_OUTPUT(fbzcp));

    m[MB_alpha_test_enable] = ubo_int(ALPHAMODE_ALPHATEST(am));
    m[MB_alpha_function]    = ubo_int(ALPHAMODE_ALPHAFUNCTION(am));
    m[MB_chromakey_enable]  = ubo_int(FBZMODE_ENABLE_CHROMAKEY(fbzm));

    m[MB_fog_enable]   = ubo_int(FOGMODE_ENABLE_FOG(fm));
    m[MB_fog_constant] = ubo_int(FOGMODE_FOG_CONSTANT(fm));
    m[MB_fog_add]      = ubo_int(FOGMODE_FOG_ADD(fm));
    m[MB_fog_mult]     = ubo_int(FOGMODE_FOG_MULT(fm));
    m[MB_fog_zalpha]   = ubo_int(FOGMODE_FOG_ZALPHA(fm));
    m[MB_fog_dmask]    = ubo_int(gx2.vstate ? (int)gx2.vstate->fbi.fogdelta_mask : 0xff);
    m[MB_fog_zones]    = ubo_int(FOGMODE_FOG_ZONES(fm));

    m[MB_texcount] = ubo_int((int)b->boundTextures);

    m[MB_tc0_clamp_negw] = ubo_int(TEXMODE_CLAMP_NEG_W(tm0));
    m[MB_tc1_clamp_negw] = ubo_int(TEXMODE_CLAMP_NEG_W(tm1));

    m[MB_aux_enable] = ubo_int((gx2.auxActive &&
                                FBZMODE_ENABLE_DEPTHBUF(fbzm)) ? 1 : 0);
    m[MB_aux_func]   = ubo_int((int)FBZMODE_DEPTH_FUNCTION(fbzm));
    m[MB_aux_w]      = ubo_int((int)(gx2.auxTexW ? gx2.auxTexW : 1));
    m[MB_aux_h]      = ubo_int((int)(gx2.auxTexH ? gx2.auxTexH : 1));

    m[MB_tc0_lodbias] = ubo_int(b->r_lodbias0);
    m[MB_tc1_lodbias] = ubo_int(b->r_lodbias1);
    m[MB_tc0_lodmin]  = ubo_int(b->r_lodmin0);
    m[MB_tc0_lodmax]  = ubo_int(b->r_lodmax0);
    m[MB_tc1_lodmin]  = ubo_int(b->r_lodmin1);
    m[MB_tc1_lodmax]  = ubo_int(b->r_lodmax1);
    m[MB_tc0_lodmask] = ubo_int((int)b->r_lodmask0);
    m[MB_tc1_lodmask] = ubo_int((int)b->r_lodmask1);
    m[MB_tc0_persp]   = ubo_int(TEXMODE_ENABLE_PERSPECTIVE(tm0));
    m[MB_tc1_persp]   = ubo_int(TEXMODE_ENABLE_PERSPECTIVE(tm1));
    m[MB_tc0_loddith] = ubo_int(TEXMODE_ENABLE_LOD_DITHER(tm0));
    m[MB_tc1_loddith] = ubo_int(TEXMODE_ENABLE_LOD_DITHER(tm1));
    m[MB_tc0_nlvls]   = ubo_int(b->texMipCnt0);
    m[MB_tc1_nlvls]   = ubo_int(b->texMipCnt1);
    m[MB_tc0_lvlmin]  = ubo_int(b->texMipBase0);
    m[MB_tc1_lvlmin]  = ubo_int(b->texMipBase1);
    m[MB_depth_src_za] = ubo_int(FBZMODE_DEPTH_SOURCE_COMPARE(fbzm));
    m[MB_dither_en]    = ubo_int(FBZMODE_ENABLE_DITHERING(fbzm));
    m[MB_dither_2x2]   = ubo_int(FBZMODE_DITHER_TYPE(fbzm));
    m[MB_aux_req_flag] = ubo_int(0);
    m[MB_mark_pass]    = ubo_int(0);
    m[MB_dsc_pw]       = ubo_int(0);
    m[MB_aux_gen]      = ubo_int(0);
    m[MB_auxOwnXform  ] = ubo_float(gx2.auxOwnTM[0]);
    m[MB_auxOwnXform_1] = ubo_float(gx2.auxOwnTM[1]);
    m[MB_auxOwnXform_2] = ubo_float(gx2.auxOwnTA[0]);
    m[MB_auxOwnXform_3] = ubo_float(gx2.auxOwnTA[1]);
    m[MB_dither_yadj]   = ubo_int(FBZMODE_Y_ORIGIN(fbzm)
                                  ? (int32_t)gx2.vstate->fbi.yorigin
                                  : -1);
    m[MB_depth_wbuf]    = ubo_int(
        FBZMODE_WBUFFER_SELECT(fbzm) &&
        !FBZMODE_DEPTH_FLOAT_SELECT(fbzm) &&
        !FBZMODE_DEPTH_SOURCE_COMPARE(fbzm));
    m[MB_depth_bias]    = ubo_int(FBZMODE_ENABLE_DEPTH_BIAS(fbzm));
    m[MB_cc_rgbzw_clamp] = ubo_int(FBZCP_RGBZW_CLAMP(fbzcp));

    put_rgba(&d[DB_color0],      b->r_color0);
    put_rgba(&d[DB_color1],      b->r_color1);
    put_rgba(&d[DB_chromaKey],   b->r_chromaKey);
    put_rgba(&d[DB_chromaRange], b->r_chromaRange);
    put_rgba(&d[DB_fogColor],    b->r_fogColor);
    d[DB_alphaRef] = ubo_float((float)ALPHAMODE_ALPHAREF(am) * (1.0f / 255.0f));
    d[DB_zaColor]  = ubo_float((float)(b->r_zaColor & 0xFFFF) * (1.0f / 65535.0f));

    {
        int32_t *di = (int32_t *)d;
        for (int i = 0; i < 16; i++) {
            const UINT8 *fb = b->fogtbl + i * 4;
            const UINT8 *fd = b->fogtbl + 64 + i * 4;
            di[DB_fogtbl_blend + i] = ubo_int((int32_t)(
                fb[0] | (fb[1] << 8) | (fb[2] << 16) | ((UINT32)fb[3] << 24)));
            di[DB_fogtbl_delta + i] = ubo_int((int32_t)(
                fd[0] | (fd[1] << 8) | (fd[2] << 16) | ((UINT32)fd[3] << 24)));
        }
    }

    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                      GX2_INVALIDATE_MODE_UNIFORM_BLOCK),
                  base, UBO_SLOT_SIZE);
}

bool voodoo_ogl_init(voodoo_state *v) {
    unsigned int w = v->fbi.width  ? v->fbi.width  : 640;
    unsigned int h = v->fbi.height ? v->fbi.height : 480;
    LOG_MSG("VOODOO GX2: init (%ux%u)", w, h);

    voodoo_lfb_direct_drain_to_ram(v);

    if (gx2.initialized)
        voodoo_ogl_shutdown();
    memset(&gx2, 0, sizeof(gx2));
    s_boundTex0 = s_boundTex1 = NULL;
    s_boundSm0 = s_boundSm1 = 0;

    gx2.vertexAlloc = (GX2VoodooVertex*)memalign(
        GX2_VERTEX_BUFFER_ALIGNMENT, (size_t)MAX_VERTICES * VERTEX_SIZE * FRAME_RING);
    if (!gx2.vertexAlloc) {
        LOG_MSG("VOODOO GX2: failed to alloc vertex buffer (%u bytes)",
                (unsigned)((size_t)MAX_VERTICES * VERTEX_SIZE * FRAME_RING));
        return false;
    }
    host_zero(gx2.vertexAlloc, (size_t)MAX_VERTICES * VERTEX_SIZE * FRAME_RING);
    gx2.frameSlot = 0;
    gx2.vertexBuf = gx2.vertexAlloc;

    gx2.contextState = (GX2ContextState*)memalign(GX2_CONTEXT_STATE_ALIGNMENT,
                                                   sizeof(GX2ContextState));
    if (!gx2.contextState) {
        LOG_MSG("VOODOO GX2: failed to alloc context state");
        free(gx2.vertexAlloc);
        return false;
    }
    GX2SetupContextStateEx(gx2.contextState, TRUE);
    GX2SetupContextStateEx(&s_blitCtx, TRUE);
    s_presentWanted = false;

    for (int i = 0; i < MAX_TEXTURES; i++) {
        gx2.textures[i].imageData = memalign(TEX_BUF_ALIGN, TEX_BUF_SIZE);
        if (!gx2.textures[i].imageData) {
            LOG_MSG("VOODOO GX2: failed to alloc texture slot %d", i);
            for (int j = 0; j < i; j++) free(gx2.textures[j].imageData);
            free(gx2.contextState);
            free(gx2.vertexAlloc);
            return false;
        }
    }

    if (!gx2_init_shaders()) {
        LOG_MSG("VOODOO GX2: failed to init shaders");
        for (int j = 0; j < MAX_TEXTURES; j++) {
            free(gx2.textures[j].imageData);
            gx2.textures[j].imageData = NULL;
        }
        free(gx2.vertexAlloc);
        free(gx2.contextState);
        return false;
    }

    gx2.width = w;
    gx2.height = h;
    gx2.vstate = v;
    for (int i = 0; i < MAX_TMU; i++) {
        v->tmu[i].texDirtySeq = 0;
        memset(v->tmu[i].texPageEpoch, 0,
               sizeof(v->tmu[i].texPageEpoch));
        if (v->tmu[i].ram) {
            gx2.palHash[i]    = gx2_lut_hash(v->tmu[i].palette);
            gx2.palaHash[i]   = gx2_lut_hash(v->tmu[i].palettea);
            gx2.nccHash[i][0] =
                gx2_lut_hash_n((const uint32_t *)v->tmu[i].ncc[0].reg, 12);
            gx2.nccHash[i][1] =
                gx2_lut_hash_n((const uint32_t *)v->tmu[i].ncc[1].reg, 12);
        }
    }
    gx2.texSafeMark = 0;
    gx2.texPrevSwapMark = 0;
    for (int i = 0; i < 3; i++) { gx2.lfbDirtyX0[i] = -1; gx2.lfbShad[i].dbx0 = -1; }
    gx2.lfbSyncedN = 0;
    gx2.depthPendingGPU = false;
    gx2.initialized = true;
    gx2.swapCount = 0;
    gx2.vertexCount = 0;

    return true;
}

void voodoo_ogl_shutdown(void) {
    if (!gx2.initialized) return;

    const bool gpu_alive = gx2_foreground();
    if (gpu_alive) GX2DrawDone();

    if (gx2.vertexShader) {
        if (gpu_alive) GX2RDestroyBufferEx(&gx2.vertexShader->gx2rBuffer,
                                         (GX2RResourceFlags)0);
        free(gx2.vertexShader);
    }
    if (gx2.pixelShader) {
        if (gpu_alive) GX2RDestroyBufferEx(&gx2.pixelShader->gx2rBuffer,
                                         (GX2RResourceFlags)0);
        free(gx2.pixelShader);
    }
    if (gx2.blitVS) {
        if (gpu_alive) GX2RDestroyBufferEx(&gx2.blitVS->gx2rBuffer,
                                         (GX2RResourceFlags)0);
        free(gx2.blitVS);
    }
    if (gx2.blitPS) {
        if (gpu_alive) GX2RDestroyBufferEx(&gx2.blitPS->gx2rBuffer,
                                         (GX2RResourceFlags)0);
        free(gx2.blitPS);
    }
    if (gx2.lfbcsPS) {
        if (gpu_alive) GX2RDestroyBufferEx(&gx2.lfbcsPS->gx2rBuffer,
                                         (GX2RResourceFlags)0);
        free(gx2.lfbcsPS);
    }
    free(gx2.fetchShaderProgram);
    free(gx2.fallbackTexData);
    free(gx2.vertexAlloc);
    for (int i = 0; i < MAX_TEXTURES; i++) {
        free(gx2.textures[i].imageData);
        free(gx2.textures[i].mipData);
    }
    free(gx2.uboAlloc);
    for (int i = 0; i < 3; i++) {
        free(gx2.sceneImg[i]);
        gx2.sceneImg[i] = NULL;
    }
    free(gx2.sceneDepthData);
    free(gx2.blitFetchProgram);
    free(gx2.lfbDepth);
    free(gx2.lfbDepthMask);
    s_dfillPend.pending = 0;
    s_auxMayFlags = false;
    aux_track_reset();
    memset(s_cfillPend, 0, sizeof(s_cfillPend));
    free(gx2.auxTexData);
    free(gx2.auxOwnData[0]);
    free(gx2.auxOwnData[1]);
    free(gx2.auxOwnReset);
    for (int i = 0; i < 3; i++) {
        free(gx2.lfbShad[i].pmask);
        free(gx2.lfbShad[i].dmask);
        free(gx2.lfbShad[i].cmask);
        free(gx2.lfbShad[i].cs);
        free(gx2.lfbShad[i].csMask);
        gx2.lfbShad[i].cs = NULL;
        gx2.lfbShad[i].csMask = NULL;
    }
    free(gx2.contextState);

    memset(&gx2, 0, sizeof(gx2));
}

void voodoo_ogl_set_window(voodoo_state *v) {
    if (!gx2.initialized) return;
    unsigned int w = v->fbi.width;
    unsigned int h = v->fbi.height;
    if (w == gx2.width && h == gx2.height) return;

    gx2.width = w;
    gx2.height = h;
}

static void gx2_expand_texture(const tmu_state *t, const rgb_t *lookup,
                               UINT32 texbase,
                               UINT32 format, unsigned int width,
                               unsigned int height, uint32_t *dst,
                               unsigned int dstPitch) {
    if (!lookup) lookup = t->lookup;
    bool is16 = (format >= 8);
    bool lookup16 = (format >= 10 && format <= 12);

    for (unsigned int y = 0; y < height; y++) {
        uint32_t *row = dst + (size_t)y * dstPitch;
        UINT32 rowbase = texbase + (is16 ? 2 : 1) * y * width;
        for (unsigned int x = 0; x < width; x++) {
            UINT32 c;
            if (!is16) {
                UINT8 texel = t->ram[(rowbase + x) & t->mask];
                c = lookup[texel];
            } else {
                UINT16 texel =
                    *(UINT16 *)&t->ram[(rowbase + 2 * x) & t->mask];
                if (lookup16) {
                    c = lookup[texel];
                } else {
                    c = (lookup[texel & 0xff] & 0xffffff) |
                        ((UINT32)(texel & 0xff00) << 16);
                }
            }
            row[x] = c;
        }
    }
}

static unsigned int gx2_linear_pitch(unsigned int w) {
    GX2Surface s;
    memset(&s, 0, sizeof(s));
    s.dim       = GX2_SURFACE_DIM_TEXTURE_2D;
    s.width     = w;
    s.height    = 1;
    s.depth     = 1;
    s.mipLevels = 1;
    s.format    = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    s.aa        = GX2_AA_MODE1X;
    s.use       = GX2_SURFACE_USE_TEXTURE;
    s.tileMode  = GX2_TILE_MODE_LINEAR_ALIGNED;
    GX2CalcSurfaceSizeAndAlignment(&s);
    return s.pitch;
}

static void gx2_expand_all_mips(VoodooTexture *e, const tmu_state *t) {
    gx2_expand_texture(t, e->lookup, e->texbase, e->format, e->width,
                       e->height,
                       (uint32_t *)e->imageData, e->texture.surface.pitch);
    for (unsigned int k = 1; k < e->mipCount; k++) {
        unsigned int il = e->mipBase + k;
        unsigned int wl = (t->wmask >> il) + 1;
        unsigned int hl = (t->hmask >> il) + 1;
        unsigned int dstPitch = gx2_linear_pitch(wl);
        unsigned int levOff = (k == 1) ? 0
            : e->texture.surface.mipLevelOffset[k - 1];
        unsigned int levEnd = (k + 1 < e->mipCount)
            ? e->texture.surface.mipLevelOffset[k]
            : e->texture.surface.mipmapSize;
        unsigned int maxRows = (levEnd - levOff) / (dstPitch * 4);
        if (hl > maxRows) hl = maxRows;
        uint32_t *dst = (uint32_t *)((uint8_t *)e->mipData + levOff);
        gx2_expand_texture(t, e->lookup, t->lodoffset[il], e->format, wl,
                           hl, dst, dstPitch);
    }
}

static uint64_t gx2_lut_curhash(int tmu, int kind) {
    switch (kind) {
    case GX2_LUT_PALETTE:  return gx2.palHash[tmu];
    case GX2_LUT_PALETTEA: return gx2.palaHash[tmu];
    case GX2_LUT_NCC0:     return gx2.nccHash[tmu][0];
    case GX2_LUT_NCC1:     return gx2.nccHash[tmu][1];
    default:               return 0;
    }
}

static int gx2_lut_livekind(int tmuIdx) {
    const tmu_state *t = &gx2.vstate->tmu[tmuIdx];
    return gx2_lookup_lutkind(t->lookup, t->palette, t->palettea,
                              t->ncc[0].texel, t->ncc[1].texel);
}

static int gx2_find_texslot(int tmuIdx, UINT32 texbase, UINT32 format,
                            UINT32 wmask, UINT32 hmask, int mipBase,
                            int mipCnt, UINT32 lodmask, int palKind,
                            uint64_t palHash, UINT32 genSeq) {
    int any = -1;
    for (int i = 0; i < MAX_TEXTURES; i++) {
        VoodooTexture *e = &gx2.textures[i];
        if (e->valid && e->tmu == tmuIdx &&
            e->texbase == texbase && e->format == format &&
            e->wmask == wmask && e->hmask == hmask &&
            gx2_slot_paldep_ok(e->palKind, e->palHash, palHash) &&
            e->palKind == palKind &&
            e->mipBase == mipBase && e->mipCount == mipCnt &&
            e->lodmask == lodmask) {
            if (e->dirtySeq == genSeq) return i;
            if (any < 0) any = i;
        }
    }
    return any;
}

static bool gx2_tex_stale(const VoodooTexture *e, const tmu_state *t) {
    if (e->dirtySeq == t->texDirtySeq) return false;
    const bool is16 = (e->format >= 8);
    const UINT32 maxPage = t->mask >> 12;
    for (unsigned int k = 0; k < e->mipCount && k < 9; k++) {
        UINT32 base = e->mipOffs[k];
        UINT32 wl = (e->wmask >> k) + 1;
        UINT32 hl = (e->hmask >> k) + 1;
        UINT32 end = base + wl * hl * (is16 ? 2u : 1u);
        if (base > t->mask) continue;
        if (gx2_tex_pagestale(t->texPageEpoch, base, end,
                              e->dirtySeq, maxPage))
            return true;
    }
    return false;
}

static bool s_texPressure = false;

static int gx2_get_texture(tmu_state *t, UINT32 texmode) {
    if (!t->ram || !t->lookup) return -1;

    UINT32 format  = TEXMODE_FORMAT(texmode);

    UINT32 ilod = (UINT32)(t->lodmin >> 8);
    if (ilod > 8) ilod = 8;
    UINT32 ilodMax = (UINT32)(t->lodmax >> 8);
    if (ilodMax > 8) ilodMax = 8;
    if (ilodMax < ilod) ilodMax = ilod;
    UINT32 nlv = ilodMax - ilod + 1;

    UINT32 texbase = t->lodoffset[ilod];
    UINT32 wmask   = t->wmask >> ilod;
    UINT32 hmask   = t->hmask >> ilod;

    unsigned int width  = wmask + 1;
    unsigned int height = hmask + 1;
    if (!width || !height || width > TEX_MAX_DIM || height > TEX_MAX_DIM)
        return -1;

    const int tmuIdx = (t == &gx2.vstate->tmu[0]) ? 0 : 1;
    const int lutKind = gx2_lookup_lutkind(t->lookup, t->palette,
                                           t->palettea, t->ncc[0].texel,
                                           t->ncc[1].texel);
    const uint64_t lutHash = gx2_lut_curhash(tmuIdx, lutKind);
    int freeSlot = -1, lruSlot = -1, lruAny = -1;
    unsigned int lruAge = 0xFFFFFFFFu, lruAnyAge = 0xFFFFFFFFu;
    unsigned int nAvail = 0;
    for (int i = 0; i < MAX_TEXTURES; i++) {
        VoodooTexture *e = &gx2.textures[i];
        if (!e->valid) {
            if (freeSlot < 0) freeSlot = i;
            nAvail++;
            continue;
        }
        if (e->texbase == texbase && e->format == format &&
            e->wmask == wmask && e->hmask == hmask &&
            e->mipBase == ilod && e->mipCount == nlv &&
            e->lodmask == t->lodmask && e->tmu == tmuIdx &&
            e->palKind == lutKind &&
            gx2_slot_paldep_ok(lutKind, e->palHash, lutHash)) {
            if (gx2_tex_stale(e, t)) goto lru_candidate;
            e->lastUsed = ++gx2.texUseCounter;
            return i;
        }
    lru_candidate:
        if (e->lastUsed < lruAnyAge) { lruAnyAge = e->lastUsed; lruAny = i; }
        if (e->lastUsed <= gx2.texSafeMark) nAvail++;
        if (e->lastUsed <= gx2.texSafeMark && e->lastUsed < lruAge) {
            lruAge = e->lastUsed; lruSlot = i;
        }
    }

    if (nAvail <= 1) s_texPressure = true;
    int slot;
    if (freeSlot >= 0)      slot = freeSlot;
    else if (lruSlot >= 0)  slot = lruSlot;
    else {
        if (gx2.batchCount <= 1) {
            if (gx2.frameFlushes || gx2.swapCount) GX2DrawDone();
            gx2.texSafeMark = gx2.texUseCounter;
        } else {
            s_texPressure = true;
        }
        slot = lruAny;
    }
    if (slot < 0) return -1;
    VoodooTexture *e = &gx2.textures[slot];

    memset(&e->texture, 0, sizeof(GX2Texture));
    e->texture.surface.dim       = GX2_SURFACE_DIM_TEXTURE_2D;
    e->texture.surface.width     = width;
    e->texture.surface.height    = height;
    e->texture.surface.depth     = 1;
    e->texture.surface.mipLevels = nlv;
    e->texture.surface.format    = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    e->texture.surface.aa        = GX2_AA_MODE1X;
    e->texture.surface.use       = GX2_SURFACE_USE_TEXTURE;
    e->texture.surface.tileMode  = GX2_TILE_MODE_LINEAR_ALIGNED;
    e->texture.viewNumMips       = nlv;
    e->texture.viewNumSlices     = 1;
    e->texture.compMap = GX2_COMP_MAP(GX2_SQ_SEL_Y, GX2_SQ_SEL_Z,
                                      GX2_SQ_SEL_W, GX2_SQ_SEL_X);

    GX2CalcSurfaceSizeAndAlignment(&e->texture.surface);
    unsigned int pitch = e->texture.surface.pitch;

    e->texture.surface.height    = height;
    e->texture.surface.imageSize = pitch * height * 4;
    e->texture.surface.image     = e->imageData;

    if (nlv > 1) {
        unsigned int mipSpan = e->texture.surface.mipmapSize;
        if (mipSpan > e->mipBufSize) {
            free(e->mipData);
            e->mipData = memalign(e->texture.surface.alignment,
                                  (mipSpan + 255) & ~255u);
            e->mipBufSize = e->mipData ? (mipSpan + 255) & ~255u : 0;
        }
        if (!e->mipData) {
            nlv = 1;
            e->texture.surface.mipLevels = 1;
            e->texture.viewNumMips       = 1;
            e->texture.surface.mipmaps   = NULL;
        } else {
            e->texture.surface.mipmaps = e->mipData;
        }
    } else {
        e->texture.surface.mipmaps = NULL;
    }

    GX2InitTextureRegs(&e->texture);

    e->texture.surface.height    = height;
    const unsigned int imgSize = pitch * height * 4;
    e->texture.surface.imageSize = imgSize;

    e->texbase  = texbase;
    e->format   = format;
    e->width    = width;
    e->height   = height;
    e->mipBase  = ilod;
    e->mipCount = nlv;
    for (unsigned int k = 0; k < nlv && k < 9; k++)
        e->mipOffs[k] = t->lodoffset[ilod + k];
    e->lookup   = t->lookup;
    gx2_expand_all_mips(e, t);
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                      GX2_INVALIDATE_MODE_TEXTURE),
                  e->imageData, imgSize);
    if (e->mipCount > 1 && e->mipData) {
        GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                        GX2_INVALIDATE_MODE_TEXTURE),
                      e->mipData, e->texture.surface.mipmapSize);
    }

    e->valid = true;
    e->wmask = wmask;
    e->hmask = hmask;
    e->lodmask = t->lodmask;
    e->palKind = lutKind;
    e->palHash = lutHash;
    e->tmu = tmuIdx;
    e->dirtySeq = t->texDirtySeq;
    e->lastUsed = ++gx2.texUseCounter;

    return slot;
}

static void gx2_lfb_quad_draw(const VoodooBatch *b) {
    GX2ColorBuffer *cbuf = gx2_lfb_cbuf((unsigned)b->drawBufIdx);
    const bool have = cbuf && b->drawBufIdx < 3 &&
        gx2.lfbShad[b->drawBufIdx].cs && gx2.lfbShad[b->drawBufIdx].csMask;
    if (!have) return;
    const int dx0 = b->lfbX0, dx1 = b->lfbX1;
    const int dy0 = b->lfbY0, dy1 = b->lfbY1;
    const unsigned bw = (unsigned)gx2.lfbBackW;
    const unsigned bh = (unsigned)gx2.lfbBackH;
    gx2_colour_fill_materialize((unsigned)b->drawBufIdx);
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_TEXTURE |
                                    GX2_INVALIDATE_MODE_CPU),
                  gx2.lfbShad[b->drawBufIdx].cs +
                      (size_t)dy0 * gx2.lfbShad[b->drawBufIdx].csPitch,
                  (size_t)(dy1 - dy0 + 1) *
                      gx2.lfbShad[b->drawBufIdx].csPitch * 2);
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_TEXTURE |
                                    GX2_INVALIDATE_MODE_CPU),
                  gx2.lfbShad[b->drawBufIdx].csMask +
                      (size_t)dy0 * gx2.lfbShad[b->drawBufIdx].csMaskPitch,
                  (size_t)(dy1 - dy0 + 1) *
                      gx2.lfbShad[b->drawBufIdx].csMaskPitch);
    GX2SetFetchShader(&gx2.blitFetch);
    GX2SetVertexShader(gx2.blitVS);
    GX2SetPixelShader(gx2.lfbcsPS);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetColorBuffer(cbuf, GX2_RENDER_TARGET_0);
    GX2SetViewport(0.0f, 0.0f, (float)bw, (float)bh, 0.0f, 1.0f);
    GX2SetScissor((uint32_t)dx0, (uint32_t)dy0,
                  (uint32_t)(dx1 - dx0 + 1), (uint32_t)(dy1 - dy0 + 1));
    GX2SetPixelTexture(&gx2.lfbShad[b->drawBufIdx].csTex,
                       gx2.lfbcsTexLoc);
    GX2SetPixelTexture(&gx2.lfbShad[b->drawBufIdx].csMaskTex,
                       gx2.lfbcsMaskLoc);
    GX2SetPixelSampler(&gx2.samplerAux, gx2.lfbcsTexLoc);
    GX2SetPixelSampler(&gx2.samplerAux, gx2.lfbcsMaskLoc);
    GX2SetDepthStencilControl(GX2_DISABLE, GX2_DISABLE,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_DISABLE, GX2_DISABLE,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP);
    GX2SetStencilMask(0xff, 0xff, 0x00, 0xff, 0xff, 0x00);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xFF, GX2_DISABLE, GX2_ENABLE);
    GX2SetBlendControl(GX2_RENDER_TARGET_0,
                       GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                       GX2_BLEND_COMBINE_MODE_ADD,
                       GX2_DISABLE,
                       GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                       GX2_BLEND_COMBINE_MODE_ADD);
    GX2SetAlphaTest(GX2_TRUE, GX2_COMPARE_FUNC_GEQUAL,
                    ((float)b->lfbTag - 0.5f) / 255.0f);
    const float *quad = s_lfbQuadVerts[b->lfbFrame % FRAME_RING][b->lfbSlot % LFBQ_RING];
    GX2SetAttribBuffer(0, LFBQ_VERT_FLOATS * 4, 24, (void *)quad);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
    GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
    GX2SetFetchShader(&gx2.fetchShader);
    GX2SetVertexShader(gx2.vertexShader);
    GX2SetPixelShader(gx2.pixelShader);
    GX2SetAttribBuffer(0, (gx2.vertexCount ? gx2.vertexCount : 1)
                        * VERTEX_SIZE, VERTEX_SIZE, gx2.vertexBuf);
    const unsigned vw = gx2.width ? gx2.width : 640;
    const unsigned vh = gx2.height ? gx2.height : 480;
    GX2SetViewport(0.0f, 0.0f, (float)vw, (float)vh, 0.0f, 1.0f);
    GX2SetScissor(0, 0, vw, vh);
    s_boundTex0 = NULL; s_boundSm0 = 0;
    s_boundTex1 = NULL; s_boundSm1 = 0;
}

static bool s_flushForUnderlay = false;

static bool gx2_flush_batches(bool frame_end) {
    if (!gx2.initialized) return false;
    if (!gx2_foreground()) {
        gx2.vertexCount = 0;
        gx2.batchCount = 0;
        s_lfbQuadUsed = 0;
        s_dgpuFill.n = 0;
        return true;
    }

    static unsigned int s_lfbFoldSw = ~0u;
    if (!frame_end && !s_flushForUnderlay && gx2.vertexCount &&
        s_lfbFoldSw != gx2.swapCount) {
        s_lfbFoldSw = gx2.swapCount;
        const size_t fmb =
            (size_t)gx2.lfbBackH * (gx2.lfbBackW / 8 + 1);
        for (unsigned s = 0; s < 3; s++) {
            if (!gx2.lfbShad[s].pending) continue;
            uint8_t *pm = gx2.lfbShad[s].pmask;
            uint8_t *dm = gx2.lfbShad[s].dmask;
            if (!pm || !dm) continue;
            for (size_t b = 0; b < fmb; b++) {
                const uint8_t nv = (uint8_t)(dm[b] & ~pm[b]);
                if (nv) {
                    pm[b] |= dm[b];
                    gx2.lfbShad[s].npix += (unsigned)__builtin_popcount(nv);
                }
                dm[b] = 0;
            }
            gx2.lfbShad[s].pending = false;
            gx2.lfbShad[s].dbx0 = -1;
        }
    }

    const unsigned vw0 = gx2.width ? gx2.width : 640;
    const unsigned vh0 = gx2.height ? gx2.height : 480;
    if (!gx2_scene_ensure(vw0, vh0)) {
        LOG_MSG("VOODOO GX2: scene target alloc failed (%ux%u)", vw0, vh0);
        return false;
    }
    GX2ColorBuffer *scbuf = gx2_scene_cbuf(0);

    if (gx2.batchCount > 0 || s_dgpuFill.n > 0) {
        if (gx2.vertexCount)
            GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
                          gx2.vertexBuf, gx2.vertexCount * VERTEX_SIZE);

        GX2SetContextState(gx2.contextState);
        GX2SetColorBuffer(scbuf, GX2_RENDER_TARGET_0);
        GX2SetDepthBuffer(&gx2.sceneDepth);
        if (gx2.auxActive)
            gx2_auxown_ensure(vw0, vh0);
        GX2SetViewport(0.0f, 0.0f, (float)vw0, (float)vh0, 0.0f, 1.0f);
        GX2SetScissor(0, 0, vw0, vh0);

        GX2SetDepthOnlyControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS);
        GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);
        s_ffValid = false;
        s_boundTex0 = s_boundTex1 = NULL;
        s_boundSm0 = s_boundSm1 = 0;

        for (unsigned fi = 0; fi < s_dgpuFill.n; fi++) {
            const float x0 = s_dgpuFill.f[fi].x0, y0 = s_dgpuFill.f[fi].y0;
            const float x1 = s_dgpuFill.f[fi].x1, y1 = s_dgpuFill.f[fi].y1;
            const float nx0 = x0 * (2.0f / vw0) - 1.0f;
            const float nx1 = x1 * (2.0f / vw0) - 1.0f;
            const float ny0 = 1.0f - y0 * (2.0f / vh0);
            const float ny1 = 1.0f - y1 * (2.0f / vh0);
            const float dz  = s_dgpuFill.f[fi].d;
            if (dz <= 0.0f) {
                uint8_t *img = (uint8_t *)gx2.sceneDepthData;
                const unsigned tilesX = (unsigned)vw0 / 8;
                unsigned ty0, ty1;
                dfq_zero_d24(img, (unsigned)vw0, x0, y0, x1, y1, &ty0, &ty1);
                DCFlushRange(img + (size_t)ty0 * tilesX * 256,
                             (size_t)(ty1 - ty0) * tilesX * 256);
                GX2Invalidate(GX2_INVALIDATE_MODE_DEPTH_BUFFER,
                              img, gx2.sceneDepth.surface.imageSize);
            } else {
                const float q[6][2] = {
                    { nx0, ny0 }, { nx1, ny1 }, { nx1, ny0 },
                    { nx0, ny0 }, { nx0, ny1 }, { nx1, ny1 },
                };
                for (unsigned i = 0; i < 6; i++) {
                    s_dgpuQuad[i][0] = q[i][0];
                    s_dgpuQuad[i][1] = q[i][1];
                    s_dgpuQuad[i][2] = dz;
                    s_dgpuQuad[i][3] = 1.0f;
                    s_dgpuQuad[i][4] = 0.0f;
                    s_dgpuQuad[i][5] = 0.0f;
                }
                GX2SetFetchShader(&gx2.blitFetch);
                GX2SetVertexShader(gx2.blitVS);
                GX2SetPixelShader(gx2.blitPS);
                GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
                GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
                GX2SetBlendControl(GX2_RENDER_TARGET_0,
                                   GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                                   GX2_BLEND_COMBINE_MODE_ADD,
                                   GX2_DISABLE,
                                   GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                                   GX2_BLEND_COMBINE_MODE_ADD);
                GX2SetPixelTexture(&gx2.fallbackTex, gx2.blitTexLoc);
                GX2SetPixelSampler(&gx2.samplerBlit, gx2.blitTexLoc);
                GX2SetScissor((unsigned)x0, (unsigned)y0,
                              (unsigned)(x1 - x0), (unsigned)(y1 - y0));
                GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00,
                                   GX2_DISABLE, GX2_DISABLE);
                GX2SetDepthStencilControl(GX2_ENABLE, GX2_ENABLE,
                                          GX2_COMPARE_FUNC_ALWAYS,
                                          GX2_DISABLE, GX2_DISABLE,
                                          GX2_COMPARE_FUNC_ALWAYS,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_COMPARE_FUNC_ALWAYS,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP);
                GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
                              s_dgpuQuad, sizeof(s_dgpuQuad));
                GX2SetAttribBuffer(0, sizeof(s_dgpuQuad),
                                   sizeof(s_dgpuQuad[0]), s_dgpuQuad);
                GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
            }
            GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xFF,
                               GX2_DISABLE, GX2_ENABLE);
            GX2SetDepthStencilControl(GX2_DISABLE, GX2_DISABLE,
                                      GX2_COMPARE_FUNC_ALWAYS,
                                      GX2_DISABLE, GX2_DISABLE,
                                      GX2_COMPARE_FUNC_ALWAYS,
                                      GX2_STENCIL_FUNCTION_KEEP,
                                      GX2_STENCIL_FUNCTION_KEEP,
                                      GX2_STENCIL_FUNCTION_KEEP,
                                      GX2_COMPARE_FUNC_ALWAYS,
                                      GX2_STENCIL_FUNCTION_KEEP,
                                      GX2_STENCIL_FUNCTION_KEEP,
                                      GX2_STENCIL_FUNCTION_KEEP);
            GX2SetScissor(0, 0, vw0, vh0);
        }
        s_dgpuFill.n = 0;

        GX2SetFetchShader(&gx2.fetchShader);
        GX2SetVertexShader(gx2.vertexShader);
        GX2SetPixelShader(gx2.pixelShader);
        GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);

        GX2SetAttribBuffer(0, (gx2.vertexCount ? gx2.vertexCount : 1)
                            * VERTEX_SIZE, VERTEX_SIZE, gx2.vertexBuf);
        unsigned int curSceneIdx = 0;

        if (gx2.auxTexData && gx2.auxLocation != 0xFFFFFFFFu) {
            if (gx2.auxTexDirty) {
                gx2_depth_fill_materialize();
                if (s_auxDy1 > s_auxDy0) {
                    const size_t rb = (size_t)gx2.auxTexPitch * 4;
                    int dy1 = s_auxDy1 > (int)gx2.auxTexH ? (int)gx2.auxTexH : s_auxDy1;
                    int dy0 = s_auxDy0 < 0 ? 0 : s_auxDy0;
                    if (dy1 > dy0)
                        GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                                          GX2_INVALIDATE_MODE_TEXTURE),
                                      (uint8_t *)gx2.auxTexData + (size_t)dy0 * rb,
                                      (uint32_t)((size_t)(dy1 - dy0) * rb));
                    s_auxDy0 = INT_MAX; s_auxDy1 = -1;
                }
                gx2.auxTexDirty = false;
            }
            GX2SetPixelTexture(&gx2.auxTex, gx2.auxLocation);
            GX2SetPixelSampler(&gx2.samplerAux, gx2.auxLocation);
        }
        if (gx2.auxOwnData[0] && gx2.auxOwnLocation != 0xFFFFFFFFu) {
            if (gx2.auxOwnDirty) {
                GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                                  GX2_INVALIDATE_MODE_TEXTURE),
                              gx2.auxOwnData[gx2.auxOwnIdx],
                              gx2.auxOwnCbuf[gx2.auxOwnIdx].surface.imageSize);
                gx2.auxOwnDirty = false;
            }
            GX2SetPixelTexture(&gx2.auxOwnTex[gx2.auxOwnIdx],
                               gx2.auxOwnLocation);
            GX2SetPixelSampler(&gx2.samplerAuxOwn, gx2.auxOwnLocation);
        }
        {
            const unsigned vw = gx2.width ? gx2.width : 640;
            const unsigned vh = gx2.height ? gx2.height : 480;
            gx2.auxOwnTM[0] = (float)gx2.auxOwnW / (float)vw;
            gx2.auxOwnTM[1] = (float)gx2.auxOwnH / (float)vh;
            gx2.auxOwnTA[0] = 0.0f;
            gx2.auxOwnTA[1] = 0.0f;
        }

        const VoodooBatch *lastUbo = NULL;
        for (unsigned int i = 0; i < gx2.batchCount; i++) {
            const VoodooBatch *b = &gx2.batches[i];
            if (b->lfbQuad) {
                gx2_lfb_quad_draw(b);
                if ((unsigned)b->drawBufIdx < 3)
                    curSceneIdx = b->drawBufIdx;
                s_ffValid = false;
                lastUbo = NULL;
                continue;
            }
            if (!b->vertexCount) continue;

            if (b->texSlot0 >= 0) {
                VoodooTexture *t0 = &gx2.textures[b->texSlot0];
                UINT32 fmt0 = TEXMODE_FORMAT(b->r_textureMode0);
                if (t0->valid && t0->imageData &&
                    (t0->texbase != b->texbase0 || t0->format != fmt0 ||
                     t0->wmask != b->r_wmask0 || t0->hmask != b->r_hmask0 ||
                     t0->mipBase != b->texMipBase0 ||
                     t0->mipCount != b->texMipCnt0 ||
                     t0->lodmask != b->r_lodmask0 ||
                     t0->dirtySeq != b->texDS0 ||
                     !gx2_slot_paldep_ok(b->texPalKind0, t0->palHash,
                                         b->texPalHash0) ||
                     t0->tmu != 0)) {
                    int s = gx2_find_texslot(0, b->texbase0, fmt0,
                                             b->r_wmask0, b->r_hmask0,
                                             b->texMipBase0, b->texMipCnt0,
                                             b->r_lodmask0, b->texPalKind0,
                                             b->texPalHash0, b->texDS0);
                    t0 = (s >= 0) ? &gx2.textures[s] : NULL;
                }
                const UINT32 smkey0 =
                    ((UINT32)TEXMODE_CLAMP_S(b->r_textureMode0) << 0) |
                    ((UINT32)TEXMODE_CLAMP_T(b->r_textureMode0) << 1) |
                    ((UINT32)TEXMODE_MAGNIFICATION_FILTER(b->r_textureMode0) << 2) |
                    ((UINT32)TEXMODE_MINIFICATION_FILTER(b->r_textureMode0) << 3);
                if (t0 && t0->valid && t0->imageData) {
                    if (s_boundTex0 != &t0->texture || s_boundSm0 != smkey0) {
                    GX2Sampler sm0;
                    GX2InitSampler(&sm0, GX2_TEX_CLAMP_MODE_WRAP,
                                   GX2_TEX_XY_FILTER_MODE_POINT);
                    GX2InitSamplerClamping(&sm0,
                        TEXMODE_CLAMP_S(b->r_textureMode0)
                            ? GX2_TEX_CLAMP_MODE_CLAMP : GX2_TEX_CLAMP_MODE_WRAP,
                        TEXMODE_CLAMP_T(b->r_textureMode0)
                            ? GX2_TEX_CLAMP_MODE_CLAMP : GX2_TEX_CLAMP_MODE_WRAP,
                        GX2_TEX_CLAMP_MODE_WRAP);
                    GX2InitSamplerXYFilter(&sm0,
                        TEXMODE_MAGNIFICATION_FILTER(b->r_textureMode0)
                            ? GX2_TEX_XY_FILTER_MODE_LINEAR
                            : GX2_TEX_XY_FILTER_MODE_POINT,
                        TEXMODE_MINIFICATION_FILTER(b->r_textureMode0)
                            ? GX2_TEX_XY_FILTER_MODE_LINEAR
                            : GX2_TEX_XY_FILTER_MODE_POINT,
                        GX2_TEX_ANISO_RATIO_NONE);
                    GX2SetPixelTexture(&t0->texture, gx2.tex0Location);
                    GX2SetPixelSampler(&sm0, gx2.tex0Location);
                    s_boundTex0 = &t0->texture; s_boundSm0 = smkey0;
                    }
                } else if (gx2.fallbackTexData) {
                    if (s_boundTex0 != &gx2.fallbackTex ||
                        s_boundSm0 != 0xFFFFFFFFu) {
                        GX2SetPixelTexture(&gx2.fallbackTex, gx2.tex0Location);
                        GX2SetPixelSampler(&gx2.samplerPoint, gx2.tex0Location);
                        s_boundTex0 = &gx2.fallbackTex; s_boundSm0 = 0xFFFFFFFFu;
                    }
                }
            }
            if (b->texSlot1 >= 0) {
                VoodooTexture *t1 = &gx2.textures[b->texSlot1];
                UINT32 fmt1 = TEXMODE_FORMAT(b->r_textureMode1);
                if (t1->valid && t1->imageData &&
                    (t1->texbase != b->texbase1 || t1->format != fmt1 ||
                     t1->wmask != b->r_wmask1 || t1->hmask != b->r_hmask1 ||
                     t1->mipBase != b->texMipBase1 ||
                     t1->mipCount != b->texMipCnt1 ||
                     t1->lodmask != b->r_lodmask1 ||
                     t1->dirtySeq != b->texDS1 ||
                     !gx2_slot_paldep_ok(b->texPalKind1, t1->palHash,
                                         b->texPalHash1) ||
                     t1->tmu != 1)) {
                    int s = gx2_find_texslot(1, b->texbase1, fmt1,
                                             b->r_wmask1, b->r_hmask1,
                                             b->texMipBase1, b->texMipCnt1,
                                             b->r_lodmask1, b->texPalKind1,
                                             b->texPalHash1, b->texDS1);
                    t1 = (s >= 0) ? &gx2.textures[s] : NULL;
                }
                const UINT32 smkey1 =
                    ((UINT32)TEXMODE_CLAMP_S(b->r_textureMode1) << 0) |
                    ((UINT32)TEXMODE_CLAMP_T(b->r_textureMode1) << 1) |
                    ((UINT32)TEXMODE_MAGNIFICATION_FILTER(b->r_textureMode1) << 2) |
                    ((UINT32)TEXMODE_MINIFICATION_FILTER(b->r_textureMode1) << 3);
                if (t1 && t1->valid && t1->imageData) {
                    if (s_boundTex1 != &t1->texture || s_boundSm1 != smkey1) {
                    GX2Sampler sm1;
                    GX2InitSampler(&sm1, GX2_TEX_CLAMP_MODE_WRAP,
                                   GX2_TEX_XY_FILTER_MODE_POINT);
                    GX2InitSamplerClamping(&sm1,
                        TEXMODE_CLAMP_S(b->r_textureMode1)
                            ? GX2_TEX_CLAMP_MODE_CLAMP : GX2_TEX_CLAMP_MODE_WRAP,
                        TEXMODE_CLAMP_T(b->r_textureMode1)
                            ? GX2_TEX_CLAMP_MODE_CLAMP : GX2_TEX_CLAMP_MODE_WRAP,
                        GX2_TEX_CLAMP_MODE_WRAP);
                    GX2InitSamplerXYFilter(&sm1,
                        TEXMODE_MAGNIFICATION_FILTER(b->r_textureMode1)
                            ? GX2_TEX_XY_FILTER_MODE_LINEAR
                            : GX2_TEX_XY_FILTER_MODE_POINT,
                        TEXMODE_MINIFICATION_FILTER(b->r_textureMode1)
                            ? GX2_TEX_XY_FILTER_MODE_LINEAR
                            : GX2_TEX_XY_FILTER_MODE_POINT,
                        GX2_TEX_ANISO_RATIO_NONE);
                    GX2SetPixelTexture(&t1->texture, gx2.tex1Location);
                    GX2SetPixelSampler(&sm1, gx2.tex1Location);
                    s_boundTex1 = &t1->texture; s_boundSm1 = smkey1;
                    }
                } else if (gx2.fallbackTexData) {
                    if (s_boundTex1 != &gx2.fallbackTex ||
                        s_boundSm1 != 0xFFFFFFFFu) {
                        GX2SetPixelTexture(&gx2.fallbackTex, gx2.tex1Location);
                        GX2SetPixelSampler(&gx2.samplerPoint, gx2.tex1Location);
                        s_boundTex1 = &gx2.fallbackTex; s_boundSm1 = 0xFFFFFFFFu;
                    }
                }
            }

            if (!lastUbo || !gx2_ubo_equal(b, lastUbo)) {
                uint8_t *slot = gx2.uboPool + (size_t)i * UBO_SLOT_SIZE;
                gx2_write_batch_uniforms(b, i);
                GX2SetPixelUniformBlock(gx2.modeBlockLocation,
                                        gx2.modeBlockSize, slot + UBO_MODE_OFF);
                GX2SetPixelUniformBlock(gx2.drawBlockLocation,
                                        gx2.drawBlockSize, slot + UBO_DRAW_OFF);
                lastUbo = b;
            }

            bool blend = ALPHAMODE_ALPHABLEND(b->r_alphaMode) != 0;
            const bool ffDsc = FBZMODE_DEPTH_SOURCE_COMPARE(b->r_fbzMode) &&
                               FBZMODE_AUX_BUFFER_MASK(b->r_fbzMode);
            FFKey ffkey;
            ffkey.am        = b->r_alphaMode;
            ffkey.fbz       = b->r_fbzMode & 0x001004F1u;
            ffkey.dsc       = ffDsc ? (1u + (gx2.swapCount & 1)) : 0u;
            ffkey.clip_lr   = FBZMODE_ENABLE_CLIPPING(b->r_fbzMode) ? b->r_clipLR : 0u;
            ffkey.clip_tb   = FBZMODE_ENABLE_CLIPPING(b->r_fbzMode) ? b->r_clipTB : 0u;
            ffkey.w         = gx2.width;
            ffkey.h         = gx2.height;
            if (!s_ffValid || memcmp(&ffkey, &s_lastFFKey, sizeof ffkey) != 0) {
            s_lastFFKey = ffkey; s_ffValid = true;
            if (blend) {
                GX2SetBlendControl(GX2_RENDER_TARGET_0,
                    voodoo_src_blend(ALPHAMODE_SRCRGBBLEND(b->r_alphaMode)),
                    voodoo_dst_blend(ALPHAMODE_DSTRGBBLEND(b->r_alphaMode)),
                    GX2_BLEND_COMBINE_MODE_ADD,
                    TRUE,
                    voodoo_src_blend(ALPHAMODE_SRCALPHABLEND(b->r_alphaMode)),
                    voodoo_dst_blend(ALPHAMODE_DSTALPHABLEND(b->r_alphaMode)),
                    GX2_BLEND_COMBINE_MODE_ADD);
            }
            GX2SetColorControl(GX2_LOGIC_OP_COPY,
                               blend ? 0x01 : 0x00,
                               FALSE, TRUE);

            if (FBZMODE_DEPTH_SOURCE_COMPARE(b->r_fbzMode) &&
                FBZMODE_AUX_BUFFER_MASK(b->r_fbzMode)) {
                const uint8_t sref = (uint8_t)(1u << (gx2.swapCount & 1));
                GX2SetStencilMask(0xff, 0xff, sref, 0xff, 0xff, sref);
                GX2CompareFunction zf =
                    (GX2CompareFunction)FBZMODE_DEPTH_FUNCTION(b->r_fbzMode);
                if ((b->r_zaColor & 0xFFFF) == 0) {
                    switch (zf) {
                    case GX2_COMPARE_FUNC_NOT_EQUAL:
                    case GX2_COMPARE_FUNC_LESS:
                        zf = GX2_COMPARE_FUNC_LESS; break;
                    case GX2_COMPARE_FUNC_EQUAL:
                    case GX2_COMPARE_FUNC_GEQUAL:
                        zf = GX2_COMPARE_FUNC_GEQUAL; break;
                    case GX2_COMPARE_FUNC_NEVER:
                    case GX2_COMPARE_FUNC_GREATER:
                        zf = GX2_COMPARE_FUNC_NEVER; break;
                    default:
                        zf = GX2_COMPARE_FUNC_ALWAYS; break;
                    }
                }
                GX2SetDepthStencilControl(
                    FBZMODE_ENABLE_DEPTHBUF(b->r_fbzMode) ? TRUE : FALSE,
                    FALSE,
                    zf,
                    TRUE, TRUE,
                    GX2_COMPARE_FUNC_ALWAYS,
                    GX2_STENCIL_FUNCTION_REPLACE,
                    GX2_STENCIL_FUNCTION_ZERO,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_COMPARE_FUNC_ALWAYS,
                    GX2_STENCIL_FUNCTION_REPLACE,
                    GX2_STENCIL_FUNCTION_ZERO,
                    GX2_STENCIL_FUNCTION_KEEP);
            } else {
                GX2SetDepthOnlyControl(
                    FBZMODE_ENABLE_DEPTHBUF(b->r_fbzMode) ? TRUE : FALSE,
                    (FBZMODE_AUX_BUFFER_MASK(b->r_fbzMode)) ? TRUE : FALSE,
                    (GX2CompareFunction)FBZMODE_DEPTH_FUNCTION(b->r_fbzMode));
            }

            if (FBZMODE_ENABLE_CLIPPING(b->r_fbzMode)) {
                const unsigned vw = gx2.width  ? gx2.width  : 640;
                const unsigned vh = gx2.height ? gx2.height : 480;
                unsigned sx0 = (b->r_clipLR >> 16) & 0x3ff;
                unsigned sx1 = b->r_clipLR & 0x3ff;
                unsigned sy0 = (b->r_clipTB >> 16) & 0x3ff;
                unsigned sy1 = b->r_clipTB & 0x3ff;
                if (sx0 > vw) sx0 = vw;
                if (sx1 > vw) sx1 = vw;
                if (sy0 > vh) sy0 = vh;
                if (sy1 > vh) sy1 = vh;
                if (sx1 < sx0) sx1 = sx0;
                if (sy1 < sy0) sy1 = sy0;
                GX2SetScissor(sx0, sy0, sx1 - sx0, sy1 - sy0);
            } else {
                GX2SetScissor(0, 0, vw0, vh0);
            }
            }

            {
                const unsigned int di =
                    (b->drawBufIdx < 3) ? b->drawBufIdx : 0;
                if (di != curSceneIdx) {
                    GX2SetColorBuffer(&gx2.sceneCbuf[di],
                                      GX2_RENDER_TARGET_0);
                    curSceneIdx = di;
                }
            }
            GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, b->vertexCount,
                      b->vertexStart, 1);

            const bool za0 = ((b->r_zaColor & 0xFFFF) == 0);
            if (FBZMODE_DEPTH_SOURCE_COMPARE(b->r_fbzMode) &&
                FBZMODE_ENABLE_DEPTHBUF(b->r_fbzMode) &&
                gx2.auxActive && (!blend || za0)
                ) {
                uint8_t *slot2 = gx2.uboPool +
                                 (size_t)(i + MAX_BATCHES) * UBO_SLOT_SIZE;
                gx2_write_batch_uniforms(b, i + MAX_BATCHES);
                ((int32_t *)(slot2 + UBO_MODE_OFF))[MB_aux_req_flag] =
                    ubo_int(1);
                GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                                  GX2_INVALIDATE_MODE_UNIFORM_BLOCK),
                              slot2 + UBO_MODE_OFF, gx2.modeBlockSize);
                GX2SetPixelUniformBlock(gx2.modeBlockLocation,
                                        gx2.modeBlockSize,
                                        slot2 + UBO_MODE_OFF);
                GX2SetPixelUniformBlock(gx2.drawBlockLocation,
                                        gx2.drawBlockSize,
                                        slot2 + UBO_DRAW_OFF);
                const uint8_t sref = (uint8_t)(1u << (gx2.swapCount & 1));
                GX2SetStencilMask(0xff, 0xff, sref, 0xff, 0xff, sref);
                GX2CompareFunction rFunc = GX2_COMPARE_FUNC_ALWAYS;
                if (za0) {
                    switch (FBZMODE_DEPTH_FUNCTION(b->r_fbzMode)) {
                    case GX2_COMPARE_FUNC_NOT_EQUAL:
                    case GX2_COMPARE_FUNC_LESS:
                        rFunc = GX2_COMPARE_FUNC_GEQUAL; break;
                    case GX2_COMPARE_FUNC_EQUAL:
                    case GX2_COMPARE_FUNC_GEQUAL:
                        rFunc = GX2_COMPARE_FUNC_LESS; break;
                    default:
                        rFunc = GX2_COMPARE_FUNC_NEVER; break;
                    }
                }
                GX2SetDepthStencilControl(
                    TRUE, FALSE, rFunc,
                    TRUE, TRUE,
                    GX2_COMPARE_FUNC_ALWAYS,
                    GX2_STENCIL_FUNCTION_REPLACE,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_COMPARE_FUNC_ALWAYS,
                    GX2_STENCIL_FUNCTION_REPLACE,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_STENCIL_FUNCTION_KEEP);
                GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, b->vertexCount,
                          b->vertexStart, 1);
                lastUbo = NULL;
                s_ffValid = false;
            }
            if (FBZMODE_DEPTH_SOURCE_COMPARE(b->r_fbzMode) &&
                FBZMODE_AUX_BUFFER_MASK(b->r_fbzMode)
                ) {
                uint8_t *slot3 = gx2.uboPool +
                                 (size_t)(i + 2 * MAX_BATCHES) * UBO_SLOT_SIZE;
                gx2_write_batch_uniforms(b, i + 2 * MAX_BATCHES);
                const bool wb = FBZMODE_WBUFFER_SELECT(b->r_fbzMode) != 0 &&
                                FBZMODE_DEPTH_FLOAT_SELECT(b->r_fbzMode) == 0;
                ((int32_t *)(slot3 + UBO_MODE_OFF))[
                    wb ? MB_depth_wbuf : MB_dsc_pw] = ubo_int(1);
                ((int32_t *)(slot3 + UBO_MODE_OFF))[MB_mark_pass] =
                    ubo_int(1);
                GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                                  GX2_INVALIDATE_MODE_UNIFORM_BLOCK),
                              slot3 + UBO_MODE_OFF, gx2.modeBlockSize);
                GX2SetPixelUniformBlock(gx2.modeBlockLocation,
                                        gx2.modeBlockSize,
                                        slot3 + UBO_MODE_OFF);
                GX2SetPixelUniformBlock(gx2.drawBlockLocation,
                                        gx2.drawBlockSize,
                                        slot3 + UBO_DRAW_OFF);
                const bool ownOk = gx2.auxOwnData[0] != NULL;
                if (ownOk)
                    GX2SetColorBuffer(&gx2.auxOwnCbuf[gx2.auxOwnIdx ^ 1],
                                      GX2_RENDER_TARGET_0);
                const uint8_t sref = (uint8_t)(1u << (gx2.swapCount & 1));
                GX2SetStencilMask(0xff, 0xff, sref, 0xff, 0xff, sref);
                GX2SetDepthStencilControl(
                    TRUE, TRUE, GX2_COMPARE_FUNC_ALWAYS,
                    TRUE, TRUE,
                    GX2_COMPARE_FUNC_EQUAL,
                    GX2_STENCIL_FUNCTION_ZERO,
                    GX2_STENCIL_FUNCTION_ZERO,
                    GX2_STENCIL_FUNCTION_ZERO,
                    GX2_COMPARE_FUNC_EQUAL,
                    GX2_STENCIL_FUNCTION_ZERO,
                    GX2_STENCIL_FUNCTION_ZERO,
                    GX2_STENCIL_FUNCTION_ZERO);
                GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00, FALSE,
                                   ownOk ? TRUE : FALSE);
                GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, b->vertexCount,
                          b->vertexStart, 1);
                if (ownOk)
                    GX2SetColorBuffer(&gx2.sceneCbuf[curSceneIdx],
                                      GX2_RENDER_TARGET_0);
                GX2SetDepthStencilControl(
                    FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS,
                    FALSE, FALSE,
                    GX2_COMPARE_FUNC_ALWAYS,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_COMPARE_FUNC_ALWAYS,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_STENCIL_FUNCTION_KEEP,
                    GX2_STENCIL_FUNCTION_KEEP);
                GX2SetStencilMask(0xff, 0xff, 0x00, 0xff, 0xff, 0x00);
                lastUbo = NULL;
                s_ffValid = false;
            }
            if (gx2.auxOwnData[0] && gx2.auxActive &&
                FBZMODE_ENABLE_DEPTHBUF(b->r_fbzMode) &&
                FBZMODE_AUX_BUFFER_MASK(b->r_fbzMode) &&
                !FBZMODE_DEPTH_SOURCE_COMPARE(b->r_fbzMode)
                ) {
                uint8_t *slotM = gx2.uboPool +
                                 (size_t)(i + 2 * MAX_BATCHES) * UBO_SLOT_SIZE;
                gx2_write_batch_uniforms(b, i + 2 * MAX_BATCHES);
                ((int32_t *)(slotM + UBO_MODE_OFF))[MB_mark_pass] =
                    ubo_int(1);
                GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                                  GX2_INVALIDATE_MODE_UNIFORM_BLOCK),
                              slotM + UBO_MODE_OFF, gx2.modeBlockSize);
                GX2SetPixelUniformBlock(gx2.modeBlockLocation,
                                        gx2.modeBlockSize,
                                        slotM + UBO_MODE_OFF);
                GX2SetPixelUniformBlock(gx2.drawBlockLocation,
                                        gx2.drawBlockSize,
                                        slotM + UBO_DRAW_OFF);
                GX2SetColorBuffer(&gx2.auxOwnCbuf[gx2.auxOwnIdx ^ 1],
                                  GX2_RENDER_TARGET_0);
                GX2SetDepthOnlyControl(TRUE, FALSE,
                                       GX2_COMPARE_FUNC_EQUAL);
                GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00,
                                   FALSE, TRUE);
                GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, b->vertexCount,
                          b->vertexStart, 1);
                GX2SetColorBuffer(&gx2.sceneCbuf[curSceneIdx],
                                  GX2_RENDER_TARGET_0);
                lastUbo = NULL;
                s_ffValid = false;
            }
            if (FBZMODE_AUX_BUFFER_MASK(b->r_fbzMode))
                gx2.depthPendingGPU = true;
        }
        if (frame_end) GX2Flush();
        else {
            GX2DrawDone();
            gx2.texSafeMark = gx2.texUseCounter;
            s_texPressure = false;
        }
        gx2.frameFlushes++;
    }

    gx2.vertexCount = 0;
    gx2.batchCount = 0;
    s_lfbQuadUsed = 0;
    return true;
}

void voodoo_ogl_swap_buffer(void) {
    if (!gx2.initialized || !gx2_foreground()) return;
    gx2.swapCount++;

    gx2_lfb_commit_pre();
    if (!gx2_flush_batches(true)) return;
    gx2_lfb_commit_back();
    gx2_auxown_swap();
    gx2_lfb_flush();

    GX2Flush();
    gx2.lfbSyncedN = 0;
    gx2_present();

    gx2.frameFlushes = 0;

    gx2.ringFence[gx2.frameSlot] = (uint64_t)GX2GetLastSubmittedTimeStamp();
    gx2.frameSlot = (gx2.frameSlot + 1) % FRAME_RING;
    gx2.vertexBuf = gx2.vertexAlloc + (size_t)gx2.frameSlot * MAX_VERTICES;
    gx2.uboPool   = gx2.uboAlloc   +
                    (size_t)gx2.frameSlot * UBO_ALLOC_SLOTS * UBO_SLOT_SIZE;
    if (gx2.ringFence[gx2.frameSlot]) {
        const OSTime dl = OSGetTime() + OSMillisecondsToTicks(50);
        while ((uint64_t)GX2GetRetiredTimeStamp() <
               gx2.ringFence[gx2.frameSlot] &&
               OSGetTime() < dl)
            GX2Flush();
    }

    gx2.texSafeMark = gx2.texPrevSwapMark;
    gx2.texPrevSwapMark = gx2.texUseCounter;
    s_texPressure = false;

    gx2_lfb_restore_back();
}

static bool gx2_refresh_front_lfb(void) {
    if (!gx2.sceneReady) {
        const unsigned vw0 = gx2.width ? gx2.width : 640;
        const unsigned vh0 = gx2.height ? gx2.height : 480;
        if (!gx2_scene_ensure(vw0, vh0)) return false;
    }

    const unsigned int fi = gx2_front_buf_idx();
    GX2ColorBuffer *cbuf = gx2_lfb_cbuf(fi);
    if (!cbuf) return false;

    voodoo_lfb_direct_fold_dirty_now();

    bool changed = false;
    if (gx2.lfbShad[fi].pending) {
        gx2.lfbShad[fi].pending = false;
        if (gx2.vertexCount > 0) gx2_flush_batches(false);
        gx2.lfbSyncedN = 0;
        gx2_lfb_sync(cbuf);
        const int dx0 = gx2.lfbShad[fi].dbx0,
                  dx1 = gx2.lfbShad[fi].dbx1;
        const int dy0 = gx2.lfbShad[fi].dby0,
                  dy1 = gx2.lfbShad[fi].dby1;
        gx2_lfb_composite(cbuf, fi,
                          gx2.lfbShad[fi].cs,
                          gx2.lfbShad[fi].csPitch,
                          gx2.lfbShad[fi].dmask, NULL,
                          gx2.lfbShad[fi].cmask,
                          (unsigned)(dy0 < 0 ? 0 : dy0),
                          (unsigned)(dy1 < 0 ? 0 : dy1),
                          (unsigned)(dx0 < 0 ? 0 : dx0 >> 3),
                          (unsigned)(dx1 < 0 ? 0 : dx1 >> 3));
        if (dy0 >= 0)
            memset(gx2.lfbShad[fi].dmask +
                   (size_t)dy0 * (gx2.lfbBackW / 8 + 1), 0,
                   (size_t)(dy1 - dy0 + 1) * (gx2.lfbBackW / 8 + 1));
        gx2.lfbShad[fi].dbx0 = -1;
        s_lfbDrawTag++;
        changed = true;
    }
    if (gx2.lfbDirtyX0[fi] >= 0) changed = true;
    if (!changed) return false;

    gx2_lfb_flush();
    return true;
}

void voodoo_ogl_display_refresh(void) {
    if (!gx2.initialized || !gx2_foreground()) return;
    voodoo_state *vs = gx2.vstate;
    if (!vs || !vs->active) return;

    static unsigned int s_drVb = 0, s_drSwapVb = 0, s_drSwapSeen = 0;
    s_drVb++;
    if (gx2.swapCount != s_drSwapSeen) {
        s_drSwapSeen = gx2.swapCount;
        s_drSwapVb = s_drVb;
    }

    const bool changed = s_drVb - s_drSwapVb >= 30 && gx2_refresh_front_lfb();
    if (!changed && (!s_presentWanted || gx2_video()->isDrawnFrameShown())) return;

    GX2Flush();
    gx2_present();
    gx2.lfbSyncedN = 0;
}

static void gx2_depth_fill_materialize(void) {
    if (!s_dfillPend.pending) return;
    s_dfillPend.pending = 0;
    LFBS_DEPTHFILL dv;
    memset(&dv, 0, sizeof(dv));
    dv.depth     = gx2.lfbDepth;
    dv.dPitch    = gx2.lfbDepthW;
    dv.depthMask = gx2.lfbDepthMask;
    dv.dmStride  = (unsigned)(gx2.lfbDepthW / 8 + 1);
    lfbfill_depth(&dv, s_dfillPend.x0, s_dfillPend.y0,
                  s_dfillPend.x1, s_dfillPend.y1, s_dfillPend.z);
    if (gx2.auxTexData && s_auxFx1 > s_auxFx0 && s_auxFy1 > s_auxFy0) {
        const int fx0 = (int)s_dfillPend.x0, fy0 = (int)s_dfillPend.y0;
        const int fx1 = (int)s_dfillPend.x1, fy1 = (int)s_dfillPend.y1;
        const int x0 = fx0 > s_auxFx0 ? fx0 : s_auxFx0;
        const int x1 = fx1 < s_auxFx1 ? fx1 : s_auxFx1;
        const int y0 = fy0 > s_auxFy0 ? fy0 : s_auxFy0;
        const int y1 = fy1 < s_auxFy1 ? fy1 : s_auxFy1;
        if (x1 > x0 && y1 > y0) {
            uint32_t *aux = (uint32_t *)gx2.auxTexData;
            for (int y = y0; y < y1; y++)
                lfbfill_and32(aux + (size_t)y * gx2.auxTexPitch + x0,
                              0xFFFF0000u, (unsigned)(x1 - x0));
            aux_dirty_rows(y0, y1);
        }
        if (fx0 <= s_auxFx0 && fy0 <= s_auxFy0 &&
            fx1 >= s_auxFx1 && fy1 >= s_auxFy1) {
            s_auxFx0 = s_auxFy0 = INT_MAX; s_auxFx1 = s_auxFy1 = -1;
        }
    }
    if (s_auxMayFlags && gx2.auxTexData) gx2.auxTexDirty = true;
    if (s_dfillPend.x1 - s_dfillPend.x0 >= gx2.auxTexW &&
        s_dfillPend.y1 - s_dfillPend.y0 >= gx2.auxTexH)
        s_auxMayFlags = false;
}

static void gx2_colour_fill_materialize(unsigned idx) {
    if (idx >= 3 || !s_cfillPend[idx].pending) return;
    s_cfillPend[idx].pending = 0;
    LFBS_FILL fv;
    memset(&fv, 0, sizeof(fv));
    fv.cs          = gx2.lfbShad[idx].cs;
    fv.csPitch     = gx2.lfbShad[idx].csPitch;
    fv.csMask      = gx2.lfbShad[idx].csMask;
    fv.csMaskPitch = gx2.lfbShad[idx].csMaskPitch;
    lfbfill_color_px(&fv, s_cfillPend[idx].x0, s_cfillPend[idx].y0,
                     s_cfillPend[idx].x1, s_cfillPend[idx].y1,
                     s_cfillPend[idx].cs16);
}

static void gx2_clear_targets(bool force) {
    if (!gx2_foreground()) return;
    const unsigned vw = gx2.width ? gx2.width : 640;
    const unsigned vh = gx2.height ? gx2.height : 480;
    if (!gx2_scene_ensure(vw, vh)) return;
    UINT32 fbzm = v->reg[fbzMode].u;
    const unsigned int tidx = gx2_draw_buf_idx(fbzm);
    GX2ColorBuffer *scbuf = gx2_scene_cbuf(tidx);
    if (!scbuf) return;
    bool clearRGB   = force || FBZMODE_RGB_BUFFER_MASK(fbzm);
    bool clearDepth = force || FBZMODE_AUX_BUFFER_MASK(fbzm);
    if (!clearRGB && !clearDepth) return;
    if (gx2.vertexCount > 0) gx2_flush_batches(false);
    GX2SetContextState(gx2.contextState);
    const unsigned clipL = (v->reg[clipLeftRight].u >> 16) & 0x3ff;
    const unsigned clipR = v->reg[clipLeftRight].u & 0x3ff;
    const unsigned clipT = (v->reg[clipLowYHighY].u >> 16) & 0x3ff;
    const unsigned clipB = v->reg[clipLowYHighY].u & 0x3ff;
    if (force) {
        GX2SetScissor(0, 0, vw, vh);
    } else {
        unsigned sx0 = MIN(clipL, vw);
        unsigned sx1 = MIN(clipR, vw);
        unsigned sy0 = MIN(clipT, vh);
        unsigned sy1 = MIN(clipB, vh);
        if (sx1 < sx0) sx1 = sx0;
        if (sy1 < sy0) sy1 = sy0;
        GX2SetScissor(sx0, sy0, sx1 - sx0, sy1 - sy0);
    }

    if (clearRGB) {
        UINT32 c1 = force ? 0u : v->reg[color1].u;
        if (force) {
            GX2ClearColor(scbuf,
                          (float)((c1 >> 16) & 0xFF) * (1.0f / 255.0f),
                          (float)((c1 >>  8) & 0xFF) * (1.0f / 255.0f),
                          (float)((c1      ) & 0xFF) * (1.0f / 255.0f),
                          1.0f);
            GX2SetColorBuffer(scbuf, GX2_RENDER_TARGET_0);
            GX2Flush();
        } else {
            const float x0 = (float)MIN(clipL, vw);
            const float x1 = (float)MIN(clipR, vw);
            const float y0 = (float)MIN(clipT, vh);
            const float y1 = (float)MIN(clipB, vh);
            if (x1 > x0 && y1 > y0 && gx2.fillTexData) {
                const float nx0 = x0 * (2.0f / vw) - 1.0f;
                const float nx1 = x1 * (2.0f / vw) - 1.0f;
                const float ny0 = 1.0f - y0 * (2.0f / vh);
                const float ny1 = 1.0f - y1 * (2.0f / vh);
                const float q[6][2] = {
                    { nx0, ny0 }, { nx1, ny1 }, { nx1, ny0 },
                    { nx0, ny0 }, { nx0, ny1 }, { nx1, ny1 },
                };
                for (unsigned i = 0; i < 6; i++) {
                    s_dgpuQuad[i][0] = q[i][0];
                    s_dgpuQuad[i][1] = q[i][1];
                    s_dgpuQuad[i][2] = 0.0f;
                    s_dgpuQuad[i][3] = 1.0f;
                    s_dgpuQuad[i][4] = 0.5f;
                    s_dgpuQuad[i][5] = 0.5f;
                }
                const uint32_t fillc32 =
                    ((uint32_t)((c1 >> 16) & 0xFF) << 24) |
                    ((uint32_t)((c1 >>  8) & 0xFF) << 16) |
                    ((uint32_t)((c1      ) & 0xFF) <<  8) | 0xFFu;
                uint32_t *ft = (uint32_t *)gx2.fillTexData;
                for (unsigned i = 0;
                     i < gx2.fillTex.surface.imageSize / 4; i++)
                    ft[i] = fillc32;
                GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE,
                              gx2.fillTexData,
                              gx2.fillTex.surface.imageSize);
                GX2SetColorBuffer(scbuf, GX2_RENDER_TARGET_0);
                GX2SetDepthBuffer(&gx2.sceneDepth);
                GX2SetViewport(0.0f, 0.0f, (float)vw, (float)vh,
                               0.0f, 1.0f);
                GX2SetFetchShader(&gx2.blitFetch);
                GX2SetVertexShader(gx2.blitVS);
                GX2SetPixelShader(gx2.blitPS);
                GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
                GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS,
                                0.0f);
                GX2SetBlendControl(GX2_RENDER_TARGET_0,
                                   GX2_BLEND_MODE_ONE,
                                   GX2_BLEND_MODE_ZERO,
                                   GX2_BLEND_COMBINE_MODE_ADD,
                                   GX2_DISABLE,
                                   GX2_BLEND_MODE_ONE,
                                   GX2_BLEND_MODE_ZERO,
                                   GX2_BLEND_COMBINE_MODE_ADD);
                GX2SetPixelTexture(&gx2.fillTex, gx2.blitTexLoc);
                GX2SetPixelSampler(&gx2.samplerBlit, gx2.blitTexLoc);
                GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xFF,
                                   GX2_DISABLE, GX2_ENABLE);
                GX2SetDepthStencilControl(GX2_DISABLE, GX2_DISABLE,
                                          GX2_COMPARE_FUNC_ALWAYS,
                                          GX2_DISABLE, GX2_DISABLE,
                                          GX2_COMPARE_FUNC_ALWAYS,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_COMPARE_FUNC_ALWAYS,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP,
                                          GX2_STENCIL_FUNCTION_KEEP);
                GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
                              s_dgpuQuad, sizeof(s_dgpuQuad));
                GX2SetAttribBuffer(0, sizeof(s_dgpuQuad),
                                   sizeof(s_dgpuQuad[0]), s_dgpuQuad);
                GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
                GX2Flush();
            }
        }
        if (voodoo_lfb_direct_active())
            voodoo_lfb_direct_fold_dirty_now();
        const size_t mstride = (size_t)gx2.lfbBackW / 8 + 1;
        const unsigned cl = force ? 0 : clipL;
        const unsigned cr = force ? gx2.lfbBackW
                                  : MIN(clipR, gx2.lfbBackW);
        const unsigned ct = force ? 0 : clipT;
        const unsigned cb = force ? gx2.lfbBackH
                                  : MIN(clipB, gx2.lfbBackH);
        const uint16_t fillcs =
            (UINT16)((((UINT32)(c1 >> 16) & 0xFF) >> 3 << 11) |
                     (((UINT32)(c1 >> 8) & 0xFF) >> 2 << 5) |
                     (((UINT32)c1 & 0xFF) >> 3));
        const uint16_t fillcs_b = (uint16_t)__builtin_bswap16(fillcs);
        for (int i = 0; i < 3; i++) {
            if (!force && i != (int)tidx) continue;
            if (!gx2.lfbShad[i].cs || !gx2.lfbShad[i].pmask ||
                !gx2.lfbShad[i].dmask) continue;
            LFBS_FILL fv;
            memset(&fv, 0, sizeof(fv));
            fv.pmask   = gx2.lfbShad[i].pmask;
            fv.dmask   = gx2.lfbShad[i].dmask;
            fv.cmask   = gx2.lfbShad[i].cmask;
            fv.npix    = &gx2.lfbShad[i].npix;
            fv.cpix    = &gx2.lfbShad[i].cpix;
            fv.mstride = (unsigned)mstride;
            lfbfill_color_masks(&fv, cl, ct, cr, cb, i == (int)tidx);
            if (s_cfillPend[i].pending &&
                !(cl <= s_cfillPend[i].x0 && ct <= s_cfillPend[i].y0 &&
                  cr >= s_cfillPend[i].x1 && cb >= s_cfillPend[i].y1))
                gx2_colour_fill_materialize(i);
            s_cfillPend[i].pending = 1;
            s_cfillPend[i].x0 = cl; s_cfillPend[i].y0 = ct;
            s_cfillPend[i].x1 = cr; s_cfillPend[i].y1 = cb;
            s_cfillPend[i].cs16 = fillcs_b;
        }
    }
    if (clearDepth) {
        float d = (float)(v->reg[zaColor].u & 0xFFFF) * (1.0f / 65535.0f);
        if (d != 0.0f && d < GX2_DSC_EPS) d = GX2_DSC_EPS;
        const float fx0 = (float)(force ? 0u : MIN(clipL, vw));
        const float fx1 = (float)(force ? vw : MIN(clipR, vw));
        const float fy0 = (float)(force ? 0u : MIN(clipT, vh));
        const float fy1 = (float)(force ? vh : MIN(clipB, vh));
        unsigned wq = 0;
        for (unsigned k = 0; k < s_dgpuFill.n; k++) {
            const float ox0 = s_dgpuFill.f[k].x0, oy0 = s_dgpuFill.f[k].y0;
            const float ox1 = s_dgpuFill.f[k].x1, oy1 = s_dgpuFill.f[k].y1;
            if (fx0 <= ox0 && fy0 <= oy0 && fx1 >= ox1 && fy1 >= oy1)
                continue;
            if (wq != k) s_dgpuFill.f[wq] = s_dgpuFill.f[k];
            wq++;
        }
        s_dgpuFill.n = wq;
        if (s_dgpuFill.n >= DGPUFILL_MAX)
            gx2_flush_batches(false);
        s_dgpuFill.f[s_dgpuFill.n].x0 = fx0;
        s_dgpuFill.f[s_dgpuFill.n].x1 = fx1;
        s_dgpuFill.f[s_dgpuFill.n].y0 = fy0;
        s_dgpuFill.f[s_dgpuFill.n].y1 = fy1;
        s_dgpuFill.f[s_dgpuFill.n].d  = d;
        s_dgpuFill.n++;
        gx2_lfb_ensure_depth(gx2.width, gx2.height);
        const uint16_t cv = (uint16_t)(v->reg[zaColor].u & 0xFFFF);
        const unsigned dcl = force ? 0 : clipL;
        const unsigned dcr = force ? gx2.lfbDepthW
                                   : MIN(clipR, gx2.lfbDepthW);
        const unsigned dct = force ? 0 : clipT;
        const unsigned dcb = force ? gx2.lfbDepthH
                                   : MIN(clipB, gx2.lfbDepthH);
        if (s_dfillPend.pending &&
            !(dcl <= s_dfillPend.x0 && dct <= s_dfillPend.y0 &&
              dcr >= s_dfillPend.x1 && dcb >= s_dfillPend.y1))
            gx2_depth_fill_materialize();
        s_dfillPend.pending = 1;
        s_dfillPend.x0 = dcl; s_dfillPend.y0 = dct;
        s_dfillPend.x1 = dcr; s_dfillPend.y1 = dcb;
        s_dfillPend.z  = cv;
        if (gx2.auxTexData && s_auxMayFlags) gx2.auxTexDirty = true;
        if (s_auxFx1 > s_auxFx0 && s_auxFy1 > s_auxFy0)
            gx2_auxown_reset_rect(dcl, dct, dcr, dcb);
        else
            s_aoDebt = true;
        if (force || (dcl == 0 && dct == 0 &&
                      dcr >= gx2.lfbDepthW && dcb >= gx2.lfbDepthH))
            gx2.auxActive = false;
        gx2.depthPendingGPU = false;
    }
}

void voodoo_ogl_clear(void) {
    if (!gx2.initialized) return;
    gx2_clear_targets(true);
}

void voodoo_ogl_fastfill(void) {
    if (!gx2.initialized) return;
    gx2_clear_targets(false);
}

void voodoo_ogl_invalidate_paltex(int tmu) {
    if (!gx2.initialized || tmu < 0 || tmu >= MAX_TMU) return;
    tmu_state *t = &gx2.vstate->tmu[tmu];
    gx2.palHash[tmu]  = gx2_lut_hash(t->palette);
    if (t->palettea)
        gx2.palaHash[tmu] = gx2_lut_hash(t->palettea);
}

void voodoo_ogl_invalidate_ncc(int tmu, int nccMask) {
    if (!gx2.initialized || tmu < 0 || tmu >= MAX_TMU) return;
    tmu_state *t = &gx2.vstate->tmu[tmu];
    for (int k = 0; k < 2; k++) {
        if (!(nccMask & (1 << k))) continue;
        gx2.nccHash[tmu][k] =
            gx2_lut_hash_n((const uint32_t *)t->ncc[k].reg, 12);
    }
}

static GX2ColorBuffer *gx2_lfb_cbuf(unsigned int idx) {
    if (!gx2.initialized || !gx2.sceneReady || idx >= 3) return NULL;
    GX2ColorBuffer *cbuf = &gx2.sceneCbuf[idx];
    if (!cbuf->surface.image ||
        cbuf->surface.format != GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8)
        return NULL;
    return cbuf;
}

static void gx2_lfb_sync(GX2ColorBuffer *cbuf) {
    if (!gx2_foreground()) return;
    const void *img = cbuf->surface.image;
    for (unsigned int i = 0; i < gx2.lfbSyncedN; i++)
        if (gx2.lfbSyncedImg[i] == img) return;
    if (gx2.lfbSyncedN < 8)
        gx2.lfbSyncedImg[gx2.lfbSyncedN++] = img;
    const uint64_t sub = (uint64_t)GX2GetLastSubmittedTimeStamp();
    const OSTime deadline = OSGetTime() + OSMillisecondsToTicks(50);
    while ((uint64_t)GX2GetRetiredTimeStamp() < sub &&
           OSGetTime() < deadline)
        GX2Flush();
    if (gx2.pendingCopy) {
        while (OSGetTime() < deadline) {
            uint32_t sc, fc; OSTime lf, lv;
            GX2GetSwapStatus(&sc, &fc, &lf, &lv);
            if (fc >= gx2.pendingCopy) break;
        }
    }
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_COLOR_BUFFER |
                                      GX2_INVALIDATE_MODE_CPU),
                  cbuf->surface.image, cbuf->surface.imageSize);
}

static uint8_t *s_lfbGapMask[3];
static unsigned s_lfbGapW, s_lfbGapH;
static uint8_t *s_lfbGapDepthMask;
static unsigned s_lfbGapDepthW, s_lfbGapDepthH;

void voodoo_ogl_lfb_gapmark(unsigned physbuf, unsigned x, unsigned y,
                            unsigned w, unsigned h) {
    if (physbuf >= 3 || !w || !h || x >= w || y >= h) return;
    if (s_lfbGapW != w || s_lfbGapH != h) {
        for (int i = 0; i < 3; i++) {
            free(s_lfbGapMask[i]);
            s_lfbGapMask[i] = NULL;
        }
        s_lfbGapW = w;
        s_lfbGapH = h;
    }
    if (!s_lfbGapMask[physbuf])
        s_lfbGapMask[physbuf] =
            (uint8_t *)calloc((size_t)h * (w / 8 + 1), 1);
    if (s_lfbGapMask[physbuf])
        s_lfbGapMask[physbuf][(size_t)y * (w / 8 + 1) + (x >> 3)] |=
            (uint8_t)(1u << (x & 7));
}

static bool gx2_lfb_gapdepth_ensure(unsigned w, unsigned h) {
    if (!w || !h) return false;
    if (s_lfbGapDepthW != w || s_lfbGapDepthH != h) {
        free(s_lfbGapDepthMask);
        s_lfbGapDepthMask = NULL;
        s_lfbGapDepthW = w;
        s_lfbGapDepthH = h;
    }
    if (!s_lfbGapDepthMask)
        s_lfbGapDepthMask =
            (uint8_t *)calloc((size_t)h * (w / 8 + 1), 1);
    return s_lfbGapDepthMask != NULL;
}

void voodoo_ogl_lfb_gapmark_depth(unsigned x, unsigned y,
                                  unsigned w, unsigned h) {
    if (x >= w || y >= h || !gx2_lfb_gapdepth_ensure(w, h)) return;
    s_lfbGapDepthMask[(size_t)y * (w / 8 + 1) + (x >> 3)] |=
        (uint8_t)(1u << (x & 7));
}

void voodoo_ogl_lfb_gapmark_depth_rect(unsigned x0, unsigned y0,
                                       unsigned x1, unsigned y1,
                                       unsigned w, unsigned h) {
    if (!gx2_lfb_gapdepth_ensure(w, h)) return;
    if (x0 > x1) { unsigned t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { unsigned t = y0; y0 = y1; y1 = t; }
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    if (x1 <= x0 || y1 <= y0) return;
    const size_t gs = (size_t)w / 8 + 1;
    for (unsigned y = y0; y < y1; y++) {
        uint8_t *row = s_lfbGapDepthMask + (size_t)y * gs;
        for (unsigned x = x0; x < x1; x++)
            row[x >> 3] |= (uint8_t)(1u << (x & 7));
    }
}

static void gx2_lfb_seed_gaps(void) {
    gx2_lfb_seed_gaps_depth();
    if (!s_lfbGapMask[0] && !s_lfbGapMask[1] && !s_lfbGapMask[2]) return;
    voodoo_state *vs = gx2.vstate;
    if (!vs || !vs->fbi.ram) return;
    const unsigned w = vs->fbi.width, h = vs->fbi.height;
    if (!w || !h || !gx2_lfb_back_ensure(w, h)) return;
    const unsigned cw = (w < s_lfbGapW) ? w : s_lfbGapW;
    const unsigned ch = (h < s_lfbGapH) ? h : s_lfbGapH;
    const size_t gs = (size_t)s_lfbGapW / 8 + 1;
    const size_t ms = (size_t)w / 8 + 1;
    for (unsigned i = 0; i < 3; i++) {
        if (!s_lfbGapMask[i]) continue;
        const UINT32 roffs = vs->fbi.rgboffs[i];
        if (roffs == (UINT32)(~0)) continue;
        const UINT16 *src = (const UINT16 *)(vs->fbi.ram + roffs);
        const UINT32 dmax = (vs->fbi.mask + 1 - roffs) / 2;
        for (unsigned y = 0; y < ch; y++) {
            uint8_t *grow = s_lfbGapMask[i] + (size_t)y * gs;
            for (unsigned xb = 0; xb < gs; xb++) {
                uint8_t bits = grow[xb];
                if (!bits) continue;
                for (unsigned x = xb * 8;
                     x < xb * 8 + 8 && x < cw; x++) {
                    const uint8_t mbit = (uint8_t)(1u << (x & 7));
                    if (!(bits & mbit)) continue;
                    const size_t mb = (size_t)y * ms + (x >> 3);
                    if (gx2.lfbShad[i].cmask &&
                        (gx2.lfbShad[i].cmask[mb] & mbit)) {
                        bits &= (uint8_t)~mbit;
                        continue;
                    }
                    const size_t poff = (size_t)y * vs->fbi.rowpixels + x;
                    if (poff < dmax) {
                    const UINT16 pv = src[poff];
                    gx2.lfbShad[i].cs[(size_t)y *
                        gx2.lfbShad[i].csPitch + x] =
                        (UINT16)__builtin_bswap16(pv);
                    if (gx2.lfbShad[i].csMask)
                        gx2.lfbShad[i].csMask[(size_t)y *
                            gx2.lfbShad[i].csMaskPitch + x] =
                            (uint8_t)(s_lfbDrawTag & 0xFFu);
                    if (!(gx2.lfbShad[i].pmask[mb] & mbit))
                        gx2.lfbShad[i].npix++;
                    gx2.lfbShad[i].pmask[mb] |= mbit;
                    }
                    bits &= (uint8_t)~mbit;
                }
                grow[xb] = bits;
            }
        }
    }
}

static void gx2_lfb_seed_gaps_depth(void) {
    if (!s_lfbGapDepthMask) return;
    voodoo_state *vs = gx2.vstate;
    const unsigned w = vs ? vs->fbi.width : 0;
    const unsigned h = vs ? vs->fbi.height : 0;
    if (!vs || !vs->fbi.ram || !w || !h ||
        vs->fbi.auxoffs == (UINT32)(~0)) {
        free(s_lfbGapDepthMask);
        s_lfbGapDepthMask = NULL;
        return;
    }
    gx2_depth_fill_materialize();
    gx2_lfb_ensure_depth(w, h);
    if (!gx2.lfbDepth || !gx2.auxTexData) {
        free(s_lfbGapDepthMask);
        s_lfbGapDepthMask = NULL;
        return;
    }
    const UINT16 *aux = (const UINT16 *)(vs->fbi.ram + vs->fbi.auxoffs);
    const UINT32 dmax = (vs->fbi.mask + 1 - vs->fbi.auxoffs) / 2;
    const unsigned cw = (w < s_lfbGapDepthW) ? w : s_lfbGapDepthW;
    const unsigned ch = (h < s_lfbGapDepthH) ? h : s_lfbGapDepthH;
    const size_t gs = (size_t)s_lfbGapDepthW / 8 + 1;
    const size_t ms = (size_t)gx2.lfbDepthW / 8 + 1;
    unsigned seed = 0;
    for (unsigned y = 0; y < ch; y++) {
        uint8_t *grow = s_lfbGapDepthMask + (size_t)y * gs;
        for (unsigned xb = 0; xb < gs; xb++) {
            uint8_t bits = grow[xb];
            if (!bits) continue;
            for (unsigned x = xb * 8;
                 x < xb * 8 + 8 && x < cw; x++) {
                const uint8_t mbit = (uint8_t)(1u << (x & 7));
                if (!(bits & mbit)) continue;
                const size_t poff = (size_t)y * vs->fbi.rowpixels + x;
                if (poff < dmax) {
                    const UINT16 z = aux[poff];
                    gx2.lfbDepth[(size_t)y * gx2.lfbDepthW + x] = z;
                    gx2.lfbDepthMask[(size_t)y * ms + (x >> 3)] |= mbit;
                    ((uint32_t *)gx2.auxTexData)
                        [(size_t)y * gx2.auxTexPitch + x] =
                            ((uint32_t)__builtin_bswap16(z) << 16) |
                            0xFFFFu;
                    aux_flag_px((int)x, (int)y);
                    gx2_auxown_reset_px((int)x, (int)y);
                    seed++;
                }
                bits &= (uint8_t)~mbit;
            }
            grow[xb] = bits;
        }
    }
    free(s_lfbGapDepthMask);
    s_lfbGapDepthMask = NULL;
    if (seed) {
        gx2.auxTexDirty = true;
        s_auxMayFlags = true;
        gx2.auxActive   = true;
    }
}

static inline void lfbshad_dmark(unsigned int idx, int x, int y) {
    if (gx2.lfbShad[idx].dbx0 < 0) {
        gx2.lfbShad[idx].dbx0 = gx2.lfbShad[idx].dbx1 = x;
        gx2.lfbShad[idx].dby0 = gx2.lfbShad[idx].dby1 = y;
    } else {
        if (x < gx2.lfbShad[idx].dbx0) gx2.lfbShad[idx].dbx0 = x;
        if (x > gx2.lfbShad[idx].dbx1) gx2.lfbShad[idx].dbx1 = x;
        if (y < gx2.lfbShad[idx].dby0) gx2.lfbShad[idx].dby0 = y;
        if (y > gx2.lfbShad[idx].dby1) gx2.lfbShad[idx].dby1 = y;
    }
}

static void gx2_lfb_mark(unsigned int idx, int x, int y) {
    if (idx >= 3) return;
    if (gx2.lfbDirtyX0[idx] < 0) {
        gx2.lfbDirtyX0[idx] = gx2.lfbDirtyX1[idx] = x;
        gx2.lfbDirtyY0[idx] = gx2.lfbDirtyY1[idx] = y;
    } else {
        if (x < gx2.lfbDirtyX0[idx]) gx2.lfbDirtyX0[idx] = x;
        if (x > gx2.lfbDirtyX1[idx]) gx2.lfbDirtyX1[idx] = x;
        if (y < gx2.lfbDirtyY0[idx]) gx2.lfbDirtyY0[idx] = y;
        if (y > gx2.lfbDirtyY1[idx]) gx2.lfbDirtyY1[idx] = y;
    }
}

static void gx2_lfb_flush(void) {
    for (unsigned int idx = 0; idx < 3; idx++) {
        if (gx2.lfbDirtyX0[idx] < 0) continue;
        GX2ColorBuffer *cbuf = gx2_lfb_cbuf(idx);
        if (cbuf) {
            uint8_t *base = (uint8_t *)cbuf->surface.image +
                (size_t)gx2.lfbDirtyY0[idx] * cbuf->surface.pitch * 4;
            size_t bytes = (size_t)(gx2.lfbDirtyY1[idx] -
                                    gx2.lfbDirtyY0[idx] + 1) *
                           cbuf->surface.pitch * 4;
            DCFlushRange(base, bytes);
            GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                              GX2_INVALIDATE_MODE_TEXTURE |
                                              GX2_INVALIDATE_MODE_COLOR_BUFFER),
                          base, bytes);
        }
        gx2.lfbDirtyX0[idx] = -1;
    }
}

static void gx2_lfb_ensure_depth(unsigned int w, unsigned int h) {
    if (!(gx2.lfbDepth && gx2.lfbDepthW == w && gx2.lfbDepthH == h)) {
        s_dfillPend.pending = 0;
        free(gx2.lfbDepth);
        free(gx2.lfbDepthMask);
        gx2.lfbDepth = (uint16_t *)malloc((size_t)w * h * 2);
        gx2.lfbDepthMask = (uint8_t *)calloc((size_t)h * (w / 8 + 1), 1);
        if (!gx2.lfbDepth) {
            free(gx2.lfbDepthMask);
            gx2.lfbDepthMask = NULL;
            gx2.lfbDepthW = gx2.lfbDepthH = 0;
            return;
        }
        host_zero(gx2.lfbDepth, (size_t)w * h * 2);
        gx2.lfbDepthW = w;
        gx2.lfbDepthH = h;
    }

    if (!w || !h) return;
    if (gx2.auxTexData && gx2.auxTexW == w && gx2.auxTexH == h) return;
    s_auxMayFlags = false;
    free(gx2.auxTexData);
    gx2.auxTexData = NULL;
    memset(&gx2.auxTex, 0, sizeof(gx2.auxTex));
    GX2Surface *s = &gx2.auxTex.surface;
    s->dim       = GX2_SURFACE_DIM_TEXTURE_2D;
    s->width     = w;
    s->height    = h;
    s->depth     = 1;
    s->mipLevels = 1;
    s->format    = GX2_SURFACE_FORMAT_UNORM_R16_G16;
    s->aa        = GX2_AA_MODE1X;
    s->use       = GX2_SURFACE_USE_TEXTURE;
    s->tileMode  = GX2_TILE_MODE_LINEAR_ALIGNED;
    gx2.auxTex.viewNumMips   = 1;
    gx2.auxTex.viewNumSlices = 1;
    gx2.auxTex.compMap = GX2_COMP_MAP(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                      GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    GX2CalcSurfaceSizeAndAlignment(s);
    gx2.auxTexData = memalign(s->alignment, s->imageSize);
    if (!gx2.auxTexData) {
        LOG_MSG("VOODOO GX2: aux depth tex alloc failed (%ux%u)", w, h);
        gx2.auxTexW = gx2.auxTexH = 0;
        gx2.auxTexPitch = 0;
        return;
    }
    host_zero(gx2.auxTexData, s->imageSize);
    s->image = gx2.auxTexData;
    GX2InitTextureRegs(&gx2.auxTex);
    s->height    = h;
    s->imageSize = s->pitch * h * 4;
    s->image     = gx2.auxTexData;
    gx2.auxTexPitch = s->pitch;
    gx2.auxTexW = w;
    gx2.auxTexH = h;
    gx2.auxTexDirty = true;
    aux_track_reset();
    aux_dirty_rows(0, (int)h);
}

static bool gx2_auxown_ensure(unsigned int cw, unsigned int ch) {
    if (gx2.auxOwnData[0] && gx2.auxOwnW == cw && gx2.auxOwnH == ch)
        return true;
    for (int i = 0; i < 2; i++) {
        free(gx2.auxOwnData[i]);
        gx2.auxOwnData[i] = NULL;
        memset(&gx2.auxOwnCbuf[i], 0, sizeof(GX2ColorBuffer));
        memset(&gx2.auxOwnTex[i], 0, sizeof(GX2Texture));
        GX2Surface *s = &gx2.auxOwnCbuf[i].surface;
        s->dim       = GX2_SURFACE_DIM_TEXTURE_2D;
        s->width     = cw;
        s->height    = ch;
        s->depth     = 1;
        s->mipLevels = 1;
        s->format    = GX2_SURFACE_FORMAT_UNORM_R8;
        s->aa        = GX2_AA_MODE1X;
        s->use       = GX2_SURFACE_USE_TEXTURE | GX2_SURFACE_USE_COLOR_BUFFER;
        s->tileMode  = GX2_TILE_MODE_LINEAR_ALIGNED;
        GX2CalcSurfaceSizeAndAlignment(s);
        gx2.auxOwnData[i] = memalign(s->alignment, s->imageSize);
        if (!gx2.auxOwnData[i]) {
            LOG_MSG("VOODOO GX2: auxOwn alloc failed (%ux%u)", cw, ch);
            for (int j = 0; j <= i; j++) {
                free(gx2.auxOwnData[j]);
                gx2.auxOwnData[j] = NULL;
            }
            gx2.auxOwnW = gx2.auxOwnH = 0;
            return false;
        }
        host_zero(gx2.auxOwnData[i], s->imageSize);
        s->image = gx2.auxOwnData[i];
        GX2InitColorBufferRegs(&gx2.auxOwnCbuf[i]);
        gx2.auxOwnCbuf[i].viewMip       = 0;
        gx2.auxOwnCbuf[i].viewFirstSlice = 0;
        gx2.auxOwnCbuf[i].viewNumSlices  = 1;
        memcpy(&gx2.auxOwnTex[i].surface, s, sizeof(GX2Surface));
        gx2.auxOwnTex[i].viewNumMips   = 1;
        gx2.auxOwnTex[i].viewNumSlices = 1;
        gx2.auxOwnTex[i].compMap = GX2_COMP_MAP(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                                                GX2_SQ_SEL_0, GX2_SQ_SEL_1);
        GX2InitTextureRegs(&gx2.auxOwnTex[i]);
        GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                          GX2_INVALIDATE_MODE_TEXTURE |
                                          GX2_INVALIDATE_MODE_COLOR_BUFFER),
                      gx2.auxOwnData[i], s->imageSize);
    }
    gx2.auxOwnPitch = gx2.auxOwnCbuf[0].surface.pitch;
    gx2.auxOwnW = cw;
    gx2.auxOwnH = ch;
    gx2.auxOwnIdx = 0;
    gx2.auxOwnDirty = false;
    return true;
}

static bool gx2_auxown_reset_ensure(unsigned int w, unsigned int h) {
    if (gx2.auxOwnReset && gx2.auxOwnGW == w && gx2.auxOwnGH == h)
        return true;
    free(gx2.auxOwnReset);
    gx2.auxOwnReset = (uint8_t *)calloc((size_t)h * (w / 8 + 1), 1);
    gx2.auxOwnGW = w;
    gx2.auxOwnGH = h;
    gx2.auxOwnRstY0 = gx2.auxOwnRstY1 = 0;
    return gx2.auxOwnReset != NULL;
}

static inline void gx2_auxown_rst_rows(unsigned y0, unsigned y1) {
    if (gx2.auxOwnRstY1 <= gx2.auxOwnRstY0) {
        gx2.auxOwnRstY0 = y0; gx2.auxOwnRstY1 = y1;
        return;
    }
    if (y0 < gx2.auxOwnRstY0) gx2.auxOwnRstY0 = y0;
    if (y1 > gx2.auxOwnRstY1) gx2.auxOwnRstY1 = y1;
}

static inline void gx2_auxown_reset_px(int x, int y) {
    if (!gx2.auxOwnData[0]) return;
    const unsigned vw = gx2.width ? gx2.width : 640;
    const unsigned vh = gx2.height ? gx2.height : 480;
    if (!gx2_auxown_reset_ensure(vw, vh)) return;
    if (x >= 0 && x < (int)gx2.auxOwnW && y >= 0 && y < (int)gx2.auxOwnH)
        ((uint8_t *)gx2.auxOwnData[gx2.auxOwnIdx])
            [(size_t)y * gx2.auxOwnPitch + x] = 0;
    gx2.auxOwnReset[(size_t)y * (vw / 8 + 1) + (x >> 3)] |=
        (uint8_t)(1u << (x & 7));
    gx2_auxown_rst_rows((unsigned)y, (unsigned)y + 1);
    gx2.auxOwnDirty = true;
}

static void gx2_auxown_reset_rect(unsigned x0, unsigned y0,
                                  unsigned x1, unsigned y1) {
    if (!gx2.auxOwnData[0] || x1 <= x0 || y1 <= y0) return;
    const unsigned vw = gx2.width ? gx2.width : 640;
    const unsigned vh = gx2.height ? gx2.height : 480;
    if (!gx2_auxown_reset_ensure(vw, vh)) return;
    if (x1 > gx2.auxOwnW) x1 = gx2.auxOwnW;
    if (y1 > gx2.auxOwnH) y1 = gx2.auxOwnH;
    if (x0 >= x1 || y0 >= y1) return;
    uint8_t *img = (uint8_t *)gx2.auxOwnData[gx2.auxOwnIdx];
    for (unsigned wy = y0; wy < y1; wy++)
        memset(img + (size_t)wy * gx2.auxOwnPitch + x0, 0, x1 - x0);
    const size_t mstride = vw / 8 + 1;
    {
        unsigned mx1 = x1 < vw ? x1 : vw;
        if (x0 < mx1) {
            const unsigned b0 = x0 >> 3, b1 = (mx1 - 1) >> 3;
            const uint8_t m0 = (uint8_t)(0xFFu << (x0 & 7));
            const uint8_t m1 = (uint8_t)(0xFFu >> (7 - ((mx1 - 1) & 7)));
            for (unsigned y = y0; y < y1 && y < vh; y++) {
                uint8_t *mrow = gx2.auxOwnReset + (size_t)y * mstride;
                if (b0 == b1) { mrow[b0] |= (uint8_t)(m0 & m1); continue; }
                mrow[b0] |= m0;
                if (b1 > b0 + 1) memset(mrow + b0 + 1, 0xFF, b1 - b0 - 1);
                mrow[b1] |= m1;
            }
        }
    }
    gx2_auxown_rst_rows(y0, y1);
    gx2.auxOwnDirty = true;
}
static void gx2_auxown_pay_debt(void) {
    s_aoDebt = false;
    const unsigned vw = gx2.width ? gx2.width : 640;
    const unsigned vh = gx2.height ? gx2.height : 480;
    gx2_auxown_reset_rect(0, 0, vw, vh);
}

static GX2Texture s_aoZeroTex;
static void *s_aoZeroData;
static float s_aoQuadRing[2][6][6] __attribute__((aligned(64)));
static bool gx2_auxown_rows_full(unsigned ry0, unsigned ry1, unsigned vw,
                                 size_t mstride) {
    const unsigned fullb = vw >> 3, tail = vw & 7;
    for (unsigned y = ry0; y < ry1; y++) {
        const uint8_t *mrow = gx2.auxOwnReset + (size_t)y * mstride;
        for (unsigned b = 0; b < fullb; b++) if (mrow[b] != 0xffu) return false;
        if (tail && (mrow[fullb] & ((1u << tail) - 1u)) != ((1u << tail) - 1u))
            return false;
    }
    return true;
}
static bool gx2_auxown_gpu_reset(unsigned w, unsigned ry0, unsigned ry1,
                                 unsigned vw, unsigned vh) {
    if (!s_aoZeroData) {
        memset(&s_aoZeroTex, 0, sizeof(s_aoZeroTex));
        GX2Surface *t = &s_aoZeroTex.surface;
        t->dim = GX2_SURFACE_DIM_TEXTURE_2D; t->width = 4; t->height = 4;
        t->depth = 1; t->mipLevels = 1;
        t->format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
        t->aa = GX2_AA_MODE1X; t->use = GX2_SURFACE_USE_TEXTURE;
        t->tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
        s_aoZeroTex.viewNumMips = 1; s_aoZeroTex.viewNumSlices = 1;
        s_aoZeroTex.compMap = GX2_COMP_MAP(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
                                           GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
        GX2CalcSurfaceSizeAndAlignment(t);
        s_aoZeroData = memalign(t->alignment, t->imageSize);
        if (!s_aoZeroData) return false;
        host_zero(s_aoZeroData, t->imageSize);
        t->image = s_aoZeroData;
        GX2InitTextureRegs(&s_aoZeroTex);
        GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU |
                                          GX2_INVALIDATE_MODE_TEXTURE),
                      s_aoZeroData, t->imageSize);
    }
    if (!gx2.blitPS || !gx2.blitVS) return false;
    const float ny0 = 1.0f - (float)ry0 * (2.0f / vh);
    const float ny1 = 1.0f - (float)ry1 * (2.0f / vh);
    const float q[6][2] = { { -1.0f, ny0 }, { 1.0f, ny1 }, { 1.0f, ny0 },
                            { -1.0f, ny0 }, { -1.0f, ny1 }, { 1.0f, ny1 } };
    float (*s_aoQuad)[6] = s_aoQuadRing[gx2.swapCount & 1];
    for (unsigned i = 0; i < 6; i++) {
        s_aoQuad[i][0] = q[i][0]; s_aoQuad[i][1] = q[i][1];
        s_aoQuad[i][2] = 0.0f; s_aoQuad[i][3] = 1.0f;
        s_aoQuad[i][4] = 0.5f; s_aoQuad[i][5] = 0.5f;
    }
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
                  s_aoQuad, sizeof(s_aoQuadRing[0]));
    GX2SetContextState(gx2.contextState);
    GX2SetColorBuffer(&gx2.auxOwnCbuf[w], GX2_RENDER_TARGET_0);
    GX2SetViewport(0.0f, 0.0f, (float)vw, (float)vh, 0.0f, 1.0f);
    GX2SetScissor(0, ry0, vw, ry1 - ry0);
    GX2SetFetchShader(&gx2.blitFetch);
    GX2SetVertexShader(gx2.blitVS);
    GX2SetPixelShader(gx2.blitPS);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
    GX2SetBlendControl(GX2_RENDER_TARGET_0,
                       GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                       GX2_BLEND_COMBINE_MODE_ADD, GX2_DISABLE,
                       GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
                       GX2_BLEND_COMBINE_MODE_ADD);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xFF, GX2_DISABLE, GX2_ENABLE);
    GX2SetDepthStencilControl(GX2_DISABLE, GX2_DISABLE,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_DISABLE, GX2_DISABLE,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP);
    GX2SetPixelTexture(&s_aoZeroTex, gx2.blitTexLoc);
    GX2SetPixelSampler(&gx2.samplerBlit, gx2.blitTexLoc);
    GX2SetAttribBuffer(0, sizeof(s_aoQuadRing[0]), 24, (void *)s_aoQuad);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
    GX2SetScissor(0, 0, vw, vh);
    return true;
}

static void gx2_auxown_swap(void) {
    if (!gx2.auxOwnData[0] || !gx2.auxActive) return;
    bool aoGpuDone = false;
    if (gx2.auxOwnReset && gx2.auxOwnRstY1 > gx2.auxOwnRstY0) {
        const unsigned vw = gx2.auxOwnGW, vh = gx2.auxOwnGH;
        const unsigned ry0 = gx2.auxOwnRstY0;
        const unsigned ry1 = gx2.auxOwnRstY1 < vh ? gx2.auxOwnRstY1 : vh;
        const size_t mstride = vw / 8 + 1;
        if (vw && vh && ry1 > ry0 &&
            gx2_auxown_rows_full(ry0, ry1, vw, mstride) &&
            gx2_auxown_gpu_reset(gx2.auxOwnIdx ^ 1, ry0, ry1, vw, vh)) {
            memset(gx2.auxOwnReset + (size_t)ry0 * mstride, 0,
                   (size_t)(ry1 - ry0) * mstride);
            gx2.auxOwnRstY0 = gx2.auxOwnRstY1 = 0;
            aoGpuDone = true;
        }
    }
    if (!aoGpuDone && gx2.auxOwnReset && gx2.auxOwnRstY1 > gx2.auxOwnRstY0) {
        const uint64_t sub = (uint64_t)GX2GetLastSubmittedTimeStamp();
        const OSTime deadline = OSGetTime() + OSMillisecondsToTicks(50);
        while ((uint64_t)GX2GetRetiredTimeStamp() < sub && OSGetTime() < deadline)
            GX2Flush();
    }
    const unsigned w = gx2.auxOwnIdx ^ 1;
    bool cpuWrote = false;
    if (gx2.auxOwnReset) {
        const unsigned vw = gx2.auxOwnGW, vh = gx2.auxOwnGH;
        if (vw && vh) {
            uint8_t *img = (uint8_t *)gx2.auxOwnData[w];
            const size_t mstride = vw / 8 + 1;
            const unsigned ry0 = gx2.auxOwnRstY0;
            const unsigned ry1 = gx2.auxOwnRstY1 < vh ? gx2.auxOwnRstY1 : vh;
            for (unsigned y = ry0; y < ry1; y++) {
                uint8_t *mrow = gx2.auxOwnReset + (size_t)y * mstride;
                uint8_t *irow = img + (size_t)y * gx2.auxOwnPitch;
                for (unsigned b = 0; b < mstride; b++) {
                    const unsigned m = mrow[b];
                    if (!m) continue;
                    const unsigned xb = b << 3;
                    if (m == 0xffu && xb + 8 <= vw) {
                        memset(irow + xb, 0, 8);
                    } else {
                        for (unsigned k = 0; k < 8 && xb + k < vw; k++)
                            if (m & (1u << k)) irow[xb + k] = 0;
                    }
                }
                memset(mrow, 0, mstride);
                cpuWrote = true;
            }
        }
        gx2.auxOwnRstY0 = gx2.auxOwnRstY1 = 0;
    }
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_TEXTURE |
                                      GX2_INVALIDATE_MODE_COLOR_BUFFER |
                                      (cpuWrote ? GX2_INVALIDATE_MODE_CPU : 0)),
                  gx2.auxOwnData[w], gx2.auxOwnCbuf[w].surface.imageSize);
    gx2.auxOwnIdx = w;
    gx2.auxOwnDirty = false;
}

static bool gx2_lfb_cstex_ensure(unsigned int idx, unsigned int w,
                                 unsigned int h) {
    if (gx2.lfbShad[idx].cs && gx2.lfbShad[idx].csMask &&
        gx2.lfbShad[idx].csTex.surface.width == w &&
        gx2.lfbShad[idx].csTex.surface.height == h &&
        gx2.lfbShad[idx].csMaskTex.surface.width == w &&
        gx2.lfbShad[idx].csMaskTex.surface.height == h)
        return true;
    gx2_drain_before_free(gx2.lfbShad[idx].cs ? (const void *)gx2.lfbShad[idx].cs
                                              : (const void *)gx2.lfbShad[idx].csMask);
    free(gx2.lfbShad[idx].cs);
    free(gx2.lfbShad[idx].csMask);
    gx2.lfbShad[idx].cs = NULL;
    gx2.lfbShad[idx].csMask = NULL;
    GX2Texture *tex = &gx2.lfbShad[idx].csTex;
    memset(tex, 0, sizeof(*tex));
    tex->surface.dim       = GX2_SURFACE_DIM_TEXTURE_2D;
    tex->surface.width     = w;
    tex->surface.height    = h;
    tex->surface.depth     = 1;
    tex->surface.mipLevels = 1;
    tex->surface.format    = GX2_SURFACE_FORMAT_UNORM_R16;
    tex->surface.aa        = GX2_AA_MODE1X;
    tex->surface.use       = GX2_SURFACE_USE_TEXTURE;
    tex->surface.tileMode  = GX2_TILE_MODE_LINEAR_ALIGNED;
    tex->viewNumMips   = 1;
    tex->viewNumSlices = 1;
    tex->compMap = GX2_COMP_MAP(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                              GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    GX2CalcSurfaceSizeAndAlignment(&tex->surface);
    gx2.lfbShad[idx].cs =
        (uint16_t *)memalign(tex->surface.alignment, tex->surface.imageSize);
    if (!gx2.lfbShad[idx].cs) return false;
    memset(gx2.lfbShad[idx].cs, 0, tex->surface.imageSize);
    tex->surface.image = gx2.lfbShad[idx].cs;
    GX2InitTextureRegs(tex);
    gx2.lfbShad[idx].csPitch = (int)tex->surface.pitch;
    GX2Texture *mtex = &gx2.lfbShad[idx].csMaskTex;
    memset(mtex, 0, sizeof(*mtex));
    mtex->surface.dim       = GX2_SURFACE_DIM_TEXTURE_2D;
    mtex->surface.width     = w;
    mtex->surface.height    = h;
    mtex->surface.depth     = 1;
    mtex->surface.mipLevels = 1;
    mtex->surface.format    = GX2_SURFACE_FORMAT_UNORM_R8;
    mtex->surface.aa        = GX2_AA_MODE1X;
    mtex->surface.use       = GX2_SURFACE_USE_TEXTURE;
    mtex->surface.tileMode  = GX2_TILE_MODE_LINEAR_ALIGNED;
    mtex->viewNumMips   = 1;
    mtex->viewNumSlices = 1;
    mtex->compMap = GX2_COMP_MAP(GX2_SQ_SEL_X, GX2_SQ_SEL_0,
                               GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    GX2CalcSurfaceSizeAndAlignment(&mtex->surface);
    gx2.lfbShad[idx].csMask =
        (uint8_t *)memalign(mtex->surface.alignment, mtex->surface.imageSize);
    if (!gx2.lfbShad[idx].csMask) {
        free(gx2.lfbShad[idx].cs); gx2.lfbShad[idx].cs = NULL;
        return false;
    }
    memset(gx2.lfbShad[idx].csMask, 0, mtex->surface.imageSize);
    mtex->surface.image = gx2.lfbShad[idx].csMask;
    GX2InitTextureRegs(mtex);
    gx2.lfbShad[idx].csMaskPitch = (int)mtex->surface.pitch;
    return true;
}

static bool gx2_lfb_back_ensure(unsigned int w, unsigned int h) {
    if (gx2.lfbShad[0].cs && gx2.lfbBackW == w && gx2.lfbBackH == h)
        return true;
    memset(s_cfillPend, 0, sizeof(s_cfillPend));
    for (int i = 0; i < 3; i++) {
        free(gx2.lfbShad[i].pmask);
        free(gx2.lfbShad[i].dmask);
        free(gx2.lfbShad[i].cmask);
        gx2.lfbShad[i].pmask = (uint8_t *)calloc((size_t)h * (w / 8 + 1), 1);
        gx2.lfbShad[i].dmask = (uint8_t *)calloc((size_t)h * (w / 8 + 1), 1);
        gx2.lfbShad[i].cmask = (uint8_t *)calloc((size_t)h * (w / 8 + 1), 1);
        if (!gx2_lfb_cstex_ensure((unsigned)i, w, h)) {
            for (int j = 0; j < 3; j++) {
                free(gx2.lfbShad[j].pmask); gx2.lfbShad[j].pmask = NULL;
                free(gx2.lfbShad[j].dmask); gx2.lfbShad[j].dmask = NULL;
                free(gx2.lfbShad[j].cmask); gx2.lfbShad[j].cmask = NULL;
            }
            gx2.lfbBackW = gx2.lfbBackH = 0;
            return false;
        }
        gx2.lfbShad[i].pending = false;
        gx2.lfbShad[i].dbx0 = -1;
        gx2.lfbShad[i].npix = 0;
        gx2.lfbShad[i].cpix = 0;
    }
    gx2.lfbBackW = w;
    gx2.lfbBackH = h;
    return true;
}

static void gx2_lfb_composite(GX2ColorBuffer *cbuf, unsigned int idx,
                              const uint16_t *cs,
                              int csPitch,
                              const uint8_t *mask,
                              const uint8_t *skip, uint8_t *acc,
                              unsigned ry0, unsigned ry1,
                              unsigned rxb0, unsigned rxb1) {
    const unsigned aw = gx2.lfbBackW, ah = gx2.lfbBackH;
    const unsigned vw = gx2.width < aw ? gx2.width : aw;
    const unsigned vh = gx2.height < ah ? gx2.height : ah;
    if (!vw || !vh) return;
    gx2_colour_fill_materialize(idx);
    if (vw > cbuf->surface.width || vh > cbuf->surface.height) return;
    uint8_t *base = (uint8_t *)cbuf->surface.image;
    const size_t stride = (size_t)cbuf->surface.pitch * 4;
    const unsigned rowB = aw / 8 + 1;
    if (ry1 >= vh) ry1 = vh - 1;
    if (rxb1 >= rowB) rxb1 = rowB - 1;
    if (ry0 > ry1 || rxb0 > rxb1) return;
    unsigned newbits = 0;
    int x0 = -1, y0 = -1, x1 = 0, y1 = 0;
    for (unsigned y = ry0; y <= ry1; y++) {
        const uint8_t *mrow = mask + (size_t)y * rowB;
        const uint16_t *csrow = cs + (size_t)y * (unsigned)csPitch;
        const uint8_t *krow = skip ? skip + (size_t)y * rowB : NULL;
        uint8_t *arow = acc ? acc + (size_t)y * rowB : NULL;
        uint8_t *drow = base + (size_t)y * stride;
        for (unsigned xb = rxb0; xb <= rxb1; xb++) {
            uint8_t eff = mrow[xb];
            if (krow) eff &= (uint8_t)~krow[xb];
            if (!eff) continue;
            const unsigned xs = xb * 8;
            if (xs >= vw) break;
            const unsigned xe = (xs + 8 <= vw) ? xs + 8 : vw;
            for (unsigned x = xs; x < xe; x++) {
                if (!(eff & (1u << (x & 7)))) continue;
                const uint32_t v =
                    __builtin_bswap16((UINT16)csrow[x]);
                const uint32_t r = (v >> 11) & 31,
                               g = (v >> 5) & 63, b = v & 31;
                *(uint32_t *)(drow + (size_t)x * 4) =
                    (((r << 3) | (r >> 2)) << 24) |
                    (((g << 2) | (g >> 4)) << 16) |
                    (((b << 3) | (b >> 2)) << 8) | 0xffu;
                if (x0 < 0) { x0 = (int)x; y0 = (int)y; }
                x1 = (int)x; y1 = (int)y;
            }
            if (arow) {
                const uint8_t nv = (uint8_t)(eff & ~arow[xb]);
                if (nv) { arow[xb] |= eff; newbits += __builtin_popcount(nv); }
            }
        }
    }
    if (acc) gx2.lfbShad[idx].cpix += newbits;
    if (x0 >= 0) {
        gx2_lfb_mark(idx, x0, y0);
        gx2_lfb_mark(idx, x1, y1);
    }
}

static void gx2_lfb_underlay(unsigned int idx);
static void gx2_lfb_commit_pre(void) {
    if (s_dirfFoldEpoch != s_dirfEpoch)
        lfb_direct_sync();
    gx2_lfb_seed_gaps();
    const unsigned idx =
        (gx2.vstate && gx2.vstate->fbi.frontbuf < 3) ?
        gx2.vstate->fbi.frontbuf : 1;
    gx2_lfb_underlay(idx);
}

static void gx2_lfb_commit_back(void) {
    if (s_dirfFoldEpoch != s_dirfEpoch)
        lfb_direct_sync();
    gx2_lfb_seed_gaps();
    const unsigned idx =
        (gx2.vstate && gx2.vstate->fbi.frontbuf < 3) ?
        gx2.vstate->fbi.frontbuf : 1;
    const size_t mbytes =
        (size_t)gx2.lfbBackH * (gx2.lfbBackW / 8 + 1);
    for (unsigned s = 0; s < 3; s++) {
        if (s == idx) continue;
        if (!gx2.lfbShad[s].pending) continue;
        uint8_t *pm = gx2.lfbShad[s].pmask;
        uint8_t *dm = gx2.lfbShad[s].dmask;
        if (!pm || !dm) continue;
        for (size_t b = 0; b < mbytes; b++) {
            const uint8_t nv = (uint8_t)(dm[b] & ~pm[b]);
            if (nv) {
                pm[b] |= dm[b];
                gx2.lfbShad[s].npix += (unsigned)__builtin_popcount(nv);
            }
            dm[b] = 0;
        }
        gx2.lfbShad[s].pending = false;
        gx2.lfbShad[s].dbx0 = -1;
    }
    if (!gx2.lfbShad[idx].pending) return;
    gx2.lfbShad[idx].pending = false;
    GX2ColorBuffer *cbuf = gx2_lfb_cbuf(idx);
    if (!cbuf) return;
    gx2.lfbSyncedN = 0;
    gx2_lfb_sync(cbuf);
    {
        const int dx0 = gx2.lfbShad[idx].dbx0, dx1 = gx2.lfbShad[idx].dbx1;
        const int dy0 = gx2.lfbShad[idx].dby0, dy1 = gx2.lfbShad[idx].dby1;
        gx2_lfb_composite(cbuf, idx,
                          gx2.lfbShad[idx].cs,
                          gx2.lfbShad[idx].csPitch,
                          gx2.lfbShad[idx].dmask, NULL,
                          gx2.lfbShad[idx].cmask,
                          (unsigned)(dy0 < 0 ? 0 : dy0),
                          (unsigned)(dy1 < 0 ? 0 : dy1),
                          (unsigned)(dx0 < 0 ? 0 : dx0 >> 3),
                          (unsigned)(dx1 < 0 ? 0 : dx1 >> 3));
        if (dy0 >= 0)
            memset(gx2.lfbShad[idx].dmask +
                   (size_t)dy0 * (gx2.lfbBackW / 8 + 1), 0,
                   (size_t)(dy1 - dy0 + 1) * (gx2.lfbBackW / 8 + 1));
        gx2.lfbShad[idx].dbx0 = -1;
        s_lfbDrawTag++;
    }
}

static void gx2_lfb_underlay(unsigned int idx) {
    if (idx >= 3 || !gx2.lfbShad[idx].pending) return;
    GX2ColorBuffer *cbuf = gx2_lfb_cbuf(idx);
    if (!cbuf) return;
    const int dx0 = gx2.lfbShad[idx].dbx0, dx1 = gx2.lfbShad[idx].dbx1;
    const int dy0 = gx2.lfbShad[idx].dby0, dy1 = gx2.lfbShad[idx].dby1;
    const size_t mstride = gx2.lfbBackW / 8 + 1;
    bool gpu = dx0 >= 0 && gx2.lfbShad[idx].cs &&
               gx2.lfbShad[idx].csMask &&
               gx2.lfbShad[idx].csPitch == (int)gx2.lfbBackW;
    if (gpu && s_lfbDrawTag > 255) {
        if (gx2.vertexCount > 0) {
            s_flushForUnderlay = true;
            gx2_flush_batches(false);
            s_flushForUnderlay = false;
        }
        gx2_lfb_sync(cbuf);
        for (int i = 0; i < 3; i++) {
            if (!gx2.lfbShad[i].csMask) continue;
            const int mp = gx2.lfbShad[i].csMaskPitch;
            host_zero(gx2.lfbShad[i].csMask,
                      (size_t)gx2.lfbBackH * mp);
            GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_TEXTURE |
                                            GX2_INVALIDATE_MODE_CPU),
                          gx2.lfbShad[i].csMask,
                          (size_t)gx2.lfbBackH * mp);
        }
        s_lfbDrawTag = 1;
        gpu = false;
    }
    if (gpu && (gx2.batchCount >= MAX_BATCHES ||
                s_lfbQuadUsed >= LFBQ_RING)) {
        gpu = false;
    }
    if (gpu) {
        const unsigned slot = s_lfbQuadUsed++;
        VoodooBatch *qb = &gx2.batches[gx2.batchCount++];
        memset(qb, 0, sizeof(*qb));
        qb->lfbQuad    = 1;
        qb->drawBufIdx = (UINT8)idx;
        qb->lfbTag     = (UINT8)(s_lfbDrawTag & 0xFFu);
        qb->lfbSlot    = (UINT16)slot;
        qb->lfbFrame   = (UINT8)gx2.frameSlot;
        qb->lfbX0 = (int16_t)dx0; qb->lfbX1 = (int16_t)dx1;
        qb->lfbY0 = (int16_t)dy0; qb->lfbY1 = (int16_t)dy1;
        const unsigned bw = gx2.lfbBackW, bh = gx2.lfbBackH;
        const float iw = 2.0f / (float)bw, ih = 2.0f / (float)bh;
        const float x0 = dx0 * iw - 1.0f, x1 = (dx1 + 1) * iw - 1.0f;
        const float y0 = 1.0f - dy0 * ih, y1 = 1.0f - (dy1 + 1) * ih;
        const float u0 = dx0 * iw * 0.5f, u1 = (dx1 + 1) * iw * 0.5f;
        const float v0 = dy0 * ih * 0.5f, v1 = (dy1 + 1) * ih * 0.5f;
        float *qv = s_lfbQuadVerts[gx2.frameSlot][slot];
        qv[0]=x0; qv[1]=y0; qv[2]=0; qv[3]=1; qv[4]=u0; qv[5]=v0;
        qv[6]=x1; qv[7]=y1; qv[8]=0; qv[9]=1; qv[10]=u1; qv[11]=v1;
        qv[12]=x1; qv[13]=y0; qv[14]=0; qv[15]=1; qv[16]=u1; qv[17]=v0;
        qv[18]=x0; qv[19]=y0; qv[20]=0; qv[21]=1; qv[22]=u0; qv[23]=v0;
        qv[24]=x0; qv[25]=y1; qv[26]=0; qv[27]=1; qv[28]=u0; qv[29]=v1;
        qv[30]=x1; qv[31]=y1; qv[32]=0; qv[33]=1; qv[34]=u1; qv[35]=v1;
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
                      qv, LFBQ_VERT_FLOATS * 4);
        {
            const uint8_t qt = (uint8_t)(s_lfbDrawTag & 0xFFu);
            uint8_t *csm = gx2.lfbShad[idx].csMask;
            const int mp = gx2.lfbShad[idx].csMaskPitch;
            for (int y = dy0; y <= dy1; y++) {
                const uint8_t *mrow =
                    gx2.lfbShad[idx].dmask + (size_t)y * mstride;
                uint8_t *trow = csm + (size_t)y * mp;
                for (int xb = dx0 >> 3; xb <= dx1 >> 3; xb++) {
                    unsigned m = mrow[xb];
                    while (m) {
                        const unsigned bit = (unsigned)__builtin_ctz(m);
                        m &= m - 1;
                        const int x = (xb << 3) + (int)bit;
                        trow[x] = qt;
                    }
                }
            }
        }
        for (int y = dy0; y <= dy1; y++) {
            uint8_t *arow = gx2.lfbShad[idx].cmask + (size_t)y * mstride;
            const uint8_t *mrow =
                gx2.lfbShad[idx].dmask + (size_t)y * mstride;
            for (int xb = dx0 >> 3; xb <= dx1 >> 3; xb++) {
                gx2.lfbShad[idx].cpix +=
                    __builtin_popcount((unsigned)(mrow[xb] & ~arow[xb]));
                arow[xb] |= mrow[xb];
            }
        }
        memset(gx2.lfbShad[idx].dmask + (size_t)dy0 * mstride, 0,
               (size_t)(dy1 - dy0 + 1) * mstride);
    } else {
        if (gx2.vertexCount > 0) {
            s_flushForUnderlay = true;
            gx2_flush_batches(false);
            s_flushForUnderlay = false;
        }
        gx2_lfb_sync(cbuf);
        gx2_lfb_composite(cbuf, idx,
                          gx2.lfbShad[idx].cs,
                          gx2.lfbShad[idx].csPitch,
                          gx2.lfbShad[idx].dmask, NULL,
                          gx2.lfbShad[idx].cmask,
                          (unsigned)(dy0 < 0 ? 0 : dy0),
                          (unsigned)(dy1 < 0 ? 0 : dy1),
                          (unsigned)(dx0 < 0 ? 0 : dx0 >> 3),
                          (unsigned)(dx1 < 0 ? 0 : dx1 >> 3));
        if (dy0 >= 0)
            memset(gx2.lfbShad[idx].dmask + (size_t)dy0 * mstride, 0,
                   (size_t)(dy1 - dy0 + 1) * mstride);
        gx2_lfb_flush();
    }
    gx2.lfbShad[idx].dbx0 = -1;
    gx2.lfbShad[idx].pending = false;
    s_lfbDrawTag++;
}

static void gx2_lfb_restore_back(void) {
    voodoo_lfb_direct_fold_dirty_now();
    const unsigned idx =
        (gx2.vstate && gx2.vstate->fbi.backbuf < 3) ?
        gx2.vstate->fbi.backbuf : 0;
    if (!gx2.lfbShad[idx].npix) return;
    if (gx2.lfbShad[idx].cpix >= gx2.lfbShad[idx].npix) return;
    GX2ColorBuffer *cbuf = gx2_lfb_cbuf(idx);
    if (!cbuf) return;
    if (gx2.lfbShad[idx].cs && gx2.lfbShad[idx].csMask &&
        gx2.lfbShad[idx].dmask && gx2.lfbShad[idx].cmask) {
        const unsigned bw = gx2.lfbBackW, bh = gx2.lfbBackH;
        const size_t ms = bw / 8 + 1;
        uint8_t *pm = gx2.lfbShad[idx].pmask;
        uint8_t *dm = gx2.lfbShad[idx].dmask;
        const uint8_t *cm = gx2.lfbShad[idx].cmask;
        const uint8_t tag = (uint8_t)(s_lfbDrawTag & 0xFFu);
        int bx0 = gx2.lfbShad[idx].dbx0, bx1 = gx2.lfbShad[idx].dbx1;
        int by0 = gx2.lfbShad[idx].dby0, by1 = gx2.lfbShad[idx].dby1;
        unsigned marked = 0;
        for (unsigned y = 0; y < bh; y++) {
            const size_t row = (size_t)y * ms;
            uint8_t *csm = gx2.lfbShad[idx].csMask +
                           (size_t)y * gx2.lfbShad[idx].csMaskPitch;
            for (unsigned b = 0; b < ms; b++) {
                const uint8_t r = (uint8_t)(pm[row + b] & ~cm[row + b]);
                if (!r) continue;
                dm[row + b] |= r;
                for (unsigned k = 0; k < 8; k++) {
                    if (!(r & (1u << k))) continue;
                    const unsigned x = b * 8 + k;
                    if (x >= bw) break;
                    csm[x] = tag;
                    marked++;
                    if (bx0 < 0) { bx0 = bx1 = (int)x; by0 = by1 = (int)y; }
                    else {
                        if ((int)x < bx0) bx0 = (int)x;
                        if ((int)x > bx1) bx1 = (int)x;
                        if ((int)y < by0) by0 = (int)y;
                        if ((int)y > by1) by1 = (int)y;
                    }
                }
            }
        }
        if (!marked) return;
        gx2.lfbShad[idx].dbx0 = bx0; gx2.lfbShad[idx].dbx1 = bx1;
        gx2.lfbShad[idx].dby0 = by0; gx2.lfbShad[idx].dby1 = by1;
        gx2.lfbShad[idx].pending = true;
        gx2_lfb_underlay(idx);
        return;
    }
    gx2_lfb_sync(cbuf);
    gx2_lfb_composite(cbuf, idx,
                      gx2.lfbShad[idx].cs,
                      gx2.lfbShad[idx].csPitch,
                      gx2.lfbShad[idx].pmask,
                      gx2.lfbShad[idx].cmask,
                      gx2.lfbShad[idx].cmask,
                      0, gx2.lfbBackH - 1, 0, gx2.lfbBackW / 8);
    gx2_lfb_flush();
}

static void lfbdir_dither(UINT32 fbzm, int x, const UINT8 *dith_lookup,
                          int *r, int *g, int *b) {
    if (FBZMODE_ENABLE_DITHERING(fbzm)) {
        const UINT8 *dith = &dith_lookup[(x & 3) << 1];
        const int r5 = dith[(*r << 3) + 0];
        const int g6 = dith[(*g << 3) + 1];
        const int b5 = dith[*b << 3];
        *r = (r5 << 3) | (r5 >> 2);
        *g = (g6 << 2) | (g6 >> 4);
        *b = (b5 << 3) | (b5 >> 2);
    }
}

static inline UINT16 lfbdir_pack565(int r, int g, int b) {
    return (UINT16)((((UINT32)r >> 3) << 11) | (((UINT32)g >> 2) << 5) |
                    ((UINT32)b >> 3));
}

bool voodoo_lfb_direct_active(void) {
    return gx2.initialized && gx2.vstate && gx2.vstate->active &&
           Voodoo_LfbStage();
}

static unsigned lfbdir_row_window(const voodoo_state *vs, UINT32 lfm,
                                  unsigned vh, unsigned *nrows) {
    unsigned rows = vh + 4;
    if (rows > 1024) rows = 1024;
    *nrows = rows;
    if (LFBMODE_Y_ORIGIN(lfm))
        return (unsigned)((vs->fbi.yorigin - (int)rows + 2) & 1023);
    return 0;
}

#define LFBDIR_POISON 0xA5A5A5A5u
struct lfbdir_ctx {
    UINT32 *st; UINT32 *sn; voodoo_state *vs;
    UINT32 lfm, fbzm; bool simple; unsigned destbuf, idx;
    unsigned vw, vh, rowpx; size_t rowB;
    UINT16 *dest; UINT32 dmax;
    unsigned changedPx; bool staged; bool drain;
};

static bool lfbdir_ctx_init(lfbdir_ctx *c) {
    if (!voodoo_lfb_direct_active()) return false;
    c->st = (UINT32 *)Voodoo_LfbStage();
    c->sn = (UINT32 *)Voodoo_LfbSnap();
    c->vs = gx2.vstate;
    c->lfm = c->vs->reg[lfbMode].u;
    c->fbzm = c->vs->reg[fbzMode].u;
    c->destbuf = (unsigned)LFBMODE_WRITE_BUFFER_SELECT(c->lfm);
    c->simple =
        !LFBMODE_BYTE_SWIZZLE_WRITES(c->lfm) &&
        !LFBMODE_WORD_SWAP_WRITES(c->lfm) &&
        !LFBMODE_ENABLE_PIXEL_PIPELINE(c->lfm) &&
        LFBMODE_WRITE_FORMAT(c->lfm) == 0 &&
        !(LFBMODE_RGBA_LANES(c->lfm) & 1) &&
        c->destbuf < 2;
    c->rowpx = c->vs->fbi.rowpixels ? c->vs->fbi.rowpixels : 640;
    c->idx = (c->destbuf == 1) ? 1 : 0;
    {
        const unsigned i = (c->destbuf == 1) ?
            c->vs->fbi.backbuf : c->vs->fbi.frontbuf;
        if (i < 3) c->idx = i;
    }
    c->vw = gx2.width; c->vh = gx2.height;
    if (!gx2_lfb_back_ensure(c->vw, c->vh)) return false;
    c->rowB = c->vw / 8 + 1;
    c->changedPx = 0;
    c->staged = false;
    c->drain = false;
    c->dest = NULL;
    c->dmax = 0;
    return true;
}

static bool lfbdir_ctx_init_drain(lfbdir_ctx *c, voodoo_state *vs) {
    c->st = (UINT32 *)Voodoo_LfbStage();
    c->sn = (UINT32 *)Voodoo_LfbSnap();
    if (!c->st || !c->sn || !vs || !vs->fbi.ram) return false;
    c->vs = vs;
    c->lfm = vs->reg[lfbMode].u;
    c->fbzm = vs->reg[fbzMode].u;
    c->destbuf = (unsigned)LFBMODE_WRITE_BUFFER_SELECT(c->lfm);
    c->simple =
        !LFBMODE_BYTE_SWIZZLE_WRITES(c->lfm) &&
        !LFBMODE_WORD_SWAP_WRITES(c->lfm) &&
        !LFBMODE_ENABLE_PIXEL_PIPELINE(c->lfm) &&
        LFBMODE_WRITE_FORMAT(c->lfm) == 0 &&
        !(LFBMODE_RGBA_LANES(c->lfm) & 1) &&
        c->destbuf < 2;
    c->rowpx = vs->fbi.rowpixels ? vs->fbi.rowpixels : 640;
    c->idx = (c->destbuf == 1) ? 1 : 0;
    {
        const unsigned i = (c->destbuf == 1) ?
            vs->fbi.backbuf : vs->fbi.frontbuf;
        if (i < 3) c->idx = i;
    }
    c->vw = vs->fbi.width  ? vs->fbi.width  : 640;
    c->vh = vs->fbi.height ? vs->fbi.height : 480;
    c->rowB = c->vw / 8 + 1;
    c->changedPx = 0;
    c->staged = false;
    c->drain = true;
    c->dest = NULL;
    c->dmax = 0;
    if (c->destbuf < 2) {
        const unsigned b = (c->destbuf == 0) ? vs->fbi.frontbuf
                                           : vs->fbi.backbuf;
        c->dest = (UINT16 *)(vs->fbi.ram + vs->fbi.rgboffs[b]);
        c->dmax = (vs->fbi.mask + 1 - vs->fbi.rgboffs[b]) / 2;
    }
    return true;
}

static inline void lfbdir_px_span(lfbdir_ctx *c, UINT32 sraw, UINT32 d,
                                  int x, int scry,
                                  const UINT8 *dl, size_t mrow);

static inline void lfbdir_dword(lfbdir_ctx *c, unsigned i) {
    const UINT32 sraw = c->st[i];
    if (sraw == LFBDIR_POISON) return;
    const UINT32 old = c->sn[i];
    UINT32 d = 0, m = 0;
    for (int p = 0; p < 2; p++) {
        const UINT32 pw = (sraw >> ((1 - p) * 16)) & 0xffffu;
        if (pw == 0xA5A5u) { d |= old & (0xffffu << (p * 16)); continue; }
        const UINT32 lo = (sraw >> ((3 - p * 2) * 8)) & 0xffu;
        const UINT32 hi = (sraw >> ((2 - p * 2) * 8)) & 0xffu;
        d |= (lo | (hi << 8)) << (p * 16);
        m |= 0xffffu << (p * 16);
    }
    c->sn[i] = d;
    c->st[i] = LFBDIR_POISON;
    if (!c->simple) {
        voodoo_w(0x100000u + i, d, m);
        return;
    }
    const unsigned po = i * 2;
    const int x = (int)(po & 0x3ff);
    const int y = (int)((po >> 10) & 0x3ff);
    int scry = y;
    if (LFBMODE_Y_ORIGIN(c->lfm)) scry = (int)((c->vs->fbi.yorigin - y) & 0x3ff);
    if ((unsigned)scry >= c->vh) return;
    lfbdir_px_span(c, sraw, d, x, scry,
                   voodoo_dither_lookup(c->fbzm, y),
                   (size_t)scry * c->rowB);
}

static inline void lfbdir_px_span(lfbdir_ctx *c, UINT32 sraw, UINT32 d,
                                  int x, int scry,
                                  const UINT8 *dl, size_t mrow) {
    if (!c->drain) {
        bool any = false;
        for (int p = 0; p < 2; p++)
            if (((sraw >> ((1 - p) * 16)) & 0xffffu) != 0xA5A5u &&
                (unsigned)(x + p) < c->vw) { any = true; break; }
        if (any) {
            gx2_colour_fill_materialize(c->idx);
            auto &sh = gx2.lfbShad[c->idx];
            UINT16 * const cs = sh.cs + (size_t)scry * sh.csPitch;
            uint8_t * const csm = sh.csMask + (size_t)scry * sh.csMaskPitch;
            uint8_t * const pm = sh.pmask;
            uint8_t * const dm = sh.dmask;
            uint8_t * const cm = sh.cmask;
            const uint8_t tag = (uint8_t)(s_lfbDrawTag & 0xFFu);
            int dbx0 = sh.dbx0, dbx1 = sh.dbx1, dby0 = sh.dby0, dby1 = sh.dby1;
            unsigned npixAdd = 0, cpixSub = 0, changed = 0;
            for (int p = 0; p < 2; p++) {
                const UINT32 pw = (sraw >> ((1 - p) * 16)) & 0xffffu;
                if (pw == 0xA5A5u) continue;
                const int px = x + p;
                if ((unsigned)px >= c->vw) continue;
                int sr, sg, sb;
                EXTRACT_565_TO_888(d >> (p * 16), sr, sg, sb);
                lfbdir_dither(c->fbzm, px, dl, &sr, &sg, &sb);
                cs[px] = (UINT16)__builtin_bswap16(
                    (UINT16)(((UINT32)sr >> 3 << 11) |
                             ((UINT32)sg >> 2 << 5) | ((UINT32)sb >> 3)));
                csm[px] = tag;
                const size_t mb = mrow + ((size_t)px >> 3);
                const uint8_t mbit = (uint8_t)(1u << ((unsigned)px & 7));
                if (!(pm[mb] & mbit)) npixAdd++;
                pm[mb] |= mbit;
                dm[mb] |= mbit;
                if (dbx0 < 0) { dbx0 = dbx1 = px; dby0 = dby1 = scry; }
                else {
                    if (px < dbx0) dbx0 = px;
                    if (px > dbx1) dbx1 = px;
                    if (scry < dby0) dby0 = scry;
                    if (scry > dby1) dby1 = scry;
                }
                if (cm && (cm[mb] & mbit)) { cm[mb] &= (uint8_t)~mbit; cpixSub++; }
                changed++;
            }
            sh.dbx0 = dbx0; sh.dbx1 = dbx1; sh.dby0 = dby0; sh.dby1 = dby1;
            sh.npix += npixAdd;
            sh.cpix -= cpixSub;
            c->changedPx += changed;
        }
        c->staged = true;
        return;
    }
    for (int p = 0; p < 2; p++) {
        const UINT32 pw = (sraw >> ((1 - p) * 16)) & 0xffffu;
        if (pw == 0xA5A5u) continue;
        const int px = x + p;
        if ((unsigned)px >= c->vw) continue;
        int sr, sg, sb;
        EXTRACT_565_TO_888(d >> (p * 16), sr, sg, sb);
        lfbdir_dither(c->fbzm, px, dl, &sr, &sg, &sb);
        if (c->dest) {
            const UINT32 bufoffs =
                (UINT32)scry * c->rowpx + (UINT32)px;
            if (bufoffs < c->dmax)
                c->dest[bufoffs] =
                    lfbdir_pack565(sr, sg, sb);
        }
        voodoo_ogl_lfb_gapmark(c->idx, (unsigned)px,
                               (unsigned)scry, c->vw, c->vh);
        c->changedPx++;
    }
    c->staged = true;
}

static inline void lfbdir_dword_simple(lfbdir_ctx *c, unsigned i, int x,
                                       int scry, bool onscr,
                                       const UINT8 *dl, size_t mrow) {
    const UINT32 sraw = c->st[i];
    if (sraw == LFBDIR_POISON) return;
    const UINT32 old = c->sn[i];
    UINT32 d;
    if (!((sraw & 0xffu) == 0xA5u || ((sraw >> 8) & 0xffu) == 0xA5u ||
          ((sraw >> 16) & 0xffu) == 0xA5u ||
          ((sraw >> 24) & 0xffu) == 0xA5u)) {
        d = __builtin_bswap32(sraw);
    } else {
        d = 0;
        for (int p = 0; p < 2; p++) {
            const UINT32 pw = (sraw >> ((1 - p) * 16)) & 0xffffu;
            if (pw == 0xA5A5u) { d |= old & (0xffffu << (p * 16)); continue; }
            const UINT32 lo = (sraw >> ((3 - p * 2) * 8)) & 0xffu;
            const UINT32 hi = (sraw >> ((2 - p * 2) * 8)) & 0xffu;
            d |= (lo | (hi << 8)) << (p * 16);
        }
    }
    c->sn[i] = d;
    c->st[i] = LFBDIR_POISON;
    if (onscr) lfbdir_px_span(c, sraw, d, x, scry, dl, mrow);
}

static void lfbdir_done(lfbdir_ctx *c, bool underlay) {
    if (!c->staged) return;
    gx2.lfbShad[c->idx].pending = true;
    c->vs->reg[fbiPixelsOut].u += c->changedPx;
    if (underlay && c->destbuf == 0) gx2_lfb_underlay(c->idx);
}

static inline bool lfbdir_row_clean(const UINT32 *a, unsigned dwords) {
    const uint64_t *a64 = (const uint64_t *)a;
    const uint64_t po = (uint64_t)LFBDIR_POISON |
                        ((uint64_t)LFBDIR_POISON << 32);
    for (unsigned q = 0; q < (dwords >> 1); q++)
        if (a64[q] != po) return false;
    return !(dwords & 1) || a[dwords - 1] == LFBDIR_POISON;
}

static inline bool lfbdir_group4_simple(lfbdir_ctx *c, unsigned i, int x,
                                        int scry, bool onscr,
                                        const UINT8 *dl, size_t mrow) {
    if (!onscr || c->drain || (x & 7) || (unsigned)(x + 7) >= c->vw)
        return false;
    UINT32 sr4[4];
    for (int k = 0; k < 4; k++) {
        const UINT32 v = c->st[i + k];
        if ((v & 0xffu) == 0xA5u || ((v >> 8) & 0xffu) == 0xA5u ||
            ((v >> 16) & 0xffu) == 0xA5u || (v >> 24) == 0xA5u)
            return false;
        sr4[k] = v;
    }
    gx2_colour_fill_materialize(c->idx);
    auto &sh = gx2.lfbShad[c->idx];
    UINT16 * const cs = sh.cs + (size_t)scry * sh.csPitch;
    uint8_t * const csm = sh.csMask + (size_t)scry * sh.csMaskPitch;
    const uint8_t tag = (uint8_t)(s_lfbDrawTag & 0xFFu);
    const bool dith = FBZMODE_ENABLE_DITHERING(c->fbzm) != 0;
    for (int k = 0; k < 4; k++) {
        const UINT32 d = __builtin_bswap32(sr4[k]);
        c->sn[i + k] = d;
        c->st[i + k] = LFBDIR_POISON;
        for (int p = 0; p < 2; p++) {
            const int px = x + k * 2 + p;
            UINT32 v565 = (d >> (p * 16)) & 0xffffu;
            if (dith) {
                int r, g, b;
                EXTRACT_565_TO_888(v565, r, g, b);
                lfbdir_dither(c->fbzm, px, dl, &r, &g, &b);
                v565 = lfbdir_pack565(r, g, b);
            }
            cs[px] = (UINT16)__builtin_bswap16((UINT16)v565);
            csm[px] = tag;
        }
    }
    const size_t mb = mrow + ((size_t)x >> 3);
    sh.npix += (unsigned)__builtin_popcount((unsigned)(uint8_t)~sh.pmask[mb]);
    sh.pmask[mb] = 0xFFu;
    sh.dmask[mb] = 0xFFu;
    if (sh.cmask && sh.cmask[mb]) {
        sh.cpix -= (unsigned)__builtin_popcount((unsigned)sh.cmask[mb]);
        sh.cmask[mb] = 0;
    }
    if (sh.dbx0 < 0) { sh.dbx0 = x; sh.dbx1 = x + 7; sh.dby0 = sh.dby1 = scry; }
    else {
        if (x < sh.dbx0) sh.dbx0 = x;
        if (x + 7 > sh.dbx1) sh.dbx1 = x + 7;
        if (scry < sh.dby0) sh.dby0 = scry;
        if (scry > sh.dby1) sh.dby1 = scry;
    }
    c->changedPx += 8;
    c->staged = true;
    return true;
}

static void lfbdir_fold_rows(lfbdir_ctx *c, unsigned arow0,
                             unsigned nrows, bool rowsDirty,
                             bool fullrow) {
    unsigned rowlim = c->rowpx < c->vw ? c->rowpx : c->vw;
    unsigned rowd = c->simple ?
        (((rowlim + 1) >> 1) < 512 ? ((rowlim + 1) >> 1) : 512) : 512;
    if (fullrow) rowd = 512;
    for (unsigned r = 0; r < nrows; r++) {
        const unsigned srow = fullrow ? (arow0 + r)
                                    : ((arow0 + r) & 1023);
        const unsigned arow = srow & 1023;
        const unsigned base = srow * 512;
        if (!rowsDirty && lfbdir_row_clean(c->st + base, rowd))
            continue;
        if (c->simple) {
            const int y = (int)arow;
            int scry = y;
            if (LFBMODE_Y_ORIGIN(c->lfm))
                scry = (int)((c->vs->fbi.yorigin - y) & 0x3ff);
            const bool onscr = (unsigned)scry < c->vh;
            const UINT8 *dl = onscr ? voodoo_dither_lookup(c->fbzm, y)
                                    : NULL;
            const size_t mrow = onscr ? (size_t)scry * c->rowB : 0;
            const uint64_t po64 = (uint64_t)LFBDIR_POISON |
                                  ((uint64_t)LFBDIR_POISON << 32);
            unsigned j = 0;
            for (; j + 8 <= rowd; j += 8) {
                const uint64_t *g = (const uint64_t *)(c->st + base + j);
                if (g[0] == po64 && g[1] == po64 &&
                    g[2] == po64 && g[3] == po64)
                    continue;
                for (unsigned h = 0; h < 8; h += 4) {
                    if (lfbdir_group4_simple(c, base + j + h,
                                             (int)((j + h) * 2), scry,
                                             onscr, dl, mrow))
                        continue;
                    for (unsigned k = h; k < h + 4; k++)
                        lfbdir_dword_simple(c, base + j + k,
                                            (int)((j + k) * 2), scry,
                                            onscr, dl, mrow);
                }
            }
            for (; j < rowd; j++)
                lfbdir_dword_simple(c, base + j, (int)(j * 2), scry,
                                    onscr, dl, mrow);
        } else {
            for (unsigned j = 0; j < rowd; j++)
                lfbdir_dword(c, base + j);
        }
    }
}

static void lfbdir_fold(unsigned arow0, unsigned nrows, bool underlay,
                        bool rowsDirty) {
    lfbdir_ctx c;
    if (!lfbdir_ctx_init(&c)) return;
    lfbdir_fold_rows(&c, arow0, nrows, rowsDirty, false);
    lfbdir_done(&c, underlay);
}

static void lfb_direct_sync(void) {
    if (!voodoo_lfb_direct_active()) return;
    unsigned rows;
    const unsigned r0 = lfbdir_row_window(gx2.vstate,
                                        gx2.vstate->reg[lfbMode].u,
                                        gx2.height, &rows);
    if (Voodoo_LfbProtArmed()) {
        lfbdir_ctx c;
        if (lfbdir_ctx_init(&c)) {
            for (unsigned bp = Voodoo_LfbDirtyNext(0); bp < 1024;
                 bp = Voodoo_LfbDirtyNext(bp + 1)) {
                for (unsigned r = 0; r < 2; r++)
                    lfbdir_fold_rows(&c, bp * 2 + r, 1, false, true);
                if (Voodoo_LfbPagePoisoned(bp))
                    Voodoo_LfbDirtyClear(bp);
            }
            lfbdir_done(&c, false);
        }
    } else {
        lfbdir_fold(r0, rows, false, false);
    }
    s_dirfFoldEpoch = s_dirfEpoch;
    Voodoo_LfbProtBoundary();
}
void voodoo_lfb_direct_swap_begin(void) { s_dirfEpoch++; }
bool voodoo_lfb_direct_sync(void) {
    if (!voodoo_lfb_direct_active()) return false;
    lfb_direct_sync();
    return true;
}

bool voodoo_lfb_wt_dword(Bit32u bandDword, Bit32u d) {
    if (!voodoo_lfb_direct_active()) return false;
    if (bandDword >= (LFB_BAND_SIZE >> 2)) return false;
    if ((bandDword & 511u) == 0) return false;
    voodoo_state *vs = gx2.vstate;
    const UINT32 lfm = vs->reg[lfbMode].u;
    const unsigned destbuf = (unsigned)LFBMODE_WRITE_BUFFER_SELECT(lfm);
    if (LFBMODE_BYTE_SWIZZLE_WRITES(lfm) ||
        LFBMODE_WORD_SWAP_WRITES(lfm) ||
        LFBMODE_ENABLE_PIXEL_PIPELINE(lfm) ||
        LFBMODE_WRITE_FORMAT(lfm) != 0 ||
        (LFBMODE_RGBA_LANES(lfm) & 1) ||
        destbuf >= 2)
        return false;
    if (!gx2_lfb_back_ensure(gx2.width, gx2.height))
        return false;
    const unsigned po = bandDword * 2;
    const int x = (int)(po & 0x3ff);
    const int y = (int)((po >> 10) & 0x3ff);
    int scry = y;
    if (LFBMODE_Y_ORIGIN(lfm))
        scry = (int)((vs->fbi.yorigin - y) & 0x3ff);
    if ((unsigned)scry >= gx2.height) {
        ((UINT32 *)Voodoo_LfbStage())[bandDword] = LFBDIR_POISON;
        ((UINT32 *)Voodoo_LfbSnap())[bandDword] = d;
        return true;
    }
    unsigned idx = (destbuf == 1) ? 1 : 0;
    {
        const unsigned b = (destbuf == 1) ? vs->fbi.backbuf
                                          : vs->fbi.frontbuf;
        if (b < 3) idx = b;
    }
    if (!gx2.lfbShad[idx].cs) return false;
    ((UINT32 *)Voodoo_LfbStage())[bandDword] = LFBDIR_POISON;
    ((UINT32 *)Voodoo_LfbSnap())[bandDword] = d;
    const UINT32 fbzm = vs->reg[fbzMode].u;
    const UINT8 *dl = voodoo_dither_lookup(fbzm, y);
    const size_t mrow = (size_t)scry * (gx2.width / 8 + 1);
    unsigned changed = 0;
    for (int p = 0; p < 2; p++) {
        const int px = x + p;
        if ((unsigned)px >= gx2.width) continue;
        int sr, sg, sb;
        EXTRACT_565_TO_888(d >> (p * 16), sr, sg, sb);
        lfbdir_dither(fbzm, px, dl, &sr, &sg, &sb);
        gx2_colour_fill_materialize(idx);
        gx2.lfbShad[idx].cs[(size_t)scry *
            gx2.lfbShad[idx].csPitch + (size_t)px] =
            (UINT16)__builtin_bswap16(
                (UINT16)(((UINT32)sr >> 3 << 11) |
                         ((UINT32)sg >> 2 << 5) | ((UINT32)sb >> 3)));
        gx2.lfbShad[idx].csMask[(size_t)scry *
            gx2.lfbShad[idx].csMaskPitch + (size_t)px] =
            (uint8_t)(s_lfbDrawTag & 0xFFu);
        const size_t mb = mrow + ((size_t)px >> 3);
        const uint8_t mbit = (uint8_t)(1u << ((unsigned)px & 7));
        if (!(gx2.lfbShad[idx].pmask[mb] & mbit))
            gx2.lfbShad[idx].npix++;
        gx2.lfbShad[idx].pmask[mb] |= mbit;
        gx2.lfbShad[idx].dmask[mb] |= mbit;
        lfbshad_dmark(idx, px, scry);
        if (gx2.lfbShad[idx].cmask &&
            (gx2.lfbShad[idx].cmask[mb] & mbit)) {
            gx2.lfbShad[idx].cmask[mb] &= (uint8_t)~mbit;
            gx2.lfbShad[idx].cpix--;
        }
        changed++;
    }
    if (changed) {
        gx2.lfbShad[idx].pending = true;
        vs->reg[fbiPixelsOut].u += changed;
    }
    return true;
}

void voodoo_lfb_direct_sync_off(Bit32u off) {
    if (off >= (LFB_BAND_SIZE >> 2)) return;
    lfbdir_ctx c;
    if (!lfbdir_ctx_init(&c)) return;
    lfbdir_dword(&c, off);
    lfbdir_done(&c, false);
}

#define LFBDIR_BLK_ROWS   32u

static void lfbdir_fold_dirty_rows_range(int sy0, int sy1) {
    const UINT32 *st = (const UINT32 *)Voodoo_LfbStage();
    unsigned rows;
    const unsigned r0 = lfbdir_row_window(gx2.vstate,
                                        gx2.vstate->reg[lfbMode].u,
                                        gx2.height, &rows);
    const bool flip = LFBMODE_Y_ORIGIN(gx2.vstate->reg[lfbMode].u);
    const int yo = flip ? (int)gx2.vstate->fbi.yorigin : 0;
    const bool scoped = (sy0 >= 0);
    const unsigned nblk = (rows + LFBDIR_BLK_ROWS - 1) / LFBDIR_BLK_ROWS;
    for (unsigned b = 0; b < nblk; b++) {
        const unsigned blk = (r0 / LFBDIR_BLK_ROWS + b) %
                             (1024 / LFBDIR_BLK_ROWS);
        const unsigned brow0 = blk * LFBDIR_BLK_ROWS;
        if (st[brow0 * 512] == LFBDIR_POISON) continue;
        unsigned rr = 0;
        while (rr < LFBDIR_BLK_ROWS) {
            if (st[(brow0 + rr) * 512] == LFBDIR_POISON) { rr++; continue; }
            unsigned rend = rr + 1;
            while (rend < LFBDIR_BLK_ROWS &&
                   st[(brow0 + rend) * 512] != LFBDIR_POISON)
                rend++;
            if (scoped) {
                bool any = false;
                for (unsigned a = brow0 + rr; a < brow0 + rend && !any;
                     a++) {
                    const int sc = flip ? ((yo - (int)a) & 1023) : (int)a;
                    if (sc >= sy0 && sc <= sy1) any = true;
                }
                if (!any) { rr = rend; continue; }
            }
            lfbdir_fold(brow0 + rr, rend - rr, true, true);
            rr = rend;
        }
    }
}

static void lfbdir_fold_dirty_pages_range(int sy0, int sy1) {
    unsigned rows;
    const UINT32 lfm = gx2.vstate->reg[lfbMode].u;
    const unsigned r0 = lfbdir_row_window(gx2.vstate, lfm, gx2.height, &rows);
    const bool flip = LFBMODE_Y_ORIGIN(lfm);
    const int yo = flip ? (int)gx2.vstate->fbi.yorigin : 0;
    lfbdir_ctx c;
    bool init = false;
    for (int sc = sy0; sc <= sy1 && sc < 1024; sc++) {
        const unsigned a = flip ? (unsigned)((yo - sc) & 1023) : (unsigned)sc;
        if (((a - r0) & 1023) >= rows) continue;
        if (!Voodoo_LfbPageDirty(a >> 1)) continue;
        if (!init) {
            if (!lfbdir_ctx_init(&c)) return;
            init = true;
        }
        lfbdir_fold_rows(&c, a, 1, false, true);
    }
    if (init) lfbdir_done(&c, true);
}

void voodoo_lfb_direct_fold_dirty(int y0, int y1) {
    if (!voodoo_lfb_direct_active() || y1 < 0) return;
    if (y0 < 0) y0 = 0;
    if (y1 < y0) return;
    if (Voodoo_LfbProtArmed()) lfbdir_fold_dirty_pages_range(y0, y1);
    else                       lfbdir_fold_dirty_rows_range(y0, y1);
}

void voodoo_lfb_direct_fold_dirty_now(void) {
    if (!voodoo_lfb_direct_active()) return;
    lfb_direct_sync();
}

void voodoo_lfb_direct_drain_to_ram(voodoo_state *vs) {
    if (!vs || !Voodoo_LfbStage()) return;
    const UINT32 *st = (const UINT32 *)Voodoo_LfbStage();
    lfbdir_ctx c;
    if (!lfbdir_ctx_init_drain(&c, vs)) {
        Voodoo_LfbStageReset();
        return;
    }
    unsigned rows;
    const unsigned r0 = lfbdir_row_window(vs, c.lfm, c.vh, &rows);
    const bool act = vs->active;
    vs->active = false;
    const unsigned nblk = (rows + LFBDIR_BLK_ROWS - 1) / LFBDIR_BLK_ROWS;
    for (unsigned b = 0; b < nblk; b++) {
        const unsigned blk = (r0 / LFBDIR_BLK_ROWS + b) %
                             (1024 / LFBDIR_BLK_ROWS);
        const unsigned brow0 = blk * LFBDIR_BLK_ROWS;
        if (st[brow0 * 512] == LFBDIR_POISON) continue;
        unsigned rr = 0;
        while (rr < LFBDIR_BLK_ROWS) {
            if (st[(brow0 + rr) * 512] == LFBDIR_POISON) { rr++; continue; }
            unsigned rend = rr + 1;
            while (rend < LFBDIR_BLK_ROWS &&
                   st[(brow0 + rend) * 512] != LFBDIR_POISON)
                rend++;
            lfbdir_fold_rows(&c, brow0 + rr, rend - rr, true, false);
            rr = rend;
        }
    }
    vs->active = act;
    vs->reg[fbiPixelsOut].u += c.changedPx;
    Voodoo_LfbStageReset();
}

void voodoo_ogl_lfb_target(int destbuf) {
    gx2.lfbDest = (uint8_t)destbuf;
}

static void gx2_lfb_write(int x, int y, bool has_rgb, bool has_alpha,
                          int r, int g, int b, int a) {
    const unsigned vw = gx2.width, vh = gx2.height;
    if (x < 0 || y < 0) return;
    {
        const size_t pxlin = (size_t)y * vw + (size_t)x;
        if (pxlin >= (size_t)vw * vh) return;
        x = (int)(pxlin % vw);
        y = (int)(pxlin / vw);
    }
    if (gx2.lfbDest > 1) return;

    unsigned idx = (gx2.lfbDest == 1) ? 1 : 0;
    if (gx2.vstate) {
        const unsigned i = (gx2.lfbDest == 1) ?
            gx2.vstate->fbi.backbuf : gx2.vstate->fbi.frontbuf;
        if (i < 3) idx = i;
    }
    if (!gx2_lfb_back_ensure(vw, vh)) return;
    {
        gx2_colour_fill_materialize(idx);
        if (has_rgb) {
            gx2.lfbShad[idx].cs[(size_t)y *
                gx2.lfbShad[idx].csPitch + (size_t)x] =
                (UINT16)__builtin_bswap16(
                    (UINT16)(((UINT32)r >> 3 << 11) |
                             ((UINT32)g >> 2 << 5) | ((UINT32)b >> 3)));
            gx2.lfbShad[idx].csMask[(size_t)y *
                gx2.lfbShad[idx].csMaskPitch + (size_t)x] =
                (uint8_t)(s_lfbDrawTag & 0xFFu);
        }
        const size_t mb = (size_t)y * (vw / 8 + 1) + (x >> 3);
        const uint8_t mbit = (uint8_t)(1u << (x & 7));
        if (!(gx2.lfbShad[idx].pmask[mb] & mbit)) gx2.lfbShad[idx].npix++;
        gx2.lfbShad[idx].pmask[mb] |= mbit;
        gx2.lfbShad[idx].dmask[mb] |= mbit;
        lfbshad_dmark(idx, x, y);
        if (gx2.lfbShad[idx].cmask &&
            (gx2.lfbShad[idx].cmask[mb] & mbit)) {
            gx2.lfbShad[idx].cmask[mb] &= (uint8_t)~mbit;
            gx2.lfbShad[idx].cpix--;
        }
        gx2.lfbShad[idx].pending = true;
    }
    if (gx2.lfbDest != 0) return;

    if (gx2.vertexCount > 0) gx2_flush_batches(false);

    GX2ColorBuffer *cbuf = gx2_lfb_cbuf(idx);
    if (!cbuf) return;
    gx2_lfb_sync(cbuf);
    uint8_t *q = (uint8_t *)cbuf->surface.image +
        (size_t)y * cbuf->surface.pitch * 4 + (size_t)x * 4;
    if (has_rgb) { q[0] = (uint8_t)r; q[1] = (uint8_t)g; q[2] = (uint8_t)b; }
    if (has_alpha) q[3] = (uint8_t)a;
    {
        const size_t mb = (size_t)y * (vw / 8 + 1) + (x >> 3);
        const uint8_t mbit = (uint8_t)(1u << (x & 7));
        if (gx2.lfbShad[idx].cmask &&
            !(gx2.lfbShad[idx].cmask[mb] & mbit)) {
            gx2.lfbShad[idx].cmask[mb] |= mbit;
            gx2.lfbShad[idx].cpix++;
        }
    }
    gx2_lfb_mark(idx, x, y);
}

void voodoo_ogl_draw_pixel(int x, int y, bool has_rgb, bool has_alpha,
                           int r, int g, int b, int a) {
    gx2_lfb_write(x, y, has_rgb, has_alpha, r, g, b, a);
}

void voodoo_ogl_draw_pixels2(int x0, int y, int r0, int g0, int b0,
                             int r1, int g1, int b1) {
    const unsigned vw = gx2.width, vh = gx2.height;
    if (y < 0 || y >= (int)vh || x0 < 0 || x0 + 1 >= (int)vw ||
        gx2.lfbDest > 1) {
        voodoo_ogl_draw_pixel(x0, y, true, false, r0, g0, b0, 0);
        voodoo_ogl_draw_pixel(x0 + 1, y, true, false, r1, g1, b1, 0);
        return;
    }
    unsigned idx = (gx2.lfbDest == 1) ? 1 : 0;
    if (gx2.vstate) {
        const unsigned i = (gx2.lfbDest == 1) ?
            gx2.vstate->fbi.backbuf : gx2.vstate->fbi.frontbuf;
        if (i < 3) idx = i;
    }
    if (!gx2_lfb_back_ensure(vw, vh)) return;
    gx2_colour_fill_materialize(idx);
    const size_t mrow = (size_t)y * (vw / 8 + 1);
    const int rs[2] = { r0, r1 }, gs[2] = { g0, g1 }, bs[2] = { b0, b1 };
    for (int p = 0; p < 2; p++) {
        gx2.lfbShad[idx].cs[(size_t)y * gx2.lfbShad[idx].csPitch +
            (size_t)(x0 + p)] =
            (UINT16)__builtin_bswap16(
                (UINT16)(((UINT32)rs[p] >> 3 << 11) |
                         ((UINT32)gs[p] >> 2 << 5) |
                         ((UINT32)bs[p] >> 3)));
        gx2.lfbShad[idx].csMask[(size_t)y *
            gx2.lfbShad[idx].csMaskPitch + (size_t)(x0 + p)] =
            (uint8_t)(s_lfbDrawTag & 0xFFu);
        const size_t mb = mrow + ((x0 + p) >> 3);
        const uint8_t mbit = (uint8_t)(1u << ((x0 + p) & 7));
        if (!(gx2.lfbShad[idx].pmask[mb] & mbit)) gx2.lfbShad[idx].npix++;
        gx2.lfbShad[idx].pmask[mb] |= mbit;
        gx2.lfbShad[idx].dmask[mb] |= mbit;
        lfbshad_dmark(idx, x0 + p, y);
        if (gx2.lfbShad[idx].cmask &&
            (gx2.lfbShad[idx].cmask[mb] & mbit)) {
            gx2.lfbShad[idx].cmask[mb] &= (uint8_t)~mbit;
            gx2.lfbShad[idx].cpix--;
        }
    }
    gx2.lfbShad[idx].pending = true;
    if (gx2.lfbDest != 0) return;
    if (gx2.vertexCount > 0) gx2_flush_batches(false);
    GX2ColorBuffer *cbuf = gx2_lfb_cbuf(idx);
    if (!cbuf) return;
    gx2_lfb_sync(cbuf);
    uint8_t *q = (uint8_t *)cbuf->surface.image +
        (size_t)y * cbuf->surface.pitch * 4 + (size_t)x0 * 4;
    q[0] = (uint8_t)r0; q[1] = (uint8_t)g0; q[2] = (uint8_t)b0;
    q[4] = (uint8_t)r1; q[5] = (uint8_t)g1; q[6] = (uint8_t)b1;
    if (gx2.lfbShad[idx].cmask) {
        for (int p = 0; p < 2; p++) {
            const size_t mb = mrow + ((x0 + p) >> 3);
            const uint8_t mbit = (uint8_t)(1u << ((x0 + p) & 7));
            if (!(gx2.lfbShad[idx].cmask[mb] & mbit)) {
                gx2.lfbShad[idx].cmask[mb] |= mbit;
                gx2.lfbShad[idx].cpix++;
            }
        }
    }
    gx2_lfb_mark(idx, x0, y);
    gx2_lfb_mark(idx, x0 + 1, y);
}

void voodoo_ogl_draw_z(int x, int y, int z) {
    gx2_lfb_ensure_depth(gx2.width, gx2.height);
    gx2_depth_fill_materialize();
    if (!gx2.lfbDepth || x < 0 || y < 0 ||
        x >= (int)gx2.lfbDepthW || y >= (int)gx2.lfbDepthH) return;
    gx2.lfbDepth[(size_t)y * gx2.lfbDepthW + x] = (uint16_t)z;
    if (gx2.lfbDepthMask)
        gx2.lfbDepthMask[(size_t)y * (gx2.lfbDepthW / 8 + 1) + (x >> 3)] |=
            (uint8_t)(1u << (x & 7));
    if (gx2.auxTexData) {
        ((uint32_t *)gx2.auxTexData)
            [(size_t)y * gx2.auxTexPitch + x] =
                ((uint32_t)__builtin_bswap16((uint16_t)z) << 16) | 0xFFFFu;
        aux_flag_px(x, y);
        gx2.auxTexDirty = true;
        s_auxMayFlags = true;
        gx2.auxActive   = true;
    }
    gx2_auxown_reset_px(x, y);
}

void voodoo_ogl_draw_pixel_pipeline(int x, int y, int r, int g, int b) {
    gx2_lfb_write(x, y, true, false, r, g, b, 0);
}

static void gx2_depth_readback(void) {
    gx2.depthPendingGPU = false;
    gx2_depth_fill_materialize();
    GX2DepthBuffer *db = &gx2.sceneDepth;
    if (!db->surface.image || !gx2.lfbDepth) return;
    if (gx2.vertexCount > 0) gx2_flush_batches(false);
    const uint64_t sub = (uint64_t)GX2GetLastSubmittedTimeStamp();
    const OSTime deadline = OSGetTime() + OSMillisecondsToTicks(50);
    while ((uint64_t)GX2GetRetiredTimeStamp() < sub && OSGetTime() < deadline)
        GX2Flush();
    GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_DEPTH_BUFFER |
                                      GX2_INVALIDATE_MODE_CPU),
                  db->surface.image, db->surface.imageSize);
    const size_t dbpp = db->surface.imageSize /
        ((size_t)db->surface.height * db->surface.pitch);
    if (!dbpp) return;
    const uint8_t *img = (const uint8_t *)db->surface.image;
    const size_t stride = (size_t)db->surface.pitch * dbpp;
    const unsigned vw = gx2.lfbDepthW, vh = gx2.lfbDepthH;
    if (vw > db->surface.width || vh > db->surface.height) return;
    const size_t mstride = vw / 8 + 1;
    for (unsigned y = 0; y < vh; y++) {
        const uint8_t *row = img + (size_t)y * stride;
        const uint8_t *mrow = gx2.lfbDepthMask ?
            gx2.lfbDepthMask + (size_t)y * mstride : NULL;
        uint16_t *drow = gx2.lfbDepth + (size_t)y * vw;
        for (unsigned x = 0; x < vw; x++) {
            if (mrow && (mrow[x >> 3] & (1u << (x & 7)))) continue;
            float f;
            memcpy(&f, row + (size_t)x * dbpp, 4);
            int dv = (int)(f * 65535.0f + 0.5f);
            if (dv < 0) dv = 0; else if (dv > 0xffff) dv = 0xffff;
            drow[x] = (uint16_t)dv;
        }
    }
    if (gx2.lfbDepthMask)
        memset(gx2.lfbDepthMask, 0, (size_t)vh * mstride);
}

UINT32 voodoo_ogl_read_pixel(int x, int y) {
    const unsigned rsel = gx2.vstate ?
        LFBMODE_READ_BUFFER_SELECT(gx2.vstate->reg[lfbMode].u) : 0;
    if (rsel == 2) {
        gx2_lfb_ensure_depth(gx2.width, gx2.height);
        gx2_depth_fill_materialize();
        if (!gx2.lfbDepth || x < 0 || y < 0 ||
            x + 1 >= (int)gx2.lfbDepthW || y >= (int)gx2.lfbDepthH)
            return 0xffffffff;
        if (gx2.depthPendingGPU &&
            gx2.sceneDepth.surface.tileMode == GX2_TILE_MODE_LINEAR_ALIGNED)
            gx2_depth_readback();
        const uint16_t *d = &gx2.lfbDepth[(size_t)y * gx2.lfbDepthW + x];
        return (UINT32)d[0] | ((UINT32)d[1] << 16);
    }
    const unsigned ridx =
        (rsel == 1) ?
            ((gx2.vstate && gx2.vstate->fbi.backbuf < 3) ?
                gx2.vstate->fbi.backbuf : 1) :
            ((gx2.vstate && gx2.vstate->fbi.frontbuf < 3) ?
                gx2.vstate->fbi.frontbuf : 0);
    GX2ColorBuffer *cbuf = gx2_lfb_cbuf(ridx);
    if (!cbuf) return 0xffffffff;
    const unsigned vw = gx2.width, vh = gx2.height;
    if (x < 0 || y < 0 || x + 1 >= (int)vw || y >= (int)vh)
        return 0xffffffff;
    gx2_lfb_sync(cbuf);
    const uint8_t *base = (const uint8_t *)cbuf->surface.image;
    const size_t stride = (size_t)cbuf->surface.pitch * 4;
    const uint8_t *p = base + (size_t)y * stride + (size_t)x * 4;
    const uint8_t *q = p + 4;
    UINT32 lo = ((UINT32)(p[0] >> 3) << 11) |
                ((UINT32)(p[1] >> 2) << 5) | (UINT32)(p[2] >> 3);
    UINT32 hi = ((UINT32)(q[0] >> 3) << 11) |
                ((UINT32)(q[1] >> 2) << 5) | (UINT32)(q[2] >> 3);
    UINT32 out = lo | (hi << 16);
    if (rsel == 1 && gx2.lfbShad[ridx].cs && gx2.lfbShad[ridx].pmask &&
        x + 1 < (int)gx2.lfbBackW && y < (int)gx2.lfbBackH) {
        gx2_colour_fill_materialize(ridx);
        const uint8_t *mrow =
            gx2.lfbShad[ridx].pmask + (size_t)y * (gx2.lfbBackW / 8 + 1);
        const uint16_t *srow = gx2.lfbShad[ridx].cs +
            (size_t)y * gx2.lfbShad[ridx].csPitch;
        for (int px = x; px <= x + 1; px++) {
            if (!(mrow[px >> 3] & (1u << (px & 7)))) continue;
            const UINT32 v =
                __builtin_bswap16((UINT16)srow[px]);
            if (px == x) out = (out & 0xffff0000u) | v;
            else         out = (out & 0x0000ffffu) | (v << 16);
        }
    }
    return out;
}

static UINT32 tmu_current_texbase(const tmu_state *t) {
    UINT32 ilod = (UINT32)(t->lodmin >> 8);
    if (ilod > 8) ilod = 8;
    return t->lodoffset[ilod];
}

static bool batch_matches(const VoodooBatch *b, const poly_extra_data *extra,
                          const voodoo_state *vs) {
    if (b->lfbQuad) return false;
    unsigned int tc = (unsigned int)extra->texcount;
    if (tc >= 1 && b->texbase0 != tmu_current_texbase(&vs->tmu[0])) return false;
    if (tc >= 2 && vs->tmu[1].ram &&
             b->texbase1 != tmu_current_texbase(&vs->tmu[1])) return false;

    if (tc >= 1 &&
             (b->r_lodmin0  != vs->tmu[0].lodmin  ||
              b->r_lodmax0  != vs->tmu[0].lodmax  ||
              b->r_lodbias0 != vs->tmu[0].lodbias ||
              b->r_lodmask0 != vs->tmu[0].lodmask)) return false;
    if (tc >= 2 && vs->tmu[1].ram &&
             (b->r_lodmin1  != vs->tmu[1].lodmin  ||
              b->r_lodmax1  != vs->tmu[1].lodmax  ||
              b->r_lodbias1 != vs->tmu[1].lodbias ||
              b->r_lodmask1 != vs->tmu[1].lodmask)) return false;

    if (b->r_fbzColorPath != (UINT32)extra->r_fbzColorPath) return false;
    if (b->r_alphaMode    != (UINT32)extra->r_alphaMode) return false;
    if (b->r_fogMode      != (UINT32)extra->r_fogMode) return false;
    {
        const UINT32 auxm = (UINT32)(1 << 10);
        UINT32 ba = b->r_fbzMode, tr = (UINT32)extra->r_fbzMode;
        if (!FBZMODE_ENABLE_DEPTHBUF(ba)) ba &= ~auxm;
        if (!FBZMODE_ENABLE_DEPTHBUF(tr)) tr &= ~auxm;
        if (ba != tr) {
            return false;
        }
    }
    if (b->r_textureMode0 != (UINT32)extra->r_textureMode0) return false;
    if (b->r_textureMode1 != (UINT32)extra->r_textureMode1) return false;
    if (b->texcount       != (unsigned int)extra->texcount) return false;
    if (b->r_color0       != vs->reg[color0].u) return false;
    if (b->r_color1       != vs->reg[color1].u) return false;
    if (b->r_chromaKey    != vs->reg[chromaKey].u) return false;
    if (b->r_chromaRange  != vs->reg[chromaRange].u) return false;
    if (b->r_fogColor     != vs->reg[fogColor].u) return false;
    if (b->r_zaColor      != vs->reg[zaColor].u) return false;
    if (b->r_fogGen       != vs->fbi.fogGen) return false;
    if (FBZMODE_ENABLE_CLIPPING(extra->r_fbzMode) &&
        (b->r_clipLR != vs->reg[clipLeftRight].u ||
         b->r_clipTB != vs->reg[clipLowYHighY].u)) {
        return false;
    }
    if (tc >= 1 && vs->tmu[0].ram) {
        int k = gx2_lut_livekind(0);
        if (k != GX2_LUT_NONE &&
            (b->texPalKind0 != k ||
             b->texPalHash0 != gx2_lut_curhash(0, k))) {
            return false;
        }
    }
    if (tc >= 2 && vs->tmu[1].ram) {
        int k = gx2_lut_livekind(1);
        if (k != GX2_LUT_NONE &&
            (b->texPalKind1 != k ||
             b->texPalHash1 != gx2_lut_curhash(1, k))) {
            return false;
        }
    }
    if (tc >= 1) {
        UINT32 il = (UINT32)(vs->tmu[0].lodmin >> 8); if (il > 8) il = 8;
        if (b->r_wmask0 != (vs->tmu[0].wmask >> il) ||
            b->r_hmask0 != (vs->tmu[0].hmask >> il)) {
            return false;
        }
    }
    if (tc >= 2 && vs->tmu[1].ram) {
        UINT32 il = (UINT32)(vs->tmu[1].lodmin >> 8); if (il > 8) il = 8;
        if (b->r_wmask1 != (vs->tmu[1].wmask >> il) ||
            b->r_hmask1 != (vs->tmu[1].hmask >> il)) {
            return false;
        }
    }
    if (b->texSlot0 >= 0 && tc >= 1) {
        const VoodooTexture *e = &gx2.textures[b->texSlot0];
        if (e->valid && e->texbase == b->texbase0 &&
            gx2_tex_stale(e, &vs->tmu[0])) {
            return false;
        }
    }
    if (b->texSlot1 >= 0 && tc >= 2) {
        const VoodooTexture *e = &gx2.textures[b->texSlot1];
        if (e->valid && e->texbase == b->texbase1 &&
            gx2_tex_stale(e, &vs->tmu[1])) {
            return false;
        }
    }
    return true;
}

static UINT16 voodoo_wfloat(INT64 iterw) {
    if (iterw & 0xffff00000000LL)
        return 0x0000;
    UINT32 temp = (UINT32)iterw;
    if ((temp & 0xffff0000) == 0)
        return 0xffff;
    int exp = count_leading_zeros(temp);
    INT32 wfloat = (exp << 12) | ((~temp >> (19 - exp)) & 0xfff);
    if (wfloat < 0xffff) wfloat++;
    return (UINT16)wfloat;
}

static UINT16 voodoo_zfloat(INT64 iterz) {
    if (iterz & 0xf0000000)
        return 0x0000;
    UINT32 temp = (UINT32)(iterz << 4);
    if ((temp & 0xffff0000) == 0)
        return 0xffff;
    int exp = count_leading_zeros(temp);
    INT32 zfloat = (exp << 12) | ((~temp >> (19 - exp)) & 0xfff);
    if (zfloat < 0xffff) zfloat++;
    return (UINT16)zfloat;
}

static inline float gx2_inv_pow2_dim(UINT32 mask) {
    static const float t[9] = { 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f,
        0.03125f, 0.015625f, 0.0078125f, 0.00390625f };
    const UINT32 sz = mask + 1;
    if (sz && !(sz & (sz - 1))) {
        const unsigned n = (unsigned)__builtin_ctz(sz);
        if (n <= 8) return t[n];
    }
    return 1.0f / (float)sz;
}

void voodoo_ogl_draw_triangle(poly_extra_data *extra) {
    if (!gx2.initialized) return;

    voodoo_state *vs = extra->state;

    if (gx2.sceneReady) {
        const unsigned int dbi =
            gx2_draw_buf_idx((UINT32)extra->r_fbzMode);
        const int tx0 = MIN(extra->ax, MIN(vs->fbi.bx, vs->fbi.cx)) >> 4;
        const int tx1 = MAX(extra->ax, MAX(vs->fbi.bx, vs->fbi.cx)) >> 4;
        int ty0, ty1;
        if (FBZMODE_Y_ORIGIN((UINT32)extra->r_fbzMode)) {
            const int yo = (int)vs->fbi.yorigin;
            const int ra = (yo - (extra->ay >> 4)) & 1023;
            const int rb = (yo - (vs->fbi.by >> 4)) & 1023;
            const int rc = (yo - (vs->fbi.cy >> 4)) & 1023;
            ty0 = MIN(ra, MIN(rb, rc)); ty1 = MAX(ra, MAX(rb, rc));
        } else {
            ty0 = MIN(extra->ay, MIN(vs->fbi.by, vs->fbi.cy)) >> 4;
            ty1 = MAX(extra->ay, MAX(vs->fbi.by, vs->fbi.cy)) >> 4;
        }
        if (Voodoo_LfbStage() && gx2.vstate) {
            const UINT32 lfm = gx2.vstate->reg[lfbMode].u;
            const int sel = (int)LFBMODE_WRITE_BUFFER_SELECT(lfm);
            if (sel < 2) {
                const unsigned si = (sel == 1) ?
                    gx2.vstate->fbi.backbuf : gx2.vstate->fbi.frontbuf;
                if (si == dbi)
                    voodoo_lfb_direct_fold_dirty(ty0, ty1);
            }
        }
        if (gx2.lfbShad[dbi].pending) {
            bool hit = true;
            const int dx0 = gx2.lfbShad[dbi].dbx0;
            if (dx0 >= 0)
                hit = !(tx1 < dx0 - 1 ||
                        tx0 > gx2.lfbShad[dbi].dbx1 + 1 ||
                        ty1 < gx2.lfbShad[dbi].dby0 - 1 ||
                        ty0 > gx2.lfbShad[dbi].dby1 + 1);
            if (hit) gx2_lfb_underlay(dbi);
        }
    }

    VoodooBatch *cur = gx2.batchCount ? &gx2.batches[gx2.batchCount - 1] : NULL;
    bool needNewBatch = (!cur || !batch_matches(cur, extra, vs));

    if (gx2.vertexCount + 3 > MAX_VERTICES ||
        (needNewBatch && gx2.batchCount >= MAX_BATCHES)) {
        if (!gx2_flush_batches(false)) return;
        cur = NULL;
        needNewBatch = true;
    }
    if (needNewBatch && s_texPressure && extra->texcount >= 1 &&
        gx2.batchCount > 0) {
        if (!gx2_flush_batches(false)) return;
        cur = NULL;
    }

    if (needNewBatch) {
        cur = &gx2.batches[gx2.batchCount++];
        cur->lfbQuad        = 0;
        cur->vertexStart    = gx2.vertexCount;
        cur->vertexCount    = 0;

        cur->texSlot0 = -1;
        cur->texSlot1 = -1;
        cur->texbase0 = 0;
        cur->texbase1 = 0;
        cur->boundTextures = 0;
        cur->texMipBase0 = 0; cur->texMipCnt0 = 1;
        cur->texMipBase1 = 0; cur->texMipCnt1 = 1;
        cur->texPalKind0 = gx2_lut_livekind(0);
        cur->texPalKind1 = gx2_lut_livekind(1);
        cur->texPalHash0 = gx2_lut_curhash(0, cur->texPalKind0);
        cur->texPalHash1 = gx2_lut_curhash(1, cur->texPalKind1);
        cur->texDS0 = 0; cur->texDS1 = 0;
        cur->r_lodmin0  = vs->tmu[0].lodmin;
        cur->r_lodmax0  = vs->tmu[0].lodmax;
        cur->r_lodbias0 = vs->tmu[0].lodbias;
        cur->r_lodmask0 = vs->tmu[0].lodmask;
        cur->r_lodmin1  = vs->tmu[1].lodmin;
        cur->r_lodmax1  = vs->tmu[1].lodmax;
        cur->r_lodbias1 = vs->tmu[1].lodbias;
        cur->r_lodmask1 = vs->tmu[1].lodmask;
        if (extra->texcount >= 1) {
            cur->texbase0 = tmu_current_texbase(&vs->tmu[0]);
            {
                UINT32 il0 = (UINT32)(vs->tmu[0].lodmin >> 8);
                if (il0 > 8) il0 = 8;
                cur->r_wmask0 = vs->tmu[0].wmask >> il0;
                cur->r_hmask0 = vs->tmu[0].hmask >> il0;
            }
            cur->texSlot0 = gx2_get_texture(&vs->tmu[0],
                                            (UINT32)extra->r_textureMode0);
            if (cur->texSlot0 >= 0) {
                cur->boundTextures = 1;
                cur->texMipBase0 = gx2.textures[cur->texSlot0].mipBase;
                cur->texMipCnt0  = gx2.textures[cur->texSlot0].mipCount;
                cur->texDS0 = gx2.textures[cur->texSlot0].dirtySeq;
            }
            if (cur->texSlot0 >= 0) {
                cur->texPalKind0 = gx2.textures[cur->texSlot0].palKind;
                cur->texPalHash0 = gx2.textures[cur->texSlot0].palHash;
            }

            if (extra->texcount >= 2 && vs->tmu[1].ram) {
                cur->texbase1 = tmu_current_texbase(&vs->tmu[1]);
                {
                    UINT32 il1 = (UINT32)(vs->tmu[1].lodmin >> 8);
                    if (il1 > 8) il1 = 8;
                    cur->r_wmask1 = vs->tmu[1].wmask >> il1;
                    cur->r_hmask1 = vs->tmu[1].hmask >> il1;
                }
                if (cur->texSlot0 >= 0) {
                    cur->texSlot1 = gx2_get_texture(
                        &vs->tmu[1], (UINT32)extra->r_textureMode1);
                    if (cur->texSlot1 >= 0) {
                        cur->boundTextures = 2;
                        cur->texMipBase1 =
                            gx2.textures[cur->texSlot1].mipBase;
                        cur->texMipCnt1  =
                            gx2.textures[cur->texSlot1].mipCount;
                        cur->texDS1 =
                            gx2.textures[cur->texSlot1].dirtySeq;
                    }
                    if (cur->texSlot1 >= 0) {
                        cur->texPalKind1 =
                            gx2.textures[cur->texSlot1].palKind;
                        cur->texPalHash1 =
                            gx2.textures[cur->texSlot1].palHash;
                    }
                }
            }
        }
        cur->r_fbzColorPath = (UINT32)extra->r_fbzColorPath;
        cur->r_alphaMode    = (UINT32)extra->r_alphaMode;
        cur->r_fogMode      = (UINT32)extra->r_fogMode;
        cur->r_fbzMode      = (UINT32)extra->r_fbzMode;
        cur->drawBufIdx     = (UINT8)gx2_draw_buf_idx(cur->r_fbzMode);
        cur->r_textureMode0 = (UINT32)extra->r_textureMode0;
        cur->r_textureMode1 = (UINT32)extra->r_textureMode1;
        cur->texcount       = (unsigned int)extra->texcount;
        cur->r_color0       = vs->reg[color0].u;
        cur->r_color1       = vs->reg[color1].u;
        cur->r_chromaKey    = vs->reg[chromaKey].u;
        cur->r_chromaRange  = vs->reg[chromaRange].u;
        cur->r_fogColor     = vs->reg[fogColor].u;
        cur->r_zaColor      = vs->reg[zaColor].u;
        cur->r_fogGen       = vs->fbi.fogGen;
        memcpy(cur->fogtbl,     vs->fbi.fogblend, 64);
        memcpy(cur->fogtbl + 64, vs->fbi.fogdelta, 64);
        cur->r_clipLR = vs->reg[clipLeftRight].u;
        cur->r_clipTB = vs->reg[clipLowYHighY].u;
    }

    GX2VoodooVertex *verts = &gx2.vertexBuf[gx2.vertexCount];

    if (extra->texcount < 1) {
        for (int i = 0; i < 3; i++)
            verts[i].s0 = verts[i].t0 = verts[i].w0 = verts[i].q0 = 0.0f;
    }
    if (extra->texcount < 2 || !vs->tmu[1].ram) {
        for (int i = 0; i < 3; i++)
            verts[i].s1 = verts[i].t1 = verts[i].w1 = verts[i].q1 = 0.0f;
    }

    static unsigned s_invDimW = 0, s_invDimH = 0;
    static float s_invW = 1.0f, s_invH = 1.0f;
    if (gx2.width != s_invDimW || gx2.height != s_invDimH) {
        s_invDimW = gx2.width; s_invDimH = gx2.height;
        s_invW = 2.0f / (float)gx2.width;
        s_invH = 2.0f / (float)gx2.height;
    }
    const float inv_w = s_invW, inv_h = s_invH;

    float ax = (float)extra->ax / 16.0f;
    float ay = (float)extra->ay / 16.0f;
    float bx = (float)(vs->fbi.bx) / 16.0f;
    float by = (float)(vs->fbi.by) / 16.0f;
    float cx = (float)(vs->fbi.cx) / 16.0f;
    float cy = (float)(vs->fbi.cy) / 16.0f;



    bool y_origin = FBZMODE_Y_ORIGIN(vs->reg[fbzMode].u) != 0;
    float yorg = (float)vs->fbi.yorigin;

    float ra = y_origin ? (yorg + 1.0f - ay) : ay;
    float rb = y_origin ? (yorg + 1.0f - by) : by;
    float rc = y_origin ? (yorg + 1.0f - cy) : cy;

    float dx_ba = bx - ax, dy_ba = by - ay;
    float dx_ca = cx - ax, dy_ca = cy - ay;

    const UINT32 d_fbzm  = vs->reg[fbzMode].u;
    const UINT32 d_fbzcp = vs->reg[fbzColorPath].u;

    const float cfx = FBZCP_CCA_SUBPIXEL_ADJUST(d_fbzcp) ? 0.0f
        : (float)(((INT32)extra->ax & 15) - 8) * (1.0f / 16.0f);
    const float cfy = FBZCP_CCA_SUBPIXEL_ADJUST(d_fbzcp) ? 0.0f
        : (float)(((INT32)extra->ay & 15) - 8) * (1.0f / 16.0f);
    INT32 da, db, dc;

    const double w_startw = (double)(extra->startw);
    const double w_dwdx   = (double)(extra->dwdx);
    const double w_dwdy   = (double)(extra->dwdy);

    if (FBZMODE_WBUFFER_SELECT(d_fbzm) != 0 &&
        FBZMODE_DEPTH_FLOAT_SELECT(d_fbzm) == 0) {
        double iwa = w_startw + (double)cfx * w_dwdx
                              + (double)cfy * w_dwdy;
        da = voodoo_wfloat((INT64)(iwa));
        db = voodoo_wfloat((INT64)(iwa + dx_ba * w_dwdx
                                      + dy_ba * w_dwdy));
        dc = voodoo_wfloat((INT64)(iwa + dx_ca * w_dwdx
                                      + dy_ca * w_dwdy));
        const double itw_inv = 1.0 / 4294967296.0;
        verts[0].itw = (float)(iwa * itw_inv);
        verts[1].itw = (float)((iwa + dx_ba * w_dwdx
                                    + dy_ba * w_dwdy) * itw_inv);
        verts[2].itw = (float)((iwa + dx_ca * w_dwdx
                                    + dy_ca * w_dwdy) * itw_inv);
    } else {
        verts[0].itw = verts[1].itw = verts[2].itw = 0.0f;
        INT64 iza = extra->startz
                  + (INT64)((double)cfx * (double)extra->dzdx
                          + (double)cfy * (double)extra->dzdy);
        INT64 izb = iza + (INT64)(dx_ba * (double)extra->dzdx
                                + dy_ba * (double)extra->dzdy);
        INT64 izc = iza + (INT64)(dx_ca * (double)extra->dzdx
                                + dy_ca * (double)extra->dzdy);
        if (FBZMODE_WBUFFER_SELECT(d_fbzm) == 0) {
            CLAMPED_Z(iza, d_fbzcp, da);
            CLAMPED_Z(izb, d_fbzcp, db);
            CLAMPED_Z(izc, d_fbzcp, dc);
        } else {
            da = voodoo_zfloat(iza);
            db = voodoo_zfloat(izb);
            dc = voodoo_zfloat(izc);
        }
    }

    if (FBZMODE_ENABLE_DEPTH_BIAS(d_fbzm)) {
        int bias = (int)(INT16)vs->reg[zaColor].u;
        da += bias; db += bias; dc += bias;
        if (da < 0) da = 0; else if (da > 0xffff) da = 0xffff;
        if (db < 0) db = 0; else if (db > 0xffff) db = 0xffff;
        if (dc < 0) dc = 0; else if (dc > 0xffff) dc = 0xffff;
    }

    float fblend[3] = { 0.0f, 0.0f, 0.0f };
    {
        const UINT32 d_fogm = (UINT32)extra->r_fogMode;
        if (FOGMODE_ENABLE_FOG(d_fogm) && !FOGMODE_FOG_CONSTANT(d_fogm)) {
            const int zalpha = FOGMODE_FOG_ZALPHA(d_fogm);
            if (zalpha == 0 || zalpha == 3) {
                const INT64 iwa = extra->startw
                  + (INT64)((double)cfx * w_dwdx
                          + (double)cfy * w_dwdy);
                const INT64 itw[3] = {
                    iwa,
                    iwa + (INT64)(dx_ba * w_dwdx
                                + dy_ba * w_dwdy),
                    iwa + (INT64)(dx_ca * w_dwdx
                                + dy_ca * w_dwdy)
                };
                for (int i = 0; i < 3; i++) {
                    if (zalpha == 0) {
                        fblend[i] = (float)((double)(itw[i])
                                  * (1.0 / 4294967296.0));
                    } else {
                        INT32 blend;
                        CLAMPED_W(itw[i], d_fbzcp, blend);
                        fblend[i] = (float)(blend + 1) * (1.0f / 256.0f);
                    }
                }
            } else if (zalpha == 2) {
                const INT64 iza = extra->startz
                  + (INT64)((double)cfx * (double)extra->dzdx
                          + (double)cfy * (double)extra->dzdy);
                const INT64 itz[3] = {
                    iza,
                    iza + (INT64)(dx_ba * (double)extra->dzdx
                                + dy_ba * (double)extra->dzdy),
                    iza + (INT64)(dx_ca * (double)extra->dzdx
                                + dy_ca * (double)extra->dzdy)
                };
                for (int i = 0; i < 3; i++) {
                    INT32 blend;
                    CLAMPED_Z(itz[i], d_fbzcp, blend);
                    fblend[i] = (float)((blend >> 8) + 1)
                              * (1.0f / 256.0f);
                }
            }
        }
        verts[0].fogblend = fblend[0];
        verts[1].fogblend = fblend[1];
        verts[2].fogblend = fblend[2];
    }

    const float zinv = 1.0f / 65535.0f;
    float na = da * zinv, nb = db * zinv, nc = dc * zinv;
    if (FBZMODE_DEPTH_SOURCE_COMPARE(d_fbzm)) {
        float zsrc = (float)(vs->reg[zaColor].u & 0xFFFF) * zinv;
        if (zsrc <= 0.0f) zsrc = GX2_DSC_EPS;
        na = nb = nc = zsrc;
        if (!(FBZMODE_WBUFFER_SELECT(d_fbzm) != 0 &&
              FBZMODE_DEPTH_FLOAT_SELECT(d_fbzm) == 0)) {
            verts[0].itw = da * zinv;
            verts[1].itw = db * zinv;
            verts[2].itw = dc * zinv;
        }
    }
    if (na < GX2_DSC_EPS) na = GX2_DSC_EPS; else if (na > 1.0f) na = 1.0f;
    if (nb < GX2_DSC_EPS) nb = GX2_DSC_EPS; else if (nb > 1.0f) nb = 1.0f;
    if (nc < GX2_DSC_EPS) nc = GX2_DSC_EPS; else if (nc > 1.0f) nc = 1.0f;

    const float pxa = ax, pxb = bx, pxc = cx;
    const float pya = ra, pyb = rb, pyc = rc;

    verts[0].x = pxa * inv_w - 1.0f;
    verts[0].y = 1.0f - pya * inv_h;
    verts[0].z = na;
    verts[0].w = 1.0f;

    verts[1].x = pxb * inv_w - 1.0f;
    verts[1].y = 1.0f - pyb * inv_h;
    verts[1].z = nb;
    verts[1].w = 1.0f;

    verts[2].x = pxc * inv_w - 1.0f;
    verts[2].y = 1.0f - pyc * inv_h;
    verts[2].z = nc;
    verts[2].w = 1.0f;

    verts[0].fbx = ax; verts[0].fby = ra;
    verts[1].fbx = bx; verts[1].fby = rb;
    verts[2].fbx = cx; verts[2].fby = rc;

    float scale = 1.0f / (4096.0f * 255.0f);
    float dscale = 1.0f / (4096.0f * 255.0f);

    verts[0].r = (float)(extra->startr + cfx * (double)extra->drdx
                                   + cfy * (double)extra->drdy) * scale;
    verts[0].g = (float)(extra->startg + cfx * (double)extra->dgdx
                                   + cfy * (double)extra->dgdy) * scale;
    verts[0].b = (float)(extra->startb + cfx * (double)extra->dbdx
                                   + cfy * (double)extra->dbdy) * scale;
    verts[0].a = (float)(extra->starta + cfx * (double)extra->dadx
                                   + cfy * (double)extra->dady) * scale;

    verts[1].r = verts[0].r + (float)extra->drdx * dx_ba * dscale
                             + (float)extra->drdy * dy_ba * dscale;
    verts[1].g = verts[0].g + (float)extra->dgdx * dx_ba * dscale
                             + (float)extra->dgdy * dy_ba * dscale;
    verts[1].b = verts[0].b + (float)extra->dbdx * dx_ba * dscale
                             + (float)extra->dbdy * dy_ba * dscale;
    verts[1].a = verts[0].a + (float)extra->dadx * dx_ba * dscale
                             + (float)extra->dady * dy_ba * dscale;

    verts[2].r = verts[0].r + (float)extra->drdx * dx_ca * dscale
                             + (float)extra->drdy * dy_ca * dscale;
    verts[2].g = verts[0].g + (float)extra->dgdx * dx_ca * dscale
                             + (float)extra->dgdy * dy_ca * dscale;
    verts[2].b = verts[0].b + (float)extra->dbdx * dx_ca * dscale
                             + (float)extra->dbdy * dy_ca * dscale;
    verts[2].a = verts[0].a + (float)extra->dadx * dx_ca * dscale
                             + (float)extra->dady * dy_ca * dscale;

    if (extra->texcount >= 1) {
        const tmu_state *t0 = &vs->tmu[0];
        float tw = (float)(t0->wmask + 1);
        float th = (float)(t0->hmask + 1);
        const float w32 = 1.0f / 4294967296.0f;
        if (tw > 0.0f && th > 0.0f) {
            const double d_st0 = (double)(extra->starts0);
            const double d_tt0 = (double)(extra->startt0);
            const double d_wt0 = (double)(extra->startw0);
            const double d_ds0x = (double)(extra->ds0dx);
            const double d_dt0x = (double)(extra->dt0dx);
            const double d_dw0x = (double)(extra->dw0dx);
            const double d_ds0y = (double)(extra->ds0dy);
            const double d_dt0y = (double)(extra->dt0dy);
            const double d_dw0y = (double)(extra->dw0dy);
            const float f_ds0x = (float)(extra->ds0dx);
            const float f_dt0x = (float)(extra->dt0dx);
            const float f_dw0x = (float)(extra->dw0dx);
            const float f_ds0y = (float)(extra->ds0dy);
            const float f_dt0y = (float)(extra->dt0dy);
            const float f_dw0y = (float)(extra->dw0dy);
            float sa = (float)(d_st0 + cfx * d_ds0x + cfy * d_ds0y);
            float ta = (float)(d_tt0 + cfx * d_dt0x + cfy * d_dt0y);
            float wa = (float)(d_wt0 + cfx * d_dw0x + cfy * d_dw0y);
            float sb = sa + f_ds0x * dx_ba + f_ds0y * dy_ba;
            float tb = ta + f_dt0x * dx_ba + f_dt0y * dy_ba;
            float wb = wa + f_dw0x * dx_ba + f_dw0y * dy_ba;
            float sc = sa + f_ds0x * dx_ca + f_ds0y * dy_ca;
            float tc = ta + f_dt0x * dx_ca + f_dt0y * dy_ca;
            float wc = wa + f_dw0x * dx_ca + f_dw0y * dy_ca;

            if (wa == 0.0f) wa = 1.0f;
            if (wb == 0.0f) wb = 1.0f;
            if (wc == 0.0f) wc = 1.0f;
            float mw = fabsf(wa);
            if (fabsf(wb) > mw) mw = fabsf(wb);
            if (fabsf(wc) > mw) mw = fabsf(wc);
            float k = (mw > 0.0f) ? 1.0f / (mw * w32) : 1.0f;
            float sc0 = k * w32;
            float q0 = (k > 0.0f) ? log2f(k) : 0.0f;
            const float itw = gx2_inv_pow2_dim(t0->wmask);
            const float ith = gx2_inv_pow2_dim(t0->hmask);
            verts[0].s0 = sa * sc0 * itw; verts[0].t0 = ta * sc0 * ith;
            verts[0].w0 = wa * sc0;
            verts[0].q0 = q0;
            verts[1].s0 = sb * sc0 * itw; verts[1].t0 = tb * sc0 * ith;
            verts[1].w0 = wb * sc0;
            verts[1].q0 = q0;
            verts[2].s0 = sc * sc0 * itw; verts[2].t0 = tc * sc0 * ith;
            verts[2].w0 = wc * sc0;
            verts[2].q0 = q0;
        } else {
            for (int i = 0; i < 3; i++)
                verts[i].s0 = verts[i].t0 = verts[i].w0 = verts[i].q0 = 0.0f;
        }

        if (extra->texcount >= 2 && vs->tmu[1].ram) {
            const tmu_state *t1 = &vs->tmu[1];
            float tw1 = (float)(t1->wmask + 1);
            float th1 = (float)(t1->hmask + 1);
            if (tw1 > 0.0f && th1 > 0.0f) {
                const double d_st1 = (double)(extra->starts1);
                const double d_tt1 = (double)(extra->startt1);
                const double d_wt1 = (double)(extra->startw1);
                const double d_ds1x = (double)(extra->ds1dx);
                const double d_dt1x = (double)(extra->dt1dx);
                const double d_dw1x = (double)(extra->dw1dx);
                const double d_ds1y = (double)(extra->ds1dy);
                const double d_dt1y = (double)(extra->dt1dy);
                const double d_dw1y = (double)(extra->dw1dy);
                const float f_ds1x = (float)(extra->ds1dx);
                const float f_dt1x = (float)(extra->dt1dx);
                const float f_dw1x = (float)(extra->dw1dx);
                const float f_ds1y = (float)(extra->ds1dy);
                const float f_dt1y = (float)(extra->dt1dy);
                const float f_dw1y = (float)(extra->dw1dy);
                float sa = (float)(d_st1 + cfx * d_ds1x + cfy * d_ds1y);
                float ta = (float)(d_tt1 + cfx * d_dt1x + cfy * d_dt1y);
                float wa = (float)(d_wt1 + cfx * d_dw1x + cfy * d_dw1y);
                float sb = sa + f_ds1x * dx_ba + f_ds1y * dy_ba;
                float tb = ta + f_dt1x * dx_ba + f_dt1y * dy_ba;
                float wb = wa + f_dw1x * dx_ba + f_dw1y * dy_ba;
                float sc = sa + f_ds1x * dx_ca + f_ds1y * dy_ca;
                float tc = ta + f_dt1x * dx_ca + f_dt1y * dy_ca;
                float wc = wa + f_dw1x * dx_ca + f_dw1y * dy_ca;

                if (wa == 0.0f) wa = 1.0f;
                if (wb == 0.0f) wb = 1.0f;
                if (wc == 0.0f) wc = 1.0f;
                float mw = fabsf(wa);
                if (fabsf(wb) > mw) mw = fabsf(wb);
                if (fabsf(wc) > mw) mw = fabsf(wc);
                float k = (mw > 0.0f) ? 1.0f / (mw * w32) : 1.0f;
                float sc1 = k * w32;
                float q1 = (k > 0.0f) ? log2f(k) : 0.0f;
                const float itw1 = gx2_inv_pow2_dim(t1->wmask);
                const float ith1 = gx2_inv_pow2_dim(t1->hmask);
                verts[0].s1 = sa * sc1 * itw1; verts[0].t1 = ta * sc1 * ith1;
                verts[0].w1 = wa * sc1;
                verts[0].q1 = q1;
                verts[1].s1 = sb * sc1 * itw1; verts[1].t1 = tb * sc1 * ith1;
                verts[1].w1 = wb * sc1;
                verts[1].q1 = q1;
                verts[2].s1 = sc * sc1 * itw1; verts[2].t1 = tc * sc1 * ith1;
                verts[2].w1 = wc * sc1;
                verts[2].q1 = q1;

            } else {
                for (int i = 0; i < 3; i++) {
                    verts[i].s1 = verts[i].t1 = verts[i].w1 = 0.0f;
                    verts[i].q1 = 0.0f;
                }
            }
        }

        for (int i = 0; i < 3; i++) {
            verts[i].lodbase0 = (float)extra->lodbase0;
            verts[i].lodbase1 = (float)extra->lodbase1;
        }
    }

    gx2.vertexCount += 3;
    if (gx2.batchCount) gx2.batches[gx2.batchCount - 1].vertexCount += 3;
}

#else

bool voodoo_ogl_init(voodoo_state *v) { (void)v; return false; }
void voodoo_ogl_shutdown(void) {}
void voodoo_ogl_set_window(voodoo_state *v) { (void)v; }
void voodoo_ogl_swap_buffer(void) {}
void voodoo_ogl_display_refresh(void) {}
void voodoo_ogl_clear(void) {}
void voodoo_ogl_fastfill(void) {}
void voodoo_ogl_invalidate_paltex(int tmu) { (void)tmu; }
void voodoo_ogl_invalidate_ncc(int tmu, int nccMask) { (void)tmu; (void)nccMask; }
void voodoo_ogl_lfb_target(int d) { (void)d; }
void voodoo_ogl_draw_pixel(int x, int y, bool hr, bool ha,
    int r, int g, int b, int a) {
    (void)x;(void)y;(void)hr;(void)ha;(void)r;(void)g;(void)b;(void)a;
}
void voodoo_ogl_draw_pixels2(int x0, int y, int r0, int g0, int b0,
    int r1, int g1, int b1) {
    (void)x0;(void)y;(void)r0;(void)g0;(void)b0;(void)r1;(void)g1;(void)b1;
}
void voodoo_ogl_draw_z(int x, int y, int z) { (void)x;(void)y;(void)z; }
void voodoo_ogl_draw_pixel_pipeline(int x, int y, int r, int g, int b) {
    (void)x;(void)y;(void)r;(void)g;(void)b;
}
UINT32 voodoo_ogl_read_pixel(int x, int y) { (void)x;(void)y; return 0; }
void voodoo_ogl_lfb_gapmark(unsigned physbuf, unsigned x, unsigned y,
    unsigned w, unsigned h) { (void)physbuf;(void)x;(void)y;(void)w;(void)h; }
void voodoo_ogl_lfb_gapmark_depth(unsigned x, unsigned y,
    unsigned w, unsigned h) { (void)x;(void)y;(void)w;(void)h; }
void voodoo_ogl_lfb_gapmark_depth_rect(unsigned x0, unsigned y0,
    unsigned x1, unsigned y1, unsigned w, unsigned h) {
    (void)x0;(void)y0;(void)x1;(void)y1;(void)w;(void)h;
}
void voodoo_ogl_draw_triangle(poly_extra_data *e) { (void)e; }

#endif
