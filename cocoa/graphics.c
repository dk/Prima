/***********************************************************/
/*                                                         */
/*  Graphic state and drawing (cocoa)                      */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "private/Image.h"
#include "Region.h"

#define SORT(a,b)       { int swp; if ((a) > (b)) { swp=(a); (a)=(b); (b)=swp; }}

typedef struct
{
	GPState               gp;
	Font                  font;
	Handle                fill_image;
	Bool                  in_paint;
	GCStorageFunction    *destructor;
	unsigned int          user_data_size;
	Byte                  user_data[1];
} PaintState, *PPaintState;

/* canvas */

void
prima_canvas_done( Canvas * c)
{
	free( c-> image. data);
	free( c-> image. mask);
	bzero( c, sizeof( Canvas));
}

/* the content is lost if the size is changed */
Bool
prima_canvas_resize( Canvas * c, Point size, int scale, int type, Bool layered)
{
	PIcon i = &c-> image;
	int w = size. x * scale, h = size. y * scale;
	Byte *data, *mask = NULL;

	if (
		i-> data && i-> w == w && i-> h == h && c-> scale == scale &&
		i-> type == type && !!i-> mask == !!layered
	) return true;
	if ( w <= 0 || h <= 0) return false;

	if ( !( data = malloc(( size_t) LINE_SIZE( w, type) * h))) return false;
	if ( layered && !( mask = malloc(( size_t) LINE_SIZE( w, imbpp8) * h))) {
		free( data);
		return false;
	}
	prima_canvas_done( c);

	img_fill_dummy(( PImage) i, w, h, type, data, ( type == imBW) ? stdmono_palette : NULL);
	memset( data, layered ? 0 : 0xff, i-> dataSize);
	if ( layered) {
		i-> self      = CIcon;
		i-> mask      = mask;
		i-> maskType  = imbpp8;
		i-> maskLine  = LINE_SIZE( w, imbpp8);
		i-> maskSize  = i-> maskLine * h;
		memset( mask, 0, i-> maskSize);
	}
	c-> scale = scale;
	return true;
}

/* clipping */

static void
forget_region( Handle self)
{
	DEFXX;
	free( XX-> clip_region);
	XX-> clip_region = NULL;
}

/* the rectangle in points, inclusive-inclusive, to pixels, inclusive-exclusive */
static Rect
to_pixels( Handle self, int x1, int y1, int x2, int y2)
{
	DEFXX;
	int s = XX-> canvas-> scale;
	Rect r;
	SORT( x1, x2);
	SORT( y1, y2);
	r. left   = ( x1 + XX-> canvas_offset. x) * s;
	r. bottom = ( y1 + XX-> canvas_offset. y) * s;
	r. right  = ( x2 + XX-> canvas_offset. x + 1) * s;
	r. top    = ( y2 + XX-> canvas_offset. y + 1) * s;
	return r;
}

PRegionRec
prima_gp_get_region( Handle self)
{
	DEFXX;
	Rect r = { 0, 0, XX-> size. x - 1, XX-> size. y - 1 };
	PRegionRec rgn;
	int i;

	if ( !XX-> flags. paint || !XX-> canvas) return NULL;
	if ( XX-> clip_region) return XX-> clip_region;

	rgn = prima_region_new( &r);
	if ( rgn && XX-> paint_region) prima_region_apply( &rgn, XX-> paint_region, rgnopIntersect);
	if ( rgn && XX-> gp. region)   prima_region_apply( &rgn, XX-> gp. region, rgnopIntersect);
	if ( !rgn) return NULL;

	for ( i = 0; i < rgn-> n_boxes; i++) {
		Box * b = rgn-> boxes + i;
		Rect p = to_pixels( self, b-> x, b-> y, b-> x + b-> width - 1, b-> y + b-> height - 1);
		b-> x      = p. left;
		b-> y      = p. bottom;
		b-> width  = p. right - p. left;
		b-> height = p. top - p. bottom;
	}

	return XX-> clip_region = rgn;
}

Rect
apc_gp_get_clip_rect( Handle self)
{
	DEFXX;
	Rect r = { 0, 0, XX-> size. x - 1, XX-> size. y - 1 };
	PRegionRec a[2];
	int i;

	a[0] = XX-> flags. paint ? XX-> paint_region : NULL;
	a[1] = XX-> gp. region;
	for ( i = 0; i < 2; i++) if ( a[i]) {
		Box b = img_region_box( a[i]);
		if ( r. left   < b. x) r. left   = b. x;
		if ( r. bottom < b. y) r. bottom = b. y;
		if ( r. right  > b. x + b. width  - 1) r. right = b. x + b. width  - 1;
		if ( r. top    > b. y + b. height - 1) r. top   = b. y + b. height - 1;
	}
	return r;
}

static Bool
change_region( Handle self, PRegionRec rgn)
{
	DEFXX;
	if ( !rgn) return false;
	free( XX-> gp. region);
	XX-> gp. region = rgn;
	forget_region( self);
	return true;
}

Bool
apc_gp_set_clip_rect( Handle self, Rect r)
{
	if ( !X(self)-> flags. paint) return false;
	SORT( r. left,   r. right);
	SORT( r. bottom, r. top);
	return change_region( self, prima_region_new( &r));
}

Bool
apc_gp_set_region( Handle self, Handle rgn)
{
	DEFXX;
	if ( !XX-> flags. paint || !XX-> canvas) return false;
	if ( rgn) return change_region( self, prima_region_copy( prima_region_get( rgn)));
	free( XX-> gp. region);
	XX-> gp. region = NULL;
	forget_region( self);
	return true;
}

