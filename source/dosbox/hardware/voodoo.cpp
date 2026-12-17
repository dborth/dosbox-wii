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

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "dosbox.h"
#include "logging.h"
#include "setup.h"
#include "cross.h"
#include "control.h"

#include "paging.h"
#include "mem.h"

#include "voodoo.h"
#include "voodoo_compat.h"
#include "voodoo_interface.h"
#include "voodoo_emu.h"
#include "pci_bus.h"

class VOODOO;
static VOODOO* voodoo_dev = NULL;
static bool voodoo_accelerated = false;

static uint32_t voodoo_current_lfb = (VOODOO_INITIAL_LFB & 0xffff0000);
static bool voodoo_pci_enabled = false;

static bool voodoo_lfb_mapped = false;

static void voodoo_map_lfb(void) {
	PageHandler* handler = VOODOO_GetPageHandler();
	if (handler && voodoo_current_lfb != 0) {
		MEM_SetHWWindow(voodoo_current_lfb >> 12,
		                VOODOO_PAGES, handler);
#ifdef __WIIU__
		if (voodoo_accelerated && v && v->active) {
			PageHandler *lh = Voodoo_GetLfbPageHandler();
			if (lh) MEM_AddHWWindow((voodoo_current_lfb + 0x400000) >> 12,
			                        VOODOO_LFB_PAGES, lh);
		}
#endif
		voodoo_lfb_mapped = true;
	}
}

static void voodoo_unmap_lfb(void) {
	if (!voodoo_lfb_mapped) return;
	MEM_SetHWWindow(voodoo_current_lfb >> 12, VOODOO_PAGES, NULL);
#ifdef __WIIU__
	MEM_ClearHWWindow((voodoo_current_lfb + 0x400000) >> 12);
	Voodoo_LfbStageReset();
#endif
	voodoo_lfb_mapped = false;
}

static const Bit32u voodoo_alias_bases[] = { 0x70000000u, 0xF4000000u };

static void voodoo_map_aliases(void) {
	PageHandler* handler = VOODOO_GetPageHandler();
	if (!handler) return;
	for (Bitu i = 0; i < sizeof(voodoo_alias_bases)/sizeof(voodoo_alias_bases[0]); i++) {
		Bit32u base = voodoo_alias_bases[i] & VOODOO_LFB_ALIGNMASK;
		if (base == voodoo_current_lfb) continue;
		if (MEM_AddHWWindow(base >> 12, VOODOO_PAGES, handler) >= 0) {
#ifdef __WIIU__
			if (voodoo_accelerated && v && v->active) {
				PageHandler *lh = Voodoo_GetLfbPageHandler();
				if (lh) MEM_AddHWWindow((base + 0x400000) >> 12,
				                        VOODOO_LFB_PAGES, lh);
			}
#endif
		}
	}
}

static void voodoo_unmap_aliases(void) {
	for (Bitu i = 0; i < sizeof(voodoo_alias_bases)/sizeof(voodoo_alias_bases[0]); i++) {
		Bit32u base = voodoo_alias_bases[i] & VOODOO_LFB_ALIGNMASK;
		MEM_ClearHWWindow(base >> 12);
		MEM_ClearHWWindow((base + 0x400000) >> 12);
	}
}

#ifdef __WIIU__
void Voodoo_LfbDirectUninstall(bool stage_drained) {
	MEM_ClearHWWindow((voodoo_current_lfb + 0x400000) >> 12);
	for (Bitu i = 0; i < sizeof(voodoo_alias_bases)/sizeof(voodoo_alias_bases[0]); i++) {
		Bit32u base = voodoo_alias_bases[i] & VOODOO_LFB_ALIGNMASK;
		if (base != voodoo_current_lfb)
			MEM_ClearHWWindow((base + 0x400000) >> 12);
	}
	if (stage_drained || (!Voodoo_LfbStageClean() && voodoo_lfb_direct_sync()))
		Voodoo_LfbStageMarkClean();
	Voodoo_LfbProtDisarm();
}

void Voodoo_LfbDirectInstall(void) {
	if (!voodoo_lfb_mapped || !voodoo_accelerated || !v || !v->active) return;
	PageHandler *lh = Voodoo_GetLfbPageHandler();
	if (!lh) return;
	MEM_AddHWWindow((voodoo_current_lfb + 0x400000) >> 12,
	                VOODOO_LFB_PAGES, lh);
	for (Bitu i = 0; i < sizeof(voodoo_alias_bases)/sizeof(voodoo_alias_bases[0]); i++) {
		Bit32u base = voodoo_alias_bases[i] & VOODOO_LFB_ALIGNMASK;
		if (base != voodoo_current_lfb)
			MEM_AddHWWindow((base + 0x400000) >> 12,
			                VOODOO_LFB_PAGES, lh);
	}
}
#endif

