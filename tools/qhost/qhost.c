/* Intent: Host-side qlink client for QOS Native boards (hal/link/qlink.h,
 * hal/link/qlink_port.h), providing interactive console attachment (`attach`)
 * and scripted test automation (`script`) over a serial port or unix: socket;
 * `serve` carries TCP for the Spectre-SPU and `p4load` loads an ESP32-P4.
 * Invariant: maintains one reliable frame in flight (window 1, <=14 payload
 * bytes) paced at <=24 wire bytes every 3 ms for Tang Nano USB-UART stability,
 * serves clock/audio/sandboxed --root files after HELLO, and sends BYE and
 * drains the line before exit. Exit codes: 0 pass, 1 fail, 2 usage, 3 timeout. */

/* qhost: the host side of a QOS Native board's qlink (hal/ql/qlink.h).
 *
 *   qhost hdmi PORT on|off|status   Spectre-MPU GUI Shell shortcut
 *   qhost attach PORT [--mhz N | --spectre-mpu] [--settle S]
 *       An interactive console: keys go to the board in console frames,
 *       its console frames come back to this terminal (Ctrl-] quits).
 *   qhost serve PORT --spectre-spu [--baud N] [--bind ADDR] [--map BOARD:HOST]... [--until TEXT]
 *       Carry TCP for a board that has no network (hal/link/qlink_sock.h):
 *       listen on this machine for every port the board asks for and relay
 *       each connection over the SOCKETS channel. A board port is served on
 *       the same port here unless --map names another; ADDR defaults to
 *       127.0.0.1. The board's random device is seeded from this machine's
 *       at the start. Console output is shown. Runs until interrupted, or
 *       until the console has shown TEXT.
 *   qhost p4load PORT LOADER.bin KERNEL.bin [--until TEXT]... [--seconds S] [--load-baud N] [--esptool CMD]
 *       Put a QOS kernel on an ESP32-P4 (hal/esp32p4/loader.c has the
 *       wire): esptool's load_ram puts LOADER.bin in the chip's RAM through
 *       the ROM downloader, this sends KERNEL.bin to it at N baud (default
 *       921600, the loader's LOAD_BAUD) and then shows the console, which
 *       is plain text here, not qlink. Runs until a line holds a TEXT
 *       (exit 0), S seconds pass (exit 3) or it is interrupted (exit 0
 *       when no TEXT was asked for). Nothing is written to flash, and on
 *       every way out the board is reset, so it boots what its flash holds.
 *       CMD defaults to esptool.py.
 *   qhost script PORT [--mhz N | --spectre-mpu] [--settle S] [--root DIR] [--wait S] OP...
 *       send-line TEXT          a line to the board's console
 *       send TEXT               bytes to the console (\r \n \t \\ escapes)
 *       drag X Y X2 Y2        press at X Y, move to X2 Y2 and release
 *       move X Y              absolute pointer motion without a click
 *       click X Y             absolute position and left-button press and release
 *       key CODE                a key press and release on the input channel
 *                               (an evdev key code)
 *       hdmi on|off|status       set or read the Spectre-MPU HDMI output
 *       expect-tone SECONDS     wait for a tone on the audio channel
 *       expect TEXT SECONDS     wait until console output since the last
 *                               expect holds TEXT
 *       soak N SECONDS          send `soak N`, then check N numbered lines
 *                               (each carrying 03, 7E and 7D) arrive in order
 *       delay MS
 *
 * Opening sends a control HELLO (again every 0.3 s, for --wait seconds,
 * default 3); the board starts a new session and answers.
 * The host then serves the board's other channels (hal/link/qlink_port.h):
 * the clock (its epoch milliseconds after HELLO and every minute), host
 * files under --root DIR (no ".." and nothing outside DIR; without --root
 * every file request is refused), and audio (tones are reported on stderr
 * and played with afplay on macOS or aplay elsewhere when present). On exit
 * it sends BYE and waits for the line to go quiet before closing.
 * PORT is a serial device (baud = N MHz * 1e6 / 868, default 84) or
 * unix:/path (QEMU -serial unix:/path,server). Bytes the board sends outside
 * frames (ROM output, panics) are shown as they come.
 *
 * Pacing: one console frame in flight to the board (window 1, at most 14
 * payload bytes), written in pieces of at most 24 bytes 3 ms apart. The
 * Tang Nano's USB bridge drops board-to-host bytes when a single host write
 * is large (docs/2026-11-18-SPECTRE-84-SPIKES.md).
 * Exit: 0 pass, 1 failure, 2 usage, 3 timeout. */
#define _DARWIN_C_SOURCE
#define _GNU_SOURCE
#include "qlink.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <IOKit/serial/ioss.h>
#else
/* The kernel header supplies struct termios2 for arbitrary baud rates.
 * Its legacy struct termios shares a tag with libc's different tty ABI. */
#define termios kernel_termios
#include <asm/termbits.h>
#undef termios
#endif

static int fd = -1;
static int is_serial;
/* Spectre-MPU uses 115200 baud at both 54 and 72 MHz and a 16-byte RX queue. */
static int spectre_mpu;
/* Spectre-SPU: 115200 baud and a 2,048-byte receive queue in block RAM, so
 * the host need not trickle. What bounds a write is the Tang Nano's USB
 * bridge, which loses board-to-host bytes when one host write is large:
 * 24 bytes 3 ms apart is the pace measured safe on that bridge
 * (docs/2026-11-18-SPECTRE-84-SPIKES.md). --burst and --gap change it. */
static int spectre_spu;
static unsigned long baud_asked; /* --baud: the rate the board's kernel was built for */
static size_t spu_burst = 24;
static double spu_gap = 3.0;
static double last_write;
/* ---- what the board sends ---------------------------------------------------- */
static int echo_out = 1;
static char *seen;           /* console output since the last expect */
static size_t seen_n, seen_cap;
static int hello_seen;
static uint8_t nonce;        /* this session's HELLO nonce, never 0 */
static uint8_t *req;
static size_t req_n, req_cap;
static int req_ready;
static int tones_heard;
static uint8_t hdmi_serial;
static int hdmi_reply = -1;
static qlink_t ql;
static int port_closed;
/* ---- the board's other channels ---------------------------------------------- */
static const char *root;     /* --root: the directory host files are served from */
static char root_real[PATH_MAX];
static double clock_sent;
static struct termios saved_tty;

static void die(int code, const char *fmt, ...);
static double now_s(void);
static uint32_t ms(void *ctx);
static void sleep_ms(double v);
static void open_port(const char *port, double mhz, double settle);
static void wire(void *ctx, const uint8_t *b, size_t n);
static int deliver(void *ctx, uint8_t ch, const uint8_t *p, size_t n);
static void raw(void *ctx, uint8_t b);
static void pump(double seconds);
static void send_msg(uint8_t ch, const uint8_t *p, size_t n, double deadline);
static void send_console(const uint8_t *p, size_t n, double deadline);
static void send_clock(void);
static void play_tone(unsigned freq, unsigned dur_ms);
static void service(void);
static int expect(const char *text, double seconds);
static int soak(long count, double seconds);
static void bye(void);
static void on_signal(int sig);
static void restore_tty(void);
static int attach(void);
static int serve(void);
static int serve_option(const char *name, const char *value);
static void sock_bytes(const uint8_t *p, size_t n);
static int p4load(int argc, char **argv);
static void set_baud(unsigned long baud);
static void write_all(const uint8_t *b, size_t n);

