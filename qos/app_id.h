/* Intent: Shared C validation rule for QOS app IDs (`qos_app_id_invalid`),
 * enforcing one safe path component (1..64 chars of `[A-Za-z0-9_.-]`, no
 * leading `.`/`-`, no `..`) in both portable (`host.c`/`store.c`) and native
 * (`loader/process.c`). Mirrors `programs/mods/manifest.fpr` `validId`. */
#ifndef QOS_APP_ID_H
#define QOS_APP_ID_H

#define QOS_APP_ID_MAX 64u

/* NULL when the id is valid, else the reason */
static inline const char *qos_app_id_invalid(const unsigned char *id, unsigned long n) {
  if (!id || n == 0) return "app id: missing";
  if (n > QOS_APP_ID_MAX) return "app id: longer than 64 bytes";
  if (id[0] == '.' || id[0] == '-') return "app id: may not start with '.' or '-'";
  for (unsigned long i = 0; i < n; i++) {
    unsigned char c = id[i];
    int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
             c == '_' || c == '-' || c == '.';
    if (!ok) return "app id: may use only A-Z a-z 0-9 _ - .";
    if (c == '.' && i + 1 < n && id[i + 1] == '.') return "app id: may not contain \"..\"";
  }
  return 0;
}
#endif
