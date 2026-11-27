 /*
 *  Copyright (C) 2002-2021  The DOSBox Team
 */

#ifndef DOSBOX_VOODOO_OPENGL_H
#define DOSBOX_VOODOO_OPENGL_H

#include "dosbox.h"
#include "voodoo_types.h"

bool voodoo_ogl_init(voodoo_state *v);
void voodoo_ogl_shutdown(void);

void voodoo_ogl_set_window(voodoo_state *v);
void voodoo_ogl_swap_buffer(void);
void voodoo_ogl_display_refresh(void);

void voodoo_ogl_clear(void);
void voodoo_ogl_fastfill(void);

void voodoo_ogl_invalidate_paltex(int tmu);
void voodoo_ogl_invalidate_ncc(int tmu, int nccMask);

void voodoo_ogl_lfb_target(int destbuf);
void voodoo_ogl_draw_pixel(int x, int y, bool has_rgb, bool has_alpha,
                           int r, int g, int b, int a);
void voodoo_ogl_draw_pixels2(int x0, int y, int r0, int g0, int b0,
                             int r1, int g1, int b1);
void voodoo_ogl_draw_z(int x, int y, int z);
void voodoo_ogl_draw_pixel_pipeline(int x, int y, int r, int g, int b);
UINT32 voodoo_ogl_read_pixel(int x, int y);

void voodoo_ogl_lfb_gapmark(unsigned physbuf, unsigned x, unsigned y,
                            unsigned w, unsigned h);
void voodoo_ogl_lfb_gapmark_depth(unsigned x, unsigned y,
                                  unsigned w, unsigned h);
void voodoo_ogl_lfb_gapmark_depth_rect(unsigned x0, unsigned y0,
                                       unsigned x1, unsigned y1,
                                       unsigned w, unsigned h);

void voodoo_ogl_draw_triangle(poly_extra_data *extra);

#endif
