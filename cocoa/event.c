/***********************************************************/
/*                                                         */
/*  Mouse, keyboard, focus, and cursor (cocoa)             */
/*                                                         */
/*  AppKit reports the events for the toplevels only, and  */
/*  while it is inside its own functions. The events are   */
/*  remembered, and are sent to the widgets later, when    */
/*  these are free to throw exceptions, to start modal     */
/*  loops, and to destroy the windows.                     */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "Application.h"
#include "AbstractMenu.h"
#include "Window.h"

#define WHEEL_DELTA       120
/* that many points on a trackpad are same as one step of a wheel */
#define POINTS_PER_STEP   10
#define CLICK_TIME        0.5
#define CURSOR_TIMEOUT    500

/* in addition to these in native.h */
#define neActivate        100
#define neDeactivate      101

typedef struct InputEvent {
	NativeEvent event;
	TAILQ_ENTRY(InputEvent) link;
} InputEvent;

static TAILQ_HEAD(InputQueue,InputEvent) queue = TAILQ_HEAD_INITIALIZER( queue);

/* the widget that got the press, gets everything until all buttons are released */
static Handle mouse_press = NULL_HANDLE;

/* Control with the left button is the right button */
static Bool   left_is_right = false;

static double wheel_rest = 0;

void
prima_cocoa_input( NativeEvent * e)
{
	InputEvent * i, * last = TAILQ_LAST( &queue, InputQueue);
	Handle self = ( Handle) e-> owner;

	if ( PObject( self)-> stage > csNormal || !prima_guts. application) return;

	/* only the last position matters */
	if (
		last && e-> type == neMouseMove && last-> event. type == neMouseMove &&
		last-> event. owner == e-> owner && last-> event. modifiers == e-> modifiers &&
		last-> event. button == e-> button
	) {
		last-> event = *e;
		return;
	}
	if ( !( i = malloc( sizeof( InputEvent)))) return;
	i-> event = *e;
	TAILQ_INSERT_TAIL( &queue, i, link);
}

void
prima_input_activate( Handle self, Bool active)
{
	NativeEvent e;
	if ( active)
		guts. active = self;
	else if ( guts. active == self)
		guts. active = NULL_HANDLE;
	bzero( &e, sizeof( e));
	e. owner = ( void*) self;
	e. type  = active ? neActivate : neDeactivate;
	prima_cocoa_input( &e);
	prima_menubar_changed();
}

void
prima_input_forget( Handle self)
{
	InputEvent *i, *next;

	if ( guts. mouse_owner == self) guts. mouse_owner = NULL_HANDLE;
	if ( guts. mouse_grab  == self) guts. mouse_grab  = NULL_HANDLE;
	if ( mouse_press       == self) mouse_press       = NULL_HANDLE;
	if ( guts. last_button_event. self == self) guts. last_button_event. self = NULL_HANDLE;
	if ( PObject( self)-> stage <= csNormal) return;
	for ( i = TAILQ_FIRST( &queue); i; i = next) {
		next = TAILQ_NEXT( i, link);
		if (( Handle) i-> event. owner != self) continue;
		TAILQ_REMOVE( &queue, i, link);
		free( i);
	}
}

/* same as in unix/event.c */
Bool
prima_is_input_disabled( Handle self)
{
	Handle horizon = prima_guts. application;

	if ( guts. modal_count > 0) {
		horizon = C_APPLICATION-> map_focus( prima_guts. application, self);
		if ( self == horizon) return !X(self)-> flags. enabled;
	}
	while ( self && self != horizon && self != prima_guts. application) {
		if ( !X(self)-> flags. enabled) return true;
		self = PWidget( self)-> owner;
	}
	return self && self != horizon;
}

