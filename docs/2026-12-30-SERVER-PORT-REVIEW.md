# ESP32-P4 and Spectre-SPU server port review

| Finding | Consequence | Correction and regression |
|---|---|---|
| P4 initialized network callbacks only after Wi-Fi startup succeeded. | A server opening its first listener during the ten-second retry interval called a null allocator. | Install callbacks before joining. The host network test opens port 80 offline and accepts a connection on it after DHCP. |
| A restarted SPU relay reused wire IDs still held by application descriptors. | The board dropped the new OPEN, leaving the new client waiting. | Map current-session wire IDs to independent descriptor slots. The socket test reuses ID 1, reads the old descriptor to EOF, closes it, and uses the new connection. |
| The Gowin build copied placement 1 for every requested placement. | A placement-2 build could fail or publish an old placement-1 image. | Publish a timing-qualified image from this run. HDL tests cover a fresh output directory and one containing an older placement. |
| The SPU benchmark accepted incomplete kernel output. | Missing kernels could produce a passing aggregate throughput figure. | Validate the ordered host reference for the whole SPU run and the supported MPU prefix. HDL tests cover missing, early, repeated and complete results. |
| The host buffered SPU writes without a per-client bound. | A slow reader could exhaust relay memory and disconnect unrelated clients. | Limit each direction to one window per connection. Return outbound credit after successful TCP writes. The socket test stalls one client, writes to a second, and resumes the first by exactly the number of bytes drained. |

## Physical verification

The Function EV board served the seven-byte HTTP response `port-ok` over
Wi-Fi after a normal boot. With `tests/p4-first-join.c` linked via
`--wrap=wifi_start`, its first join failed, the application opened its
listener offline, and the board served the same response after the
ten-second retry and DHCP.

The Tang Nano 20K ran the placement-2 image at 54 MHz. The test server
accepted the first client and wrote `held` while retaining its descriptor.
After restarting qhost, a second client received HTTP 200 and `port-ok`
when the server closed the first descriptor. Both boards used RAM loads.