Bool
apc_gp_get_region( Handle self, Handle rgn)
{
	DEFXX;
	PRegionRec r, dst;

	if ( !XX-> flags. paint) return false;
	if ( !XX-> gp. region) return false;
	if ( !rgn) return true;

	r = XX-> paint_region ?
		prima_region_combine( XX-> gp. region, XX-> paint_region, rgnopIntersect) :
		prima_region_copy( XX-> gp. region);
	if ( !r) return false;
	dst = prima_region_get( rgn);
	free( dst);
	(( PCocoaSysData)( PComponent( rgn)-> sysData))-> region. rec = r;
	return true;
}

/* graphic state */

static void
unref_tile( PFillTile t)
{
	if ( !t || --t-> refcnt > 0) return;
	Object_destroy( t-> image);
	free( t);
}

Bool
apc_gp_init( Handle self)
{
	DEFXX;
	GPState * gp = &XX-> gp;

	XX-> type. drawable = true;
	bzero( gp, sizeof( GPState));
	gp-> back_color = 0xffffff;
	gp-> alpha      = 255;
	gp-> fill_mode  = fmOverlay;
	gp-> rop        = ropCopyPut;
	gp-> rop2       = ropNoOper;
	gp-> n_dashes   = 1;
	gp-> dashes[0]  = 1;
	memset( gp-> fill_pattern, 0xff, sizeof( FillPattern));
	return true;
}

Bool
apc_gp_push( Handle self, GCStorageFunction * destructor, void * user_data, unsigned int user_data_size)
{
	DEFXX;
	PPaintState state;

	if ( !XX-> gp_stack && !( XX-> gp_stack = plist_create( 4, 4))) return false;
	if ( !( state = malloc( sizeof( PaintState) + user_data_size))) return false;
	state-> gp             = XX-> gp;
	if ( XX-> gp. region && !( state-> gp. region = prima_region_copy( XX-> gp. region))) {
		free( state);
		return false;
	}
	if ( XX-> gp. fill_tile) XX-> gp. fill_tile-> refcnt++;
	state-> font           = PDrawable( self)-> font;
	state-> in_paint       = XX-> flags. paint;
	state-> destructor     = destructor;
	state-> user_data_size = user_data_size;
	if ( user_data_size > 0) memcpy( state-> user_data, user_data, user_data_size);
	if (( state-> fill_image = PDrawable( self)-> fillPatternImage))
		protect_object( state-> fill_image);
	list_add( XX-> gp_stack, ( Handle) state);
	return true;
}

Bool
apc_gp_pop( Handle self, void * user_data)
{
	DEFXX;
	PPaintState state;

	if ( !XX-> gp_stack || XX-> gp_stack-> count <= 0) return false;
	state = ( PPaintState) list_at( XX-> gp_stack, XX-> gp_stack-> count - 1);
	list_delete_at( XX-> gp_stack, XX-> gp_stack-> count - 1);

	if ( user_data) memcpy( user_data, state-> user_data, state-> user_data_size);
	free( XX-> gp. region);
	unref_tile( XX-> gp. fill_tile);
	XX-> gp = state-> gp;
	forget_region( self);
	if ( state-> in_paint) {
		PDrawable( self)-> font = state-> font;
		apc_gp_set_font( self, &PDrawable( self)-> font);
	}
	if ( PDrawable( self)-> fillPatternImage)
		unprotect_object( PDrawable( self)-> fillPatternImage);
	PDrawable( self)-> fillPatternImage = state-> fill_image;
	free( state);
	return true;
}

static void
cleanup_stack( Handle self, int depth)
{
	DEFXX;
	while ( XX-> gp_stack && XX-> gp_stack-> count > depth) {
		PPaintState state = ( PPaintState) list_at( XX-> gp_stack, XX-> gp_stack-> count - 1);
		if ( state-> destructor)
			state-> destructor( self, state-> user_data, state-> user_data_size, state-> in_paint);
		if ( state-> fill_image)
			unprotect_object( state-> fill_image);
		free( state-> gp. region);
		unref_tile( state-> gp. fill_tile);
		list_delete_at( XX-> gp_stack, XX-> gp_stack-> count - 1);
		free( state);
	}
}

Bool
apc_gp_done( Handle self)
{
	DEFXX;
	if ( !XX) return false;
	if ( XX-> gp_stack) {
		cleanup_stack( self, 0);
		plist_destroy( XX-> gp_stack);
		XX-> gp_stack = NULL;
	}
	free( XX-> gp. region);
	XX-> gp. region = NULL;
	unref_tile( XX-> gp. fill_tile);
	XX-> gp. fill_tile = NULL;
	free( XX-> paint_region);
	XX-> paint_region = NULL;
	forget_region( self);
	if ( XX-> font) XX-> font-> lock_cnt--;
	XX-> font = NULL;
	return true;
}

void
prima_gp_begin_paint( Handle self, Canvas * c, Point offset, PRegionRec paint_region)
{
	DEFXX;
	apc_gp_push( self, NULL, NULL, 0);
	XX-> flags. paint    = true;
	XX-> canvas          = c;
	XX-> canvas_offset   = offset;
	XX-> paint_region    = paint_region;
	free( XX-> gp. region);
	XX-> gp. region      = NULL;
	forget_region( self);
	apc_gp_set_font( self, &PDrawable( self)-> font);
	if ( PDrawable( self)-> fillPatternImage && PObject( PDrawable( self)-> fillPatternImage)-> stage == csNormal)
		apc_gp_set_fill_image( self, PDrawable( self)-> fillPatternImage);
}

