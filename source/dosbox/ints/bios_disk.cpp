/*
 *  Copyright (C) 2002-2019  The DOSBox Team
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


#include "dosbox.h"
#include "governor.h"
#include "callback.h"
#include "bios.h"
#include "bios_disk.h"
#include "paging.h"
#include "regs.h"
#if C_FDC
#include "cpu.h"
#endif
#include "mem.h"
#include "dos_inc.h" /* for Drives[] */
#include "../dos/drives.h"
#include "mapper.h"
#include "ide.h"
#include "cpu.h"
#include "pic.h"
#include "int10.h"
#include "fio_worker.h"
#include "keepalloc.h"
#include <stdint.h>
#if defined(__WIIU__)
#include <vector>
#endif

#ifdef HW_RVL
#define DISKCACHE_SLOTS		64
#define DISKCACHE_BLOCK		4096
#else
#define DISKCACHE_SLOTS		1024
#define DISKCACHE_BLOCK		32768
#endif
#define DISKCACHE_BUCKETS	(DISKCACHE_SLOTS*2)

struct DiskCacheSlot {
	const imageDisk * owner;
	Bit32u block;
	Bit32u len;
	Bits prev, next, hnext;
};

static KeepBlock diskcache_block;
static Bit8u * diskcache_mem;
static bool diskcache_failed;
static DiskCacheSlot diskcache_slots[DISKCACHE_SLOTS];
static Bits diskcache_bucket[DISKCACHE_BUCKETS];
static Bits diskcache_head, diskcache_tail;

static inline bool DiskCache_Fits(Bit32u sector_size) {
	return sector_size != 0 && sector_size <= DISKCACHE_BLOCK && (DISKCACHE_BLOCK % sector_size) == 0;
}

static inline Bitu DiskCache_Hash(const imageDisk * owner, Bit32u block) {
	return (Bitu)((((uintptr_t)owner >> 4) ^ (block * 2654435761u)) & (DISKCACHE_BUCKETS-1));
}

static void DiskCache_Unlink(Bits s) {
	DiskCacheSlot & x = diskcache_slots[s];
	if (x.prev >= 0) diskcache_slots[x.prev].next = x.next; else diskcache_head = x.next;
	if (x.next >= 0) diskcache_slots[x.next].prev = x.prev; else diskcache_tail = x.prev;
}

static void DiskCache_PushFront(Bits s) {
	DiskCacheSlot & x = diskcache_slots[s];
	x.prev = -1;
	x.next = diskcache_head;
	if (diskcache_head >= 0) diskcache_slots[diskcache_head].prev = s; else diskcache_tail = s;
	diskcache_head = s;
}

static void DiskCache_PushBack(Bits s) {
	DiskCacheSlot & x = diskcache_slots[s];
	x.next = -1;
	x.prev = diskcache_tail;
	if (diskcache_tail >= 0) diskcache_slots[diskcache_tail].next = s; else diskcache_head = s;
	diskcache_tail = s;
}

static void DiskCache_Reset(void) {
	for (Bits i = 0; i < DISKCACHE_BUCKETS; i++) diskcache_bucket[i] = -1;
	for (Bits i = 0; i < DISKCACHE_SLOTS; i++) {
		diskcache_slots[i].owner = NULL;
		diskcache_slots[i].prev = i - 1;
		diskcache_slots[i].next = (i + 1 < DISKCACHE_SLOTS) ? i + 1 : -1;
		diskcache_slots[i].hnext = -1;
	}
	diskcache_head = 0;
	diskcache_tail = DISKCACHE_SLOTS - 1;
}

static bool DiskCache_Ready(void) {
	if (diskcache_mem) return true;
	if (diskcache_failed) return false;
	diskcache_mem = (Bit8u *)Keep_Get(diskcache_block, (size_t)DISKCACHE_SLOTS * DISKCACHE_BLOCK, 0, true);
	if (!diskcache_mem) {
		diskcache_failed = true;
		LOG_MSG("Disk image cache: no memory for %d KB, images are read sector by sector", DISKCACHE_SLOTS * (DISKCACHE_BLOCK / 1024));
		return false;
	}
	DiskCache_Reset();
	return true;
}

static Bits DiskCache_Find(const imageDisk * owner, Bit32u block) {
	for (Bits s = diskcache_bucket[DiskCache_Hash(owner, block)]; s >= 0; s = diskcache_slots[s].hnext)
		if (diskcache_slots[s].owner == owner && diskcache_slots[s].block == block) return s;
	return -1;
}

static void DiskCache_Free(Bits s) {
	DiskCacheSlot & x = diskcache_slots[s];
	Bits * link = &diskcache_bucket[DiskCache_Hash(x.owner, x.block)];
	while (*link != s) link = &diskcache_slots[*link].hnext;
	*link = x.hnext;
	x.owner = NULL;
	x.hnext = -1;
	DiskCache_Unlink(s);
	DiskCache_PushBack(s);
}

static Bits DiskCache_Take(const imageDisk * owner, Bit32u block) {
	if (diskcache_slots[diskcache_tail].owner) DiskCache_Free(diskcache_tail);
	Bits s = diskcache_tail;
	DiskCacheSlot & x = diskcache_slots[s];
	Bitu h = DiskCache_Hash(owner, block);
	x.owner = owner;
	x.block = block;
	x.len = 0;
	x.hnext = diskcache_bucket[h];
	diskcache_bucket[h] = s;
	DiskCache_Unlink(s);
	DiskCache_PushFront(s);
	return s;
}

static void DiskCache_Forget(const imageDisk * owner) {
	if (!diskcache_mem) return;
	for (Bits s = 0; s < DISKCACHE_SLOTS; s++)
		if (diskcache_slots[s].owner == owner) DiskCache_Free(s);
}

static void DiskCache_Write(const imageDisk * owner, Bit32u bytenum, const void * data, Bit32u size) {
	if (!diskcache_mem) return;
	Bits s = DiskCache_Find(owner, bytenum / DISKCACHE_BLOCK);
	if (s < 0) return;
	DiskCacheSlot & x = diskcache_slots[s];
	Bit32u in = bytenum % DISKCACHE_BLOCK;
	if (in > x.len) {
		DiskCache_Free(s);
		return;
	}
	memcpy(diskcache_mem + (size_t)s * DISKCACHE_BLOCK + in, data, size);
	if (in + size > x.len) x.len = in + size;
}




