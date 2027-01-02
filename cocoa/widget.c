/***********************************************************/
/*                                                         */
/*  Widget management (cocoa)                              */
/*                                                         */
/*  Only the toplevels are known to AppKit, the rest of    */
/*  the widgets are drawn by Prima on the surface of       */
/*  their toplevel.                                        */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "Window.h"
#include "Application.h"
#include "Region.h"

#define SORT(a,b)       { int swp; if ((a) > (b)) { swp=(a); (a)=(b); (b)=swp; }}

/* colors, same as in unix/color.c */

#define COLORSET_GRAY     { 0x000000, 0xcccccc, 0x000000, 0xcccccc, 0x606060, 0xcccccc, 0xffffff, 0x808080 }
#define COLORSET_ALT_GRAY { 0x000000, 0xcccccc, 0xcccccc, 0x000000, 0x606060, 0xcccccc, 0xffffff, 0x808080 }
#define COLORSET_PANEL    { 0x000000, 0xffffff, 0xffffff, 0x000000, 0x606060, 0xdddddd, 0xffffff, 0x808080 }

static ColorSet standard_colors[] = {
	COLORSET_ALT_GRAY,  /* undefined class */
	COLORSET_GRAY,      /* Button */
	COLORSET_GRAY,      /* CheckBox */
	COLORSET_GRAY,      /* Combo */
	COLORSET_GRAY,      /* Dialog */
	COLORSET_PANEL,     /* Edit */
	COLORSET_PANEL,     /* InputLine */
	COLORSET_GRAY,      /* Label */
	COLORSET_PANEL,     /* ListBox */
	COLORSET_ALT_GRAY,  /* Menu */
	COLORSET_ALT_GRAY,  /* Popup */
	COLORSET_GRAY,      /* Radio */
	COLORSET_ALT_GRAY,  /* ScrollBar */
	COLORSET_GRAY,      /* Slider */
	COLORSET_ALT_GRAY,  /* Widget */
	COLORSET_GRAY,      /* Window */
	COLORSET_GRAY       /* Application */
};

#define MAX_COLOR_CLASS (( int)( sizeof( standard_colors) / sizeof( standard_colors[0])) - 1)

Color
prima_map_color( Color clr)
{
	long cls;
	if (( clr & clSysFlag) == 0) return clr;

	cls = ( clr & wcMask) >> 16;
	if ( cls <= 0 || cls > MAX_COLOR_CLASS) cls = wcWidget >> 16;
	if (( clr = ( clr & ~wcMask)) > clMaxSysColor) clr = clMaxSysColor;
	if ( clr == clSet || clr == clInvalid) return 0xffffff;
	if ( clr == clClear) return 0;
	return standard_colors[cls][( clr & clSysMask) - 1];
}

Color
apc_widget_map_color( Handle self, Color color)
{
	if ((( color & clSysFlag) != 0) && (( color & wcMask) == 0)) color |= PWidget(self)-> widgetClass;
	return prima_map_color( color);
}

/* geometry */

Handle
prima_get_toplevel( Handle self, Point * offset)
{
	offset-> x = offset-> y = 0;
	while ( self && self != prima_guts. application) {
		DEFXX;
		if ( XX-> window) return self;
		if ( !XX-> flags. clip_owner) return NULL_HANDLE;
		offset-> x += XX-> origin. x;
		offset-> y += XX-> origin. y;
		self = XX-> owner;
	}
	return NULL_HANDLE;
}

Bool
apc_widget_map_points( Handle self, Bool to_screen, int n, Point * p)
{
	Point d = {0,0};

	while ( self && self != prima_guts. application) {
		DEFXX;
		d. x += XX-> origin. x;
		d. y += XX-> origin. y;
		self = XX-> flags. clip_owner ? XX-> owner : prima_guts. application;
	}
	if ( !to_screen) {
		d. x = -d. x;
		d. y = -d. y;
	}
	while ( n--) {
		p[n]. x += d. x;
		p[n]. y += d. y;
	}
	return true;
}

void
prima_send_cmSize( Handle self, Point old_size)
{
	DEFXX;
	Event e;

	bzero( &e, sizeof( e));
	e. gen. source     = self;
	e. cmd             = cmSize;
	e. gen. R. left    = old_size. x;
	e. gen. R. bottom  = old_size. y;
	e. gen. P. x       = e. gen. R. right = XX-> size. x;
	e. gen. P. y       = e. gen. R. top   = XX-> size. y;
	apc_message( self, &e, false);
}

