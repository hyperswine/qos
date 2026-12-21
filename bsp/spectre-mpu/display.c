// Mirror the actual ANSI console. A terminal cell is a scaled texture on a
// clipped GPU rectangle.
#include "board.h"
#include "font.h"
#define GPU ((volatile uint32_t *)MPU_RASTER)
#define VID ((volatile uint32_t *)MPU_SCANOUT)
#define DESC ((volatile uint32_t *)(MPU_SCAN_BASE + 0xa0000))
static uint8_t cells[24][80], dirty[80];
static unsigned row, col, esc, priv, a, b, second, active, live, selected;
static void text(const char *s) {
  while (*s) {
    while (!(UART_STATUS & 1)) {
    }
    UART_TX = *s++;
  }
}
static void hex8(unsigned n) {
  for (int j = 28; j >= 0; j -= 4) {
    while (!(UART_STATUS & 1)) {
    }
    UART_TX = "0123456789abcdef"[(n >> j) & 15];
  }
  text(" ");
}
static void atlas(void) {
  for (unsigned i = 0; i < 128; i++) {
    unsigned c = i < 96 ? i + 32 : i - 96 + 'A';
    unsigned base = (i / 16) * 1024 + (i % 4) * 8 + (i / 4 % 4) * 256;
    unsigned ink = (c == '|' || c == '-' || c == '+')   ? 41
                   : (c == '>' || c == '[' || c == ']') ? 47
                                                        : 7;
    for (unsigned y = 0; y < 8; y++)
      for (unsigned x = 0; x < 6; x++) {
        GPU[2] = base + y * 32 + x;
        GPU[3] = (x < 5 && ((font[c - 32][x] >> y) & 1)) ? ink : 0;
      }
  }
}
static int max(int a, int b) { return a > b ? a : b; }
static int min(int a, int b) { return a < b ? a : b; }
static void paint(int tile) {
  int ox = 128 * (tile % 8), oy = 60 * (tile / 8), n = 0;
  for (int j = max(0, (oy - 12) / 24); j < 24 && 12 + j * 24 < oy + 60; j++)
    for (int i = max(0, (ox - 32) / 12); i < 80 && 32 + i * 12 < ox + 128;
         i++) {
      int c = cells[j][i];
      if (c <= 32 || c >= 127)
        continue;
      int x = 32 + 12 * i - ox, y = 12 + 24 * j - oy;
      int l = max(0, x), t = max(0, y), r = min(x + 12, 128),
          d = min(y + 24, 60);
      if (l >= r || t >= d)
        continue;
      int k = c - 32;
      volatile uint32_t *p = DESC + 32 * n++;
      p[0] = (k / 16) | ((j == 0 || j == 23 ? 2 : 3) << 3);
      p[1] = l | (t << 8) | ((r - 1) << 16) | ((d - 1) << 24);
      for (int z = 2; z < 20; z++)
        p[z] = 0;
      p[11] = 256;
      p[14] = (k % 4) * 2048 + (l - x) * 128;
      p[15] = 128;
      p[17] = (k / 4 % 4) * 2048 + (t - y) * 85 + 8;
      p[19] = 85;
    }
  GPU[1] = (uint32_t)DESC;
  GPU[0] = n;
  while (GPU[0] & 1) {
  }
  while (VID[0] & 1) {
  }
  VID[1] = 8192 + oy * 8 + tile % 8;
  while (VID[0] & 1) {
  }
}
static void render(void) {
  if (!live)
    atlas();
  for (int i = 0; i < 80; i++)
    if (dirty[i]) {
      paint(i);
      dirty[i] = 0;
    }
  if (!live) {
    VID[0] = 3;
    live = 1;
  }
  static unsigned count;
  if (count++ < 3) {
    uint32_t f = VID[0] >> 16;
    while (((VID[0] >> 16) - f & 65535) < 3) {
    }
    text("\nMPU HDMI frame/hash/misses/status ");
    hex8(VID[0] >> 16);
    hex8(VID[1]);
    hex8(VID[2]);
    hex8(VID[0] & 31);
    text("\n");
  }
}
static void feed(unsigned c) {
  if (c == 27) {
    esc = 1;
    return;
  }
  if (esc == 1) {
    esc = c == '[' ? 2 : 0;
    a = b = second = priv = 0;
    return;
  }
  if (esc == 2) {
    if (c == '?') {
      priv = 1;
      return;
    }
    if (c == ';') {
      second = 1;
      return;
    }
    if (c >= '0' && c <= '9') {
      unsigned *p = second ? &b : &a;
      *p = *p * 10 + c - '0';
      return;
    }
    esc = 0;
    if (priv && a == 1049)
      active = c == 'h';
    if (c == 'H') {
      row = a ? a - 1 : 0;
      col = b ? b - 1 : 0;
    }
    if (c == 'J' && a == 2 && active) {
      for (int j = 0; j < 24; j++)
        for (int i = 0; i < 80; i++)
          cells[j][i] = 32;
      for (int i = 0; i < 80; i++)
        dirty[i] = 1;
      row = col = live = 0;
    }
    return;
  }
  if (!active || row >= 24 || col >= 80 || c < 32)
    return;
  if (cells[row][col] != c) {
    cells[row][col] = c;
    unsigned x = 32 + col * 12, y = 12 + row * 24;
    for (unsigned j = y / 60; j <= (y + 23) / 60; j++)
      for (unsigned i = x / 128; i <= (x + 11) / 128; i++)
        dirty[j * 8 + i] = 1;
  }
  col++;
}
void display_bytes(const uint8_t *p, unsigned n) {
  for (unsigned i = 0; i < n; i++)
    feed(p[i]);
  if (active && (live || (row == 23 && col == 80))) {
    for (int i = 0; i < 80; i++)
      if (dirty[i]) {
        render();
        break;
      }
  }
}
