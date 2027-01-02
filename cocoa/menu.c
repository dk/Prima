/***********************************************************/
/*                                                         */
/*  Menus (cocoa)                                          */
/*                                                         */
/*  These are native. A popup is built each time before it */
/*  is shown. The menu of the active window is on the menu */
/*  bar on the top of the screen, and each of its submenus */
/*  is built when it is opened. So there is nothing to do  */
/*  when an item changes, except for the menu bar itself.  */
/*                                                         */
/*  Fonts and colors of the menus are not used. The items  */
/*  that are drawn by the program are shown as texts.      */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "cocoa/native.h"
#include "Application.h"
#include "AbstractMenu.h"
#include "Popup.h"
#include "Window.h"

#define TREE(menu) (((PAbstractMenu)( menu))-> tree)

static struct {
	Handle self;
	Point  pos;
} popup = { NULL_HANDLE };

static Handle menubar         = NULL_HANDLE; /* what is on the menu bar */
static Bool   menubar_changed = true;

static PMenuItemReg
find_item( PMenuItemReg m, int id)
{
	for ( ; m; m = m-> next) {
		PMenuItemReg found;
		if ( m-> id == id) return m;
		if ( m-> down && ( found = find_item( m-> down, id))) return found;
	}
	return NULL;
}

/* returns false if either the menu or its owner is destroyed */
static Bool
send_command( Handle self, int cmd, int id)
{
	Event ev;
	Handle owner = PComponent( self)-> owner;
	bzero( &ev, sizeof( ev));
	ev. cmd    = cmd;
	ev. gen. H = self;
	ev. gen. i = id;
	CComponent( owner)-> message( owner, &ev);
	return PObject( owner)-> stage == csNormal && PObject( self)-> stage == csNormal;
}

/* The program can change a submenu when is told that it is about to be opened. Tell
	about all of them at once, so there will be no need to do it from inside AppKit. */
static Bool
announce_submenus( Handle self, int parent)
{
	int i;
	Bool ok = true;
	List ids;
	PMenuItemReg m = TREE( self);

	if ( parent != 0) {
		if ( !( m = find_item( m, parent))) return true;
		m = m-> down;
	}
	list_create( &ids, 16, 16);
	for ( ; m; m = m-> next)
		if ( m-> down && !m-> flags. disabled) list_add( &ids, ( Handle) m-> id);
	for ( i = 0; ok && i < ids. count; i++) {
		int id = ( int) ids. items[i];
		ok = send_command( self, cmMenu, id) && announce_submenus( self, id);
	}
	list_destroy( &ids);
	return ok;
}

/* in utf8, to be freed. ~x is an underlined character, there are no such in native menus; ~~ is ~ */
static char *
copy_text( const char * text, Bool is_utf8, Bool tildas)
{
	char * ret, * dst;
	if ( !text || !( ret = dst = malloc( strlen( text) * 2 + 1))) return NULL;
	for ( ; *text; text++) {
		Byte c = *text;
		if ( tildas && c == '~' && text[1]) c = *(++text);
		if ( c < 0x80 || is_utf8)
			*(dst++) = c;
		else {
			*(dst++) = 0xc0 | ( c >> 6);
			*(dst++) = 0x80 | ( c & 0x3f);
		}
	}
	*dst = 0;
	return ret;
}

/* false if there is no such key in native menus */
static Bool
read_key( int key, NativeMenuItem * item)
{
	unsigned int c;
	if ( key == kbNoKey || key == 0) return false;
	if (( key & kbCodeMask) != 0 && ( key & kbCodeMask) != kbNoKey)
		c = prima_get_native_key( key);
	else {
		c = key & kbCharMask;
		if ( c > 0 && c < 27) c += 'a' - 1;
		else if ( c < 0x80)   c = tolower( c);
	}
	if ( c == 0) return false;
	item-> key       = c;
	/* same as when pressed, see get_modifiers() in event.c */
	item-> modifiers =
		(( key & kmShift) ? nkShift   : 0) |
		(( key & kmCtrl)  ? nkCommand : 0) |
		(( key & kmAlt)   ? nkOption  : 0);
	return true;
}

/* with lazy set, submenus will be filled when opened */
static void
build_menu( Handle self, PMenuItemReg m, void * menu, Bool lazy)
{
	for ( ; m; m = m-> next) {
		NativeMenuItem item;
		NativeSurface image;
		Handle bitmap = m-> bitmap ? m-> bitmap : m-> icon;
		char * text, * accel = NULL;
		void * submenu = NULL;

		/* divides the left and the right part of the menu bar in other systems */
		if ( m-> flags. divider && m-> flags. rightAdjust) continue;

		bzero( &item, sizeof( item));
		item. id    = m-> id;
		item. flags =
			( m-> flags. divider  ? nmDivider  : 0) |
			( m-> flags. checked  ? nmChecked  : 0) |
			( m-> flags. disabled ? nmDisabled : 0);
		if ( m-> text)
			text = copy_text( m-> text, m-> flags. utf8_text, true);
		else if ( !m-> bitmap)
			text = copy_text( m-> variable, m-> flags. utf8_variable, false);
		else
			text = NULL;
		if ( !m-> down && !read_key( m-> key, &item) && m-> accel && *m-> accel && text) {
			/* the key is not known, show what there is */
			if (( accel = copy_text( m-> accel, m-> flags. utf8_accel, false))) {
				int l = strlen( text) + strlen( accel) + 8;
				char * both = malloc( l);
				if ( both) {
					snprintf( both, l, "%s   %s", text, accel);
					free( text);
					text = both;
				}
				free( accel);
			}
		}
		item. text = text;
		if ( bitmap && PObject( bitmap)-> stage < csDead) {
			Bool has_alpha;
			if ( prima_image_to_surface( bitmap, &image, &has_alpha)) {
				item. image     = &image;
				item. has_alpha = has_alpha;
			}
		}
		if ( m-> down && ( submenu = prima_native_menu_create(( void*) self, m-> id, lazy)) && !lazy)
			build_menu( self, m-> down, submenu, false);
		prima_native_menu_add( menu, &item, submenu);
		free( text);
		if ( item. image) free( image. data);
	}
}