diskGeo DiskGeometryList[] = {
	{ 160,  8, 1, 40, 0},
	{ 180,  9, 1, 40, 0},
	{ 200, 10, 1, 40, 0},
	{ 320,  8, 2, 40, 1},
	{ 360,  9, 2, 40, 1},
	{ 400, 10, 2, 40, 1},
	{ 720,  9, 2, 80, 3},
	{1200, 15, 2, 80, 2},
	{1440, 18, 2, 80, 4},
	{2880, 36, 2, 80, 6},
	{0, 0, 0, 0, 0}
};

Bitu call_int13;
Bitu diskparm0, diskparm1;
static Bit8u last_status;
static Bit8u last_drive;
Bit16u imgDTASeg;
RealPt imgDTAPtr;
DOS_DTA *imgDTA;
bool killRead;
static bool swapping_requested;

void CMOS_SetRegister(Bitu regNr, Bit8u val); //For setting equipment word

/* 2 floppys and 2 harddrives, max */
imageDisk *imageDiskList[MAX_DISK_IMAGES];
#if C_FDC
bool imageDiskChange[MAX_DISK_IMAGES];
#endif
imageDisk *diskSwap[MAX_SWAPPABLE_DISKS];
Bit32s swapPosition;
#if C_FDC
Bitu floppyparm0, floppyparm1;
#endif

#if C_FDC
void updateFloppyDPT(void) {
	for (unsigned int fi=0;fi < 2;fi++) {
		PhysPt tp = CALLBACK_PhysPointer(fi==0 ? floppyparm0 : floppyparm1);
		Bit32u tmpheads = 2, tmpcyl = 80, tmpsect = 18, tmpsize = 512;
		if (imageDiskList[fi])
			imageDiskList[fi]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);
		else if (fi != 0) {
			for (unsigned int i=0;i < 11;i++) phys_writeb(tp+i,0);
			continue;
		}
		phys_writeb(tp+0,0xAF);
		phys_writeb(tp+1,0x02);
		phys_writeb(tp+2,0x25);
		phys_writeb(tp+3,(Bit8u)(tmpsize==128?0:tmpsize==256?1:tmpsize==1024?3:tmpsize==2048?4:2));
		phys_writeb(tp+4,(Bit8u)tmpsect);
		phys_writeb(tp+5,0x1B);
		phys_writeb(tp+6,0xFF);
		phys_writeb(tp+7,0x6C);
		phys_writeb(tp+8,0xF6);
		phys_writeb(tp+9,0x0F);
		phys_writeb(tp+10,0x08);
	}
}
#endif

void updateDPT(void) {
	Bit32u tmpheads, tmpcyl, tmpsect, tmpsize;
	if(imageDiskList[2] != NULL) {
		PhysPt dp0physaddr=CALLBACK_PhysPointer(diskparm0);
		imageDiskList[2]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);
		phys_writew(dp0physaddr,(Bit16u)tmpcyl);
		phys_writeb(dp0physaddr+0x2,(Bit8u)tmpheads);
		phys_writew(dp0physaddr+0x3,0);
		phys_writew(dp0physaddr+0x5,(Bit16u)-1);
		phys_writeb(dp0physaddr+0x7,0);
		phys_writeb(dp0physaddr+0x8,(0xc0 | (((imageDiskList[2]->heads) > 8) << 3)));
		phys_writeb(dp0physaddr+0x9,0);
		phys_writeb(dp0physaddr+0xa,0);
		phys_writeb(dp0physaddr+0xb,0);
		phys_writew(dp0physaddr+0xc,(Bit16u)tmpcyl);
		phys_writeb(dp0physaddr+0xe,(Bit8u)tmpsect);
	}
	if(imageDiskList[3] != NULL) {
		PhysPt dp1physaddr=CALLBACK_PhysPointer(diskparm1);
		imageDiskList[3]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);
		phys_writew(dp1physaddr,(Bit16u)tmpcyl);
		phys_writeb(dp1physaddr+0x2,(Bit8u)tmpheads);
		phys_writeb(dp1physaddr+0xe,(Bit8u)tmpsect);
	}
}

void incrementFDD(void) {
	Bit16u equipment=mem_readw(BIOS_CONFIGURATION);
	if(equipment&1) {
		Bitu numofdisks = (equipment>>6)&3;
		numofdisks++;
		if(numofdisks > 1) numofdisks=1;//max 2 floppies at the moment
		equipment&=~0x00C0;
		equipment|=(numofdisks<<6);
	} else equipment|=1;
	mem_writew(BIOS_CONFIGURATION,equipment);
	CMOS_SetRegister(0x14, (Bit8u)(equipment&0xff));
}

void swapInDisks(void) {
	bool allNull = true;
	Bit32s diskcount = 0;
	Bit32s swapPos = swapPosition;
	Bit32s i;

	/* Check to make sure that  there is at least one setup image */
	for(i=0;i<MAX_SWAPPABLE_DISKS;i++) {
		if(diskSwap[i]!=NULL) {
			allNull = false;
			break;
		}
	}

	/* No disks setup... fail */
	if (allNull) return;

	/* If only one disk is loaded, this loop will load the same disk in dive A and drive B */
	while(diskcount<2) {
		if(diskSwap[swapPos] != NULL) {
			LOG_MSG("Loaded disk %d from swaplist position %d - \"%s\"", diskcount, swapPos, diskSwap[swapPos]->diskname);
			imageDiskList[diskcount] = diskSwap[swapPos];
#if C_FDC
			imageDiskChange[diskcount] = true;
#endif
			diskcount++;
		}
		swapPos++;
		if(swapPos>=MAX_SWAPPABLE_DISKS) swapPos=0;
	}
}

bool getSwapRequest(void) {
	bool sreq=swapping_requested;
	swapping_requested = false;
	return sreq;
}