Handle
prima_find_widget( Handle self, Point * p)
{
	int i;
	while ( 1) {
		List * l = &X(self)-> children;
		Handle found = NULL_HANDLE;
		for ( i = l-> count - 1; i >= 0; i--) {
			Handle c = list_at( l, i);
			PDrawableSysData XX = X(c);
			int x = p-> x - XX-> origin. x, y = p-> y - XX-> origin. y;
			if (
				!XX-> flags. visible ||
				x < 0 || y < 0 || x >= XX-> size. x || y >= XX-> size. y ||
				( XX-> shape && !img_point_in_region( x, y, XX-> shape))
			) continue;
			p-> x = x;
			p-> y = y;
			found = c;
			break;
		}
		if ( !found) return self;
		self = found;
	}
}

Handle
apc_application_get_widget_from_point( Handle self, Point point)
{
	int i;
	for ( i = guts. windows. count - 1; i >= 0; i--) {
		Handle w = list_at( &guts. windows, i);
		PDrawableSysData XX = X(w);
		Point p = { point. x - XX-> origin. x, point. y - XX-> origin. y };
		if (
			XX-> flags. visible &&
			p. x >= 0 && p. y >= 0 && p. x < XX-> size. x && p. y < XX-> size. y
		) return prima_find_widget( w, &p);
	}
	return NULL_HANDLE;
}

static int
get_modifiers( int m)
{
	return
		(( m & nkShift)                  ? kmShift : 0) |
		(( m & ( nkControl | nkCommand)) ? kmCtrl  : 0) |
		(( m & nkOption)                 ? kmAlt   : 0);
}

/* from the button number that AppKit uses */
static int
get_button( int n)
{
	switch ( n) {
	case 0:  return mb1;
	case 1:  return mb3;
	case 2:  return mb2;
	default: return ( n < 14) ? ( mb1 << ( n + 2)) : 0; /* mb4..mb7 are wheels on X11 */
	}
}

static Bool
send_mouse( Handle self, int cmd, Point p, int button, int mod, int nth)
{
	Event e;
	bzero( &e, sizeof( e));
	e. cmd         = cmd;
	e. gen. source = self;
	e. pos. where  = p;
	e. pos. button = button;
	e. pos. mod    = mod;
	e. pos. nth    = nth;
	return apc_message( self, &e, false);
}

/* p is in coordinates of the window */
static void
set_mouse_owner( Handle window, Handle self, Point p, int mod)
{
	Handle old = guts. mouse_owner;
	if ( old == self) return;
	guts. mouse_owner = self;
	if ( old && PObject( old)-> stage == csNormal) {
		Point q = p;
		apc_widget_map_points( window, true, 1, &q);
		apc_widget_map_points( old, false, 1, &q);
		send_mouse( old, cmMouseLeave, q, 0, mod, 0);
	}
	if ( self && guts. mouse_owner == self) {
		Point q = p;
		apc_widget_map_points( window, true, 1, &q);
		apc_widget_map_points( self, false, 1, &q);
		send_mouse( self, cmMouseEnter, q, 0, mod, 0);
	}
}

