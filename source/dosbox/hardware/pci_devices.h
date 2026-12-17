/*
 *  PCI device implementations, included from pci_bus.cpp
 *  Copyright (C) 2002-2019  The DOSBox Team
 *
 *  Register layouts follow DOSBox and DOSBox-X.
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

#ifndef DOSBOX_PCI_DEVICES_H
#define DOSBOX_PCI_DEVICES_H

class PCI_DeviceImpl : public PCI_Device {
public:
	PCI_DeviceImpl(Bit16u vendor, Bit16u device) : PCI_Device(vendor, device) {}
	Bits ParseReadRegister(Bit8u regnum) override { return regnum; }
	bool OverrideReadRegister(Bit8u , Bit8u* ,
	                          Bit8u* ) override { return false; }
	Bits ParseWriteRegister(Bit8u , Bit8u value) override { return value; }
};

class PCI_HostBridge : public PCI_DeviceImpl {
public:
	PCI_HostBridge() : PCI_DeviceImpl(0x8086, 0x1237) {}
	bool InitializeRegisters(Bit8u registers[256]) override {
		registers[0x04] = 0x06; registers[0x05] = 0x00;
		registers[0x06] = 0x00; registers[0x07] = 0x02;
		registers[0x08] = 0x02;
		registers[0x09] = 0x00; registers[0x0a] = 0x00; registers[0x0b] = 0x06;
		registers[0x0e] = 0x00;
		registers[0x3c] = 0x00; /* no irq */
		return true;
	}
};

class PCI_PIIX3_ISA : public PCI_DeviceImpl {
public:
	PCI_PIIX3_ISA() : PCI_DeviceImpl(0x8086, 0x7000) {}
	bool InitializeRegisters(Bit8u registers[256]) override {
		registers[0x04] = 0x07; registers[0x05] = 0x00;
		registers[0x06] = 0x80; registers[0x07] = 0x02; /* status */
		registers[0x08] = 0x01;
		registers[0x09] = 0x00; registers[0x0a] = 0x01; registers[0x0b] = 0x06;
		registers[0x0e] = 0x00;
		registers[0x3c] = 0x00;
		return true;
	}
};

class PCI_PIIX3_IDE : public PCI_DeviceImpl {
public:
	PCI_PIIX3_IDE() : PCI_DeviceImpl(0x8086, 0x7010) {}
	bool InitializeRegisters(Bit8u registers[256]) override {
		registers[0x04] = 0x01; registers[0x05] = 0x00;
		registers[0x06] = 0x80; registers[0x07] = 0x02;
		registers[0x08] = 0x00;
		registers[0x09] = 0x00; registers[0x0a] = 0x01; registers[0x0b] = 0x01;
		registers[0x0e] = 0x00;
		registers[0x10] = 0xf1; registers[0x11] = 0x01; registers[0x12] = 0x00; registers[0x13] = 0x00;
		registers[0x14] = 0xf5; registers[0x15] = 0x03; registers[0x16] = 0x00; registers[0x17] = 0x00;
		registers[0x18] = 0x71; registers[0x19] = 0x01; registers[0x1a] = 0x00; registers[0x1b] = 0x00;
		registers[0x1c] = 0x75; registers[0x1d] = 0x03; registers[0x1e] = 0x00; registers[0x1f] = 0x00;
		registers[0x3c] = 0x0e;
		return true;
	}
};

static void PCI_S3_SyncAperture(Bit32u base) {
	Bit16u win = (Bit16u)(base >> 16);
	if (vga.s3.la_window == win) return;
	vga.s3.la_window = win;
	VGA_StartUpdateLFB();
}

class PCI_S3_VGA : public PCI_DeviceImpl {
public:
	PCI_S3_VGA() : PCI_DeviceImpl(0x5333, 0x8811) {}
	bool InitializeRegisters(Bit8u registers[256]) override {
		registers[0x04] = 0x23; registers[0x05] = 0x00;
		registers[0x06] = 0x80; registers[0x07] = 0x02;
		registers[0x08] = 0x00;
		registers[0x09] = 0x00; registers[0x0a] = 0x00; registers[0x0b] = 0x03;
		registers[0x0e] = 0x00;
		Bit32u bar0 = (S3_LFB_BASE & 0xfffffff0ul) | 0x8;
		registers[0x10] = (Bit8u)(bar0 & 0xff);
		registers[0x11] = (Bit8u)((bar0 >> 8) & 0xff);
		registers[0x12] = (Bit8u)((bar0 >> 16) & 0xff);
		registers[0x13] = (Bit8u)((bar0 >> 24) & 0xff);
		registers[0x3c] = 0xff; /* no irq */
		return true;
	}
	Bits ParseWriteRegister(Bit8u regnum, Bit8u value) override {
		switch (regnum) {
			case 0x04: return (Bits)(value & 0x23);
			case 0x05: return 0x00;
			case 0x10: return 0x08;
			case 0x11: return 0x00;
			case 0x12:
				PCI_S3_SyncAperture(((Bit32u)pci_cfg_data[PCIId()][0][0x13]<<24)
				                  | (((Bit32u)(value & 0x80))<<16));
				return (Bits)(value & 0x80);
			case 0x13:
				PCI_S3_SyncAperture(((Bit32u)value<<24)
				                  | ((Bit32u)(pci_cfg_data[PCIId()][0][0x12]&0x80)<<16));
				return (Bits)value;
			default: break;
		}
		return (Bits)value;
	}
};

