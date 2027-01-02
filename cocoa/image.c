/***********************************************************/
/*                                                         */
/*  Images and device bitmaps (cocoa)                      */
/*                                                         */
/*  An image is drawn on in its own size. A device bitmap  */
/*  is as detailed as the sharpest monitor is, so that the */
/*  widgets that are drawn through it do not get blurred.  */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "DeviceBitmap.h"
#include "private/Image.h"

/* images */

Bool
apc_image_create( Handle self)
{
	X(self)-> type. drawable = true;
	return apc_image_update_change( self);
}

Bool
apc_image_destroy( Handle self)
{
	prima_canvas_done( &X(self)-> own_canvas);
	return true;
}

Bool
apc_image_update_change( Handle self)
{
	DEFXX;
	XX-> size. x = PImage( self)-> w;
	XX-> size. y = PImage( self)-> h;
	return true;
}

Bool
apc_image_begin_paint( Handle self)
{
	DEFXX;
	PIcon i = PIcon( self);
	PIcon c = &XX-> own_canvas. image;
	Point zero = {0,0};
	Bool bitmap = i-> type == imBW;
	Bool layered = kind_of( self, CIcon) && i-> maskType == imbpp8;
	int type = bitmap ? imBW : imRGB;

	if ( i-> w == 0 || i-> h == 0) return false;
	XX-> size. x = i-> w;
	XX-> size. y = i-> h;
	if ( !prima_canvas_resize( &XX-> own_canvas, XX-> size, 1, type, layered)) return false;

	if ( is_opt( optReadonlyPaint))
		bzero( c-> data, c-> dataSize);
	else if ( i-> type == type)
		memcpy( c-> data, i-> data, c-> dataSize);
	else {
		Handle dup = CImage( self)-> dup( self);
		if ( !dup) return false;
		CImage( dup)-> set_type( dup, type);
		memcpy( c-> data, PImage( dup)-> data, c-> dataSize);
		Object_destroy( dup);
	}
	if ( layered && !is_opt( optReadonlyPaint))
		memcpy( c-> mask, i-> mask, c-> maskSize);

	XX-> flags. bitmap = bitmap;
	prima_gp_begin_paint( self, &XX-> own_canvas, zero, NULL);
	return true;
}

Bool
apc_image_end_paint( Handle self)
{
	DEFXX;
	PIcon i = PIcon( self);
	PIcon c = &XX-> own_canvas. image;

	prima_gp_end_paint( self);
	if ( i-> type != c-> type) {
		if ( c-> mask)
			CIcon( self)-> create_empty_icon( self, c-> w, c-> h, c-> type, imbpp8);
		else
			CImage( self)-> create_empty( self, c-> w, c-> h, c-> type);
	}
	memcpy( i-> data, c-> data, c-> dataSize);
	if ( c-> mask && i-> maskSize == c-> maskSize)
		memcpy( i-> mask, c-> mask, c-> maskSize);
	XX-> flags. bitmap = false;
	prima_canvas_done( &XX-> own_canvas);
	return true;
}

Bool
apc_image_begin_paint_info( Handle self)
{
	Point zero = {0,0};
	X(self)-> flags. bitmap = PImage( self)-> type == imBW;
	prima_gp_begin_paint( self, NULL, zero, NULL);
	return true;
}

Bool
apc_image_end_paint_info( Handle self)
{
	prima_gp_end_paint( self);
	X(self)-> flags. bitmap = false;
	return true;
}

ApiHandle
apc_image_get_handle( Handle self)
{
	return apc_gp_get_handle( self);
}

/* device bitmaps */

