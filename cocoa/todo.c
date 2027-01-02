/***********************************************************/
/*                                                         */
/*  Functions that are not implemented yet (cocoa)         */
/*                                                         */
/*  These do nothing; run with --debug=U to see which are  */
/*  called. Once implemented, a function is to be removed  */
/*  from here.                                             */
/*                                                         */
/***********************************************************/

#include "apricot.h"
#include "cocoa/guts.h"

static void
report( const char * name)
{
	prima_debug( "not implemented: %s", name);
}

/* reports each function once */
#define REPORT                                                  \
	static Bool reported = false;                           \
	if (( guts. debug & DEBUG_UNIMPLEMENTED) && !reported) {\
		reported = true;                                \
		report( __func__);                              \
	}

#define TODO(type,name,args,value) type name args { REPORT; return value; }
#define TODO_VOID(name,args)       void name args { REPORT; }
#define TODO_STRUCT(type,name,args) type name args { type ret; REPORT; bzero( &ret, sizeof( ret)); return ret; }

/* last */
TODO( char *, apc_last_error, ( void), NULL)

/* application */
TODO( Bool, apc_application_begin_paint, ( Handle self), false)
TODO( Bool, apc_application_end_paint, ( Handle self), true)
TODO( Bool, apc_application_get_bitmap, ( Handle self, Handle image, int x, int y, int xLen, int yLen), false)
TODO( Handle, apc_application_get_handle, ( Handle self, ApiHandle apiHandle), NULL_HANDLE)
TODO_STRUCT( Rect, apc_application_get_indents, ( Handle self))

/* window */
TODO( Bool, apc_window_get_icon, ( Handle self, Handle icon), false)
TODO( int, apc_window_get_window_state, ( Handle self), wsNormal)
TODO( Bool, apc_window_set_icon, ( Handle self, Handle icon), true)
TODO( Bool, apc_window_set_window_state, ( Handle self, int state), false)

/* pointer */
TODO_STRUCT( Point, apc_pointer_get_hot_spot, ( Handle self))
TODO( int, apc_pointer_get_shape, ( Handle self), 0)
TODO_STRUCT( Point, apc_pointer_get_size, ( Handle self))
TODO( Bool, apc_pointer_get_bitmap, ( Handle self, Handle icon), false)
TODO( Bool, apc_pointer_get_visible, ( Handle self), false)
TODO( Bool, apc_pointer_set_shape, ( Handle self, int sysPtrId), false)
TODO( Bool, apc_pointer_set_user, ( Handle self, Handle icon, Point hotSpot), true)
TODO( Bool, apc_pointer_set_visible, ( Handle self, Bool visible), true)

/* dnd */
TODO( Bool, apc_dnd_get_aware, ( Handle self), false)
TODO( Bool, apc_dnd_set_aware, ( Handle self, Bool is_target), true)
TODO( int, apc_dnd_start, ( Handle self, int actions, Bool default_pointers, Handle * counterpart), 0)
TODO( Handle, apc_dnd_get_clipboard, ( Handle self), NULL_HANDLE)

/* show */
TODO( Bool, apc_show_message, ( const char* message, Bool utf8), false)

/* prn */
TODO( Bool, apc_prn_create, ( Handle self), true)
TODO( Bool, apc_prn_destroy, ( Handle self), true)
TODO( PrinterInfo*, apc_prn_enumerate, ( Handle self, int * count), NULL)
TODO( Bool, apc_prn_select, ( Handle self, const char* printer), true)
TODO( ApiHandle, apc_prn_get_handle, ( Handle self), NULL_HANDLE)
TODO( char*, apc_prn_get_selected, ( Handle self), NULL)
TODO_STRUCT( Point, apc_prn_get_size, ( Handle self))
TODO_STRUCT( Point, apc_prn_get_resolution, ( Handle self))
TODO( char*, apc_prn_get_default, ( Handle self), NULL)
TODO( Bool, apc_prn_setup, ( Handle self), false)
TODO( Bool, apc_prn_begin_doc, ( Handle self, const char* docName), false)
TODO( Bool, apc_prn_begin_paint_info, ( Handle self), false)
TODO( Bool, apc_prn_end_doc, ( Handle self), false)
TODO( Bool, apc_prn_end_paint_info, ( Handle self), true)
TODO( Bool, apc_prn_new_page, ( Handle self), false)
TODO( Bool, apc_prn_abort_doc, ( Handle self), false)
TODO( Bool, apc_prn_enum_options, ( Handle self, int * count, char *** options), false)
TODO( Bool, apc_prn_get_option, ( Handle self, char * option, char ** value), false)
TODO( Bool, apc_prn_set_option, ( Handle self, char * option, char * value), true)

/* fetch */
TODO( Bool, apc_fetch_resource, ( const char *className, const char *name, const char *resClass, const char *res, Handle owner, int resType, void *val), false)

/* lookup */
TODO( Color, apc_lookup_color, ( const char *colorName), clInvalid)
