#ifndef _COCOA_GUTS_H_
#define _COCOA_GUTS_H_

#include "generic/config.h"
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <sys/time.h>
#include <sys/select.h>

#include "../guts.h"
#include "cocoa/native.h"
#include "unix/queue.h"
#include "Widget.h"
#include "Icon.h"
#include "img_conv.h"

#if !defined(WITH_FREETYPE) || !defined(WITH_FONTCONFIG)
#error "cocoa needs freetype and fontconfig"
#endif
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#ifdef FT_COLOR_H
#include FT_COLOR_H
#endif
#include <fontconfig/fontconfig.h>
#include <fontconfig/fcfreetype.h>
#define USE_FONTQUERY

/* unix/timer.c needs these */
#define FIRST_SYS_TIMER   ((Handle)11)
#define CURSOR_TIMER      ((Handle)11)
#define LAST_SYS_TIMER    ((Handle)11)

#define COMPONENT_SYS_DATA                                                  \
	Handle self;                                                        \
	struct {                                                            \
		unsigned application           : 1;                         \
		unsigned drawable              : 1;                         \
		unsigned timer                 : 1;                         \
		unsigned widget                : 1;                         \
		unsigned window                : 1;                         \
	} type

typedef struct _timer_sys_data
{
	COMPONENT_SYS_DATA;
	int timeout;
	Handle who;
	struct _timer_sys_data *older;
	struct _timer_sys_data *younger;
	struct timeval when;
} TimerSysData, *PTimerSysData;

typedef struct pending_event
{
	Handle recipient;
	Event event;
	TAILQ_ENTRY(pending_event) peventq_link;
} PendingEvent;

/* fonts */

#define COCOA_RESOLUTION     96

#ifndef LSBFirst
#define LSBFirst 0
#define MSBFirst 1
#endif

#define MAX_CACHED_FONTS     512

/* unix/font*.c need these */
#define FONTKEY_FREETYPE     4
#define ROUND_DIRECTION      1000.0
#define IS_ZERO(a)           ((int)(a*ROUND_DIRECTION)==0)
#define ROUND2INT(a)         ((int)(a*ROUND_DIRECTION))
#define ROUGHLY(a)           (ROUND2INT(a)/ROUND_DIRECTION)
#define _F_DEBUG_PITCH(x)    ((x==fpDefault)?"default":(x==fpFixed?"fixed":"variable"))
#define _F_DEBUG_STYLE(x)    prima_font_debug_style(x)

#pragma pack(1)
typedef struct _FontKey
{
	Byte     type;
	Bool     vector;
	int32_t  height;
	uint16_t width;
	uint16_t style;
	uint16_t pitch;
	int16_t  direction;
	int16_t  matrix[4];
	char     name[256];
} FontKey, *PFontKey;
#pragma pack()

typedef struct CachedFont {
	Byte         type;
	int          ref_cnt;
	int          lock_cnt;
	Font         font;
	int8_t       has_colors;
	FT_Face      ft_face;
	FcCharSet   *fc_charset;
	Bool         embolden; /* the styles that fontconfig asks to synthesize */
	FT_Fixed     slant;
	float        width_factor;
} CachedFont, *PCachedFont;

/* What is drawn on. The image is not a perl object, only its C part is filled,
	so that the img_xxx functions could be used on it. It is either imRGB or imBW. */
typedef struct {
	Icon          image;          /* self is CImage or CIcon */
	int           scale;          /* pixels per point */
} Canvas;

/* What to fill with. A copy, so that the original image could be destroyed */
typedef struct {
	int           refcnt;
	Handle        image;          /* either imRGB or imBW */
	Bool          has_mask;
	Bool          two_colors;     /* the image has no colors of its own */
} FillTile, *PFillTile;

/* the part of the graphic state that is saved by apc_gp_push */
typedef struct
{
	Color         color, back_color;
	int           alpha;
	int           fill_mode;
	int           rop, rop2;
	unsigned      antialias     : 1;
	unsigned      text_opaque   : 1;
	unsigned      text_baseline : 1;
	FillPattern   fill_pattern;
	Point         fill_pattern_offset;
	PFillTile     fill_tile;      /* used instead of fill_pattern if not NULL */
	PRegionRec    region;         /* in widget coordinates; NULL if not set */
	int           n_dashes;
	unsigned char dashes[256];
} GPState, *PGPState;

