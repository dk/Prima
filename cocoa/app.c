/***********************************************************/
/*                                                         */
/*  Application, event loop, and components (cocoa)        */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"
#include "Application.h"
#include "File.h"
#include "Window.h"
#include <sys/utsname.h>

#define MAX_MONITORS 32

/* perl signals are checked at least that often, in seconds */
#define MAX_WAIT       0.25
/* ditto for the files, if there are any being watched */
#define MAX_FILE_WAIT  0.02

CocoaGuts guts, *pguts = &guts;

static int  do_debug  = 0;
static Bool do_screen = true;
#ifdef WITH_HARFBUZZ
static Bool do_harfbuzz = true;
#else
static Bool do_harfbuzz = false;
#endif

void
prima_debug( const char *format, ...)
{
	va_list args;
	va_start( args, format);
	vfprintf( stderr, format, args);
	va_end( args);
	fprintf( stderr, "\n");
}

void
prima_debug2( const char *prefix, const char *format, ...)
{
	va_list args;
	fprintf( stderr, "%s: %*s", prefix, guts. debug_indent * 3, "");
	va_start( args, format);
	vfprintf( stderr, format, args);
	va_end( args);
	fprintf( stderr, "\n");
}

/* subsystem */

static void
read_screen_size( void)
{
	NativeRect r[MAX_MONITORS];
	int i, n = prima_native_get_monitors( r, MAX_MONITORS);

	guts. screen_size. x = guts. screen_size. y = 0;
	for ( i = 0; i < n; i++) {
		if ( guts. screen_size. x < r[i].x + r[i].width )
			guts. screen_size. x = r[i].x + r[i].width;
		if ( guts. screen_size. y < r[i].y + r[i].height )
			guts. screen_size. y = r[i].y + r[i].height;
	}
}

static Bool
open_screen( char * error_buf)
{
	if ( !prima_native_init()) {
		strlcpy( error_buf, "Error: no access to the screen", 256);
		return false;
	}
	guts. has_screen = true;
	read_screen_size();
	return true;
}

Bool
window_subsystem_init( char * error_buf)
{
	int i, fd[2];

	bzero( &guts, sizeof( guts));
	for ( i = 0; i < sizeof( guts. sys_timers) / sizeof( guts. sys_timers[0]); i++)
		guts. sys_timers[i]. who = FIRST_SYS_TIMER + i;
	guts. debug       = do_debug;
	guts. insert_mode = true;
	TAILQ_INIT( &guts. paintq);
	TAILQ_INIT( &guts. peventq);
	list_create( &guts. windows, 16, 16);

	if ( pipe( fd) != 0) {
		snprintf( error_buf, 256, "Error: cannot create a pipe: %s", strerror(errno));
		return false;
	}
	guts. connection           = fd[0];
	guts. connection_write_end = fd[1];
	fcntl( fd[0], F_SETFD, FD_CLOEXEC);
	fcntl( fd[1], F_SETFD, FD_CLOEXEC);
	guts. files = plist_create( 16, 16);
	prima_rebuild_watchers();

	if ( !prima_font_init()) {
		strlcpy( error_buf, "Error: cannot find any font", 256);
		return false;
	}

	guts. use_harfbuzz = do_harfbuzz;

	return do_screen ? open_screen( error_buf) : true;
}

Bool
window_subsystem_get_options( int * argc, char *** argv)
{
	static char * cocoa_argv[] = {
	"no-x11", "runs Prima without access to the screen",
#ifdef WITH_HARFBUZZ
	"no-harfbuzz", "do not use harfbuzz",
#endif
	"debug", "turns on debugging on subsystems, selected by characters (--debug=EF). "\
				"Recognized characters are: "\
				" 0(none),"\
				" E(events),"\
				" M(miscellaneous),"\
				" F(fonts),"\
				" U(calls to the functions that are not implemented yet),"\
				" A(all together)",
	};
	*argv = cocoa_argv;
	*argc = sizeof( cocoa_argv) / sizeof( char*);
	return true;
}

