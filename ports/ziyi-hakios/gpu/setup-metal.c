/* Mount the RAM tools' Metal plug-in overlay. No block-device/file writes. */
#include <sys/types.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *path = "/System/Library/Extensions";
    const char *source = "/redwood/gpu-extensions";
    struct stat st;
    if (stat(source, &st) || !S_ISDIR(st.st_mode)) {
        printf("ziyi-metal-setup: missing overlay errno=%d\n", errno);
        return 1;
    }
    if (stat(path, &st) && sysctlbyname("kern.apfs_synthetic", NULL, NULL,
                                      (void *)path, strlen(path))) {
        printf("ziyi-metal-setup: synthetic mountpoint errno=%d\n", errno);
        return 1;
    }
    if (mount("bindfs", path, MNT_RDONLY | MNT_UNION, (void *)source)) {
        printf("ziyi-metal-setup: bindfs errno=%d\n", errno);
        return 1;
    }
    printf("ziyi-metal-setup: RAM plug-in overlay mounted; storage unchanged\n");
    return 0;
}
