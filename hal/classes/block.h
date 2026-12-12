/* Intent: BLOCK device-class vtable contract (qos_block_ops) and page geometry
 * (BLOCK_PAGE = 4096) shared by hal/classes/block.c and all block drivers.
 * Invariant: hal/classes/block.c checks bounds before invoking ops; medium
 * failures fail-stop the caller via fpr_actor_fail (except flush, which returns
 * 0 durable, 1 unsupported, or <0 failed). */
#ifndef QOS_CLASS_BLOCK_H
#define QOS_CLASS_BLOCK_H
#include <stdint.h>

#define BLOCK_PAGE            4096u
#define QOS_BLOCK_OPS_VERSION 1u

typedef struct qos_block_ops {
  uint32_t version;   /* QOS_BLOCK_OPS_VERSION */
  uint32_t range_max; /* most pages one read_range or write_record may cover */
  uint64_t (*pages)(void *st);
  void (*read)(void *st, uint64_t page, uint32_t count, uint8_t *dst);
  void (*write_record)(void *st, uint64_t page, const uint8_t *hdr, uint32_t hlen,
                       const uint8_t *payload, uint32_t plen);
  int (*flush)(void *st);
} qos_block_ops;

#endif
