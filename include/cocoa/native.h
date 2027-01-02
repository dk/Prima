#ifndef _COCOA_NATIVE_H_
#define _COCOA_NATIVE_H_

/*
	The border between Prima and AppKit.

	Perl and AppKit headers cannot be included in the same file, so
	cocoa/native.mm sees AppKit but not Prima, the C files in cocoa/ see Prima
	but not AppKit, and both see this file, that uses plain C types only.

	All coordinates here are in points, with Y axis pointing up. The (0,0)
	point is the lower left corner of the rectangle that encloses all
	monitors, which is what Prima expects.
*/

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	int x, y, width, height;
} NativeRect;

/* pixels are R,G,B,A bytes, the first line is the top one */
typedef struct {
	unsigned char *data;
	int width, height; /* in pixels */
	int line_size;     /* in bytes */
	int scale;         /* pixels per point, 1 or 2 */
} NativeSurface;

#define nwTitled      0x01
#define nwClosable    0x02
#define nwMinimizable 0x04
#define nwSizeable    0x08

#define nkShift   1
#define nkControl 2
#define nkOption  4
#define nkCommand 8

#define neMouseDown  1
#define neMouseUp    2
#define neMouseMove  3
#define neMouseExit  4    /* the pointer has left the window */
#define neWheel      5
#define neKeyDown    6
#define neKeyUp      7
#define neMenu       8    /* owner is the menu, key is the id of the selected item */

typedef struct {
	int    type;       /* neXXX */
	void * owner;      /* of the window */
	double time;       /* in seconds */
	int    x, y;       /* the pixel under the pointer, can be outside the window */
	int    button;     /* 0 is left, 1 is right, 2 is middle, and so on;
	                      -1 in neMouseMove if no buttons are pressed */
	double dx, dy;     /* neWheel: in lines, or in points if precise is set */
	int    precise;
	int    modifiers;  /* nkXXX */
	int    key;        /* neKeyXXX: hardware code */
	int    repeat;
	unsigned int code;      /* unicode character, or 0 */
	unsigned int raw_code;  /* same, as if neither Control, Option, nor Command are pressed */
} NativeEvent;

/* implemented by Prima, called from inside AppKit; only remembers the event */
extern void
prima_cocoa_input( NativeEvent * e);

typedef struct {
	NativeRect rect;           /* relative to the client area of the window */
	char       font_name[256]; /* utf8 */
	double     font_size;      /* in points */
} NativeTextCursor;

/* implemented by Prima, called from inside AppKit. Returns 0 if no text is being
	entered in the window, NULL is ok if only this is to be known */
extern int
prima_cocoa_get_text_cursor( void * owner, NativeTextCursor * cursor);

/* what prima_cocoa_callback() gets */
#define ncGeometry    1    /* moved, resized, or changed the scale */
#define ncClose       2    /* the close button is pressed */
#define ncActivate    3
#define ncDeactivate  4

/* implemented by Prima, called from inside AppKit; does not throw perl exceptions */
extern void
prima_cocoa_callback( void * owner, int what);

/* implemented by Prima, returns the image to be shown, or NULL */
extern NativeSurface *
prima_cocoa_get_surface( void * owner);

/* returns 0 if there is no access to the screen */
extern int
prima_native_init( void);

/* Handles events that are already there. If there are none, waits for one
	for that many seconds. Returns the number of events handled. */
extern int
prima_native_poll( double seconds);

extern void
prima_native_beep( void);

/* fills up to max monitors, the primary goes first; returns their number */
extern int
prima_native_get_monitors( NativeRect * rects, int max);

extern void
prima_native_get_pointer( int * x, int * y);

/* nkXXX */
extern int
prima_native_get_modifiers( void);

/* bits, from the left button */
extern int
prima_native_get_buttons( void);

extern void
prima_native_set_pointer( int x, int y);

/* menus */

#define nmChecked  1
#define nmDisabled 2
#define nmDivider  4

