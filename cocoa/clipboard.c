/***********************************************************/
/*                                                         */
/*  Clipboard (cocoa)                                      */
/*                                                         */
/*  There is one text on the pasteboard, in unicode. It is */
/*  seen both as cfUTF8 and as cfText.                     */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "cocoa/native.h"
#include "Icon.h"

/* names of the registered formats; the id is cfCustom + index */
static PList formats = NULL;
static Bool  utf8_written = false;

static const char *
get_format( Handle id)
{
	if ( id == cfText || id == cfUTF8) return nfText;
	if ( id == cfBitmap) return nfImage;
	id -= cfCustom;
	return ( formats && id < formats-> count) ? ( const char*) formats-> items[ id] : NULL;
}

/* nfText is NULL, too */
#define IS_VALID(id) ( (id) < cfCustom || ( formats && (id) - cfCustom < formats-> count))

PList
apc_get_standard_clipboards( void)
{
	PList l = plist_create( 1, 1);
	if ( l) list_add( l, ( Handle) duplicate_string( "Clipboard"));
	return l;
}

Bool
apc_clipboard_create( Handle self)
{
	return true;
}

Bool
apc_clipboard_destroy( Handle self)
{
	return true;
}

Bool
apc_clipboard_open( Handle self)
{
	utf8_written = false;
	return true;
}

Bool
apc_clipboard_close( Handle self)
{
	return true;
}

Bool
apc_clipboard_clear( Handle self)
{
	utf8_written = false;
	prima_native_clipboard_clear();
	return true;
}

PList
apc_clipboard_get_formats( Handle self)
{
	int i, j;
	char * name;
	PList l = plist_create( 8, 8);
	if ( !l) return NULL;
	for ( i = 0; ( name = prima_native_clipboard_get_type( i)) != NULL; i++) {
		for ( j = 0; j < l-> count; j++)
			if ( strcmp( name, ( char*) l-> items[j]) == 0) break;
		if ( j < l-> count) {
			free( name);
			continue;
		}
		list_add( l, ( Handle) name);
		if ( strcmp( name, "UTF8") == 0)
			list_add( l, ( Handle) duplicate_string( "Text"));
	}
	return l;
}

Bool
apc_clipboard_has_format( Handle self, Handle id)
{
	return IS_VALID( id) && prima_native_clipboard_has_format( get_format( id));
}

static Bool
get_image( PClipboardDataRec c)
{
	NativeSurface s;
	int x, y, has_alpha;
	PIcon i;

	if ( !prima_native_clipboard_get_image( &s, &has_alpha)) return false;
	i = ( PIcon) ( has_alpha ?
		create_object( "Prima::Icon", "iiiii",
			"width",       s. width,
			"height",      s. height,
			"type",        imRGB,
			"maskType",    imbpp8,
			"autoMasking", amNone) :
		create_object( "Prima::Image", "iii",
			"width",       s. width,
			"height",      s. height,
			"type",        imRGB));
	if ( !i) {
		free( s. data);
		return false;
	}
	for ( y = 0; y < s. height; y++) {
		Byte * src  = s. data + ( size_t) s. line_size * ( s. height - y - 1);
		Byte * dst  = i-> data + ( size_t) i-> lineSize * y;
		Byte * mask = has_alpha ? i-> mask + ( size_t) i-> maskLine * y : NULL;
		for ( x = 0; x < s. width; x++, src += 4) {
			*(dst++) = src[2];
			*(dst++) = src[1];
			*(dst++) = src[0];
			if ( mask) *(mask++) = src[3];
		}
	}
	free( s. data);
	c-> image = ( Handle) i;
	return true;
}

static Bool
set_image( Handle image)
{
	NativeSurface s;
	Bool ok, has_alpha;
	if ( !prima_image_to_surface( image, &s, &has_alpha)) return false;
	ok = prima_native_clipboard_set_image( &s, has_alpha);
	free( s. data);
	return ok;
}

Bool
apc_clipboard_get_data( Handle self, Handle id, PClipboardDataRec c)
{
	long length = 0;

	c-> image  = NULL_HANDLE;
	c-> data   = NULL;
	c-> length = 0;
	if ( !IS_VALID( id)) return false;

	switch ( id) {
	case cfBitmap:
		return get_image( c);
	case cfText:
	case cfUTF8:
		if ( !( c-> data = ( Byte*) prima_native_clipboard_get_text( &length))) return false;
		if ( id == cfText) {
			/* what does not fit in latin1 is lost, same as on the other platforms */
			Byte * src = c-> data, * dst = c-> data, * end = src + length;
			while ( src < end) {
				unsigned int len;
				UV u = prima_utf8_uvchr_end(( char*) src, ( char*) end, &len);
				if ( len == 0) break;
				src += len;
				*(dst++) = ( u < 0x100) ? u : '?';
			}
			length = dst - c-> data;
		}
		break;
	default:
		if ( !( c-> data = prima_native_clipboard_get_data( get_format( id), &length))) return false;
	}
	c-> length = length;
	return true;
}

Bool
apc_clipboard_set_data( Handle self, Handle id, PClipboardDataRec c)
{
	if ( !IS_VALID( id)) return false;

	switch ( id) {
	case cfBitmap:
		return set_image( c-> image);
	case cfUTF8:
		if ( c-> length < 0) return false;
		if ( !prima_native_clipboard_set_text(( char*) c-> data, c-> length)) return false;
		return utf8_written = true;
	case cfText: {
		Byte * buf, * dst;
		IV i;
		Bool ok;
		if ( c-> length < 0) return false;
		if ( utf8_written) return true; /* that one is better */
		if ( !( buf = dst = malloc( c-> length * 2 + 1))) return false;
		for ( i = 0; i < c-> length; i++) {
			Byte b = c-> data[i];
			if ( b < 0x80)
				*(dst++) = b;
			else {
				*(dst++) = 0xc0 | ( b >> 6);
				*(dst++) = 0x80 | ( b & 0x3f);
			}
		}
		ok = prima_native_clipboard_set_text(( char*) buf, dst - buf);
		free( buf);
		return ok;
	}
	default:
		/* X11 can be told to provide the data later, on demand. The image is there already. */
		if ( c-> length < 0) return true;
		return prima_native_clipboard_set_data( get_format( id), c-> data, c-> length);
	}
}

Handle
apc_clipboard_register_format( Handle self, const char * format)
{
	int i;
	if ( !formats && !( formats = plist_create( 16, 16))) return NULL_HANDLE;
	for ( i = 0; i < formats-> count; i++)
		if ( strcmp( format, ( char*) formats-> items[i]) == 0)
			return cfCustom + i;
	return cfCustom + list_add( formats, ( Handle) duplicate_string( format));
}

/* the ids are to stay the same */
Bool
apc_clipboard_deregister_format( Handle self, Handle id)
{
	return true;
}

ApiHandle
apc_clipboard_get_handle( Handle self)
{
	return NULL_HANDLE;
}

Bool
apc_clipboard_is_dnd( Handle self)
{
	return false;
}
