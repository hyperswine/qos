/* qlink_sock.h -- TCP connections carried over qlink's SOCKETS channel.
 *
 * Intent:
 *   A board with a UART and no network still serves TCP: the host (qhost
 *   serve) listens on its own ports and relays each connection's bytes over
 *   the link. The board's side implements hal/os/osnet.h on a qport.
 *
 * Messages, both ways, in the channel's ordered byte stream:
 *     [op][connection][length lo][length hi][payload]
 *   board -> host
 *     LISTEN    payload: port lo, hi. The host listens for the board.
 *     UNLISTEN  payload: port lo, hi.
 *     DATA      bytes for the peer.
 *     CREDIT    payload: count lo, hi. The program has read that many more
 *               bytes of this connection.
 *     CLOSE     the board is done with the connection (or refused it).
 *   host -> board
 *     OPEN      a peer connected. payload: port lo, hi, then its address
 *               as text. The host picks the connection number, 1..255,
 *               and does not reuse it until both sides have sent CLOSE.
 *     DATA      bytes from the peer.
 *     CLOSE     the peer closed, or the host dropped the connection.
 *
 * Flow control. The host holds at most QSOCK_WINDOW bytes of a connection
 * that the board has not credited, so the board's buffer for it (that many
 * bytes) cannot overflow and the link never has to refuse a frame, which
 * would stall every other channel. The board has the same send window. DRAIN returns credit after
 * a TCP write; ABORT reports that the host cannot write to the socket.
 *
 * A new session (the host reconnected) ends every connection: the new host
 * knows none of them. The ports are announced again. */
#ifndef QOS_QLINK_SOCK_H
#define QOS_QLINK_SOCK_H
#include "qlink_port.h"

enum { QSOCK_LISTEN = 1, QSOCK_DATA = 2, QSOCK_CLOSE = 3, QSOCK_CREDIT = 4, QSOCK_UNLISTEN = 5, QSOCK_OPEN = 1, QSOCK_ENTROPY = 4, QSOCK_DRAIN = 6, QSOCK_ABORT = 7 };
/* One connection's receive buffer on the board: what a host may send ahead.
 * 4 KiB holds a browser's whole request, so it arrives without a round
 * trip of credits. */
#define QSOCK_WINDOW 4096u
/* the most payload in one message: a qlink frame less the header */
#define QSOCK_CHUNK (QLINK_PAYLOAD_MAX - 4u)

/* Bind the osnet_* calls to this port. now_ms is the board's clock. */
void qsock_init(qport_t *port);
/* frames dropped because they broke the protocol (0 on a healthy link) */
uint32_t qsock_faults(void);
/* host to board, op 4 ENTROPY: 32 bytes of the host's own randomness,
 * sent once a session. The board has no noise source; this seeds
 * hal/os/csprng.c, which osnet_random reads. conn is 0. */
#endif
