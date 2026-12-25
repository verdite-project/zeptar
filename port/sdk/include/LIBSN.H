/* LIBSN: the debugger link. pollhost() was a break for the development kit: nothing here. */
#ifndef PORT_LIBSN_H
#define PORT_LIBSN_H

#define pollhost() ((void)0)

/* PCDRV, the development kit's host files (VS.EXE's unused debug picture loader): there is no host (port/sdk/api.c) */
int PCopen(char *name, int flags, int perms);
int PCread(int fd, char *buf, int len);
int PCclose(int fd);

#endif