static void
handle_mouse( Handle window, NativeEvent * n)
{
	Point p = { n-> x, n-> y }, w = p;
	Handle self, target;
	int button = 0, mod = get_modifiers( n-> modifiers);
	Bool grabbed, twice;

	if ( n-> type == neMouseDown || n-> type == neMouseUp) {
		if ( n-> button == 0) {
			if ( n-> type == neMouseDown)
				left_is_right = ( n-> modifiers & nkControl) != 0;
			button = left_is_right ? mb3 : mb1;
			if ( left_is_right) mod &= ~kmCtrl;
			if ( n-> type == neMouseUp) left_is_right = false;
		} else if (( button = get_button( n-> button)) == 0)
			return;
	}

	/* a release can get lost, if it happens inside AppKit's own loops */
	if ( n-> type == neMouseMove && n-> button < 0) {
		guts. mouse_buttons = 0;
		mouse_press = NULL_HANDLE;
	}

	self = prima_find_widget( window, &p);
	if ( n-> type == neMouseExit || p. x < 0 || p. y < 0 || p. x >= X(self)-> size. x || p. y >= X(self)-> size. y)
		self = NULL_HANDLE;

	target  = guts. mouse_grab ? guts. mouse_grab : mouse_press;
	grabbed = target != NULL_HANDLE;
	if ( !grabbed) {
		target = self;
		if ( target) protect_object( target);
		set_mouse_owner( window, self, w, mod);
		if ( target) unprotect_object( target);
		if ( target && guts. mouse_owner != target) return; /* gone */
	} else {
		p = w;
		apc_widget_map_points( window, true, 1, &p);
		apc_widget_map_points( target, false, 1, &p);
	}

	mod |= guts. mouse_buttons;
	if ( n-> type == neMouseDown) guts. mouse_buttons |= button;
	if ( n-> type == neMouseUp)   guts. mouse_buttons &= ~button;
	if ( guts. mouse_buttons == 0) mouse_press = NULL_HANDLE;
	if ( !target || n-> type == neMouseExit) return;

	if ( prima_is_input_disabled( target)) {
		if ( n-> type == neMouseDown) {
			apc_beep( mbWarning);
			/* the modal window is to be seen */
			C_APPLICATION-> popup_modal( prima_guts. application);
		}
		return;
	}

	protect_object( target);
	switch ( n-> type) {
	case neMouseMove:
		send_mouse( target, cmMouseMove, p, 0, mod, 0);
		break;

	case neMouseDown:
		if ( !mouse_press) mouse_press = target;
		twice =
			guts. last_button_event. type   == neMouseUp &&
			guts. last_button_event. self   == target &&
			guts. last_button_event. button == button &&
			n-> time - guts. last_button_event. time <= CLICK_TIME;
		guts. last_button_event. type   = neMouseDown;
		guts. last_button_event. self   = target;
		guts. last_button_event. button = button;
		guts. last_button_event. time   = n-> time;
		if ( twice)
			send_mouse( target, cmMouseClick, p, button, mod, ++guts. click_count);
		else {
			guts. click_count = 0;
			send_mouse( target, cmMouseDown, p, button, mod, 0);
		}
		break;

	case neMouseUp:
		twice =
			guts. last_button_event. type   == neMouseDown &&
			guts. last_button_event. self   == target &&
			guts. last_button_event. button == button &&
			n-> time - guts. last_button_event. time <= CLICK_TIME;
		guts. last_button_event. type   = neMouseUp;
		guts. last_button_event. self   = target;
		guts. last_button_event. button = button;
		guts. last_button_event. time   = n-> time;
		if ( !send_mouse( target, cmMouseUp, p, button, mod, 0)) break;
		if ( !twice) break;
		if ( guts. click_count == 0) {
			guts. click_count = 1;
			if ( !send_mouse( target, cmMouseClick, p, button, mod, 0)) break;
		}
		if ( button == mbRight) {
			Event e;
			bzero( &e, sizeof( e));
			e. cmd         = cmPopup;
			e. gen. source = target;
			e. gen. B      = true;
			e. gen. P      = p;
			apc_message( target, &e, false);
		}
		break;

	case neWheel: {
		int steps;
		if ( n-> precise) {
			if (( n-> dy > 0) != ( wheel_rest > 0)) wheel_rest = 0;
			wheel_rest += n-> dy;
			steps       = wheel_rest / POINTS_PER_STEP;
			wheel_rest -= steps * POINTS_PER_STEP;
		} else {
			steps = floor( fabs( n-> dy) + .5);
			if ( steps == 0 && n-> dy != 0) steps = 1;
			if ( n-> dy < 0) steps = -steps;
		}
		if ( steps != 0)
			send_mouse( target, cmMouseWheel, p, steps * WHEEL_DELTA, mod, 0);
		break;
	}}
	unprotect_object( target);
}

