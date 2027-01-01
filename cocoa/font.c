/***********************************************************/
/*                                                         */
/*  Fonts (cocoa)                                          */
/*                                                         */
/*  Uses fontconfig and freetype, as the unix version      */
/*  does without X11. The part that talks to these is      */
/*  shared, see unix/fontconfig.c, unix/freetype.c, and    */
/*  unix/fontquery.c.                                      */
/*                                                         */
/*  The shared part works in 72 dpi, where the font size   */
/*  is same as the size in pixels. This is so for the      */
/*  images that are drawn on outside begin_paint, on all   */
/*  platforms. Everything else here is in                  */
/*  COCOA_RESOLUTION, so the sizes are converted.          */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "Application.h"
#include "private/Drawable.h"

#define MY_MATRIX (PDrawable(self)->current_state.matrix)
#define SYNTHETIC (fsUnderlined|fsOutline|fsStruckOut)

/* pixels per font size unit */
static double
get_factor( Handle self)
{
	return ( self && is_opt( optInFontQuery)) ? 1.0 : COCOA_RESOLUTION / 72.0;
}

const char *
prima_font_debug_style( int style)
{
	static char buf[16];
	char * p = buf;

	if ( style & fsBold)       *p++ = 'B';
	if ( style & fsThin)       *p++ = 'T';
	if ( style & fsItalic)     *p++ = 'I';
	if ( style & fsUnderlined) *p++ = 'U';
	if ( style & fsStruckOut)  *p++ = 'S';
	if ( style & fsOutline)    *p++ = 'O';
	if ( style & ~fsMask)      *p++ = '+';
	if ( style == 0)           *p++ = '0';
	*p = 0;

	return buf;
}

/* cache */

static void
unref_font( PCachedFont f)
{
	if ( --f-> ref_cnt > 0) return;
	prima_fq_free_cached_font( f);
	free( f);
}

static Bool
free_cached_entry( PCachedFont f, int key_len, void * key, void * dummy)
{
	unref_font( f);
	return false;
}

static Bool
cleanup_cached_entry( PCachedFont f, int key_len, void * key, void * dummy)
{
	if ( f-> lock_cnt > 0) return false;
	hash_delete( guts. font_hash, key, key_len, false);
	unref_font( f);
	return hash_count( guts. font_hash) < ( MAX_CACHED_FONTS / 2);
}

static void
build_key( PFontKey key, PFont font)
{
	Font f = *font;
	f. pitch &= fpMask;
	f. style &= fsMask & ~SYNTHETIC;
	bzero( key, sizeof( FontKey));
	key-> type = FONTKEY_FREETYPE;
	prima_fq_build_key( key, &f);
}

static void
store_font( PFont font, PCachedFont cf)
{
	FontKey key;
	build_key( &key, font);
	if ( hash_fetch( guts. font_hash, &key, sizeof( key))) return;
	cf-> ref_cnt++;
	hash_store( guts. font_hash, &key, sizeof( key), cf);
}

/* the result is valid for any size, as the key contains none */
static void
apply_synthetic_fields( PCachedFont cf, PFont source, PFont dest)
{
	dest-> style    |= source-> style & SYNTHETIC;
	dest-> direction = source-> direction;
	prima_fq_apply_synthetic_fields( cf, source, dest);
}

static PCachedFont
find_font( PFont font)
{
	Font source = *font;
	FontKey key;
	PCachedFont cf, found;

	build_key( &key, font);
	if (( cf = hash_fetch( guts. font_hash, &key, sizeof( key)))) {
		*font = cf-> font;
		bzero( &font-> undef, sizeof( font-> undef));
		apply_synthetic_fields( cf, &source, font);
		return cf;
	}

	if ( !( cf = malloc( sizeof( CachedFont)))) return NULL;
	bzero( cf, sizeof( CachedFont));
	cf-> type = FONTKEY_FREETYPE;

	font-> pitch  &= fpMask;
	font-> vector &= fvMask;
	font-> style  &= fsMask & ~SYNTHETIC;
	if ( !( found = prima_fq_match( font, source. undef. height, cf))) {
		free( cf);
		return NULL;
	}
	if ( found == cf) {
		bzero( &font-> undef, sizeof( font-> undef));
		/* The regular weight can be light enough to be reported as thin, as in Hiragino W3 */
		if ( !( source. style & fsThin)) font-> style &= ~fsThin;
		/* ... and its bold is Hiragino W6, that is too light to be reported as bold */
		if (( source. style & fsBold) && font-> weight > fwMedium) font-> style |= fsBold;
		cf-> font = *font;
	} else {
		/* another font from the cache is used instead */
		free( cf);
		cf = found;
	}
	apply_synthetic_fields( cf, &source, font);

	if ( hash_count( guts. font_hash) > MAX_CACHED_FONTS)
		hash_first_that( guts. font_hash, ( void*) cleanup_cached_entry, NULL, NULL, NULL);

	cf-> ref_cnt++;
	hash_store( guts. font_hash, &key, sizeof( key), cf);
	store_font( font, cf);
	if (( source. pitch & fpMask) == fpDefault && font-> pitch != fpDefault) {
		Font f = *font;
		f. pitch = fpDefault;
		store_font( &f, cf);
	}

	return cf;
}

