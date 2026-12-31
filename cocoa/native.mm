/***********************************************************/
/*                                                         */
/*  AppKit side. See the comments in cocoa/native.h        */
/*                                                         */
/***********************************************************/

#import <AppKit/AppKit.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "cocoa/native.h"

/* GNUstep is used for testing on the systems other than MacOSX */
#ifdef GNUSTEP
#define NSEventMaskAny              NSAnyEventMask
#define NSEventTypeKeyDown          NSKeyDown
#define NSEventModifierFlagShift    NSShiftKeyMask
#define NSEventModifierFlagControl  NSControlKeyMask
#define NSEventModifierFlagOption   NSAlternateKeyMask
#define NSEventModifierFlagCommand  NSCommandKeyMask
#define NSBitmapFormatAlphaNonpremultiplied NSAlphaNonpremultipliedBitmapFormat
#define NSBitmapFormatAlphaFirst            NSAlphaFirstBitmapFormat
#define NSBitmapFormatFloatingPointSamples  NSFloatingPointSamplesBitmapFormat
#define NSBitmapImageFileTypePNG            NSPNGFileType
#endif

#define ROUND(x) ((int) floor(( x) + 0.5))

/* the lower left corner of the rectangle that encloses all monitors, in AppKit coordinates */
static NSPoint
get_origin( void)
{
	NSRect all = NSZeroRect;
	NSArray * screens = [NSScreen screens];
	for ( NSUInteger i = 0; i < [screens count]; i++)
		all = NSUnionRect( all, [[screens objectAtIndex: i] frame]);
	return all. origin;
}

static NSRect
to_native( NativeRect r)
{
	NSPoint o = get_origin();
	return NSMakeRect( r. x + o. x, r. y + o. y, r. width, r. height);
}

static NativeRect
from_native( NSRect r)
{
	NSPoint o = get_origin();
	NativeRect ret = {
		ROUND( r. origin. x - o. x), ROUND( r. origin. y - o. y),
		ROUND( r. size. width),      ROUND( r. size. height)
	};
	return ret;
}

static int
get_modifiers( NSUInteger m)
{
	return
		(( m & NSEventModifierFlagShift)   ? nkShift   : 0) |
		(( m & NSEventModifierFlagControl) ? nkControl : 0) |
		(( m & NSEventModifierFlagOption)  ? nkOption  : 0) |
		(( m & NSEventModifierFlagCommand) ? nkCommand : 0);
}

static unsigned int
get_character( NSString * s)
{
	NSUInteger n = [s length];
	unsigned int c;
	if ( n == 0) return 0;
	c = [s characterAtIndex: 0];
	if ( c >= 0xD800 && c < 0xDC00 && n > 1)
		c = 0x10000 + (( c - 0xD800) << 10) + ( [s characterAtIndex: 1] - 0xDC00);
	return c;
}

/* Shows the text that is being composed by an input method over the text cursor */
@interface PrimaMarkedText : NSView {
	NSAttributedString * text;
}
- (void) setText: (NSAttributedString*) t;
@end

@implementation PrimaMarkedText

- (void) setText: (NSAttributedString*) t
{
	[t retain];
	[text release];
	text = t;
	[self setNeedsDisplay: YES];
}

- (void) dealloc
{
	[text release];
	[super dealloc];
}

/* clicks go to what is under */
- (NSView*) hitTest: (NSPoint) p { return nil; }

- (void) drawRect: (NSRect) dirty
{
	NSRect r = [self bounds];
	[[NSColor whiteColor] set];
	NSRectFill( r);
	[text drawAtPoint: NSMakePoint( 1, floor(( r. size. height - [text size]. height) / 2))];
}

@end

@interface PrimaView : NSView <NSTextInputClient> {
	void * owner;
	NSMutableAttributedString * marked;  /* nil if nothing is being composed */
	NSRange marked_selection;
	PrimaMarkedText * marked_view;
	NSEvent * key_event;                 /* is being processed by the input method */
	BOOL key_done;                       /* the input method did something with it */
	BOOL command_done;
	BOOL key_sent[256];                  /* by the hardware code; the releases of the other keys are not sent */
}
- (id) initWithOwner: (void*) o frame: (NSRect) r;
- (void) detach;
- (void) moveMarkedText;
- (void) discardMarkedText;
- (void) commitMarkedText;
- (void) clearMarkedText;
#ifdef GNUSTEP
- (void) testInputMethod: (NSEvent*) e;
#endif
@end

@implementation PrimaView

- (id) initWithOwner: (void*) o frame: (NSRect) r
{
	if (( self = [super initWithFrame: r])) owner = o;
	return self;
}

- (void) detach { owner = NULL; }

- (void) dealloc
{
	[marked release];
	[marked_view release];
	[super dealloc];
}

- (BOOL) isOpaque { return YES; }

- (BOOL) acceptsFirstResponder { return YES; }

/* a click both activates the window and does what it is supposed to do */
- (BOOL) acceptsFirstMouse: (NSEvent*) event { return YES; }

- (void) send: (NSEvent*) event type: (int) type button: (int) button
{
	NativeEvent e;
	NSPoint p;

	if ( !owner) return;
	memset( &e, 0, sizeof( e));
	p           = [self convertPoint: [event locationInWindow] fromView: nil];
	e.type      = type;
	e.owner     = owner;
	e.time      = [event timestamp];
	e.x         = (int) floor( p. x);
	/* the first pixel is from 0 to 1, but its upper border belongs to it, not the lower */
	e.y         = (int) ceil( p. y) - 1;
	e.button    = button;
	e.modifiers = get_modifiers( [event modifierFlags]);
	if ( type == neWheel) {
		e.dx = [event deltaX];
		e.dy = [event deltaY];
#ifndef GNUSTEP
		if ( [event hasPreciseScrollingDeltas]) {
			e.dx      = [event scrollingDeltaX];
			e.dy      = [event scrollingDeltaY];
			e.precise = 1;
		}
#endif
	}
	prima_cocoa_input( &e);
}