void
prima_send_cmMove( Handle self)
{
	Event e;

	bzero( &e, sizeof( e));
	e. gen. source = self;
	e. cmd         = cmMove;
	e. gen. P      = X(self)-> origin;
	apc_message( self, &e, false);
}

Point
prima_constrain_size( Handle self, int width, int height)
{
	PWidget w = PWidget( self);
	Point p;

	w-> virtualSize. x = width;
	w-> virtualSize. y = height;
	if ( width  > w-> sizeMax. x) width  = w-> sizeMax. x;
	if ( width  < w-> sizeMin. x) width  = w-> sizeMin. x;
	if ( height > w-> sizeMax. y) height = w-> sizeMax. y;
	if ( height < w-> sizeMin. y) height = w-> sizeMin. y;
	p. x = width;
	p. y = height;
	return p;
}

/* Z-order. The children are listed from the bottom to the top. */

/* NULL if these are toplevels */
static PDrawableSysData
get_parent( Handle self)
{
	DEFXX;
	return ( XX-> flags. clip_owner && XX-> owner && XX-> owner != prima_guts. application) ?
		X( XX-> owner) : NULL;
}

static void
add_to_parent( Handle self)
{
	PDrawableSysData p = get_parent( self);
	if ( !p) return;
	if ( p-> children. size == 0) list_create( &p-> children, 8, 8);
	list_add( &p-> children, self);
}

static void
remove_from_parent( Handle self)
{
	PDrawableSysData p = get_parent( self);
	if ( p) list_delete( &p-> children, self);
}

static int tree_level = 0;

void
prima_invalidate_tree( Handle self, Rect * rect)
{
	DEFXX;
	int i;
	Rect r = { 0, 0, XX-> size. x, XX-> size. y };

	if ( rect) {
		if ( r. left   < rect-> left  ) r. left   = rect-> left;
		if ( r. bottom < rect-> bottom) r. bottom = rect-> bottom;
		if ( r. right  > rect-> right ) r. right  = rect-> right;
		if ( r. top    > rect-> top   ) r. top    = rect-> top;
	}
	if ( r. left >= r. right || r. bottom >= r. top) return;

	tree_level++;
	apc_widget_invalidate_rect( self, &r);
	for ( i = 0; i < XX-> children. count; i++) {
		Handle child = list_at( &XX-> children, i);
		PDrawableSysData YY = X(child);
		Rect c = {
			r. left  - YY-> origin. x, r. bottom - YY-> origin. y,
			r. right - YY-> origin. x, r. top    - YY-> origin. y
		};
		if ( YY-> flags. visible) prima_invalidate_tree( child, &c);
	}
	tree_level--;
}

/* repaints the place that the widget occupies, together with everything that is there */
static void
invalidate_owner( Handle self)
{
	DEFXX;
	Rect r;
	if ( !XX-> flags. visible || !get_parent( self)) return;
	r. left   = XX-> origin. x;
	r. bottom = XX-> origin. y;
	r. right  = XX-> origin. x + XX-> size. x;
	r. top    = XX-> origin. y + XX-> size. y;
	prima_invalidate_tree( XX-> owner, &r);
}

Handle
apc_widget_get_z_order( Handle self, int zOrderId)
{
	PDrawableSysData p;
	List * l;
	int i, inc;

	if ( !PComponent( self)-> owner) return self;
	p = get_parent( self);
	l = p ? &p-> children : &guts. windows;
	switch ( zOrderId) {
	case zoFirst: return l-> count ? list_at( l, l-> count - 1) : NULL_HANDLE;
	case zoLast:  return l-> count ? list_at( l, 0) : NULL_HANDLE;
	case zoNext:  inc = -1; break;
	case zoPrev:  inc = 1;  break;
	default:      return NULL_HANDLE;
	}
	if (( i = list_index_of( l, self)) < 0) return self;
	i += inc;
	return ( i >= 0 && i < l-> count) ? list_at( l, i) : NULL_HANDLE;
}

Bool
apc_widget_set_z_order( Handle self, Handle behind, Bool top)
{
	DEFXX;
	PDrawableSysData p = get_parent( self);
	List * l = p ? &p-> children : &guts. windows;
	int i, old = list_index_of( l, self);

	if ( old < 0) return false;
	if ( behind == self) return true;
	list_delete( l, self);
	i = behind ? list_index_of( l, behind) : ( top ? l-> count : 0);
	if ( i < 0) i = 0;
	list_insert_at( l, self, i);

	if ( XX-> window)
		prima_native_window_restack( XX-> window, behind ? X(behind)-> window : NULL, top);
	else if ( i != old)
		invalidate_owner( self);
	return prima_simple_message( self, cmZOrderChanged, false);
}

