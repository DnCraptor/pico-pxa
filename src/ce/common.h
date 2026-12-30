/*
 * pico-pxa: what the controls of commctrl.dll and AYGSHELL share.
 * SPDX-License-Identifier: MIT
 *
 * They are window classes with native procedures, like those of control.h; a control's data is in
 * PSRAM, its address in the window's first extra word.
 */
#ifndef CE_COMMON_H
#define CE_COMMON_H

#include "control.h"

enum { WM_NOTIFY = 0x4e, WM_SETREDRAW = 0xb, WM_HELP = 0x53, WM_USER = 0x400, CCM_SETBKCOLOR = 0x2001, CCM_SETUNICODEFORMAT = 0x2005, CCM_GETUNICODEFORMAT, CCM_SETVERSION, CCM_GETVERSION,
       CCM_SETNOTIFYWINDOW };
enum { NM_CLICK = -2, NM_DBLCLK = -3, NM_RETURN = -4, NM_RCLICK = -5, NM_RDBLCLK = -6, NM_SETFOCUS = -7, NM_KILLFOCUS = -8, NM_CUSTOMDRAW = -12, NM_RELEASEDCAPTURE = -16 };
enum { CCS_TOP = 1, CCS_NOMOVEY, CCS_BOTTOM, CCS_NORESIZE, CCS_NOPARENTALIGN = 8, CCS_NODIVIDER = 0x40, CCS_VERT = 0x80 };
#define CLR_NONE 0xffffffffu
#define CLR_DEFAULT 0xff000000u
typedef struct { uint32_t from, id; int32_t code; } nmhdr_t;            /* a NMHDR */
enum { CDDS_PREPAINT = 1, CDDS_POSTPAINT, CDDS_ITEMPREPAINT = 0x10001, CDDS_ITEMPOSTPAINT, CDDS_SUBITEM = 0x20000, CDRF_NEWFONT = 2, CDRF_SKIPDEFAULT = 4, CDRF_NOTIFYPOSTPAINT = 0x10,
       CDRF_NOTIFYITEMDRAW = 0x20, CDIS_SELECTED = 1, CDIS_DISABLED = 4, CDIS_CHECKED = 8, CDIS_FOCUS = 16 };
typedef struct { nmhdr_t n; uint32_t stage, hdc; rect_t rc; uint32_t item, state, param; } customdraw_t;         /* a NMCUSTOMDRAW */

/* ---- common.c ---- */

void common_start(void);                        /* the classes; again does no harm */
uint32_t control_tell(uint32_t h, int32_t code, nmhdr_t *n);    /* WM_NOTIFY to the parent; n: what it begins, or NULL */
void control_paint(uint32_t h, uint32_t wparam, void (*draw)(uint32_t h, uint32_t hdc));        /* WM_PAINT, also into a DC that is given */
WCHAR *control_copied(const WCHAR *s);          /* in the heap; NULL: no memory */
static inline void *control_data(uint32_t h) { window_t *w = gwe_get(h, OBJ_WINDOW); return w ? (void *)(uintptr_t)w->extra[0] : NULL; }
void *control_new(uint32_t h, uint32_t bytes);  /* zeros, at WM_CREATE */
void control_free(uint32_t h);                  /* at WM_NCDESTROY */
void *control_grown(void *list, uint32_t n, uint32_t *room, uint32_t bytes);    /* a list with room for one more; NULL: no memory, it stays */
int32_t control_width(uint32_t hdc, const WCHAR *s);            /* in one line, & is no letter */
static inline uint32_t control_font(uint32_t font) { return font ? font : ce_GetStockObject(13); }      /* for WM_GETFONT: SYSTEM_FONT; programs ask it for its size */
void control_align(uint32_t h, int32_t height); /* a bar at the parent's upper or lower edge, by its CCS_xxx */
uint32_t common_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);           /* CCM_xxx, else DefWindowProc() */

/* ---- imagelist.c ---- */