- (void) mouseDown:         (NSEvent*) e { [self commitMarkedText]; [self send: e type: neMouseDown button: 0]; }
- (void) mouseUp:           (NSEvent*) e { [self send: e type: neMouseUp   button: 0]; }
- (void) rightMouseDown:    (NSEvent*) e { [self commitMarkedText]; [self send: e type: neMouseDown button: 1]; }
- (void) rightMouseUp:      (NSEvent*) e { [self send: e type: neMouseUp   button: 1]; }
- (void) otherMouseDown:    (NSEvent*) e { [self commitMarkedText]; [self send: e type: neMouseDown button: (int)[e buttonNumber]]; }
- (void) otherMouseUp:      (NSEvent*) e { [self send: e type: neMouseUp   button: (int)[e buttonNumber]]; }
- (void) mouseMoved:        (NSEvent*) e { [self send: e type: neMouseMove button: -1]; }
- (void) mouseDragged:      (NSEvent*) e { [self send: e type: neMouseMove button: 0]; }
- (void) rightMouseDragged: (NSEvent*) e { [self send: e type: neMouseMove button: 0]; }
- (void) otherMouseDragged: (NSEvent*) e { [self send: e type: neMouseMove button: 0]; }
- (void) scrollWheel:       (NSEvent*) e { [self send: e type: neWheel     button: 0]; }
- (void) mouseEntered:      (NSEvent*) e { [self send: e type: neMouseMove button: 0]; }
- (void) mouseExited:       (NSEvent*) e { [self send: e type: neMouseExit button: 0]; }

#ifndef GNUSTEP
- (void) updateTrackingAreas
{
	NSTrackingArea * t;
	[super updateTrackingAreas];
	while ( [[self trackingAreas] count] > 0)
		[self removeTrackingArea: [[self trackingAreas] objectAtIndex: 0]];
	t = [[NSTrackingArea alloc]
		initWithRect: NSZeroRect
		options:      NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect
		owner:        self
		userInfo:     nil];
	[self addTrackingArea: t];
	[t release];
}
#endif

- (void) sendKey: (NSEvent*) event type: (int) type
{
	NativeEvent e;
	int code = [event keyCode] & 0xff;
	if ( !owner) return;
	if ( type == neKeyUp && !key_sent[ code]) return;
	key_sent[ code] = type == neKeyDown;
	memset( &e, 0, sizeof( e));
	e.type      = type;
	e.owner     = owner;
	e.time      = [event timestamp];
	e.modifiers = get_modifiers( [event modifierFlags]);
	e.key       = [event keyCode];
	e.repeat    = [event isARepeat] ? 1 : 0;
	e.code      = get_character( [event characters]);
	e.raw_code  = get_character( [event charactersIgnoringModifiers]);
	prima_cocoa_input( &e);
}

/* as if each character is a key */
- (void) sendText: (NSString*) s
{
	NSUInteger i, n = [s length];
	for ( i = 0; owner && i < n; i++) {
		NativeEvent e;
		memset( &e, 0, sizeof( e));
		e.owner = owner;
		e.code  = e.raw_code = get_character( [s substringFromIndex: i]);
		if ( e.code >= 0x10000) i++;
		e.type  = neKeyDown;
		prima_cocoa_input( &e);
		e.type  = neKeyUp;
		prima_cocoa_input( &e);
	}
}

/* Input methods get only the keys that can start a text, and everything while the text is
	being composed. The rest goes to Prima as is. */
- (BOOL) isForInputMethod: (NSEvent*) e
{
	NSString * s;
	unsigned int c;
	if ( [self hasMarkedText]) return YES;
	/* the keys on Japanese keyboards that switch the input method */
	if ( [e keyCode] == 0x66 || [e keyCode] == 0x68) return YES;
	if ( [e modifierFlags] & ( NSEventModifierFlagControl | NSEventModifierFlagOption | NSEventModifierFlagCommand)) return NO;
	if ( !owner || !prima_cocoa_get_text_cursor( owner, NULL)) return NO;
	s = [e characters];
	if ( [s length] == 0) return YES; /* a dead key */
	c = [s characterAtIndex: 0];
	return c >= 0x20 && c != 0x7f && !( c >= 0xF700 && c < 0xF900);
}

- (void) keyDown: (NSEvent*) e
{
	BOOL handled = YES;
	if ( ![self isForInputMethod: e]) {
		[self sendKey: e type: neKeyDown];
		return;
	}
	key_event = e;
	key_done  = command_done = NO;
#ifdef GNUSTEP
	if ( getenv("PRIMA_TEST_IME"))
		[self testInputMethod: e];
	else
		[self interpretKeyEvents: [NSArray arrayWithObject: e]];
#else
	handled = [[self inputContext] handleEvent: e];
#endif
	key_event = nil;
	if ( !handled && !key_done) [self sendKey: e type: neKeyDown];
}

#ifdef GNUSTEP
/* there are no input methods there: each letter becomes a hiragana, Return makes a word out of these */
- (void) testInputMethod: (NSEvent*) e
{
	unichar c = [[e characters] length] > 0 ? [[e characters] characterAtIndex: 0] : 0;
	NSString * old = marked ? [marked string] : @"";
	if ( c >= 'a' && c <= 'z') {
		c = 0x3042 + ( c - 'a') * 2;
		old = [old stringByAppendingString: [NSString stringWithCharacters: &c length: 1]];
		[self setMarkedText: old selectedRange: NSMakeRange( [old length], 0) replacementRange: NSMakeRange( NSNotFound, 0)];
	} else if ( c == 13 && marked) {
		unichar word[] = { 0x65e5, 0x672c, 0x8a9e };
		[self insertText: [NSString stringWithCharacters: word length: 3] replacementRange: NSMakeRange( NSNotFound, 0)];
	} else if ( c == 27 && marked)
		[self setMarkedText: @"" selectedRange: NSMakeRange( 0, 0) replacementRange: NSMakeRange( NSNotFound, 0)];
	else if ( !marked)
		[self sendKey: e type: neKeyDown];
}
#endif

