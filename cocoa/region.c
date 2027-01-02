/***********************************************************/
/*                                                         */
/*  Regions (cocoa)                                        */
/*                                                         */
/*  Do not depend on any system. The boxes are kept in     */
/*  bands: sorted by Y, then by X; the boxes with the      */
/*  same Y have the same height, neither overlap nor touch */
/*  each other, and different bands do not overlap.        */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "img_conv.h"
#include "Region.h"

#define RGN(obj) (((PCocoaSysData)(PComponent(obj)-> sysData))-> region. rec)

typedef struct {
	PRegionRec rec;
	int        prev, curr;       /* where the last and the current bands start */
	Bool       ok;
} Builder;

static PRegionRec
region_new( int size)
{
	return img_region_alloc( NULL, ( size > 0) ? size : 1);
}

PRegionRec
prima_region_copy( PRegionRec r)
{
	PRegionRec ret = region_new( r-> n_boxes);
	if ( !ret) return NULL;
	memcpy( ret-> boxes, r-> boxes, r-> n_boxes * sizeof( Box));
	ret-> n_boxes = r-> n_boxes;
	return ret;
}

static void
add_box( Builder * b, int x, int y, int width, int height)
{
	Box * box;
	if ( !b-> ok) return;
	if ( b-> rec-> n_boxes >= b-> rec-> size) {
		PRegionRec r = img_region_alloc( b-> rec, b-> rec-> size * 2);
		if ( !r) {
			b-> ok = false;
			return;
		}
		b-> rec = r;
	}
	box = b-> rec-> boxes + b-> rec-> n_boxes++;
	box-> x      = x;
	box-> y      = y;
	box-> width  = width;
	box-> height = height;
}

/* the current band is complete; joins it with the previous one if they are same */
static void
end_band( Builder * b)
{
	Box * boxes = b-> rec-> boxes;
	int i, n = b-> rec-> n_boxes - b-> curr;

	if ( !b-> ok || n == 0) return;
	if (
		n == b-> curr - b-> prev &&
		boxes[ b-> prev]. y + boxes[ b-> prev]. height == boxes[ b-> curr]. y
	) {
		for ( i = 0; i < n; i++) {
			if (
				boxes[ b-> prev + i]. x     != boxes[ b-> curr + i]. x ||
				boxes[ b-> prev + i]. width != boxes[ b-> curr + i]. width
			) break;
		}
		if ( i == n) {
			for ( i = 0; i < n; i++)
				boxes[ b-> prev + i]. height += boxes[ b-> curr]. height;
			b-> rec-> n_boxes = b-> curr;
			return;
		}
	}
	b-> prev = b-> curr;
	b-> curr = b-> rec-> n_boxes;
}

static Bool
is_inside( int op, Bool a, Bool b)
{
	switch ( op) {
	case rgnopIntersect: return a && b;
	case rgnopUnion:     return a || b;
	case rgnopXor:       return a != b;
	case rgnopDiff:      return a && !b;
	default:             return b;
	}
}

/* combines two rows of boxes */
static void
combine_row( Builder * builder, int op, Box * a, int na, Box * b, int nb, int y, int height)
{
	int start = 0;
	Bool in_a = false, in_b = false, in = false;

	while ( na > 0 || nb > 0) {
		int x, xa = 0, xb = 0;
		Bool now;
		if ( na > 0) xa = in_a ? a-> x + a-> width : a-> x;
		if ( nb > 0) xb = in_b ? b-> x + b-> width : b-> x;
		x = ( nb <= 0 || ( na > 0 && xa < xb)) ? xa : xb;
		if ( na > 0 && xa == x) {
			if ( in_a) { a++; na--; }
			in_a = !in_a;
		}
		if ( nb > 0 && xb == x) {
			if ( in_b) { b++; nb--; }
			in_b = !in_b;
		}
		now = is_inside( op, in_a, in_b);
		if ( now && !in)
			start = x;
		else if ( !now && in)
			add_box( builder, start, y, x - start, height);
		in = now;
	}
	end_band( builder);
}

static int
band_length( Box * b, int n)
{
	int i;
	for ( i = 1; i < n && b[i]. y == b-> y; i++);
	return i;
}

