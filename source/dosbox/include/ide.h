/*
 *  IDE ATA controller emulation
 *  Copyright (C) 2012-2022 Jonathan Campbell
 *
 *  Ported from DOSBox-X (include/ide.h): ATA only.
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

#ifndef DOSBOX_IDE_H
#define DOSBOX_IDE_H

#include "setup.h"

#define MAX_IDE_CONTROLLERS 	8

void IDE_Auto(signed char &index,bool &slave);
void IDE_Hard_Disk_Attach(signed char index,bool slave,unsigned char bios_disk_index);
void IDE_Hard_Disk_Detach(unsigned char bios_disk_index);
bool IDE_controller_occupied(signed char index, bool slave);

void IDE_EmuINT13DiskReadByBIOS(unsigned char disk,unsigned int cyl,unsigned int head,unsigned int sect);
void IDE_EmuINT13DiskReadByBIOS_LBA(unsigned char disk,Bit64u lba);
void IDE_ResetDiskByBIOS(unsigned char disk);
bool IDE_GetPhysGeometry(unsigned char disk,Bit32u &heads,Bit32u &cyl,Bit32u &sect,Bit32u &size, Bit64u &LBA);

void IDE_Primary_Init(Section *sec);
void IDE_Secondary_Init(Section *sec);

#endif