Bool
apc_widget_create( Handle self, Handle owner, Bool clip_owner, ApiHandle parent_handle, Bool layered)
{
	DEFXX;
	Bool recreate = XX-> type. widget;

	XX-> type. drawable    = true;
	XX-> type. widget      = true;
	XX-> flags. clip_owner = clip_owner && owner != prima_guts. application;
	XX-> flags. layered    = layered;
	XX-> parent_handle     = parent_handle;
	if ( recreate) {
		invalidate_owner( self);
		remove_from_parent( self);
	} else {
		XX-> flags. enabled          = true;
		XX-> flags. clip_by_children = true;
		XX-> cursor_size. x = XX-> cursor_size. y = 1;
	}
	XX-> owner             = XX-> flags. clip_owner ? owner : prima_guts. application;
	add_to_parent( self);
	PComponent( self)-> handle = ( ApiHandle) self;
	if ( recreate) prima_invalidate_tree( self, NULL);
	return true;
}

Bool
apc_widget_destroy( Handle self)
{
	DEFXX;

	if ( guts. focused == self) guts. focused = NULL_HANDLE;
	if ( guts. active  == self) guts. active  = NULL_HANDLE;
	prima_input_forget( self);
	invalidate_owner( self);
	XX-> flags. visible = false;
	remove_from_parent( self);
	list_destroy( &XX-> children);
	free( XX-> shape);
	XX-> shape = NULL;
	if ( XX-> flags. paint_pending) {
		TAILQ_REMOVE( &guts. paintq, XX, paintq_link);
		XX-> flags. paint_pending = false;
	}
	if ( XX-> window) {
		list_delete( &guts. windows, self);
		prima_native_window_destroy( XX-> window);
		XX-> window = NULL;
		free( XX-> surface. data);
		XX-> surface. data = NULL;
		prima_canvas_done( &XX-> own_canvas);
	}
	PComponent( self)-> handle = NULL_HANDLE;
	return true;
}

static Rect
get_frame_indents( Handle self)
{
	Rect r;
	prima_native_window_get_indents( X(self)-> window, &r.left, &r.bottom, &r.right, &r.top);
	return r;
}

Point
apc_widget_get_pos( Handle self)
{
	DEFXX;
	Point p = XX-> origin;
	if ( XX-> window) {
		Rect r = get_frame_indents( self);
		p. x -= r. left;
		p. y -= r. bottom;
	}
	return p;
}

Point
apc_widget_get_size( Handle self)
{
	DEFXX;
	Point p = XX-> size;
	if ( XX-> window) {
		Rect r = get_frame_indents( self);
		p. x += r. left + r. right;
		p. y += r. bottom + r. top;
	}
	return p;
}

Bool
apc_widget_set_rect( Handle self, int x, int y, int width, int height)
{
	DEFXX;
	Point sz, old_size = XX-> size, old_origin = XX-> origin;

	if ( XX-> window) {
		Rect r = get_frame_indents( self);
		return apc_window_set_client_rect( self,
			x + r. left, y + r. bottom,
			width - r. left - r. right, height - r. bottom - r. top
		);
	}

	sz = prima_constrain_size( self, width, height);
	if (
		x == old_origin. x && y == old_origin. y &&
		sz. x == old_size. x && sz. y == old_size. y
	) return true;

	invalidate_owner( self);
	XX-> origin. x = x;
	XX-> origin. y = y;
	XX-> size      = sz;
	invalidate_owner( self);

	if ( x != old_origin. x || y != old_origin. y) {
		prima_send_cmMove( self);
		if ( PObject( self)-> stage == csDead) return false;
	}
	if ( sz. x != old_size. x || sz. y != old_size. y) {
		prima_send_cmSize( self, old_size);
		if ( PObject( self)-> stage == csDead) return false;
	}
	return true;
}

Bool
apc_widget_set_pos( Handle self, int x, int y)
{
	DEFXX;
	if ( XX-> window) {
		Rect r = get_frame_indents( self);
		return apc_window_set_client_pos( self, x + r. left, y + r. bottom);
	} else {
		/* the size stays, and the virtual size too */
		Point v = PWidget( self)-> virtualSize;
		Bool ok = apc_widget_set_rect( self, x, y, XX-> size. x, XX-> size. y);
		if ( ok) PWidget( self)-> virtualSize = v;
		return ok;
	}
}