void
prima_gp_end_paint( Handle self)
{
	DEFXX;
	int i;

	/* pushes that were not popped while painting */
	if ( XX-> gp_stack) {
		for ( i = XX-> gp_stack-> count - 1; i >= 0; i--)
			if ( !(( PPaintState) list_at( XX-> gp_stack, i))-> in_paint) break;
		if ( i >= 0) cleanup_stack( self, i + 1);
	}
	if ( XX-> gp_stack && XX-> gp_stack-> count > 0)
		PDrawable( self)-> font = (( PPaintState) list_at( XX-> gp_stack, XX-> gp_stack-> count - 1))-> font;
	XX-> flags. paint = false;
	XX-> canvas       = NULL;
	free( XX-> paint_region);
	XX-> paint_region = NULL;
	forget_region( self);
	apc_gp_pop( self, NULL);
	if ( XX-> font) XX-> font-> lock_cnt--;
	XX-> font = NULL;
}

#define ACCESSORS(type,name,field)                 \
type                                               \
apc_gp_get_##name( Handle self)                    \
{                                                  \
	return X(self)-> gp. field;                \
}                                                  \
Bool                                               \
apc_gp_set_##name( Handle self, type value)        \
{                                                  \
	X(self)-> gp. field = value;               \
	return true;                               \
}
ACCESSORS( int,   alpha,               alpha)
ACCESSORS( int,   fill_mode,           fill_mode)
ACCESSORS( Point, fill_pattern_offset, fill_pattern_offset)
ACCESSORS( int,   rop,                 rop)
ACCESSORS( int,   rop2,                rop2)
ACCESSORS( Bool,  text_opaque,         text_opaque)
ACCESSORS( Bool,  text_out_baseline,   text_baseline)

Bool
apc_gp_get_antialias( Handle self)
{
	return X(self)-> gp. antialias;
}

Bool
apc_gp_set_antialias( Handle self, Bool antialias)
{
	DEFXX;
	if ( antialias && XX-> flags. bitmap) return false;
	XX-> gp. antialias = antialias;
	return true;
}

Bool
apc_gp_can_draw_alpha( Handle self)
{
	return !X(self)-> flags. bitmap;
}

Color
apc_gp_get_color( Handle self)
{
	return X(self)-> gp. color;
}

Color
apc_gp_get_back_color( Handle self)
{
	return X(self)-> gp. back_color;
}

static Color
map_color( Handle self, Color color)
{
	return X(self)-> type. widget ?
		apc_widget_map_color( self, color) :
		prima_map_color( color);
}

Bool
apc_gp_set_color( Handle self, Color color)
{
	X(self)-> gp. color = map_color( self, color);
	return true;
}

Bool
apc_gp_set_back_color( Handle self, Color color)
{
	X(self)-> gp. back_color = map_color( self, color);
	return true;
}

Color
apc_gp_get_nearest_color( Handle self, Color color)
{
	return map_color( self, color);
}

FillPattern *
apc_gp_get_fill_pattern( Handle self)
{
	return &X(self)-> gp. fill_pattern;
}

Bool
apc_gp_set_fill_pattern( Handle self, FillPattern pattern)
{
	DEFXX;
	memcpy( XX-> gp. fill_pattern, pattern, sizeof( FillPattern));
	unref_tile( XX-> gp. fill_tile);
	XX-> gp. fill_tile = NULL;
	return true;
}

Bool
apc_gp_set_fill_image( Handle self, Handle image)
{
	DEFXX;
	PFillTile t;
	PImage i = PImage( image);
	int type;

	if ( !XX-> flags. paint) return true; /* set when painting starts */
	if ( !i-> data || !( t = malloc( sizeof( FillTile)))) return false;
	if ( !( t-> image = CImage( image)-> dup( image))) {
		free( t);
		return false;
	}
	t-> refcnt     = 1;
	t-> has_mask   = kind_of( image, CIcon);
	t-> two_colors = i-> type == imBW && !t-> has_mask;
	type = ( XX-> flags. bitmap || i-> type == imBW) ? imBW : imRGB;
	if ( i-> type != type) CImage( t-> image)-> set_type( t-> image, type);
	unref_tile( XX-> gp. fill_tile);
	XX-> gp. fill_tile = t;
	return true;
}

PRGBColor
apc_gp_get_physical_palette( Handle self, int * colors)
{
	*colors = 0;
	return NULL;
}

Bool
apc_gp_set_palette( Handle self)
{
	return true;
}

int
apc_gp_get_line_pattern( Handle self, unsigned char * buffer)
{
	GPState * gp = &X(self)-> gp;
	memcpy( buffer, gp-> dashes, gp-> n_dashes);
	return gp-> n_dashes;
}

Bool
apc_gp_set_line_pattern( Handle self, unsigned char * pattern, int len)
{
	GPState * gp = &X(self)-> gp;
	if ( len < 0) return false;
	if ( len > sizeof( gp-> dashes)) len = sizeof( gp-> dashes);
	gp-> n_dashes = len;
	memcpy( gp-> dashes, pattern, len);
	return true;
}

int
apc_gp_get_bpp( Handle self)
{
	return X(self)-> flags. bitmap ? 1 : 24;
}