static int hdmi_action(const char *arg) {
  if (!strcmp(arg, "off")) return QLINK_HDMI_OFF;
  if (!strcmp(arg, "on")) return QLINK_HDMI_ON;
  if (!strcmp(arg, "status")) return QLINK_HDMI_STATUS;
  die(2, "expected hdmi on|off|status");
  return -1;
}

static void hdmi(int action) {
  uint8_t event[4] = {QLINK_HDMI, action, nonce, ++hdmi_serial};
  hdmi_reply = -1;
  double deadline = now_s() + 30;
  send_msg(QLINK_CH_INPUT, event, sizeof event, deadline);
  while (hdmi_reply < 0) {
    if (now_s() > deadline) die(3, "no HDMI reply from Spectre GUI Shell");
    pump(0.02);
  }
  if (hdmi_reply == QLINK_HDMI_UNSUPPORTED) die(1, "FPGA image lacks HDMI control");
  if (hdmi_reply == QLINK_HDMI_TIMEOUT) die(3, "FPGA did not apply the HDMI request");
  if (hdmi_reply > QLINK_HDMI_ON || (action != QLINK_HDMI_STATUS && action != hdmi_reply))
    die(1, "unexpected HDMI state %d", hdmi_reply);
  printf("hdmi %s\n", hdmi_reply ? "on" : "off");
  fflush(stdout);
}

int main(int argc, char **argv) {
  int shortcut = argc >= 2 && !strcmp(argv[1], "hdmi");
  if (shortcut && argc != 4) die(2, "usage: qhost hdmi PORT on|off|status");
  if (argc >= 2 && !strcmp(argv[1], "p4load")) return p4load(argc, argv);
  if (argc < 3 || (!shortcut && strcmp(argv[1], "attach") && strcmp(argv[1], "script") && strcmp(argv[1], "serve")))
    die(2, "usage: qhost hdmi PORT on|off|status | qhost p4load PORT LOADER.bin KERNEL.bin [--until TEXT]... [--seconds S] | qhost attach PORT [--mhz N | --spectre-mpu] [--settle S] [--root DIR] | qhost script PORT [--mhz N | --spectre-mpu] [--settle S] [--root DIR] OP...");
  const char *mode = argv[1], *port = argv[2];
  double mhz = 84, settle = 0, wait_hello = 3;
  /* Frames to the board: one of at most 14 bytes in flight for the boards
   * with small receive queues. The Spectre-SPU's defaults are set below. */
  int frame_max = 0, window = 0;
  int action = shortcut ? hdmi_action(argv[3]) : -1;
  if (shortcut) { spectre_mpu = 1; wait_hello = 15; echo_out = 0; }
  int i = 3;
  for (; !shortcut && i < argc; ) {
    if (!strcmp(argv[i], "--spectre-mpu")) { spectre_mpu = 1; i++; continue; }
    if (!strcmp(argv[i], "--spectre-spu")) { spectre_spu = 1; i++; continue; }
    if (i + 1 >= argc) break;
    if (!strcmp(argv[i], "--baud")) { baud_asked = strtoul(argv[i + 1], 0, 10); if (baud_asked < 300) die(2, "--baud must be at least 300"); i += 2; continue; }
    if (!strcmp(argv[i], "--burst")) { spu_burst = (size_t)atol(argv[i + 1]); if (!spu_burst) die(2, "--burst must be at least 1"); i += 2; continue; }
    if (!strcmp(argv[i], "--gap")) { spu_gap = atof(argv[i + 1]); i += 2; continue; }
    if (!strcmp(argv[i], "--frame")) { frame_max = atoi(argv[i + 1]); if (frame_max < 8 || frame_max > 255) die(2, "--frame must be 8..255"); i += 2; continue; }
    if (!strcmp(argv[i], "--window")) { window = atoi(argv[i + 1]); if (window < 1 || window > (int)QLINK_WINDOW_MAX) die(2, "--window must be 1..%u", QLINK_WINDOW_MAX); i += 2; continue; }
    if (!strcmp(mode, "serve") && serve_option(argv[i], argv[i + 1])) { i += 2; continue; }
    if (!strcmp(argv[i], "--mhz")) mhz = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "--settle")) settle = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "--wait")) wait_hello = atof(argv[i + 1]);
    else if (!strcmp(argv[i], "--root")) {
      root = argv[i + 1];
      if (!realpath(root, root_real)) die(1, "--root %s: %s", root, strerror(errno));
    } else break;
    i += 2;
  }
  if (!strcmp(mode, "serve") && !spectre_spu) die(2, "serve needs --spectre-spu: only that board carries sockets");
  if (!strcmp(mode, "serve") && i < argc) die(2, "serve: unknown option %s", argv[i]);
  /* A frame of 128 with two in flight is under 300 wire bytes: a quarter of
   * what the board's receive side holds before the program has to look. */
  if (!frame_max) frame_max = spectre_spu ? 128 : 14;
  if (!window) window = spectre_spu ? 2 : 1;
  open_port(port, mhz, settle);
  qlink_config_t cfg = {wire, ms, deliver, raw, 0, (uint8_t)window, (uint8_t)frame_max, 300};
  qlink_init(&ql, &cfg);
  ql.separate_flags = spectre_mpu || spectre_spu;
  /* open a session: the board resets its sequence state and answers HELLO */
  /* every retry repeats the same nonce, so the board resets once */
  nonce = (uint8_t)(1 + (getpid() ^ (unsigned)(now_s() * 1000)) % 255);
  uint8_t hello[6] = {'H', 'E', 'L', 'L', 'O', nonce};
  double give_up = now_s() + wait_hello;
  while (!hello_seen) {
    if (now_s() > give_up) die(1, "no qlink HELLO from the board (is it running a qlink console?)");
    qlink_send_unreliable(&ql, QLINK_CH_CONTROL, hello, sizeof hello);
    double end = now_s() + 0.3;
    while (!hello_seen && now_s() < end) pump(0.01);
  }
  /* The link was reset where the board's HELLO was seen (deliver): frames
   * the board sends straight after it, in the same read, already belong
   * to this session, and a reset here would forget them. */
  /* end the session on every exit: a board left streaming into a closed
   * port wedged the Tang Nano's USB bridge */
  atexit(bye);
  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  signal(SIGHUP, on_signal);
  signal(SIGPIPE, SIG_IGN); /* a guest that powered off closes the socket */
  send_clock();
  if (shortcut) { hdmi(action); return 0; }
  if (!strcmp(mode, "attach")) return attach();
  if (!strcmp(mode, "serve")) return serve();
  echo_out = 1;
  for (; i < argc;) {
    const char *op = argv[i];
    if (!strcmp(op, "send-line") && i + 1 < argc) {
      char line[1100];
      int n = snprintf(line, sizeof line, "%s\n", argv[i + 1]);
      seen_n = 0;
      if (seen) seen[0] = 0;
      send_console((uint8_t *)line, (size_t)n, now_s() + 30);
      i += 2;
    } else if (!strcmp(op, "expect") && i + 2 < argc) {
      if (!expect(argv[i + 1], atof(argv[i + 2]))) return 3;
      i += 3;
    } else if (!strcmp(op, "soak") && i + 2 < argc) {
      echo_out = 0;
      if (!soak(atol(argv[i + 1]), atof(argv[i + 2]))) return 1;
      echo_out = 1;
      i += 3;
    } else if (!strcmp(op, "send") && i + 1 < argc) { /* bytes as given, with \r \n \t \\ escapes */
      const char *t = argv[i + 1];
      char buf[1100];
      size_t n = 0;
      for (; *t && n < sizeof buf; t++) {
        if (*t == '\\' && t[1]) {
          t++;
          buf[n++] = *t == 'r' ? '\r' : *t == 'n' ? '\n' : *t == 't' ? '\t' : *t;
        } else buf[n++] = *t;
      }
      seen_n = 0;
      if (seen) seen[0] = 0;
      send_console((uint8_t *)buf, n, now_s() + 30);
      i += 2;
    } else if (!strcmp(op, "drag") && i + 4 < argc) {
      unsigned pos[2];
      for (int j=0; j<2; ++j) {
        char *ax, *ay;
        const char *sx=argv[i+1+2*j], *sy=argv[i+2+2*j];
        long x=strtol(sx,&ax,10), y=strtol(sy,&ay,10);
        if (*ax || *ay || ax==sx || ay==sy || x<0 || y<0 || x>=1024 || y>=600) {
          fprintf(stderr,"qhost: drag expects two 1024x600 pixel positions\n");
          return 2;
        }
        pos[j]=(unsigned)x | ((unsigned)y << 10);
      }
      uint8_t down[8]={2,pos[0],pos[0]>>8,pos[0]>>16,3,1,0,0};
      uint8_t up[8]={2,pos[1],pos[1]>>8,pos[1]>>16,3,0,0,0};
      send_msg(QLINK_CH_INPUT, down, sizeof down, now_s() + (spectre_mpu ? 90 : 10));
      send_msg(QLINK_CH_INPUT, up, sizeof up, now_s() + (spectre_mpu ? 90 : 10));
      i += 5;
    } else if ((!strcmp(op, "click") || !strcmp(op, "move")) && i + 2 < argc) {
      char *ax, *ay;
      long x = strtol(argv[i+1], &ax, 10), y = strtol(argv[i+2], &ay, 10);
      if (*ax || *ay || ax == argv[i+1] || ay == argv[i+2] ||
          x < 0 || y < 0 || x >= 1024 || y >= 600) {
        fprintf(stderr, "qhost: pointer expects a 1024x600 pixel position\n");
        return 2;
      }
      unsigned pos = (unsigned)x | ((unsigned)y << 10);
      uint8_t ev[12] = {2, pos, pos >> 8, pos >> 16, 3,1,0,0, 3,0,0,0};
      send_msg(QLINK_CH_INPUT, ev, !strcmp(op, "move") ? 4 : sizeof ev, now_s() + (spectre_mpu ? 90 : 10));
      i += 3;
    } else if (!strcmp(op, "key") && i + 1 < argc) {
      unsigned code = (unsigned)atoi(argv[i + 1]);
      uint8_t ev[8] = {1, (uint8_t)code, (uint8_t)(code >> 8), 1, 1, (uint8_t)code, (uint8_t)(code >> 8), 0};
      send_msg(QLINK_CH_INPUT, ev, sizeof ev, now_s() + (spectre_mpu ? 90 : 10));
      i += 2;
    } else if (!strcmp(op, "hdmi") && i + 1 < argc) {
      if (!spectre_mpu) die(2, "hdmi requires --spectre-mpu");
      hdmi(hdmi_action(argv[i + 1]));
      i += 2;
    } else if (!strcmp(op, "expect-tone") && i + 1 < argc) {
      double end = now_s() + atof(argv[i + 1]);
      int before = tones_heard;
      while (tones_heard == before) {
        if (now_s() > end) { fprintf(stderr, "qhost: no tone arrived\n"); return 3; }
        pump(0.02);
      }
      i += 2;
    } else if (!strcmp(op, "delay") && i + 1 < argc) {
      double end = now_s() + atof(argv[i + 1]) / 1000;
      while (now_s() < end) pump(0.01);
      i += 2;
    } else die(2, "unknown or incomplete op: %s", op);
  }
  return 0;
}