void swapInNextDisk(bool pressed) {
	if (!pressed)
		return;
	FIOW_WaitIdleHost();
	DriveManager::CycleAllDisks();
	/* Hack/feature: rescan all disks as well */
	LOG_MSG("Diskcaching reset for normal mounted drives.");
	for(Bitu i=0;i<DOS_DRIVES;i++) {
		if (Drives[i]) Drives[i]->EmptyCache();
	}
	swapPosition++;
	if(diskSwap[swapPosition] == NULL) swapPosition = 0;
	swapInDisks();
	swapping_requested = true;
}


#if defined(__WIIU__)
static inline void imageDisk_DrainIO(void) {
	if (!FIOW_OnWorker()) FIOW_WaitIdleHost();
}
#endif

Bit8u imageDisk::Read_Sector(Bit32u head,Bit32u cylinder,Bit32u sector,void * data) {
	Bit32u sectnum;

	sectnum = ( (cylinder * heads + head) * sectors ) + sector - 1L;

	return Read_AbsoluteSector(sectnum, data);
}

Bit8u imageDisk::Read_Cached(Bit32u bytenum, void * data) {
	Bit32u block = bytenum / DISKCACHE_BLOCK;
	Bit32u in = bytenum % DISKCACHE_BLOCK;
	bool keep = true;
	Bits s = DiskCache_Find(this, block);
	if (s >= 0) {
		DiskCache_Unlink(s);
		DiskCache_PushFront(s);
	} else {
		Bit32u blockpos = block * DISKCACHE_BLOCK;
		s = DiskCache_Take(this, block);
		if (last_action==WRITE || blockpos!=current_fpos) {
			if (fseek(diskimg,blockpos,SEEK_SET) != 0) {
				current_fpos = 0xFFFFFFFFu;
				DiskCache_Forget(this);
				memset(data, 0, sector_size);
				return 0x04;
			}
		}
		size_t ret = fread(diskcache_mem + (size_t)s * DISKCACHE_BLOCK, 1, DISKCACHE_BLOCK, diskimg);
		current_fpos = blockpos + ret;
		last_action = READ;
		diskcache_slots[s].len = (Bit32u)ret;
		keep = (ret == DISKCACHE_BLOCK) || feof(diskimg);
	}
	Bit32u len = diskcache_slots[s].len;
	Bit32u have = (len > in) ? len - in : 0;
	if (have > sector_size) have = sector_size;
	memcpy(data, diskcache_mem + (size_t)s * DISKCACHE_BLOCK + in, have);
	if (have < sector_size) memset((Bit8u*)data + have, 0, sector_size - have);
	if (!keep) DiskCache_Free(s);
	return have ? 0x00 : 0x04;
}

Bit8u imageDisk::Read_AbsoluteSector(Bit32u sectnum, void * data) {
	GOV_IO_SCOPE();
	Bit32u bytenum;
#if defined(__WIIU__)
	imageDisk_DrainIO();
#endif

	bytenum = sectnum * sector_size;

	if (DiskCache_Fits(sector_size) && DiskCache_Ready()) return Read_Cached(bytenum, data);

	if (last_action==WRITE || bytenum!=current_fpos) {
		if (fseek(diskimg,bytenum,SEEK_SET) != 0) {
			current_fpos = 0xFFFFFFFFu;
			memset(data, 0, sector_size);
			return 0x04;	/* sector not found */
		}
	}
	size_t ret=fread(data, 1, sector_size, diskimg);
	current_fpos=bytenum+ret;
	last_action=READ;
	if (ret < sector_size) {
		memset((Bit8u*)data + ret, 0, sector_size - ret);
		if (ret == 0) return 0x04;
	}

	return 0x00;
}

Bit8u imageDisk::Write_Sector(Bit32u head,Bit32u cylinder,Bit32u sector,void * data) {
	Bit32u sectnum;

	sectnum = ( (cylinder * heads + head) * sectors ) + sector - 1L;

	return Write_AbsoluteSector(sectnum, data);
}


Bit8u imageDisk::Write_AbsoluteSector(Bit32u sectnum, void *data) {
	GOV_IO_SCOPE();
	Bit32u bytenum;
#if defined(__WIIU__)
	imageDisk_DrainIO();
#endif

	bytenum = sectnum * sector_size;

	//LOG_MSG("Writing sectors to %ld at bytenum %d", sectnum, bytenum);

	if (last_action==READ || bytenum!=current_fpos) {
		if (fseek(diskimg,bytenum,SEEK_SET) != 0) {
			current_fpos = 0xFFFFFFFFu;
			DiskCache_Forget(this);
			return 0x05;
		}
	}
	size_t ret=fwrite(data, 1, sector_size, diskimg);
	current_fpos=bytenum+ret;
	last_action=WRITE;
	if (ret==sector_size && DiskCache_Fits(sector_size)) DiskCache_Write(this, bytenum, data, sector_size);
	else DiskCache_Forget(this);

	return ((ret==sector_size)?0x00:0x05);

}

imageDisk::~imageDisk() {
#if defined(__WIIU__)
	if (FIOW_GaveUp()) {
		LOG_MSG("ImageLoader: %s left open, the file worker may still use it", diskname);
		return;
	}
	imageDisk_DrainIO();
#endif
	DiskCache_Forget(this);
	if(diskimg != NULL) { fclose(diskimg); }
}

imageDisk::imageDisk(FILE *imgFile, const char *imgName, Bit32u imgSizeK, bool isHardDisk) {
	heads = 0;
	cylinders = 0;
	sectors = 0;
	sector_size = 512;
	current_fpos = 0;
	last_action = NONE;
	diskimg = imgFile;
	fseek(diskimg,0,SEEK_SET);
	memset(diskname,0,512);
	safe_strncpy(diskname, imgName, sizeof(diskname));
#if defined(__WIIU__)
	on_sdcard = FIOW_OnSdCard(diskname);
#endif
	active = false;
	hardDrive = isHardDisk;
	if(!isHardDisk) {
		Bit8u i=0;
		bool founddisk = false;
		while (DiskGeometryList[i].ksize!=0x0) {
			if ((DiskGeometryList[i].ksize==imgSizeK) ||
				(DiskGeometryList[i].ksize+1==imgSizeK)) {
				if (DiskGeometryList[i].ksize!=imgSizeK)
					LOG_MSG("ImageLoader: image file with additional data, might not load!");
				founddisk = true;
				active = true;
				floppytype = i;
				heads = DiskGeometryList[i].headscyl;
				cylinders = DiskGeometryList[i].cylcount;
				sectors = DiskGeometryList[i].secttrack;
				break;
			}
			i++;
		}
		if(!founddisk) {
			active = false;
		} else {
			incrementFDD();
		}
	}
}

