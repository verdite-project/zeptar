/*
 * The PS1 kernel (BIOS) and LIBAPI: events, root counters, critical sections,
 * the memory card and the BIOS file calls (port/sdk/api.c, card.c). The BIOS
 * file calls are renamed (psx_open, ...) so they cannot meet the host C
 * library's open, read and close.
 */
#ifndef PORT_PSYQ_KERNEL_H
#define PORT_PSYQ_KERNEL_H

#include <sys/types.h>

#define DescHW 0xf0000000
#define DescRC 0xf2000000
#define DescSW 0xf4000000

#define HwCARD (DescHW | 0x11)
#define SwCARD (DescSW | 0x01)
#define RCntCNT2 (DescRC | 0x02)
#define RCntCNT3 (DescRC | 0x03)
#define RCntMdINTR 0x1000

#define EvSpINT 0x0002
#define EvSpIOE 0x0004
#define EvSpTIMOUT 0x0100
#define EvSpNEW 0x2000
#define EvSpERROR 0x8000
#define EvMdINTR 0x1000
#define EvMdNOINTR 0x2000

/* open() modes (SYS/FILE.H) */
#define FREAD 0x0001
#define FWRITE 0x0002
#define FCREAT 0x0200
#define O_RDONLY FREAD
#define O_WRONLY FWRITE
#define O_RDWR (FREAD | FWRITE)
#define O_CREAT FCREAT
#ifndef SEEK_SET
#define SEEK_SET 0
#endif

/* The BIOS's directory entry (firstfile, nextfile): the PS1's layout. The
 * link pointer is the BIOS's; the game does not follow it. */
struct DIRENTRY {
    char name[20];
    int attr;
    int size;
    struct DIRENTRY *next;
    int head;
    char system[4];
};

#define open(...) psx_open(__VA_ARGS__)
#define close(...) psx_close(__VA_ARGS__)
#define read(...) psx_read(__VA_ARGS__)
#define write(...) psx_write(__VA_ARGS__)
#define lseek(...) psx_lseek(__VA_ARGS__)
#define format(...) psx_format(__VA_ARGS__)
#define cd(...) psx_cd(__VA_ARGS__)
#define firstfile(...) psx_firstfile(__VA_ARGS__)
#define nextfile(...) psx_nextfile(__VA_ARGS__)
#define delete(...) psx_delete(__VA_ARGS__)
#define bios_delete(...) psx_delete(__VA_ARGS__)

#define EnterCriticalSection(...) psx_EnterCriticalSection(__VA_ARGS__)
#define ExitCriticalSection(...) psx_ExitCriticalSection(__VA_ARGS__)
int EnterCriticalSection(void);
void ExitCriticalSection(void);
long OpenEvent(unsigned long desc, long spec, long mode, long (*func)(void));
long CloseEvent(long event);
long EnableEvent(long event);
long DisableEvent(long event);
long TestEvent(long event);
long SetRCnt(unsigned long spec, unsigned short target, long mode);
long StartRCnt(unsigned long spec);
/* the BIOS's controller reading (VS.EXE; port/sdk/pad.c): as LIBPAD's PadInitDirect and PadStartCom */
long InitPAD(char *buf1, long len1, char *buf2, long len2);
long StartPAD(void);
void StopPAD(void);

int ResetCallback(void);
int StopCallback(void);
#ifndef InitHeap
#define InitHeap(...) psx_InitHeap(__VA_ARGS__)
#endif
void InitHeap(unsigned long *head, unsigned long size);
void InitHeap3(unsigned long *head, unsigned long size);

void InitCARD(long pad_enable);
long StartCARD(void);
void _bu_init(void);
long _card_info(long chan);
long _card_load(long chan);
long _card_clear(long chan);

long open(char *name, unsigned long mode);
long close(long fd);
long read(long fd, void *buf, long n);
long write(long fd, void *buf, long n);
long lseek(long fd, long offset, long whence);
long format(char *fs);
long cd(char *path);
struct DIRENTRY *firstfile(char *name, struct DIRENTRY *dir);
struct DIRENTRY *nextfile(struct DIRENTRY *dir);
long delete(char *name);

#endif