/* NSTextInputClient */

- (void) insertText: (id) string replacementRange: (NSRange) range
{
	NSString * s = [string isKindOfClass: [NSAttributedString class]] ? [string string] : string;
	BOOL plain   = key_event && !marked && [s isEqualToString: [key_event characters]];
	[self clearMarkedText];
	key_done = YES;
	if ( plain)
		[self sendKey: key_event type: neKeyDown];
	else
		[self sendText: s];
}

/* the older form of the same, GNUstep uses it */
- (void) insertText: (id) string
{
	[self insertText: string replacementRange: NSMakeRange( NSNotFound, 0)];
}

/* what the key would do in a native text field; Prima decides on its own */
- (void) doCommandBySelector: (SEL) selector
{
	if ( !key_event || command_done) return;
	key_done = command_done = YES;
	[self sendKey: key_event type: neKeyDown];
}

- (void) setMarkedText: (id) string selectedRange: (NSRange) selected replacementRange: (NSRange) range
{
	key_done = YES;
	if ( [string length] == 0) {
		[self clearMarkedText];
		return;
	}
	[marked release];
	marked = [string isKindOfClass: [NSAttributedString class]] ?
		[[NSMutableAttributedString alloc] initWithAttributedString: string] :
		[[NSMutableAttributedString alloc] initWithString: string];
	marked_selection = selected;
	[self moveMarkedText];
}

- (void) clearMarkedText
{
	[marked release];
	marked = nil;
	marked_selection = NSMakeRange( 0, 0);
	[marked_view removeFromSuperview];
}

- (void) unmarkText { [self commitMarkedText]; }

- (void) commitMarkedText
{
	NSString * s;
	if ( !marked) return;
	s = [[[marked string] copy] autorelease];
	[self discardMarkedText];
	[self sendText: s];
}

- (void) discardMarkedText
{
	if ( !marked) return;
	[self clearMarkedText];
#ifndef GNUSTEP
	[[self inputContext] discardMarkedText];
#endif
}

- (void) moveMarkedText
{
	NativeTextCursor c;
	NSRange all;
	NSFont * font;
	NSSize size;
	NSRect r;
	double x;

	if ( !marked) return;
	if ( !owner || !prima_cocoa_get_text_cursor( owner, &c)) {
		[marked_view removeFromSuperview];
		return;
	}

	all  = NSMakeRange( 0, [marked length]);
	font = [[NSFontManager sharedFontManager]
		fontWithFamily: [NSString stringWithUTF8String: c. font_name] traits: 0 weight: 5 size: c. font_size];
	if ( font == nil) font = [NSFont systemFontOfSize: c. font_size];
	if ( font != nil) [marked addAttribute: NSFontAttributeName value: font range: all];
	[marked addAttribute: NSForegroundColorAttributeName value: [NSColor blackColor] range: all];
	/* input methods underline each part of the text on their own, usually */
	if ( [marked attribute: NSUnderlineStyleAttributeName atIndex: 0 effectiveRange: NULL] == nil)
		[marked addAttribute: NSUnderlineStyleAttributeName value: [NSNumber numberWithInt: 1] range: all];
	if ( marked_selection. length > 0 && NSMaxRange( marked_selection) <= [marked length])
		[marked addAttribute: NSUnderlineStyleAttributeName value: [NSNumber numberWithInt: 2] range: marked_selection];

	size = [marked size];
	r    = NSMakeRect( c. rect. x, c. rect. y, ceil( size. width) + 2, c. rect. height);
	if ( r. size. height < ceil( size. height)) {
		r. origin. y   -= floor(( ceil( size. height) - r. size. height) / 2);
		r. size. height = ceil( size. height);
	}
	/* the end of the text is to be seen */
	x = [self bounds]. size. width - r. size. width;
	if ( r. origin. x > x) r. origin. x = x;

	if ( !marked_view) marked_view = [[PrimaMarkedText alloc] initWithFrame: r];
	[marked_view setFrame: r];
	[marked_view setText: [[marked copy] autorelease]];
	if ( [marked_view superview] != self) [self addSubview: marked_view];
}

- (BOOL) hasMarkedText { return marked != nil; }

- (NSRange) markedRange
{
	return marked ? NSMakeRange( 0, [marked length]) : NSMakeRange( NSNotFound, 0);
}

- (NSRange) selectedRange { return marked_selection; }

- (NSArray*) validAttributesForMarkedText
{
	return [NSArray arrayWithObject: NSUnderlineStyleAttributeName];
}

- (NSAttributedString*) attributedSubstringForProposedRange: (NSRange) range actualRange: (NSRangePointer) actual
{
	return nil;
}

- (NSUInteger) characterIndexForPoint: (NSPoint) p { return NSNotFound; }

/* the list of candidates is shown under this */
- (NSRect) firstRectForCharacterRange: (NSRange) range actualRange: (NSRangePointer) actual
{
	NativeTextCursor c;
	NSRect r = NSZeroRect;
	if ( actual) *actual = range;
	if ( owner && prima_cocoa_get_text_cursor( owner, &c)) {
		r = NSMakeRect( c. rect. x, c. rect. y, c. rect. width, c. rect. height);
		if ( marked && [marked_view superview] == self) {
			r. origin. x = [marked_view frame]. origin. x;
			if ( range. location != NSNotFound && range. location > 0 && range. location <= [marked length])
				r. origin. x += [[marked attributedSubstringFromRange: NSMakeRange( 0, range. location)] size]. width;
		}
	}
	r = [self convertRect: r toView: nil];
#ifndef GNUSTEP
	r = [[self window] convertRectToScreen: r];
#endif
	return r;
}
- (void) keyUp:   (NSEvent*) e { [self sendKey: e type: neKeyUp];   }