/* what AppKit gives for the keys that are not characters */
static struct { unsigned int from; int to; } keys[] = {
	{ 0x03,   kbEnter     }, { 0x09,   kbTab       }, { 0x0a,   kbLinefeed  },
	{ 0x0d,   kbEnter     }, { 0x19,   kbTab       }, { 0x1b,   kbEsc       },
	{ 0x20,   kbSpace     }, { 0x7f,   kbBackspace }, { 0x08,   kbBackspace },
	{ 0xF700, kbUp        }, { 0xF701, kbDown      }, { 0xF702, kbLeft      },
	{ 0xF703, kbRight     }, { 0xF727, kbInsert    }, { 0xF728, kbDelete    },
	{ 0xF729, kbHome      }, { 0xF72A, kbBegin     }, { 0xF72B, kbEnd       },
	{ 0xF72C, kbPgUp      }, { 0xF72D, kbPgDn      }, { 0xF72E, kbPrintScr  },
	{ 0xF72F, kbScrollLock}, { 0xF730, kbPause     }, { 0xF735, kbMenu      },
	{ 0xF746, kbHelp      }
};

unsigned int
prima_get_native_key( int key)
{
	int i;
	key &= kbCodeMask;
	if ( key == kbBackspace) return 0x08;
	if ( key == kbEnter)     return 0x0d;
	if ( key >= kbF1 && key <= kbF30) return 0xF704 + ( key - kbF1) / ( kbF2 - kbF1);
	for ( i = 0; i < sizeof( keys) / sizeof( keys[0]); i++)
		if ( keys[i]. to == key) return keys[i]. from;
	return 0;
}

static int
key_from_char( unsigned int c)
{
	int i;
	if ( c >= 0xF704 && c < 0xF704 + 30) return kbF1 + ( c - 0xF704) * ( kbF2 - kbF1);
	for ( i = 0; i < sizeof( keys) / sizeof( keys[0]); i++)
		if ( keys[i]. from == c) return keys[i]. to;
	return kbNoKey;
}

static void
handle_key( Handle window, NativeEvent * n)
{
	Event e;
	Point offset;
	unsigned int c;
	Handle self = guts. focused;

	if ( !self || prima_get_toplevel( self, &offset) != window) self = window;
	if ( prima_is_input_disabled( self)) {
		if ( n-> type == neKeyDown) apc_beep( mbWarning);
		return;
	}

	bzero( &e, sizeof( e));
	e. cmd         = ( n-> type == neKeyDown) ? cmKeyDown : cmKeyUp;
	e. gen. source = self;
	e. key. mod    = get_modifiers( n-> modifiers);
	e. key. repeat = 1;

	/* Control changes the character on its own, Command does not. */
	c = ( n-> modifiers & ( nkControl | nkCommand)) ? n-> raw_code : n-> code;
	e. key. key = key_from_char( c);
	if ( e. key. key != kbNoKey) {
		switch ( e. key. key) {
		case kbEnter:     c = 13; break;
		case kbTab:       c = 9;  break;
		case kbBackspace: c = 8;  break;
		}
		if ( c >= 0xF700) c = 0;
	} else if ( e. key. mod & kmCtrl) {
		if ( c < 0x80 && isalpha( c)) c = toupper( c) - '@';
	}
	e. key. code = c;
	if ( c == 0 && e. key. key == kbNoKey) return;
	if ( c > 0 && P_APPLICATION-> wantUnicodeInput) e. key. mod |= kmUnicode;

	Edebug("event: key %x code %x mod %x", e. key. key, e. key. code, e. key. mod);
	apc_message( self, &e, false);
}