Bool
window_subsystem_set_option( char * option, char * value)
{
	if ( strcmp( option, "no-x11") == 0) {
		if ( value) warn("`--no-x11' option has no parameters");
		do_screen = false;
		return true;
	} else if ( strcmp( option, "yes-x11") == 0) {
		do_screen = true;
		return true;
	} else if ( strcmp( option, "no-harfbuzz") == 0) {
		if ( value) warn("`--no-harfbuzz' option has no parameters");
		do_harfbuzz = false;
		return true;
	} else if ( strcmp( option, "debug") == 0) {
		if ( !value) {
			warn("`--debug' must be given parameters. `--debug=A` assumed\n");
			do_debug = DEBUG_ALL;
		} else for ( ; *value; value++) switch ( tolower((int) *value)) {
		case '0': do_debug = 0;                        break;
		case 'e': do_debug |= DEBUG_EVENTS;            break;
		case 'm': do_debug |= DEBUG_MISC;              break;
		case 'f': do_debug |= DEBUG_FONTS;             break;
		case 'u': do_debug |= DEBUG_UNIMPLEMENTED;     break;
		case 'a': do_debug |= DEBUG_ALL;               break;
		}
		guts. debug = do_debug;
		return true;
	}
	return false;
}

void
window_subsystem_cleanup( void)
{
	PendingEvent *pe;
	while (( pe = TAILQ_FIRST( &guts. peventq)) != NULL) {
		TAILQ_REMOVE( &guts. peventq, pe, peventq_link);
		unprotect_object( pe-> recipient);
		free( pe);
	}
}

void
window_subsystem_done( void)
{
	prima_font_done();
	list_destroy( &guts. windows);
	if ( guts. files) {
		plist_destroy( guts. files);
		guts. files = NULL;
	}
	close( guts. connection);
	close( guts. connection_write_end);
}

/* components */

Bool
apc_component_create( Handle self)
{
	if ( !PComponent( self)-> sysData) {
		if ( !( PComponent( self)-> sysData = malloc( sizeof( CocoaSysData))))
			return false;
		bzero( PComponent( self)-> sysData, sizeof( CocoaSysData));
		((PCocoaSysData)(PComponent(self)-> sysData))-> component. self = self;
	}
	return true;
}

Bool
apc_component_destroy( Handle self)
{
	free( PComponent( self)-> sysData);
	PComponent( self)-> sysData = NULL;
	PComponent( self)-> handle  = NULL_HANDLE;
	return true;
}

Bool
apc_component_fullname_changed_notify( Handle self)
{
	return self != NULL_HANDLE;
}

/* messages */

Bool
apc_message( Handle self, PEvent e, Bool is_post)
{
	PendingEvent *pe;

	if ( is_post) {
		if (!( pe = alloc1(PendingEvent))) return false;
		memcpy( &pe-> event, e, sizeof( pe-> event));
		pe-> recipient = self;
		protect_object( self);
		TAILQ_INSERT_TAIL( &guts. peventq, pe, peventq_link);
	} else {
		CComponent(self)-> message( self, e);
		if ( PObject( self)-> stage == csDead) return false;
	}
	return true;
}

Bool
prima_simple_message( Handle self, int cmd, Bool is_post)
{
	Event e;

	bzero( &e, sizeof(e));
	e. cmd = cmd;
	e. gen. source = self;
	return apc_message( self, &e, is_post);
}

void
prima_cocoa_check_raise( void)
{
	if ( guts. callback_level == 0)
		exception_check_raise();
}

static int
send_pending_events( void)
{
	PendingEvent *pe, *next;
	int stage, events = 0;

	if ( !prima_guts.application ) return 0;

	for ( pe = TAILQ_FIRST( &guts. peventq); pe != NULL; pe = next) {
		Event event;
		Handle recipient = pe-> recipient;

		next  = TAILQ_NEXT( pe, peventq_link);
		stage = PComponent( recipient)-> stage;
		if ( stage == csConstructing) continue; /* not yet there */

		/* the handler can enter this function again, and can throw an exception */
		event = pe-> event;
		TAILQ_REMOVE( &guts. peventq, pe, peventq_link);
		free( pe);
		if ( stage == csNormal) {
			apc_message( recipient, &event, false);
			events++;
			next = TAILQ_FIRST( &guts. peventq);
		}
		unprotect_object( recipient);
		prima_cocoa_check_raise();
		if ( events > 100 ) break;
	}

	return events;
}

