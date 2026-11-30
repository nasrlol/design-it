// NOTE: the iPadOS / iOS UIKit platform layer, compiled on its own as Objective-C++ with ARC by
// build_ios.sh. see platform_ios.h for the contract.

#import <UIKit/UIKit.h>
#import <QuartzCore/CAMetalLayer.h>
#include <dispatch/dispatch.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define PLATFORM_APPLE   1
#define PLATFORM_IOS     1
#define PLATFORM_LINUX   0
#define PLATFORM_WINDOWS 0
#ifndef DEBUG
#define DEBUG 0
#endif

// NOTE: base_core defines Nil (objc has its own) and internal; the objc headers are already in
#pragma push_macro("Nil")
#undef Nil
#include "base_core.h"
#undef Nil
#pragma pop_macro("Nil")

typedef char *cstring;

#include "platform.h"
#include "platform_keysyms.h"
#define PLATFORM_IOS_IMPLEMENTATION
#include "platform_ios.h"

internal u64 ios_now_ns(void)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (u64)now.tv_sec * 1000000000ull + (u64)now.tv_nsec;
}

internal void ios_button_update(PlatformButton *button, b32 down)
{
	if(button->ended_down != down) {
		button->ended_down = down;
		++button->half_transition_count;
	}
}

global_variable char            ios_pending_paths[PLATFORM_MAX_DROPS][PLATFORM_DROP_PATH_SIZE];
global_variable u32             ios_pending_count;
global_variable IOSWindowState *ios_state;
global_variable b32             ios_app_launched;

internal void ios_queue_path(const char *path)
{
	if(!path || !path[0]) return;
	if(ios_state) {
		PlatformInput *input = &ios_state->input;
		if(input->drop_count < PLATFORM_MAX_DROPS) {
			snprintf(input->drop_paths[input->drop_count++], PLATFORM_DROP_PATH_SIZE, "%s", path);
			input->changed = true;
		}
	} else if(ios_pending_count < PLATFORM_MAX_DROPS) {
		snprintf(ios_pending_paths[ios_pending_count++], PLATFORM_DROP_PATH_SIZE, "%s", path);
	}
}

internal u32 ios_mods(UIKeyModifierFlags flags)
{
	u32 mods = 0;
	if(flags & UIKeyModifierShift)                              mods |= PLATFORM_MOD_SHIFT;
	if(flags & (UIKeyModifierCommand | UIKeyModifierControl))   mods |= PLATFORM_MOD_CTRL;
	if(flags & UIKeyModifierAlternate)                          mods |= PLATFORM_MOD_ALT;
	return mods;
}

internal void ios_push_key(PlatformInput *input, u32 keysym, u32 mods, b32 repeat)
{
	if(keysym && input->key_count < PLATFORM_MAX_KEY_EVENTS) {
		PlatformKeyEvent *key = &input->keys[input->key_count++];
		key->keysym           = keysym;
		key->mods             = mods;
		key->repeat           = repeat;
		input->changed        = true;
	}
}

internal void ios_append_utf8(PlatformInput *input, NSString *text)
{
	const char *utf8 = [text UTF8String];
	if(!utf8) return;
	for(const u8 *at = (const u8 *)utf8; *at; ) {
		u32 length  = (*at < 0x80) ? 1 : ((*at >> 5) == 0x6) ? 2 : ((*at >> 4) == 0xE) ? 3 : 4;
		b32 control = (*at < 0x20 || *at == 0x7f);
		if(!control && input->text_size + length <= sizeof(input->text)) {
			MemCpy(input->text + input->text_size, at, length);
			input->text_size += length;
			input->changed    = true;
		}
		for(u32 index = 0; index < length && *at; ++index) ++at;
	}
}

