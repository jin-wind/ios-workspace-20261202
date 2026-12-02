/* Compile only for arm64 iOS; not a host or target test executable. */
#include <stddef.h>
#include "hakios.camera.h"
_Static_assert(sizeof(struct hakios_camera_frame) == 120, "frame ABI");
_Static_assert(_Alignof(struct hakios_camera_frame) == 8, "frame alignment");
_Static_assert(offsetof(struct hakios_camera_frame, sequence) == 40, "sequence ABI");
_Static_assert(offsetof(struct hakios_camera_frame, time) == 48, "clock ABI");
_Static_assert(offsetof(struct hakios_camera_frame, exposure_lines) == 56, "exposure ABI");
_Static_assert(offsetof(struct hakios_camera_frame, sensor) == 92, "sensor ABI");
_Static_assert(offsetof(struct hakios_camera_frame, focus) == 96, "focus ABI");
_Static_assert(sizeof(struct hakios_camera_command) == 24, "command ABI");
