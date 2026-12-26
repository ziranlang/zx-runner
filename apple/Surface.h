#import <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
#else
#import <GLKit/GLKit.h>
#endif
#include "../native/display.h"

NS_ASSUME_NONNULL_BEGIN
@interface ZXDocument : NSObject
- (instancetype)initWithRuntime:(struct ZxRuntime *)runtime image:(id)owner;
@end
#if TARGET_OS_OSX
@interface ZXSurface : NSOpenGLView
#else
@interface ZXSurface : GLKView <UIKeyInput>
#endif
@property(nonatomic, strong, nullable) ZXDocument *document;
@property(nonatomic, copy, nullable) void (^failure)(NSString *);
@end
ZXSurface *ZXMakeSurface(void);
NS_ASSUME_NONNULL_END