ApiHandle
apc_gp_get_handle( Handle self)
{
	Canvas * c = X(self)-> canvas;
	return c ? ( ApiHandle) c-> image. data : NULL_HANDLE;
}

Point
apc_gp_get_resolution( Handle self)
{
	Point p = { COCOA_RESOLUTION, COCOA_RESOLUTION };
	return p;
}

/* drawing */

/* Returns false if transparency is not used. Otherwise replaces the raster
	operation with the blending one, that respects alpha. */
Bool
prima_gp_use_alpha( Handle self, int * rop)
{
	DEFXX;
	Bool layered = XX-> canvas && XX-> canvas-> image. mask;

	if ( XX-> flags. bitmap) {
		if ( *rop > ropWhiteness) *rop = ropCopyPut;
		return false;
	}
	if ( *rop > ropWhiteness || ( *rop == ropCopyPut && ( XX-> gp. alpha < 255 || layered))) {
		*rop = ropSrcOver | ropSrcAlpha | ( XX-> gp. alpha << ropSrcAlphaShift);
		return true;
	}
	return false;
}

static void
get_pixel_value( Handle self, Color color, ColorPixel * pixel)
{
	Image_color2pixel(( Handle) &X(self)-> canvas-> image, color, ( Byte*) pixel);
}

/* fills everything except tile */
static Bool
prepare_context( Handle self, PImgPaintContext ctx)
{
	DEFXX;
	bzero( ctx, sizeof( ImgPaintContext));
	if ( !( ctx-> region = prima_gp_get_region( self))) return false;
	if ( ctx-> region-> n_boxes == 0) return false;
	get_pixel_value( self, XX-> gp. color,      &ctx-> color);
	get_pixel_value( self, XX-> gp. back_color, &ctx-> backColor);
	ctx-> rop         = XX-> gp. rop;
	ctx-> transparent = XX-> gp. rop2 == ropNoOper;
	memset( ctx-> pattern, 0xff, sizeof( FillPattern));
	ctx-> linePattern = lpSolid;
	prima_gp_use_alpha( self, &ctx-> rop);
	return ctx-> rop != ropNoOper;
}

typedef struct {
	ImgPaintContext ctx;
	Handle          tile;       /* either imRGB or imBW; NULL if not used */
	Bool            has_mask, two_colors;
	int             tile_scale; /* pixels in a pixel of the tile */
	ColorPixel      zero, one;  /* colors of the image that is imBW */
	Image           stipple;
	Byte            bits[ 8 * 4];
} Fill;

/* shades of gray on a black and white surface */
static void
dither( Color c, PImgPaintContext ctx)
{
	static Byte bayer[4][4] = {{ 0, 8, 2, 10}, { 12, 4, 14, 6}, { 3, 11, 1, 9}, { 15, 7, 13, 5 }};
	int x, y, level = ((( c & 0xff) + (( c >> 8) & 0xff) + (( c >> 16) & 0xff)) * 16 + 382) / 765;

	if ( level == 0 || level == 16) return;
	for ( y = 0; y < 8; y++) {
		ctx-> pattern[y] = 0;
		for ( x = 0; x < 8; x++)
			if ( level > bayer[ y % 4][ x % 4])
				ctx-> pattern[y] |= 0x80 >> x;
	}
	memset( &ctx-> color, 0xff, 1);
	memset( &ctx-> backColor, 0, 1);
	ctx-> transparent = false;
}

/* The img_xxx functions count tiles from the corner of what is being filled,
	but here these are to be counted from the corner of the widget. Also, these
	want the tile to be a perl object, and the enlarged patterns are not. So
	tiles are painted here.

	coverage, if any, is imByte, says how much of each pixel is filled, and
	starts from the corner of the box that encloses the region */
