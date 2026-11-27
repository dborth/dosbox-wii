/*
 *  Copyright (C) 2002-2021  The DOSBox Team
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
 *
 *  Adapted for DOSBox 0.74:
 *  - PageHandler signatures use Bitu (not uint8/16/32)
 *  - RENDER_SetSize call adapted for 0.74 signature (7 params)
 *  - CPU_Core_Dyn_X86_Save/RestoreDHFPUState stubbed via voodoo_compat.h
 */


#include <stdlib.h>
#include <math.h>
#include <string.h>

#include "dosbox.h"
#include "cross.h"
#include "logging.h"
#include "vga.h"
#include "pic.h"
#include "paging.h"
#include "render.h"

#include "voodoo.h"
#include "voodoo_compat.h"
#include "voodoo_interface.h"
#include "voodoo_emu.h"
#include <cstring>


static voodoo_draw vdraw;



Voodoo_PageHandler * voodoo_pagehandler;


static INLINE PhysPt voodoo_lin_to_phys(PhysPt linAddr) {
	return PAGING_GetPhysicalAddress(linAddr);
}


#define VC_SCOPE(k) do {} while (0)
#define VC_CLS(a) do {} while (0)

Bitu Voodoo_PageHandler::readb(PhysPt addr) {
    (void)addr;
	return (Bitu)(Bit8u)-1;
}

void Voodoo_PageHandler::writeb(PhysPt addr, Bitu val) {
    (void)addr;
    (void)val;
}

Bitu Voodoo_PageHandler::readw(PhysPt addr) {
	VC_SCOPE(1);
	addr = voodoo_lin_to_phys(addr);
    if (addr & 1) {
        LOG_MSG("voodoo readw unaligned");
        return (Bitu)(Bit16u)-1;
    }

	Bit32u retval = voodoo_r((addr >> 2) & 0x3FFFFF);
	if (addr & 3)
		retval >>= 16;
	else
		retval &= 0xffff;

	return (Bitu)(Bit16u)retval;
}

void Voodoo_PageHandler::writew(PhysPt addr, Bitu val) {
	VC_SCOPE(0);
	VC_CLS(addr);
	addr = voodoo_lin_to_phys(addr);
	if (addr & 1u) {
        LOG_MSG("voodoo writew unaligned");
        return;
    }

	if (addr & 3u)
		voodoo_w((addr >> 2u) & 0x3FFFFFu, (UINT32)(val << 16u), 0xffff0000u);
	else
		voodoo_w((addr >> 2u) & 0x3FFFFFu, (UINT32)val, 0x0000ffffu);
}

Bitu Voodoo_PageHandler::readd(PhysPt addr) {
	VC_SCOPE(1);
	addr = voodoo_lin_to_phys(addr);
	if (!(addr & 3)) {
		return (Bitu)voodoo_r((addr >> 2) & 0x3FFFFF);
	} else {
		if (!(addr & 1)) {
			Bit32u low = voodoo_r((addr >> 2) & 0x3FFFFF);
			Bit32u high = voodoo_r(((addr >> 2) + 1) & 0x3FFFFF);
			return (Bitu)((low >> 16) | (high << 16));
		} else {
			LOG_MSG("voodoo readd unaligned");
		}
	}
	return 0xffffffff;
}


void Voodoo_PageHandler::writed(PhysPt addr, Bitu val) {
	VC_SCOPE(0);
	VC_CLS(addr);
	addr = voodoo_lin_to_phys(addr);
	if (!(addr & 3)) {
		const UINT32 off = (addr >> 2) & 0x3FFFFF;
		voodoo_w(off, (Bit32u)val, 0xffffffff);
	} else {
		if (!(addr & 1)) {
			voodoo_w((addr >> 2) & 0x3FFFFF, (Bit32u)(val << 16), 0xffff0000);
			voodoo_w(((addr >> 2) + 1) & 0x3FFFFF, (Bit32u)(val >> 16), 0x0000ffff);
		} else {
			Bit32u val1 = voodoo_r((addr >> 2) & 0x3FFFFF);
			Bit32u val2 = voodoo_r(((addr >> 2) + 1) & 0x3FFFFF);
			if ((addr & 3) == 1) {
				val1 = (val1 & 0xffffff) | (((Bit32u)val & 0xff) << 24);
				val2 = (val2 & 0xff000000) | ((Bit32u)val >> 8);
			} else if ((addr & 3) == 3) {
				val1 = (val1 & 0xff) | (((Bit32u)val & 0xffffff) << 8);
				val2 = (val2 & 0xffffff00) | ((Bit32u)val >> 24);
			} else E_Exit("???");
			voodoo_w((addr >> 2) & 0x3FFFFF, val1, 0xffffffff);
			voodoo_w(((addr >> 2) + 1) & 0x3FFFFF, val2, 0xffffffff);
		}
	}
}