Bool
apc_dbm_create( Handle self, int type)
{
	DEFXX;
	Point zero = {0,0};

	if ( !guts. has_screen) return false;
	XX-> type. drawable = true;
	XX-> flags. bitmap  = type == dbtBitmap;
	XX-> size. x        = (( PDeviceBitmap) self)-> w;
	XX-> size. y        = (( PDeviceBitmap) self)-> h;
	if ( XX-> size. x < 1) XX-> size. x = 1;
	if ( XX-> size. y < 1) XX-> size. y = 1;
	if ( !prima_canvas_resize( &XX-> own_canvas, XX-> size,
		( type == dbtBitmap) ? 1 : prima_native_get_max_scale(),
		( type == dbtBitmap) ? imBW : imRGB,
		type == dbtLayered
	))
		return false;
	prima_gp_begin_paint( self, &XX-> own_canvas, zero, NULL);
	return true;
}

Bool
apc_dbm_destroy( Handle self)
{
	DEFXX;
	if ( XX-> canvas) prima_gp_end_paint( self);
	prima_canvas_done( &XX-> own_canvas);
	return true;
}

ApiHandle
apc_dbm_get_handle( Handle self)
{
	return apc_gp_get_handle( self);
}

/* drawing */

/* makes a perl object out of a part of an image; both color and mask are copied */
static Handle
extract( PIcon s, int x, int y, int w, int h)
{
	Bool icon = s-> mask != NULL;
	Handle obj = ( Handle) create_object( icon ? "Prima::Icon" : "Prima::Image", "");
	PIcon d = ( PIcon) obj;
	int i, bpp = s-> type & imBPP;

	if ( !obj) return NULL_HANDLE;
	if ( icon) {
		d-> autoMasking = amNone;
		CIcon( obj)-> create_empty_icon( obj, w, h, s-> type, s-> maskType);
	} else
		CImage( obj)-> create_empty( obj, w, h, s-> type);
	if ( !d-> data) return obj;
	if ( s-> palette && s-> palSize > 0) {
		memcpy( d-> palette, s-> palette, s-> palSize * sizeof( RGBColor));
		d-> palSize = s-> palSize;
	}
	d-> scaling = istBox;

#define COPY(field,ls,bits) for ( i = 0; i < h; i++) {                         \
		Byte *from = s-> field + s-> ls * ( y + i), *to = d-> field + d-> ls * i;\
		switch ( bits) {                                               \
		case 1:  bc_mono_copy( from, to, x, w);                 break; \
		case 4:  bc_nibble_copy( from, to, x, w);               break; \
		default: memcpy( to, from + x * ( bits / 8), w * ( bits / 8)); \
		}}
	COPY( data, lineSize, bpp);
	if ( icon) COPY( mask, maskLine, s-> maskType);
#undef COPY
	return obj;
}

/* Half the size, each pixel is an average of four. This is how what is drawn for a
	sharp monitor gets on the one that is not. */
static Handle
extract_half( PIcon s, int x, int y, int w, int h)
{
	Handle obj = ( Handle) create_object( s-> mask ? "Prima::Icon" : "Prima::Image", "");
	PIcon d = ( PIcon) obj;
	int i, j, k;

	if ( !obj) return NULL_HANDLE;
	if ( s-> mask) {
		d-> autoMasking = amNone;
		CIcon( obj)-> create_empty_icon( obj, w, h, imRGB, imbpp8);
	} else
		CImage( obj)-> create_empty( obj, w, h, imRGB);
	if ( !d-> data) return obj;

#define HALF(field,ls,n) for ( i = 0; i < h; i++) {                            \
		Byte *a = s-> field + s-> ls * ( y + i * 2) + x * n, *b = a + s-> ls; \
		Byte *to = d-> field + d-> ls * i;                              \
		for ( j = 0; j < w; j++, a += n * 2, b += n * 2)                \
			for ( k = 0; k < n; k++)                                \
				*(to++) = ( a[k] + a[ n + k] + b[k] + b[ n + k] + 2) / 4; \
	}
	HALF( data, lineSize, 3);
	if ( s-> mask) HALF( mask, maskLine, 1);
#undef HALF
	return obj;
}