void images_draw(uint32_t list, int32_t i, uint32_t hdc, int32_t x, int32_t y, uint32_t style); /* ILD_xxx */
void images_keep(uint32_t list);                /* ImageList_Destroy leaves it alone */
bool images_size(uint32_t list, int32_t *w, int32_t *h);                                        /* false: there is none */
enum { ILD_TRANSPARENT = 1, ILD_BLEND25 = 2, ILD_BLEND50 = 4, ILD_GRAY = 0x10000 };             /* the last one is our own: what cannot be chosen */
uint32_t ce_ImageList_Create(int32_t cx, int32_t cy, uint32_t flags, int32_t first, int32_t grow);
uint32_t ce_ImageList_Destroy(uint32_t h);
uint32_t ce_ImageList_ReplaceIcon(uint32_t h, uint32_t i, uint32_t icon);         /* i: ~0: one more */
uint32_t ce_ImageList_GetIcon(uint32_t h, uint32_t i, uint32_t flags);
uint32_t ce_DestroyIcon(uint32_t h);
uint32_t ce_ImageList_Remove(uint32_t h, uint32_t i);
uint32_t ce_ImageList_AddMasked(uint32_t h, uint32_t bitmap, uint32_t color);
uint32_t ce_ImageList_GetImageCount(uint32_t h);
uint32_t ce_ImageList_LoadImage(uint32_t instance, uint32_t name, int32_t cx, int32_t grow, uint32_t color, uint32_t type, uint32_t flags);
uint32_t ce_CreateCompatibleDC(uint32_t like);
uint32_t ce_DeleteDC(uint32_t h);
uint32_t ce_CreateCompatibleBitmap(uint32_t hdc, int32_t w, int32_t h);
uint32_t ce_BitBlt(uint32_t hdc, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t from, int32_t sx, int32_t sy, uint32_t rop);
uint32_t ce_StretchBlt(uint32_t hdc, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t from, int32_t sx, int32_t sy, int32_t sw, int32_t sh, uint32_t rop);
uint32_t ce_CreateIconIndirect(uint32_t info);
enum { VIEW_ICONS = 15, SHELL_ICONS = 27, ICONS = 31 };         /* STD_xxx, then VIEW_xxx, then shell.c's */
extern const uint64_t ce_icons[ICONS][15];      /* icons.c */
uint32_t icons_bitmap(uint32_t first, uint32_t n);              /* of them, side by side; 0xc0c0c0 is nothing */

/* ---- shell.c, launch.c ---- */

bool shell_class(const WCHAR *key, const WCHAR *below, WCHAR *to, uint32_t cap);                /* a nameless value of HKEY_CLASSES_ROOT, a string */
const WCHAR *shell_last(const WCHAR *s, WCHAR c);               /* where the last \\ is, or the last . of a file's name; NULL: nowhere */
void launch_closes(void);                       /* the program has taken the WM_CLOSE with LAUNCH_CLOSE */
enum { LAUNCH_CLOSE = 0x4c415543 };

/* ---- menu.c: for bars of menus ---- */

uint32_t menu_count(uint32_t menu);
typedef struct { uint32_t id, sub, state; const WCHAR *text; } menu_look_t;             /* state: 1 grey, 2 disabled */
bool menu_look(uint32_t menu, uint32_t i, menu_look_t *l);
bool menus_up(void);
/* The menu that belongs to a place of a bar. at(): which place is under the mouse, or -1. The answer: another place
 * to go to, -1 none (what was chosen has been posted to the owner), or MENU_LEFT, MENU_RIGHT. first: by a key */
enum { MENU_LEFT = -2, MENU_RIGHT = -3 };
int32_t menu_of_bar(uint32_t menu, uint32_t index, uint32_t owner, const rect_t *place, bool first, uint32_t bar, int32_t (*at)(uint32_t bar, int32_t x, int32_t y), int32_t here);

/* ---- toolbar.c ---- */

uint32_t toolbar_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t rebar_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
bool toolbar_key(window_t *root, uint32_t c);   /* a letter with Alt, or 0: Alt alone, F10; true: it was for its bar of menus */
enum { TB_ENABLEBUTTON = 0x401, TB_CHECKBUTTON, TB_PRESSBUTTON, TB_HIDEBUTTON, TB_INDETERMINATE, TB_ISBUTTONENABLED = 0x409, TB_ISBUTTONCHECKED, TB_ISBUTTONPRESSED, TB_ISBUTTONHIDDEN,
       TB_ISBUTTONINDETERMINATE, TB_SETSTATE = 0x411, TB_GETSTATE, TB_ADDBITMAP, TB_ADDBUTTONSA, TB_INSERTBUTTONA, TB_DELETEBUTTON, TB_GETBUTTON, TB_BUTTONCOUNT, TB_COMMANDTOINDEX,
       TB_GETITEMRECT = 0x41d, TB_BUTTONSTRUCTSIZE, TB_SETBUTTONSIZE, TB_SETBITMAPSIZE, TB_AUTOSIZE, TB_GETTOOLTIPS = 0x423, TB_SETTOOLTIPS, TB_SETPARENT, TB_SETROWS = 0x427, TB_GETROWS,
       TB_SETCMDID = 0x42a, TB_CHANGEBITMAP, TB_GETBITMAP, TB_REPLACEBITMAP = 0x42e, TB_SETINDENT, TB_SETIMAGELIST, TB_GETIMAGELIST, TB_LOADIMAGES, TB_GETRECT, TB_SETHOTIMAGELIST, TB_GETHOTIMAGELIST,
       TB_SETDISABLEDIMAGELIST, TB_GETDISABLEDIMAGELIST, TB_SETSTYLE, TB_GETSTYLE, TB_GETBUTTONSIZE, TB_SETBUTTONWIDTH, TB_SETMAXTEXTROWS, TB_GETTEXTROWS, TB_GETBUTTONINFOW = 0x43f,
       TB_SETBUTTONINFOW, TB_INSERTBUTTONW = 0x443, TB_ADDBUTTONSW, TB_HITTEST, TB_GETBUTTONTEXTW = 0x44b, TB_ADDSTRINGW = 0x44d, TB_GETMAXSIZE = 0x453, TB_SETEXTENDEDSTYLE, TB_GETEXTENDEDSTYLE };
