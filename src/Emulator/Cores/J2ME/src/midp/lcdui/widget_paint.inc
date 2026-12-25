/* ================================================================== */
/* The built-in widget renderer                                        */
/* ================================================================== */
/*
 * A MIDlet that never draws anything itself still has to see its Form, List,
 * TextBox and Alert: those screens are the device's UI, not the game's.  This
 * section renders them with the nj_gfx primitives.
 *
 * Legibility beats beauty: a title bar, a scrollable content area, a selection
 * highlight, soft-key command labels and a ticker.  Everything is laid out
 * from the font metrics, so it adapts to any screen size.
 */
#define UI_PAD      3
#define UI_BAR_H    20
#define UI_ROW_GAP  2
#define UI_ITEM_H   18

/* Palette. */
#define UI_BG       0xFFF0F0F0u
#define UI_TEXT     0xFF000000u
#define UI_DIM      0xFF606060u
#define UI_TITLE_BG 0xFF305080u
#define UI_TITLE_FG 0xFFFFFFFFu
#define UI_SEL_BG   0xFF3060C0u
#define UI_SEL_FG   0xFFFFFFFFu
#define UI_BORDER   0xFF808080u
#define UI_SOFT_BG  0xFFD0D0D0u
#define UI_GAUGE_BG 0xFFFFFFFFu
#define UI_GAUGE_FG 0xFF2050A0u
#define UI_ALERT_BG 0xFFFFF0C0u

/* The per-frame UI state: what the content area scrolls to and which font
 * metrics it is using.  A stack local, never a global. */
typedef struct ui_frame {
    int scroll;      /* first visible content line/row */
    int content_y;   /* device y of the top of the content area */
    int content_h;   /* height of the content area */
    int row_h;       /* one text row */
    int small_h;     /* one small-text row */
    int content_w;
    nj_ref font;
    nj_ref small;
} ui_frame;

/*
 * Draw one line of UI text.  The rasterizer clips natively, so long strings
 * simply run under the next widget rather than corrupting the frame; callers
 * pass the width they reserved.
 */
/*
 * Draw a Java string, WRAPPING it at maxw.
 *
 * This used to take maxw and ignore it - the text was not clipped at the panel
 * edge, it was drawn straight past it, which is why a real game's error Alert
 * showed "java.lang.Except..." and stopped.  MIDP wraps.
 *
 * Every built-in renderer goes through here (Alert, Form, List, TextBox), so
 * the wrap belongs here too rather than in each of them.
 *
 * The break is at the last space that fits, falling back to a hard break inside
 * a word that is longer than the line - a URL or a class name has no spaces, and
 * running it off the edge is the behaviour being fixed.
 */
/* A NULL Graphics measures exactly the same line breaks used for drawing. */
static int ui_text(nj_vm *vm, nj_gfx *g, nj_ref font, nj_ref s, int x, int y,
                   int maxw)
{
    const nj_u2 *ch;
    const nj_font *f = g ? g->font : nj_midp_font_for(vm, font);
    int len, i, start = 0, last_space = -1, w = 0, cy = y;
    nj_s8 lines = 1;
    if (!s || !f || f->height <= 0) return 0;
    ch = nj_string_chars(s);
    len = (int)nj_string_len(s);
    if (!ch || len <= 0) return 0;
    for (i = 0; i < len; i++) {
        int newline = ch[i] == '\n' || ch[i] == '\r';
        int cw = newline ? 0 : nj_font_char_width(f, ch[i]);
        if (newline) {
            if (g && i > start)
                nj_gfx_draw_text(g, ch+start, i-start, x, cy, NJ_ANCHOR_LEFT|NJ_ANCHOR_TOP);
            if (ch[i] == '\r' && i+1 < len && ch[i+1] == '\n') ++i;
            start = i+1; last_space = -1; w = 0; ++lines;
            cy = cy > 0x7fffffff-f->height ? 0x7fffffff : cy+f->height;
            continue;
        }
        if (ch[i] == ' ') last_space = i;
        if (maxw > 0 && (nj_s8)w+cw > maxw && i > start) {
            int brk = last_space > start ? last_space : i;
            if (g) nj_gfx_draw_text(g, ch+start, brk-start, x, cy, NJ_ANCHOR_LEFT|NJ_ANCHOR_TOP);
            start = ch[brk] == ' ' ? brk+1 : brk;
            i = start-1; last_space = -1; w = 0; ++lines;
            cy = cy > 0x7fffffff-f->height ? 0x7fffffff : cy+f->height;
            continue;
        }
        w += cw;
    }
    if (g && start < len)
        nj_gfx_draw_text(g, ch+start, len-start, x, cy, NJ_ANCHOR_LEFT|NJ_ANCHOR_TOP);
    return lines*f->height > 0x7fffffff ? 0x7fffffff : (int)(lines*f->height);
}