/* AppKit asks here first about the keys with Command, and does not send
	keyDown for these */
- (BOOL) performKeyEquivalent: (NSEvent*) e
{
	if ( [e type] != NSEventTypeKeyDown || !( [e modifierFlags] & NSEventModifierFlagCommand))
		return NO;
	[self commitMarkedText];
	[self sendKey: e type: neKeyDown];
	return YES;
}

- (void) drawRect: (NSRect) dirty
{
	NativeSurface * s = owner ? prima_cocoa_get_surface( owner) : NULL;
	NSBitmapImageRep * rep;
	unsigned char * planes[1];

	if ( !s ) {
		[[NSColor whiteColor] set];
		NSRectFill( dirty);
		return;
	}
	planes[0] = s-> data;
	rep = [[NSBitmapImageRep alloc]
		initWithBitmapDataPlanes: planes
		pixelsWide:       s-> width
		pixelsHigh:       s-> height
		bitsPerSample:    8
		samplesPerPixel:  4
		hasAlpha:         YES
		isPlanar:         NO
		colorSpaceName:   NSDeviceRGBColorSpace
		bytesPerRow:      s-> line_size
		bitsPerPixel:     32];
	/* while being resized, the surface can be of a different size than the view:
		keep the upper left corner in place and do not stretch */
	[rep drawInRect: NSMakeRect(
		0, [self bounds]. size. height - (double) s-> height / s-> scale,
		(double) s-> width / s-> scale, (double) s-> height / s-> scale
	)];
	[rep release];
}

@end

/* The program is a script that perl runs, "perl script", and is taken for a
	document that is to be opened. Agree, otherwise the user gets a message that
	it cannot be opened. */
@interface PrimaDelegate : NSObject <NSApplicationDelegate>
@end

@implementation PrimaDelegate

- (BOOL) application: (NSApplication*) app openFile: (NSString*) file { return YES; }

/* MacOSX complains in the terminal without this */
- (BOOL) applicationSupportsSecureRestorableState: (NSApplication*) app { return YES; }

@end

@interface PrimaWindow : NSWindow <NSWindowDelegate> {
	void * owner;
}
- (void) setOwner: (void*) o;
@end

@implementation PrimaWindow

- (void) setOwner: (void*) o { owner = o; }

- (void) notify: (int) what { if ( owner) prima_cocoa_callback( owner, what); }

/* A hidden window can be moved and resized in several steps, and may not fit in
	the screen in between. Do not let AppKit correct it until it is shown. */
- (NSRect) constrainFrameRect: (NSRect) frame toScreen: (NSScreen*) screen
{
	return [self isVisible] ? [super constrainFrameRect: frame toScreen: screen] : frame;
}

/* borderless windows refuse to by default */
- (BOOL) canBecomeKeyWindow { return YES; }

- (BOOL) canBecomeMainWindow { return YES; }

- (BOOL) windowShouldClose: (id) sender
{
	[self notify: ncClose];
	return NO;
}

- (void) windowDidMove:                        (NSNotification*) n { [self notify: ncGeometry];   }
- (void) windowDidResize:                      (NSNotification*) n { [self notify: ncGeometry];   }
- (void) windowDidChangeBackingProperties:     (NSNotification*) n { [self notify: ncGeometry];   }
- (void) windowDidBecomeKey:                   (NSNotification*) n { [self notify: ncActivate];   }
- (void) windowDidResignKey:                   (NSNotification*) n
{
	[(PrimaView*)[self contentView] commitMarkedText];
	[self notify: ncDeactivate];
}

@end

@interface PrimaMenu : NSMenu
#ifndef GNUSTEP
	<NSMenuDelegate>
#endif
{
	void * owner;
	int    item;
}
- (void) setOwner: (void*) o item: (int) i;
@end

@implementation PrimaMenu

- (void) setOwner: (void*) o item: (int) i { owner = o; item = i; }

- (void) selectPrimaItem: (id) sender
{
	NativeEvent e;
	memset( &e, 0, sizeof( e));
	e. type  = neMenu;
	e. owner = owner;
	e. key   = [sender tag];
	prima_cocoa_input( &e);
}

- (void) menuNeedsUpdate: (NSMenu*) menu
{
	while ( [self numberOfItems] > 0) [self removeItemAtIndex: 0];
	prima_cocoa_menu_fill( owner, item, ( void*) self);
}

@end

/* Windows can be destroyed by the code that is called from inside their own
	methods. These are kept here until AppKit is done with them. */
static NSMutableArray * destroyed_windows = nil;
static int poll_level = 0;

#define W(x) ((PrimaWindow*)( x))
#define POOL NSAutoreleasePool * pool = [[NSAutoreleasePool alloc] init]