static void
handle_activation( Handle self, Bool active)
{
	Point offset;
	Handle focused = guts. focused;
	Bool mine = focused && prima_get_toplevel( focused, &offset) == self;

	protect_object( self);
	if ( active) {
		if ( guts. active != self) goto EXIT; /* not anymore */
		if ( C_APPLICATION-> map_focus( prima_guts. application, self) != self) {
			C_APPLICATION-> popup_modal( prima_guts. application);
			goto EXIT;
		}
		if ( !prima_simple_message( self, cmActivate, false)) goto EXIT;
		if ( !mine && guts. focused == focused) {
			guts. focused = self;
			if ( !prima_simple_message( self, cmReceiveFocus, false)) goto EXIT;
			/* pass the focus on to the widget that had it before, or to the first one */
			if ( guts. active == self && guts. focused == self)
				Widget_selected( self, true, true);
			if ( PObject( self)-> stage == csDead) goto EXIT;
		}
		if ( guts. focused) prima_cursor_update( guts. focused);
	} else {
		if ( mine && guts. active != self) {
			prima_cursor_update( focused);
			guts. focused = NULL_HANDLE;
			prima_simple_message( focused, cmReleaseFocus, false);
			if ( PObject( self)-> stage == csDead) goto EXIT;
		}
		prima_simple_message( self, cmDeactivate, false);
	}
EXIT:
	unprotect_object( self);
}

int
prima_process_input( void)
{
	InputEvent *i;
	int events = 0;

	while ( prima_guts. application && ( i = TAILQ_FIRST( &queue)) != NULL) {
		NativeEvent n = i-> event;
		Handle self = ( Handle) n. owner;

		if ( PObject( self)-> stage < csNormal) break; /* not yet there */
		TAILQ_REMOVE( &queue, i, link);
		free( i);
		if ( PObject( self)-> stage > csNormal) continue;

		protect_object( self);
		switch ( n. type) {
		case neActivate:
		case neDeactivate:
			handle_activation( self, n. type == neActivate);
			break;
		case neMenu:
			CAbstractMenu( self)-> sub_call_id( self, n. key);
			break;
		case neKeyDown:
		case neKeyUp:
			handle_key( self, &n);
			break;
		default:
			handle_mouse( self, &n);
		}
		unprotect_object( self);
		prima_cocoa_check_raise();
		if ( ++events > 100) break;
	}
	return events;
}

/* capture */

Bool
apc_widget_is_captured( Handle self)
{
	return guts. mouse_grab == self;
}

Bool
apc_widget_set_capture( Handle self, Bool capture, Handle confineTo)
{
	if ( capture)
		guts. mouse_grab = self;
	else if ( guts. mouse_grab == self)
		guts. mouse_grab = NULL_HANDLE;
	return true;
}

/* pointer */

Point
apc_pointer_get_pos( Handle self)
{
	Point p = {0,0};
	if ( guts. has_screen) prima_native_get_pointer( &p.x, &p.y);
	return p;
}

Bool
apc_pointer_set_pos( Handle self, int x, int y)
{
	if ( guts. has_screen) prima_native_set_pointer( x, y);
	return true;
}

int
apc_pointer_get_state( Handle self)
{
	int i, m = guts. has_screen ? prima_native_get_buttons() : 0, ret = guts. mouse_buttons;
	for ( i = 0; i < 14; i++)
		if ( m & ( 1 << i)) ret |= get_button( i);
	return ret;
}

int
apc_kbd_get_state( Handle self)
{
	return guts. has_screen ? get_modifiers( prima_native_get_modifiers()) : 0;
}

/* cursor; see also prima_cocoa_get_surface */

static void
show_cursor( Bool on)
{
	Point offset;
	Handle top;
	guts. cursor_shown = on;
	if ( guts. focused && ( top = prima_get_toplevel( guts. focused, &offset)))
		prima_native_window_update( X(top)-> window);
}