static int
send_close_requests( void)
{
	int i, events = 0;

	for ( i = 0; i < guts. windows. count; i++) {
		Event ev;
		Handle self = list_at( &guts. windows, i);
		DEFXX;

		if ( !XX-> flags. close_requested) continue;
		XX-> flags. close_requested = false;
		events++;

		/* is it under a modal window? */
		if ( self != C_APPLICATION-> map_focus( prima_guts. application, self))
			continue;

		bzero( &ev, sizeof( ev));
		ev. cmd = cmClose;
		ev. gen. source = self;
		protect_object( self);
		CComponent(self)-> message( self, &ev);
		if ( PObject( self)-> stage != csDead && ev. cmd) {
			if ( PWindow(self)-> modal)
				CWindow(self)-> cancel( self);
			else
				Object_destroy( self);
		}
		unprotect_object( self);
		prima_cocoa_check_raise();
		if ( !prima_guts. application) break;
		i = -1; /* the list might have changed */
	}

	return events;
}

static int
process_timers( void)
{
	int events = 0;
	struct timeval t;

	gettimeofday( &t, NULL);
	while ( guts. oldest && !timercmp( &guts. oldest-> when, &t, >)) {
		Handle who = guts. oldest-> who;
		apc_timer_start( who);
		if ( who > LAST_SYS_TIMER) {
			prima_simple_message( who, cmTimer, false);
			events++;
			prima_cocoa_check_raise();
		} else if ( who == CURSOR_TIMER)
			prima_cursor_tick();
	}
	return events;
}

static Bool
is_invalid_watcher( Handle self, void * dummy)
{
	fd_set set;
	struct timeval t = {0,0};
	FD_ZERO( &set);
	FD_SET( PFile(self)-> fd, &set);
	return select( PFile(self)-> fd + 1, &set, NULL, NULL, &t) < 0;
}

static int
process_file_events( void)
{
	int i, n, events = 0, files = 0;
	fd_set read_set, write_set, excpt_set;
	struct timeval t = {0,0};
	struct {
		Handle file;
		int    cmd;
	} *queue;

	if ( !prima_guts. application || guts. files-> count == 0) return 0;

	read_set  = guts. read_set;
	write_set = guts. write_set;
	excpt_set = guts. excpt_set;
	n = select( guts. max_fd + 1, &read_set, &write_set, &excpt_set, &t);
	if ( n == 0) return 0;
	if ( n < 0) {
		if ( errno != EINTR ) {
			Handle f;
			while (( i = list_first_that( guts. files, (void*) is_invalid_watcher, NULL)) >= 0) {
				f = list_at( guts. files, i);
				apc_file_detach( f);
			}
		}
		return 0;
	}

	if ( !( queue = malloc( sizeof( *queue) * guts. files-> count * 3))) return 0;

#define ENQUEUE(set,mask,command)                                     \
	if ( FD_ISSET( f-> fd, &set) && ( f-> eventMask & mask)) {    \
		queue[ files ]. file  = (Handle) f;                   \
		queue[ files++ ]. cmd = command;                      \
		protect_object(( Handle) f);                          \
	}
	for ( i = 0; i < guts. files-> count; i++) {
		PFile f = (PFile) list_at( guts. files, i);
		ENQUEUE( read_set,  feRead,      cmFileRead);
		ENQUEUE( write_set, feWrite,     cmFileWrite);
		ENQUEUE( excpt_set, feException, cmFileException);
	}
#undef ENQUEUE

	for ( i = 0; i < files; i++) {
		if ( PObject( queue[i]. file)-> stage == csNormal) {
			prima_simple_message( queue[i]. file, queue[i]. cmd, false);
			events++;
		}
		unprotect_object( queue[i]. file);
	}
	free( queue);
	prima_cocoa_check_raise();

	return events;
}

static int
handle_queued_events( void)
{
	int events = 0;

	if ( guts. has_screen) {
		events += prima_native_poll(0);
		prima_cocoa_check_raise();
	}
	if ( prima_guts. application) events += prima_process_input();
	if ( prima_guts. application) events += prima_process_menus();
	if ( prima_guts. application) events += send_close_requests();
	if ( prima_guts. application) events += prima_perform_pending_paints();
	if ( prima_guts. application) events += send_pending_events();
	events += process_timers();
	events += process_file_events();

	return events;
}

/* seconds until the next timer event */
static double
get_wait_time( void)
{
	double ret, max = ( guts. files-> count > 0) ? MAX_FILE_WAIT : MAX_WAIT;
	struct timeval t;

	if ( !guts. oldest) return max;
	gettimeofday( &t, NULL);
	ret =
		(double) ( guts. oldest-> when. tv_sec  - t. tv_sec ) +
		(double) ( guts. oldest-> when. tv_usec - t. tv_usec) / 1000000.0;
	if ( ret < 0) ret = 0;
	return ( ret < max) ? ret : max;
}