/* ---- Helpers ---- */

static void die(int code, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  fputs("qhost: ", stderr);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
  va_end(ap);
  exit(code);
}

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static uint32_t ms(void *ctx) { (void)ctx; return (uint32_t)(now_s() * 1000); }

static void sleep_ms(double v) {
  struct timespec t = {(time_t)(v / 1000), (long)(fmod(v, 1000.0) * 1e6)};
  nanosleep(&t, 0);
}

/* The serial port raw, 8 data bits, at any rate the adapter takes. */
static void set_baud(unsigned long baud) {
#ifdef __APPLE__
  struct termios t;
  if (tcgetattr(fd, &t)) die(1, "tcgetattr: %s", strerror(errno));
  t.c_iflag = t.c_oflag = t.c_lflag = 0;
  t.c_cflag = CS8 | CREAD | CLOCAL;
  cfsetispeed(&t, B115200);
  cfsetospeed(&t, B115200);
  if (tcsetattr(fd, TCSANOW, &t)) die(1, "tcsetattr: %s", strerror(errno));
  speed_t speed = (speed_t)baud;
  if (ioctl(fd, IOSSIOSPEED, &speed)) die(1, "IOSSIOSPEED %lu: %s", baud, strerror(errno));
#else
  struct termios2 t;
  if (ioctl(fd, TCGETS2, &t)) die(1, "TCGETS2: %s", strerror(errno));
  t.c_iflag = t.c_oflag = t.c_lflag = 0;
  t.c_cflag = CS8 | CREAD | CLOCAL | BOTHER;
  t.c_ispeed = t.c_ospeed = (speed_t)baud;
  if (ioctl(fd, TCSETS2, &t)) die(1, "TCSETS2: %s", strerror(errno));
#endif
}

static void open_port(const char *port, double mhz, double settle) {
  if (!strncmp(port, "unix:", 5)) {
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    snprintf(a.sun_path, sizeof a.sun_path, "%s", port + 5);
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a)) die(1, "connect %s: %s", port + 5, strerror(errno));
    fcntl(fd, F_SETFL, O_NONBLOCK);
    return;
  }
  is_serial = 1;
  fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK);
  if (fd < 0) die(1, "open %s: %s", port, strerror(errno));
  unsigned long baud = baud_asked ? baud_asked : spectre_mpu || spectre_spu ? 115200 : (unsigned long)llround(mhz * 1e6 / 868);
  set_baud(baud);
  tcflush(fd, TCIOFLUSH);
  if (settle > 0) { sleep_ms(settle * 1000); tcflush(fd, TCIFLUSH); }
}

static void write_all(const uint8_t *b, size_t n) {
  while (n) {
    fd_set w;
    FD_ZERO(&w);
    FD_SET(fd, &w);
    struct timeval tv = {5, 0};
    if (select(fd + 1, 0, &w, 0, &tv) <= 0) die(1, "write timeout");
    ssize_t k = write(fd, b, n);
    if (k < 0) { if (errno == EAGAIN || errno == EINTR) continue; die(1, "write: %s", strerror(errno)); }
    b += k;
    n -= (size_t)k;
  }
  if (is_serial) tcdrain(fd);
}

/* qlink's wire writer: pieces of at most 24 bytes, 3 ms apart */
static void wire(void *ctx, const uint8_t *b, size_t n) {
  (void)ctx;
  while (n) {
    size_t burst = spectre_spu ? spu_burst : spectre_mpu ? 8 : 24;
    size_t k = n > burst ? burst : n;
    double gap = (spectre_spu ? spu_gap : spectre_mpu ? 25.0 : 3.0) - (now_s() - last_write) * 1000;
    if (gap > 0) sleep_ms(gap);
    write_all(b, k);
    last_write = now_s();
    b += k;
    n -= k;
  }
}

