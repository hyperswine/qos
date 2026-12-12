#ifndef QOS_NATIVE_SHARED_BOOT_H
#define QOS_NATIVE_SHARED_BOOT_H
/* Intent: Shared-plane native process boot record (`qos_shared_boot_t`) passed
 * from `loader/process.c` to `qos/native/proc_entry.c`. Layout is gated by
 * `FPR_NATIVE_ABI`; `proc_entry.c` also checks each plane table's version and
 * writes `refused` without spawning if incompatible. */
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
} qos_shared_boot_t;
#endif