/* src has the mask fields even if the image has none */
static void
fetch( Handle image, PIcon src)
{
	if ( kind_of( image, CIcon))
		*src = *PIcon( image);
	else {
		bzero( src, sizeof( Icon));
		memcpy( src, PImage( image), sizeof( Image));
	}
}

/* Puts a part of src, where nothing is to be scaled. dst is in pixels. */
static Bool
put_pixels( Handle self, PIcon src, int x, int y, int src_x, int src_y, int w, int h, int rop)
{
	DEFXX;
	PIcon dst = &XX-> canvas-> image;
	PRegionRec rgn = prima_gp_get_region( self);
	Handle tmp = NULL_HANDLE;
	Icon d = *dst, object;
	Bool ok, opaque = !src-> mask;

	if ( !rgn) return false;
	if ( rgn-> n_boxes == 0 || rop == ropNoOper) return true;

	if ( src-> mask && (
		/* transparency cannot be drawn on bitmaps, but masks can */
		( dst-> type == imBW && src-> maskType == imbpp8) ||
		/* and the other way round for the layered surfaces */
		( dst-> mask && src-> maskType == imbpp1)
	)) {
		if ( !( tmp = extract( src, src_x, src_y, w, h))) return false;
		CIcon( tmp)-> set_maskType( tmp, ( dst-> type == imBW) ? imbpp1 : imbpp8);
		src   = PIcon( tmp);
		src_x = src_y = 0;
		rop   = ( dst-> type == imBW) ? ropCopyPut : ropSrcOver;
	}

	/* img_put needs a perl object to convert from */
	if ( !tmp && !src-> mask && (( src-> type ^ dst-> type) & imBPP) != 0) {
		if ( !( tmp = extract( src, src_x, src_y, w, h))) return false;
		if ( dst-> type == imRGB) CImage( tmp)-> set_type( tmp, imRGB);
		fetch( tmp, &object);
		src   = &object;
		src_x = src_y = 0;
	}

	if ( rop == ropAlphaCopy) {
		Image mask;
		if (( ok = dst-> mask != NULL)) {
			img_fill_dummy( &mask, dst-> w, dst-> h, imByte, dst-> mask, std256gray_palette);
			ok = img_put(( Handle) &mask, ( Handle) src, x, y, src_x, src_y, w, h, w, h, ropCopyPut, rgn, NULL);
		}
		goto EXIT;
	}

	if ( src-> mask && src-> maskType == imbpp8 && rop <= ropWhiteness) {
		/* copies, not blends: colors and transparency are copied separately */
		Icon s = *src;
		s. self = ( PIcon_vmt) CImage;
		d. self = ( PIcon_vmt) CImage;
		ok = img_put(( Handle) &d, ( Handle) &s, x, y, src_x, src_y, w, h, w, h, rop, rgn, NULL);
		if ( ok && dst-> mask) {
			Image dm, sm;
			img_fill_dummy( &dm, dst-> w, dst-> h, imByte, dst-> mask, std256gray_palette);
			img_fill_dummy( &sm, src-> w, src-> h, imByte, src-> mask, std256gray_palette);
			ok = img_put(( Handle) &dm, ( Handle) &sm, x, y, src_x, src_y, w, h, w, h, ropCopyPut, rgn, NULL);
		}
		goto EXIT;
	}

	if ( opaque && dst-> mask && rop <= ropWhiteness) d. self = ( PIcon_vmt) CImage;
	ok = img_put(( Handle) &d, ( Handle) src, x, y, src_x, src_y, w, h, w, h, rop, rgn, NULL);
	if ( ok && opaque && dst-> mask) {
		Image dm;
		ImgPaintContext ctx;
		bzero( &ctx, sizeof( ctx));
		img_fill_dummy( &dm, dst-> w, dst-> h, imByte, dst-> mask, std256gray_palette);
		memset( &ctx. color, 0xff, 1);
		memset( ctx. pattern, 0xff, sizeof( FillPattern));
		ctx. rop    = ropCopyPut;
		ctx. region = rgn;
		ok = img_bar(( Handle) &dm, x, y, w, h, &ctx);
	}

EXIT:
	if ( tmp) Object_destroy( tmp);
	return ok;
}