typedef struct _drawable_sys_data
{
	COMPONENT_SYS_DATA;
	Point         origin, size;
	Handle        owner;          /* the one the origin is relative to */
	ApiHandle     parent_handle;

	void         *window;         /* NSWindow, toplevels only */
	NativeSurface surface;        /* ditto; what is on the screen */
	Rect          dirty;          /* ditto; what is to be copied from own_canvas to surface, in pixels, inclusive-exclusive */
	int           border_icons;
	Handle        preexec_focus;

	Canvas        own_canvas;     /* toplevels, images, and device bitmaps */
	Canvas       *canvas;         /* what is being drawn on, between begin_paint and end_paint */
	Point         canvas_offset;  /* of the lower left corner of the widget, in points */
	PRegionRec    paint_region;   /* what can be drawn on, in widget coordinates; NULL for all */
	PRegionRec    clip_region;    /* paint_region and gp.region together, in pixels of the canvas; NULL if not calculated */

	GPState       gp;
	PList         gp_stack;

	PCachedFont   font;
	uint32_t     *fc_map8;
	Matrix        fc_font_matrix;

	List          children;       /* that are clipped by the widget; the last is on the top */
	PRegionRec    shape;          /* NULL if none */
	Point         cursor_pos, cursor_size;

	Rect          invalid_rect;   /* inclusive-exclusive */
	Color         colors[ ciMaxId + 1];
	TAILQ_ENTRY(_drawable_sys_data) paintq_link;

	struct {
		unsigned bitmap              : 1; /* drawn as imBW */
		unsigned clip_by_children    : 1;
		unsigned clip_owner          : 1;
		unsigned close_requested     : 1;
		unsigned cursor_visible      : 1;
		unsigned enabled             : 1;
		unsigned first_click         : 1;
		unsigned has_icon            : 1;
		unsigned layered             : 1;
		unsigned modal               : 1;
		unsigned on_top              : 1;
		unsigned paint               : 1;
		unsigned paint_pending       : 1;
		unsigned position_determined : 1;
		unsigned setting_geometry    : 1;
		unsigned sizeable            : 1;
		unsigned sync_paint          : 1;
		unsigned task_listed         : 1;
		unsigned transparent         : 1;
		unsigned visible             : 1;
	} flags;
} DrawableSysData, *PDrawableSysData;

typedef union
{
	struct {
		COMPONENT_SYS_DATA;
	}               component;
	DrawableSysData drawable;
	TimerSysData    timer;
	struct {
		COMPONENT_SYS_DATA;
		PRegionRec      rec;
	}               region;
} CocoaSysData, *PCocoaSysData;

#define X(obj)  ((PDrawableSysData)(PComponent((obj))-> sysData))
#define DEFXX   PDrawableSysData XX = ((self == NULL_HANDLE) ? NULL : X(self))

#define DEBUG_EVENTS         0x01
#define DEBUG_MISC           0x02
#define DEBUG_UNIMPLEMENTED  0x04
#define DEBUG_FONTS          0x08
#define DEBUG_ALL            0x0f
#define Edebug(...) if (guts.debug & DEBUG_EVENTS) prima_debug(__VA_ARGS__)
#define Fdebug(...) if (guts.debug & DEBUG_FONTS) prima_debug(__VA_ARGS__)
#define Mdebug(...) if (guts.debug & DEBUG_MISC) prima_debug(__VA_ARGS__)

typedef struct
{
	int            debug;
	Bool           has_screen;
	Bool           application_close;
	Bool           application_stop_signal;
	int            app_lock;
	int            callback_level;     /* nonzero if called from inside AppKit */
	Bool           insert_mode;
	Point          screen_size;
	Handle         focused;            /* widget */
	Handle         active;             /* window */
	Font           default_font;

	/* input */
	Handle         mouse_owner;        /* the widget under the pointer */
	Handle         mouse_grab;
	int            mouse_buttons;      /* mbXXX that are pressed */
	struct {
		Handle self;
		int    type, button;
		double time;
	} last_button_event;
	int            click_count;
	int            modal_count;
	Bool           cursor_shown;

	/* fonts */
	PHash          font_hash;
	PHash          fc_mismatch;
	Bool           default_font_ok;
	Bool           use_harfbuzz;
	int            debug_indent;
	int            force_fc_monospace_emulation;
	int            try_fc_monospace_emulation_by_name;
	int            machine_byte_order;
	char           locale[32];
	Point          resolution;

	TAILQ_HEAD(,_drawable_sys_data) paintq;
	TAILQ_HEAD(,pending_event)      peventq;
	List           windows;            /* toplevels */

	/* unix/timer.c */
	PTimerSysData  oldest;
	TimerSysData   sys_timers[ LAST_SYS_TIMER - FIRST_SYS_TIMER + 1];

	/* unix/file.c */
	PList          files;
	fd_set         read_set, write_set, excpt_set;
	int            max_fd;
	int            connection;         /* stays silent, serves as a valid descriptor only */
	int            connection_write_end;
} CocoaGuts;

