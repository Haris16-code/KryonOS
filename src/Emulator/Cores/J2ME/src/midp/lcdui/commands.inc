/* ================================================================== */
/* Command / Ticker                                                    */
/* ================================================================== */
/*
 * Command(String label, int commandType, int priority)
 *   args: [0] label, [1] commandType, [2] priority
 */
NJFN(cmd_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref label = NJ_ARG_REF(args, 0);

    if (!label) {
        return nj_throw(vm, "java/lang/NullPointerException", "label is null");
    }
    fput(vm, self, NJ_C_COMMAND, "cmdType", D_INT, NJ_ARG_INT(args, 1));
    rput(vm, self, NJ_C_COMMAND, "cmdLabel", D_STR, label);
    fput(vm, self, NJ_C_COMMAND, "cmdPriority", D_INT, NJ_ARG_INT(args, 2));
    fput(vm, self, NJ_C_COMMAND, "cmdLongLabel", D_INT, 0);
    rput(vm, self, NJ_C_COMMAND, "cmdLong", D_STR, NULL);
    fput(vm, self, NJ_C_COMMAND, "cmdMnemonic", D_INT, 0);
    return NJ_OK;
}

/*
 * Command(String longLabel, int commandType, int priority, int mnemonic)
 *   args: [0] longLabel, [1] commandType, [2] priority, [3] mnemonic
 * There is no separate short label in this overload, so getLabel() answers with
 * the long one, exactly as a device does.
 */
NJFN(cmd_init_long)
{
    nj_ref self = NJ_THIS(args);
    nj_ref longl = NJ_ARG_REF(args, 0);

    if (!longl) {
        return nj_throw(vm, "java/lang/NullPointerException", "label is null");
    }
    fput(vm, self, NJ_C_COMMAND, "cmdType", D_INT, NJ_ARG_INT(args, 1));
    rput(vm, self, NJ_C_COMMAND, "cmdLabel", D_STR, longl);
    fput(vm, self, NJ_C_COMMAND, "cmdPriority", D_INT, NJ_ARG_INT(args, 2));
    fput(vm, self, NJ_C_COMMAND, "cmdLongLabel", D_INT, 1);
    rput(vm, self, NJ_C_COMMAND, "cmdLong", D_STR, longl);
    fput(vm, self, NJ_C_COMMAND, "cmdMnemonic", D_INT, NJ_ARG_INT(args, 3));
    return NJ_OK;
}

/*
 * Command(String label, String longLabel, int commandType, int priority)
 *   args: [0] label, [1] longLabel, [2] commandType, [3] priority
 * Both labels are kept: getLabel() answers with the short one and
 * getLongLabel() with the long one.  A null longLabel means "no long form" and
 * leaves getLongLabel() falling back to the short label.
 */
NJFN(cmd_init_labels)
{
    nj_ref self = NJ_THIS(args);
    nj_ref label = NJ_ARG_REF(args, 0);
    nj_ref longl = NJ_ARG_REF(args, 1);

    if (!label) {
        return nj_throw(vm, "java/lang/NullPointerException", "label is null");
    }
    fput(vm, self, NJ_C_COMMAND, "cmdType", D_INT, NJ_ARG_INT(args, 2));
    rput(vm, self, NJ_C_COMMAND, "cmdLabel", D_STR, label);
    fput(vm, self, NJ_C_COMMAND, "cmdPriority", D_INT, NJ_ARG_INT(args, 3));
    fput(vm, self, NJ_C_COMMAND, "cmdLongLabel", D_INT, longl ? 1 : 0);
    rput(vm, self, NJ_C_COMMAND, "cmdLong", D_STR, longl);
    fput(vm, self, NJ_C_COMMAND, "cmdMnemonic", D_INT, 0);
    return NJ_OK;
}

NJFN(cmd_getCommandType)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_COMMAND, "cmdType", D_INT);
    return NJ_OK;
}

NJFN(cmd_getPriority)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_COMMAND, "cmdPriority", D_INT);
    return NJ_OK;
}