PRegionRec
prima_region_combine( PRegionRec ra, PRegionRec rb, int op)
{
	Builder builder;
	Box *a = ra-> boxes, *b = rb-> boxes;
	int na = ra-> n_boxes, nb = rb-> n_boxes, la, lb, y = 0;
	Bool first = true;

	bzero( &builder, sizeof( builder));
	if ( !( builder. rec = region_new( na + nb))) return NULL;
	builder. rec-> n_boxes = 0;
	builder. ok = true;

	while ( na > 0 || nb > 0) {
		int next;
		Bool in_a, in_b;

		la = ( na > 0) ? band_length( a, na) : 0;
		lb = ( nb > 0) ? band_length( b, nb) : 0;
		if ( first || (( na <= 0 || a-> y > y) && ( nb <= 0 || b-> y > y))) {
			/* skip what is between the bands */
			y = ( nb <= 0 || ( na > 0 && a-> y < b-> y)) ? a-> y : b-> y;
			first = false;
		}
		in_a = na > 0 && a-> y <= y;
		in_b = nb > 0 && b-> y <= y;

		/* how far do they go unchanged */
		next = in_a ? a-> y + a-> height : b-> y + b-> height;
		if ( in_b && b-> y + b-> height < next) next = b-> y + b-> height;
		if ( na > 0 && !in_a && a-> y < next) next = a-> y;
		if ( nb > 0 && !in_b && b-> y < next) next = b-> y;

		combine_row( &builder, op, a, in_a ? la : 0, b, in_b ? lb : 0, y, next - y);

		y = next;
		if ( in_a && a-> y + a-> height <= y) { a += la; na -= la; }
		if ( in_b && b-> y + b-> height <= y) { b += lb; nb -= lb; }
	}

	if ( !builder. ok) {
		free( builder. rec);
		return NULL;
	}
	return builder. rec;
}

/* makes bands out of arbitrary boxes */
static PRegionRec
region_from_boxes( Box * boxes, int n)
{
	PRegionRec a, b, ret;

	if ( n <= 1) {
		if ( !( ret = region_new( 1))) return NULL;
		ret-> n_boxes = 0;
		if ( n == 1 && boxes-> width > 0 && boxes-> height > 0) {
			ret-> boxes[0] = *boxes;
			ret-> n_boxes  = 1;
		}
		return ret;
	}

	a   = region_from_boxes( boxes, n / 2);
	b   = region_from_boxes( boxes + n / 2, n - n / 2);
	ret = ( a && b) ? prima_region_combine( a, b, rgnopUnion) : NULL;
	free( a);
	free( b);
	return ret;
}

PRegionRec
prima_region_new( Rect * r)
{
	Box box = { r-> left, r-> bottom, r-> right - r-> left + 1, r-> top - r-> bottom + 1 };
	return region_from_boxes( &box, 1);
}

Bool
prima_region_apply( PRegionRec * a, PRegionRec b, int op)
{
	PRegionRec r = ( *a && b) ? prima_region_combine( *a, b, op) : NULL;
	if ( !r) return false;
	free( *a);
	*a = r;
	return true;
}

PRegionRec
prima_region_get( Handle region)
{
	return RGN(region);
}

Bool
apc_region_create( Handle self, PRegionRec rec)
{
	return ( RGN(self) = rec ?
		region_from_boxes( rec-> boxes, rec-> n_boxes) :
		region_from_boxes( NULL, 0)) != NULL;
}

Bool
apc_region_destroy( Handle self)
{
	free( RGN(self));
	RGN(self) = NULL;
	return true;
}

Bool
apc_region_offset( Handle self, int dx, int dy)
{
	img_region_offset( RGN(self), dx, dy);
	return true;
}

Bool
apc_region_combine( Handle self, Handle other_region, int rgnop)
{
	PRegionRec r = ( rgnop == rgnopCopy) ?
		prima_region_copy( RGN(other_region)) :
		prima_region_combine( RGN(self), RGN(other_region), rgnop);
	if ( !r) return false;
	free( RGN(self));
	RGN(self) = r;
	return true;
}

Bool
apc_region_point_inside( Handle self, Point p)
{
	return img_point_in_region( p. x, p. y, RGN(self));
}

int
apc_region_rect_inside( Handle self, Rect r)
{
	PRegionRec rec = RGN(self);
	double area = 0, full = ( double)( r. right - r. left + 1) * ( r. top - r. bottom + 1);
	int i;

	for ( i = 0; i < rec-> n_boxes; i++) {
		Box * b = rec-> boxes + i;
		int x1 = b-> x, y1 = b-> y, x2 = b-> x + b-> width - 1, y2 = b-> y + b-> height - 1;
		if ( x1 < r. left  ) x1 = r. left;
		if ( y1 < r. bottom) y1 = r. bottom;
		if ( x2 > r. right ) x2 = r. right;
		if ( y2 > r. top   ) y2 = r. top;
		if ( x1 <= x2 && y1 <= y2) area += ( double)( x2 - x1 + 1) * ( y2 - y1 + 1);
	}
	return ( area == 0) ? rgnOutside : (( area < full) ? rgnPartially : rgnInside);
}

Bool
apc_region_equals( Handle self, Handle other_region)
{
	PRegionRec a = RGN(self), b = RGN(other_region);
	return a-> n_boxes == b-> n_boxes &&
		memcmp( a-> boxes, b-> boxes, a-> n_boxes * sizeof( Box)) == 0;
}

Box
apc_region_get_box( Handle self)
{
	Box zero = {0,0,0,0};
	return ( RGN(self)-> n_boxes > 0) ? img_region_box( RGN(self)) : zero;
}

Bool
apc_region_is_empty( Handle self)
{
	return RGN(self)-> n_boxes == 0;
}

ApiHandle
apc_region_get_handle( Handle self)
{
	return ( ApiHandle) RGN(self);
}

PRegionRec
apc_region_copy_rects( Handle self)
{
	return prima_region_copy( RGN(self));
}