// NOTE: HID usage codes (UIKey.keyCode) -> XKB keysyms for hardware keyboards (Magic Keyboard)
internal u32 ios_hid_keysym(UIKeyboardHIDUsage usage, b32 shift)
{
	switch(usage) {
		case UIKeyboardHIDUsageKeyboardReturnOrEnter: return XKB_KEY_Return;
		case UIKeyboardHIDUsageKeyboardKeypadEnter:   return XKB_KEY_KP_Enter;
		case UIKeyboardHIDUsageKeyboardEscape:        return XKB_KEY_Escape;
		case UIKeyboardHIDUsageKeyboardDeleteOrBackspace: return XKB_KEY_BackSpace;
		case UIKeyboardHIDUsageKeyboardDeleteForward: return XKB_KEY_Delete;
		case UIKeyboardHIDUsageKeyboardTab:           return shift ? XKB_KEY_ISO_Left_Tab : XKB_KEY_Tab;
		case UIKeyboardHIDUsageKeyboardSpacebar:      return XKB_KEY_space;
		case UIKeyboardHIDUsageKeyboardRightArrow:    return XKB_KEY_Right;
		case UIKeyboardHIDUsageKeyboardLeftArrow:     return XKB_KEY_Left;
		case UIKeyboardHIDUsageKeyboardDownArrow:     return XKB_KEY_Down;
		case UIKeyboardHIDUsageKeyboardUpArrow:       return XKB_KEY_Up;
		case UIKeyboardHIDUsageKeyboardHome:          return XKB_KEY_Home;
		case UIKeyboardHIDUsageKeyboardEnd:           return XKB_KEY_End;
		case UIKeyboardHIDUsageKeyboardPageUp:        return XKB_KEY_Page_Up;
		case UIKeyboardHIDUsageKeyboardPageDown:      return XKB_KEY_Page_Down;
		case UIKeyboardHIDUsageKeyboardInsert:        return XKB_KEY_Insert;
		case UIKeyboardHIDUsageKeyboardF1:            return XKB_KEY_F1;
		case UIKeyboardHIDUsageKeyboardF2:            return XKB_KEY_F2;
		case UIKeyboardHIDUsageKeyboardF3:            return XKB_KEY_F3;
		case UIKeyboardHIDUsageKeyboardF4:            return XKB_KEY_F4;
		case UIKeyboardHIDUsageKeyboardF5:            return XKB_KEY_F5;
		case UIKeyboardHIDUsageKeyboardF6:            return XKB_KEY_F6;
		case UIKeyboardHIDUsageKeyboardF7:            return XKB_KEY_F7;
		case UIKeyboardHIDUsageKeyboardF8:            return XKB_KEY_F8;
		case UIKeyboardHIDUsageKeyboardF9:            return XKB_KEY_F9;
		case UIKeyboardHIDUsageKeyboardF10:           return XKB_KEY_F10;
		case UIKeyboardHIDUsageKeyboardF11:           return XKB_KEY_F11;
		case UIKeyboardHIDUsageKeyboardF12:           return XKB_KEY_F12;
		case UIKeyboardHIDUsageKeyboardLeftShift:     return XKB_KEY_Shift_L;
		case UIKeyboardHIDUsageKeyboardRightShift:    return XKB_KEY_Shift_R;
		case UIKeyboardHIDUsageKeyboardLeftControl:   return XKB_KEY_Control_L;
		case UIKeyboardHIDUsageKeyboardRightControl:  return XKB_KEY_Control_R;
		case UIKeyboardHIDUsageKeyboardLeftAlt:       return XKB_KEY_Alt_L;
		case UIKeyboardHIDUsageKeyboardRightAlt:      return XKB_KEY_Alt_R;
		case UIKeyboardHIDUsageKeyboardLeftGUI:       return XKB_KEY_Super_L;
		case UIKeyboardHIDUsageKeyboardRightGUI:      return XKB_KEY_Super_R;
		default: break;
	}
	return 0;
}

//- DesignIOSView: CAMetalLayer + Apple Pencil + Touch Gestures + On-Screen Keyboard (UIKeyInput)

