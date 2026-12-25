#import <UIKit/UIKit.h>

typedef enum { MGTextSelfTest, MGTextProbe, MGTextAbout, MGTextLog, MGTextStorageCheck, MGTextNetCheck } MGTextKind;

/* A page of text: one of the core's checks as it runs (its self-test, the device probe, the device's folders in an app's
   storage, the network), the log, or who makes Megler. */
@interface MGTextViewController : UIViewController
- (instancetype)initWithKind:(MGTextKind)kind;
@end
