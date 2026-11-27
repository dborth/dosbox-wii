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
