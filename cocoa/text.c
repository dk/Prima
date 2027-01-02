/***********************************************************/
/*                                                         */
/*  Text output (cocoa)                                    */
/*                                                         */
/*  The advances are in points, so the text takes same     */
/*  place on any monitor; only the glyphs are drawn in     */
/*  pixels.                                                */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "private/Drawable.h"
#include "private/Image.h"

typedef struct {
	Matrix          matrix;      /* direction and the current transformation, no offset */
	Bool            straight;    /* matrix does nothing */
	Point           origin;      /* of the baseline, in points */
	int             scale;
	unsigned int    flags;       /* ggoXXX */
	ImgPaintContext ctx;
} TextOut;

static void
apply( TextOut * t, double x, double y, NPoint * p)
{
	p-> x = t-> matrix[0] * x + t-> matrix[2] * y;
	p-> y = t-> matrix[1] * x + t-> matrix[3] * y;
}

/* Returns false if there is nothing to draw */
static Bool
begin_text( Handle self, int x, int y, TextOut * t)
{
	DEFXX;
	PDrawable d = PDrawable( self);
	double dir = d-> font. direction;

	bzero( t, sizeof( TextOut));
	if ( !( t-> ctx. region = prima_gp_get_region( self))) return false;
	if ( t-> ctx. region-> n_boxes == 0) return false;

	t-> scale     = XX-> canvas-> scale;
	t-> origin. x = x;
	t-> origin. y = y;
	t-> straight  = dir == 0.0 && prima_matrix_is_translated_only( d-> current_state. matrix);
	prima_matrix_set_identity( t-> matrix);
	if ( !t-> straight) {
		Matrix r, m;
		double s = sin( dir / 57.29577951), c = cos( dir / 57.29577951);
		prima_matrix_set_identity( r);
		r[0] = c;
		r[1] = s;
		r[2] = -s;
		r[3] = c;
		COPY_MATRIX_WITHOUT_TRANSLATION( d-> current_state. matrix, m);
		prima_matrix_multiply( r, m, t-> matrix);
	}
	if ( !XX-> gp. text_baseline) {
		NPoint o;
		apply( t, 0, d-> font. descent, &o);
		t-> origin. x += floor( o. x + .5);
		t-> origin. y += floor( o. y + .5);
	}

	/* Text is always smooth, except where it cannot be. */
	t-> flags     = 0;
	t-> ctx. rop  = XX-> gp. rop;
	if ( XX-> flags. bitmap || ( XX-> gp. rop != ropCopyPut && XX-> gp. rop <= ropWhiteness)) {
		t-> flags |= ggoMonochrome;
		if ( t-> ctx. rop > ropWhiteness) t-> ctx. rop = ropCopyPut;
	} else {
		t-> flags |= ggoARGB;
		t-> ctx. rop = ropSrcOver | ropSrcAlpha | ( XX-> gp. alpha << ropSrcAlphaShift);
	}
	if ( t-> ctx. rop == ropNoOper) return false;
	memset( t-> ctx. pattern, 0xff, sizeof( FillPattern));
	Image_color2pixel(( Handle) &XX-> canvas-> image, XX-> gp. color,      ( Byte*) &t-> ctx. color);
	Image_color2pixel(( Handle) &XX-> canvas-> image, XX-> gp. back_color, ( Byte*) &t-> ctx. backColor);
	t-> ctx. transparent = true;
	return true;
}

/* Rectangle that is relative to the baseline, and is turned together with the
	text; in points, exclusive on the right and on the top. */
static void
draw_bar( Handle self, TextOut * t, double x1, double y1, double x2, double y2, Bool background)
{
	DEFXX;
	Handle canvas = ( Handle) &XX-> canvas-> image;
	ImgPaintContext ctx = t-> ctx;
	int s = t-> scale, ox = ( t-> origin. x + XX-> canvas_offset. x) * s, oy = ( t-> origin. y + XX-> canvas_offset. y) * s;

	if ( background) memcpy( &ctx. color, &ctx. backColor, sizeof( ctx. color));
	if ( t-> straight) {
		int px1 = floor( x1 * s + .5), py1 = floor( y1 * s + .5);
		int px2 = floor( x2 * s + .5), py2 = floor( y2 * s + .5);
		img_bar( canvas, ox + px1, oy + py1, px2 - px1, py2 - py1, &ctx);
	} else {
		NPoint p[4];
		int i;
		apply( t, x1, y1, p + 0);
		apply( t, x2, y1, p + 1);
		apply( t, x2, y2, p + 2);
		apply( t, x1, y2, p + 3);
		for ( i = 0; i < 4; i++) {
			p[i]. x = p[i]. x * s + ox;
			p[i]. y = p[i]. y * s + oy;
		}
		if ( t-> flags & ggoMonochrome) {
			Point ip[4];
			PRegionRec r, r2;
			for ( i = 0; i < 4; i++) {
				ip[i]. x = floor( p[i]. x + .5);
				ip[i]. y = floor( p[i]. y + .5);
			}
			if (( r = img_region_polygon( ip, 4, fmWinding | fmOverlay))) {
				if (( r2 = prima_region_combine( r, ctx. region, rgnopIntersect))) {
					Box b = img_region_box( r2);
					ctx. region = r2;
					if ( r2-> n_boxes > 0)
						img_bar( canvas, b. x, b. y, b. width, b. height, &ctx);
					free( r2);
				}
				free( r);
			}
		} else
			img_aafill( canvas, p, 4, fmWinding, &ctx);
	}
}