Bool
prima_cursor_get_rect( Handle toplevel, Rect * r)
{
	Point offset;
	PDrawableSysData XX;
	int s;

	if ( !guts. focused) return false;
	XX = X( guts. focused);
	if ( !XX-> flags. cursor_visible || !apc_widget_is_showing( guts. focused)) return false;
	if ( prima_get_toplevel( guts. focused, &offset) != toplevel) return false;
	if ( guts. active != toplevel) return false;

	r-> left   = XX-> cursor_pos. x;
	r-> bottom = XX-> cursor_pos. y;
	r-> right  = r-> left   + XX-> cursor_size. x;
	r-> top    = r-> bottom + XX-> cursor_size. y;
	if ( r-> left   < 0) r-> left   = 0;
	if ( r-> bottom < 0) r-> bottom = 0;
	if ( r-> right  > XX-> size. x) r-> right = XX-> size. x;
	if ( r-> top    > XX-> size. y) r-> top   = XX-> size. y;
	if ( r-> left >= r-> right || r-> bottom >= r-> top) return false;

	s = X(toplevel)-> own_canvas. scale;
	r-> left   = ( r-> left   + offset. x) * s;
	r-> bottom = ( r-> bottom + offset. y) * s;
	r-> right  = ( r-> right  + offset. x) * s;
	r-> top    = ( r-> top    + offset. y) * s;
	return true;
}

int
prima_cocoa_get_text_cursor( void * owner, NativeTextCursor * cursor)
{
	Point offset;
	Handle self = guts. focused;
	PDrawableSysData XX;

	/* widgets that accept text show the cursor */
	if ( !self || PObject( self)-> stage != csNormal) return 0;
	XX = X(self);
	if ( !XX-> flags. cursor_visible || !apc_widget_is_showing( self)) return 0;
	if ( prima_get_toplevel( self, &offset) != ( Handle) owner) return 0;
	if ( prima_is_input_disabled( self)) return 0;
	if ( cursor) {
		cursor-> rect. x      = XX-> cursor_pos. x + offset. x;
		cursor-> rect. y      = XX-> cursor_pos. y + offset. y;
		cursor-> rect. width  = XX-> cursor_size. x;
		cursor-> rect. height = XX-> cursor_size. y;
		strlcpy( cursor-> font_name, PWidget( self)-> font. name, sizeof( cursor-> font_name));
		cursor-> font_size    = PWidget( self)-> font. size * COCOA_RESOLUTION / 72.0;
	}
	return 1;
}

void
prima_cursor_update( Handle self)
{
	if ( guts. focused != self) return;
	if ( X(self)-> flags. cursor_visible) {
		show_cursor( true);
		apc_timer_set_timeout( CURSOR_TIMER, CURSOR_TIMEOUT);
		apc_timer_start( CURSOR_TIMER);
	} else {
		show_cursor( false);
		apc_timer_stop( CURSOR_TIMER);
	}
}

void
prima_cursor_tick( void)
{
	if ( guts. focused && X( guts. focused)-> flags. cursor_visible)
		show_cursor( !guts. cursor_shown);
	else
		apc_timer_stop( CURSOR_TIMER);
}

Bool
apc_cursor_set_pos( Handle self, int x, int y)
{
	DEFXX;
	XX-> cursor_pos. x = x;
	XX-> cursor_pos. y = y;
	prima_cursor_update( self);
	if ( guts. focused == self) {
		Point offset;
		Handle top = prima_get_toplevel( self, &offset);
		if ( top) prima_native_window_move_input( X(top)-> window);
	}
	return true;
}

Bool
apc_cursor_set_size( Handle self, int x, int y)
{
	DEFXX;
	XX-> cursor_size. x = ( x < 1) ? 1 : x;
	XX-> cursor_size. y = ( y < 1) ? 1 : y;
	prima_cursor_update( self);
	return true;
}

Bool
apc_cursor_set_visible( Handle self, Bool visible)
{
	DEFXX;
	if ( XX-> flags. cursor_visible == visible) return true;
	XX-> flags. cursor_visible = visible;
	prima_cursor_update( self);
	return true;
}

Point
apc_cursor_get_pos( Handle self)
{
	return X(self)-> cursor_pos;
}

Point
apc_cursor_get_size( Handle self)
{
	return X(self)-> cursor_size;
}

Bool
apc_cursor_get_visible( Handle self)
{
	return X(self)-> flags. cursor_visible;
}