static void seen_add(const uint8_t *p, size_t n) {
  if (seen_n + n + 1 > seen_cap) {
    seen_cap = (seen_n + n + 1) * 2;
    seen = realloc(seen, seen_cap);
    if (!seen) die(1, "out of memory");
  }
  memcpy(seen + seen_n, p, n);
  seen_n += n;
  seen[seen_n] = 0;
}

/* a file request being reassembled from the files channel:
 * [id][op][plen lo,hi][path][dlen lo,hi][data] */
static size_t req_need(void) {
  if (req_n < 4) return 4;
  size_t plen = req[2] | (size_t)req[3] << 8;
  if (req_n < 6 + plen) return 6 + plen;
  return 6 + plen + (req[4 + plen] | (size_t)req[5 + plen] << 8);
}

static void req_bytes(const uint8_t *p, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (req_ready) { fprintf(stderr, "qhost: a second file request arrived before the first was answered\n"); return; }
    if (req_n + 1 > req_cap) {
      req_cap = req_cap ? req_cap * 2 : 1024;
      req = realloc(req, req_cap);
      if (!req) die(1, "out of memory");
    }
    req[req_n++] = p[i];
    if (req_n >= 4 && req_n == req_need() && (req_n < 6 || req_n >= 6 + (req[2] | (size_t)req[3] << 8))) req_ready = 1;
  }
}

static int deliver(void *ctx, uint8_t ch, const uint8_t *p, size_t n) {
  (void)ctx;
  if (ch == QLINK_CH_CONTROL && n == 6 && !memcmp(p, "HELLO", 5)) { if (p[5] == nonce && !hello_seen) { hello_seen = 1; qlink_reset(&ql); } return 0; }
  if (!hello_seen) return 0; /* the board's previous session, before it answered */
  if (ch == QLINK_CH_DISPLAY && n == 4 && p[0] == QLINK_HDMI &&
      p[2] == nonce && p[3] == hdmi_serial) {
    hdmi_reply = p[1];
    return 0;
  }
  if (ch == QLINK_CH_FILES) { req_bytes(p, n); return 0; }
  if (ch == QLINK_CH_SOCKETS) { sock_bytes(p, n); return 0; }
  if (ch == QLINK_CH_AUDIO) {
    if (n == 5 && p[0] == 1) {
      unsigned f = p[1] | p[2] << 8, d = p[3] | p[4] << 8;
      fprintf(stderr, "qhost: tone %u Hz %u ms\n", f, d);
      tones_heard++;
      play_tone(f, d);
    }
    return 0;
  }
  if (ch != QLINK_CH_CONSOLE) return 0;
  if (echo_out) { fwrite(p, 1, n, stdout); fflush(stdout); }
  seen_add(p, n);
  return 0;
}

static void raw(void *ctx, uint8_t b) {
  (void)ctx;
  if (echo_out) { fputc(b, stdout); fflush(stdout); }
  seen_add(&b, 1);
}

static void pump(double seconds) {
  fd_set r;
  FD_ZERO(&r);
  FD_SET(fd, &r);
  struct timeval tv = {(time_t)seconds, (suseconds_t)(fmod(seconds, 1.0) * 1e6)};
  if (select(fd + 1, &r, 0, 0, &tv) > 0) {
    uint8_t buf[4096];
    ssize_t k = read(fd, buf, sizeof buf);
    if (k > 0) qlink_input(&ql, buf, (size_t)k);
    /* Before the board answers HELLO its frames belong to an old session:
     * acknowledging them only adds bytes to its receive FIFO. */
    if (!hello_seen) ql.ack_owed = 0;
    else if (k == 0) { port_closed = 1; die(1, "the port closed"); }
  }
  qlink_poll(&ql);
  service();
}

/* send a message on a reliable channel, one small frame in flight */
static void send_msg(uint8_t ch, const uint8_t *p, size_t n, double deadline) {
  while (n) {
    while (!qlink_can_send(&ql)) { if (now_s() > deadline) die(3, "timeout sending to the board"); pump(0.005); }
    size_t k = n > ql.cfg.payload_max ? ql.cfg.payload_max : n;
    qlink_send(&ql, ch, p, k);
    p += k;
    n -= k;
  }
  while (!qlink_idle(&ql)) { if (now_s() > deadline) die(3, "timeout: the board did not acknowledge"); pump(0.005); }
}

static void send_console(const uint8_t *p, size_t n, double deadline) { send_msg(QLINK_CH_CONSOLE, p, n, deadline); }

static void send_clock(void) {
  struct timeval tv;
  gettimeofday(&tv, 0);
  char digits[24];
  int n = snprintf(digits, sizeof digits, "%lld", (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000);
  clock_sent = now_s();
  send_msg(QLINK_CH_CLOCK, (uint8_t *)digits, (size_t)n, now_s() + (spectre_mpu ? 90 : 10));
}

/* a path the board named, inside root, or NULL with why */
static char *resolve(const uint8_t *p, size_t n, int must_exist, const char **why) {
  static char out[PATH_MAX];
  char rel[PATH_MAX];
  if (!root) { *why = "qhost serves no files (start it with --root DIR)"; return 0; }
  if (n == 0 || n >= sizeof rel) { *why = "bad path"; return 0; }
  memcpy(rel, p, n);
  rel[n] = 0;
  if (rel[0] == '/' || memchr(rel, 0, n)) { *why = "paths are relative to the served root"; return 0; }
  for (char *c = rel; *c; ) {
    char *e = strchr(c, '/');
    size_t len = e ? (size_t)(e - c) : strlen(c);
    if (len == 2 && c[0] == '.' && c[1] == '.') { *why = "\"..\" is not allowed"; return 0; }
    c += len + (e ? 1 : 0);
    if (!e) break;
  }
  snprintf(out, sizeof out, "%s/%s", root_real, rel);
  /* the file itself (or, for a new file, its directory) must resolve inside root */
  char check[PATH_MAX], real[PATH_MAX];
  snprintf(check, sizeof check, "%s", out);
  if (!must_exist) { char *slash = strrchr(check, '/'); if (slash) *slash = 0; }
  if (!realpath(check, real)) { *why = must_exist ? "no such file" : "no such directory"; return 0; }
  size_t rl = strlen(root_real);
  if (strncmp(real, root_real, rl) || (real[rl] && real[rl] != '/')) { *why = "outside the served root"; return 0; }
  return out;
}

static void file_reply(uint8_t id, int ok, const uint8_t *data, size_t n) {
  uint8_t *m = malloc(4 + n);
  if (!m) die(1, "out of memory");
  m[0] = id; m[1] = ok ? 0 : 1; m[2] = (uint8_t)n; m[3] = (uint8_t)(n >> 8);
  if (n) memcpy(m + 4, data, n);
  send_msg(QLINK_CH_FILES, m, 4 + n, now_s() + 60);
  free(m);
}

static void file_error(uint8_t id, const char *why) { file_reply(id, 0, (const uint8_t *)why, strlen(why)); }

static void serve_file(void) {
  uint8_t id = req[0], op = req[1];
  size_t plen = req[2] | (size_t)req[3] << 8;
  const uint8_t *path = req + 4;
  size_t dlen = req[4 + plen] | (size_t)req[5 + plen] << 8;
  const uint8_t *data = req + 6 + plen;
  const char *why = "";
  if (op == 1 || op == 4) { /* READ, LIST: offset (4) + most bytes (2) */
    if (dlen != 6) { file_error(id, "bad read request"); return; }
    size_t off = data[0] | (size_t)data[1] << 8 | (size_t)data[2] << 16 | (size_t)data[3] << 24;
    size_t want = data[4] | (size_t)data[5] << 8;
    char *full = resolve(path, plen, 1, &why);
    if (!full) { file_error(id, why); return; }
    char *text = 0;
    size_t tn = 0;
    if (op == 1) {
      FILE *f = fopen(full, "rb");
      if (!f) { file_error(id, strerror(errno)); return; }
      text = malloc(want ? want : 1);
      if (fseek(f, (long)off, SEEK_SET) == 0) tn = fread(text, 1, want, f);
      fclose(f);
      file_reply(id, 1, (uint8_t *)text, tn);
    } else {
      DIR *d = opendir(full);
      if (!d) { file_error(id, strerror(errno)); return; }
      size_t cap = 256;
      text = malloc(cap);
      struct dirent *e;
      while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        size_t l = strlen(e->d_name);
        if (tn + l + 1 > cap) { while (tn + l + 1 > cap) cap *= 2; text = realloc(text, cap); }
        memcpy(text + tn, e->d_name, l);
        tn += l;
        text[tn++] = '\n';
      }
      closedir(d);
      size_t from = off < tn ? off : tn, k = tn - from < want ? tn - from : want;
      file_reply(id, 1, (uint8_t *)text + from, k);
    }
    free(text);
  } else if (op == 2 || op == 3) { /* WRITE, APPEND */
    char *full = resolve(path, plen, 0, &why);
    if (!full) { file_error(id, why); return; }
    FILE *f = fopen(full, op == 2 ? "wb" : "ab");
    if (!f) { file_error(id, strerror(errno)); return; }
    size_t w = fwrite(data, 1, dlen, f);
    int bad = fclose(f) != 0 || w != dlen;
    if (bad) file_error(id, "write failed");
    else file_reply(id, 1, 0, 0);
  } else file_error(id, "unknown file operation");
}