enum { TBSTATE_CHECKED = 1, TBSTATE_PRESSED = 2, TBSTATE_ENABLED = 4, TBSTATE_HIDDEN = 8, TBSTATE_INDETERMINATE = 16, TBSTATE_WRAP = 32 };
enum { TBSTYLE_SEP = 1, TBSTYLE_CHECK = 2, TBSTYLE_GROUP = 4, TBSTYLE_DROPDOWN = 8, TBSTYLE_AUTOSIZE = 16, TBSTYLE_WRAPABLE = 0x200, TBSTYLE_FLAT = 0x800, TBSTYLE_LIST = 0x1000 };
typedef struct { int32_t image, id; uint8_t state, style; uint16_t none; uint32_t data; int32_t string; } tbbutton_t;    /* a TBBUTTON */
enum { BAR_HEIGHT = 26 };                       /* a command bar, a menu bar of the shell */
/* The shell's bar of menus is a toolbar at the lower edge of the screen: what it has besides */
enum { BAR_SETMAIN = 0x5f0, BAR_SETSUB, BAR_ISSHELL };          /* messages of our own: wparam a menu; wparam a button's place, lparam a menu; this window is one */
enum { SHCMBM_SETSUBMENU = 0x590, SHCMBM_GETSUBMENU, SHCMBM_GETMENU };

/* ---- aygshell.c ---- */

extern window_t *shell_bar;                     /* the line at the upper edge of the screen; NULL: this program has none */
void shell_start(void);                         /* with the first window */
void shell_end(void);
void shell_wanted(void);                        /* the program uses AYGSHELL */
void shell_draw(const region_t *part);          /* that much of the line */
bool shell_mouse(bool there, uint32_t vk, bool down, int32_t x, int32_t y);     /* vk 0: it has moved; true: that was for the line */
void shell_again(void);                         /* another window is active, or its title has changed */
int32_t shell_top(void);                        /* where the windows' area begins */
uint32_t ce_SHFindMenuBar(uint32_t h);

/* ---- header.c ---- */

enum { HDM_GETITEMCOUNT = 0x1200, HDM_DELETEITEM = 0x1202, HDM_LAYOUT = 0x1205, HDM_HITTEST, HDM_GETITEMRECT, HDM_SETIMAGELIST, HDM_GETIMAGELIST, HDM_INSERTITEM, HDM_GETITEM, HDM_SETITEM,
       HDM_ORDERTOINDEX = 0x120f, HDM_GETORDERARRAY = 0x1211, HDM_SETORDERARRAY };
typedef struct { int32_t cx, image; uint32_t pos, bitmap, fmt, param; WCHAR *text; } heading_t;                 /* pos: which one from the left */
heading_t *header_items(uint32_t h, uint32_t *n);
uint32_t header_at(uint32_t h, uint32_t place);                 /* which one is there */
rect_t header_rect(uint32_t h, uint32_t i);                     /* in the header */
int32_t header_width(uint32_t h);
int32_t header_height(uint32_t h);              /* that it should have */

/* ---- common.c: a name that is edited in its place (list view, tree view) ---- */

enum { LABEL_DONE = 0x5f8 };                    /* to its owner: wparam: Enter, or 0 for Escape; lparam: the edit control, which goes afterwards */
uint32_t label_edit(uint32_t h, const rect_t *r, const WCHAR *text, uint32_t font);

/* ---- the others' procedures ---- */

uint32_t status_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t progress_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t updown_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t track_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t tab_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t header_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t listview_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t tree_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t date_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t month_proc(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);

#endif