PCachedFont
prima_font_pick( PFont source, Matrix matrix, PFont dest, unsigned int selection)
{
	if ( !dest) dest = source;
	Drawable_font_add( NULL_HANDLE, source, dest);
	return find_font( dest);
}

/* same, but the size is not in pixels */
static PCachedFont
pick_scaled( Handle self, PFont font)
{
	PCachedFont cf;
	double factor = get_factor( self);

	if ( !font-> undef. size) font-> size *= factor;
	cf = find_font( font);
	font-> size = FONT_SIZE_ROUND( font-> size / factor);
	if ( cf) font-> xDeviceRes = font-> yDeviceRes = 72 * factor + .5;
	return cf;
}

/* subsystem */

static Bool
has_family( const char * name)
{
	Bool ret;
	FcPattern * pat = FcPatternCreate();
	FcObjectSet * os = FcObjectSetBuild( FC_FAMILY, (void*) 0);
	FcFontSet * s;
	FcPatternAddString( pat, FC_FAMILY, ( FcChar8*) name);
	s = FcFontList( NULL, pat, os);
	ret = s && s-> nfont > 0;
	if ( s) FcFontSetDestroy( s);
	FcObjectSetDestroy( os);
	FcPatternDestroy( pat);
	return ret;
}

/* Fontconfig knows nothing about what is customary on MacOSX, and can choose
	any font that has the needed characters */
static const char *
get_default_family( void)
{
	static const char * japanese[] = { "Hiragino Kaku Gothic ProN", "Hiragino Sans", NULL };
	const char ** f, * lang;

	if ( !( lang = getenv( "LC_ALL")) || !*lang)
		if ( !( lang = getenv( "LC_CTYPE")) || !*lang)
			lang = getenv( "LANG");
	if (( lang && strncmp( lang, "ja", 2) == 0) || prima_native_is_japanese())
		for ( f = japanese; *f; f++)
			if ( has_family( *f)) return *f;
	return "Default";
}

static Bool
has_high_bytes( const char * s)
{
	while ( *s) if ( *(( Byte*) s++) > 0x7f) return true;
	return false;
}

/* find_font() reports the weights such as in Hiragino W3 and W6 as regular and bold,
	when a family has nothing closer. Register these in the font mapper accordingly,
	otherwise text_shape won't find them there */
static void
register_regular_and_bold( void)
{
	int i, n, slant, weight;
	FcChar8 * name;
	FcPattern * pat = FcPatternCreate();
	FcObjectSet * os = FcObjectSetBuild( FC_FAMILY, FC_WEIGHT, FC_SLANT, (void*) 0);
	FcFontSet * s;

	FcPatternAddBool( pat, FC_SCALABLE, 1);
	s = FcFontList( NULL, pat, os);
	FcObjectSetDestroy( os);
	FcPatternDestroy( pat);
	if ( !s) return;

	for ( i = 0; i < s-> nfont; i++) {
		unsigned int style;
		if ( FcPatternGetInteger( s-> fonts[i], FC_WEIGHT, 0, &weight) != FcResultMatch) continue;
		if ( weight <= FC_WEIGHT_LIGHT)
			style = fsNormal;
		else if ( weight < FC_WEIGHT_BOLD && weight * fwUltraBold / FC_WEIGHT_ULTRABOLD > fwMedium)
			style = fsBold;
		else
			continue;
		if (
			FcPatternGetInteger( s-> fonts[i], FC_SLANT, 0, &slant) == FcResultMatch &&
			( slant == FC_SLANT_ITALIC || slant == FC_SLANT_OBLIQUE)
		)
			style |= fsItalic;
		for ( n = 0; FcPatternGetString( s-> fonts[i], FC_FAMILY, n, &name) == FcResultMatch; n++) {
			PFont f = prima_font_mapper_save_font(( const char*) name, style);
			if ( !f) continue; /* has a proper one */
			f-> is_utf8. name = has_high_bytes(( const char*) name);
			f-> undef. vector = 0;
			f-> vector = fvOutline;
		}
	}
	FcFontSetDestroy( s);
}