/* Standard "row" background: a highlight when selected. */
static void ui_row_bg(nj_gfx *g, int x, int y, int w, int h, int selected)
{
    nj_gfx_set_color(g, selected ? UI_SEL_BG : UI_BG);
    nj_gfx_fill_rect(g, x, y, w, h);
}

static void ui_row_text(nj_vm *vm, nj_gfx *g, nj_ref font, nj_ref s, int x,
                        int y, int maxw, int selected)
{
    nj_gfx_set_color(g, selected ? UI_SEL_FG : UI_TEXT);
    ui_text(vm, g, font, s, x, y, maxw);
}

/* ------------------------------------------------------------------ */
/* Items                                                               */
/* ------------------------------------------------------------------ */
/*
 * Measure an Item.  Items answer through an abstract njHeight()/njText()
 * method pair, so a widget the game defines itself renders through the same
 * path as the built-in ones and a missing override raises
 * AbstractMethodError instead of drawing nothing.
 */
static nj_ref item_text(nj_vm *vm, nj_ref item);

static int item_measure(nj_vm *vm, nj_ref item, const ui_frame *uf, int avail)
{
    nj_value a[1];
    nj_s4 h;

    if (!item) {
        return 0;
    }
    a[0].i = avail;
    h = nj_call_int(vm, item, NJ_C_ITEM, "njHeight", "(I)I", a);
    if (vm->exception) {
        nj_clear_exception(vm);
        return UI_ITEM_H;
    }
    if (isa(vm, item, NJ_C_STRINGITEM)) {
        int text_h = ui_text(vm, NULL, uf->font, item_text(vm, item), 0, 0, avail);
        if (text_h > h) h = text_h;
    } else if (isa(vm, item, NJ_C_IMAGEITEM)) {
        nj_image image;
        nj_ref ref = rget(vm, item, NJ_C_ITEM, "itImage", D_IMAGE);
        if (ref && nj_midp_image_view(vm, ref, &image) && image.height > h) h = image.height;
    }
    {
        nj_s4 preferred = fget(vm, item, NJ_C_ITEM, "itPrefH", D_INT);
        if (preferred > h) h = preferred;
    }
    if (h < 0) {
        h = 0;
    }
    if (h > 0) {
        nj_ref label = rget(vm, item, NJ_C_ITEM, "itLabel", D_STR);
        if (label && nj_string_len(label) > 0u) {
            int label_h = ui_text(vm, NULL, uf->small, label, 0, 0, avail);
            if (label_h < uf->small_h) label_h = uf->small_h;
            h = (nj_s8)h+label_h > 0x7fffffff ? 0x7fffffff : h+label_h;
        }
    }
    return (int)h;
}

/* The text an Item currently shows, or NULL. */
static nj_ref item_text(nj_vm *vm, nj_ref item)
{
    nj_ref s;

    if (!item) {
        return NULL;
    }
    s = nj_call_ref(vm, item, NJ_C_ITEM, "njText", "()Ljava/lang/String;", NULL);
    if (vm->exception) {
        nj_clear_exception(vm);
        return NULL;
    }
    return s;
}

/*
 * The default Item renderer: a label in small type, then the item's text, or
 * its bitmap if it has one.  Used for every Item whose class does not override
 * njDraw().
 */