static void play_tone(unsigned freq, unsigned dur_ms) {
  const char *player = 0;
#ifdef __APPLE__
  if (access("/usr/bin/afplay", X_OK) == 0) player = "/usr/bin/afplay";
#else
  if (access("/usr/bin/aplay", X_OK) == 0) player = "/usr/bin/aplay";
#endif
  if (!player || !freq || !dur_ms) return;
  char path[] = "/tmp/qhost-tone-XXXXXX";
  int t = mkstemp(path);
  if (t < 0) return;
  unsigned rate = 22050, n = rate * dur_ms / 1000;
  uint8_t h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
                   0,0,0,0,0,0,0,0,2,0,16,0,'d','a','t','a',0,0,0,0};
  uint32_t data = n * 2, riff = 36 + data, br = rate * 2;
  memcpy(h + 4, &riff, 4); memcpy(h + 24, &rate, 4); memcpy(h + 28, &br, 4); memcpy(h + 40, &data, 4);
  if (write(t, h, 44) != 44) { close(t); unlink(path); return; }
  for (unsigned i = 0; i < n; i++) {
    int16_t v = (int16_t)(8000 * sin(2 * M_PI * freq * i / rate));
    if (write(t, &v, 2) != 2) break;
  }
  close(t);
  pid_t pid = fork();
  if (pid == 0) {
    int null = open("/dev/null", O_WRONLY);
    if (null >= 0) { dup2(null, 1); dup2(null, 2); }
    execl(player, player, path, (char *)0);
    _exit(127);
  }
  if (pid > 0) { int st; waitpid(pid, &st, 0); }
  unlink(path);
}

/* answer what the channels asked for; never nested inside itself */
static void service(void) {
  static int busy;
  if (busy || !hello_seen) return;
  busy = 1;
  if (req_ready) { serve_file(); req_n = 0; req_ready = 0; }
  if (!spectre_mpu && clock_sent > 0 && now_s() - clock_sent > 60) send_clock();
  busy = 0;
}

static int expect(const char *text, double seconds) {
  double end = now_s() + seconds;
  while (!seen || !strstr(seen, text)) {
    if (now_s() > end) { fprintf(stderr, "qhost: timed out waiting for \"%s\"\n", text); return 0; }
    pump(0.02);
  }
  seen_n = 0;
  seen[0] = 0;
  return 1;
}

static int soak(long count, double seconds) {
  char cmd[64];
  int len = snprintf(cmd, sizeof cmd, "soak %ld\n", count);
  seen_n = 0;
  if (seen) seen[0] = 0;
  double t0 = now_s();
  send_console((uint8_t *)cmd, (size_t)len, t0 + 10);
  double end = t0 + seconds;
  long next = 0;
  size_t pos = 0, bytes = 0;
  const char *tail = " 0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  for (;;) {
    char *nl;
    while (seen && (nl = memchr(seen + pos, '\n', seen_n - pos))) {
      size_t ln = (size_t)(nl - (seen + pos));
      char want[160];
      int wn = snprintf(want, sizeof want, "S%ld \x03\x7e\x7d%s", next, tail);
      if (ln == (size_t)wn && !memcmp(seen + pos, want, ln)) { next++; bytes += ln + 1; }
      else if (next == count && ln >= 9 && !memcmp(seen + pos, "soak done", 9)) {
        double dt = now_s() - t0;
        printf("soak: %ld lines, %zu bytes in %.1f s (%.0f B/s); frames in %u, resent by host %u, crc errors %u, duplicates %u\n",
               count, bytes, dt, bytes / dt, ql.stats.frames_in, ql.stats.resent, ql.stats.crc_errors, ql.stats.dup_frames);
        return 1;
      } else if (next > 0 || (ln && seen[pos] == 'S')) {
        fprintf(stderr, "qhost: soak line %ld wrong: \"%.*s\"\n", next, (int)(ln > 120 ? 120 : ln), seen + pos);
        return 0;
      }
      pos += ln + 1;
    }
    if (now_s() > end) { fprintf(stderr, "qhost: soak timed out at line %ld of %ld\n", next, count); return 0; }
    pump(0.02);
  }
}

/* Tell the board this session is over and wait until it stops sending
 * before the port closes: closing and reopening the Tang Nano's UART while
 * the FPGA transmits wedges its BL616 bridge until a replug (simple-risc
 * boards/tangnano20k/README.md, "Known issue"). */
static void bye(void) {
  if (!hello_seen || port_closed) return;
  for (int i = 0; i < 3; i++) qlink_send_unreliable(&ql, QLINK_CH_CONTROL, (const uint8_t *)"BYE", 3);
  double end = now_s() + 2.0, quiet_since = now_s();
  while (now_s() < end && now_s() - quiet_since < 0.15) {
    fd_set r;
    FD_ZERO(&r);
    FD_SET(fd, &r);
    struct timeval tv = {0, 20000};
    if (select(fd + 1, &r, 0, 0, &tv) > 0) {
      uint8_t buf[512];
      if (read(fd, buf, sizeof buf) > 0) quiet_since = now_s();
    }
  }
}

static void on_signal(int sig) { (void)sig; exit(130); }
static void restore_tty(void) { tcsetattr(0, TCSANOW, &saved_tty); }