Bool
prima_font_init( void)
{
	PFont f = &guts. default_font;
	uint32_t one = 1;

	guts. machine_byte_order = *(( Byte*) &one) ? LSBFirst : MSBFirst;
	guts. resolution. x = guts. resolution. y = COCOA_RESOLUTION;
	guts. font_hash     = hash_create();
	prima_fc_init();
	if ( !prima_ft_init()) return false;

	bzero( f, sizeof( Font));
	strcpy( f-> name, get_default_family());
	f-> size   = 12;
	f-> style  = fsNormal;
	f-> pitch  = fpDefault;
	f-> vector = fvDefault;
	f-> undef. height = f-> undef. width = f-> undef. vector = 1;
	if ( !apc_font_pick( NULL_HANDLE, f, NULL)) return false;
	f-> pitch = fpDefault;
	guts. default_font_ok = true;
	prima_fc_init_font_substitution();
	register_regular_and_bold();
	Fdebug("default font: %s %g, height %d", f-> name, f-> size, f-> height);

	return true;
}

void
prima_font_done( void)
{
	if ( !guts. font_hash) return;
	hash_first_that( guts. font_hash, ( void*) free_cached_entry, NULL, NULL, NULL);
	hash_destroy( guts. font_hash, false);
	guts. font_hash = NULL;
	prima_fc_done();
	prima_ft_done();
}

PFont
apc_font_default( PFont font)
{
	*font = guts. default_font;
	return font;
}

PFont
apc_sys_get_msg_font( PFont font)
{
	return apc_font_default( font);
}

PFont
apc_sys_get_caption_font( PFont font)
{
	return apc_font_default( font);
}

PFont
apc_menu_default_font( PFont font)
{
	return apc_font_default( font);
}

PFont
apc_popup_default_font( PFont font)
{
	return apc_font_default( font);
}

/* selection */

Bool
apc_font_pick( Handle self, PFont source, PFont dest)
{
	if ( !dest) dest = source;
	Drawable_font_add( NULL_HANDLE, source, dest);
	return pick_scaled( self, dest) != NULL;
}

Bool
apc_gp_set_font( Handle self, PFont font)
{
	DEFXX;
	PCachedFont cf;

	if ( !( cf = pick_scaled( self, font))) return false;
	cf-> lock_cnt++;
	if ( XX-> font) XX-> font-> lock_cnt--;
	XX-> font = cf;
	return prima_font_use( self, 1);
}

Bool
prima_font_use( Handle self, int scale)
{
	DEFXX;
	PFont f = &PDrawable( self)-> font;
	FT_Matrix m;
	int px;

	if ( !XX-> font) return false;

	px = f-> size * get_factor( self) + .5;
	if ( px < 1) px = 1;
	/* unix/fontquery.c takes the size for the other fonts from here */
	XX-> font-> font. size = px;

	prima_fc_set_font( self, f);
	FT_Set_Pixel_Sizes( XX-> font-> ft_face, px * scale, px * scale);
	m. xx = XX-> fc_font_matrix[0] * 0x10000L;
	m. yx = XX-> fc_font_matrix[1] * 0x10000L;
	m. xy = XX-> fc_font_matrix[2] * 0x10000L;
	m. yy = XX-> fc_font_matrix[3] * 0x10000L;
	/* slant first */
	m. xy += FT_MulFix( m. xx, XX-> font-> slant);
	m. yy += FT_MulFix( m. yx, XX-> font-> slant);
	FT_Set_Transform( XX-> font-> ft_face, &m, NULL);
	prima_ft_set_synthetic( XX-> font-> ft_face, XX-> font-> embolden, XX-> font-> slant, XX-> font-> font. pitch == fpFixed);
	return true;
}

Bool
apc_gp_set_text_matrix( Handle self, Matrix matrix)
{
	/* the matrix is read when it is needed */
	return true;
}

Bool
apc_font_begin_query( Handle self)
{
	return prima_fq_begin_query( self);
}

void
apc_font_end_query( Handle self)
{
	DEFXX;
	if ( XX-> font) XX-> font-> lock_cnt--;
	XX-> font = NULL;
}

/* information */

PFont
apc_fonts( Handle self, const char *facename, const char *encoding, int *retCount)
{
	*retCount = 0;
	return prima_fc_fonts( NULL, facename, encoding, retCount);
}

PHash
apc_font_encodings( Handle self)
{
	PHash hash = hash_create();
	if ( hash) prima_fc_font_encodings( hash);
	return hash;
}

int
apc_font_load( Handle self, char* filename)
{
	return prima_fc_load_font( filename);
}