static void item_draw_default(nj_vm *vm, nj_gfx *g, nj_ref item, const ui_frame *uf,
                              int x, int y, int w, int selected)
{
    nj_ref label = rget(vm, item, NJ_C_ITEM, "itLabel", D_STR);
    int ty = y;
    nj_ref img = rget(vm, item, NJ_C_ITEM, "itImage", D_IMAGE);

    if (label && nj_string_len(label) > 0u) {
        nj_gfx_set_color(g, selected ? UI_SEL_FG : UI_DIM);
        int label_h = ui_text(vm, g, uf->small, label, x, ty, w);
        ty += label_h > uf->small_h ? label_h : uf->small_h;
    }
    if (img) {
        nj_image view;
        if (nj_midp_image_view(vm, img, &view)) {
            nj_gfx_draw_image(g, &view, x, ty, 0, 0, view.width, view.height);
            ty += view.height;
        }
        return;
    }
    ui_row_text(vm, g, uf->font, item_text(vm, item), x, ty, w, selected);
}

/*
 * Render one Item and return the height it consumed.  A class may override
 * njDraw(Graphics, int, int, int, boolean) -> int; the default implementation
 * below handles every built-in widget through the abstract njText()/njHeight()
 * contract, while a CustomItem paints itself (see customitem_render).
 */
static int customitem_render(nj_vm *vm, nj_gfx *g, nj_ref item,
                             const ui_frame *uf, int x, int y, int w,
                             int selected);

static int item_draw(nj_vm *vm, nj_gfx *g, nj_ref item, const ui_frame *uf,
                     int x, int y, int w, int selected)
{
    int h;

    if (!item) {
        return 0;
    }
    if (isa(vm, item, NJ_C_CUSTOMITEM)) {
        return customitem_render(vm, g, item, uf, x, y, w, selected);
    }
    h = item_measure(vm, item, uf, w);
    item_draw_default(vm, g, item, uf, x, y, w, selected);
    return (h > 0) ? h : UI_ITEM_H;
}

/* Defined with DateField, used by the Form key handler above it. */
static nj_s8 df_millis(nj_vm *vm, nj_ref self);
static void df_set_millis(nj_vm *vm, nj_ref self, nj_s8 t);

/* ------------------------------------------------------------------ */
/* Screen chrome                                                       */
/* ------------------------------------------------------------------ */
static void ui_title(nj_vm *vm, nj_gfx *g, nj_ref title, int w, int scroll)
{
    int x = UI_PAD;

    nj_gfx_set_color(g, UI_TITLE_BG);
    nj_gfx_fill_rect(g, 0, 0, w, UI_BAR_H);
    nj_gfx_set_color(g, UI_TITLE_FG);
    if (title && nj_string_len(title) > 0u) {
        ui_text(vm, g, NULL, title, x, (UI_BAR_H - 11) / 2 + 1, w - 2 * UI_PAD);
    }
    (void)scroll;
}

/* A soft-key bar: the commands the user can reach, with their labels. */
static void ui_softkeys(nj_vm *vm, nj_gfx *g, nj_ref displayable, int w,
                        const ui_frame *uf)
{
    nj_ref commands[2];
    int col;
    int y = g->surf->height - UI_BAR_H;
    screen_commands(vm, displayable, &commands[0], &commands[1]);
    if (commands[0] == commands[1]) { commands[1] = NULL; }

    nj_gfx_set_color(g, UI_SOFT_BG);
    nj_gfx_fill_rect(g, 0, y, w, UI_BAR_H);
    nj_gfx_set_color(g, UI_BORDER);
    nj_gfx_line(g, 0, y, w - 1, y);
    for (col = 0; col < 2; col++) {
        nj_ref c = commands[col];
        nj_ref label;
        int lw;
        int x;

        if (!c) {
            continue;
        }
        label = rget(vm, c, NJ_C_COMMAND, "cmdLabel", D_STR);
        if (!label) {
            continue;
        }
        lw = text_width(vm, uf->small, label);
        if (lw > w / 2 - 4) {
            continue;
        }
        x = (col == 0) ? UI_PAD : (w - UI_PAD - lw);
        nj_gfx_set_color(g, UI_TEXT);
        text_draw(g, label, x, y + (UI_BAR_H - uf->small_h) / 2 + 1,
                  NJ_ANCHOR_LEFT | NJ_ANCHOR_TOP);
    }
}