static int attach(void) {
  int tty = isatty(0);
  if (tty) {
    tcgetattr(0, &saved_tty);
    struct termios t = saved_tty;
    cfmakeraw(&t);
    tcsetattr(0, TCSANOW, &t);
    atexit(restore_tty);
    fprintf(stderr, "qhost: attached (Ctrl-] quits)\r\n");
  }
  for (;;) {
    fd_set r;
    FD_ZERO(&r);
    FD_SET(fd, &r);
    FD_SET(0, &r);
    struct timeval tv = {0, 20000};
    if (select(fd + 1, &r, 0, 0, &tv) > 0) {
      if (FD_ISSET(fd, &r)) {
        uint8_t buf[4096];
        ssize_t k = read(fd, buf, sizeof buf);
        if (k > 0) qlink_input(&ql, buf, (size_t)k);
        /* Before the board answers HELLO its frames belong to an old session:
         * acknowledging them only adds bytes to its receive FIFO. */
        if (!hello_seen) ql.ack_owed = 0;
        else if (k == 0) return 1;
      }
      if (FD_ISSET(0, &r)) {
        uint8_t keys[64];
        ssize_t k = read(0, keys, sizeof keys);
        if (k <= 0) return 0;
        for (ssize_t i = 0; i < k; i++) if (keys[i] == 0x1d) return 0; /* Ctrl-] */
        send_console(keys, (size_t)k, now_s() + 10);
      }
    }
    qlink_poll(&ql);
    service();
  }
}

/* ---- sockets for a board without a network (hal/link/qlink_sock.h) -------- */
enum { QSOCK_LISTEN = 1, QSOCK_DATA = 2, QSOCK_CLOSE = 3, QSOCK_CREDIT = 4, QSOCK_UNLISTEN = 5, QSOCK_OPEN = 1, QSOCK_ENTROPY = 4, QSOCK_DRAIN = 6, QSOCK_ABORT = 7 };
#define QSOCK_WINDOW 4096u

typedef struct {
  int fd;            /* -1: the number is free */
  int announced;     /* OPEN has gone to the board */
  int peer_done;     /* the peer closed its side; CLOSE is owed or sent */
  int close_sent;
  int board_done;    /* the board sent CLOSE: flush, close, free the number */
  uint16_t port;     /* the board's */
  uint32_t uncredited;
  uint8_t *out;      /* from the board, not yet taken by the peer */
  size_t out_n;
  uint16_t drained;
  int aborted, abort_sent;
  char peer[46];
} sconn;
typedef struct { int fd; uint16_t board, host; } slisten;
typedef struct { uint16_t board, host; } smap;

static sconn sc[256];
static slisten *sl;
static size_t sl_n;
static smap *maps;
static size_t map_n;
static const char *bind_addr = "127.0.0.1";
static const char *serve_until;
static uint8_t sm_head[4], sm_body[8];
static size_t sm_head_n, sm_body_n, sm_len;
static uint64_t relayed_in, relayed_out;
static unsigned served, refused_full;

static int serve_option(const char *name, const char *value) {
  if (!strcmp(name, "--bind")) { bind_addr = value; return 1; }
  if (!strcmp(name, "--until")) { serve_until = value; return 1; }
  if (!strcmp(name, "--map")) {
    unsigned b, h;
    if (sscanf(value, "%u:%u", &b, &h) != 2 || !b || b > 65535 || !h || h > 65535) die(2, "--map wants BOARDPORT:HOSTPORT");
    maps = realloc(maps, (map_n + 1) * sizeof *maps);
    if (!maps) die(1, "out of memory");
    maps[map_n++] = (smap){(uint16_t)b, (uint16_t)h};
    return 1;
  }
  return 0;
}

static void sock_listen(uint16_t board) {
  uint16_t host = board;
  for (size_t i = 0; i < map_n; i++) if (maps[i].board == board) host = maps[i].host;
  for (size_t i = 0; i < sl_n; i++) if (sl[i].board == board) return; /* announced again after a reconnect */
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(host)};
  if (inet_pton(AF_INET, bind_addr, &a.sin_addr) != 1) die(2, "--bind %s is not an IPv4 address", bind_addr);
  int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
  if (s < 0) die(1, "socket: %s", strerror(errno));
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 64)) die(1, "cannot serve the board's port %u on %s:%u: %s", board, bind_addr, host, strerror(errno));
  fcntl(s, F_SETFL, O_NONBLOCK);
  sl = realloc(sl, (sl_n + 1) * sizeof *sl);
  if (!sl) die(1, "out of memory");
  sl[sl_n++] = (slisten){s, board, host};
  fprintf(stderr, "qhost: the board's port %u is served on %s:%u\n", board, bind_addr, host);
}

static void sock_unlisten(uint16_t board) {
  for (size_t i = 0; i < sl_n; i++)
    if (sl[i].board == board) { close(sl[i].fd); sl[i] = sl[--sl_n]; return; }
}

static void sock_free(sconn *c) {
  if (c->fd >= 0) close(c->fd);
  free(c->out);
  *c = (sconn){.fd = -1};
}

/* the board's messages, reassembled from the channel's stream */
static void sock_bytes(const uint8_t *p, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (sm_head_n < 4) {
      sm_head[sm_head_n++] = p[i];
      if (sm_head_n < 4) continue;
      sm_len = sm_head[2] | (size_t)sm_head[3] << 8;
      sm_body_n = 0;
      if (sm_len) continue;
    } else if (sm_head[0] == QSOCK_DATA) {
      sconn *c = &sc[sm_head[1]];
      if (c->fd >= 0 && !c->board_done && !c->aborted) {
        if (!c->out) c->out = malloc(QSOCK_WINDOW);
        if (!c->out || c->out_n == QSOCK_WINDOW) {
          c->aborted = c->peer_done = 1;
          c->out_n = 0;
        } else c->out[c->out_n++] = p[i];
      }
      sm_body_n++;
    } else {
      if (sm_body_n < sizeof sm_body) sm_body[sm_body_n] = p[i];
      sm_body_n++;
    }
    if (sm_body_n != sm_len) continue;
    sconn *c = &sc[sm_head[1]];
    unsigned word = sm_body[0] | (unsigned)sm_body[1] << 8;
    if (sm_head[0] == QSOCK_LISTEN && sm_len == 2) sock_listen((uint16_t)word);
    else if (sm_head[0] == QSOCK_UNLISTEN && sm_len == 2) sock_unlisten((uint16_t)word);
    else if (sm_head[0] == QSOCK_CREDIT && sm_len == 2) { if (c->fd >= 0) c->uncredited = word > c->uncredited ? 0 : c->uncredited - word; }
    else if (sm_head[0] == QSOCK_CLOSE) { if (c->fd >= 0) c->board_done = 1; }
    else if (sm_head[0] != QSOCK_DATA) fprintf(stderr, "qhost: unknown socket message %u from the board\n", sm_head[0]);
    sm_head_n = 0;
  }
}

static int sock_send(uint8_t op, uint8_t id, const uint8_t *body, size_t n) {
  uint8_t frame[QLINK_PAYLOAD_MAX] = {op, id, (uint8_t)n, (uint8_t)(n >> 8)};
  if (n) memcpy(frame + 4, body, n);
  return qlink_send(&ql, QLINK_CH_SOCKETS, frame, 4 + n) == 0;
}

/* Return credit only after the TCP socket accepted the bytes. */
static void flush_socket(sconn *c) {
  if (!c->out_n) return;
  ssize_t written = write(c->fd, c->out, c->out_n);
  if (written > 0) {
    c->out_n -= (size_t)written;
    memmove(c->out, c->out + written, c->out_n);
    c->drained += (uint16_t)written;
    relayed_out += (uint64_t)written;
  } else if (written < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
    c->out_n = 0;
    c->aborted = c->peer_done = 1;
  }
}