static Bool
paint_tile( Handle self, PRegionRec rgn, Fill * f, PImage coverage)
{
	DEFXX;
	PIcon dst = &XX-> canvas-> image, t = PIcon( f-> tile);
	PImgPaintContext ctx = &f-> ctx;
	int rop = ctx-> rop, alpha = ( rop > ropWhiteness) ? (( rop >> ropSrcAlphaShift) & 0xff) : 0xff;
	BitBltProc * blt = ( rop > ropWhiteness) ? NULL : img_find_blt_proc( rop);
	Bool bitmap = dst-> type == imBW, stipple = f-> two_colors;
	Bool mask1 = f-> has_mask && t-> maskType == imbpp1, mask8 = f-> has_mask && !mask1;
	Box all = img_region_box( rgn), * box = rgn-> boxes;
	int i, x, y, s = f-> tile_scale, w = t-> w, h = t-> h;
	Byte * back = stipple ? ( Byte*) &ctx-> backColor : ( Byte*) f-> zero;
	Byte * fore = stipple ? ( Byte*) &ctx-> color     : ( Byte*) f-> one;

#define MOD(a,b) ((( a) % ( b) + ( b)) % ( b))
	for ( i = 0; i < rgn-> n_boxes; i++, box++) for ( y = box-> y; y < box-> y + box-> height; y++) {
		int ty    = MOD(( int) floor(( double)( y - ctx-> patternOffset. y) / s), h);
		Byte * sl = t-> data + ( size_t) ty * t-> lineSize;
		Byte * ml = f-> has_mask ? t-> mask + ( size_t) ty * t-> maskLine : NULL;
		Byte * dl = dst-> data + ( size_t) y * dst-> lineSize;
		Byte * al = dst-> mask ? dst-> mask + ( size_t) y * dst-> maskLine : NULL;
		Byte * cl = coverage ? coverage-> data + ( size_t)( y - all. y) * coverage-> lineSize - all. x : NULL;
		for ( x = box-> x; x < box-> x + box-> width; x++) {
			int tx = MOD(( int) floor(( double)( x - ctx-> patternOffset. x) / s), w), a = alpha, k;
			Byte * src;

			if ( bitmap || t-> type == imBW) {
				Bool set = ( sl[ tx / 8] & ( 0x80 >> ( tx % 8))) != 0;
				if ( stipple && !set && ctx-> transparent) continue;
				src = set ? fore : back;
			} else
				src = sl + tx * 3;
			if ( cl)    a = a * cl[x] / 255;
			if ( mask8) a = a * ml[tx] / 255;
			if ( a == 0) continue;

			if ( bitmap) {
				/* color is either 0 or 1 */
				Byte bit = 0x80 >> ( x % 8), sb = src[0] ? 0xff : 0, db = ( dl[ x / 8] & bit) ? 0xff : 0;
				if ( mask1 && ( ml[ tx / 8] & ( 0x80 >> ( tx % 8)))) continue;
				( blt ? blt : img_find_blt_proc( ropCopyPut))( &sb, &db, 1);
				if ( db & 1) dl[ x / 8] |= bit; else dl[ x / 8] &= ~bit;
				continue;
			}
			if ( mask1) {
				/* and-mask, then xor, as the icons are drawn */
				Byte m = ( ml[ tx / 8] & ( 0x80 >> ( tx % 8))) ? 0xff : 0;
				for ( k = 0; k < 3; k++) dl[ x * 3 + k] = ( dl[ x * 3 + k] & m) ^ src[k];
				if ( al && !m) al[x] = 0xff;
				continue;
			}
			if ( blt && a == 255) {
				blt( src, dl + x * 3, 3);
				if ( al) al[x] = 0xff;
				continue;
			}
			for ( k = 0; k < 3; k++)
				dl[ x * 3 + k] = ( src[k] * a + dl[ x * 3 + k] * ( 255 - a) + 127) / 255;
			if ( al) al[x] = ( 255 * a + al[x] * ( 255 - a) + 127) / 255;
		}
	}
#undef MOD
	return true;
}

/* selects what to fill with */
static Bool
prepare_fill( Handle self, Fill * f)
{
	DEFXX;
	PImgPaintContext ctx = &f-> ctx;
	int scale;
	static FillPattern solid = { 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff };

	bzero( f, sizeof( Fill));
	if ( !prepare_context( self, ctx)) return false;
	scale = XX-> canvas-> scale;
	f-> tile_scale = scale;

	if ( XX-> gp. fill_tile) {
		f-> tile       = XX-> gp. fill_tile-> image;
		f-> has_mask   = XX-> gp. fill_tile-> has_mask;
		f-> two_colors = XX-> gp. fill_tile-> two_colors;
		get_pixel_value( self, 0xffffff, &f-> one);
	} else if ( memcmp( XX-> gp. fill_pattern, solid, sizeof( solid)) == 0) {
		if ( XX-> flags. bitmap) dither( XX-> gp. color, ctx);
		return true;
	} else if ( scale == 1)
		memcpy( ctx-> pattern, XX-> gp. fill_pattern, sizeof( FillPattern));
	else {
		int i;
		/* same pattern, only larger; not a perl object */
		img_fill_dummy( &f-> stipple, 8, 8, imBW, f-> bits, stdmono_palette);
		for ( i = 0; i < 8; i++) f-> bits[ i * 4] = XX-> gp. fill_pattern[i];
		f-> tile       = ( Handle) &f-> stipple;
		f-> two_colors = true;
	}

	ctx-> patternOffset. x = ( XX-> gp. fill_pattern_offset. x + XX-> canvas_offset. x) * scale;
	ctx-> patternOffset. y = ( XX-> gp. fill_pattern_offset. y + XX-> canvas_offset. y) * scale;
	return true;
}

/* fills the region, that is in pixels, and is not clipped yet */
static Bool
fill_region( Handle self, PRegionRec rgn, Fill * f)
{
	Bool ok = true;
	Box box;
	ImgPaintContext c = f-> ctx;

	if ( !( c. region = prima_region_combine( rgn, f-> ctx. region, rgnopIntersect))) return false;
	if ( c. region-> n_boxes > 0) {
		box = img_region_box( c. region);
		ok = f-> tile ?
			paint_tile( self, c. region, f, NULL) :
			img_bar(( Handle) &X(self)-> canvas-> image, box. x, box. y, box. width, box. height, &c);
	}
	free( c. region);
	return ok;
}

Bool
apc_gp_clear( Handle self, int x1, int y1, int x2, int y2)
{
	DEFXX;
	ImgPaintContext ctx;
	Rect r;

	if ( !XX-> canvas) return false;
	if ( !prepare_context( self, &ctx)) return true;
	if ( x1 < 0 && y1 < 0 && x2 < 0 && y2 < 0) {
		x1 = y1 = 0;
		x2 = XX-> size. x - 1;
		y2 = XX-> size. y - 1;
	}
	memcpy( &ctx. color, &ctx. backColor, sizeof( ctx. color));
	ctx. transparent = false;
	/* alpha is for the main color only */
	if ( ctx. rop > ropWhiteness)
		ctx. rop = ropSrcOver | ropSrcAlpha | ( 0xff << ropSrcAlphaShift);
	r = to_pixels( self, x1, y1, x2, y2);
	return img_bar(( Handle) &XX-> canvas-> image, r. left, r. bottom, r. right - r. left, r. top - r. bottom, &ctx);
}