#endif

#include "voodoo.h"

class PCI_SSTDevice : public PCI_Device {
private:
	static const Bit16u vendor = 0x121a;
	Bit16u oscillator_ctr;
	Bit16u pci_ctr;
	Bitu card_type;

public:
	PCI_SSTDevice(Bitu type)
		: PCI_Device(vendor, (type == 2) ? 0x0002 : 0x0001)
	{
		oscillator_ctr = 0;
		pci_ctr = 0;
		card_type = type;
	}

	bool InitializeRegisters(Bit8u registers[256]) {
		for (int i = 0; i < 256; i++) registers[i] = 0;

		registers[0x08] = 0x02;
		registers[0x09] = 0x00;
		registers[0x0a] = 0x00;
		registers[0x0b] = 0x04;
		registers[0x0e] = 0x00;

		registers[0x04] = 0x02;
		registers[0x05] = 0x00;

		registers[0x06] = 0x80;
		registers[0x07] = 0x00;

		Bit32u bar0 = (VOODOO_INITIAL_LFB & 0xFFF00000) | 0x08;
		registers[0x10] = (Bit8u)(bar0 & 0xFF);
		registers[0x11] = (Bit8u)((bar0 >> 8) & 0xFF);
		registers[0x12] = (Bit8u)((bar0 >> 16) & 0xFF);
		registers[0x13] = (Bit8u)((bar0 >> 24) & 0xFF);

		registers[0x3c] = 0xff;

		if (card_type >= 2) {
			registers[0x40] = 0x00;
			registers[0x41] = 0x40;
			registers[0x42] = 0x01;
			registers[0x43] = 0x00;
		}

		return true;
	}

	Bits ParseReadRegister(Bit8u regnum) {
		switch (regnum) {
			case 0x54:
			case 0x55:
			case 0x56:
			case 0x57:
				if (card_type >= 2) return -1;
				break;
			default:
				break;
		}
		return (Bits)regnum;
	}

	bool OverrideReadRegister(Bit8u regnum, Bit8u* rval, Bit8u* rval_mask) {
		if (card_type >= 2) {
			Bit32u counter_val;
			switch (regnum) {
				case 0x54:
					oscillator_ctr++;
					pci_ctr--;
					counter_val = (Bit32u)oscillator_ctr |
					              (((Bit32u)pci_ctr << 16) & 0x0FFF0000);
					*rval = (Bit8u)(counter_val & 0xFF);
					*rval_mask = 0xFF;
					return true;
				case 0x55:
					counter_val = (Bit32u)oscillator_ctr |
					              (((Bit32u)pci_ctr << 16) & 0x0FFF0000);
					*rval = (Bit8u)((counter_val >> 8) & 0xFF);
					*rval_mask = 0xFF;
					return true;
				case 0x56:
					counter_val = (Bit32u)oscillator_ctr |
					              (((Bit32u)pci_ctr << 16) & 0x0FFF0000);
					*rval = (Bit8u)((counter_val >> 16) & 0xFF);
					*rval_mask = 0xFF;
					return true;
				case 0x57:
					counter_val = (Bit32u)oscillator_ctr |
					              (((Bit32u)pci_ctr << 16) & 0x0FFF0000);
					*rval = (Bit8u)((counter_val >> 24) & 0xFF);
					*rval_mask = 0xFF;
					return true;
				default:
					break;
			}
		}
		return false;
	}

	Bits ParseWriteRegister(Bit8u regnum, Bit8u value) {
		switch (regnum) {
			case 0x10: case 0x11: case 0x12: case 0x13: {
				Bit8u* cfg = pci_cfg_data[PCIId()][PCISubfunction()];
				Bit8u newbyte;
				switch (regnum) {
					case 0x10: newbyte = 0x00; break;
					case 0x11: newbyte = 0x00; break;
					case 0x12: newbyte = 0x00; break;
					default:   newbyte = value; break;
				}
				Bit32u bar = ((Bit32u)cfg[0x13] << 24) | ((Bit32u)cfg[0x12] << 16) |
				             ((Bit32u)cfg[0x11] << 8)  |  (Bit32u)cfg[0x10];
				bar = (bar & ~(0xFFu << ((regnum - 0x10) * 8))) |
				      ((Bit32u)newbyte << ((regnum - 0x10) * 8));
				VOODOO_PCI_SetLFB(bar & 0xFFF00000);
				return (Bits)newbyte;
			}

			case 0x40:
				VOODOO_PCI_InitEnable(value & 0x07);
				return (Bits)value;

			case 0xc0:
				VOODOO_PCI_Enable(true);
				return (Bits)value;

			case 0xe0:
				VOODOO_PCI_Enable(false);
				return (Bits)value;

			case 0x04:
				return (Bits)(value & 0x23);
			case 0x05:
				return (Bits)(value & 0x01);

			default:
				break;
		}

		return (Bits)value;
	}
};

static PCI_SSTDevice* SST_PCI = NULL;