/* The ticker: a marquee strip the game can set on any screen. */
static void ui_ticker(nj_vm *vm, nj_gfx *g, nj_ref ticker, int w, int y,
                      int *phase)
{
    nj_ref s = rget(vm, ticker, NJ_C_TICKER, "tkString", D_STR);
    int tw;

    if (!s || nj_string_len(s) == 0u) {
        return;
    }
    nj_gfx_set_color(g, UI_DIM);
    nj_gfx_fill_rect(g, 0, y, w, 13);
    tw = text_width(vm, NULL, s);
    if (tw <= w - 2 * UI_PAD) {
        nj_gfx_set_color(g, UI_TEXT);
        text_draw(g, s, UI_PAD, y + 1, NJ_ANCHOR_LEFT | NJ_ANCHOR_TOP);
        return;
    }
    /* Scrolling marquee: the phase advances one pixel per frame. */
    *phase = (*phase + 1) % (tw + 8);
    nj_gfx_set_color(g, UI_TEXT);
    text_draw(g, s, UI_PAD + w - *phase, y + 1, NJ_ANCHOR_LEFT | NJ_ANCHOR_TOP);
}

/* ------------------------------------------------------------------ */
/* Form / List / TextBox                                               */
/* ------------------------------------------------------------------ */
/*
 * A Form is an Item[] plus a count.  The renderer walks it from the current
 * scroll offset, drawing until the content area is full and reporting the
 * total height so the caller knows whether a scroll bar is needed.
 */
static int form_line_height(nj_vm *vm, nj_ref item, const ui_frame *uf)
{
    int h;

    if (!item) {
        return 0;
    }
    h = item_measure(vm, item, uf, uf->content_w);
    if (h <= 0) {
        h = UI_ITEM_H;
    }
    return h > 0x7fffffff-UI_ROW_GAP ? 0x7fffffff : h+UI_ROW_GAP;
}

typedef struct { int total, top, bottom, focus; } form_metrics;

static form_metrics form_layout(nj_vm *vm, nj_ref form, ui_frame *uf, int reveal)
{
    form_metrics m = {0, 0, 0, 0};
    nj_ref items = rget(vm, form, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, form, NJ_C_FORM, "fmCount", D_INT);
    int maxscroll;
    if (items && n > (nj_s4)items->length) n = (nj_s4)items->length;
    if (!items || n <= 0) {
        uf->scroll = 0;
        fput(vm, form, NJ_C_FORM, "fmScroll", D_INT, 0);
        return m;
    }
    m.focus = fget(vm, form, NJ_C_FORM, "fmIndex", D_INT);
    if (m.focus < 0) m.focus = 0;
    if (m.focus >= n) m.focus = n-1;
    fput(vm, form, NJ_C_FORM, "fmIndex", D_INT, m.focus);
    for (nj_s4 i = 0; i < n; ++i) {
        int h = form_line_height(vm, nj_array_get_ref(items, (nj_u4)i), uf);
        int end = (nj_s8)m.total+h > 0x7fffffff ? 0x7fffffff : m.total+h;
        if (i == m.focus) { m.top = m.total; m.bottom = end; }
        m.total = end;
    }
    maxscroll = m.total > uf->content_h ? m.total-uf->content_h : 0;
    uf->scroll = fget(vm, form, NJ_C_FORM, "fmScroll", D_INT);
    if (uf->scroll < 0) uf->scroll = 0;
    if (uf->scroll > maxscroll) uf->scroll = maxscroll;
    if (reveal && uf->content_h > 0) {
        if (m.bottom-m.top <= uf->content_h) {
            if (m.top < uf->scroll) uf->scroll = m.top;
            if (m.bottom > uf->scroll+uf->content_h) uf->scroll = m.bottom-uf->content_h;
        } else if (m.bottom <= uf->scroll || m.top >= uf->scroll+uf->content_h) {
            uf->scroll = m.top;
        }
        if (uf->scroll > maxscroll) uf->scroll = maxscroll;
    }
    fput(vm, form, NJ_C_FORM, "fmScroll", D_INT, uf->scroll);
    return m;
}

