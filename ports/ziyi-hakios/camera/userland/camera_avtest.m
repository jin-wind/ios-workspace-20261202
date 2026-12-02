/* Local, read-only AVFoundation discovery. Never requests permission or starts a session. */
#import <AVFoundation/AVFoundation.h>
#include <stdio.h>
#include <unistd.h>

static const char *authorization_name(AVAuthorizationStatus status)
{
	switch (status) {
	case AVAuthorizationStatusNotDetermined: return "not-determined";
	case AVAuthorizationStatusRestricted: return "restricted";
	case AVAuthorizationStatusDenied: return "denied";
	case AVAuthorizationStatusAuthorized: return "authorized";
	}
	return "unknown";
}

int main(void)
{
	@autoreleasepool {
		setvbuf(stdout, NULL, _IOLBF, 0);
		printf("ziyi-camera-avtest: BEGIN pid=%d uid=%u; discovery only, no permission request, no capture session\n",
		    getpid(), (unsigned)getuid());
		AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
		printf("ziyi-camera-avtest: video authorization=%ld (%s); helper identity ONLY, not Dazz's TCC status\n",
		    (long)status, authorization_name(status));
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
		NSArray<AVCaptureDevice *> *devices = [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo];
#pragma clang diagnostic pop
		printf("ziyi-camera-avtest: %lu video device(s)\n", (unsigned long)devices.count);
		for (AVCaptureDevice *device in devices) {
			printf("ziyi-camera-avtest: device name=%s uniqueID=%s type=%s position=%ld formats=%lu\n",
			    device.localizedName.UTF8String, device.uniqueID.UTF8String, device.deviceType.UTF8String,
			    (long)device.position, (unsigned long)device.formats.count);
			for (AVCaptureDeviceFormat *format in device.formats) {
				printf("ziyi-camera-avtest: format %s\n", format.description.UTF8String);
			}
			printf("ziyi-camera-avtest: active format %s\n", device.activeFormat.description.UTF8String ?: "(none)");
		}
		AVCaptureDevice *device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
		printf("ziyi-camera-avtest: default video device=%s\n", device.uniqueID.UTF8String ?: "(none)");
		printf("ziyi-camera-avtest: END; device discovery is not proof of sensor frames or Dazz preview\n");
		return devices.count ? 0 : 2;
	}
}