Bool
apc_gp_bars( Handle self, int nr, Rect *rr)
{
	DEFXX;
	Fill f;
	Bool ok = true;

	if ( !XX-> canvas) return false;
	if ( prepare_fill( self, &f)) while ( nr-- > 0) {
		Rect r = to_pixels( self, rr-> left, rr-> bottom, rr-> right, rr-> top);
		ImgPaintContext c = f. ctx; /* gets changed */
		rr++;
		if ( f. tile) {
			PRegionRec rgn;
			r. right--;
			r. top--;
			if ( r. left > r. right || r. bottom > r. top) continue;
			if ( !( ok = ( rgn = prima_region_new( &r)) != NULL)) break;
			ok = fill_region( self, rgn, &f);
			free( rgn);
			if ( !ok) break;
		} else if ( !( ok = img_bar(( Handle) &XX-> canvas-> image,
			r. left, r. bottom, r. right - r. left, r. top - r. bottom, &c))) break;
	}
	return ok;
}

Bool
apc_gp_fill_poly( Handle self, int n, Point * points)
{
	DEFXX;
	Fill f;
	Bool ok = true;

	if ( !XX-> canvas || n < 2) return false;
	if ( prepare_fill( self, &f)) {
		int i, scale = XX-> canvas-> scale;
		PRegionRec rgn = NULL;
		Point * p = malloc( sizeof( Point) * n);

		if ( p) {
			for ( i = 0; i < n; i++) {
				p[i]. x = ( points[i]. x + XX-> canvas_offset. x) * scale;
				p[i]. y = ( points[i]. y + XX-> canvas_offset. y) * scale;
			}
			rgn = img_region_polygon( p, n, XX-> gp. fill_mode);
			free( p);
		}
		/* the outline is as thick as a point is */
		for ( i = 1; rgn && i < scale && ( XX-> gp. fill_mode & fmOverlay); i++) {
			int j;
			for ( j = 0; j < 2; j++) {
				PRegionRec r = prima_region_copy( rgn);
				if ( !r) break;
				img_region_sort( r);
				img_region_offset( r, j ? 0 : 1, j ? 1 : 0);
				if ( j == 0 && i == 1) img_region_sort( rgn);
				prima_region_apply( &rgn, r, rgnopUnion);
				free( r);
			}
		}
		ok = rgn && fill_region( self, rgn, &f);
		free( rgn);
	}
	return ok;
}

/* the points are in pixels already */
static Bool
aa_fill( Handle self, int n, NPoint * p)
{
	DEFXX;
	Fill f;
	Bool ok = true;
	if ( prepare_fill( self, &f)) {
		if ( f. ctx. rop == ropCopyPut)
			f. ctx. rop = ropSrcOver | ropSrcAlpha | ( 0xff << ropSrcAlphaShift);
		if ( f. tile) {
			/* first find out how much of each pixel is covered */
			Image cover;
			ImgPaintContext c;
			Box b = img_region_box( f. ctx. region);
			int i;
			img_fill_dummy( &cover, b. width, b. height, imByte, NULL, std256gray_palette);
			if (( cover. data = malloc( cover. dataSize))) {
				bzero( cover. data, cover. dataSize);
				for ( i = 0; i < n; i++) { p[i]. x -= b. x; p[i]. y -= b. y; }
				bzero( &c, sizeof( c));
				memset( &c. color, 0xff, 1);
				memset( c. pattern, 0xff, sizeof( FillPattern));
				c. rop = ropSrcOver | ropSrcAlpha | ( 0xff << ropSrcAlphaShift);
				ok = img_aafill(( Handle) &cover, p, n, XX-> gp. fill_mode, &c) &&
					paint_tile( self, f. ctx. region, &f, &cover);
				free( cover. data);
			} else
				ok = false;
		} else
			ok = img_aafill(( Handle) &XX-> canvas-> image, p, n, XX-> gp. fill_mode, &f. ctx);
	}
	return ok;
}

Bool
apc_gp_aa_fill_poly( Handle self, int n, NPoint * points)
{
	DEFXX;
	NPoint * p;
	int i;
	Bool ok;

	if ( !XX-> canvas) return false;
	if ( XX-> flags. bitmap) {
		Point *ip;
		if ( XX-> gp. alpha < 0x7f) return true;
		if ( !( ip = prima_array_convert( n * 2, points, 'd', NULL, 'i'))) return false;
		ok = apc_gp_fill_poly( self, n, ip);
		free( ip);
		return ok;
	}
	if ( !( p = malloc( sizeof( NPoint) * n))) return false;
	for ( i = 0; i < n; i++) {
		p[i]. x = ( points[i]. x + XX-> canvas_offset. x) * XX-> canvas-> scale;
		p[i]. y = ( points[i]. y + XX-> canvas_offset. y) * XX-> canvas-> scale;
	}
	ok = aa_fill( self, n, p);
	free( p);
	return ok;
}

