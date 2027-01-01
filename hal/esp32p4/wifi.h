/* wifi.h -- a Wi-Fi station through the board's ESP32-C6.
 *
 * Intent: join one network and hand Ethernet frames up and down. The C6
 * runs the 802.11 and WPA work; this side speaks ESP-Hosted's RPC (a
 * protobuf message in a small envelope on the SERIAL interface) to
 * configure it, with no ESP-IDF and no protobuf library.
 *
 * Owns: the RPC exchange and the station's state. The network's name and
 * passphrase are the caller's: they go to the C6 into its RAM only
 * (storage is set to RAM before the configuration), are never printed,
 * and the copies made here on the way are cleared once sent.
 */
#ifndef QOS_WIFI_H
#define QOS_WIFI_H
#include <stdint.h>

enum { WIFI_DOWN = 0, WIFI_JOINING = 1, WIFI_UP = 2 };

/* Bring the link up, configure the C6 as a station and ask it to join.
 * 0, or a negative step number after printing what failed. The join itself
 * finishes later: poll wifi_state. */
int wifi_start(const uint8_t *ssid, uint32_t ssid_len, const uint8_t *passphrase, uint32_t passphrase_len);
/* Take what the C6 has to say: events, and Ethernet frames, which go to
 * `frame`. Call it often. One for a spent eight-frame budget,
 * zero on idle, negative on link failure. */
int wifi_poll(void (*frame)(const uint8_t *bytes, uint32_t n));
int wifi_state(void);
/* the last disconnect reason the C6 gave (an 802.11 or Espressif code), 0 if none */
uint32_t wifi_reason(void);
const uint8_t *wifi_mac(void);
/* One Ethernet frame out: 1 sent, 0 the C6 is busy (try again), -1 failed. */
int wifi_send(const uint8_t *bytes, uint32_t n);
#endif