static void form_render(nj_vm *vm, nj_gfx *g, nj_ref form, ui_frame *uf,
                        int focus)
{
    nj_ref items = rget(vm, form, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, form, NJ_C_FORM, "fmCount", D_INT);
    nj_s4 i;
    form_metrics metrics = form_layout(vm, form, uf, 1);
    nj_s8 y = (nj_s8)uf->content_y-uf->scroll;
    int bottom = uf->content_y+uf->content_h;
    int total = metrics.total;
    int maxscroll = total > uf->content_h ? total-uf->content_h : 0;
    int oldx = g->clip_x, oldy = g->clip_y, oldw = g->clip_w, oldh = g->clip_h;
    if (!items || n <= 0) {
        nj_gfx_set_color(g, UI_DIM);
        {
            nj_ref empty = nj_string_new(vm, "(empty)");
            if (empty) {
                ui_text(vm, g, uf->small, empty, UI_PAD, y, g->surf->width);
            }
        }
        return;
    }
    nj_gfx_set_clip(g, 0, uf->content_y, g->surf->width, uf->content_h);
    for (i = 0; i < n && (nj_u4)i < items->length; i++) {
        nj_ref it = nj_array_get_ref(items, (nj_u4)i);
        int h = form_line_height(vm, it, uf);
        int sel = (focus && (int)i == metrics.focus);
        if (y + h < uf->content_y) {
            y += h;
            continue;
        }
        if (y >= bottom) {
            break;
        }
        if (sel) {
            ui_row_bg(g, 0, (int)y, g->surf->width, h - UI_ROW_GAP, 1);
        }
        (void)item_draw(vm, g, it, uf, UI_PAD, (int)y, g->surf->width - 2 * UI_PAD,
                        sel);
        y += h;
    }
    /* Scroll indicator: a 2px bar on the right when the content overflows. */
    if (maxscroll > 0) {
        int track = uf->content_h;
        int thumb = (int)((nj_s8)track*track/total);
        if (thumb < 2) thumb = track < 2 ? track : 2;
        int pos = (int)((nj_s8)uf->scroll*(track-thumb)/maxscroll);
        nj_gfx_set_color(g, UI_BORDER);
        nj_gfx_fill_rect(g, g->surf->width - 2, uf->content_y + pos, 2, thumb);
    }
    g->clip_x = oldx; g->clip_y = oldy; g->clip_w = oldw; g->clip_h = oldh;
}

/*
 * A List is a screen of its own (it is not a Form in MIDP 2.0), so it has its
 * own renderer: rows of strings with an optional image, the selected one
 * highlighted, and - in IMPLICIT mode - a "Select" soft key.
 */
static void list_render(nj_vm *vm, nj_gfx *g, nj_ref list, ui_frame *uf)
{
    nj_ref strs = rget(vm, list, NJ_C_LIST, "lsStrings", D_STRARR);
    nj_ref imgs = rget(vm, list, NJ_C_LIST, "lsImages", D_IMGARR);
    nj_s4 n = fget(vm, list, NJ_C_LIST, "lsCount", D_INT);
    nj_s4 sel = fget(vm, list, NJ_C_LIST, "lsIndex", D_INT);
    nj_s4 i;
    int y = uf->content_y;
    int bottom = uf->content_y + uf->content_h;
    int row = uf->row_h + UI_ROW_GAP;
    int maxrows = uf->content_h / (row > 0 ? row : 1);
    int maxscroll = (int)n - maxrows;

    if (maxscroll < 0) {
        maxscroll = 0;
    }
    uf->scroll = (int)sel - maxrows / 2;
    if (uf->scroll > maxscroll) { uf->scroll = maxscroll; }
    if (uf->scroll < 0) { uf->scroll = 0; }

    if (!strs || n <= 0) {
        nj_gfx_set_color(g, UI_DIM);
        {
            nj_ref empty = nj_string_new(vm, "(empty list)");
            if (empty) {
                ui_text(vm, g, uf->small, empty, UI_PAD, y, g->surf->width);
            }
        }
        return;
    }
    for (i = (nj_s4)uf->scroll; i < n; i++) {
        int sy = y + (int)(i - uf->scroll) * row;
        int is_sel = (i == sel);
        int tx = UI_PAD;
        nj_ref s;

        if (sy + row > bottom) {
            break;
        }
        if ((nj_u4)i >= strs->length) {
            break;
        }
        s = nj_array_get_ref(strs, (nj_u4)i);
        ui_row_bg(g, 0, sy, g->surf->width, row - UI_ROW_GAP, is_sel);
        if (imgs && (nj_u4)i < imgs->length) {
            nj_ref im = nj_array_get_ref(imgs, (nj_u4)i);
            nj_image view;
            if (im && nj_midp_image_view(vm, im, &view)) {
                nj_gfx_draw_image(g, &view, tx, sy + 1, 0, 0, view.width,
                                  view.height);
                tx += view.width + 2;
            }
        }
        ui_row_text(vm, g, uf->font, s, tx, sy + 1,
                    g->surf->width - tx - UI_PAD, is_sel);
    }
}

