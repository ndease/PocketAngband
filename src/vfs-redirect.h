/*
 * vfs-redirect.h - force-included (-include) into Angband's z-file.c only.
 *
 * Pulls in the system headers z-file.c uses first, so their include guards
 * keep them from being re-read under the macros below, then renames every
 * file-system call z-file.c makes onto the RAM file system in vfs.h. The
 * stdio calls on an open FILE (fread, fseek, fclose...) need no renaming:
 * vfs_fopen returns a real FILE backed by vfs callbacks.
 */
#ifndef POCKET_VFS_REDIRECT_H
#define POCKET_VFS_REDIRECT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef __NEWLIB__
/* newlib has no directory API, and z-file.c's own #include <dirent.h> would
 * hit an #error: mark it as already included. The VFS supplies the API. */
# define _DIRENT_H_
#else
# include <dirent.h>
#endif
#include <sys/types.h>
#include <sys/stat.h>

#include "vfs.h"

#define fopen    vfs_fopen
#define fdopen   vfs_fdopen
#define open     vfs_open
#define stat     vfs_stat       /* both struct stat and stat() */
#define remove   vfs_remove
#define rename   vfs_rename
#define mkdir    vfs_mkdir
#define DIR      VFS_DIR
#define dirent   vfs_dirent     /* struct dirent */
#define opendir  vfs_opendir
#define readdir  vfs_readdir
#define closedir vfs_closedir

#endif
