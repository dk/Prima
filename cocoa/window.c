/***********************************************************/
/*                                                         */
/*  Window management (cocoa)                              */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "Window.h"
#include "Application.h"

#define CASCADE 24

static int
get_style( Handle self)
{
	DEFXX;
	int style = 0;
	if ( XX-> border_icons & biTitleBar)   style |= nwTitled;
	if ( XX-> border_icons & biSystemMenu) style |= nwClosable;
	if ( XX-> border_icons & biMinimize)   style |= nwMinimizable;
	if ( XX-> flags. sizeable)             style |= nwSizeable;
	return style;
}

static void
set_native_bounds( Handle self)
{
	DEFXX;
	PWidget w = PWidget( self);
	/* 16384 is the default sizeMax */
	prima_native_window_set_bounds( XX-> window,
		w-> sizeMin. x, w-> sizeMin. y,
		( w-> sizeMax. x < 16384) ? w-> sizeMax. x : 0,
		( w-> sizeMax. y < 16384) ? w-> sizeMax. y : 0
	);
}

Bool
prima_window_sync_geometry( Handle self)
{
	DEFXX;
	NativeRect r = prima_native_window_get_rect( XX-> window);
	int scale    = prima_native_window_get_scale( XX-> window);
	Bool ok      = true, rescaled = XX-> own_canvas. image. data && scale != XX-> own_canvas. scale;

	protect_object( self);
	if ( r. x != XX-> origin. x || r. y != XX-> origin. y) {
		XX-> origin. x = r. x;
		XX-> origin. y = r. y;
		prima_send_cmMove( self);
		ok = PObject( self)-> stage != csDead;
	}
	if ( ok && ( r. width != XX-> size. x || r. height != XX-> size. y)) {
		Point old = XX-> size;
		XX-> size. x = r. width;
		XX-> size. y = r. height;
		PWidget( self)-> virtualSize = XX-> size;
		prima_send_cmSize( self, old);
		ok = PObject( self)-> stage != csDead;
		/* the canvas is to be resized, and its content will be lost */
		if ( ok ) prima_invalidate_tree( self, NULL);
	} else if ( ok && rescaled)
		prima_invalidate_tree( self, NULL);
	unprotect_object( self);

	return ok;
}

static Bool
move_window( Handle self, int x, int y, int width, int height)
{
	DEFXX;
	Bool ok;
	NativeRect r = { x, y, width, height };

	protect_object( self);
	/* AppKit sends notifications right from here, hold them until it is done */
	XX-> flags. setting_geometry = true;
	prima_native_window_set_rect( XX-> window, r);
	XX-> flags. setting_geometry = false;
	ok = prima_window_sync_geometry( self);
	unprotect_object( self);
	return ok;
}

Bool
apc_window_create( Handle self, Handle owner, int border_icons,
	int border_style, Bool task_list, int window_state,
	int on_top, Bool use_origin, Bool use_size, Bool layered
) {
	DEFXX;
	NativeRect r;
	NativeRect monitor;
	Point zero = {0,0};

	XX-> border_icons        = border_icons & biAll;
	XX-> flags. sizeable     = border_style == bsSizeable;
	XX-> flags. task_listed  = task_list;
	XX-> flags. layered      = layered;
	if ( on_top >= 0)
		XX-> flags. on_top   = on_top > 0;

	if ( XX-> window) {
		prima_native_window_set_style( XX-> window, get_style( self));
		prima_native_window_set_on_top( XX-> window, XX-> flags. on_top);
		return prima_window_sync_geometry( self);
	}

	XX-> type. drawable      = true;
	XX-> type. widget        = true;
	XX-> type. window        = true;
	XX-> owner               = prima_guts. application;
	XX-> flags. clip_owner   = false;
	XX-> flags. clip_by_children = true;
	XX-> flags. enabled      = true;
	XX-> cursor_size. x = XX-> cursor_size. y = 1;

	if ( prima_native_get_monitors( &monitor, 1) < 1) return false;
	r. x      = monitor. x + monitor. width  / 8;
	r. y      = monitor. y + monitor. height / 8;
	r. width  = monitor. width  * 3 / 4;
	r. height = monitor. height * 3 / 4;
	if ( !( XX-> window = prima_native_window_create(( void*) self, get_style( self), r)))
		return false;
	PComponent( self)-> handle = ( ApiHandle) XX-> window;
	list_add( &guts. windows, self);
	prima_native_window_set_on_top( XX-> window, XX-> flags. on_top);

	r = prima_native_window_get_rect( XX-> window);
	XX-> origin. x = r. x;
	XX-> origin. y = r. y;
	XX-> size. x   = r. width;
	XX-> size. y   = r. height;
	prima_send_cmSize( self, zero);

	return true;
}

