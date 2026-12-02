/* One-shot metadata-only diagnostic for iOS 16.5. No capture session, image,
 * authorization request, configuration lock, TCC mutation, or UI operation.
 * Every record is one JSON line following the stable ZIYI-DISCOVERY prefix.
 * PASS means AVFoundation enumeration only, NOT sensor frames or Dazz support.
 */
#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

enum { DISCOVERY_PASS = 0, DISCOVERY_FAIL = 2, DISCOVERY_EXCEPTION = 3, DISCOVERY_LOG_ERROR = 4 };

static void emit(NSString *event, NSDictionary *fields)
{
    NSMutableDictionary *record = [fields mutableCopy];
    record[@"event"] = event;
    record[@"schema"] = @1;
    NSData *json = [NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingSortedKeys error:NULL];
    if (json == nil) {
        fputs("ZIYI-DISCOVERY {\"event\":\"RESULT\",\"status\":\"FAIL\",\"reason\":\"log_serialization\",\"exitCode\":4}\n", stdout);
        fflush(stdout);
        exit(DISCOVERY_LOG_ERROR);
    }
    if (fputs("ZIYI-DISCOVERY ", stdout) == EOF ||
        fwrite(json.bytes, 1, json.length, stdout) != json.length ||
        fputc('\n', stdout) == EOF || fflush(stdout) != 0)
        exit(DISCOVERY_LOG_ERROR);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        @try {
            emit(@"BEGIN", @{@"pid": @(getpid()), @"uid": @(getuid()),
                @"scope": @"AVFoundation_enumeration_only", @"position": @1, @"mediaType": AVMediaTypeVideo,
                @"deviceTypes": @[AVCaptureDeviceTypeBuiltInWideAngleCamera, AVCaptureDeviceTypeBuiltInUltraWideCamera]});
            AVCaptureDeviceDiscoverySession *discovery = [AVCaptureDeviceDiscoverySession
                discoverySessionWithDeviceTypes:@[AVCaptureDeviceTypeBuiltInWideAngleCamera,
                                                   AVCaptureDeviceTypeBuiltInUltraWideCamera]
                mediaType:AVMediaTypeVideo position:AVCaptureDevicePositionBack];
            NSArray<AVCaptureDevice *> *devices = [discovery.devices copy] ?: @[];
            NSMutableArray<NSString *> *failures = [NSMutableArray array];
            NSMutableSet<NSString *> *ids = [NSMutableSet set];
            NSUInteger wide = 0, ultra = 0, physicalBack = 0;
            if (discovery == nil) [failures addObject:@"nil_discovery_session"];
            for (NSUInteger i = 0; i < devices.count; i++) {
                AVCaptureDevice *device = devices[i];
                NSString *uid = device.uniqueID ?: @"";
                NSString *type = device.deviceType ?: @"";
                AVCaptureDevicePosition position = device.position;
                BOOL virtualDevice = device.isVirtualDevice;
                NSArray<AVCaptureDeviceFormat *> *formats = [device.formats copy] ?: @[];
                AVCaptureDeviceFormat *active = device.activeFormat; /* getter only */
                emit(@"DEVICE", @{@"index": @(i), @"uniqueID": uid, @"deviceType": type,
                    @"position": @(position), @"isVirtualDevice": @(virtualDevice),
                    @"formats": @(formats.count), @"activeFormat": active.description ?: (id)[NSNull null]});
                for (NSUInteger j = 0; j < formats.count; j++) {
                    emit(@"FORMAT", @{@"deviceIndex": @(i), @"uniqueID": uid,
                        @"formatIndex": @(j), @"description": formats[j].description ?: @""});
                }
                BOOL isWide = [type isEqualToString:AVCaptureDeviceTypeBuiltInWideAngleCamera];
                BOOL isUltra = [type isEqualToString:AVCaptureDeviceTypeBuiltInUltraWideCamera];
                wide += isWide; ultra += isUltra;
                physicalBack += !virtualDevice && position == AVCaptureDevicePositionBack;
                if (!isWide && !isUltra) [failures addObject:@"unexpected_device_type"];
                if (virtualDevice) [failures addObject:@"virtual_device"];
                if (position != AVCaptureDevicePositionBack) [failures addObject:@"non_back_device"];
                if (uid.length == 0) [failures addObject:@"empty_unique_id"];
                if ([ids containsObject:uid]) [failures addObject:@"duplicate_unique_id"];
                [ids addObject:uid];
                if (formats.count == 0) [failures addObject:@"empty_formats"];
            }
            if (wide == 0) [failures addObject:@"missing_wide"];
            if (ultra == 0) [failures addObject:@"missing_ultrawide"];
            if (wide > 1) [failures addObject:@"multiple_wide"];
            if (ultra > 1) [failures addObject:@"multiple_ultrawide"];
            if (devices.count != 2) [failures addObject:@"not_exactly_two_devices"];
            int result = failures.count == 0 ? DISCOVERY_PASS : DISCOVERY_FAIL;
            emit(@"RESULT", @{@"status": result == 0 ? @"PASS" : @"FAIL", @"exitCode": @(result),
                @"total": @(devices.count), @"wide": @(wide), @"ultrawide": @(ultra),
                @"physicalBack": @(physicalBack), @"distinctIDs": @(ids.count), @"failures": failures,
                @"scope": @"AVFoundation_enumeration_only", @"captureStarted": @NO});
            return result;
        } @catch (NSException *exception) {
            @try {
                emit(@"RESULT", @{@"status": @"FAIL", @"exitCode": @(DISCOVERY_EXCEPTION),
                    @"reason": @"exception", @"exception": exception.name ?: @"unknown",
                    @"detail": exception.reason ?: @"", @"scope": @"AVFoundation_enumeration_only"});
            } @catch (...) {
                fputs("ZIYI-DISCOVERY {\"event\":\"RESULT\",\"status\":\"FAIL\",\"reason\":\"exception_logging\",\"exitCode\":3}\n", stdout);
                fflush(stdout);
            }
            return DISCOVERY_EXCEPTION;
        } @catch (...) {
            fputs("ZIYI-DISCOVERY {\"event\":\"RESULT\",\"status\":\"FAIL\",\"reason\":\"non_NSException\",\"exitCode\":3}\n", stdout);
            fflush(stdout);
            return DISCOVERY_EXCEPTION;
        }
    }
}