@interface DesignIOSView : UIView <UIKeyInput, UIPencilInteractionDelegate, UIDropInteractionDelegate, UIGestureRecognizerDelegate>
@property(nonatomic, assign) b32      wantsKeyboard;
@property(nonatomic, strong) UITouch *activeTouch;
@property(nonatomic, assign) b32      activeIsPencil;
@property(nonatomic, assign) CGFloat  lastPinchScale;
@property(nonatomic, assign) CGPoint  lastPanTranslation;
@end

@implementation DesignIOSView

+ (Class)layerClass { return [CAMetalLayer class]; }

- (instancetype)initWithFrame:(CGRect)frame
{
	self = [super initWithFrame:frame];
	if(self) {
		self.multipleTouchEnabled = YES;
		self.exclusiveTouch       = YES;
		self.backgroundColor      = [UIColor colorWithRed:0.043 green:0.043 blue:0.043 alpha:1.0];

		// 1. Pinch to zoom (2 fingers)
		UIPinchGestureRecognizer *pinch = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(handlePinch:)];
		pinch.delegate = self;
		[self addGestureRecognizer:pinch];

		// 2. Two-finger pan to scroll/pan canvas (or trackpad scroll)
		UIPanGestureRecognizer *twoPan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(handleTwoFingerPan:)];
		twoPan.minimumNumberOfTouches  = 2;
		twoPan.maximumNumberOfTouches  = 2;
		if(@available(iOS 13.4, *)) {
			twoPan.allowedScrollTypesMask = UIScrollTypeMaskAll;
		}
		twoPan.delegate = self;
		[self addGestureRecognizer:twoPan];

		// 3. Long-press (1 finger) -> Right-Click context menu (mouse[1])
		UILongPressGestureRecognizer *longPress = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(handleLongPress:)];
		longPress.minimumPressDuration = 0.42;
		longPress.numberOfTouchesRequired = 1;
		if(@available(iOS 13.4, *)) {
			// Only long-press with finger triggers right-click; Apple Pencil hold is used for shape snap!
			longPress.allowedTouchTypes = @[ @(UITouchTypeDirect) ];
		}
		[self addGestureRecognizer:longPress];

		// 4. Two-finger tap -> Undo ('u')
		UITapGestureRecognizer *twoTap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(handleTwoFingerTap:)];
		twoTap.numberOfTouchesRequired = 2;
		twoTap.numberOfTapsRequired    = 1;
		[self addGestureRecognizer:twoTap];

		// 5. Three-finger tap -> Redo (Ctrl+R)
		UITapGestureRecognizer *threeTap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(handleThreeFingerTap:)];
		threeTap.numberOfTouchesRequired = 3;
		threeTap.numberOfTapsRequired    = 1;
		[self addGestureRecognizer:threeTap];

		// 6. Hover (Apple Pencil hover on M2/M4 iPad + Magic Keyboard trackpad cursor)
		if(@available(iOS 13.0, *)) {
			UIHoverGestureRecognizer *hover = [[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(handleHover:)];
			[self addGestureRecognizer:hover];
		}

		// 7. Apple Pencil 2 / Pro double-tap on barrel
		if(@available(iOS 12.1, *)) {
			UIPencilInteraction *pencil = [[UIPencilInteraction alloc] init];
			pencil.delegate = self;
			[self addInteraction:pencil];
		}

		// 8. Files.app / Split View drag and drop
		UIDropInteraction *drop = [[UIDropInteraction alloc] initWithDelegate:self];
		[self addInteraction:drop];
	}
	return self;
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer
{
	// Allow two-finger pan and pinch to work together seamlessly
	if(([gestureRecognizer isKindOfClass:[UIPinchGestureRecognizer class]] && [otherGestureRecognizer isKindOfClass:[UIPanGestureRecognizer class]]) ||
	   ([gestureRecognizer isKindOfClass:[UIPanGestureRecognizer class]] && [otherGestureRecognizer isKindOfClass:[UIPinchGestureRecognizer class]])) {
		return YES;
	}
	return NO;
}