static uint32_t s_vtimer_fires = 0;


static void Voodoo_VerticalTimer(Bitu /*val*/) {
	s_vtimer_fires++;
	vdraw.frame_start = PIC_FullIndex();
	PIC_AddEvent(Voodoo_VerticalTimer, vdraw.vfreq);


	if (v->fbi.vblank_flush_pending) {
		voodoo_vblank_flush();
	}

	if (vdraw.override_on) {
		if (!RENDER_StartUpdate()) return; // frameskip

		rectangle r;
		r.min_x = r.min_y = 0;
		r.max_x = (int)v->fbi.width;
		r.max_y = (int)v->fbi.height;

		Bit16u *viewbuf = (Bit16u *)(v->fbi.ram + v->fbi.rgboffs[v->fbi.frontbuf]);
#if defined(WORDS_BIGENDIAN) || defined(GEKKO)
		Bit16u scanline[1280];
		memset(scanline, 0, sizeof(scanline));
		for (Bitu i = 0; i < v->fbi.height; i++) {
			for (Bitu px = 0; px < v->fbi.width; px++) {
				Bit16u p = viewbuf[px];
				scanline[px] = (Bit16u)((p << 8) | (p >> 8));
			}
			RENDER_DrawLine((Bit8u*)scanline);
			viewbuf += v->fbi.rowpixels;
		}
#else
		for (Bitu i = 0; i < v->fbi.height; i++) {
			RENDER_DrawLine((Bit8u*)viewbuf);
			viewbuf += v->fbi.rowpixels;
		}
#endif
		RENDER_EndUpdate(false);
	}
}

bool Voodoo_GetRetrace() {
	double time_in_frame = PIC_FullIndex() - vdraw.frame_start;
	double vfreq = vdraw.vfreq;
	if (vfreq <= 0.0) return false;
	if (v->output_on) {
		double rtime = fmod(time_in_frame / vfreq, 1.0);
		return rtime > 0.95;
	}
	return false;
}

double Voodoo_GetVRetracePosition() {
	double time_in_frame = PIC_FullIndex() - vdraw.frame_start;
	double vfreq = vdraw.vfreq;
	if (vfreq <= 0.0) return 0.0;
	if (v->output_on)
		return fmod(time_in_frame / vfreq, 1.0);
	return 0.0;
}

double Voodoo_GetHRetracePosition() {
	double time_in_frame = PIC_FullIndex() - vdraw.frame_start;
	double hfreq = vdraw.vfreq * 100.0;
	if (hfreq <= 0.0) return 0.0;
	if (v->output_on)
		return fmod(time_in_frame / hfreq, 1.0);
	return 0.0;
}

static void Voodoo_UpdateScreen(void) {
	RENDER_EndUpdate(true);

	const bool want_display = v->clock_enabled && v->output_on;

	if (want_display && !vdraw.override_on) {
		LOG_MSG("VOODOO: display ON (%ux%u)", (unsigned)v->fbi.width,
		        (unsigned)v->fbi.height);
		vdraw.vfreq = 1000.0f / 60.0f;
		VGA_SetOverride(true);
		vdraw.override_on = true;
		vdraw.height = v->fbi.height;


		RENDER_SetSize(v->fbi.width, v->fbi.height, 16,
		               1000.0f / vdraw.vfreq, ((double)v->fbi.width / v->fbi.height) * (3.0 / 4.0),
		               false, false);

	}
	else if (!want_display && vdraw.override_on) {
		LOG_MSG("VOODOO: display OFF (fbi %ux%u, clock=%d out=%d)",
		        (unsigned)v->fbi.width, (unsigned)v->fbi.height,
		        v->clock_enabled ? 1 : 0, v->output_on ? 1 : 0);
		VGA_SetOverride(false);
		vdraw.override_on = false;
	}

	if (v->clock_enabled && !v->active) {
		vdraw.vfreq = 1000.0f / 60.0f;
		voodoo_activate();
		PIC_RemoveEvents(Voodoo_VerticalTimer);
		Voodoo_VerticalTimer(0);
	}
	else if (!v->clock_enabled && v->active) {
		PIC_RemoveEvents(Voodoo_VerticalTimer);
		voodoo_leave();
	}

	if (vdraw.override_on && (v->fbi.height != vdraw.height)) {
		LOG_MSG("VOODOO: resolution change %ux%u → %ux%u",
		        (unsigned)vdraw.width, (unsigned)vdraw.height,
		        (unsigned)v->fbi.width, (unsigned)v->fbi.height);
		vdraw.width = v->fbi.width;
		vdraw.height = v->fbi.height;


		RENDER_SetSize(v->fbi.width, v->fbi.height, 16,
		               1000.0f / vdraw.vfreq, ((double)v->fbi.width / v->fbi.height) * (3.0 / 4.0),
		               false, false);

	}

	vdraw.screen_update_requested = false;
}