Bool
apc_widget_set_size( Handle self, int width, int height)
{
	DEFXX;
	if ( XX-> window) {
		Rect r = get_frame_indents( self);
		return apc_window_set_client_size( self,
			width - r. left - r. right, height - r. bottom - r. top);
	}
	return apc_widget_set_rect( self, XX-> origin. x, XX-> origin. y, width, height);
}

/* painting */

Bool
apc_widget_invalidate_rect( Handle self, Rect * rect)
{
	DEFXX;
	Rect r = { 0, 0, XX-> size. x, XX-> size. y };

	if ( rect) {
		SORT( rect-> left,   rect-> right);
		SORT( rect-> bottom, rect-> top);
		if ( r. left   < rect-> left  ) r. left   = rect-> left;
		if ( r. bottom < rect-> bottom) r. bottom = rect-> bottom;
		if ( r. right  > rect-> right ) r. right  = rect-> right;
		if ( r. top    > rect-> top   ) r. top    = rect-> top;
	}
	if ( r. left >= r. right || r. bottom >= r. top) return true;

	if ( XX-> flags. paint_pending) {
		Rect * i = &XX-> invalid_rect;
		if ( i-> left   > r. left  ) i-> left   = r. left;
		if ( i-> bottom > r. bottom) i-> bottom = r. bottom;
		if ( i-> right  < r. right ) i-> right  = r. right;
		if ( i-> top    < r. top   ) i-> top    = r. top;
	} else {
		XX-> invalid_rect = r;
		XX-> flags. paint_pending = true;
		TAILQ_INSERT_TAIL( &guts. paintq, XX, paintq_link);
	}
	/* what is seen through is to be painted first */
	if ( XX-> flags. transparent && tree_level == 0 && XX-> flags. visible && get_parent( self)) {
		r. left   += XX-> origin. x;
		r. right  += XX-> origin. x;
		r. bottom += XX-> origin. y;
		r. top    += XX-> origin. y;
		prima_invalidate_tree( XX-> owner, &r);
	}
	if ( XX-> flags. sync_paint) apc_widget_update( self);
	return true;
}

Rect
apc_widget_get_invalid_rect( Handle self)
{
	Rect r = {0,0,0,0};
	return X(self)-> flags. paint_pending ? X(self)-> invalid_rect : r;
}

static void
remove_pending_paint( Handle self)
{
	DEFXX;
	if ( !XX-> flags. paint_pending) return;
	TAILQ_REMOVE( &guts. paintq, XX, paintq_link);
	XX-> flags. paint_pending = false;
}

Bool
apc_widget_update( Handle self)
{
	if ( X(self)-> flags. paint_pending)
		prima_simple_message( self, cmPaint, false);
	return true;
}

/* owners first, and the lower ones before the upper ones */
static void
collect_paints( Handle self, List * list)
{
	DEFXX;
	int i;
	if ( !XX-> flags. visible || PWidget( self)-> stage > csNormal) return;
	if ( XX-> flags. paint_pending && PWidget( self)-> stage == csNormal) {
		protect_object( self);
		list_add( list, self);
	}
	for ( i = 0; i < XX-> children. count; i++)
		collect_paints( list_at( &XX-> children, i), list);
}

static int
paint_once( void)
{
	List list;
	int i, events = 0;

	if ( guts. app_lock > 0 || TAILQ_EMPTY( &guts. paintq)) return 0;

	list_create( &list, 32, 32);
	for ( i = 0; i < guts. windows. count; i++)
		collect_paints( list_at( &guts. windows, i), &list);

	for ( i = 0; i < list. count; i++) {
		Handle self = list_at( &list, i);
		if ( PWidget( self)-> stage == csNormal && X(self)-> flags. paint_pending) {
			Bool flag = exception_block( true);
			prima_simple_message( self, cmPaint, false);
			exception_block( flag);
			events++;
			/* still there if the widget is locked, or is entirely covered */
			if ( PWidget( self)-> stage == csNormal)
				remove_pending_paint( self);
		}
		unprotect_object( self);
	}
	list_destroy( &list);
	return events;
}

int
prima_perform_pending_paints( void)
{
	int i, n, events = 0;

	/* some widgets get invalid while the others are being painted, but do
		not wait forever for these that invalidate themselves each time */
	for ( i = 0; i < 3; i++) {
		if (( n = paint_once()) == 0) break;
		events += n;
	}
	prima_cocoa_check_raise();

	return events;
}

static PRegionRec
shape_region( Handle self, Point offset)
{
	DEFXX;
	PRegionRec ret;
	if ( XX-> shape) {
		if (( ret = prima_region_copy( XX-> shape)))
			img_region_offset( ret, offset. x, offset. y);
	} else {
		Rect r = { offset. x, offset. y, offset. x + XX-> size. x - 1, offset. y + XX-> size. y - 1 };
		ret = prima_region_new( &r);
	}
	return ret;
}