/* a submenu of the menu bar is about to be shown */
void
prima_cocoa_menu_fill( void * owner, int id, void * menu)
{
	Handle self = ( Handle) owner;
	PMenuItemReg m;
	Bool flag;

	if ( !prima_guts. application || self != menubar || PObject( self)-> stage != csNormal) return;

	protect_object( self);
	guts. callback_level++;
	flag = exception_block( true);
	if (
		send_command( self, cmMenu, id) &&
		announce_submenus( self, id) &&
		( m = find_item( TREE( self), id))
	)
		build_menu( self, m-> down, menu, false);
	exception_block( flag);
	guts. callback_level--;
	unprotect_object( self);
}

static void
show_popup( void)
{
	void * menu;
	Handle self = popup. self;

	popup. self = NULL_HANDLE;
	if ( PObject( self)-> stage != csNormal) return;
	protect_object( self);
	if (
		send_command( self, cmMenuEnter, 0) &&
		announce_submenus( self, 0) &&
		TREE( self) &&
		( menu = prima_native_menu_create(( void*) self, 0, false))
	) {
		build_menu( self, TREE( self), menu, false);
		prima_native_menu_popup( menu, popup. pos. x, popup. pos. y);
		prima_native_menu_destroy( menu);
		if ( PObject( self)-> stage == csNormal)
			send_command( self, cmMenuLeave, 0);
	}
	unprotect_object( self);
	prima_cocoa_check_raise();
}

static void
update_menubar( void)
{
	void * menu = NULL;

	/* leave it as it is when the whole program is not active */
	if ( !guts. active) return;
	menubar_changed = false;
	menubar = PWindow( guts. active)-> menu;
	if ( menubar && PObject( menubar)-> stage != csNormal) menubar = NULL_HANDLE;
	if ( menubar && ( menu = prima_native_menu_create(( void*) menubar, 0, false)))
		build_menu( menubar, TREE( menubar), menu, true);
	prima_native_menubar_set( menu);
}

int
prima_process_menus( void)
{
	if ( guts. callback_level > 0 || !guts. has_screen) return 0;
	if ( menubar_changed) update_menubar();
	if ( !popup. self) return 0;
	show_popup();
	return 1;
}

void
prima_menubar_changed( void)
{
	menubar_changed = true;
}

/* apc */

Bool
apc_window_set_menu( Handle self, Handle menu)
{
	if ( guts. active == self) prima_menubar_changed();
	return true;
}

Bool
apc_menu_create( Handle self, Handle owner)
{
	return true;
}

Bool
apc_menu_destroy( Handle self)
{
	if ( popup. self == self) popup. self = NULL_HANDLE;
	if ( menubar == self) {
		menubar = NULL_HANDLE;
		prima_menubar_changed();
	}
	prima_input_forget( self);
	return true;
}

/* only the top level of the menu bar is not built each time */
static Bool
changed( Handle self)
{
	if ( menubar == self) prima_menubar_changed();
	return true;
}

Bool
apc_menu_update( Handle self, PMenuItemReg oldBranch, PMenuItemReg newBranch)
{
	return changed( self);
}

#define ITEM(name) Bool name( Handle self, PMenuItemReg m) { return changed( self); }

ITEM( apc_menu_item_delete)
ITEM( apc_menu_item_set_accel)
ITEM( apc_menu_item_set_autotoggle)
ITEM( apc_menu_item_set_check)
ITEM( apc_menu_item_set_enabled)
ITEM( apc_menu_item_set_icon)
ITEM( apc_menu_item_set_image)
ITEM( apc_menu_item_set_key)
ITEM( apc_menu_item_set_text)

Bool
apc_menu_item_begin_paint( Handle self, PEvent event)
{
	return false;
}

Bool
apc_menu_item_end_paint( Handle self, PEvent event)
{
	return false;
}

Color
apc_menu_get_color( Handle self, int index)
{
	static Color colors[] = {
		clNormalText, clNormal, clHiliteText, clHilite,
		clDisabledText, clDisabled, clLight3DColor, clDark3DColor
	};
	if ( index < 0 || index > ciMaxId) return clInvalid;
	return prima_map_color( colors[ index] | wcMenu);
}

Bool
apc_menu_set_color( Handle self, Color color, int index)
{
	return true;
}

PFont
apc_menu_get_font( Handle self, PFont font)
{
	return apc_menu_default_font( font);
}

Bool
apc_menu_set_font( Handle self, PFont font)
{
	return true;
}

ApiHandle
apc_menu_get_handle( Handle self)
{
	return NULL_HANDLE;
}

Bool
apc_popup_create( Handle self, Handle owner)
{
	return true;
}

/* returns at once, same as in the other systems; the menu is shown from the event loop */
Bool
apc_popup( Handle self, int x, int y, Rect * anchor)
{
	Point p = { x, y };

	if ( !guts. has_screen || !TREE( self)) return false;
	/* the anchor is not to be covered; the menu goes under it */
	if ( anchor-> left != 0 || anchor-> right != 0 || anchor-> top != 0 || anchor-> bottom != 0) {
		if ( p. x > anchor-> left)   p. x = anchor-> left;
		if ( p. y > anchor-> bottom) p. y = anchor-> bottom;
	}
	apc_widget_map_points( PComponent( self)-> owner, true, 1, &p);
	popup. self = self;
	popup. pos  = p;
	return true;
}