void imageDisk::Set_Geometry(Bit32u setHeads, Bit32u setCyl, Bit32u setSect, Bit32u setSectSize) {
	heads = setHeads;
	cylinders = setCyl;
	sectors = setSect;
	sector_size = setSectSize;
	active = true;
}

void imageDisk::Get_Geometry(Bit32u * getHeads, Bit32u *getCyl, Bit32u *getSect, Bit32u *getSectSize) {
	*getHeads = heads;
	*getCyl = cylinders;
	*getSect = sectors;
	*getSectSize = sector_size;
}

Bit8u imageDisk::GetBiosType(void) {
	if(!hardDrive) {
		return (Bit8u)DiskGeometryList[floppytype].biosval;
	} else return 0;
}

Bit64u imageDisk::getLBA(void) {
	return (Bit64u)cylinders * heads * sectors;
}

Bit32u imageDisk::getSectSize(void) {
	return sector_size;
}

static Bit8u GetDosDriveNumber(Bit8u biosNum) {
	switch(biosNum) {
		case 0x0:
			return 0x0;
		case 0x1:
			return 0x1;
		case 0x80:
			return 0x2;
		case 0x81:
			return 0x3;
		case 0x82:
			return 0x4;
		case 0x83:
			return 0x5;
		default:
			return 0x7f;
	}
}

static bool driveInactive(Bit8u driveNum) {
	if(driveNum>=(2 + MAX_HDD_IMAGES)) {
		LOG(LOG_BIOS,LOG_ERROR)("Disk %d non-existant", driveNum);
		last_status = 0x01;
		CALLBACK_SCF(true);
		return true;
	}
	if(imageDiskList[driveNum] == NULL) {
		LOG(LOG_BIOS,LOG_ERROR)("Disk %d not active", driveNum);
		last_status = 0x01;
		CALLBACK_SCF(true);
		return true;
	}
	if(!imageDiskList[driveNum]->active) {
		LOG(LOG_BIOS,LOG_ERROR)("Disk %d not active", driveNum);
		last_status = 0x01;
		CALLBACK_SCF(true);
		return true;
	}
	return false;
}


static struct {
	Bit8u  sz;
	Bit8u  res;
	Bit16u num;
	Bit16u off;
	Bit16u seg;
	Bit32u sector;
} dap;

static void readDAP(Bit16u seg, Bit16u off) {
	dap.sz  = real_readb(seg,off++);
	dap.res = real_readb(seg,off++);
	dap.num = real_readw(seg,off); off += 2;
	dap.off = real_readw(seg,off); off += 2;
	dap.seg = real_readw(seg,off); off += 2;

	dap.sector = real_readd(seg,off); off += 4;

	if (real_readd(seg,off)) {
		LOG(LOG_BIOS,LOG_WARN)("INT13: 64-bit sector addressing not supported");
		dap.num = 0; /* this will cause calling INT 13h code to return an error */
	}
}


#if defined(__WIIU__)
static bool diskWorkerRun(imageDisk * dsk, bool write, Bitu count) {
	return dsk->on_sdcard && dsk->getSectSize() == 512 && count > 0 && (write || !killRead);
}

static Bit8u diskWorkerSectors(imageDisk * dsk, bool write, Bit32u head, Bit32u cylinder, Bit32u sector, Bitu count, Bit8u * buf, Bitu * done) {
	Bit8u status = 0x00;
	*done = 0;
	FIOW_RunBios([&] {
		for (Bitu i = 0; i < count; i++) {
			Bit8u * b = buf + i * 512;
			status = write ? dsk->Write_Sector(head, cylinder, sector + (Bit32u)i, b) : dsk->Read_Sector(head, cylinder, sector + (Bit32u)i, b);
			if (status != 0x00) break;
			*done = i + 1;
		}
	});
	return status;
}

static Bit8u diskWorkerAbsolute(imageDisk * dsk, bool write, Bit32u first, Bitu count, Bit8u * buf, Bitu * done) {
	Bit8u status = 0x00;
	*done = 0;
	FIOW_RunBios([&] {
		for (Bitu i = 0; i < count; i++) {
			Bit8u * b = buf + i * 512;
			status = write ? dsk->Write_AbsoluteSector(first + (Bit32u)i, b) : dsk->Read_AbsoluteSector(first + (Bit32u)i, b);
			if (status != 0x00) break;
			*done = i + 1;
		}
	});
	return status;
}
#endif