extern "C" {

int
prima_native_init( void)
{
	static int done = 0;
	POOL;
	if ( !done) {
		/* AppKit takes the script name for a document to be opened */
		[[NSUserDefaults standardUserDefaults] registerDefaults:
			[NSDictionary dictionaryWithObjectsAndKeys:
				@"NO", @"NSTreatUnknownArgumentsAsOpen",
				/* a key that is held down repeats, and does not show the list of accents */
				@"NO", @"ApplePressAndHoldEnabled",
				nil]];
		[NSApplication sharedApplication];
		[NSApp setDelegate: [[PrimaDelegate alloc] init]];
		if ( [[NSScreen screens] count] > 0) {
			/* perl is not inside an .app, and gets neither windows in front
				nor the keyboard input without this */
#ifndef GNUSTEP
			[NSApp setActivationPolicy: NSApplicationActivationPolicyRegular];
			/* each toplevel is a window, not a tab */
			if ( [NSWindow respondsToSelector: @selector(setAllowsAutomaticWindowTabbing:)])
				[NSWindow setAllowsAutomaticWindowTabbing: NO];
#endif
			[NSApp finishLaunching];
			destroyed_windows = [[NSMutableArray alloc] init];
			done = 1;
		}
	}
	[pool release];
	return done;
}

int
prima_native_poll( double seconds)
{
	int events = 0;
	POOL;
	NSDate * until = ( seconds > 0) ? [NSDate dateWithTimeIntervalSinceNow: seconds] : [NSDate distantPast];
	NSEvent * event;

	if ( poll_level++ == 0) [destroyed_windows removeAllObjects];
	while (( event = [NSApp
		nextEventMatchingMask: NSEventMaskAny
		untilDate:             until
		inMode:                NSDefaultRunLoopMode
		dequeue:               YES
	])) {
		[NSApp sendEvent: event];
		until = [NSDate distantPast];
		if ( ++events >= 100) break;
	}
	[NSApp updateWindows];
	poll_level--;
	[pool release];
	return events;
}

void
prima_native_beep( void)
{
	NSBeep();
}

int
prima_native_get_monitors( NativeRect * rects, int max)
{
	int n = 0;
	POOL;
	NSArray * screens = [NSScreen screens];
	/* the first one is the primary */
	for ( n = 0; n < (int) [screens count] && n < max; n++)
		rects[n] = from_native( [[screens objectAtIndex: n] frame]);
	[pool release];
	return n;
}

void
prima_native_get_pointer( int * x, int * y)
{
	POOL;
	NSPoint o = get_origin(), p = [NSEvent mouseLocation];
	*x = (int) floor( p. x - o. x);
	*y = (int) floor( p. y - o. y);
	[pool release];
}

int
prima_native_get_modifiers( void)
{
	POOL;
	int ret = get_modifiers( [NSEvent modifierFlags]);
	[pool release];
	return ret;
}

int
prima_native_get_buttons( void)
{
#ifdef GNUSTEP
	return 0;
#else
	return (int) [NSEvent pressedMouseButtons];
#endif
}

void
prima_native_set_pointer( int x, int y)
{
#ifndef GNUSTEP
	POOL;
	/* Quartz counts from the upper left corner of the primary monitor */
	NSPoint o = get_origin();
	NSRect primary = [[[NSScreen screens] objectAtIndex: 0] frame];
	CGWarpMouseCursorPosition( CGPointMake(
		x + o. x + 0.5, NSMaxY( primary) - ( y + o. y + 0.5)));
	/* the pointer freezes for a while otherwise */
	CGAssociateMouseAndMouseCursorPosition( true);
	[pool release];
#endif
}

/* clipboard */

#define PASTEBOARD [NSPasteboard generalPasteboard]

static NSArray *
image_types( void)
{
	return [NSArray arrayWithObjects: NSPasteboardTypePNG, NSPasteboardTypeTIFF, nil];
}

static void *
copy_data( NSData * data, long * length)
{
	void * ret;
	*length = 0;
	if ( data == nil) return NULL;
	if (( ret = malloc( [data length] + 1))) {
		*length = [data length];
		memcpy( ret, [data bytes], *length);
	}
	return ret;
}

/* fails if someone else has written there since we cleared it */
static int
set_data( NSData * data, NSString * type)
{
	if ( data == nil || type == nil) return 0;
	[PASTEBOARD addTypes: [NSArray arrayWithObject: type] owner: nil];
	if ( [PASTEBOARD setData: data forType: type]) return 1;
	[PASTEBOARD declareTypes: [NSArray arrayWithObject: type] owner: nil];
	return [PASTEBOARD setData: data forType: type] ? 1 : 0;
}

void
prima_native_clipboard_clear( void)
{
	POOL;
	[PASTEBOARD declareTypes: [NSArray array] owner: nil];
	[pool release];
}

int
prima_native_clipboard_has_format( const char * format)
{
	POOL;
	NSArray * types =
		( format == nfText)  ? [NSArray arrayWithObject: NSPasteboardTypeString] :
		( format == nfImage) ? image_types() :
		[NSArray arrayWithObject: [NSString stringWithUTF8String: format]];
	int ret = [PASTEBOARD availableTypeFromArray: types] != nil;
	[pool release];
	return ret;
}

char *
prima_native_clipboard_get_text( long * length)
{
	POOL;
	NSString * s = [PASTEBOARD stringForType: NSPasteboardTypeString];
	char * ret = ( char*) copy_data( [s dataUsingEncoding: NSUTF8StringEncoding], length);
	[pool release];
	return ret;
}

int
prima_native_clipboard_set_text( const char * utf8, long length)
{
	POOL;
	int ret = 0;
	NSString * s = [[[NSString alloc] initWithBytes: utf8 length: length encoding: NSUTF8StringEncoding] autorelease];
	if ( s != nil) {
		NSArray * type = [NSArray arrayWithObject: NSPasteboardTypeString];
		[PASTEBOARD addTypes: type owner: nil];
		if ( !( ret = [PASTEBOARD setString: s forType: NSPasteboardTypeString])) {
			[PASTEBOARD declareTypes: type owner: nil];
			ret = [PASTEBOARD setString: s forType: NSPasteboardTypeString];
		}
	}
	[pool release];
	return ret;
}

void *
prima_native_clipboard_get_data( const char * format, long * length)
{
	POOL;
	void * ret = copy_data( [PASTEBOARD dataForType: [NSString stringWithUTF8String: format]], length);
	[pool release];
	return ret;
}

int
prima_native_clipboard_set_data( const char * format, const void * data, long length)
{
	POOL;
	int ret = set_data( [NSData dataWithBytes: data length: length], [NSString stringWithUTF8String: format]);
	[pool release];
	return ret;
}

char *
prima_native_clipboard_get_type( int n)
{
	POOL;
	char * ret = NULL;
	NSArray * types = [PASTEBOARD types];
	if ( n >= 0 && n < (int) [types count]) {
		NSString * s = [types objectAtIndex: n];
		if ( [s isEqualToString: NSPasteboardTypeString])
			ret = strdup( "UTF8");
		else if ( [image_types() containsObject: s])
			ret = strdup( "Image");
		else
			ret = strdup( [s UTF8String]);
	}
	[pool release];
	return ret;
}

/* RGB, RGBA, gray, and gray with alpha, 8 bits each, can be copied as they are */
static int
is_simple_rep( NSBitmapImageRep * rep)
{
	int spp = [rep samplesPerPixel], alpha = [rep hasAlpha] ? 1 : 0;
	return
		[rep bitsPerSample] == 8 && ![rep isPlanar] && [rep bitsPerPixel] == spp * 8 &&
		( spp - alpha == 3 || ( spp - alpha == 1 && ![[rep colorSpaceName] isEqualToString: @"NSDeviceBlackColorSpace"])) &&
		!( [rep bitmapFormat] & ~NSBitmapFormatAlphaNonpremultiplied);
}

static NSBitmapImageRep *
new_rep( int width, int height, int has_alpha, int flags)
{
	return [[[NSBitmapImageRep alloc]
		initWithBitmapDataPlanes: NULL
		pixelsWide:       width
		pixelsHigh:       height
		bitsPerSample:    8
		samplesPerPixel:  has_alpha ? 4 : 3
		hasAlpha:         has_alpha ? YES : NO
		isPlanar:         NO
		colorSpaceName:   NSDeviceRGBColorSpace
		bitmapFormat:     ( NSBitmapFormat) flags
		bytesPerRow:      0
		bitsPerPixel:     0] autorelease];
}

static NSBitmapImageRep *
simplify_rep( NSBitmapImageRep * rep)
{
	NSBitmapImageRep * ret;
	NSGraphicsContext * c;
	if ( rep == nil || is_simple_rep( rep)) return rep;
	ret = new_rep( [rep pixelsWide], [rep pixelsHigh], 1, 0);
	if ( ret == nil || !( c = [NSGraphicsContext graphicsContextWithBitmapImageRep: ret])) return nil;
	[NSGraphicsContext saveGraphicsState];
	[NSGraphicsContext setCurrentContext: c];
	[rep drawInRect: NSMakeRect( 0, 0, [rep pixelsWide], [rep pixelsHigh])];
	[c flushGraphics];
	[NSGraphicsContext restoreGraphicsState];
	return is_simple_rep( ret) ? ret : nil;
}

int
prima_native_clipboard_get_image( NativeSurface * image, int * has_alpha)
{
	POOL;
	NSBitmapImageRep * rep = nil;
	NSArray * types = image_types();
	int x, y, c, ret = 0;

	*has_alpha = 0;
	for ( NSUInteger i = 0; i < [types count] && rep == nil; i++) {
		NSData * data = [PASTEBOARD dataForType: [types objectAtIndex: i]];
		if ( data != nil) rep = simplify_rep( [NSBitmapImageRep imageRepWithData: data]);
	}
	if ( rep != nil) {
		int spp = [rep samplesPerPixel], alpha = [rep hasAlpha] ? 1 : 0;
		int gray = spp - alpha == 1, premultiplied = !( [rep bitmapFormat] & NSBitmapFormatAlphaNonpremultiplied);
		image-> width     = [rep pixelsWide];
		image-> height    = [rep pixelsHigh];
		image-> line_size = image-> width * 4;
		image-> scale     = 1;
		if (( image-> data = ( unsigned char*) malloc(( size_t) image-> line_size * image-> height + 1))) {
			for ( y = 0; y < image-> height; y++) {
				unsigned char * src = [rep bitmapData] + ( size_t) y * [rep bytesPerRow];
				unsigned char * dst = image-> data + ( size_t) y * image-> line_size;
				for ( x = 0; x < image-> width; x++, src += spp, dst += 4) {
					int a = alpha ? src[ spp - 1] : 255;
					for ( c = 0; c < 3; c++) {
						int v = src[ gray ? 0 : c];
						if ( premultiplied && a > 0 && a < 255) {
							v = ( v * 255 + a / 2) / a;
							if ( v > 255) v = 255;
						}
						dst[c] = v;
					}
					dst[3] = a;
					if ( a != 255) *has_alpha = 1;
				}
			}
			ret = 1;
		}
	}
	[pool release];
	return ret;
}

static NSBitmapImageRep *
surface_to_rep( const NativeSurface * image, int has_alpha)
{
	int x, y, bpp = has_alpha ? 4 : 3;
	NSBitmapImageRep * rep = new_rep( image-> width, image-> height, has_alpha,
		has_alpha ? NSBitmapFormatAlphaNonpremultiplied : 0);
	if ( rep == nil) return nil;
	for ( y = 0; y < image-> height; y++) {
		unsigned char * src = image-> data + ( size_t) y * image-> line_size;
		unsigned char * dst = [rep bitmapData] + ( size_t) y * [rep bytesPerRow];
		for ( x = 0; x < image-> width; x++, src += 4, dst += bpp)
			memcpy( dst, src, bpp);
	}
	return rep;
}

int
prima_native_clipboard_set_image( const NativeSurface * image, int has_alpha)
{
	POOL;
	int ret = 0;
	NSBitmapImageRep * rep = surface_to_rep( image, has_alpha);
	if ( rep != nil) {
		ret = set_data( [rep representationUsingType: NSBitmapImageFileTypePNG properties: [NSDictionary dictionary]], NSPasteboardTypePNG);
		if ( set_data( [rep TIFFRepresentation], NSPasteboardTypeTIFF)) ret = 1;
	}
	[pool release];
	return ret;
}

/* menus */

#define M(x) ((PrimaMenu*)( x))

void *
prima_native_menu_create( void * owner, int item_id, int fill)
{
	POOL;
	PrimaMenu * m = [[PrimaMenu alloc] initWithTitle: @""];
	[m setOwner: owner item: item_id];
	[m setAutoenablesItems: NO];
	if ( fill) [m setDelegate: (id) m];
	[pool release];
	return ( void*) m;
}

void
prima_native_menu_destroy( void * menu)
{
	POOL;
	[M(menu) release];
	[pool release];
}

void
prima_native_menu_add( void * menu, NativeMenuItem * item, void * submenu)
{
	POOL;
	NSMenuItem * i;
	NSString * text = item-> text ? [NSString stringWithUTF8String: item-> text] : @"";

	if ( text == nil) text = @"";
	if ( item-> flags & nmDivider)
		[M(menu) addItem: [NSMenuItem separatorItem]];
	else {
		unichar c = item-> key;
		int m     = item-> modifiers;
		i = [[NSMenuItem alloc]
			initWithTitle: text
			action:        submenu ? NULL : @selector(selectPrimaItem:)
			keyEquivalent: c ? [NSString stringWithCharacters: &c length: 1] : @""];
		[i setKeyEquivalentModifierMask:
			(( m & nkShift)   ? NSEventModifierFlagShift   : 0) |
			(( m & nkControl) ? NSEventModifierFlagControl : 0) |
			(( m & nkOption)  ? NSEventModifierFlagOption  : 0) |
			(( m & nkCommand) ? NSEventModifierFlagCommand : 0)];
		[i setTag: item-> id];
		[i setEnabled: ( item-> flags & nmDisabled) ? NO : YES];
		[i setState:   ( item-> flags & nmChecked) ? 1 : 0];
		if ( item-> image) {
			NSBitmapImageRep * rep = surface_to_rep( item-> image, item-> has_alpha);
			if ( rep != nil) {
				NSImage * image = [[NSImage alloc] initWithSize:
					NSMakeSize( item-> image-> width, item-> image-> height)];
				[image addRepresentation: rep];
				[i setImage: image];
				[image release];
			}
		}
		if ( submenu) {
			/* that is what the menu bar shows */
			[M(submenu) setTitle: text];
			[i setSubmenu: M(submenu)];
		} else
			[i setTarget: M(menu)];
		[M(menu) addItem: i];
		[i release];
	}
	if ( submenu) [M(submenu) release];
	[pool release];
}

void
prima_native_menu_popup( void * menu, int x, int y)
{
	POOL;
	NSPoint o = get_origin();
#ifdef GNUSTEP
	NSWindow * w = [NSApp keyWindow];
	if ( w != nil) [NSMenu popUpContextMenu: M(menu) withEvent: [NSEvent
		mouseEventWithType: NSRightMouseDown
		location:           [w convertScreenToBase: NSMakePoint( x + o. x, y + o. y)]
		modifierFlags:      0
		timestamp:          0
		windowNumber:       [w windowNumber]
		context:            nil
		eventNumber:        0
		clickCount:         1
		pressure:           0] forView: [w contentView]];
#else
	[M(menu) popUpMenuPositioningItem: nil atLocation: NSMakePoint( x + o. x, y + o. y) inView: nil];
#endif
	[pool release];
}

/* the first menu always has the name of the program */
static NSMenuItem *
new_application_item( void)
{
	NSString * name = [[NSProcessInfo processInfo] processName];
	NSMenu * m      = [[[NSMenu alloc] initWithTitle: name] autorelease];
	NSMenuItem * i  = [[NSMenuItem alloc] initWithTitle: name action: NULL keyEquivalent: @""];
	[m addItemWithTitle: @"Hide"        action: @selector(hide:)                  keyEquivalent: @""];
	[m addItemWithTitle: @"Hide Others" action: @selector(hideOtherApplications:) keyEquivalent: @""];
	[m addItemWithTitle: @"Show All"    action: @selector(unhideAllApplications:) keyEquivalent: @""];
	[i setSubmenu: m];
	return i;
}

void
prima_native_menubar_set( void * menu)
{
	POOL;
	NSMenu * m = menu ? M(menu) : [[NSMenu alloc] initWithTitle: @""];
	NSMenuItem * i = new_application_item();
	[m insertItem: i atIndex: 0];
	[i release];
	[NSApp setMainMenu: m];
	[m release];
	[pool release];
}

int
prima_native_get_max_scale( void)
{
	POOL;
	NSArray * screens = [NSScreen screens];
	double max = 1.0;
	for ( NSUInteger i = 0; i < [screens count]; i++) {
		double s = [[screens objectAtIndex: i] backingScaleFactor];
		if ( max < s) max = s;
	}
	[pool release];
#ifdef GNUSTEP
	if ( getenv("PRIMA_TEST_SCALE")) max = atoi( getenv("PRIMA_TEST_SCALE"));
#endif
	return ROUND( max);
}

static NSUInteger
style_mask( int style)
{
	return
		(( style & nwTitled)      ? NSWindowStyleMaskTitled         : NSWindowStyleMaskBorderless) |
		(( style & nwClosable)    ? NSWindowStyleMaskClosable       : 0) |
		(( style & nwMinimizable) ? NSWindowStyleMaskMiniaturizable : 0) |
		(( style & nwSizeable)    ? NSWindowStyleMaskResizable      : 0);
}

void *
prima_native_window_create( void * owner, int style, NativeRect rect)
{
	POOL;
	PrimaWindow * w = [[PrimaWindow alloc]
		initWithContentRect: to_native( rect)
		styleMask:           style_mask( style)
		backing:             NSBackingStoreBuffered
		defer:               NO];
	if ( w) {
		PrimaView * v = [[PrimaView alloc]
			initWithOwner: owner
			frame:         NSMakeRect( 0, 0, rect. width, rect. height)];
		[w setReleasedWhenClosed: NO];
		[w setContentView: v];
		[w makeFirstResponder: v];
		[v release];
#ifdef GNUSTEP
		/* there is a tracking area otherwise */
		[w setAcceptsMouseMovedEvents: YES];
#endif
		[w setDelegate: w];
		[w setOwner: owner];
	}
	[pool release];
	return ( void*) w;
}

void
prima_native_window_destroy( void * window)
{
	POOL;
	[W(window) setOwner: NULL];
	[W(window) setDelegate: nil];
	[(PrimaView*)[W(window) contentView] detach];
	[W(window) orderOut: nil];
	[W(window) close];
	[destroyed_windows addObject: W(window)];
	[W(window) release];
	[pool release];
}

void
prima_native_window_set_style( void * window, int style)
{
	POOL;
#ifndef GNUSTEP
	if ( [W(window) styleMask] != style_mask( style))
		[W(window) setStyleMask: style_mask( style)];
#endif
	[pool release];
}

void
prima_native_window_set_title( void * window, const char * utf8)
{
	POOL;
	NSString * s = [NSString stringWithUTF8String: utf8];
	/* not a valid utf8 */
	if ( !s) s = [NSString stringWithCString: utf8 encoding: NSISOLatin1StringEncoding];
	[W(window) setTitle: s ? s : @""];
	[pool release];
}

void
prima_native_window_set_rect( void * window, NativeRect rect)
{
	POOL;
	[W(window) setFrame: [W(window) frameRectForContentRect: to_native( rect)] display: NO];
	[pool release];
}

NativeRect
prima_native_window_get_rect( void * window)
{
	POOL;
	NativeRect r = from_native( [W(window) contentRectForFrameRect: [W(window) frame]]);
	[pool release];
	return r;
}

void
prima_native_window_get_indents( void * window, int * left, int * bottom, int * right, int * top)
{
	POOL;
	NSRect c = NSMakeRect( 0, 0, 100, 100), f = [W(window) frameRectForContentRect: c];
	*left   = ROUND( - f. origin. x);
	*bottom = ROUND( - f. origin. y);
	*right  = ROUND( f. size. width  - 100 + f. origin. x);
	*top    = ROUND( f. size. height - 100 + f. origin. y);
	[pool release];
}

void
prima_native_window_set_bounds( void * window, int min_x, int min_y, int max_x, int max_y)
{
	POOL;
	[W(window) setContentMinSize: NSMakeSize( min_x, min_y)];
	[W(window) setContentMaxSize: NSMakeSize(
		( max_x > 0) ? max_x : 1000000,
		( max_y > 0) ? max_y : 1000000)];
	[pool release];
}

void
prima_native_window_set_on_top( void * window, int on_top)
{
	POOL;
	[W(window) setLevel: on_top ? NSFloatingWindowLevel : NSNormalWindowLevel];
	[pool release];
}

void
prima_native_window_restack( void * window, void * behind, int top)
{
	POOL;
	if ( [W(window) isVisible]) {
		if ( behind)
			[W(window) orderWindow: NSWindowBelow relativeTo: [W(behind) windowNumber]];
		else if ( top)
			[W(window) orderFront: nil];
		else
			[W(window) orderBack: nil];
	}
	[pool release];
}

int
prima_native_is_japanese( void)
{
	POOL;
	int ret = 0;
	NSArray * languages = [NSLocale preferredLanguages];
	for ( NSUInteger i = 0; i < [languages count]; i++) {
		NSString * s = [languages objectAtIndex: i];
		if ( [s hasPrefix: @"ja"]) ret = 1;
		if ( ret || [s hasPrefix: @"zh"] || [s hasPrefix: @"ko"]) break;
	}
	[pool release];
	return ret;
}

void
prima_native_window_center( void * window)
{
	POOL;
	[W(window) center];
	[pool release];
}

void
prima_native_window_show( void * window, int show)
{
	POOL;
	if ( show) {
		[W(window) makeKeyAndOrderFront: nil];
		[NSApp activateIgnoringOtherApps: YES];
	} else
		[W(window) orderOut: nil];
	[pool release];
}

void
prima_native_window_activate( void * window)
{
	POOL;
	[W(window) makeKeyAndOrderFront: nil];
	[NSApp activateIgnoringOtherApps: YES];
	[pool release];
}

void
prima_native_window_focus( void * window)
{
	POOL;
	[W(window) makeKeyWindow];
	[pool release];
}

void
prima_native_window_move_input( void * window)
{
	POOL;
	[(PrimaView*)[W(window) contentView] moveMarkedText];
	[pool release];
}

void
prima_native_window_discard_input( void * window)
{
	POOL;
	[(PrimaView*)[W(window) contentView] discardMarkedText];
	[pool release];
}

int
prima_native_window_get_scale( void * window)
{
	POOL;
	int scale = ROUND( [W(window) backingScaleFactor]);
	[pool release];
#ifdef GNUSTEP
	/* to test how it is drawn on the monitors with high resolution */
	if ( getenv("PRIMA_TEST_SCALE")) scale = atoi( getenv("PRIMA_TEST_SCALE"));
#endif
	return ( scale < 1) ? 1 : scale;
}

void
prima_native_window_update( void * window)
{
	POOL;
	[[W(window) contentView] setNeedsDisplay: YES];
	[pool release];
}

}
