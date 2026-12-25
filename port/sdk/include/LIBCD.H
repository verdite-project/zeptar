/*
 * LIBCD: the CD-ROM drive (port/sdk/cd.c reads the game's disc image). The
 * records keep the PS1's layout.
 */
#ifndef PORT_LIBCD_H
#define PORT_LIBCD_H

#include <sys/types.h>

/* modes (CdlSetmode) */
#define CdlModeSpeed 0x80
#define CdlModeRT 0x40
#define CdlModeSize1 0x20
#define CdlModeSF 0x08
#define CdlModeRept 0x04
#define CdlModeStream 0x100 /* CdRead2: stream into the ring (psyq/cdstream.h) */

/* commands */
#define CdlNop 0x01
#define CdlSetloc 0x02
#define CdlReadN 0x06
#define CdlStop 0x08
#define CdlPause 0x09
#define CdlSetfilter 0x0d
#define CdlSetmode 0x0e
#define CdlGetlocL 0x10
#define CdlSeekL 0x15
#define CdlReadS 0x1b

/* interrupt (callback) statuses */
#define CdlDataReady 0x01
#define CdlComplete 0x02
#define CdlAcknowledge 0x03
#define CdlDiskError 0x05

typedef void (*CdlCB)(u_char, u_char *);

typedef struct {
    u_char minute; /* BCD */
    u_char second; /* BCD */
    u_char sector; /* BCD */
    u_char track;
} CdlLOC;

typedef struct {
    u_char file;
    u_char chan;
    u_short pad;
} CdlFILTER;

typedef struct {
    CdlLOC pos;
    u_long size;
    char name[16];
} CdlFILE;

int CdInit(void);
int CdSetDebug(int level);
int CdControl(u_char com, u_char *param, u_char *result);
int CdControlB(u_char com, u_char *param, u_char *result);
int CdControlF(u_char com, u_char *param);
int CdSync(int mode, u_char *result);
int CdGetSector(void *madr, int size);
int CdRead(int sectors, u_long *buf, int mode);
int CdReadSync(int mode, u_char *result);
CdlCB CdReadCallback(CdlCB func);
CdlCB CdReadyCallback(CdlCB func);
CdlCB CdSyncCallback(CdlCB func);
CdlFILE *CdSearchFile(CdlFILE *fp, char *name);
int CdRead2(long mode);

#endif
