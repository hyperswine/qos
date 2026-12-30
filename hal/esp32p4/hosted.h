/* hosted.h -- the SDIO link to the board's ESP32-C6 and ESP-Hosted's frames
 * on it.
 *
 * Intent: the ESP32-P4 has no radio. On the Function EV board an ESP32-C6
 * running Espressif's ESP-Hosted firmware is wired to the P4's SDMMC
 * controller (slot 1: CLK 18, CMD 19, D0-D3 14-17; the C6's enable on GPIO
 * 54). This is the host side of that link with no ESP-IDF underneath:
 * controller bring-up, card selection, and frames in both directions.
 *
 * Owns: the SDMMC controller, the pins above, and the frame stream.
 * A frame is a 12-byte header and a payload; if_type says whose it is.
 */
#ifndef QOS_HOSTED_H
#define QOS_HOSTED_H
#include <stdint.h>

enum { HOSTED_STA = 1, HOSTED_SERIAL = 3, HOSTED_HCI = 4, HOSTED_PRIVATE = 5 };
/* The largest payload: an Ethernet frame. The C6's own buffers are 1,536
 * bytes, header included. */
#define HOSTED_PAYLOAD_MAX 1524u

/* Reset the C6, bring the link up and take its start-up frame: 0, or the
 * step that failed (printed with the controller's state). */
int hosted_start(void);
/* Change the bus from the 400 kHz, one data line it starts at: the clock
 * becomes 80 MHz / (2 * divider), on four data lines if asked. Checked with
 * a command and a data transfer: 0, or nonzero with the link back at the
 * slow setting. */
int hosted_speed(unsigned divider, int four_lines);
/* One frame to the C6: 1 sent, 0 the C6 has no buffer free (try again),
 * -1 the link failed. `more` marks a fragment that another follows. */
int hosted_send(uint8_t if_type, int more, const uint8_t *payload, uint32_t n);
/* The next frame from the C6: 1 with *payload pointing at n bytes that stay
 * valid until the next call, 0 nothing waiting, -1 the link failed. */
int hosted_receive(uint8_t *if_type, uint8_t *flags, const uint8_t **payload, uint32_t *n);
/* Clear the buffers frames pass through, after one that held a secret. */
void hosted_forget(void);
/* counters for a report */
typedef struct { uint32_t frames_in, frames_out, bytes_in, bytes_out, no_credit, resyncs; } hosted_stats_t;
extern hosted_stats_t hosted_stats;
#endif