static void Voodoo_CheckScreenUpdate(Bitu /*val*/) {
	vdraw.screen_update_pending = false;
	if (vdraw.screen_update_requested) {
		vdraw.screen_update_pending = true;
		Voodoo_UpdateScreen();
		PIC_AddEvent(Voodoo_CheckScreenUpdate, 100.0f);
	}
}

void Voodoo_UpdateScreenStart() {

	vdraw.screen_update_requested = true;
	if (!vdraw.screen_update_pending) {
		vdraw.screen_update_pending = true;
		PIC_AddEvent(Voodoo_CheckScreenUpdate, 0.0f);
	}

}

void Voodoo_Output_Enable(bool enabled) {
	if (v->output_on != enabled) {
		v->output_on = enabled;
		Voodoo_UpdateScreenStart();
	}
}

void Voodoo_ReleaseDisplayForProgramExit(void) {
	if (!v) return;
	if (v->output_on)
		Voodoo_Output_Enable(false);

	static bool s_coldcaptured;
	static voodoo_reg s_coldreg[0x400];
	static UINT8 s_colddac[8];
	static UINT32 s_coldinit;
	static UINT8 s_coldfrontbuf, s_coldbackbuf;
	static bool s_coldoppending;
	if (!s_coldcaptured) {
		memcpy(s_coldreg, v->reg, sizeof(s_coldreg));
		memcpy(s_colddac, v->dac.reg, sizeof(s_colddac));
		s_coldinit = v->pci.init_enable;
		s_coldfrontbuf = v->fbi.frontbuf;
		s_coldbackbuf = v->fbi.backbuf;
		s_coldoppending = v->pci.op_pending;
		s_coldcaptured = true;
	}
	memcpy(v->reg, s_coldreg, sizeof(s_coldreg));
	memcpy(v->dac.reg, s_colddac, sizeof(s_colddac));
	v->pci.init_enable = s_coldinit;
	v->pci.op_pending = s_coldoppending;
	v->fbi.frontbuf = s_coldfrontbuf;
	v->fbi.backbuf = s_coldbackbuf;
	v->dac.read_result = 0;
	v->fbi.vblank_flush_pending = false;
	if (v->active) {
		PIC_RemoveEvents(Voodoo_VerticalTimer);
		voodoo_leave();
	}
	v->clock_enabled = false;
	v->active = false;
}

void Voodoo_Initialize(Bits emulation_type, Bits card_type, bool max_voodoomem) {
	if ((emulation_type <= 0) || (emulation_type > 2)) return;

	int board = VOODOO_1;

	switch (card_type) {
		case 1:
			if (max_voodoomem) board = VOODOO_1_DTMU;
			else board = VOODOO_1;
			break;
		case 2:
			board = VOODOO_2;
			break;
		default:
			E_Exit("invalid voodoo card type specified");
			break;
	}

	voodoo_pagehandler = new Voodoo_PageHandler(NULL);

	v = new voodoo_state;

	vdraw.vfreq = 1000.0f / 60.0f;

	voodoo_init(board);
}

void Voodoo_Shut_Down() {
	PIC_RemoveEvents(Voodoo_VerticalTimer);
	PIC_RemoveEvents(Voodoo_CheckScreenUpdate);
	voodoo_shutdown();

	if (v != NULL) {
		delete v;
		v = NULL;
	}
	if (voodoo_pagehandler != NULL) {
		delete voodoo_pagehandler;
		voodoo_pagehandler = NULL;
	}
}

void Voodoo_PCI_InitEnable(Bitu val) {

	LOG_MSG("VOODOO: initEnable wr %x", (unsigned)val);
	v->pci.init_enable = (UINT32)val;

}

void Voodoo_PCI_Enable(bool enable) {

	v->clock_enabled = enable;
	CPU_Core_Dyn_X86_SaveDHFPUState();
	Voodoo_UpdateScreenStart();
	CPU_Core_Dyn_X86_RestoreDHFPUState();

}

PageHandler* Voodoo_GetPageHandler() {
	return voodoo_pagehandler;
}