static Bitu INT13_DiskHandler(void) {
	Bit16u segat, bufptr;
	Bit8u sectbuf[512];
	Bit8u  drivenum;
	Bitu  i,t;
	last_drive = reg_dl;
	drivenum = GetDosDriveNumber(reg_dl);
	bool any_images = false;
	for(i = 0;i < MAX_DISK_IMAGES;i++) {
		if(imageDiskList[i]) any_images=true;
	}

	// unconditionally enable the interrupt flag
	CALLBACK_SIF(true);

	//drivenum = 0;
	//LOG_MSG("INT13: Function %x called on drive %x (dos drive %d)", reg_ah,  reg_dl, drivenum);

	// NOTE: the 0xff error code returned in some cases is questionable; 0x01 seems more correct
	switch(reg_ah) {
	case 0x0: /* Reset disk */
		{
			/* if there aren't any diskimages (so only localdrives and virtual drives)
			 * always succeed on reset disk. If there are diskimages then and only then
			 * do real checks
			 */
			if (any_images && driveInactive(drivenum)) {
				/* driveInactive sets carry flag if the specified drive is not available */
				if ((machine==MCH_CGA) || (machine==MCH_PCJR)) {
					/* those bioses call floppy drive reset for invalid drive values */
					if (((imageDiskList[0]) && (imageDiskList[0]->active)) || ((imageDiskList[1]) && (imageDiskList[1]->active))) {
						if (machine!=MCH_PCJR && reg_dl<0x80) reg_ip++;
						last_status = 0x00;
						CALLBACK_SCF(false);
					}
				}
				return CBRET_NONE;
			}
			if (machine!=MCH_PCJR && reg_dl<0x80) reg_ip++;
#if C_IDE
			if (reg_dl >= 0x80) IDE_ResetDiskByBIOS(reg_dl);
#endif
			last_status = 0x00;
			CALLBACK_SCF(false);
		}
        break;
	case 0x1: /* Get status of last operation */

		if(last_status != 0x00) {
			reg_ah = last_status;
			CALLBACK_SCF(true);
		} else {
			reg_ah = 0x00;
			CALLBACK_SCF(false);
		}
		break;
	case 0x2: /* Read sectors */
		if (reg_al==0) {
			reg_ah = 0x01;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		if (!any_images) {
			if (drivenum >= DOS_DRIVES || !Drives[drivenum] || Drives[drivenum]->isRemovable()) {
				reg_ah = 0x01;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			// Inherit the Earth cdrom and Amberstar use it as a disk test
			if (((reg_dl&0x80)==0x80) && (reg_dh==0) && ((reg_cl&0x3f)==1)) {
				if (reg_ch==0) {
					PhysPt ptr = PhysMake(SegValue(es),reg_bx);
					// write some MBR data into buffer for Amberstar installer
					mem_writeb(ptr+0x1be,0x80); // first partition is active
					mem_writeb(ptr+0x1c2,0x06); // first partition is FAT16B
				}
				reg_ah = 0;
				CALLBACK_SCF(false);
				return CBRET_NONE;
			}
		}
		if (driveInactive(drivenum)) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}

#if C_FDC
		if (drivenum < 2 && imageDiskChange[drivenum]) {
			imageDiskChange[drivenum] = false;
			last_status = 0x06;
			reg_ah = last_status;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
#endif

		segat = SegValue(es);
		bufptr = reg_bx;
#if defined(__WIIU__)
		if (diskWorkerRun(imageDiskList[drivenum], false, reg_al)) {
			const Bitu count = reg_al;
			const Bit8u dl = reg_dl;
			const Bit32u head = (Bit32u)reg_dh;
			const Bit32u cylinder = (Bit32u)(reg_ch | ((reg_cl & 0xc0)<< 2));
			const Bit32u sector = (Bit32u)(reg_cl & 63);
			std::vector<Bit8u> buf(count * 512);
			Bitu done;
			const Bit8u status = diskWorkerSectors(imageDiskList[drivenum], false, head, cylinder, sector, count, &buf[0], &done);
			for(i=0;i<done;i++) {
#if C_IDE
				IDE_EmuINT13DiskReadByBIOS(dl, cylinder, head, sector+(Bit32u)i);
#endif
				for(t=0;t<512;t++) {
					real_writeb(segat,bufptr,buf[i*512+t]);
					bufptr++;
				}
			}
			last_status = status;
			if (last_status != 0x00) {
#if C_IDE
				IDE_EmuINT13DiskReadByBIOS(dl, cylinder, head, sector+(Bit32u)done);
#endif
				LOG_MSG("Error in disk read");
				reg_ah = 0x04;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			reg_ah = 0x00;
			CALLBACK_SCF(false);
			break;
		}
#endif
		for(i=0;i<reg_al;i++) {
			last_status = imageDiskList[drivenum]->Read_Sector((Bit32u)reg_dh, (Bit32u)(reg_ch | ((reg_cl & 0xc0)<< 2)), (Bit32u)((reg_cl & 63)+i), sectbuf);
#if C_IDE
			IDE_EmuINT13DiskReadByBIOS(reg_dl, (Bit32u)(reg_ch | ((reg_cl & 0xc0)<< 2)), (Bit32u)reg_dh, (Bit32u)((reg_cl & 63)+i));
#endif
			if((last_status != 0x00) || (killRead)) {
				LOG_MSG("Error in disk read");
				killRead = false;
				reg_ah = 0x04;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			for(t=0;t<512;t++) {
				real_writeb(segat,bufptr,sectbuf[t]);
				bufptr++;
			}
		}
		reg_ah = 0x00;
		CALLBACK_SCF(false);
		break;
	case 0x3: /* Write sectors */
		
		if(driveInactive(drivenum)) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
        }

#if C_FDC
		if (drivenum < 2 && imageDiskChange[drivenum]) {
			imageDiskChange[drivenum] = false;
			last_status = 0x06;
			reg_ah = last_status;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
#endif

		bufptr = reg_bx;
#if defined(__WIIU__)
		if (diskWorkerRun(imageDiskList[drivenum], true, reg_al)) {
			const Bitu count = reg_al;
			std::vector<Bit8u> buf(count * 512);
			for(i=0;i<count;i++) {
				for(t=0;t<512;t++) {
					buf[i*512+t] = real_readb(SegValue(es),bufptr);
					bufptr++;
				}
			}
			Bitu done;
			last_status = diskWorkerSectors(imageDiskList[drivenum], true, (Bit32u)reg_dh, (Bit32u)(reg_ch | ((reg_cl & 0xc0) << 2)), (Bit32u)(reg_cl & 63), count, &buf[0], &done);
			if (last_status != 0x00) {
				reg_ah = last_status;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			reg_ah = 0x00;
			CALLBACK_SCF(false);
			break;
		}
#endif
		for(i=0;i<reg_al;i++) {
			for(t=0;t<imageDiskList[drivenum]->getSectSize();t++) {
				sectbuf[t] = real_readb(SegValue(es),bufptr);
				bufptr++;
			}

			last_status = imageDiskList[drivenum]->Write_Sector((Bit32u)reg_dh, (Bit32u)(reg_ch | ((reg_cl & 0xc0) << 2)), (Bit32u)((reg_cl & 63) + i), &sectbuf[0]);
			if(last_status != 0x00) {
				reg_ah = last_status;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
        }
		reg_ah = 0x00;
		CALLBACK_SCF(false);
        break;
	case 0x04: /* Verify sectors */
		if (reg_al==0) {
			reg_ah = 0x01;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		if(driveInactive(drivenum)) {
			reg_ah = last_status;
			return CBRET_NONE;
		}

		/* TODO: Finish coding this section */
		/*
		segat = SegValue(es);
		bufptr = reg_bx;
		for(i=0;i<reg_al;i++) {
			last_status = imageDiskList[drivenum]->Read_Sector((Bit32u)reg_dh, (Bit32u)(reg_ch | ((reg_cl & 0xc0)<< 2)), (Bit32u)((reg_cl & 63)+i), sectbuf);
			if(last_status != 0x00) {
				LOG_MSG("Error in disk read");
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			for(t=0;t<512;t++) {
				real_writeb(segat,bufptr,sectbuf[t]);
				bufptr++;
			}
		}*/
		reg_ah = 0x00;
		//Qbix: The following codes don't match my specs. al should be number of sector verified
		//reg_al = 0x10; /* CRC verify failed */
		//reg_al = 0x00; /* CRC verify succeeded */
		CALLBACK_SCF(false);
          
		break;
	case 0x05: /* Format track */
		if (driveInactive(drivenum)) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		reg_ah = 0x00;
		CALLBACK_SCF(false);
		break;
	case 0x08: /* Get drive parameters */
		if(driveInactive(drivenum)) {
#if C_FDC
			if(drivenum == 0) {
				reg_ax = 0x00;
				reg_bl = 4;
				reg_ch = 79;
				reg_cl = 18;
				reg_dh = 1;
				reg_dl = 1;
				last_status = 0x00;
				PhysPt fp = CALLBACK_PhysPointer(floppyparm0);
				reg_di = fp & 0xFu;
				CPU_SetSegGeneral(es,fp >> 4u);
				CALLBACK_SCF(false);
				return CBRET_NONE;
			}
#endif
			last_status = 0x07;
			reg_ah = last_status;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		reg_ax = 0x00;
		reg_bl = imageDiskList[drivenum]->GetBiosType();
		Bit32u tmpheads, tmpcyl, tmpsect, tmpsize;
		imageDiskList[drivenum]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);
		if (tmpcyl==0) LOG(LOG_BIOS,LOG_ERROR)("INT13 DrivParm: cylinder count zero!");
		else tmpcyl--;		// cylinder count -> max cylinder
		if (tmpcyl > 1023) tmpcyl = 1023;
		if (tmpheads==0) LOG(LOG_BIOS,LOG_ERROR)("INT13 DrivParm: head count zero!");
		else tmpheads--;	// head count -> max head
		reg_ch = (Bit8u)(tmpcyl & 0xff);
		reg_cl = (Bit8u)(((tmpcyl >> 2) & 0xc0) | (tmpsect & 0x3f)); 
		reg_dh = (Bit8u)tmpheads;
		last_status = 0x00;
		if (reg_dl&0x80) {	// harddisks
			reg_dl = 0;
			if(imageDiskList[2] != NULL) reg_dl++;
			if(imageDiskList[3] != NULL) reg_dl++;
		} else {		// floppy disks
			reg_dl = 0;
			if(imageDiskList[0] != NULL) reg_dl++;
			if(imageDiskList[1] != NULL) reg_dl++;
#if C_FDC
			if (drivenum < 2) {
				PhysPt fp = CALLBACK_PhysPointer(drivenum==0 ? floppyparm0 : floppyparm1);
				reg_di = fp & 0xFu;
				CPU_SetSegGeneral(es,fp >> 4u);
			}
#endif
		}
		CALLBACK_SCF(false);
		break;
	case 0x11: /* Recalibrate drive */
		reg_ah = 0x00;
		CALLBACK_SCF(false);
		break;
	case 0x15: /* Get disk type */
		/* Korean Powerdolls uses this to detect harddrives */
		LOG(LOG_BIOS,LOG_WARN)("INT13: Get disktype used!");
		if (any_images) {
			if(driveInactive(drivenum)) {
				last_status = 0x07;
				reg_ah = last_status;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			Bit32u tmpheads, tmpcyl, tmpsect, tmpsize;
			imageDiskList[drivenum]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);
			Bit64u largesize = (Bit64u)tmpheads*tmpcyl*tmpsect*tmpsize;
			largesize/=512;
			Bit32u ts = static_cast<Bit32u>(largesize);
			#if C_FDC
			reg_ah = (drivenum <2)?2:3; //With 2 for floppy MSDOS starts calling int 13 ah 16
#else
			reg_ah = (drivenum <2)?1:3; //With 2 for floppy MSDOS starts calling int 13 ah 16
#endif
			if(reg_ah == 3) {
				reg_cx = static_cast<Bit16u>(ts >>16);
				reg_dx = static_cast<Bit16u>(ts & 0xffff);
			}
			CALLBACK_SCF(false);
		} else {
			if (drivenum <DOS_DRIVES && (Drives[drivenum] != 0 || drivenum <2)) {
				if (drivenum <2) {
					//TODO use actual size (using 1.44 for now).
#if C_FDC
					reg_ah = 0x2;
#else
					reg_ah = 0x1; // type
#endif
//					reg_cx = 0;
//					reg_dx = 2880; //Only set size for harddrives.
				} else {
					//TODO use actual size (using 105 mb for now).
					reg_ah = 0x3; // type
					reg_cx = 3;
					reg_dx = 0x4800;
				}
				CALLBACK_SCF(false);
			} else { 
				LOG(LOG_BIOS,LOG_WARN)("INT13: no images, but invalid drive for call 15");
				reg_ah=0xff;
				CALLBACK_SCF(true);
			}
		}
		break;
#if C_FDC
	case 0x16:
		if(driveInactive(drivenum)) {
			last_status = 0x80;
			reg_ah = last_status;
			CALLBACK_SCF(true);
		}
		else if (drivenum < 2) {
			if (imageDiskChange[drivenum]) {
				imageDiskChange[drivenum] = false;
				last_status = 0x06; // change line active
				reg_ah = last_status;
				CALLBACK_SCF(true);
			}
			else {
				last_status = 0x00; // no change
				reg_ah = last_status;
				CALLBACK_SCF(false);
			}
		}
		else {
			last_status = 0x06; // not supported (because it's a hard drive)
			reg_ah = last_status;
			CALLBACK_SCF(true);
		}
		break;
#endif
	case 0x17: /* Set disk type for format */
		/* Pirates! needs this to load */
		killRead = true;
		reg_ah = 0x00;
		CALLBACK_SCF(false);
		break;
	case 0x41: /* Check Extensions Present */
		if ((reg_bx == 0x55aa) && !(driveInactive(drivenum))) {
			reg_ah = 0x1; /* 1.x extension supported */
			reg_bx = 0xaa55;  /* Extensions installed */
			reg_cx = 0x1; /* Extended disk access functions (AH=42h-44h,47h,48h) supported */
			CALLBACK_SCF(false);
			break;
		}
		CALLBACK_SCF(true);
		break;
	case 0x42: /* Extended Read Sectors From Drive */
		/* Read Disk Address Packet */
		readDAP(SegValue(ds),reg_si);

		if (dap.num==0) {
			reg_ah = 0x01;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}

		if (!any_images) {
			// Inherit the Earth cdrom (uses it as disk test)
			if (((reg_dl&0x80)==0x80) && (reg_dh==0) && ((reg_cl&0x3f)==1)) {
				reg_ah = 0;
				CALLBACK_SCF(false);
				return CBRET_NONE;
			}
		}
		if (driveInactive(drivenum)) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}

		segat = dap.seg;
		bufptr = dap.off;
#if defined(__WIIU__)
		if (dap.num <= 127 && diskWorkerRun(imageDiskList[drivenum], false, dap.num)) {
			const Bitu count = dap.num;
			const Bit32u first = dap.sector;
			const Bit8u dl = reg_dl;
			const Bit16u dapseg = SegValue(ds);
			const Bit16u dapoff = reg_si;
			std::vector<Bit8u> buf(count * 512);
			Bitu done;
			const Bit8u status = diskWorkerAbsolute(imageDiskList[drivenum], false, first, count, &buf[0], &done);
			for(i=0;i<done;i++) {
#if C_IDE
				IDE_EmuINT13DiskReadByBIOS_LBA(dl,first+i);
#endif
				for(t=0;t<512;t++) {
					real_writeb(segat,bufptr,buf[i*512+t]);
					bufptr++;
				}
			}
			last_status = status;
			if (last_status != 0x00) {
#if C_IDE
				IDE_EmuINT13DiskReadByBIOS_LBA(dl,first+done);
#endif
				real_writew(dapseg,dapoff+2,(Bit16u)done);
				reg_ah = 0x04;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			reg_ah = 0x00;
			CALLBACK_SCF(false);
			break;
		}
#endif
		for(i=0;i<dap.num;i++) {
			last_status = imageDiskList[drivenum]->Read_AbsoluteSector(dap.sector+i, sectbuf);
#if C_IDE
			IDE_EmuINT13DiskReadByBIOS_LBA(reg_dl,dap.sector+i);
#endif
			if(last_status != 0x00) {
				real_writew(SegValue(ds),reg_si+2,i);
				reg_ah = 0x04;
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			for(t=0;t<512;t++) {
				real_writeb(segat,bufptr,sectbuf[t]);
				bufptr++;
			}
		}
		reg_ah = 0x00;
		CALLBACK_SCF(false);
		break;
	case 0x43: /* Extended Write Sectors to Drive */
		if(driveInactive(drivenum)) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		/* Read Disk Address Packet */
		readDAP(SegValue(ds),reg_si);
		if (dap.num==0) {
			reg_ah = 0x01;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		bufptr = dap.off;
#if defined(__WIIU__)
		if (dap.num <= 127 && diskWorkerRun(imageDiskList[drivenum], true, dap.num)) {
			const Bitu count = dap.num;
			std::vector<Bit8u> buf(count * 512);
			for(i=0;i<count;i++) {
				for(t=0;t<512;t++) {
					buf[i*512+t] = real_readb(dap.seg,bufptr);
					bufptr++;
				}
			}
			Bitu done;
			last_status = diskWorkerAbsolute(imageDiskList[drivenum], true, dap.sector, count, &buf[0], &done);
			if (last_status != 0x00) {
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
			reg_ah = 0x00;
			CALLBACK_SCF(false);
			break;
		}
#endif
		for(i=0;i<dap.num;i++) {
			for(t=0;t<imageDiskList[drivenum]->getSectSize();t++) {
				sectbuf[t] = real_readb(dap.seg,bufptr);
				bufptr++;
			}
			last_status = imageDiskList[drivenum]->Write_AbsoluteSector(dap.sector+i, &sectbuf[0]);
			if(last_status != 0x00) {
				CALLBACK_SCF(true);
				return CBRET_NONE;
			}
		}
		reg_ah = 0x00;
		CALLBACK_SCF(false);
		break;
	case 0x44:
		if(driveInactive(drivenum)) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		reg_ah = 0x00;
		CALLBACK_SCF(false);
		break;
	case 0x48: {
		Bit16u bufsz;
		Bit32u tmpheads, tmpcyl, tmpsect, tmpsize;
		Bit64u LBA = 0;

		if(driveInactive(drivenum)) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}

		segat = SegValue(ds);
		bufptr = reg_si;
		bufsz = real_readw(segat,bufptr+0);
		if (bufsz < 0x1A) {
			reg_ah = 0xff;
			CALLBACK_SCF(true);
			return CBRET_NONE;
		}
		if (bufsz > 0x1E) bufsz = 0x1E;
		else bufsz = 0x1A;

		tmpheads = tmpcyl = tmpsect = tmpsize = 0;
#if C_IDE
		if (!IDE_GetPhysGeometry(reg_dl, tmpheads, tmpcyl, tmpsect, tmpsize, LBA))
#endif
		{
			imageDiskList[drivenum]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);
			LBA = imageDiskList[drivenum]->getLBA();
		}
		real_writew(segat,bufptr+0x00,bufsz);
		real_writew(segat,bufptr+0x02,0x0003);  /* C/H/S valid, DMA boundary errors handled */
		real_writed(segat,bufptr+0x04,tmpcyl);
		real_writed(segat,bufptr+0x08,tmpheads);
		real_writed(segat,bufptr+0x0C,tmpsect);
		real_writed(segat,bufptr+0x10,(Bit32u)(LBA & 0xFFFFFFFF));
		real_writed(segat,bufptr+0x14,0);
		real_writew(segat,bufptr+0x18,512);
		if (bufsz >= 0x1E)
			real_writed(segat,bufptr+0x1A,0xFFFFFFFF); /* no EDD information available */

		reg_ah = 0x00;
		CALLBACK_SCF(false);
		} break;
	default:
		LOG(LOG_BIOS,LOG_ERROR)("INT13: Function %x called on drive %x (dos drive %d)", reg_ah,  reg_dl, drivenum);
		reg_ah=0xff;
		CALLBACK_SCF(true);
	}
	return CBRET_NONE;
}


void BIOS_SetupDisks(void) {
/* TODO Start the time correctly */
	call_int13=CALLBACK_Allocate();	
	CALLBACK_Setup(call_int13,&INT13_DiskHandler,CB_INT13,"Int 13 Bios disk");
	RealSetVec(0x13,CALLBACK_RealPointer(call_int13));
	int i;
	for(i=0;i<4;i++) {
		imageDiskList[i] = NULL;
	}

	for(i=0;i<MAX_SWAPPABLE_DISKS;i++) {
		diskSwap[i] = NULL;
	}

	diskparm0 = CALLBACK_Allocate();
	diskparm1 = CALLBACK_Allocate();
	swapPosition = 0;

	RealSetVec(0x41,CALLBACK_RealPointer(diskparm0));
	RealSetVec(0x46,CALLBACK_RealPointer(diskparm1));

#if C_FDC
	floppyparm0 = CALLBACK_Allocate();
	floppyparm1 = CALLBACK_Allocate();
	RealSetVec(0x1E,CALLBACK_RealPointer(floppyparm0));
	updateFloppyDPT();
#endif

	PhysPt dp0physaddr=CALLBACK_PhysPointer(diskparm0);
	PhysPt dp1physaddr=CALLBACK_PhysPointer(diskparm1);
	for(i=0;i<16;i++) {
		phys_writeb(dp0physaddr+i,0);
		phys_writeb(dp1physaddr+i,0);
	}

	imgDTASeg = 0;
	diskcache_mem = NULL;
	diskcache_failed = false;

/* Setup the Bios Area */
	mem_writeb(BIOS_HARDDISK_COUNT,2);

	MAPPER_AddHandler(swapInNextDisk,MK_f4,MMOD1,"swapimg","Swap Image");
	killRead = false;
	swapping_requested = false;
	last_status = 0;
	last_drive = 0;
}

static Bit8u booted_drive=0xff;
static Bit8u boot_low_memory[0x500];
static Bit8u boot_imr[2];

void BIOS_SaveBootState(Bit8u drive_index) {
	booted_drive=drive_index;
	for (Bitu i=0;i<sizeof(boot_low_memory);i++) boot_low_memory[i]=phys_readb(i);
	boot_imr[0]=PIC_GetIMR(0);
	boot_imr[1]=PIC_GetIMR(1);
}

static void WarmRebootReset(Bitu /*val*/) {
	if (PAGING_PfQueueDepth() > 0) {
		PIC_AddEvent(WarmRebootReset,0.001f,0);
		return;
	}
	imageDisk * dsk=imageDiskList[booted_drive];
	if (!dsk || !dsk->active) return;
	Bit8u bootarea[512];
	if (dsk->Read_Sector(0,0,1,bootarea)!=0) return;

	PAGING_PfUnwindReset();
	CPU_Exception_Level_Reset();
	CPU_LTR(0);
	CPU_LLDT(0);
	CPU_LGDT(0xffff,0);
	CPU_LIDT(0x3ff,0);
	CPU_SET_CRX(0,0);
	CPU_SET_CRX(4,0);
	PIC_ResetIRQState();
	PIC_SetIMR(0,boot_imr[0]);
	PIC_SetIMR(1,boot_imr[1]);
	CPU_SetCPL(0);
	cpu.code.big=false;
	cpu.stack.big=false;
	cpu.stack.mask=0xffff;
	cpu.stack.notmask=0xffff0000;
	CPU_SetFlags(FLAG_IF,FMASK_ALL);
	for (Bitu i=0;i<sizeof(boot_low_memory);i++) phys_writeb(i,boot_low_memory[i]);
	for (Bitu i=0;i<512;i++) real_writeb(0,0x7c00+i,bootarea[i]);

	SegSet16(cs,0);
	reg_eip=0x7c00;
	SegSet16(ds,0);
	SegSet16(es,0);
	SegSet16(ss,0x7000);
	reg_esp=0x100;
	reg_esi=0;
	reg_ecx=1;
	reg_ebp=0;
	reg_eax=0;
	reg_ebx=0x7c00;
	reg_edx=(booted_drive>=2)?(0x80+booted_drive-2):booted_drive;

	INT10_SetVideoMode(0x3);
}

bool DOSBOX_WarmReboot(void) {
	if (booted_drive>=MAX_DISK_IMAGES) return false;
	if (!imageDiskList[booted_drive] || !imageDiskList[booted_drive]->active) return false;
	PIC_AddEvent(WarmRebootReset,0.001f,0);
	return true;
}

void BIOS_ShutdownDisks(void) {
	for (Bitu i=0;i<MAX_DISK_IMAGES;i++) {
		imageDisk * dsk=imageDiskList[i];
		if (!dsk) continue;
		for (Bitu j=i;j<MAX_DISK_IMAGES;j++) if (imageDiskList[j]==dsk) imageDiskList[j]=NULL;
		for (Bitu j=0;j<MAX_SWAPPABLE_DISKS;j++) if (diskSwap[j]==dsk) diskSwap[j]=NULL;
		delete dsk;
	}
	for (Bitu i=0;i<MAX_SWAPPABLE_DISKS;i++) {
		imageDisk * dsk=diskSwap[i];
		if (!dsk) continue;
		for (Bitu j=i;j<MAX_SWAPPABLE_DISKS;j++) if (diskSwap[j]==dsk) diskSwap[j]=NULL;
		delete dsk;
	}
	booted_drive=0xff;
}
