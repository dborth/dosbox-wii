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
 */


#ifndef DOSBOX_VOODOO_IF_H
#define DOSBOX_VOODOO_IF_H

#include "voodoo_compat.h"
#include "paging.h"

typedef struct vdraw {
	Bitu width;
	Bitu height;
	Bitu bpp;
	float vfreq;
	double frame_start;
	bool doublewidth;
	bool doubleheight;

	bool override_on;

	bool screen_update_requested;
	bool screen_update_pending;
} voodoo_draw;


class Voodoo_PageHandler : public PageHandler {
public:
	Voodoo_PageHandler(void *unused) {
		(void)unused;
		flags = PFLAG_NOCODE;
	}

	~Voodoo_PageHandler() {
	}

	Bitu readb(PhysPt addr);
	void writeb(PhysPt addr, Bitu val);
	Bitu readw(PhysPt addr);
	void writew(PhysPt addr, Bitu val);
	Bitu readd(PhysPt addr);
	void writed(PhysPt addr, Bitu val);
};


#if defined(__WIIU__)
class Voodoo_LfbPageHandler : public PageHandler {
public:
	Voodoo_LfbPageHandler(void *unused) {
		(void)unused;
		flags = PFLAG_WRITEABLE | PFLAG_NOCODE;
	}
	Bitu readb(PhysPt addr);
	void writeb(PhysPt addr, Bitu val);
	Bitu readw(PhysPt addr);
	void writew(PhysPt addr, Bitu val);
	Bitu readd(PhysPt addr);
	void writed(PhysPt addr, Bitu val);
	HostPt GetHostWritePt(Bitu phys_page);
};

PageHandler* Voodoo_GetLfbPageHandler();
#define LFB_BAND_OFF  0x400000u
#define LFB_BAND_SIZE 0x400000u
Bit8u *Voodoo_LfbStage(void);
Bit8u *Voodoo_LfbSnap(void);
void   Voodoo_LfbStageReset(void);
bool   voodoo_lfb_direct_sync(void);
bool   Voodoo_LfbStageClean(void);
void   Voodoo_LfbStageMarkClean(void);
void   voodoo_lfb_direct_sync_off(Bit32u off);
void   voodoo_lfb_direct_fold_dirty(int y0, int y1);
void   voodoo_lfb_direct_fold_dirty_now(void);
bool   voodoo_lfb_direct_active(void);
bool   voodoo_lfb_wt_dword(Bit32u bandDword, Bit32u d);
void   Voodoo_LfbDirectUninstall(bool stage_drained = false);
void   Voodoo_LfbDirectInstall(void);
void   voodoo_lfb_direct_drain_to_ram(struct _voodoo_state *vs);
bool   Voodoo_LfbWriteProt(PageHandler *h, Bitu phys_page);
bool   Voodoo_LfbProtArmed(void);
unsigned Voodoo_LfbDirtyNext(unsigned bp);
void   Voodoo_LfbDirtyClear(unsigned bp);
bool   Voodoo_LfbPagePoisoned(unsigned bp);
bool   Voodoo_LfbPageDirty(unsigned bp);
void   Voodoo_LfbProtBoundary(void);
void   Voodoo_LfbProtDisarm(void);
#endif


void Voodoo_Initialize(Bits emulation_type, Bits card_type, bool max_voodoomem);
void Voodoo_Shut_Down();

void Voodoo_PCI_InitEnable(Bitu val);
void Voodoo_PCI_Enable(bool enable);

PageHandler* Voodoo_GetPageHandler();

#endif