Bool
apc_gp_aa_bars( Handle self, int nr, NRect *rr)
{
	DEFXX;
	Bool ok = true;

	if ( !XX-> canvas) return false;
	for ( ; nr > 0 && ok; nr--, rr++) {
		int scale = XX-> canvas-> scale;
		double
			x1 = ( rr-> left   + XX-> canvas_offset. x)     * scale,
			y1 = ( rr-> bottom + XX-> canvas_offset. y)     * scale,
			x2 = ( rr-> right  + XX-> canvas_offset. x + 1) * scale,
			y2 = ( rr-> top    + XX-> canvas_offset. y + 1) * scale;
		if (
			!XX-> gp. antialias || XX-> flags. bitmap || (
				x1 == floor( x1) && y1 == floor( y1) &&
				x2 == floor( x2) && y2 == floor( y2)
		)) {
			Rect r = {
				floor( rr-> left  + .5), floor( rr-> bottom + .5),
				floor( rr-> right + .5), floor( rr-> top    + .5)
			};
			if ( XX-> flags. bitmap && XX-> gp. alpha < 0x7f) continue;
			ok = apc_gp_bars( self, 1, &r);
		} else {
			NPoint p[4] = {{x1,y1},{x2,y1},{x2,y2},{x1,y2}};
			ok = aa_fill( self, 4, p);
		}
	}
	return ok;
}

/* Lines are one point thick. Points go in runs, n points each. */

/* draws as many times as there are pixels in a point */
static Bool
stroke_scaled( Handle target, int n, Point * p, int scale, PImgPaintContext ctx)
{
	int dx, dy, i;
	Bool ok = true;
	for ( dy = 0; dy < scale && ok; dy++) for ( dx = 0; dx < scale && ok; dx++) {
		ImgPaintContext c = *ctx;
		for ( i = 0; i < n; i++) { p[i]. x += dx; p[i]. y += dy; }
		ok = img_polyline( target, n, p, &c);
		for ( i = 0; i < n; i++) { p[i]. x -= dx; p[i]. y -= dy; }
	}
	return ok;
}

/* The pixels must not be drawn twice when the result depends on what was there.
	So first collects the pixels in a bitmap, then paints these at once. */
static Bool
stroke_by_mask( Handle self, int n_runs, int n, Point * p, Bool gaps, PImgPaintContext ctx)
{
	Canvas * c = X(self)-> canvas;
	Image mask;
	PRegionRec rgn;
	ImgPaintContext mc;
	Box box = img_region_box( ctx-> region);
	int i, total = n_runs * n;
	Bool ok = true;

	img_fill_dummy( &mask, box. width, box. height, imBW, NULL, stdmono_palette);
	if ( !( mask. data = malloc( mask. dataSize))) return false;
	bzero( mask. data, mask. dataSize);

	bzero( &mc, sizeof( mc));
	mc. rop         = ropCopyPut;
	mc. transparent = true;
	mc. linePattern = gaps ? lpSolid : ctx-> linePattern;
	memset( &mc. color, 0xff, 1);
	for ( i = 0; i < total; i++) { p[i]. x -= box. x; p[i]. y -= box. y; }
	for ( i = 0; i < n_runs && ok; i++)
		ok = stroke_scaled(( Handle) &mask, n, p + i * n, c-> scale, &mc);
	if ( gaps) {
		/* everything but the dashes */
		mc. linePattern = ctx-> linePattern;
		bzero( &mc. color, 1);
		for ( i = 0; i < n_runs && ok; i++)
			ok = stroke_scaled(( Handle) &mask, n, p + i * n, c-> scale, &mc);
	}
	for ( i = 0; i < total; i++) { p[i]. x += box. x; p[i]. y += box. y; }

	if ( ok && ( ok = ( rgn = img_region_mask(( Handle) &mask)) != NULL)) {
		Fill f;
		bzero( &f, sizeof( f));
		f. ctx = *ctx;
		if ( gaps) memcpy( &f. ctx. color, &f. ctx. backColor, sizeof( f. ctx. color));
		img_region_offset( rgn, box. x, box. y);
		img_region_sort( rgn);
		if ( rgn-> n_boxes > 0) ok = fill_region( self, rgn, &f);
		free( rgn);
	}
	free( mask. data);
	return ok;
}

static Bool
stroke( Handle self, int n_runs, int n, Point * points)
{
	DEFXX;
	ImgPaintContext ctx;
	unsigned char lp[257];
	Point stack[64], *p = stack;
	int i, scale, total = n_runs * n;
	Bool ok = true, solid;

	if ( !XX-> canvas) return false;
	if ( n < 1 || n_runs < 1 || XX-> gp. n_dashes == 0) return true;
	if ( !prepare_context( self, &ctx)) return true;

	scale = XX-> canvas-> scale;
	solid = XX-> gp. n_dashes == 1;
	if ( !solid) {
		for ( i = 0; i < XX-> gp. n_dashes; i++) {
			int d = XX-> gp. dashes[i] * scale;
			lp[i] = ( d > 255) ? 255 : d;
		}
		lp[i] = 0;
		ctx. linePattern = lp;
	}

	if ( total > 64 && !( p = malloc( sizeof( Point) * total))) return false;
	for ( i = 0; i < total; i++) {
		p[i]. x = ( points[i]. x + XX-> canvas_offset. x) * scale;
		p[i]. y = ( points[i]. y + XX-> canvas_offset. y) * scale;
	}

	if ( ctx. rop == ropCopyPut) {
		if ( !solid && !ctx. transparent && scale > 1) {
			/* gaps first */
			ImgPaintContext c = ctx;
			memcpy( &c. color, &ctx. backColor, sizeof( c. color));
			c. linePattern = lpSolid;
			for ( i = 0; i < n_runs && ok; i++)
				ok = stroke_scaled(( Handle) &XX-> canvas-> image, n, p + i * n, scale, &c);
			ctx. transparent = true;
		}
		for ( i = 0; i < n_runs && ok; i++)
			ok = stroke_scaled(( Handle) &XX-> canvas-> image, n, p + i * n, scale, &ctx);
	} else if ( ctx. rop <= ropWhiteness && scale == 1) {
		for ( i = 0; i < n_runs && ok; i++) {
			ImgPaintContext c = ctx;
			ok = img_polyline(( Handle) &XX-> canvas-> image, n, p + i * n, &c);
		}
	} else {
		if ( !solid && !ctx. transparent)
			ok = stroke_by_mask( self, n_runs, n, p, true, &ctx);
		ok = ok && stroke_by_mask( self, n_runs, n, p, false, &ctx);
	}

	if ( p != stack) free( p);
	return ok;
}