NJFN(cmd_getLabel)
{
    nj_ref l = rget(vm, NJ_THIS(args), NJ_C_COMMAND, "cmdLabel", D_STR);
    if (l && !fget(vm, NJ_THIS(args), NJ_C_COMMAND, "cmdLongLabel", D_INT)) {
        ret->r = l;
        return NJ_OK;
    }
    /* The UI passes the full label; a long-labelled command still answers with
     * its short form from getLabel(). */
    ret->r = l;
    return NJ_OK;
}

NJFN(cmd_getLongLabel)
{
    nj_ref self = NJ_THIS(args);
    nj_ref l = rget(vm, self, NJ_C_COMMAND, "cmdLong", D_STR);
    if (!l) {
        l = rget(vm, self, NJ_C_COMMAND, "cmdLabel", D_STR);
    }
    ret->r = l;
    return NJ_OK;
}

/*
 * compareTo(Command) - not in MIDP, but games sort their own command lists and
 * expect the same ordering the device uses: by type, then priority, then
 * insertion order.
 */
NJFN(cmd_compareTo)
{
    nj_ref self = NJ_THIS(args);
    nj_ref other = NJ_ARG_REF(args, 0);
    nj_s4 t1, t2, p1, p2;

    if (!other) {
        return nj_throw(vm, "java/lang/NullPointerException", "command is null");
    }
    t1 = fget(vm, self, NJ_C_COMMAND, "cmdType", D_INT);
    t2 = fget(vm, other, NJ_C_COMMAND, "cmdType", D_INT);
    p1 = fget(vm, self, NJ_C_COMMAND, "cmdPriority", D_INT);
    p2 = fget(vm, other, NJ_C_COMMAND, "cmdPriority", D_INT);
    if (p1 != p2) {
        ret->i = (p1 < p2) ? -1 : 1;
        return NJ_OK;
    }
    if (t1 != t2) {
        ret->i = (t1 < t2) ? -1 : 1;
        return NJ_OK;
    }
    ret->i = 0;
    return NJ_OK;
}

NJFN(ticker_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    rput(vm, self, NJ_C_TICKER, "tkString", D_STR, s);
    fput(vm, self, NJ_C_TICKER, "tkPhase", D_INT, 0);
    return NJ_OK;
}

NJFN(ticker_getString)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_TICKER, "tkString", D_STR);
    return NJ_OK;
}

NJFN(ticker_setString)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    rput(vm, self, NJ_C_TICKER, "tkString", D_STR, s);
    return NJ_OK;
}

/* ================================================================== */
/* Command dispatch                                                    */
/* ================================================================== */
/*
 * Commands live in a java.util.Vector (dCommands) exactly as nj_midp.h fixes
 * it.  The helpers below build a plain Object[] snapshot for the duration of a
 * dispatch so that dispatching cannot be disturbed by a listener that adds or
 * removes commands - the classic "modify while iterating" bug in a UI toolkit.
 */
static nj_ref cmd_vector(nj_vm *vm, nj_ref displayable)
{
    return rget(vm, displayable, NJ_C_DISPLAYABLE, F_D_COMMANDS, D_VECTOR);
}

static int cmd_count(nj_vm *vm, nj_ref displayable)
{
    nj_ref v = cmd_vector(vm, displayable);
    nj_s4 n;

    if (!v) {
        return 0;
    }
    n = nj_call_int(vm, v, "java/util/Vector", "size", "()I", NULL);
    if (vm->exception) {
        nj_clear_exception(vm);
        return 0;
    }
    return (int)n;
}

static nj_ref cmd_at(nj_vm *vm, nj_ref displayable, int index)
{
    nj_ref v = cmd_vector(vm, displayable);
    nj_value a[1];

    if (!v) {
        return NULL;
    }
    a[0].i = index;
    return nj_call_ref(vm, v, "java/util/Vector", "elementAt",
                       "(I)Ljava/lang/Object;", a);
}