//- Apple Pencil & single-finger direct touches

- (void)recordTouch:(UITouch *)touch event:(UIEvent *)event down:(b32)down
{
	if(!ios_state) return;
	PlatformInput *input = &ios_state->input;
	CGPoint        pt    = [touch locationInView:self];

	input->mouse_x         = (f32)pt.x;
	input->mouse_y         = (f32)pt.y;
	input->mouse_in_window = true;
	input->changed         = true;

	if(touch.type == UITouchTypePencil) {
		input->pointer_kind = PLATFORM_POINTER_PENCIL;
		input->pen_pressure = (touch.maximumPossibleForce > 0) ? (f32)(touch.force / touch.maximumPossibleForce) : (down ? 0.5f : 0.0f);
		input->pen_altitude = (f32)touch.altitudeAngle;
		input->pen_azimuth  = (f32)[touch azimuthAngleInView:self];

		// Collect 240Hz coalesced touches for ultra-smooth strokes
		if(down && event) {
			NSArray<UITouch *> *coalesced = [event coalescedTouchesForTouch:touch];
			for(UITouch *ct in coalesced) {
				if(input->pen_point_count >= PLATFORM_MAX_PEN_POINTS) break;
				CGPoint cpt = [ct locationInView:self];
				PlatformPenPoint *pp = &input->pen_points[input->pen_point_count++];
				pp->x        = (f32)cpt.x;
				pp->y        = (f32)cpt.y;
				pp->pressure = (ct.maximumPossibleForce > 0) ? (f32)(ct.force / ct.maximumPossibleForce) : input->pen_pressure;
			}
		}
	} else {
		input->pointer_kind = PLATFORM_POINTER_TOUCH;
		input->pen_pressure = 0.0f;
	}

	ios_button_update(&input->mouse[0], down);
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	// NOTE: Apple Pencil always preempts finger touch (palm rejection)
	UITouch *pencilTouch = nil;
	for(UITouch *t in touches) {
		if(t.type == UITouchTypePencil) { pencilTouch = t; break; }
	}
	if(pencilTouch) {
		self.activeTouch    = pencilTouch;
		self.activeIsPencil = true;
		[self recordTouch:pencilTouch event:event down:true];
		return;
	}

	// Single-finger touch if no Pencil is active and not a multi-touch gesture
	if(!self.activeTouch && event.allTouches.count == 1) {
		UITouch *t          = [touches anyObject];
		self.activeTouch    = t;
		self.activeIsPencil = false;
		[self recordTouch:t event:event down:true];
	} else if(self.activeTouch && !self.activeIsPencil && event.allTouches.count > 1) {
		// Second finger came down for pinch/pan: cancel the 1-finger press
		if(ios_state) ios_button_update(&ios_state->input.mouse[0], false);
		self.activeTouch = nil;
	}
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	if(self.activeTouch && [touches containsObject:self.activeTouch]) {
		[self recordTouch:self.activeTouch event:event down:true];
	}
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	if(self.activeTouch && [touches containsObject:self.activeTouch]) {
		[self recordTouch:self.activeTouch event:event down:false];
		self.activeTouch    = nil;
		self.activeIsPencil = false;
	}
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	if(self.activeTouch && [touches containsObject:self.activeTouch]) {
		if(ios_state) {
			ios_button_update(&ios_state->input.mouse[0], false);
			ios_state->input.changed = true;
		}
		self.activeTouch    = nil;
		self.activeIsPencil = false;
	}
}

//- Gestures