static Bool
cut( PRegionRec * rgn, Handle widget, Point offset, int op)
{
	PRegionRec r = shape_region( widget, offset);
	Bool ok = r && prima_region_apply( rgn, r, op);
	free( r);
	return ok;
}

/* What of the widget is not covered by the others, in its own coordinates.
	The transparent ones do not cover anything. */
static PRegionRec
get_visible_region( Handle self)
{
	DEFXX;
	Point d = {0,0};
	PRegionRec rgn = shape_region( self, d);
	int i;

	if ( !rgn) return NULL;

	if ( XX-> flags. clip_by_children) for ( i = 0; i < XX-> children. count; i++) {
		Handle c = list_at( &XX-> children, i);
		if ( X(c)-> flags. visible && !X(c)-> flags. transparent)
			cut( &rgn, c, X(c)-> origin, rgnopDiff);
	}

	while ( !X(self)-> window && get_parent( self)) {
		PDrawableSysData p = get_parent( self);
		/* d is where the owner is */
		d. x -= X(self)-> origin. x;
		d. y -= X(self)-> origin. y;
		for ( i = list_index_of( &p-> children, self) + 1; i > 0 && i < p-> children. count; i++) {
			Handle c = list_at( &p-> children, i);
			Point o = { d. x + X(c)-> origin. x, d. y + X(c)-> origin. y };
			if ( X(c)-> flags. visible && !X(c)-> flags. transparent)
				cut( &rgn, c, o, rgnopDiff);
		}
		self = X(self)-> owner;
		cut( &rgn, self, d, rgnopIntersect);
	}
	return rgn;
}

/* The transparent widgets that are on top of what is being painted are to be painted again */
static void
invalidate_transparent( Handle self, Rect r)
{
	int i;
	PDrawableSysData p;

	for ( i = 0; i < X(self)-> children. count; i++) {
		Handle c = list_at( &X(self)-> children, i);
		PDrawableSysData YY = X(c);
		Rect q = {
			r. left  - YY-> origin. x, r. bottom - YY-> origin. y,
			r. right - YY-> origin. x, r. top    - YY-> origin. y
		};
		if ( YY-> flags. visible && YY-> flags. transparent)
			prima_invalidate_tree( c, &q);
	}
	while (( p = get_parent( self))) {
		r. left   += X(self)-> origin. x;
		r. right  += X(self)-> origin. x;
		r. bottom += X(self)-> origin. y;
		r. top    += X(self)-> origin. y;
		for ( i = list_index_of( &p-> children, self) + 1; i > 0 && i < p-> children. count; i++) {
			Handle c = list_at( &p-> children, i);
			PDrawableSysData YY = X(c);
			Rect q = {
				r. left  - YY-> origin. x, r. bottom - YY-> origin. y,
				r. right - YY-> origin. x, r. top    - YY-> origin. y
			};
			if ( YY-> flags. visible && YY-> flags. transparent)
				prima_invalidate_tree( c, &q);
		}
		self = X(self)-> owner;
	}
}

static void
add_dirty( PDrawableSysData XX, Rect r)
{
	Rect * d = &XX-> dirty;
	if ( d-> left >= d-> right || d-> bottom >= d-> top) {
		*d = r;
		return;
	}
	if ( d-> left   > r. left  ) d-> left   = r. left;
	if ( d-> bottom > r. bottom) d-> bottom = r. bottom;
	if ( d-> right  < r. right ) d-> right  = r. right;
	if ( d-> top    < r. top   ) d-> top    = r. top;
}

Bool
apc_widget_begin_paint( Handle self, Bool inside_on_paint)
{
	DEFXX;
	Handle top;
	Point offset;
	PRegionRec rgn;
	Rect inv = { 0, 0, XX-> size. x, XX-> size. y };

	if ( guts. app_lock > 0) return false;
	if ( XX-> size. x <= 0 || XX-> size. y <= 0) return false;
	if ( !( top = prima_get_toplevel( self, &offset))) return false;
	if ( !apc_widget_is_showing( self)) return false;
	{
		/* all that was there is lost if the size is changed */
		Byte * data = X(top)-> own_canvas. image. data;
		if ( !prima_canvas_resize(
			&X(top)-> own_canvas, X(top)-> size,
			prima_native_window_get_scale( X(top)-> window),
			imRGB, false
		))
			return false;
		if ( data != X(top)-> own_canvas. image. data)
			prima_invalidate_tree( top, NULL);
	}

	if ( !( rgn = get_visible_region( self))) return false;
	if ( inside_on_paint && XX-> flags. paint_pending) {
		Rect r = XX-> invalid_rect;
		PRegionRec i;
		inv = r;
		r. right--;
		r. top--;
		if (( i = prima_region_new( &r))) {
			prima_region_apply( &rgn, i, rgnopIntersect);
			free( i);
		}
	}
	if ( inside_on_paint) remove_pending_paint( self);
	invalidate_transparent( self, inv);
	prima_gp_begin_paint( self, &X(top)-> own_canvas, offset, rgn);
	return true;
}