/* Snapshot of the commands, or NULL when there are none. */
static nj_ref cmd_snapshot(nj_vm *vm, nj_ref displayable, int *out_count)
{
    int n = cmd_count(vm, displayable);
    int i;
    nj_ref arr;

    if (out_count) {
        *out_count = 0;
    }
    if (n <= 0) {
        return NULL;
    }
    if (n > 64) {
        n = 64;
    }
    arr = nj_object_array_new(vm, "java/lang/Object", (nj_u4)n);
    if (!arr) {
        return NULL;
    }
    for (i = 0; i < n; i++) {
        nj_ref c = cmd_at(vm, displayable, i);
        if (!c) {
            continue;
        }
        nj_array_set_ref(arr, (nj_u4)i, c);
    }
    if (out_count) {
        *out_count = n;
    }
    return arr;
}

/* Legacy Canvas command ordering: highest priority first. */
static nj_ref cmd_default(nj_vm *vm, nj_ref displayable, int *out_index)
{
    nj_ref arr;
    int n = 0, i;
    int best = -1;
    nj_s4 best_pri = 0;
    nj_s4 best_type = 0;

    if (out_index) {
        *out_index = -1;
    }
    if (!displayable) {
        return NULL;
    }
    arr = cmd_snapshot(vm, displayable, &n);
    if (!arr) {
        return NULL;
    }
    for (i = 0; i < n; i++) {
        nj_ref c = nj_array_get_ref(arr, (nj_u4)i);
        nj_s4 pri, type;
        if (!c) {
            continue;
        }
        pri = fget(vm, c, NJ_C_COMMAND, "cmdPriority", D_INT);
        type = fget(vm, c, NJ_C_COMMAND, "cmdType", D_INT);
        if (best < 0 || pri < best_pri ||
            (pri == best_pri && type < best_type)) {
            best = i;
            best_pri = pri;
            best_type = type;
        }
    }
    if (best < 0) {
        return NULL;
    }
    if (out_index) {
        *out_index = best;
    }
    return nj_array_get_ref(arr, (nj_u4)best);
}

/* Built-in screens reserve the right soft key for a dismiss command. Keep
 * priority ordering within each group, so an equal-priority CANCEL cannot
 * hide OK (as in the registration editor used by Xiayi OL). Rendering and
 * dispatch use this same assignment; Canvas key conventions remain separate. */
static void screen_commands(nj_vm *vm, nj_ref displayable,
                            nj_ref *left, nj_ref *right)
{
    int n = 0, i;
    nj_ref arr = cmd_snapshot(vm, displayable, &n);
    nj_ref best[2] = {NULL, NULL};
    nj_s4 priority[2] = {0, 0}, type[2] = {0, 0};

    *left = *right = NULL;
    if (!arr) {
        return;
    }
    for (i = 0; i < n; i++) {
        nj_ref c = nj_array_get_ref(arr, (nj_u4)i);
        nj_s4 p, t;
        int dismiss;
        if (!c) { continue; }
        p = fget(vm, c, NJ_C_COMMAND, "cmdPriority", D_INT);
        t = fget(vm, c, NJ_C_COMMAND, "cmdType", D_INT);
        dismiss = (t == 2 || t == 3 || t == 6 || t == 7);
        if (!best[dismiss] || p < priority[dismiss] ||
            (p == priority[dismiss] && t < type[dismiss])) {
            best[dismiss] = c;
            priority[dismiss] = p;
            type[dismiss] = t;
        }
    }
    *left = best[0] ? best[0] : best[1];
    *right = best[0] ? best[1] : NULL;
    if (*right) {
        return;
    }
    /* With no opposite group, expose the next command on the right. A lone
     * command remains reachable from either key. */
    for (i = 0; i < n; i++) {
        nj_ref c = nj_array_get_ref(arr, (nj_u4)i);
        nj_s4 p, t;
        if (!c || c == *left) { continue; }
        p = fget(vm, c, NJ_C_COMMAND, "cmdPriority", D_INT);
        t = fget(vm, c, NJ_C_COMMAND, "cmdType", D_INT);
        if (!*right || p < priority[0] ||
            (p == priority[0] && t < type[0])) {
            *right = c;
            priority[0] = p;
            type[0] = t;
        }
    }
    if (!*right) { *right = *left; }
}

