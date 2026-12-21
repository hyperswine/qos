#ifndef QOS_NATIVE_SHARED_BOOT_H
#define QOS_NATIVE_SHARED_BOOT_H
/* Intent: Shared-plane native process boot record (`qos_shared_boot_t`) passed
 * from `loader/process.c` to `qos/native/proc_entry.c`. Layout is gated by
 * `FPR_NATIVE_ABI`; `proc_entry.c` also checks each plane table's version and
 * writes `refused` without spawning if incompatible. */

/* The shared-plane boot block: the kernel fills it, the process's entry
 * reads it.  Its layout is part of FPR_NATIVE_ABI (v5 carries the two
 * plane tables apart; v4 appended the network-owner callback).  The
 * loader rejects images built against another FPR_NATIVE_ABI before this
 * block is consumed; the entry then checks each table's own version and
 * REFUSES (writes `refused`, spawns nothing) on a table it was not built
 * against, so the two contracts can move without moving the layout. */
/* The shape of the messages a process and the kernel's services exchange
 * (endpoint and namespace requests, storage, app sessions). Nothing else in
 * an image says it, so it is part of the identity the loader checks: raise it
 * whenever such a request or answer changes. 1: typed actor handles.
 * 2: shared boot includes kernel console and time callbacks.
 * 3: Graphics Render includes indexed models in the shared surface item type.
 * tools/native-abi.sol reads it from here. */
#define QOS_MESSAGE_ABI 3u
#define QOS_NET_BOOT_ABI 0x4e455431UL
typedef struct {
  fpr_plane_actors_t *actors;  /* the scheduler contract (fpr.h) */
  fpr_plane_memory_t *memory;  /* the shared-heap contract (fpr.h) */
  void *reply;
  uw pid;
  void (*on_exit)(void);
  void *root;
  void *ns;
  uw net_abi;
  V (*net_owner)(void);
  const char *refused;         /* set by the entry: why it did not start */
  void (*putc)(char);
  uint64_t (*mtime)(void);
} qos_shared_boot_t;
#endif
