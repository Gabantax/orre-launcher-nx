/* The Switch has no mmap (libnx): mGBA's anonymous maps become calloc (DISABLE_ANON_MMAP, switch/build-host.sh), and
 * its file maps the read-into-memory fallback (newlib defines no _POSIX_MAPPED_FILES). Only the include is needed. */
#ifndef COLO_SWITCH_SYS_MMAN_H
#define COLO_SWITCH_SYS_MMAN_H
#endif