/* Deliver commandAction(Command, Displayable) to the listener. */
static int command_dispatch(nj_vm *vm, nj_ref displayable, nj_ref command)
{
    nj_ref listener;
    nj_value a[2];

    if (!displayable || !command) {
        return 0;
    }
    listener = rget(vm, displayable, NJ_C_DISPLAYABLE, F_D_LISTENER, D_CL);
    if (!listener) {
        return 0;
    }
    a[0].r = command;
    a[1].r = displayable;
    (void)nj_call(vm, listener, NJ_C_COMMANDLISTENER, "commandAction",
                  "(L" NJ_C_COMMAND ";L" NJ_C_DISPLAYABLE ";)V", a, NULL);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Alert auto-dismiss timer                                            */
/* ------------------------------------------------------------------ */

/*
 * The reference keeps an Alert timeout in a Thread that sleeps for the timeout
 * and then calls doLeftCommand() on the event thread (Alert.java).  There is no
 * thread here: the absolute deadline lives in the Alert ("alDeadline", a
 * modular u32 millisecond stamp, 0 = no timer) and every frame boundary
 * compares it.  Same one-shot timer, same rules:
 *
 *   - setTimeout() itself starts the timer - NOT showing the Alert.  The
 *     reference thread may wake while the Alert is not shown and does nothing
 *     then (`if (isShown())`), so a deadline that has already passed when the
 *     Alert is finally shown is consumed without dismissing it.
 *   - A game CommandListener owns what happens when the timer fires; without
 *     one the built-in listener restores the screen the Alert was shown over
 *     (Mobile.getDisplay().setCurrent(nextScreen)).
 *   - An Alert with two or more game Commands is "forced modal": setTimeout()
 *     neither stores the timeout nor starts a timer.
 */
#define AL_F_DEADLINE "alDeadline"

static nj_s4 alert_now(nj_vm *vm)
{
    return (nj_s4)(nj_u4)nj_now_ms(vm);
}

/* True when the deadline has been reached (modular millisecond compare). */
static int alert_deadline_reached(nj_vm *vm, nj_s4 deadline)
{
    return deadline != 0 &&
           (nj_s4)((nj_u4)alert_now(vm) - (nj_u4)deadline) >= 0;
}

/* Arm the timer, or clear it when timeout is FOREVER (negative). */
static void alert_timer_arm(nj_vm *vm, nj_ref alert, nj_s4 timeout)
{
    nj_s4 at = 0;

    if (timeout > 0) {
        at = (nj_s4)((nj_u4)alert_now(vm) + (nj_u4)timeout);
    }
    fput(vm, alert, NJ_C_ALERT, AL_F_DEADLINE, D_INT, at);
}

/* Drop a deadline that expired while the Alert was not shown. */
static void alert_timer_consume_stale(nj_vm *vm, nj_ref alert)
{
    nj_s4 deadline = fget(vm, alert, NJ_C_ALERT, AL_F_DEADLINE, D_INT);

    if (alert_deadline_reached(vm, deadline)) {
        fput(vm, alert, NJ_C_ALERT, AL_F_DEADLINE, D_INT, 0);
    }
}

/* Fire the timeout of the Alert that is on screen, if it is due. */
static void alert_frame_check(nj_vm *vm)
{
    nj_ref alert;
    nj_ref next;
    nj_ref disp;
    nj_s4 deadline;

    if (!vm || vm->exception) {
        return;
    }
    alert = nj_midp_current(vm);
    if (!alert || !isa(vm, alert, NJ_C_ALERT)) {
        return;
    }
    deadline = fget(vm, alert, NJ_C_ALERT, AL_F_DEADLINE, D_INT);
    if (!alert_deadline_reached(vm, deadline)) {
        return;
    }
    /* One-shot: clear before running the listener, so an exception or a
     * setCurrent() inside the callback cannot fire it twice. */
    fput(vm, alert, NJ_C_ALERT, AL_F_DEADLINE, D_INT, 0);

    if (rget(vm, alert, NJ_C_DISPLAYABLE, F_D_LISTENER, D_CL)) {
        nj_ref left = NULL;
        nj_ref right = NULL;

        /* The reference calls doLeftCommand(); with fewer than three game
         * commands that activates the left command. */
        screen_commands(vm, alert, &left, &right);
        if (left) {
            (void)command_dispatch(vm, alert, left);
        }
        return;
    }
    /* No game listener: the built-in listener restores the previous screen. */
    next = NULL;
    disp = nj_midp_display(vm);
    if (disp) {
        next = rget(vm, disp, NJ_C_DISPLAY, F_DISP_ALERT, D_DISPLAY);
    }
    if (next && next != alert) {
        (void)nj_midp_set_current(vm, next);
    } else {
        nj_midp_repaint(vm);
    }
}

/* Activate the default command, if there is one. */
/*
 * Activate a Canvas's command from a soft key.
 *
 * A Canvas may carry Commands and a CommandListener - it is legal MIDP, and
 * the second third-party game in the corpus does exactly that for its start
 * screen.  Delivering the soft keys to keyPressed() instead leaves the game's
 * own menu unreachable by ANY key, which is what happened: the title screen
 * drew and nothing could get past it.
 *
 * SOFT_LEFT takes the default command.  SOFT_RIGHT takes the SECOND one when
 * there is one, because that is the convention a device with two soft keys
 * uses; when there is only one command, either soft key activates it, because
 * a lone command that no key can reach is strictly worse than one reachable
 * from two.
 */
static int canvas_command_activate(nj_vm *vm, nj_ref d, int key)
{
    int n = 0;
    nj_ref arr = cmd_snapshot(vm, d, &n);
    nj_ref c = NULL;

    if (!arr || n <= 0) {
        return 0;
    }
    if (key == NJ_KEY_SOFT_RIGHT && n > 1) {
        int def = -1;
        (void)cmd_default(vm, d, &def);
        /* The first command that is not the default one. */
        {
            int i;
            for (i = 0; i < n; i++) {
                if (i != def) {
                    c = nj_array_get_ref(arr, (nj_u4)i);
                    break;
                }
            }
        }
    }
    if (!c) {
        c = cmd_default(vm, d, NULL);
    }
    if (!c) {
        return 0;
    }
    return command_dispatch(vm, d, c);
}

static int screen_command_activate(nj_vm *vm, nj_ref displayable, int right_key)
{
    nj_ref left, right;
    screen_commands(vm, displayable, &left, &right);
    return command_dispatch(vm, displayable, right_key ? right : left);
}

/* Deliver itemCommandAction(Command, Item). */
static int item_command_dispatch(nj_vm *vm, nj_ref item, nj_ref command)
{
    nj_ref listener;
    nj_value a[2];

    if (!item || !command) {
        return 0;
    }
    listener = rget(vm, item, NJ_C_ITEM, "itCmdListener", D_ICL);
    if (!listener) {
        return 0;
    }
    a[0].r = command;
    a[1].r = item;
    (void)nj_call(vm, listener, NJ_C_ITEMCOMMANDLISTENER, "commandAction",
                  "(L" NJ_C_COMMAND ";L" NJ_C_ITEM ";)V", a, NULL);
    return 1;
}

/* Notify the ItemStateListener of the enclosing screen, if any. */
static void item_state_changed(nj_vm *vm, nj_ref item)
{
    nj_ref screen;
    nj_ref listener;
    nj_value a[1];

    if (!item) {
        return;
    }
    screen = rget(vm, item, NJ_C_ITEM, "itOwner", D_FORM);
    if (!screen) {
        screen = rget(vm, item, NJ_C_ITEM, "itOwner", NJ_C_DISPLAYABLE);
    }
    if (!screen) {
        return;
    }
    listener = rget(vm, screen, NJ_C_FORM, "fmItemListener", D_ISL);
    if (!listener) {
        return;
    }
    a[0].r = item;
    (void)nj_call(vm, listener, NJ_C_ITEMSTATELISTENER, "itemStateChanged",
                  "(L" NJ_C_ITEM ";)V", a, NULL);
}