static void textbox_render(nj_vm *vm, nj_gfx *g, nj_ref tb, ui_frame *uf)
{
    nj_ref s = rget(vm, tb, NJ_C_TEXTBOX, "tbText", D_STR);
    int cx = UI_PAD;
    int cy = uf->content_y;

    if (s) {
        nj_gfx_set_color(g, UI_TEXT);
        ui_text(vm, g, uf->font, s, cx, cy + 1, g->surf->width - 2 * UI_PAD);
    }
    /* A caret makes it obvious the screen is editable. */
    {
        int w = s ? text_width(vm, uf->font, s) : 0;
        if (w > g->surf->width - 2 * UI_PAD) {
            w = g->surf->width - 2 * UI_PAD;
        }
        nj_gfx_set_color(g, UI_TEXT);
        nj_gfx_fill_rect(g, cx + w + 1, cy + 1, 1, uf->row_h);
    }
}

static void alert_render(nj_vm *vm, nj_gfx *g, nj_ref alert, ui_frame *uf)
{
    nj_ref s = rget(vm, alert, NJ_C_ALERT, F_AL_STRING, D_STR);
    nj_ref img = rget(vm, alert, NJ_C_ALERT, F_AL_IMAGE, D_IMAGE);
    nj_s4 type = 0;
    nj_ref tobj = rget(vm, alert, NJ_C_ALERT, F_AL_TYPE,
                       "Ljavax/microedition/lcdui/AlertType;");
    int y = uf->content_y;

    if (tobj) {
        type = fget(vm, tobj, NJ_C_ALERTTYPE, "atType", D_INT);
    }
    nj_gfx_set_color(g, UI_ALERT_BG);
    nj_gfx_fill_rect(g, 0, uf->content_y - uf->small_h, g->surf->width,
                     uf->content_h + uf->small_h);
    nj_gfx_set_color(g, UI_BORDER);
    nj_gfx_rect(g, 0, uf->content_y - uf->small_h, g->surf->width,
                uf->content_h + uf->small_h);
    /* The alert kind is part of the message the user sees. */
    {
        const char *kind = "INFO";
        switch ((int)type) {
        case 1: kind = "WARNING"; break;
        case 2: kind = "ERROR"; break;
        case 3: kind = "ALARM"; break;
        case 4: kind = "CONFIRMATION"; break;
        default: break;
        }
        nj_gfx_set_color(g, UI_DIM);
        {
            nj_ref ks = nj_string_new(vm, kind);
            if (ks) {
                ui_text(vm, g, uf->small, ks, UI_PAD, y, g->surf->width);
            }
        }
        y += uf->small_h + 1;
    }
    if (img) {
        nj_image view;
        if (nj_midp_image_view(vm, img, &view)) {
            nj_gfx_draw_image(g, &view, UI_PAD, y, 0, 0, view.width, view.height);
            y += view.height + 2;
        }
    }
    if (s) {
        nj_gfx_set_color(g, UI_TEXT);
        ui_text(vm, g, uf->font, s, UI_PAD, y, g->surf->width - 2 * UI_PAD);
    }
    /* The timeout is shown so a test (and a user) can see it counts down. */
    {
        nj_s4 t = fget(vm, alert, NJ_C_ALERT, F_AL_TIMEOUT, D_INT);
        nj_ref ts;
        char buf[32];
        int n = 0;
        buf[n++] = '-';
        buf[n++] = '>';
        buf[n++] = ' ';
        if (t < 0) {
            buf[n++] = 'i'; buf[n++] = 'n'; buf[n++] = 'f';
        } else {
            nj_s4 v = t;
            char tmp[16];
            int k = 0;
            if (v == 0) { tmp[k++] = '0'; }
            while (v > 0 && k < 15) { tmp[k++] = (char)('0' + (v % 10)); v /= 10; }
            while (k > 0) { buf[n++] = tmp[--k]; }
            buf[n++] = 'm'; buf[n++] = 's';
        }
        buf[n] = '\0';
        ts = nj_string_new(vm, buf);
        if (ts) {
            nj_gfx_set_color(g, UI_DIM);
            ui_text(vm, g, uf->small, ts, UI_PAD,
                    uf->content_y + uf->content_h - uf->small_h, g->surf->width);
        }
    }
}