/* in the center of the screen, but not exactly over another window */
static void
place_window( Handle self)
{
	DEFXX;
	int i;
	NativeRect r;

	prima_native_window_center( XX-> window);
	r = prima_native_window_get_rect( XX-> window);
	for ( i = 0; i < guts. windows. count; i++) {
		Handle h = list_at( &guts. windows, i);
		PDrawableSysData YY = X(h);
		int dx, dy;
		if ( h == self || !YY-> flags. visible) continue;
		dx = YY-> origin. x - r. x;
		dy = YY-> origin. y + YY-> size. y - r. y - r. height;
		if ( abs( dx) >= CASCADE || abs( dy) >= CASCADE) continue;
		r. x += CASCADE;
		r. y -= CASCADE;
		i = -1; /* check again all of them */
	}
	prima_native_window_set_rect( XX-> window, r);
}

Bool
prima_window_set_visible( Handle self, Bool visible)
{
	DEFXX;

	if ( XX-> flags. visible == visible) return true;
	XX-> flags. visible = visible;
	if ( visible && !XX-> flags. position_determined) {
		XX-> flags. setting_geometry = true;
		place_window( self);
		XX-> flags. setting_geometry = false;
		XX-> flags. position_determined = true;
		if ( !prima_window_sync_geometry( self)) return false;
	}
	XX-> flags. setting_geometry = true;
	prima_native_window_show( XX-> window, visible);
	XX-> flags. setting_geometry = false;
	if ( visible) {
		/* AppKit moves the window if it doesn't fit in the screen */
		if ( !prima_window_sync_geometry( self)) return false;
		prima_invalidate_tree( self, NULL);
	} else
		prima_input_forget( self);
	return prima_simple_message( self, visible ? cmShow : cmHide, false);
}

Bool
apc_window_activate( Handle self)
{
	if ( !self) return true;
	if ( !X(self)-> flags. visible) return true;
	if ( self != C_APPLICATION-> map_focus( prima_guts. application, self))
		return false;
	prima_native_window_activate( X(self)-> window);
	return true;
}

/* modality */

static Bool
start_modal( Handle self, Bool shared, Handle insert_before)
{
	DEFXX;
	Handle selectee;

	if ( guts. mouse_grab) apc_widget_set_capture( guts. mouse_grab, false, NULL_HANDLE);
	if (( XX-> preexec_focus = apc_widget_get_focused()))
		protect_object( XX-> preexec_focus);
	CWindow( self)-> exec_enter_proc( self, shared, insert_before);
	apc_widget_set_enabled( self, true);
	apc_widget_set_visible( self, true);
	apc_window_activate( self);
	selectee = CWindow( self)-> get_selectee( self);
	if ( selectee && selectee != self) Widget_selected( selectee, true, true);
	prima_simple_message( self, cmExecute, true);
	guts. modal_count++;
	return true;
}