static void
draw_background( Handle self, TextOut * t, int advance, Point overhangs)
{
	PFont f = &PDrawable( self)-> font;
	draw_bar( self, t, -overhangs. x, -f-> descent, advance + overhangs. y, f-> ascent, true);
}

static void
draw_lines( Handle self, TextOut * t, int advance)
{
	PFont f = &PDrawable( self)-> font;
	int h = ( f-> underlineThickness > 0) ? f-> underlineThickness : 1;
	if ( f-> style & fsStruckOut) {
		int y = ( f-> ascent - f-> internalLeading) / 3 - ( h - 1) / 2;
		draw_bar( self, t, 0, y, advance, y + h, false);
	}
	if ( f-> style & fsUnderlined) {
		int y = f-> underlinePosition - ( h - 1) / 2;
		draw_bar( self, t, 0, y, advance, y + h, false);
	}
}

/* one bit per pixel to eight */
static Byte *
expand_bits( Byte * bits, Point size)
{
	int x, y, from = LINE_SIZE( size. x, imbpp1), to = LINE_SIZE( size. x, imbpp8);
	Byte * ret = malloc( to * size. y + 1);
	if ( ret) for ( y = 0; y < size. y; y++) for ( x = 0; x < size. x; x++)
		ret[ y * to + x] = ( bits[ y * from + x / 8] & ( 0x80 >> ( x % 8))) ? 0xff : 0;
	free( bits);
	return ret;
}

/* Some fonts have both outlines and small ready-made bitmaps. The bitmaps are
	black and white, and are not for the text that is smooth, so are only used if
	there is nothing else. */
static Byte *
get_glyph( Handle self, TextOut * t, unsigned int index, Point * offset, Point * size, int * bpp)
{
	FT_Face face = X(self)-> font-> ft_face;
	Byte * bits;

	if ( t-> flags & ggoMonochrome)
		return prima_ft_get_glyph_bitmap( face, index, FT_LOAD_RENDER | FT_LOAD_MONOCHROME, offset, size, NULL, bpp);
	if ( apc_font_has_color( self))
		return prima_ft_get_glyph_bitmap( face, index, FT_LOAD_RENDER | FT_LOAD_COLOR, offset, size, NULL, bpp);
	if (( bits = prima_ft_get_glyph_bitmap( face, index, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP, offset, size, NULL, bpp)))
		return bits;
	if ( !( bits = prima_ft_get_glyph_bitmap( face, index, FT_LOAD_RENDER | FT_LOAD_MONOCHROME, offset, size, NULL, bpp)))
		return NULL;
	*bpp = 8;
	return expand_bits( bits, *size);
}

/* pen is relative to the origin, in points, not transformed */
static void
draw_glyph( Handle self, TextOut * t, unsigned int index, double pen_x, double pen_y)
{
	DEFXX;
	Byte * bits;
	Point offset, size;
	NPoint pen;
	Icon glyph;
	int bpp, x, y;

	if ( !( bits = get_glyph( self, t, index, &offset, &size, &bpp)))
		return;
	if ( size. x > 0 && size. y > 0) {
		apply( t, pen_x, pen_y, &pen);
		x = ( t-> origin. x + XX-> canvas_offset. x) * t-> scale + floor( pen. x * t-> scale + .5) + offset. x;
		y = ( t-> origin. y + XX-> canvas_offset. y) * t-> scale + floor( pen. y * t-> scale + .5) + offset. y;
		bzero( &glyph, sizeof( glyph));
		img_fill_dummy(( PImage) &glyph, size. x, size. y,
			( bpp == 32) ? imRGB : ( bpp | imGrayScale), bits, NULL);
		if ( bpp == 32) {
			glyph. mask     = bits + glyph. dataSize;
			glyph. maskType = imbpp8;
			glyph. maskLine = LINE_SIZE( size. x, imbpp8);
			glyph. maskSize = glyph. maskLine * size. y;
		}
		if (
			x < XX-> canvas-> image. w && x + size. x > 0 &&
			y < XX-> canvas-> image. h && y + size. y > 0
		) {
			ImgPaintContext ctx = t-> ctx;
			img_plot_glyph(( Handle) &XX-> canvas-> image, &glyph, x, y, &ctx);
		}
	}
	free( bits);
}