Bool
apc_widget_end_paint( Handle self)
{
	DEFXX;
	Point offset;
	Handle top;
	Bool drawn = false;
	Box b = {0,0,0,0};

	if ( XX-> paint_region && XX-> paint_region-> n_boxes > 0) {
		b = img_region_box( XX-> paint_region);
		drawn = true;
	}
	prima_gp_end_paint( self);
	if ( drawn && ( top = prima_get_toplevel( self, &offset)) && X(top)-> own_canvas. image. data) {
		int s = X(top)-> own_canvas. scale;
		Rect r = {
			( b. x + offset. x) * s, ( b. y + offset. y) * s,
			( b. x + b. width + offset. x) * s, ( b. y + b. height + offset. y) * s
		};
		add_dirty( X(top), r);
		prima_native_window_update( X(top)-> window);
	}
	return true;
}

Bool
apc_widget_begin_paint_info( Handle self)
{
	Point offset = {0,0};
	prima_gp_begin_paint( self, NULL, offset, NULL);
	return true;
}

Bool
apc_widget_end_paint_info( Handle self)
{
	prima_gp_end_paint( self);
	return true;
}

/* copies what has changed since the last time */
NativeSurface *
prima_cocoa_get_surface( void * owner)
{
	Handle self = ( Handle) owner;
	DEFXX;
	PIcon i = &XX-> own_canvas. image;
	NativeSurface * s = &XX-> surface;
	Rect d = XX-> dirty, cursor;
	Bool has_cursor;
	int x, y;

	if ( !i-> data) return NULL;
	if ( !s-> data || s-> width != i-> w || s-> height != i-> h) {
		unsigned char * p = realloc( s-> data, ( size_t) i-> w * i-> h * 4);
		if ( !p) return NULL;
		s-> data      = p;
		s-> width     = i-> w;
		s-> height    = i-> h;
		s-> line_size = i-> w * 4;
		d. left  = d. bottom = 0;
		d. right = i-> w;
		d. top   = i-> h;
	}
	s-> scale = XX-> own_canvas. scale;
	bzero( &XX-> dirty, sizeof( Rect));

	if ( d. left   < 0) d. left = 0;
	if ( d. bottom < 0) d. bottom = 0;
	if ( d. right  > i-> w) d. right = i-> w;
	if ( d. top    > i-> h) d. top = i-> h;
	for ( y = d. bottom; y < d. top; y++) {
		Byte * from = i-> data + ( size_t) y * i-> lineSize + d. left * 3;
		Byte * to   = s-> data + ( size_t)( i-> h - 1 - y) * s-> line_size + d. left * 4;
		for ( x = d. left; x < d. right; x++, from += 3, to += 4) {
			to[0] = from[2];
			to[1] = from[1];
			to[2] = from[0];
			to[3] = 0xff;
		}
	}

	/* The cursor is seen only here, so there is no need to save what is under it */
	if (( has_cursor = guts. cursor_shown && prima_cursor_get_rect( self, &cursor))) {
		if ( cursor. left   < 0) cursor. left = 0;
		if ( cursor. bottom < 0) cursor. bottom = 0;
		if ( cursor. right  > i-> w) cursor. right = i-> w;
		if ( cursor. top    > i-> h) cursor. top = i-> h;
	}
	if ( has_cursor && cursor. left < cursor. right && cursor. bottom < cursor. top) {
		for ( y = cursor. bottom; y < cursor. top; y++) {
			Byte * from = i-> data + ( size_t) y * i-> lineSize + cursor. left * 3;
			Byte * to   = s-> data + ( size_t)( i-> h - 1 - y) * s-> line_size + cursor. left * 4;
			for ( x = cursor. left; x < cursor. right; x++, from += 3, to += 4) {
				to[0] = ~from[2];
				to[1] = ~from[1];
				to[2] = ~from[0];
			}
		}
		/* and is to be erased the next time */
		add_dirty( XX, cursor);
	}

	return s;
}