static int serve(void) {
  for (int i = 0; i < 256; i++) sc[i].fd = -1;
  unsigned turn = 1;
  double told = now_s();
  /* The board has no noise source: its random device is seeded with 32
   * bytes of this machine's, once a session. */
  uint8_t seed[32];
  int rnd = open("/dev/urandom", O_RDONLY);
  if (rnd < 0 || read(rnd, seed, sizeof seed) != (ssize_t)sizeof seed) die(1, "cannot read /dev/urandom for the board's seed: %s", strerror(errno));
  close(rnd);
  while (!qlink_can_send(&ql)) pump(0.01);
  if (!sock_send(QSOCK_ENTROPY, 0, seed, sizeof seed)) die(1, "the board did not take its random seed");
  memset(seed, 0, sizeof seed);
  fprintf(stderr, "qhost: serving (Ctrl-C ends)\n");
  for (;;) {
    fd_set r, w;
    FD_ZERO(&r);
    FD_ZERO(&w);
    FD_SET(fd, &r);
    int top = fd, room = qlink_can_send(&ql);
    for (size_t i = 0; i < sl_n; i++) { FD_SET(sl[i].fd, &r); if (sl[i].fd > top) top = sl[i].fd; }
    for (int i = 1; i < 256; i++) {
      sconn *c = &sc[i];
      if (c->fd < 0) continue;
      /* a peer is read only when its bytes can go straight to the board */
      if (room && c->announced && !c->peer_done && !c->board_done && c->uncredited < QSOCK_WINDOW) FD_SET(c->fd, &r);
      if (c->out_n) FD_SET(c->fd, &w);
      if (c->fd > top) top = c->fd;
    }
    struct timeval tv = {0, 2000};
    int ready = select(top + 1, &r, &w, 0, &tv);
    if (ready < 0 && errno != EINTR) die(1, "select: %s", strerror(errno));
    if (ready < 0) { FD_ZERO(&r); FD_ZERO(&w); }
    if (FD_ISSET(fd, &r)) {
      uint8_t buf[4096];
      ssize_t k = read(fd, buf, sizeof buf);
      if (k > 0) qlink_input(&ql, buf, (size_t)k);
      else if (k == 0) { port_closed = 1; die(1, "the port closed"); }
    }
    qlink_poll(&ql);
    service();
    if (serve_until && seen && strstr(seen, serve_until)) return 0;
    for (size_t i = 0; i < sl_n; i++) {
      if (!FD_ISSET(sl[i].fd, &r)) continue;
      struct sockaddr_in a;
      socklen_t len = sizeof a;
      int s = accept(sl[i].fd, (struct sockaddr *)&a, &len), one = 1;
      if (s < 0) continue;
      int id = 0;
      for (int k = 1; k < 256 && !id; k++) if (sc[k].fd < 0) id = k;
      /* 255 connections is what a byte numbers: the 256th is turned away */
      if (!id) { close(s); refused_full++; continue; }
      fcntl(s, F_SETFL, O_NONBLOCK);
      setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
#ifdef SO_NOSIGPIPE
      setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
      sc[id] = (sconn){.fd = s, .port = sl[i].board};
      inet_ntop(AF_INET, &a.sin_addr, sc[id].peer, sizeof sc[id].peer);
      served++;
    }
    /* What each connection owes the board, in turn, while the link takes
     * frames: its OPEN, then bytes, then its CLOSE. */
    for (int n = 0; n < 255 && qlink_can_send(&ql); n++) {
      int id = (int)((turn + (unsigned)n - 1) % 255) + 1;
      sconn *c = &sc[id];
      if (c->fd < 0) continue;
      if (!c->announced) {
        uint8_t body[2 + sizeof c->peer] = {(uint8_t)c->port, (uint8_t)(c->port >> 8)};
        size_t pl = strlen(c->peer);
        memcpy(body + 2, c->peer, pl);
        c->announced = sock_send(QSOCK_OPEN, (uint8_t)id, body, 2 + pl);
      } else if (c->aborted && !c->abort_sent && !c->board_done) {
        c->abort_sent = sock_send(QSOCK_ABORT, (uint8_t)id, 0, 0);
      } else if (c->drained && !c->aborted && !c->board_done) {
        uint8_t bytes[2] = {(uint8_t)c->drained, (uint8_t)(c->drained >> 8)};
        if (sock_send(QSOCK_DRAIN, (uint8_t)id, bytes, 2)) c->drained = 0;
      } else if (!c->peer_done && !c->board_done && c->uncredited < QSOCK_WINDOW && FD_ISSET(c->fd, &r)) {
        uint8_t body[QLINK_PAYLOAD_MAX];
        size_t most = (size_t)ql.cfg.payload_max - 4, left = QSOCK_WINDOW - c->uncredited;
        ssize_t k = read(c->fd, body, most < left ? most : left);
        if (k > 0) { if (sock_send(QSOCK_DATA, (uint8_t)id, body, (size_t)k)) { c->uncredited += (uint32_t)k; relayed_in += (uint64_t)k; } }
        else if (k == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) c->peer_done = 1;
        FD_CLR(c->fd, &r);
        turn = (unsigned)id + 1;
      } else if (c->peer_done && !c->close_sent && !c->board_done) {
        c->close_sent = sock_send(QSOCK_CLOSE, (uint8_t)id, 0, 0);
      }
    }
    for (int i = 1; i < 256; i++) {
      sconn *c = &sc[i];
      if (c->fd < 0) continue;
      flush_socket(c);
      if (c->board_done && !c->out_n) sock_free(c);
    }
    if (now_s() - told > 10) {
      told = now_s();
      fprintf(stderr, "qhost: %u connections, %llu bytes to the board, %llu from it; link frames in %u out %u, resent %u, crc errors %u, repeats %u, overlong %u, refused %u%s\n", served,
              (unsigned long long)relayed_in, (unsigned long long)relayed_out, ql.stats.frames_in, ql.stats.frames_out, ql.stats.resent,
              ql.stats.crc_errors, ql.stats.dup_frames, ql.stats.overlong, ql.stats.refused,
              refused_full ? "; some peers were turned away with all 255 numbers in use" : "");
    }
  }
}

/* ---- p4load: a QOS kernel onto an ESP32-P4 (hal/esp32p4/loader.c) ----
 *
 * The port is opened once and kept: on the boards' USB bridges opening it
 * can reset the chip. esptool runs as a child on the same port while this
 * process holds it without reading. */

static volatile sig_atomic_t p4_stop;
static void p4_signal(int sig) { (void)sig; p4_stop = 1; }

/* CRC-32 as zlib computes it, the one the loader checks */
static uint32_t p4_crc(const uint8_t *p, size_t n) {
  uint32_t c = 0xffffffffu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1)));
  }
  return ~c;
}

static void p4_modem(unsigned long request, int lines) {
  if (ioctl(fd, request, &lines)) die(1, "modem lines: %s", strerror(errno));
}

/* EN is on RTS through the bridge's reset circuit: a pulse restarts the
 * chip, which then boots from flash. */
static void p4_reset(void) {
  if (fd < 0) return;
  p4_modem(TIOCMBIC, TIOCM_DTR);
  p4_modem(TIOCMBIS, TIOCM_RTS);
  sleep_ms(100);
  p4_modem(TIOCMBIC, TIOCM_RTS);
  sleep_ms(200);
}
static void p4_reset_at_exit(void) { p4_reset(); }

static uint8_t *p4_file(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) die(1, "open %s: %s", path, strerror(errno));
  if (fseek(f, 0, SEEK_END)) die(1, "%s: %s", path, strerror(errno));
  long size = ftell(f);
  rewind(f);
  if (size <= 0) die(1, "%s is empty", path);
  uint8_t *b = malloc((size_t)size);
  if (!b || fread(b, 1, (size_t)size, f) != (size_t)size) die(1, "read %s failed", path);
  fclose(f);
  *n = (size_t)size;
  return b;
}