extern CocoaGuts guts, *pguts;

extern void
prima_debug( const char *format, ...);

extern void
prima_debug2( const char *prefix, const char *format, ...);

extern void
prima_rebuild_watchers( void);

#define WAIT_NEVER   0
#define WAIT_IF_NONE 1
#define WAIT_ALWAYS  2
extern Bool
prima_one_loop_round( int wait, Bool care_of_application);

extern Bool
prima_simple_message( Handle self, int cmd, Bool is_post);

extern int
prima_perform_pending_paints( void);

/* raises an exception, if any, unless called from inside AppKit */
extern void
prima_cocoa_check_raise( void);

extern Color
prima_map_color( Color clr);

extern void
prima_send_cmSize( Handle self, Point old_size);

extern void
prima_send_cmMove( Handle self);

extern Point
prima_constrain_size( Handle self, int width, int height);

/* reads the window geometry back and sends cmMove and cmSize if needed;
	returns false if self is destroyed */
extern Bool
prima_window_sync_geometry( Handle self);

extern Bool
prima_window_set_visible( Handle self, Bool visible);

extern Handle
prima_get_toplevel( Handle self, Point * offset);

/* asks to repaint the widget and everything that is inside; the rectangle is
	inclusive-exclusive, NULL is for all */
extern void
prima_invalidate_tree( Handle self, Rect * rect);

/* the deepest widget at the point, that is in coordinates of self, and is translated accordingly */
extern Handle
prima_find_widget( Handle self, Point * p);

/* graphics */

extern Bool
prima_canvas_resize( Canvas * c, Point size, int scale, int type, Bool layered);

extern void
prima_canvas_done( Canvas * c);

/* paint_region is freed when painting is done */
extern void
prima_gp_begin_paint( Handle self, Canvas * c, Point offset, PRegionRec paint_region);

extern void
prima_gp_end_paint( Handle self);

/* NULL if there is nothing to draw on */
extern PRegionRec
prima_gp_get_region( Handle self);

extern Bool
prima_gp_use_alpha( Handle self, int * rop);

extern PRegionRec
prima_region_new( Rect * r);

extern PRegionRec
prima_region_copy( PRegionRec r);

extern PRegionRec
prima_region_combine( PRegionRec a, PRegionRec b, int op);

/* replaces the first argument */
extern Bool
prima_region_apply( PRegionRec * a, PRegionRec b, int op);

extern PRegionRec
prima_region_get( Handle region);

/* fonts */

extern Bool
prima_font_init( void);

extern void
prima_font_done( void);

extern const char *
prima_font_debug_style( int style);

extern PCachedFont
prima_font_pick( PFont source, Matrix matrix, PFont dest, unsigned int selection);

/* The freetype faces are shared between all sizes, so this is to be called each
	time before use. Glyphs are to be scaled up by the given factor. */
extern Bool
prima_font_use( Handle self, int scale);

extern Point *
prima_get_text_box( Handle self, Point ovx, int advance);

/* s-> data is to be freed */
extern Bool
prima_image_to_surface( Handle image, NativeSurface * s, Bool * has_alpha);

/* menus */

/* shows the popup that was asked for, and updates the menu bar */
extern int
prima_process_menus( void);

/* another window is active, or has another menu */
extern void
prima_menubar_changed( void);

/* events */

extern int
prima_process_input( void);

/* the character that AppKit uses for kbXXX, or 0 */
extern unsigned int
prima_get_native_key( int key);

extern void
prima_input_activate( Handle self, Bool active);

/* must be called when the widget is gone or is not visible anymore */
extern void
prima_input_forget( Handle self);

extern Bool
prima_is_input_disabled( Handle self);

extern void
prima_cursor_tick( void);

/* restarts blinking */
extern void
prima_cursor_update( Handle self);

/* the part of the surface under the cursor, in pixels, inclusive-exclusive */
extern Bool
prima_cursor_get_rect( Handle toplevel, Rect * r);

#include "unix/fontquery.h"

#endif