- (void)handlePinch:(UIPinchGestureRecognizer *)gesture
{
	if(!ios_state) return;
	if(gesture.state == UIGestureRecognizerStateBegan) {
		self.lastPinchScale = 1.0;
		if(self.activeTouch && !self.activeIsPencil) {
			ios_button_update(&ios_state->input.mouse[0], false);
			self.activeTouch = nil;
		}
	} else if(gesture.state == UIGestureRecognizerStateChanged) {
		CGPoint pt = [gesture locationInView:self];
		ios_state->input.mouse_x = (f32)pt.x;
		ios_state->input.mouse_y = (f32)pt.y;
		if(self.lastPinchScale > 0.001 && gesture.scale > 0.001) {
			ios_state->input.pinch  += logf((f32)(gesture.scale / self.lastPinchScale));
			ios_state->input.changed = true;
		}
		self.lastPinchScale = gesture.scale;
	}
}

- (void)handleTwoFingerPan:(UIPanGestureRecognizer *)gesture
{
	if(!ios_state) return;
	if(gesture.state == UIGestureRecognizerStateBegan) {
		self.lastPanTranslation = CGPointZero;
		if(self.activeTouch && !self.activeIsPencil) {
			ios_button_update(&ios_state->input.mouse[0], false);
			self.activeTouch = nil;
		}
	} else if(gesture.state == UIGestureRecognizerStateChanged) {
		CGPoint trans = [gesture translationInView:self];
		CGPoint pt    = [gesture locationInView:self];
		ios_state->input.mouse_x   = (f32)pt.x;
		ios_state->input.mouse_y   = (f32)pt.y;
		// 48 screen pixels per wheel notch in app_canvas.cpp
		ios_state->input.scroll_x -= (f32)(trans.x - self.lastPanTranslation.x) / 48.0f;
		ios_state->input.scroll_y -= (f32)(trans.y - self.lastPanTranslation.y) / 48.0f;
		ios_state->input.changed   = true;
		self.lastPanTranslation    = trans;
	}
}

- (void)handleLongPress:(UILongPressGestureRecognizer *)gesture
{
	if(!ios_state) return;
	if(gesture.state == UIGestureRecognizerStateBegan) {
		if(self.activeTouch && !self.activeIsPencil) {
			ios_button_update(&ios_state->input.mouse[0], false);
			self.activeTouch = nil;
		}
		CGPoint pt = [gesture locationInView:self];
		ios_state->input.mouse_x = (f32)pt.x;
		ios_state->input.mouse_y = (f32)pt.y;
		// Click and release mouse[1] so context menus open immediately
		ios_button_update(&ios_state->input.mouse[1], true);
		ios_button_update(&ios_state->input.mouse[1], false);
		ios_state->input.changed = true;
	}
}

- (void)handleTwoFingerTap:(UITapGestureRecognizer *)gesture
{
	if(!ios_state || gesture.state != UIGestureRecognizerStateEnded) return;
	ios_push_key(&ios_state->input, 'u', 0, false);
}

- (void)handleThreeFingerTap:(UITapGestureRecognizer *)gesture
{
	if(!ios_state || gesture.state != UIGestureRecognizerStateEnded) return;
	ios_push_key(&ios_state->input, 'r', PLATFORM_MOD_CTRL, false);
}

- (void)handleHover:(UIHoverGestureRecognizer *)gesture API_AVAILABLE(ios(13.0))
{
	if(!ios_state) return;
	if(gesture.state == UIGestureRecognizerStateBegan || gesture.state == UIGestureRecognizerStateChanged) {
		CGPoint pt = [gesture locationInView:self];
		ios_state->input.mouse_x         = (f32)pt.x;
		ios_state->input.mouse_y         = (f32)pt.y;
		ios_state->input.mouse_in_window = true;
		ios_state->input.changed         = true;
	} else if(gesture.state == UIGestureRecognizerStateEnded) {
		ios_state->input.mouse_in_window = false;
		ios_state->input.changed         = true;
	}
}

- (void)pencilInteractionDidTap:(UIPencilInteraction *)interaction API_AVAILABLE(ios(12.1))
{
	if(!ios_state) return;
	ios_state->input.pen_barrel_tap = true;
	ios_state->input.changed        = true;
}

//- Drag and Drop from iPadOS Files.app