Bool
apc_gp_text_out( Handle self, const char * text, int x, int y, int len, int flags)
{
	DEFXX;
	TextOut t;
	Point overhangs = {0,0};
	int i, advance = 0, bytelen = 0;
	uint16_t *glyphs;
	int *pos;
	FT_Face face;

	if ( !XX-> canvas || !XX-> font) return false;
	if ( len <= 0) return true;
	if ( !begin_text( self, x, y, &t)) return true;
	if ( flags & toUTF8) bytelen = strlen( text);

	/* the position is counted in points, so is not the glyphs' size */
	if ( !( pos = malloc( len * ( sizeof( int) + sizeof( uint16_t))))) return false;
	glyphs = ( uint16_t*)( pos + len);

	prima_font_use( self, 1);
	face = XX-> font-> ft_face;
	if ( XX-> gp. text_opaque) {
		advance = prima_fq_get_text_width( self, text, len, flags & ~toGlyphs, &overhangs);
		draw_background( self, &t, advance, overhangs);
		advance = 0;
	}
	for ( i = 0; i < len; i++) {
		uint32_t c;
		if ( flags & toUTF8) {
			unsigned int charlen;
			c = prima_utf8_uvchr( text, bytelen, &charlen);
			if ( charlen == 0) break;
			text    += charlen;
			bytelen -= charlen;
		} else {
			c = (( Byte*) text)[i];
			if ( c > 127) c = XX-> fc_map8[ c - 128];
		}
		glyphs[i] = FcFreeTypeCharIndex( face, c);
		pos[i]    = advance;
		if ( prima_ft_load_glyph( face, glyphs[i], FT_LOAD_IGNORE_TRANSFORM | FT_LOAD_NO_BITMAP) == 0)
			advance += FT266_to_short( face-> glyph-> advance. x);
	}
	len = i;

	prima_font_use( self, t. scale);
	for ( i = 0; i < len; i++)
		draw_glyph( self, &t, glyphs[i], pos[i], 0);
	if ( PDrawable( self)-> font. style & ( fsUnderlined | fsStruckOut))
		draw_lines( self, &t, advance);
	prima_font_use( self, 1);
	free( pos);
	return true;
}

Bool
apc_gp_glyphs_out( Handle self, PGlyphsOutRec g, int x, int y)
{
	DEFXX;
	TextOut t;
	SaveFont save;
	int i, advance = 0;

	if ( !XX-> canvas || !XX-> font) return false;
	if ( g-> len <= 0) return true;
	if ( !begin_text( self, x, y, &t)) return true;

	if ( XX-> gp. text_opaque) {
		Point overhangs = {0,0};
		int w;
		prima_font_use( self, 1);
		w = prima_fq_get_glyphs_width( self, g, toAddOverhangs, &overhangs);
		if ( g-> advances) {
			for ( i = w = 0; i < g-> len; i++) w += g-> advances[i];
		} else
			w -= overhangs. x + overhangs. y;
		draw_background( self, &t, w, overhangs);
	}

	CDrawable( self)-> save_font( self, &save);
	for ( i = 0; i < g-> len; i++) {
		int w = 0;
		double dx = 0, dy = 0;
		if ( g-> fonts && !CDrawable( self)-> switch_font( self, &save, g-> fonts[i])) continue;
		if ( g-> advances)
			w = g-> advances[i];
		else {
			FT_Face face = XX-> font-> ft_face;
			prima_font_use( self, 1);
			if ( prima_ft_load_glyph( face, g-> glyphs[i], FT_LOAD_IGNORE_TRANSFORM | FT_LOAD_NO_BITMAP) == 0)
				w = FT266_to_short( face-> glyph-> advance. x);
		}
		if ( g-> positions) {
			dx = g-> positions[ i * 2];
			dy = g-> positions[ i * 2 + 1];
		}
		prima_font_use( self, t. scale);
		draw_glyph( self, &t, g-> glyphs[i], advance + dx, dy);
		advance += w;
	}
	CDrawable( self)-> restore_font( self, &save);

	if ( PDrawable( self)-> font. style & ( fsUnderlined | fsStruckOut))
		draw_lines( self, &t, advance);
	prima_font_use( self, 1);
	return true;
}