class VOODOO : public Module_base {
private:
	Bits emulation_type;
public:
	VOODOO(Section* configuration) : Module_base(configuration) {
		emulation_type = -1;

		Section_prop* section = static_cast<Section_prop*>(configuration);
		std::string voodoo_type_str(section->Get_string("voodoo_card"));

		if (voodoo_type_str == "false") {
			emulation_type = VOODOO_EMU_TYPE_OFF;
		} else if (voodoo_type_str == "software") {
			emulation_type = VOODOO_EMU_TYPE_SOFTWARE;
		} else if (voodoo_type_str == "opengl") {
			emulation_type = VOODOO_EMU_TYPE_ACCELERATED;
		} else {
			emulation_type = VOODOO_EMU_TYPE_OFF;
		}
		voodoo_accelerated = (emulation_type == VOODOO_EMU_TYPE_ACCELERATED);

		Bits card_type = 1;
		bool max_voodoomem = section->Get_bool("voodoo_maxmem");

		if (emulation_type > VOODOO_EMU_TYPE_OFF) {
			Voodoo_Initialize(emulation_type, card_type, max_voodoomem);

#if defined(PCI_FUNCTIONALITY_ENABLED)
			LOG(LOG_VOODOO, LOG_NORMAL)("Voodoo 3Dfx LFB at 0x%08x",
			                            voodoo_current_lfb);
			PCI_AddSST_Device((Bitu)card_type);
#endif
		}
	}

	~VOODOO() {
#if defined(PCI_FUNCTIONALITY_ENABLED)
		PCI_RemoveSST_Device();
#endif
		if (emulation_type <= VOODOO_EMU_TYPE_OFF) return;

		Voodoo_Shut_Down();
		emulation_type = -1;
	}

	void PCI_InitEnable(Bitu val) {
		if (emulation_type > VOODOO_EMU_TYPE_OFF) {
			Voodoo_PCI_InitEnable(val);
		}
	}

	void PCI_Enable(bool enable) {
		if (emulation_type > VOODOO_EMU_TYPE_OFF) {
			Voodoo_PCI_Enable(enable);
		}
	}

	PageHandler* GetPageHandler() {
		if (emulation_type > VOODOO_EMU_TYPE_OFF)
			return Voodoo_GetPageHandler();
		return NULL;
	}
};

void VOODOO_PCI_InitEnable(Bitu val) {
	if (voodoo_dev != NULL)
		voodoo_dev->PCI_InitEnable(val);
}

void VOODOO_PCI_Enable(bool enable) {
	if (voodoo_dev != NULL)
		voodoo_dev->PCI_Enable(enable);
}

void VOODOO_PCI_SetLFB(uint32_t lfbaddr) {
	lfbaddr &= VOODOO_LFB_ALIGNMASK;
	if (lfbaddr == voodoo_current_lfb)
		return;
	if (voodoo_lfb_mapped) voodoo_unmap_lfb();
	voodoo_current_lfb = lfbaddr;
	voodoo_map_lfb();
}

bool VOODOO_PCI_CheckLFBPage(Bitu page) {
	if (voodoo_current_lfb != 0 &&
	    (page >= (voodoo_current_lfb >> 12)) &&
	    (page < (voodoo_current_lfb >> 12) + VOODOO_PAGES))
		return true;
	return false;
}

PageHandler* VOODOO_GetPageHandler() {
	if (voodoo_dev != NULL)
		return voodoo_dev->GetPageHandler();
	return NULL;
}

static void VOODOO_Destroy(Section* /*sec*/) {
	if (voodoo_dev != NULL) {
		voodoo_unmap_aliases();
		voodoo_unmap_lfb();
		delete voodoo_dev;
		voodoo_dev = NULL;
	}
}

void VOODOO_Init(Section* sec) {
	sec->AddDestroyFunction(&VOODOO_Destroy, true);

	voodoo_pci_enabled = true;

	voodoo_current_lfb = VOODOO_INITIAL_LFB & VOODOO_LFB_ALIGNMASK;
	if (voodoo_current_lfb < (MEM_TotalPages() * 4096))
		voodoo_current_lfb = (Bitu)(MEM_TotalPages() * 4096);

	voodoo_current_lfb += ~VOODOO_LFB_ALIGNMASK;
	voodoo_current_lfb &= VOODOO_LFB_ALIGNMASK;

	voodoo_dev = new VOODOO(sec);

	voodoo_map_lfb();
	voodoo_map_aliases();
}