Bool
apc_font_has_color( Handle self)
{
	DEFXX;
	if ( !XX-> font || XX-> flags. bitmap) return false;
	if ( XX-> font-> has_colors == 0)
		XX-> font-> has_colors = prima_ft_font_has_color( XX-> font-> ft_face) ? 1 : -1;
	return XX-> font-> has_colors > 0;
}

unsigned long *
apc_gp_get_font_ranges( Handle self, int * count)
{
	*count = 0;
	return X(self)-> font ? prima_fq_get_font_ranges( self, count) : NULL;
}

unsigned long *
apc_gp_get_mapper_ranges( PFont font, int * count, unsigned int * flags)
{
	return prima_fq_mapper_query_ranges( font, count, flags);
}

char *
apc_gp_get_font_languages( Handle self)
{
	return X(self)-> font ? prima_fq_get_font_languages( self) : NULL;
}

int
apc_gp_get_glyph_outline( Handle self, unsigned int index, unsigned int flags, int ** buffer)
{
	return prima_font_use( self, 1) ? prima_fq_get_glyph_outline( self, index, flags, buffer) : -1;
}

Byte*
apc_font_get_glyph_bitmap( Handle self, uint16_t index, unsigned int flags, PPoint offset, PPoint size, int *advance, int *bpp)
{
	return prima_font_use( self, 1) ?
		prima_fq_get_glyph_bitmap( self, index, flags, offset, size, advance, bpp) :
		NULL;
}

/* metrics; these are always in points */

#define CHECK_LENGTH(len) if ( len > 65535) len = 65535

PFontABC
apc_gp_get_font_abc( Handle self, int firstChar, int lastChar, int flags)
{
	return prima_font_use( self, 1) ?
		prima_fq_get_font_abc( self, firstChar, lastChar, flags) : NULL;
}

PFontABC
apc_gp_get_font_def( Handle self, int firstChar, int lastChar, int flags)
{
	return prima_font_use( self, 1) ?
		prima_fq_get_font_def( self, firstChar, lastChar, flags) : NULL;
}

int
apc_gp_get_text_width( Handle self, const char * text, int len, int flags)
{
	CHECK_LENGTH( len);
	return prima_font_use( self, 1) ?
		prima_fq_get_text_width( self, text, len, flags & ~toGlyphs, NULL) : 0;
}

int
apc_gp_get_glyphs_width( Handle self, PGlyphsOutRec t, int flags)
{
	CHECK_LENGTH( t-> len);
	return prima_font_use( self, 1) ?
		prima_fq_get_glyphs_width( self, t, flags, NULL) : 0;
}

Point *
prima_get_text_box( Handle self, Point ovx, int advance)
{
	Point *pt;

	if ( !( pt = ( Point *) malloc( sizeof( Point) * 5))) return NULL;
	ovx. x = ( ovx. x < 0) ? 0 : -ovx. x;
	ovx. y = ( ovx. y < 0) ? 0 : -ovx. y;
	Drawable_calculate_text_box( self, advance, X(self)-> gp. text_baseline, ovx, pt);
	return pt;
}

Point *
apc_gp_get_text_box( Handle self, const char * text, int len, int flags)
{
	CHECK_LENGTH( len);
	return prima_font_use( self, 1) ?
		prima_fq_get_text_box( self, text, len, flags) : NULL;
}

Point *
apc_gp_get_glyphs_box( Handle self, PGlyphsOutRec t)
{
	CHECK_LENGTH( t-> len);
	return prima_font_use( self, 1) ?
		prima_fq_get_glyphs_box( self, t) : NULL;
}

/* shaping */

static Bool
shape_harfbuzz( Handle self, PTextShapeRec r)
{
	return prima_font_use( self, 1) && prima_fq_text_shaper_harfbuzz( self, r);
}

static Bool
shape_bytes( Handle self, PTextShapeRec r)
{
	return prima_font_use( self, 1) && prima_fq_text_shaper_bytes( self, r);
}

static Bool
shape_ident( Handle self, PTextShapeRec r)
{
	return prima_font_use( self, 1) && prima_fq_text_shaper_ident( self, r);
}

PTextShapeFunc
apc_font_get_text_shaper( Handle self, int *type)
{
	int t = *type;
	if ( !X(self)-> font) return NULL;
#ifdef WITH_HARFBUZZ
	if ( guts. use_harfbuzz && t == tsFull) return shape_harfbuzz;
#else
	( void) shape_harfbuzz;
#endif
	*type = tsGlyphs;
	return ( t == tsBytes) ? shape_bytes : shape_ident;
}