/* Console lines until one holds a word of `until` or `seconds` pass.
 * Returns 1 + the word's place in `until`, 0 for the time, -1 when
 * interrupted. The loader's
 * per-block CRC lines (sent after a failed check) are compared with the
 * image here and only the blocks that differ are named. */
static int p4_lines(char **until, int until_n, double seconds, const uint8_t *image, size_t image_n, int forever) {
  static char line[4096];
  static size_t line_n;
  double end = now_s() + seconds;
  while (!p4_stop && (forever || now_s() < end)) {
    fd_set r;
    FD_ZERO(&r);
    FD_SET(fd, &r);
    struct timeval tv = {0, 100000};
    if (select(fd + 1, &r, 0, 0, &tv) <= 0) continue;
    uint8_t b[512];
    ssize_t k = read(fd, b, sizeof b);
    if (k < 0 && (errno == EAGAIN || errno == EINTR)) continue;
    if (k <= 0) die(1, "the port closed");
    for (ssize_t i = 0; i < k; i++) {
      if (b[i] != '\n') {
        /* a line longer than the buffer is shown in pieces */
        if (line_n == sizeof line - 1) { line[line_n] = 0; fputs(line, stdout); line_n = 0; }
        if (b[i] != '\r') line[line_n++] = (char)b[i];
        continue;
      }
      line[line_n] = 0;
      line_n = 0;
      unsigned block, crc;
      if (sscanf(line, "P4 LOADER block %u %x", &block, &crc) == 2) {
        size_t at = (size_t)block << 16;
        if (at >= image_n) printf("[p4load] the board names block %u, past the image\n", block);
        else if (p4_crc(image + at, image_n - at < 65536 ? image_n - at : 65536) != crc) printf("[p4load] block %u differs\n", block);
      } else if (line[0]) puts(line);
      fflush(stdout);
      for (int u = 0; u < until_n; u++) if (strstr(line, until[u])) return 1 + u;
    }
  }
  return p4_stop ? -1 : 0;
}

static int p4load(int argc, char **argv) {
  const char *usage = "usage: qhost p4load PORT LOADER.bin KERNEL.bin [--until TEXT]... [--seconds S] [--load-baud N] [--esptool CMD]";
  if (argc < 5) die(2, "%s", usage);
  const char *port = argv[2], *loader = argv[3], *esptool = "esptool.py";
  char **until = calloc((size_t)argc, sizeof *until);
  int until_n = 0;
  double seconds = 0;
  unsigned long load_baud = 921600;
  for (int i = 5; i < argc; i += 2) {
    if (i + 1 >= argc) die(2, "%s", usage);
    if (!strcmp(argv[i], "--until")) until[until_n++] = argv[i + 1];
    else if (!strcmp(argv[i], "--seconds")) { seconds = atof(argv[i + 1]); if (seconds <= 0) die(2, "--seconds must be above 0"); }
    else if (!strcmp(argv[i], "--load-baud")) { load_baud = strtoul(argv[i + 1], 0, 10); if (load_baud < 300) die(2, "--load-baud must be at least 300"); }
    else if (!strcmp(argv[i], "--esptool")) esptool = argv[i + 1];
    else die(2, "%s", usage);
  }
  size_t image_n, loader_n;
  uint8_t *image = p4_file(argv[4], &image_n);
  free(p4_file(loader, &loader_n)); /* a missing loader is reported before the board is touched */
  if (image_n > 0xffffffffu) die(1, "%s: the loader counts the image in 32 bits", argv[4]);

  is_serial = 1;
  fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK);
  if (fd < 0) die(1, "open %s: %s", port, strerror(errno));
  set_baud(115200);
  p4_modem(TIOCMBIC, TIOCM_DTR | TIOCM_RTS);
  atexit(p4_reset_at_exit);
  struct sigaction sa = {.sa_handler = p4_signal};
  sigaction(SIGINT, &sa, 0);
  sigaction(SIGTERM, &sa, 0);
  sigaction(SIGHUP, &sa, 0);

  /* first stage through the ROM downloader; esptool's words are shown only
   * when it fails */
  int out[2];
  if (pipe(out)) die(1, "pipe: %s", strerror(errno));
  pid_t child = fork();
  if (child < 0) die(1, "fork: %s", strerror(errno));
  if (!child) {
    dup2(out[1], 1);
    dup2(out[1], 2);
    close(out[0]);
    close(out[1]);
    close(fd);
    execlp(esptool, esptool, "--chip", "esp32p4", "--port", port, "--baud", "115200", "--before", "default_reset",
           "--after", "no_reset", "--no-stub", "load_ram", loader, (char *)0);
    fprintf(stderr, "%s: %s\n", esptool, strerror(errno));
    _exit(127);
  }
  close(out[1]);
  char *said = 0;
  size_t said_n = 0;
  for (;;) {
    char b[1024];
    ssize_t k = read(out[0], b, sizeof b);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) break;
    said = realloc(said, said_n + (size_t)k + 1);
    if (!said) die(1, "out of memory");
    memcpy(said + said_n, b, (size_t)k);
    said_n += (size_t)k;
  }
  close(out[0]);
  int status = 0;
  while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
  if (!WIFEXITED(status) || WEXITSTATUS(status)) {
    if (said) fwrite(said, 1, said_n, stderr);
    die(1, "%s could not put %s in the board's RAM", esptool, loader);
  }
  free(said);
  if (p4_stop) return 130;

  char *ready[] = {"P4 LOADER ready"}, *taking[] = {"P4 LOADER taking", "P4 LOADER FAIL"};
  if (p4_lines(ready, 1, 15, image, image_n, 0) != 1) die(1, "the loader did not start (no \"P4 LOADER ready\" in 15 s)");
  uint32_t crc = p4_crc(image, image_n), n = (uint32_t)image_n;
  uint8_t head[12] = {'Q', 'L', 'D', '1', (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24),
                      (uint8_t)crc, (uint8_t)(crc >> 8), (uint8_t)(crc >> 16), (uint8_t)(crc >> 24)};
  write_all(head, sizeof head);
  if (p4_lines(taking, 2, 5, image, image_n, 0) != 1) die(1, "the loader did not take the image's size (its reason, if it gave one, is above)");
  sleep_ms(50); /* the loader changes speed once its line has left */
  set_baud(load_baud);
  double t0 = now_s();
  write_all((const uint8_t *)"QGO!", 4);
  write_all(image, image_n);
  /* tcdrain returns when the driver has handed the bytes over; the USB
   * adapter still holds the last of them for a moment, and they must go
   * out at the load speed */
  sleep_ms(150);
  printf("[p4load] sent %zu bytes in %.1f s\n", image_n, now_s() - t0);
  fflush(stdout);
  set_baud(115200);
  tcflush(fd, TCIFLUSH);
  write_all((const uint8_t *)"G", 1);

  char *jump[] = {"P4 LOADER jump", "P4 LOADER FAIL"};
  if (p4_lines(jump, 2, 30, image, image_n, 0) != 1) die(1, "the loader did not start the kernel (its reason, if it gave one, is above)");
  int r = p4_lines(until, until_n, seconds, image, image_n, seconds == 0);
  if (r > 0) return 0;
  if (r == 0) { fprintf(stderr, "qhost: %g s passed%s\n", seconds, until_n ? " without the text" : ""); return until_n ? 3 : 0; }
  return until_n ? 130 : 0;
}
