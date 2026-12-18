// Build with hal/unix/evdev_raw.c and hal/unix/hostlog.c.
#include "../hal/unix/evdev_raw.h"
#include <assert.h>

static void exercise(unsigned short first, unsigned short second) {
    int64_t kind, key, value;
    qos_evdev_reset_modifiers();
    assert(qos_evdev_decode_key(first, 1, &kind, &key, &value));
    assert(kind == 4 && key == 29 && value == 1);
    assert(!qos_evdev_decode_key(first, 2, &kind, &key, &value));
    assert(!qos_evdev_decode_key(second, 1, &kind, &key, &value));
    assert(!qos_evdev_decode_key(first, 0, &kind, &key, &value));
    assert(qos_evdev_decode_key(25, 1, &kind, &key, &value) && key == 4025);
    assert(qos_evdev_decode_key(second, 0, &kind, &key, &value));
    assert(kind == 4 && key == 29 && value == 0);
    assert(qos_evdev_decode_key(25, 1, &kind, &key, &value) && key == 25);
}

int main(void) {
    exercise(29, 97);
    exercise(97, 29);
    return 0;
}
