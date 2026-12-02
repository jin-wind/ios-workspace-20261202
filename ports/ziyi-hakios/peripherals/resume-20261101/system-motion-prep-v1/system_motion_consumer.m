/* Actual public SYSTEM endpoints, not a replacement heading/fusion engine.
 * HOST built only; no automatic launch, no reboot or device-control command. */
#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>
#import <UIKit/UIKit.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
@interface MotionSystemObserver:NSObject<CLLocationManagerDelegate>
@property(nonatomic,strong) CLLocationManager *manager;
@property(nonatomic,strong) NSDate *began;
@property(nonatomic) unsigned headings,invalid,stale,errors,orientations;
@end
@implementation MotionSystemObserver
- (void)locationManager:(CLLocationManager *)m didUpdateHeading:(CLHeading *)h {
 (void)m;
 if(!h||!h.timestamp){self.invalid++;return;}
 if([h.timestamp compare:self.began]==NSOrderedAscending){self.stale++;return;}
 if(!isfinite(h.magneticHeading)||h.magneticHeading<0||h.magneticHeading>=360||!isfinite(h.headingAccuracy)||h.headingAccuracy<0||
    !isfinite(h.x)||!isfinite(h.y)||!isfinite(h.z)){self.invalid++;return;}
 self.headings++;
 if(self.headings<=12)printf("SYSTEM HEADING real=%u date=%.6f magnetic=%.7f accuracy=%.7f true=%.7f xyz=%.7f/%.7f/%.7f unit=uT (actualCLHeading; not accuracy ground-truth)\n",
  self.headings,h.timestamp.timeIntervalSince1970,h.magneticHeading,h.headingAccuracy,h.trueHeading,h.x,h.y,h.z);
}
- (void)locationManager:(CLLocationManager *)m didFailWithError:(NSError *)e {
 (void)m;self.errors++;if(self.errors<=4)printf("SYSTEM LOCATION_ERROR code=%ld domain=%s\n",(long)e.code,e.domain.UTF8String);
}
- (void)locationManagerDidChangeAuthorization:(CLLocationManager *)m {
 printf("SYSTEM LOCATION_AUTH status=%d (not overridden)\n",m.authorizationStatus);
}
- (void)orientation:(NSNotification *)n {
 (void)n;UIDeviceOrientation o=UIDevice.currentDevice.orientation;
 if(o>=UIDeviceOrientationPortrait&&o<=UIDeviceOrientationFaceDown){self.orientations++;if(self.orientations<=12)printf("SYSTEM ORIENTATION actualUIDevice=%ld notifications=%u (not yet App rotation proof)\n",(long)o,self.orientations);}
}
@end
int main(int argc,char **argv){@autoreleasepool{
 if(argc!=2)return 64;char *end=NULL;long seconds=strtol(argv[1],&end,10);if(!end||*end||seconds<1||seconds>60)return 64;
 setvbuf(stdout,NULL,_IONBF,0);MotionSystemObserver *o=[MotionSystemObserver new];o.began=NSDate.date;
 o.manager=[CLLocationManager new];o.manager.delegate=o;o.manager.headingFilter=kCLHeadingFilterNone;
 printf("SYSTEM REQUEST headingAvailable=%d auth=%d; availability is not callback proof; no GPS/location request\n",CLLocationManager.headingAvailable,o.manager.authorizationStatus);
 [[NSNotificationCenter defaultCenter] addObserver:o selector:@selector(orientation:) name:UIDeviceOrientationDidChangeNotification object:nil];
 [UIDevice.currentDevice beginGeneratingDeviceOrientationNotifications];[o.manager startUpdatingHeading];
 [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
 [o.manager stopUpdatingHeading];[UIDevice.currentDevice endGeneratingDeviceOrientationNotifications];[[NSNotificationCenter defaultCenter] removeObserver:o];
 printf("SYSTEM SUMMARY heading=%u invalid=%u stale=%u errors=%u orientation=%u; consumer exits ONLY, never reboots phone\n",o.headings,o.invalid,o.stale,o.errors,o.orientations);
 return o.headings&&o.orientations&&!o.errors?0:2;
}}
