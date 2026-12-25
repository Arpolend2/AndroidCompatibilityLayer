#import <UIKit/UIKit.h>

/* One APK: what it is, whether it can run here, and the button that runs it. */
@interface MGAppViewController : UITableViewController
- (instancetype)initWithApk:(NSString *)path report:(NSDictionary *)report icon:(UIImage *)icon;
- (void)play;
@end
