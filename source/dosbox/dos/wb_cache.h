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

#ifndef DOS_WB_CACHE_H
#define DOS_WB_CACHE_H

#include <stdio.h>
#include <string.h>

#define WB_N 4
#define WB_IDLE_MS 2000UL

static struct { char path[CROSS_LEN]; FILE* fp; bool writable; unsigned int seq; unsigned long at; } s_wb[WB_N];
static unsigned int s_wb_seq = 0;
static unsigned int s_wb_closeerr = 0;

static void wb_fclose_slot(int i) {
	if (fclose(s_wb[i].fp) != 0 && s_wb_closeerr++ < 8)
		LOG_MSG("Deferred file close failed: %s", s_wb[i].path);
	s_wb[i].fp = 0;
}

static FILE* wb_take(const char* path, bool need_wr, bool* was_wr) {
	for (int i=0;i<WB_N;i++) {
		if (s_wb[i].fp && !strcmp(s_wb[i].path,path) && (!need_wr || s_wb[i].writable)) {
			FILE* fp=s_wb[i].fp; s_wb[i].fp=0; s_wb[i].path[0]=0;
			*was_wr = s_wb[i].writable;
			fseek(fp,0,SEEK_SET);
			return fp;
		}
	}
	return 0;
}

static bool wb_put(const char* path, FILE* fp, bool writable) {
	if (!fp || fflush(fp)) return false;
	for (int i=0;i<WB_N;i++)
		if (s_wb[i].fp && !strcmp(s_wb[i].path,path)) wb_fclose_slot(i);
	int slot=0; unsigned int old=0xffffffffu;
	for (int i=0;i<WB_N;i++) {
		if (!s_wb[i].fp) { slot=i; break; }
		if (s_wb[i].seq<old) { old=s_wb[i].seq; slot=i; }
	}
	if (s_wb[slot].fp) wb_fclose_slot(slot);
	strncpy(s_wb[slot].path,path,CROSS_LEN-1);
	s_wb[slot].path[CROSS_LEN-1]=0;
	s_wb[slot].fp=fp; s_wb[slot].writable=writable;
	s_wb[slot].seq=++s_wb_seq;
	s_wb[slot].at=GetTicks();
	return true;
}

static void wb_idle_close(unsigned long now_ms) {
	for (int i=0;i<WB_N;i++)
		if (s_wb[i].fp && now_ms - s_wb[i].at >= WB_IDLE_MS) wb_fclose_slot(i);
}

static void wb_drop(const char* path) {
	for (int i=0;i<WB_N;i++)
		if (s_wb[i].fp && !strcmp(s_wb[i].path,path)) wb_fclose_slot(i);
}

static void wb_closeall(void) {
	for (int i=0;i<WB_N;i++)
		if (s_wb[i].fp) wb_fclose_slot(i);
}

#endif