/* state */

Bool
apc_widget_is_showing( Handle self)
{
	while ( self && self != prima_guts. application) {
		DEFXX;
		if ( !XX-> flags. visible) return false;
		if ( XX-> window) return true;
		if ( !XX-> flags. clip_owner) return false; /* not implemented yet */
		self = XX-> owner;
	}
	return false;
}

Bool
apc_widget_is_exposed( Handle self)
{
	return apc_widget_is_showing( self);
}

Bool
apc_widget_is_visible( Handle self)
{
	return X(self)-> flags. visible;
}

Bool
apc_widget_set_visible( Handle self, Bool visible)
{
	DEFXX;

	if ( XX-> window) return prima_window_set_visible( self, visible);
	if ( XX-> flags. visible == visible) return true;
	if ( !visible) {
		invalidate_owner( self);
		prima_input_forget( self);
	}
	XX-> flags. visible = visible;
	if ( visible) invalidate_owner( self);
	return prima_simple_message( self, visible ? cmShow : cmHide, false);
}

Bool
apc_widget_is_enabled( Handle self)
{
	return X(self)-> flags. enabled;
}

Bool
apc_widget_set_enabled( Handle self, Bool enable)
{
	DEFXX;
	if ( XX-> flags. enabled == enable) return true;
	XX-> flags. enabled = enable;
	prima_simple_message( self, enable ? cmEnable : cmDisable, false);
	return true;
}

Bool
apc_widget_is_responsive( Handle self)
{
	while ( self && self != prima_guts. application) {
		if ( !X(self)-> flags. enabled) return false;
		self = PWidget( self)-> owner;
	}
	return true;
}

Handle
apc_widget_get_focused( void)
{
	return guts. focused;
}

Bool
apc_widget_is_focused( Handle self)
{
	return guts. focused == self;
}

Bool
apc_widget_set_focused( Handle self)
{
	Handle old = guts. focused;

	if ( self && self != C_APPLICATION-> map_focus( prima_guts. application, self))
		return false;
	if ( self && X(self)-> type. window) return true; /* already done in activate() */
	if ( self == old) return true;

	/* as with X11, the window gets the keyboard input too, but stays where it is in the z-order */
	if ( self) {
		Point offset;
		Handle top = prima_get_toplevel( self, &offset);
		if ( top && guts. active != top && X(top)-> flags. visible)
			prima_native_window_focus( X(top)-> window);
	}

	if ( old) {
		Point offset;
		Handle top = prima_get_toplevel( old, &offset);
		if ( top) prima_native_window_discard_input( X(top)-> window);
		prima_cursor_update( old);
	}
	guts. focused = self;
	if ( old) prima_simple_message( old, cmReleaseFocus, false);
	if ( self && guts. focused == self)
		prima_simple_message( self, cmReceiveFocus, false);
	if ( self && guts. focused == self) prima_cursor_update( self);
	return true;
}

Color
apc_widget_get_color( Handle self, int index)
{
	return X(self)-> colors[ index];
}

Bool
apc_widget_set_color( Handle self, Color color, int index)
{
	Event e;

	X(self)-> colors[ index] = color;
	if ( index == ciFore)
		apc_gp_set_color( self, color);
	else if ( index == ciBack)
		apc_gp_set_back_color( self, color);

	bzero( &e, sizeof( e));
	e. cmd         = cmColorChanged;
	e. gen. source = self;
	e. gen. i      = index;
	return apc_message( self, &e, false);
}

Bool
apc_widget_set_font( Handle self, PFont font)
{
	if ( !apc_gp_set_font( self, font)) return false;
	return prima_simple_message( self, cmFontChanged, false);
}

PFont
apc_widget_default_font( PFont font)
{
	*font = guts. default_font;
	return font;
}

ApiHandle
apc_widget_get_handle( Handle self)
{
	return PComponent( self)-> handle;
}

ApiHandle
apc_widget_get_parent_handle( Handle self)
{
	return X(self)-> parent_handle;
}

