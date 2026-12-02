#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
void ziyi_selection_log(NSString *event, NSDictionary *fields);
NSDictionary *ziyi_selection_device(AVCaptureDevice *device);
int ziyi_selection_snapshot(NSString *reason);
BOOL ziyi_selection_app(void);
BOOL ziyi_physical_pair_without_virtuals(void);
extern _Thread_local BOOL ziyi_selection_internal;