Bool
apc_window_execute( Handle self, Handle insert_before)
{
	DEFXX;

	if ( !prima_guts. application) return false;

	XX-> flags. modal = true;
	if ( !start_modal( self, false, insert_before)) return false;

	protect_object( self);
	while ( prima_one_loop_round( WAIT_IF_NONE, true) && PObject( self)-> stage != csDead && XX-> flags. modal)
		;
	unprotect_object( self);
	return true;
}

Bool
apc_window_execute_shared( Handle self, Handle insert_before)
{
	return start_modal( self, true, insert_before);
}

Bool
apc_window_end_modal( Handle self)
{
	DEFXX;
	Handle modal, old, owner = PWindow( self)-> owner;

	XX-> flags. modal = false;
	CWindow( self)-> exec_leave_proc( self);
	apc_widget_set_visible( self, false);
	if ( prima_guts. application) {
		modal = C_APPLICATION-> popup_modal( prima_guts. application);
		if ( !modal && owner)
			CWidget( owner)-> set_selected( owner, true);
		if (( old = XX-> preexec_focus)) {
			if ( PWidget( old)-> stage == csNormal)
				CWidget( old)-> set_focused( old, true);
			unprotect_object( old);
			XX-> preexec_focus = NULL_HANDLE;
		}
	}
	if ( guts. modal_count > 0) guts. modal_count--;
	return true;
}

Bool
apc_window_is_active( Handle self)
{
	return guts. active == self;
}

Handle
apc_window_get_active( void)
{
	return guts. active;
}

Bool
apc_window_close( Handle self)
{
	return prima_simple_message( self, cmClose, true);
}

int
apc_window_get_border_icons( Handle self)
{
	return X(self)-> border_icons;
}

int
apc_window_get_border_style( Handle self)
{
	return X(self)-> flags. sizeable ? bsSizeable : bsDialog;
}

ApiHandle
apc_window_get_client_handle( Handle self)
{
	return ( ApiHandle) X(self)-> window;
}

Point
apc_window_get_client_pos( Handle self)
{
	return X(self)-> origin;
}

Point
apc_window_get_client_size( Handle self)
{
	return X(self)-> size;
}

Bool
apc_window_get_on_top( Handle self)
{
	return X(self)-> flags. on_top;
}

Bool
apc_window_get_task_listed( Handle self)
{
	return X(self)-> flags. task_listed;
}

Bool
apc_window_set_caption( Handle self, const char * caption, Bool utf8)
{
	prima_native_window_set_title( X(self)-> window, caption);
	return true;
}

/* Images and menus are for the later stages */
Bool
apc_window_set_effects( Handle self, HV* effects)
{
	return true;
}

Bool
apc_window_set_client_pos( Handle self, int x, int y)
{
	DEFXX;
	XX-> flags. position_determined = true;
	if ( x == XX-> origin. x && y == XX-> origin. y) return true;
	return move_window( self, x, y, XX-> size. x, XX-> size. y);
}

Bool
apc_window_set_client_size( Handle self, int width, int height)
{
	DEFXX;
	Point sz = prima_constrain_size( self, width, height);
	if ( sz. x < 1) sz. x = 1;
	if ( sz. y < 1) sz. y = 1;
	if ( sz. x == XX-> size. x && sz. y == XX-> size. y) return true;
	return move_window( self, XX-> origin. x, XX-> origin. y, sz. x, sz. y);
}

Bool
apc_window_set_client_rect( Handle self, int x, int y, int width, int height)
{
	DEFXX;
	Point sz = prima_constrain_size( self, width, height);
	if ( sz. x < 1) sz. x = 1;
	if ( sz. y < 1) sz. y = 1;
	XX-> flags. position_determined = true;
	if (
		x == XX-> origin. x && y == XX-> origin. y &&
		sz. x == XX-> size. x && sz. y == XX-> size. y
	) return true;
	return move_window( self, x, y, sz. x, sz. y);
}

Bool
apc_widget_set_size_bounds( Handle self, Point min, Point max)
{
	if ( X(self)-> window) set_native_bounds( self);
	return true;
}
