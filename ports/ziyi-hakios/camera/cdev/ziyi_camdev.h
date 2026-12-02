/*
 * ziyi /dev/hakios-camera backend interface (bsd/dev/hakios.ziyi_camdev.c).
 *
 * The cdev keeps HakiOS's userspace ABI (sys/hakios.camera.h: RWFRAME1 header,
 * 120 bytes, then stride*height MIPI RAW10 bytes). A capture backend provides
 * the frames through these hooks; it never touches the uio / user memory.
 * Every hook is called from the cdev's serialized read path (one at a time,
 * no cdev lock held, may sleep), except register.
 */
#ifndef _ZIYI_CAMDEV_H_
#define _ZIYI_CAMDEV_H_

#include <stdint.h>
#include <stdbool.h>

/* A session's mode: constant from start() until stop(). */
struct ziyi_camdev_mode {
	uint32_t        width, height;          /* width % 4 == 0, height even */
	uint32_t        stride;                 /* >= width * 5 / 4 (IMX766 2048x1536: 2560) */
	uint32_t        bayer;                  /* HAKIOS code: 0 RGGB, 1 GRBG, 2 GBRG, 3 BGGR (IMX766: 3) */
	uint32_t        black;                  /* 10-bit black level (userland preview assumes 64) */
	uint32_t        line_ns;                /* > 0 */
	uint32_t        gain_unity, gain_max;   /* LINEAR: gain / gain_unity is the analog ratio */
	uint32_t        frame_lines_min, frame_lines_max, margin;
	uint32_t        focus;                  /* HAKIOS_CAMERA_NO_FOCUS without an actuator */
};

/* One completed frame. Its bytes must stay intact (no DMA into them) until put_frame(). */
struct ziyi_camdev_frame {
	const void      *data;                  /* kernel VA of stride * height RAW10 bytes */
	uint64_t        sequence;               /* > the `after' asked for; strictly increasing per session */
	uint64_t        time;                   /* mach_absolute_time() at frame completion (EOF/DONE) */
	uint32_t        exposure_lines, gain, frame_lines;      /* what was really in effect */
	bool            dma;                    /* written by a device: the cdev invalidates the lines before copying */
	void            *cookie;                /* the backend's own */
};

struct ziyi_camdev_backend {
	const char      *name;
	uint32_t        sensors;                /* bit n: HAKIOS sensor index n (1 back/wide, 2 front) */
	bool            synthetic;              /* true ONLY for the test pattern: frames are not from a sensor */
	/* power up and stream `sensor'; fill *mode. 0, or an errno (EIO latches the device broken). */
	int             (*start)(uint32_t sensor, struct ziyi_camdev_mode *mode);
	/*
	 * ziyi_camdev_get_frame: wait at most timeout_ms for a completed frame whose sequence > after.
	 * 0 with *frame filled; EAGAIN on timeout; EIO on a real hardware fault (latched).
	 */
	int             (*get_frame)(uint64_t after, uint32_t timeout_ms, struct ziyi_camdev_frame *frame);
	void            (*put_frame)(struct ziyi_camdev_frame *frame);  /* the bytes may be reused */
	/* later frames' exposure (lines, LINEAR gain, frame lines; 0 = shortest holding it). NULL: unsupported. */
	int             (*set_exposure)(uint32_t lines, uint32_t gain, uint32_t frame_lines);
	int             (*set_focus)(uint32_t position);                /* NULL: no actuator */
	/* stop streaming; DMA quiesced before it returns; buffers may then be freed */
	void            (*stop)(void);
};

/* The real capture backend registers itself (once). 0, or EBUSY. */
int ziyi_camdev_register(const struct ziyi_camdev_backend *backend);

/* Called from hakios_input_init()'s ziyi branch. Boot-args: ziyi_camdev=1 (real), ziyi_camdev_test=1 (synthetic). */
void hakios_ziyi_camdev_init(void);

#endif /* _ZIYI_CAMDEV_H_ */