Bool
prima_one_loop_round( int wait, Bool care_of_application)
{
	int events;

#define GONE (!prima_guts. application || guts. application_close)
	if ( guts. application_close) return false;
	prima_kill_zombies();

	do {
		events = handle_queued_events();
		if ( wait == WAIT_NEVER || ( events > 0 && wait == WAIT_IF_NONE))
			return !GONE || !care_of_application;
		if ( GONE || guts. application_stop_signal)
			return false;
	} while ( events > 0);

	prima_simple_message( prima_guts. application, cmIdle, false);
	prima_cocoa_check_raise();

	while ( events == 0 && !GONE && !guts. application_stop_signal) {
		if ( guts. has_screen)
			events += prima_native_poll( get_wait_time());
		else
			usleep( 1000000 * get_wait_time());
		prima_cocoa_check_raise();
		exception_dispatch_pending_signals();
		if ( GONE ) break;
		events += handle_queued_events();
	}

	return !GONE;
#undef GONE
}

void
prima_cocoa_callback( void * owner, int what)
{
	Handle self = (Handle) owner;
	Bool flag;
	DEFXX;

	Edebug("event: callback %d for %s", what, PComponent(self)-> name);
	if ( PObject( self)-> stage > csNormal || !prima_guts. application) return;

	switch ( what) {
	case ncClose:
		/* the window cannot be destroyed from here */
		XX-> flags. close_requested = true;
		return;
	case ncActivate:
	case ncDeactivate:
		prima_input_activate( self, what == ncActivate);
		return;
	}

	if ( PObject( self)-> stage != csNormal || XX-> flags. setting_geometry) return;

	protect_object( self);
	guts. callback_level++;
	flag = exception_block( true);
	/* AppKit does not return from its own loop until the mouse button is
		released, so the window is to be repainted here */
	if ( prima_window_sync_geometry( self))
		prima_perform_pending_paints();
	exception_block( flag);
	guts. callback_level--;
	unprotect_object( self);
}

/* application */

Bool
apc_application_create( Handle self)
{
	DEFXX;
	if ( !guts. has_screen) return false;

	XX-> type. application   = true;
	XX-> type. widget        = true;
	XX-> type. drawable      = true;
	XX-> size                = guts. screen_size;
	XX-> flags. clip_owner   = true;
	XX-> flags. enabled      = true;
	XX-> flags. visible      = true;
	guts. application_close  = false;
	return true;
}

Bool
apc_application_close( Handle self)
{
	guts. application_close = true;
	return true;
}

Bool
apc_application_destroy( Handle self)
{
	prima_guts. application = NULL_HANDLE;
	return true;
}

Bool
apc_application_begin_paint_info( Handle self)
{
	Point zero = {0,0};
	prima_gp_begin_paint( self, NULL, zero, NULL);
	return true;
}

Bool
apc_application_end_paint_info( Handle self)
{
	prima_gp_end_paint( self);
	return true;
}

Bool
apc_application_go( Handle self)
{
	if ( !prima_guts. application) return false;

	guts. application_stop_signal = false;
	while ( !guts. application_stop_signal && prima_one_loop_round( WAIT_ALWAYS, true))
		;
	guts. application_stop_signal = false;
	return true;
}

Bool
apc_application_stop( Handle self)
{
	if ( !prima_guts. application) return false;
	guts. application_stop_signal = true;
	return true;
}

Bool
apc_application_yield( Bool wait_for_event)
{
	if ( !prima_guts. application) return false;
	guts. application_stop_signal = false;
	prima_one_loop_round( wait_for_event ? WAIT_IF_NONE : WAIT_NEVER, true);
	guts. application_stop_signal = false;
	return prima_guts. application != NULL_HANDLE && !guts. application_close;
}

Bool
apc_application_sync( void)
{
	return true;
}

Bool
apc_application_lock( Handle self)
{
	guts. app_lock++;
	return true;
}

Bool
apc_application_unlock( Handle self)
{
	if ( guts. app_lock > 0) guts. app_lock--;
	return true;
}

int
apc_application_get_gui_info( char * description, int len1, char * language, int len2)
{
	if ( description)
		strlcpy( description, "Cocoa", len1);
	if ( language && len2 > 0) {
		char * lang = getenv("LANG");
		if ( lang) {
			while ( len2 > 1 && ( *lang == '-' || islower((int)*lang))) {
				*(language++) = *(lang++);
				len2--;
			}
		}
		*language = 0;
	}
	return guiCocoa;
}