- (BOOL)dropInteraction:(UIDropInteraction *)interaction canHandleSession:(id<UIDropSession>)session
{
	return [session canLoadObjectsOfClass:[NSURL class]];
}

- (UIDropProposal *)dropInteraction:(UIDropInteraction *)interaction sessionDidUpdate:(id<UIDropSession>)session
{
	return [[UIDropProposal alloc] initWithDropOperation:UIDropOperationCopy];
}

- (void)dropInteraction:(UIDropInteraction *)interaction performDrop:(id<UIDropSession>)session
{
	if(!ios_state) return;
	CGPoint pt = [session locationInView:self];
	ios_state->input.drop_x = (f32)pt.x;
	ios_state->input.drop_y = (f32)pt.y;
	for(UIDragItem *item in session.items) {
		[item.itemProvider loadFileRepresentationForTypeIdentifier:@"public.item" completionHandler:^(NSURL *url, NSError *error) {
			if(!url) return;
			// Copy into temporary inbox so path stays readable after the completion block returns
			NSString *dst = [NSTemporaryDirectory() stringByAppendingPathComponent:url.lastPathComponent];
			[[NSFileManager defaultManager] removeItemAtPath:dst error:nil];
			if([[NSFileManager defaultManager] copyItemAtURL:url toURL:[NSURL fileURLWithPath:dst] error:nil]) {
				dispatch_async(dispatch_get_main_queue(), ^{
					ios_queue_path(dst.UTF8String);
				});
			}
		}];
	}
}

//- On-screen keyboard & Hardware keyboard (UIKeyInput / UIResponder)

- (BOOL)canBecomeFirstResponder { return YES; }

- (BOOL)hasText { return YES; }

- (void)insertText:(NSString *)text
{
	if(!ios_state) return;
	if([text isEqualToString:@"\n"]) {
		ios_push_key(&ios_state->input, XKB_KEY_Return, 0, false);
	} else {
		ios_append_utf8(&ios_state->input, text);
	}
}

