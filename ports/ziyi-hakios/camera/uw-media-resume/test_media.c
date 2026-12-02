/* Host-only: real CF plist reader + real media gate/property functions; device
 * open/write/close are mocked. No capture session, native binary or phone API. */
#include <assert.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
static const char *fixture;
static int opened, writes, closed, fail_open, fail_sensor, fail_restore;
static unsigned selected, commands[4];
static int test_open(const char *, int, ...);
static ssize_t test_write(int, const void *, size_t);
static int test_close(int);
#define CAPTURE_PLIST fixture
#define open test_open
#define write test_write
#define close test_close
#include "camera_device.c"
#undef open
#undef write
#undef close

static int test_open(const char *path, int flags, ...) {
    assert(!strcmp(path, HAKIOS_CAMERA_DEVICE) && flags == O_RDWR);
    opened++; if (fail_open) { errno = ENOENT; return -1; } return 501;
}
static ssize_t test_write(int fd, const void *data, size_t n) {
    if (fd == 2) return (ssize_t)n; /* media diagnostic, not a device command */
    const struct hakios_camera_command *c = data;
    assert(fd == 501 && n == sizeof(*c) && c->command == HAKIOS_CAMERA_SENSOR && c->b == ~0u);
    assert(writes < 4); commands[writes++] = c->a;
    if ((fail_sensor && c->a != 1) || (fail_restore && c->a == 1)) { errno = ENODEV; return -1; }
    selected = c->a; return (ssize_t)n;
}
static int test_close(int fd) { assert(fd == 501); closed++; return 0; }
static void reset(void) {
    opened = writes = closed = fail_open = fail_sensor = fail_restore = 0;
    selected = 1; port_ultra_wide = CFSTR("PortTypeBackSuperWide");
}
static void *storage(CMBaseObjectRef o) { return (void *)o; }

int main(int argc, char **argv) {
    assert(argc == 5); /* real UW, real stock, wrong-type, virtual fixtures */
    for (int test = 0; test < 9; test++) {
        reset(); fixture = argv[1];
        if (test == 0) port_ultra_wide = NULL;
        if (test >= 1 && test <= 3) fixture = argv[test + 1];
        if (test == 4) fail_open = 1;
        if (test == 5 || test == 8) fail_sensor = 1;
        if (test == 6) fail_restore = 1;
        bool result = test == 8 ? front_sensor_present() : ultra_wide_present();
        assert(result == (test == 7));
        assert(opened == (test >= 4));
        assert(closed == (test >= 5));
        assert(writes == (test < 5 ? 0 : test == 5 || test == 8 ? 1 : 2));
        if (writes) assert(commands[0] == (test == 8 ? 2u : 3u));
        if (writes == 2) assert(commands[1] == 1);
        if (test != 6) assert(selected == 1); /* restore failure is hidden, not called success */
    }
    derived_storage = storage;
    for (int i = 0; i < 3; i += 2) {
        struct stream s = { .camera = &cameras[i], .port = i == 0 ? CFSTR("PortTypeBack") : port_ultra_wide };
        CFTypeRef value = NULL;
        assert(stream_copy_property((CMBaseObjectRef)&s, CFSTR("UniqueID"), NULL, &value) == 0);
        CFStringRef expected = CFStringCreateWithCString(NULL, cameras[i].unique_id, kCFStringEncodingUTF8);
        assert(CFEqual(value, expected)); CFRelease(value); CFRelease(expected);
        assert(stream_copy_property((CMBaseObjectRef)&s, CFSTR("PortType"), NULL, &value) == 0);
        assert(CFEqual(value, s.port)); CFRelease(value);
    }
    assert(cameras[0].sensor == 1 && cameras[2].sensor == 3);
    puts("PASS: 9 real gate/CF-plist host cases + distinct main/UW UniqueID/PortType; mocked device commands only");
}
