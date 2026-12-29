#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <string.h>

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000

static const CGFloat kCornerRadius = 14.0;
static const CGFloat kRimWidthMM = 3.0;
static const CGFloat kFadeWidthMM = 2.0;
static const CGFloat kRimOpacity = 0.86;
static const CGFloat kHighlightWidthPoints = 1.25;

static char kKeepGlassAppearanceActive;

static BOOL glassWindowHasActiveAppearance(id window, SEL selector) {
    if (objc_getAssociatedObject(window, &kKeepGlassAppearanceActive) != nil) {
        return YES;
    }
    struct objc_super parent = { .receiver = window, .super_class = NSWindow.class };
    return ((BOOL (*)(struct objc_super *, SEL))objc_msgSendSuper)(&parent, selector);
}

static void keepGlassWindowAppearanceActive(NSWindow *window) {
    Class windowClass = objc_lookUpClass("TaoWindow");
    if (windowClass == Nil || window.class != windowClass || class_getSuperclass(windowClass) != NSWindow.class) {
        return;
    }

    // AppKit's glass follows this private appearance query independently of keyboard focus.
    SEL selector = NSSelectorFromString(@"_hasActiveAppearance");
    Method method = class_getInstanceMethod(windowClass, selector);
    if (method == NULL || method_getNumberOfArguments(method) != 2) {
        return;
    }

    char returnType[8];
    method_getReturnType(method, returnType, sizeof(returnType));
    if (strcmp(returnType, @encode(BOOL)) != 0) {
        return;
    }

    IMP override = (IMP)glassWindowHasActiveAppearance;
    if (method_getImplementation(method) != override &&
        !class_addMethod(windowClass, selector, override, method_getTypeEncoding(method))) {
        return;
    }
    objc_setAssociatedObject(window, &kKeepGlassAppearanceActive, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static CGFloat pointsPerMillimeter(NSScreen *screen) {
    NSNumber *display = screen.deviceDescription[@"NSScreenNumber"];
    CGSize physicalSize = CGDisplayScreenSize(display.unsignedIntValue);
    NSSize logicalSize = screen.frame.size;
    if (physicalSize.width > 0.0 && physicalSize.height > 0.0 &&
        logicalSize.width > 0.0 && logicalSize.height > 0.0) {
        return MAX(logicalSize.width / physicalSize.width, logicalSize.height / physicalSize.height);
    }
    return 96.0 / 25.4;
}

static CGFloat smoothProgress(CGFloat progress) {
    CGFloat normalized = MAX(0.0, MIN(1.0, progress));
    return normalized * normalized * (3.0 - 2.0 * normalized);
}

static CGFloat frostProgress(CGFloat inset, CGFloat fadeEnd) {
    return smoothProgress(inset / fadeEnd);
}

static NSColor *rimTintColor(CGFloat inset, CGFloat rimWidth, CGFloat frostMix) {
    CGFloat blueMix = smoothProgress(inset / (rimWidth * 0.5));
    CGFloat coat = 0.22 * blueMix * (1.0 - frostMix);
    CGFloat highlight = 0.07 * (1.0 - smoothProgress(inset / kHighlightWidthPoints));
    CGFloat alpha = highlight + coat * (1.0 - highlight);
    if (alpha <= 0.0) {
        return NSColor.clearColor;
    }

    CGFloat white = highlight / alpha;
    CGFloat blue = 1.0 - white;
    return [NSColor colorWithSRGBRed:0.97 * white + 0.07 * blue
                              green:0.99 * white + 0.18 * blue
                               blue:1.0 * white + 0.29 * blue
                              alpha:alpha];
}

static NSImage *edgeImage(CGFloat fadeEnd, NSColor *(^colorAtInset)(CGFloat)) {
    CGFloat cap = fadeEnd + 1.0;
    CGFloat side = 2.0 * cap + 1.0;
    NSImage *image = [NSImage imageWithSize:NSMakeSize(side, side)
                                  flipped:NO
                           drawingHandler:^BOOL(NSRect rect) {
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext.compositingOperation = NSCompositingOperationCopy;
        for (CGFloat inset = 0.0; inset <= fadeEnd; inset += 0.5) {
            // Keep the inner contours rounded throughout the fade.
            CGFloat radius = kCornerRadius / (1.0 + inset / kCornerRadius);
            [colorAtInset(inset) setFill];
            [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(rect, inset, inset)
                                            xRadius:radius
                                            yRadius:radius] fill];
        }
        [NSGraphicsContext restoreGraphicsState];
        return YES;
    }];
    image.capInsets = NSEdgeInsetsMake(cap, cap, cap, cap);
    image.resizingMode = NSImageResizingModeStretch;
    return image;
}

static void setEdgeImage(CALayer *layer, NSImage *image, CGImageRef bitmap) {
    CGFloat side = image.size.width;
    CGFloat stretchOrigin = image.capInsets.left / side;
    // The middle slice stretches with the window. The edge samples keep their point sizes.
    layer.contents = (__bridge id)bitmap;
    layer.contentsScale = CGImageGetWidth(bitmap) / side;
    layer.contentsCenter = CGRectMake(stretchOrigin, stretchOrigin, 1.0 / side, 1.0 / side);
}

@interface SysMonGlassOverlay : NSView
@end

@implementation SysMonGlassOverlay

- (NSView *)hitTest:(NSPoint)point {
    return nil;
}

@end

API_AVAILABLE(macos(26.0))
@interface SysMonGlassRim : SysMonGlassOverlay
@property (nonatomic, strong) NSGlassEffectView *glass;
@property (nonatomic, strong) CALayer *rimMask;
@property (nonatomic, strong) CALayer *rimTint;
@property (nonatomic, weak) NSVisualEffectView *frost;
@property (nonatomic) CGFloat rimWidth;
@property (nonatomic) CGFloat fadeWidth;
- (void)updateMasks;
@end

@implementation SysMonGlassRim

- (void)viewWillMoveToWindow:(NSWindow *)window {
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    [center removeObserver:self name:NSWindowDidChangeScreenNotification object:self.window];
    [center removeObserver:self name:NSApplicationDidChangeScreenParametersNotification object:nil];
    [super viewWillMoveToWindow:window];
}

- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    if (self.window != nil) {
        NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
        [center addObserver:self selector:@selector(screenDidChange:)
                      name:NSWindowDidChangeScreenNotification object:self.window];
        [center addObserver:self selector:@selector(screenDidChange:)
                      name:NSApplicationDidChangeScreenParametersNotification object:nil];
    }
    [self updateMasks];
}

