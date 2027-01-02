#ifndef _UNIX_FONTQUERY_H_
#define _UNIX_FONTQUERY_H_

/*
	unix/fontconfig.c, unix/freetype.c, and unix/fontquery.c do not need X11,
	and are used both by the unix and the cocoa platforms.
*/

#ifdef USE_FONTQUERY

#define FT266_TRUNC(x)    ((x) >> 6)
#define FT266_ROUND(x)    (((x)+32) & -64)
#define FT266_to_short(x) ((short)(FT266_TRUNC(FT266_ROUND(x))))

extern void
prima_fc_init(void);

extern void
prima_fc_init_font_substitution(void);

extern void
prima_fc_done(void);

extern char *
prima_fc_get_font_languages( FcPattern *pat);

extern uint32_t *
prima_fc_map8( const char * encoding);

extern const char *
prima_fc_find_encoding( const char *encoding );

extern unsigned long *
prima_fc_get_font_ranges( FcCharSet *c, int * count);

extern int
prima_fc_load_font( char* filename);

extern void
prima_fc_build_font_key( int type, PFontKey key, PFont f, Bool bySize, Matrix matrix);

extern void
prima_fc_set_font( Handle self, PFont font );

extern PFont
prima_fc_fonts( PFont array, const char *facename, const char * encoding, int *retCount);

extern void
prima_fc_font_encodings( PHash hash);

extern void
prima_fc_pattern2fontnames( FcPattern * pattern, Font * font);

extern void
prima_fc_pattern2font( FcPattern * pattern, PFont font);

extern char *
prima_fc_find_good_font_by_family( Font * f, int fc_spacing );

extern const char *
prima_fc_pattern2encoding( FcPattern *p);

extern int
prima_fc_suggest_pitch( PFont requested_font, PFont suggested_font, FcPattern *match);

extern void
prima_fc_end_suggestion(int flag);

extern Bool
prima_fc_encoding_is_supported( char *encoding, FcPattern *match);

extern Bool
prima_fq_begin_query(Handle self);

extern void
prima_fq_free_cached_font( PCachedFont f);

extern void
prima_fq_build_key( PFontKey key, PFont f);

extern PCachedFont
prima_fq_match( PFont dest, Bool by_size, PCachedFont kf);

extern Bool
prima_fq_set_font( Handle self, PCachedFont kf);

extern Byte*
prima_fq_get_glyph_bitmap( Handle self, uint16_t index, unsigned int flags, PPoint offset, PPoint size, int *advance, int *bpp);

extern int
prima_fq_get_glyph_outline( Handle self, unsigned int index, unsigned int flags, int ** buffer);

extern Bool
prima_fq_text_shaper_ident( Handle self, PTextShapeRec r);

extern Bool
prima_fq_text_shaper_bytes( Handle self, PTextShapeRec r);

extern unsigned long *
prima_fq_mapper_query_ranges(PFont font, int * count, unsigned int * flags);

extern Bool
prima_fq_text_shaper_harfbuzz( Handle self, PTextShapeRec r);

extern int
prima_fq_get_text_width( Handle self, const char * text, int len, int flags, Point * overhangs);

extern int
prima_fq_get_glyphs_width( Handle self, PGlyphsOutRec t, int flags, Point * overhangs);

extern Point *
prima_fq_get_text_box( Handle self, const char * text, int len, int flags);

extern Point *
prima_fq_get_glyphs_box( Handle self, PGlyphsOutRec t);

extern PFontABC
prima_fq_get_font_abc( Handle self, int firstChar, int lastChar, int flags);

extern PFontABC
prima_fq_get_font_def( Handle self, int firstChar, int lastChar, int flags);

extern unsigned long *
prima_fq_get_font_ranges( Handle self, int * count);

extern char *
prima_fq_get_font_languages( Handle self);

extern void
prima_fq_apply_synthetic_fields(PCachedFont kf, PFont source, PFont dest);

extern Bool
prima_ft_init( void);

extern void
prima_ft_done( void);

extern FT_Face
prima_ft_lock_face( char *filename, int index);

extern void
prima_ft_unlock_face(FT_Face face);

extern void
prima_ft_set_synthetic(FT_Face face, Bool embolden, FT_Fixed slant, Bool fixed);

extern FT_Error
prima_ft_load_glyph(FT_Face face, FT_UInt ft_index, FT_Int32 ft_flags);

Bool
prima_ft_combining_supported( FT_Face face );

extern int
prima_ft_get_glyph_outline( FT_Face face, FT_UInt ft_index, FT_Int32 ft_flags, Bool want_color, int ** buffer);

extern Byte*
prima_ft_get_glyph_bitmap( FT_Face face, FT_UInt index, FT_Int32 flags, PPoint offset, PPoint size, int *advance, int *bpp);

extern Bool
prima_ft_font_has_color( FT_Face face);

extern Bool
prima_ft_text_shaper_harfbuzz( FT_Face face, PTextShapeRec r);

extern void
prima_ft_detail_tt_font( FT_Face face, PFont font, float mul);

#endif
#endif