- (void)deleteBackward
{
	if(!ios_state) return;
	ios_push_key(&ios_state->input, XKB_KEY_BackSpace, 0, false);
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
	if(!ios_state) { [super pressesBegan:presses withEvent:event]; return; }
	PlatformInput *input   = &ios_state->input;
	b32            handled = false;
	if(@available(iOS 13.4, *)) {
		for(UIPress *press in presses) {
			UIKey *key = press.key;
			if(!key) continue;
			u32 mods    = ios_mods(key.modifierFlags);
			input->mods = mods;
			u32 sym     = ios_hid_keysym(key.keyCode, (mods & PLATFORM_MOD_SHIFT) != 0);
			if(!sym && key.charactersIgnoringModifiers.length > 0) {
				u32 cp = [key.charactersIgnoringModifiers characterAtIndex:0];
				if(cp >= 0x20 && cp != 0x7f) sym = (cp < 0x100) ? cp : (0x01000000u | cp);
			}
			if(sym) {
				ios_push_key(input, sym, mods, false);
				handled = true;
			}
			if(!(key.modifierFlags & (UIKeyModifierCommand | UIKeyModifierControl)) && key.characters.length > 0 && sym != XKB_KEY_Return && sym != XKB_KEY_Escape && sym != XKB_KEY_Tab) {
				ios_append_utf8(input, key.characters);
				handled = true;
			}
		}
	}
	if(!handled) [super pressesBegan:presses withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
	if(ios_state) {
		if(@available(iOS 13.4, *)) {
			for(UIPress *press in presses) {
				if(press.key) ios_state->input.mods = ios_mods(press.key.modifierFlags);
			}
		}
		ios_state->input.changed = true;
	}
	[super pressesEnded:presses withEvent:event];
}

@end

//- View Controller & App Delegate

@interface DesignIOSViewController : UIViewController
@property(nonatomic, strong) DesignIOSView *designView;
@end

global_variable UIWindow                *ios_window;
global_variable DesignIOSView           *ios_view;
global_variable DesignIOSViewController *ios_vc;

internal void ios_update_size(DesignIOSView *view)
{
	if(!ios_state || !view) return;
	CGRect  bounds = view.bounds;
	CGFloat native = [UIScreen mainScreen].nativeScale;
	u32     scale  = (u32)(native >= 1.0 ? (native + 0.5) : 2);
	if(scale == 0) scale = 2;
	u32 width  = (u32)Max(bounds.size.width, 1.0);
	u32 height = (u32)Max(bounds.size.height, 1.0);
	view.contentScaleFactor   = (CGFloat)scale;
	CAMetalLayer *layer       = (CAMetalLayer *)view.layer;
	layer.contentsScale       = (CGFloat)scale;
	layer.drawableSize        = CGSizeMake((CGFloat)(width * scale), (CGFloat)(height * scale));
	if(width != ios_state->width || height != ios_state->height || scale != ios_state->scale) {
		ios_state->width   = width;
		ios_state->height  = height;
		ios_state->scale   = scale;
		ios_state->resized = true;
	}
	ios_state->input.changed = true;
}

@implementation DesignIOSViewController

- (void)loadView
{
	CGRect frame    = [UIScreen mainScreen].bounds;
	self.designView = [[DesignIOSView alloc] initWithFrame:frame];
	self.view       = self.designView;
}

- (void)viewDidLayoutSubviews
{
	[super viewDidLayoutSubviews];
	ios_update_size(self.designView);
	if(ios_state && ios_state->refresh) ios_state->refresh(ios_state->refresh_user);
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }

@end

@interface DesignIOSAppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow *window;
@end

@implementation DesignIOSAppDelegate

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions
{
	CGRect screenBounds = [UIScreen mainScreen].bounds;
	ios_window          = [[UIWindow alloc] initWithFrame:screenBounds];
	ios_vc              = [[DesignIOSViewController alloc] init];
	ios_window.rootViewController = ios_vc;
	[ios_window makeKeyAndVisible];
	ios_view            = ios_vc.designView;
	self.window         = ios_window;
	ios_app_launched    = true;
	return YES;
}

- (BOOL)application:(UIApplication *)app openURL:(NSURL *)url options:(NSDictionary<UIApplicationOpenURLOptionsKey,id> *)options
{
	if(url.isFileURL) {
		BOOL secured = [url startAccessingSecurityScopedResource];
		ios_queue_path(url.fileSystemRepresentation);
		if(secured) [url stopAccessingSecurityScopedResource];
		return YES;
	}
	return NO;
}

- (void)applicationDidEnterBackground:(UIApplication *)application
{
	if(ios_state) {
		ios_state->suspended     = true;
		ios_state->input.changed = true;
	}
}

- (void)applicationWillEnterForeground:(UIApplication *)application
{
	if(ios_state) {
		ios_state->suspended     = false;
		ios_state->input.changed = true;
	}
}

@end

//- Public C API

extern "C" void ios_show_error(const char *title, const char *message)
{
	fprintf(stderr, "%s: %s\n", title, message);
}

extern "C" b32 ios_window_open(PlatformWindow *window, WindowParams params)
{
	(void)params;
	IOSWindowState *state = &window->ios;
	@autoreleasepool {
		if(!ios_app_launched) {
			// If UIApplicationMain was not started via an outer harness, spin up the UIWindow directly
			CGRect screenBounds = [UIScreen mainScreen].bounds;
			if(screenBounds.size.width <= 0) screenBounds = CGRectMake(0, 0, 1194, 834);
			ios_window = [[UIWindow alloc] initWithFrame:screenBounds];
			ios_vc     = [[DesignIOSViewController alloc] init];
			ios_window.rootViewController = ios_vc;
			[ios_window makeKeyAndVisible];
			ios_view         = ios_vc.designView;
			ios_app_launched = true;
		}

		CAMetalLayer *metal = (CAMetalLayer *)ios_view.layer;
		metal.opaque        = YES;
		state->metal_layer  = (__bridge void *)metal;
		ios_state           = state;

		for(u32 index = 0; index < ios_pending_count; ++index) ios_queue_path(ios_pending_paths[index]);
		ios_pending_count = 0;

		ios_update_size(ios_view);
		state->resized       = false;
		state->input.focused = true;
		state->input.changed = true;
	}
	return state->metal_layer != NULL;
}

extern "C" b32 ios_window_pump(PlatformWindow *window, PlatformInput *input, s64 timeout_ns, int *extra_fds, u32 extra_count, u32 *ready_mask)
{
	(void)extra_fds;
	(void)extra_count;
	IOSWindowState *state = &window->ios;
	if(ready_mask) *ready_mask = 0;

	@autoreleasepool {
		CFTimeInterval seconds = (timeout_ns < 0) ? 0.25 : (timeout_ns == 0) ? 0.0 : ((CFTimeInterval)timeout_ns / 1e9);
		// Pump the main CFRunLoop so touch, Apple Pencil, CADisplayLink, and gesture events fire
		CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, true);
		while(CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, true) == kCFRunLoopRunHandledSource) {}
	}

	*input = state->input;
	for(u32 index = 0; index < 3; ++index) state->input.mouse[index].half_transition_count = 0;
	state->input.key_count       = 0;
	state->input.text_size       = 0;
	state->input.scroll_x        = 0;
	state->input.scroll_y        = 0;
	state->input.pinch           = 0;
	state->input.pen_barrel_tap  = false;
	state->input.pen_point_count = 0;
	state->input.drop_count      = 0;
	state->input.changed         = false;
	return !state->should_close;
}