int
apc_application_get_os_info(
	char *system, int slen, char *release, int rlen,
	char *vendor, int vlen, char *arch, int alen
) {
	struct utsname name;

	if ( uname( &name) != 0) bzero( &name, sizeof( name));
	if ( system)  strlcpy( system,  name. sysname, slen);
	if ( release) strlcpy( release, name. release, rlen);
	if ( vendor)  strlcpy( vendor,  "Apple", vlen);
	if ( arch)    strlcpy( arch,    name. machine, alen);

	return apcUnix;
}

Point
apc_application_get_size( Handle self)
{
	if ( guts. has_screen) read_screen_size();
	return guts. screen_size;
}

Box *
apc_application_get_monitor_rects( Handle self, int * nrects)
{
	NativeRect r[MAX_MONITORS];
	Box * ret;
	int i;

	*nrects = 0;
	if ( !guts. has_screen) return NULL;
	*nrects = prima_native_get_monitors( r, MAX_MONITORS);
	if ( !( ret = malloc( sizeof( Box) * ( *nrects + 1)))) {
		*nrects = 0;
		return NULL;
	}
	for ( i = 0; i < *nrects; i++) {
		ret[i]. x      = r[i]. x;
		ret[i]. y      = r[i]. y;
		ret[i]. width  = r[i]. width;
		ret[i]. height = r[i]. height;
	}
	return ret;
}

/* system */

int
apc_sys_get_value( int v)
{
	switch ( v) {
	case svYTitleBar:            return 22;
	case svMousePresent:         return 1;
	case svMouseButtons:         return 3;
	case svWheelPresent:         return 1;
	case svSubmenuDelay:         return 200;
	case svFullDrag:             return 1;
	case svXIcon:
	case svYIcon:                return 64;
	case svXSmallIcon:
	case svYSmallIcon:           return 20;
	case svXPointer:
	case svYPointer:             return 16;
	case svXScrollbar:
	case svYScrollbar:           return 19;
	case svXCursor:              return 1;
	case svAutoScrollFirst:      return 200;
	case svAutoScrollNext:       return 50;
	case svXbsNone:
	case svYbsNone:
	case svXbsSizeable:
	case svYbsSizeable:
	case svXbsSingle:
	case svYbsSingle:
	case svXbsDialog:
	case svYbsDialog:            return 0;
	case svShapeExtension:       return 0;
	case svDblClickDelay:        return 500;
	case svColorPointer:         return 1;
	case svCanUTF8_Input:        return 1;
	case svCanUTF8_Output:       return 1;
	case svCompositeDisplay:     return 1;
	case svLayeredWidgets:       return 0;
	case svFixedPointerSize:     return 0;
	case svFriBidi:              return prima_guts. use_fribidi;
	case svLibThai:              return prima_guts. use_libthai;
	case svAntialias:            return 1;
	default:
		return -1;
	}
}

Bool
apc_sys_get_insert_mode( void)
{
	return guts. insert_mode;
}

Bool
apc_sys_set_insert_mode( Bool insert_mode)
{
	guts. insert_mode = insert_mode;
	return true;
}

Bool
apc_beep( int style)
{
	if ( guts. has_screen) prima_native_beep();
	return true;
}

char *
apc_system_action( const char * params)
{
	if ( strcmp( params, "XOpenDisplay") == 0) {
		/* called this way for compatibility with X11, see Prima::noX11 */
		char error_buf[256];
		if ( guts. has_screen)
			return duplicate_string( "the screen is already opened");
		return open_screen( error_buf) ? NULL : duplicate_string( error_buf);
	}
	if ( strcmp( params, "shaper") == 0) {
		/* there is no xft, but the glyphs come from the same source */
		return duplicate_string( guts. use_harfbuzz ? "xft harfbuzz" : "xft");
	}
	warn("Unknown sysaction:%s", params);
	return NULL;
}

char *
apc_get_user_name( void)
{
	char * c = getlogin();
	return c ? c : "";
}

Bool
apc_query_drives_map( const char * first_drive, char * result, int len)
{
	if ( result && len > 0) *result = 0;
	return true;
}

int
apc_query_drive_type( const char * drive)
{
	return dtNone;
}

Bool
apc_dl_export( char * path)
{
	return true;
}