- (void)screenDidChange:(NSNotification *)notification {
    [self updateMasks];
}

- (void)updateMasks {
    CGFloat density = pointsPerMillimeter(self.window.screen ?: NSScreen.mainScreen);
    CGFloat rimWidth = ceil(kRimWidthMM * density);
    CGFloat fadeWidth = ceil(kFadeWidthMM * density);
    if (rimWidth == self.rimWidth && fadeWidth == self.fadeWidth) {
        return;
    }

    CGFloat fadeEnd = rimWidth + fadeWidth;
    CGFloat frostOpacity = self.frost.alphaValue;
    NSImage *glassMask = edgeImage(fadeEnd, ^NSColor *(CGFloat inset) {
        CGFloat frostMix = frostProgress(inset, fadeEnd);
        // Apply opacity in the mask so AppKit keeps the native lens active.
        CGFloat alpha = kRimOpacity * (1.0 - frostMix) / (1.0 - frostOpacity * frostMix);
        return [NSColor colorWithWhite:1.0 alpha:alpha];
    });
    CGImageRef bitmap = [glassMask CGImageForProposedRect:NULL context:nil hints:nil];
    if (bitmap == NULL) {
        return;
    }

    self.rimWidth = rimWidth;
    self.fadeWidth = fadeWidth;
    NSImage *tint = edgeImage(fadeEnd, ^NSColor *(CGFloat inset) {
        return rimTintColor(inset, rimWidth, frostProgress(inset, fadeEnd));
    });
    CGImageRef tintBitmap = [tint CGImageForProposedRect:NULL context:nil hints:nil];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    setEdgeImage(self.rimMask, glassMask, bitmap);
    if (tintBitmap != NULL) {
        setEdgeImage(self.rimTint, tint, tintBitmap);
    }
    self.frost.maskImage = edgeImage(fadeEnd, ^NSColor *(CGFloat inset) {
        return [NSColor colorWithWhite:1.0 alpha:frostProgress(inset, fadeEnd)];
    });
    [CATransaction commit];
}

- (void)layout {
    [super layout];
    NSRect bounds = self.bounds;

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    self.glass.frame = bounds;
    self.rimMask.frame = bounds;
    [CATransaction commit];
}

@end

#endif

void sysmon_add_glass_edge(NSView *view, NSVisualEffectView *frost) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSWorkspace *workspace = NSWorkspace.sharedWorkspace;
        if (workspace.accessibilityDisplayShouldReduceTransparency ||
            workspace.accessibilityDisplayShouldIncreaseContrast) {
            return;
        }

        CGFloat frostOpacity = frost.alphaValue;
        if (frostOpacity <= 0.0 || frostOpacity >= 1.0) {
            return;
        }
        SysMonGlassRim *edge = [[SysMonGlassRim alloc] initWithFrame:view.bounds];
        edge.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        NSGlassEffectView *glass = [[NSGlassEffectView alloc] initWithFrame:edge.bounds];
        glass.style = NSGlassEffectViewStyleClear;
        glass.cornerRadius = kCornerRadius;
        glass.clipsToBounds = YES;
        glass.alphaValue = 1.0;
        glass.wantsLayer = YES;
        if (glass.layer == nil) {
            return;
        }

        keepGlassWindowAppearanceActive(view.window);
        // The native window shadow includes a dark rim outside the glass.
        view.window.hasShadow = NO;

        edge.rimMask = [CALayer layer];
        glass.layer.mask = edge.rimMask;
        edge.glass = glass;
        edge.frost = frost;
        SysMonGlassOverlay *tint = [[SysMonGlassOverlay alloc] initWithFrame:view.bounds];
        tint.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        tint.wantsLayer = YES;
        edge.rimTint = tint.layer;
        [edge addSubview:glass];
        [view addSubview:tint positioned:NSWindowAbove relativeTo:frost];
        [view addSubview:edge positioned:NSWindowBelow relativeTo:frost];
        [edge updateMasks];
        [edge layout];
    }
#endif
}