Bool
apc_gp_draw_poly( Handle self, int numPts, Point * points)
{
	return stroke( self, 1, numPts, points);
}

Bool
apc_gp_draw_poly2( Handle self, int numPts, Point * points)
{
	return stroke( self, numPts / 2, 2, points);
}

Bool
apc_gp_line( Handle self, int x1, int y1, int x2, int y2)
{
	Point p[2] = {{x1,y1},{x2,y2}};
	return stroke( self, 1, 2, p);
}

Bool
apc_gp_rectangle( Handle self, int x1, int y1, int x2, int y2)
{
	Point p[5] = {{x1,y1},{x2,y1},{x2,y2},{x1,y2},{x1,y1}};
	return stroke( self, 1, 5, p);
}

Bool
apc_gp_flood_fill( Handle self, int x, int y, Color color, Bool singleBorder)
{
	DEFXX;
	Fill f;
	Bool ok = true;

	if ( !XX-> canvas) return false;
	if ( prepare_fill( self, &f)) {
		ColorPixel px;
		Rect r = to_pixels( self, x, y, x, y);
		bzero( &px, sizeof( px));
		get_pixel_value( self, map_color( self, color), &px);
		ok = img_flood_fill(( Handle) &XX-> canvas-> image, r. left, r. bottom, px, singleBorder, &f. ctx);
	}
	return ok;
}

/* pixels */

static Bool
is_inside( Handle self, int x, int y)
{
	DEFXX;
	Rect r;
	if ( !XX-> canvas || x < 0 || y < 0 || x >= XX-> size. x || y >= XX-> size. y) return false;
	r = to_pixels( self, x, y, x, y);
	return
		r. left >= 0 && r. right <= XX-> canvas-> image. w &&
		r. bottom >= 0 && r. top <= XX-> canvas-> image. h;
}

Color
apc_gp_get_pixel( Handle self, int x, int y)
{
	DEFXX;
	PIcon i;
	Rect r;
	Byte * p;

	if ( !is_inside( self, x, y)) return clInvalid;
	r = to_pixels( self, x, y, x, y);
	i = &XX-> canvas-> image;
	p = i-> data + i-> lineSize * r. bottom;
	if ( i-> type == imBW)
		return ( p[ r. left / 8] & ( 0x80 >> ( r. left % 8))) ? 0xffffff : 0;
	p += r. left * 3;
	return p[0] | ( p[1] << 8) | ( p[2] << 16);
}

Byte
apc_gp_get_mask_pixel( Handle self, int x, int y)
{
	DEFXX;
	Rect r;
	if ( !is_inside( self, x, y) || !XX-> canvas-> image. mask) return 0;
	r = to_pixels( self, x, y, x, y);
	return XX-> canvas-> image. mask[ XX-> canvas-> image. maskLine * r. bottom + r. left];
}

Bool
apc_gp_set_pixel( Handle self, int x, int y, Color color)
{
	DEFXX;
	ImgPaintContext ctx;
	Rect r;

	if ( !XX-> canvas) return false;
	if ( !prepare_context( self, &ctx)) return true;
	get_pixel_value( self, map_color( self, color), &ctx. color);
	r = to_pixels( self, x, y, x, y);
	return img_bar(( Handle) &XX-> canvas-> image, r. left, r. bottom, r. right - r. left, r. top - r. bottom, &ctx);
}

/* writes to the alpha channel only */
Bool
apc_gp_alpha( Handle self, int alpha, int x1, int y1, int x2, int y2)
{
	DEFXX;
	PIcon i;
	Image mask;
	ImgPaintContext ctx;
	Rect r;

	if ( !XX-> canvas) return false;
	i = &XX-> canvas-> image;
	if ( !i-> mask) return false;
	if ( x1 < 0 && y1 < 0 && x2 < 0 && y2 < 0) {
		x1 = y1 = 0;
		x2 = XX-> size. x - 1;
		y2 = XX-> size. y - 1;
	}
	if ( !prepare_context( self, &ctx)) return true;
	img_fill_dummy( &mask, i-> w, i-> h, imByte, i-> mask, std256gray_palette);
	memset( &ctx. color, alpha, 1);
	ctx. rop = ropCopyPut;
	r = to_pixels( self, x1, y1, x2, y2);
	return img_bar(( Handle) &mask, r. left, r. bottom, r. right - r. left, r. top - r. bottom, &ctx);
}

Bool
apc_gp_set_mask_pixel( Handle self, int x, int y, Byte pixel)
{
	return apc_gp_alpha( self, pixel, x, y, x, y);
}