typedef struct {
	int             id;
	int             flags;       /* nmXXX */
	const char    * text;        /* utf8, or NULL */
	unsigned int    key;         /* unicode character, or 0 */
	int             modifiers;   /* nkXXX */
	NativeSurface * image;       /* or NULL */
	int             has_alpha;
} NativeMenuItem;

/* the selected item comes as neMenu event for the owner. If fill is set,
	prima_cocoa_menu_fill() is called each time before the menu is shown. */
extern void *
prima_native_menu_create( void * owner, int id, int fill);

extern void
prima_native_menu_destroy( void * menu);

/* takes the ownership of submenu */
extern void
prima_native_menu_add( void * menu, NativeMenuItem * item, void * submenu);

/* does not return until the menu is closed. The point is the upper left corner */
extern void
prima_native_menu_popup( void * menu, int x, int y);

/* takes the ownership; what is there on the top of the screen. NULL is for the
	standard menu only */
extern void
prima_native_menubar_set( void * menu);

/* implemented by Prima, called from inside AppKit; id is of the submenu item */
extern void
prima_cocoa_menu_fill( void * owner, int id, void * menu);

/* clipboard. What is returned is to be freed with free() */

#define nfText  ((const char*) 0)
#define nfImage ((const char*) 1)

extern void
prima_native_clipboard_clear( void);

/* format is nfText, nfImage, or a name of the pasteboard type */
extern int
prima_native_clipboard_has_format( const char * format);

/* utf8; not terminated by zero */
extern char *
prima_native_clipboard_get_text( long * length);

extern int
prima_native_clipboard_set_text( const char * utf8, long length);

extern void *
prima_native_clipboard_get_data( const char * format, long * length);

extern int
prima_native_clipboard_set_data( const char * format, const void * data, long length);

/* scale is always 1; alpha is not premultiplied, *has_alpha is 0 if the image is all opaque */
extern int
prima_native_clipboard_get_image( NativeSurface * image, int * has_alpha);

extern int
prima_native_clipboard_set_image( const NativeSurface * image, int has_alpha);

/* the name of the n-th pasteboard type, or NULL if there are no more */
extern char *
prima_native_clipboard_get_type( int n);

/* the highest among all monitors */
extern int
prima_native_get_max_scale( void);

/* the window rectangles are these of the client area, without the title bar */
extern void *
prima_native_window_create( void * owner, int style, NativeRect rect);

extern void
prima_native_window_destroy( void * window);

extern void
prima_native_window_set_style( void * window, int style);

extern void
prima_native_window_set_title( void * window, const char * utf8);

extern void
prima_native_window_set_rect( void * window, NativeRect rect);

extern NativeRect
prima_native_window_get_rect( void * window);

/* true if the user prefers Japanese to the other languages that use Chinese characters */
extern int
prima_native_is_japanese( void);

/* frame thickness */
extern void
prima_native_window_get_indents( void * window, int * left, int * bottom, int * right, int * top);

/* max = 0 is for unlimited */
extern void
prima_native_window_set_bounds( void * window, int min_x, int min_y, int max_x, int max_y);

extern void
prima_native_window_set_on_top( void * window, int on_top);

/* puts under the other one, if given; otherwise on the top or on the bottom */
extern void
prima_native_window_restack( void * window, void * behind, int top);

extern void
prima_native_window_center( void * window);

extern void
prima_native_window_show( void * window, int show);

/* brings to the front as well */
extern void
prima_native_window_activate( void * window);

extern void
prima_native_window_focus( void * window);

extern int
prima_native_window_get_scale( void * window);

/* the text that is being composed by an input method: put it where the text
	cursor is now, or forget it */
extern void
prima_native_window_move_input( void * window);

extern void
prima_native_window_discard_input( void * window);

/* asks to show the surface */
extern void
prima_native_window_update( void * window);

#ifdef __cplusplus
}
#endif

#endif