Bool
apc_gp_stretch_image( Handle self, Handle image,
	int x, int y, int xFrom, int yFrom, int xDestLen, int yDestLen, int xLen, int yLen,
	int rop, Bool use_matrix
) {
	DEFXX;
	PDrawableSysData YY = X(image);
	Icon src;
	RGBColor palette[2];
	Handle obj;
	Bool ok = true;
	int scale, src_scale, w, h;

	if ( !XX-> canvas) return false;
	if ( xLen == 0 || yLen == 0 || xDestLen == 0 || yDestLen == 0) return false;

	/* keep the source sizes positive */
	if ( xLen < 0) { xFrom += xLen; xLen = -xLen; xDestLen = -xDestLen; }
	if ( yLen < 0) { yFrom += yLen; yLen = -yLen; yDestLen = -yDestLen; }

	if ( YY-> canvas) {
		src       = YY-> canvas-> image;
		src_scale = YY-> canvas-> scale;
		if ( kind_of( image, CDeviceBitmap) && src. type == imBW) {
			/* zeros are drawn with the main color, ones with the background */
			memcpy( palette, stdmono_palette, sizeof( palette));
#define SET(n,c) palette[n]. b = ( c) & 0xff, palette[n]. g = (( c) >> 8) & 0xff, palette[n]. r = (( c) >> 16) & 0xff
			SET( 0, XX-> gp. color);
			SET( 1, XX-> gp. back_color);
#undef SET
			src. palette = palette;
			src. type    = imbpp1;
		}
	} else if ( kind_of( image, CImage)) {
		fetch( image, &src);
		src_scale = 1;
	} else {
		warn("cannot guess image type");
		return false;
	}
	if ( !src. data) return false;

	/* cut what is outside of the source, and the same part of the destination */
	{
		Bool flip_x = xDestLen < 0, flip_y = yDestLen < 0;
		int sw = src. w / src_scale, sh = src. h / src_scale;
		double fx = ( double) xDestLen / xLen, fy = ( double) yDestLen / yLen;
		int left = ( xFrom < 0) ? -xFrom : 0, bottom = ( yFrom < 0) ? -yFrom : 0;
		int right = xFrom + xLen - sw, top = yFrom + yLen - sh;
		if ( right < 0) right = 0;
		if ( top   < 0) top   = 0;
		if ( left + right >= xLen || bottom + top >= yLen) return false;
		if ( left || right || bottom || top) {
			xFrom += left;
			yFrom += bottom;
			xLen  -= left + right;
			yLen  -= bottom + top;
			x     += ( flip_x ? right : left)   * fabs( fx) + .5;
			y     += ( flip_y ? top   : bottom) * fabs( fy) + .5;
			xDestLen = xLen * fx + ( flip_x ? -.5 : .5);
			yDestLen = yLen * fy + ( flip_y ? -.5 : .5);
			if ( xDestLen == 0 || yDestLen == 0) return true;
		}
	}

	if ( src_scale > 1) {
		xFrom *= src_scale;
		yFrom *= src_scale;
		xLen  *= src_scale;
		yLen  *= src_scale;
	}
	scale = XX-> canvas-> scale;
	x = ( x + XX-> canvas_offset. x) * scale;
	y = ( y + XX-> canvas_offset. y) * scale;
	w = xDestLen * scale;
	h = yDestLen * scale;

	if ( w == xLen && h == yLen && !use_matrix)
		return put_pixels( self, &src, x, y, xFrom, yFrom, w, h, rop);

	if (
		src_scale > 1 && src. type == imRGB && !use_matrix &&
		w * 2 == xLen && h * 2 == yLen &&
		( !src. mask || src. maskType == imbpp8)
	) {
		if ( !( obj = extract_half( &src, xFrom, yFrom, w, h))) return false;
		fetch( obj, &src);
		ok = put_pixels( self, &src, x, y, 0, 0, w, h, rop);
		Object_destroy( obj);
		return ok;
	}

	if ( !( obj = extract( &src, xFrom, yFrom, xLen, yLen))) return false;
	if ( abs( w) < xLen || abs( h) < yLen || use_matrix) {
		/* a palette would be in the way, colors are to be averaged */
		if (( PImage( obj)-> type & imBPP) <= 8 && PImage( obj)-> type != imByte && XX-> canvas-> image. type == imRGB)
			CImage( obj)-> set_type( obj, imRGB);
	}
	if ( w != xLen || h != yLen)
		CImage( obj)-> stretch( obj, w, h);
	if ( use_matrix) {
		Matrix m;
		ColorPixel fill;
		Point aperture = {0,0};

		COPY_MATRIX_WITHOUT_TRANSLATION( PDrawable( self)-> current_state. matrix, m);
		bzero( &fill, sizeof( fill));
		if ( !kind_of( obj, CIcon)) {
			/* corners are not to be drawn */
			Handle icon = CImage( obj)-> convert_to_icon( obj, imbpp8, NULL);
			Object_destroy( obj);
			if ( !( obj = icon)) return false;
			rop = ropBlend;
		} else if ( PIcon( obj)-> maskType == imbpp1) {
			CIcon( obj)-> set_maskType( obj, imbpp8);
			rop = ropBlend;
		}
		ok = CIcon( obj)-> matrix_transform( obj, m, fill, &aperture);
		x += aperture. x;
		y += aperture. y;
	}
	if ( ok) {
		fetch( obj, &src);
		ok = put_pixels( self, &src, x, y, 0, 0, src. w, src. h, rop);
	}
	Object_destroy( obj);
	return ok;
}