extern "C" void ios_window_close(PlatformWindow *window)
{
	(void)window;
	ios_state = NULL;
}

extern "C" void ios_window_begin_move(PlatformWindow *window) { (void)window; }
extern "C" void ios_window_toggle_maximized(PlatformWindow *window) { (void)window; }
extern "C" void ios_window_set_cursor(PlatformWindow *window, u32 cursor) { (void)window; (void)cursor; }
extern "C" void ios_window_set_title(PlatformWindow *window, const char *title) { (void)window; (void)title; }

extern "C" void ios_window_set_text_input(PlatformWindow *window, b32 active)
{
	IOSWindowState *state = &window->ios;
	if(state->text_input_active == active) return;
	state->text_input_active = active;
	@autoreleasepool {
		if(ios_view) {
			ios_view.wantsKeyboard = active;
			if(active) [ios_view becomeFirstResponder];
			else       [ios_view resignFirstResponder];
		}
	}
}

extern "C" void ios_clipboard_set(const char *data, u64 size)
{
	@autoreleasepool {
		NSString *text = [[NSString alloc] initWithBytes:data length:(NSUInteger)size encoding:NSUTF8StringEncoding];
		if(text) [UIPasteboard generalPasteboard].string = text;
	}
}

extern "C" u64 ios_clipboard_get(char *out, u64 cap)
{
	if(cap == 0) return 0;
	out[0] = 0;
	@autoreleasepool {
		NSString *text = [UIPasteboard generalPasteboard].string;
		if(!text) return 0;
		const char *utf8 = [text UTF8String];
		if(!utf8) return 0;
		u64 n = strlen(utf8);
		if(n > cap - 1) n = cap - 1;
		memcpy(out, utf8, n);
		out[n] = 0;
		return n;
	}
}

extern "C" void ios_open_url(const char *url)
{
	if(!url || !url[0]) return;
	@autoreleasepool {
		NSString *str   = [NSString stringWithUTF8String:url];
		NSURL    *nsurl = str ? [NSURL URLWithString:str] : nil;
		if(nsurl) [[UIApplication sharedApplication] openURL:nsurl options:@{} completionHandler:nil];
	}
}