/* ------------------------------------------------------------------ */
/* The frame                                                           */
/* ------------------------------------------------------------------ */
static void ui_setup(nj_vm *vm, nj_gfx *g, nj_ref displayable, ui_frame *uf)
{
    nj_ref ticker = rget(vm, displayable, NJ_C_DISPLAYABLE, F_D_TICKER,
                         D_TICKER);
    const nj_font *f = nj_midp_font_for(vm, NULL);
    int top = UI_BAR_H;
    int bottom = g->surf->height - UI_BAR_H;

    uf->scroll = 0;
    uf->content_w = g->surf->width > 2*UI_PAD ? g->surf->width-2*UI_PAD : 0;
    uf->font = NULL;
    uf->small = NULL;
    uf->row_h = f ? f->height + 2 : 12;
    uf->small_h = f ? (f->height > 4 ? f->height - 2 : f->height) : 9;
    if (ticker) {
        top += 13;
    }
    uf->content_y = top + 1;
    uf->content_h = bottom - top - 2;
    if (uf->content_h < 0) {
        uf->content_h = 0;
    }
    (void)displayable;
}

/* Render any non-Canvas Displayable into the current surface. */
static void displayable_render(nj_vm *vm, nj_gfx *g, nj_ref d)
{
    ui_frame uf;
    nj_ref title = rget(vm, d, NJ_C_DISPLAYABLE, F_D_TITLE, D_STR);
    nj_ref ticker = rget(vm, d, NJ_C_DISPLAYABLE, F_D_TICKER, D_TICKER);

    if (vm->port) {
        g->fill_rect = vm->port->gfx_fill_rect;
        g->fill_ud = vm->port->ud;
    }
    ui_setup(vm, g, d, &uf);
    nj_gfx_set_color(g, UI_BG);
    nj_gfx_fill_rect(g, 0, 0, g->surf->width, g->surf->height);

    if (isa(vm, d, NJ_C_ALERT)) {
        alert_render(vm, g, d, &uf);
    } else if (isa(vm, d, NJ_C_LIST)) {
        list_render(vm, g, d, &uf);
    } else if (isa(vm, d, NJ_C_TEXTBOX)) {
        textbox_render(vm, g, d, &uf);
    } else if (isa(vm, d, NJ_C_FORM)) {
        form_render(vm, g, d, &uf, 1);
    } else {
        nj_gfx_set_color(g, UI_DIM);
        {
            nj_ref msg = nj_string_new(vm, "(unsupported screen)");
            if (msg) {
                ui_text(vm, g, uf.small, msg, UI_PAD, uf.content_y,
                        g->surf->width);
            }
        }
    }
    if (ticker) {
        int phase = fget(vm, ticker, NJ_C_TICKER, "tkPhase", D_INT);
        ui_ticker(vm, g, ticker, g->surf->width, UI_BAR_H, &phase);
        fput(vm, ticker, NJ_C_TICKER, "tkPhase", D_INT, phase);
    }
    ui_title(vm, g, title, g->surf->width, 0);
    ui_softkeys(vm, g, d, g->surf->width, &uf);
}
