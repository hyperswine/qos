/* Host check of hal/os/ramfs.c: cc -DRAMFS_HOST -Ihal/os tests/ramfs.c hal/os/ramfs.c */
#include "ramfs.h"
#include <stdio.h>
#include <string.h>
static int failed;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)
static char listing[256];
static void each(void *ctx, const char *name, uint32_t len) { (void)ctx; strncat(listing, name, len); strcat(listing, ","); }
static const char *list(const char *path) { listing[0] = 0; int r = rf_list(path, each, 0); return r ? rf_error(r) : listing; }
static uint32_t now(void) { return 42; }
int main(void) {
  int kind; uint32_t size, mtime; char buf[64];
  rf_clock(now);
  CHECK(rf_stat("", &kind, &size, &mtime) == 0 && kind == RF_DIR);
  CHECK(rf_stat("/", &kind, &size, &mtime) == 0 && kind == RF_DIR);
  CHECK(rf_stat("data", &kind, &size, &mtime) == RF_ENOENT);
  CHECK(rf_open("data/a", "w") == RF_ENOENT);
  CHECK(rf_mkdir("data/x/y") == RF_ENOENT);
  CHECK(rf_mkdir("data") == 0 && rf_mkdir("./data/") == 0 && rf_mkdir("/data//x") == 0);
  CHECK(rf_open("data", "r") == RF_EISDIR && rf_open("data/a", "r") == RF_ENOENT && rf_open("data/a", "q") == RF_EINVAL);
  CHECK(rf_open("../etc", "r") == RF_EINVAL);
  int a = rf_open("data/a", "a");
  CHECK(a >= 0 && rf_write(a, "hello", 5) == 5 && rf_read(a, buf, 4) == RF_EBADF);
  CHECK(rf_seek(a, 0) == 0 && rf_write(a, " world", 6) == 6); /* append ignores the position */
  CHECK(rf_stat("data/a", &kind, &size, &mtime) == 0 && kind == RF_FILE && size == 11 && mtime == 42);
  int r = rf_open("/data/a", "r");
  CHECK(r >= 0 && r != a && rf_read(r, buf, 64) == 11 && !memcmp(buf, "hello world", 11) && rf_read(r, buf, 64) == 0);
  CHECK(rf_write(r, "x", 1) == RF_EBADF && rf_seek(r, 6) == 6 && rf_read(r, buf, 3) == 3 && !memcmp(buf, "wor", 3));
  CHECK(rf_open("data/a", "x") == RF_EEXIST);
  int x = rf_open("data/b", "x");
  CHECK(x >= 0 && rf_seek(x, 4) == 4 && rf_write(x, "Z", 1) == 1 && rf_close(x) == 0 && rf_close(x) == RF_EBADF);
  int b = rf_open("data/b", "rw");
  CHECK(b == x && rf_read(b, buf, 64) == 5 && !memcmp(buf, "\0\0\0\0Z", 5));
  CHECK(rf_seek(b, 0) == 0 && rf_write(b, "ab", 2) == 2 && rf_seek(b, 0) == 0 && rf_read(b, buf, 64) == 5 && !memcmp(buf, "ab\0\0Z", 5));
  CHECK(rf_close(b) == 0);
  CHECK(!strcmp(list("data"), "a,b,x,") && !strcmp(list(""), "data,") && !strcmp(list("data/a"), "Not a directory") && !strcmp(list("nope"), "No such file or directory"));
  CHECK(rf_remove("data") == RF_ENOTEMPTY && rf_remove("data/x") == 0 && rf_remove("data/x") == RF_ENOENT);
  /* rename replaces a file; the open reader keeps the bytes it opened */
  CHECK(rf_rename("data/b", "data/a") == 0 && !strcmp(list("data"), "a,"));
  CHECK(rf_seek(r, 0) == 0 && rf_read(r, buf, 64) == 11 && rf_close(r) == 0);
  CHECK(rf_write(a, "!", 1) == 1 && rf_close(a) == 0); /* the unlinked file, still writable */
  CHECK(rf_stat("data/a", &kind, &size, &mtime) == 0 && size == 5);
  CHECK(rf_rename("data/a", "none/a") == RF_ENOENT && rf_rename("data/zz", "data/a") == RF_ENOENT);
  /* a directory moves with everything under it */
  CHECK(rf_mkdir("data/sub") == 0 && rf_mkdir("data/sub/deep") == 0);
  int w = rf_open("data/sub/deep/f", "w");
  CHECK(w >= 0 && rf_write(w, "1", 1) == 1 && rf_close(w) == 0);
  CHECK(rf_rename("data", "data/sub/in") == RF_EINVAL && rf_rename("data/sub", "data/a") == RF_ENOTDIR);
  CHECK(rf_rename("data", "store") == 0 && !strcmp(list(""), "store,") && !strcmp(list("store"), "a,sub,") && !strcmp(list("store/sub/deep"), "f,"));
  CHECK(rf_stat("store/sub/deep/f", &kind, &size, &mtime) == 0 && size == 1 && rf_stat("data/a", &kind, &size, &mtime) == RF_ENOENT);
  /* "w" empties; a big file grows */
  w = rf_open("store/a", "w");
  static char big[70000];
  for (unsigned i = 0; i < sizeof big; i++) big[i] = (char)(i * 7);
  CHECK(w >= 0 && rf_stat("store/a", &kind, &size, &mtime) == 0 && size == 0);
  for (unsigned i = 0; i < sizeof big; i += 1000) CHECK(rf_write(w, big + i, 1000) == 1000);
  CHECK(rf_close(w) == 0);
  r = rf_open("store/a", "r");
  static char back[70000];
  CHECK(rf_read(r, back, sizeof back) == 70000 && !memcmp(big, back, sizeof big) && rf_close(r) == 0);
  /* sorted by byte value */
  CHECK(rf_mkdir("o") == 0);
  const char *names[] = {"o/b", "o/B", "o/ab", "o/a", "o/10", "o/9"};
  for (int i = 0; i < 6; i++) { int h = rf_open(names[i], "w"); CHECK(h >= 0 && rf_close(h) == 0); }
  CHECK(!strcmp(list("o"), "10,9,B,a,ab,b,"));
  puts(failed ? "ramfs: FAILED" : "ramfs: PASS");
  return failed;
}