Bool
apc_gp_put_image( Handle self, Handle image, int x, int y, int xFrom, int yFrom, int xLen, int yLen, int rop)
{
	return apc_gp_stretch_image( self, image, x, y, xFrom, yFrom, xLen, yLen, xLen, yLen, rop, false);
}

const char *
apc_image_get_error_message( char *errorMsgBuf, int bufLen)
{
	return "";
}

/* s-> data is to be freed */
Bool
prima_image_to_surface( Handle image, NativeSurface * s, Bool * has_alpha)
{
	int x, y;
	Handle dup = CImage( image)-> dup( image);
	PIcon i = ( PIcon) dup;

	if ( !dup) return false;
	*has_alpha = kind_of( image, CIcon);
	protect_object( dup);
	if ( i-> type != imRGB)
		CImage( dup)-> set_type( dup, imRGB);
	if ( *has_alpha && i-> maskType != imbpp8)
		CIcon( dup)-> set_maskType( dup, imbpp8);
	bzero( s, sizeof( *s));
	s-> width     = i-> w;
	s-> height    = i-> h;
	s-> line_size = i-> w * 4;
	s-> scale     = 1;
	if ( s-> width > 0 && s-> height > 0 && ( s-> data = malloc(( size_t) s-> line_size * s-> height))) {
		for ( y = 0; y < s-> height; y++) {
			Byte * dst  = s-> data + ( size_t) s-> line_size * ( s-> height - y - 1);
			Byte * src  = i-> data + ( size_t) i-> lineSize * y;
			Byte * mask = *has_alpha ? i-> mask + ( size_t) i-> maskLine * y : NULL;
			for ( x = 0; x < s-> width; x++, src += 3) {
				*(dst++) = src[2];
				*(dst++) = src[1];
				*(dst++) = src[0];
				*(dst++) = mask ? *(mask++) : 255;
			}
		}
	}
	unprotect_object( dup);
	Object_destroy( dup);
	return s-> data != NULL;
}