#define FLAG_GETTER(func,flag)              \
Bool                                        \
apc_widget_##func( Handle self)             \
{                                           \
	return X(self)-> flags. flag;       \
}
#define FLAG_SETTER(func,flag)              \
Bool                                        \
apc_widget_##func( Handle self, Bool value) \
{                                           \
	X(self)-> flags. flag = !!value;    \
	return true;                        \
}
FLAG_GETTER( get_clip_by_children, clip_by_children)
FLAG_SETTER( set_clip_by_children, clip_by_children)
FLAG_GETTER( get_clip_owner,       clip_owner)
FLAG_GETTER( get_first_click,      first_click)
FLAG_SETTER( set_first_click,      first_click)
FLAG_GETTER( get_layered_request,  layered)
FLAG_GETTER( get_sync_paint,       sync_paint)
FLAG_SETTER( set_sync_paint,       sync_paint)
/* it is never on the screen until everything is painted */
Bool
apc_widget_surface_is_buffered( Handle self)
{
	return true;
}

Bool
apc_widget_surface_is_layered( Handle self)
{
	return false;
}

Bool
apc_widget_validate_rect( Handle self, Rect rect)
{
	DEFXX;
	Rect * i = &XX-> invalid_rect;

	if ( !XX-> flags. paint_pending) return true;
	SORT( rect. left,   rect. right);
	SORT( rect. bottom, rect. top);
	/* only what leaves a rectangle can be cut off */
	if ( rect. left <= i-> left && rect. right >= i-> right) {
		if ( rect. bottom <= i-> bottom && rect. top > i-> bottom)         i-> bottom = rect. top;
		else if ( rect. top >= i-> top && rect. bottom < i-> top)          i-> top    = rect. bottom;
	} else if ( rect. bottom <= i-> bottom && rect. top >= i-> top) {
		if ( rect. left <= i-> left && rect. right > i-> left)             i-> left   = rect. right;
		else if ( rect. right >= i-> right && rect. left < i-> right)      i-> right  = rect. left;
	}
	if ( i-> left >= i-> right || i-> bottom >= i-> top) remove_pending_paint( self);
	return true;
}

Bool
apc_widget_set_shape( Handle self, Handle mask)
{
	DEFXX;
	PRegionRec shape = NULL;
	if ( mask && !( shape = prima_region_copy( prima_region_get( mask)))) return false;
	if ( !shape && !XX-> shape) return true;
	/* first, everything that was there, then everything that is */
	invalidate_owner( self);
	free( XX-> shape);
	XX-> shape = shape;
	prima_invalidate_tree( self, NULL);
	return true;
}

Bool
apc_widget_get_shape( Handle self, Handle mask)
{
	DEFXX;
	PRegionRec r;
	if ( !XX-> shape) return false;
	if ( !mask) return true;
	if ( !( r = prima_region_copy( XX-> shape))) return false;
	free( prima_region_get( mask));
	(( PCocoaSysData)( PComponent( mask)-> sysData))-> region. rec = r;
	return true;
}

Bool
apc_widget_set_palette( Handle self)
{
	return true;
}

/* everything is painted anew */
int
apc_widget_scroll( Handle self, int horiz, int vert, Rect *confine, Rect *clip, Bool scrollChildren)
{
	DEFXX;
	Rect r = { 0, 0, XX-> size. x, XX-> size. y };
	int i;

	if ( confine) {
		SORT( confine-> left,   confine-> right);
		SORT( confine-> bottom, confine-> top);
		r. left   = confine-> left   + (( horiz < 0) ? horiz : 0);
		r. right  = confine-> right  + (( horiz > 0) ? horiz : 0);
		r. bottom = confine-> bottom + (( vert  < 0) ? vert  : 0);
		r. top    = confine-> top    + (( vert  > 0) ? vert  : 0);
	}
	if ( clip) {
		SORT( clip-> left,   clip-> right);
		SORT( clip-> bottom, clip-> top);
		if ( r. left   < clip-> left  ) r. left   = clip-> left;
		if ( r. bottom < clip-> bottom) r. bottom = clip-> bottom;
		if ( r. right  > clip-> right ) r. right  = clip-> right;
		if ( r. top    > clip-> top   ) r. top    = clip-> top;
	}
	apc_widget_invalidate_rect( self, &r);

	if ( scrollChildren && XX-> children. count > 0) {
		int n = XX-> children. count;
		Handle * h = malloc( n * sizeof( Handle));
		if ( h) {
			memcpy( h, XX-> children. items, n * sizeof( Handle));
			for ( i = 0; i < n; i++) protect_object( h[i]);
			for ( i = 0; i < n; i++) {
				if ( PObject( h[i])-> stage == csNormal)
					apc_widget_set_pos( h[i],
						X(h[i])-> origin. x + horiz, X(h[i])-> origin. y + vert);
				unprotect_object( h[i]);
			}
			free( h);
		}
	}
	return scrExpose;
}

FLAG_GETTER( get_transparent,      transparent)
FLAG_SETTER( set_transparent,      transparent)
