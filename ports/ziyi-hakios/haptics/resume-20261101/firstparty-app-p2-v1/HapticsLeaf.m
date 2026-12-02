/* Manual, one UIKit feedback request per press. No direct motor write, API
 * interposition, autoplay, DSP startup, phone return or capability override. */
#import <UIKit/UIKit.h>
#import <CoreHaptics/CoreHaptics.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
#include <objc/message.h>
#include <sys/sysctl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include "leaf_gate.h"
#ifndef HAF_INSPECT_TOOL
#include "leaf_backend.h"
#endif
static int leaf_profile(void) {
 char args[2048]={0};size_t n=sizeof(args)-1;
 if(sysctlbyname("kern.bootargs",args,&n,NULL,0))return false;
 return leaf_profile_args(args);
}
static int dt_flag(CFStringRef key) {
 io_registry_entry_t e=IORegistryEntryFromPath(MACH_PORT_NULL,"IODeviceTree:/product/haptics");if(!e)return -1;
 CFTypeRef p=IORegistryEntryCreateCFProperty(e,key,NULL,0);IOObjectRelease(e);int v=-1;
 if(p){
  if(CFGetTypeID(p)==CFDataGetTypeID()&&CFDataGetLength(p)==4){const UInt8*b=CFDataGetBytePtr(p);v=(int)((uint32_t)b[0]|((uint32_t)b[1]<<8)|((uint32_t)b[2]<<16)|((uint32_t)b[3]<<24));}
  else if(CFGetTypeID(p)==CFBooleanGetTypeID())v=CFBooleanGetValue(p);
  else if(CFGetTypeID(p)==CFNumberGetTypeID())(void)CFNumberGetValue(p,kCFNumberIntType,&v);
  CFRelease(p);
 }return v;
}
static NSString *inspect(void) {
 id<CHHapticDeviceCapability> c=[CHHapticEngine capabilitiesForHardware];int first=-1;
 SEL s=NSSelectorFromString(@"supports1stPartyHaptics");if([(id)c respondsToSelector:s])first=((BOOL(*)(id,SEL))objc_msgSend)((id)c,s);
 int closed=dt_flag(CFSTR("closed-loop")),third=dt_flag(CFSTR("supports-3rd-party-haptics"));
 int profile=leaf_profile();bool visible=access("/dev/hakios-haptic",F_OK)==0;
 printf("HAF_LEAF INSPECT pid=%d tick=%llu profile=%d cdev_visible=%u closed_loop=%d third_party=%d raw_CH_support=%d raw_first_party=%d answers_unmodified=1 backend_status=NOT_CHECKED\n",getpid(),(unsigned long long)mach_absolute_time(),profile,visible,closed,third,c.supportsHaptics,first);fflush(stdout);
 return [NSString stringWithFormat:@"profile=%d  cdev可见=%d\nclosed-loop=%d  third-party=%d\n原始CH supports=%d  first-party=%d\n\n仅系统反馈→stock tap；不支持任意/连续波形。\nAPI调用不等于controller完成或实际震感。",profile,visible,closed,third,c.supportsHaptics,first];
}
#ifdef HAF_INSPECT_TOOL
int main(int argc,char**argv){@autoreleasepool{if(argc>1&&strcmp(argv[1],"--inspect")){puts("usage: haptics_leaf_inspect [--inspect]; read-only, no playback");return 64;}puts(inspect().UTF8String);return 0;}}
#else
@interface HapticView:UIViewController
@property(nonatomic,strong) UILabel *status;
@property(nonatomic,strong) UIButton *tap;
@property(nonatomic,strong) UIImpactFeedbackGenerator *feedback;
@property(nonatomic) unsigned request;
@end
@implementation HapticView
- (void)viewDidLoad {
 [super viewDidLoad];self.view.backgroundColor=UIColor.systemBackgroundColor;
 UILabel *title=[UILabel new];title.text=@"系统震动 · 单次测试";title.font=[UIFont boldSystemFontOfSize:25];
 self.status=[UILabel new];self.status.numberOfLines=0;self.status.font=[UIFont monospacedSystemFontOfSize:14 weight:UIFontWeightRegular];
 self.tap=[UIButton buttonWithType:UIButtonTypeSystem];[self.tap setTitle:@"手动请求一次 UIKit Light Feedback" forState:UIControlStateNormal];[self.tap addTarget:self action:@selector(tapOnce) forControlEvents:UIControlEventTouchUpInside];
 UIButton *refresh=[UIButton buttonWithType:UIButtonTypeSystem];[refresh setTitle:@"刷新真实能力（不播放）" forState:UIControlStateNormal];[refresh addTarget:self action:@selector(refresh) forControlEvents:UIControlEventTouchUpInside];
 UILabel *note=[UILabel new];note.numberOfLines=0;note.text=@"无自动震动、无自动返回。观察后由owner用原来的End入口结束。CoreHaptics第三方波形未启用。";
 UIStackView *stack=[[UIStackView alloc] initWithArrangedSubviews:@[title,self.status,self.tap,refresh,note]];stack.axis=UILayoutConstraintAxisVertical;stack.spacing=24;stack.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:stack];
 [NSLayoutConstraint activateConstraints:@[[stack.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor constant:22],[stack.trailingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.trailingAnchor constant:-22],[stack.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor constant:35]]];
 [self refresh];
}
- (void)refresh {self.status.text=inspect();}
- (void)tapOnce {
 if(!self.tap.enabled)return;
 if(UIApplication.sharedApplication.applicationState!=UIApplicationStateActive||!leaf_profile()||dt_flag(CFSTR("closed-loop"))!=1||dt_flag(CFSTR("supports-3rd-party-haptics"))!=0) {
  self.status.text=[inspect() stringByAppendingString:@"\n拒绝：当前不是已审的第一方haptic leaf。没有请求震动。"];
  puts("HAF_UIKIT REFUSED no playback; foreground/profile/leaf identity mismatch");return;
 }
 struct leaf_probe probe;int rc=leaf_check_backend(&probe);
 printf("HAF_UIKIT PREFLIGHT pid=%d tick=%llu rc=%d open_error=%d status_error=%d close_error=%d flags=0x%x cap=%u gain_cap=%u max_ms=%u queued=%u seq=%llu GO=%llu no_PCM_write=1\n",getpid(),(unsigned long long)mach_absolute_time(),rc,probe.open_error,probe.status_error,probe.close_error,probe.status.flags,probe.status.capabilities,probe.status.gain_cap,probe.status.max_ms,probe.status.queued,(unsigned long long)probe.status.last_seq,(unsigned long long)probe.status.go_attempts);fflush(stdout);
 if(rc){self.status.text=[inspect() stringByAppendingFormat:@"\n没有调用UIKit：cdev检查 rc=%d。EBUSY仅表示被占用/未确认，不是硬件失败。",rc];return;}
 self.tap.enabled=NO;self.request++;
 self.feedback=[[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];[self.feedback prepare];
 printf("HAF_UIKIT REQUEST pid=%d id=%u tick=%llu actual_API=UIImpactFeedbackGenerator.impactOccurred style=light count=1 direct_cdev_write=0\n",getpid(),self.request,(unsigned long long)mach_absolute_time());fflush(stdout);
 [self.feedback impactOccurred];
 printf("HAF_UIKIT RETURN pid=%d id=%u tick=%llu actual_API=UIImpactFeedbackGenerator.impactOccurred returned_void=1 route_complete=UNKNOWN felt=UNKNOWN\n",getpid(),self.request,(unsigned long long)mach_absolute_time());fflush(stdout);
 self.status.text=[inspect() stringByAppendingString:@"\n已向真实UIKit提交一次请求。是否送达motor请核对HAL/REQUEST日志；这里不报物理PASS。"];
 dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC),dispatch_get_main_queue(),^{self.feedback=nil;self.tap.enabled=YES;}); /* re-enable button only: NEVER another impact */
}
@end
@interface HapticApp:UIResponder<UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation HapticApp
- (BOOL)application:(UIApplication*)app didFinishLaunchingWithOptions:(NSDictionary*)options {
 (void)app;(void)options;setvbuf(stdout,NULL,_IONBF,0);self.window=[[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];self.window.rootViewController=[HapticView new];[self.window makeKeyAndVisible];return YES;
}
@end
int main(int argc,char**argv){@autoreleasepool{return UIApplicationMain(argc,argv,nil,NSStringFromClass(HapticApp.class));}}
#endif
