/*
 * Copyright (c) 2026 Mihnea Gîrbăcică (Mihnea8848)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * dmhook.dll: loaded into DesktopMate.exe by dmstart.exe as the game starts
 * (ghost.exe loads it too, which does nothing when it is already loaded).
 * Adds a "Linux" section to the game's settings page and saves it to
 * game.conf for launch.sh, a per-character brightness slider to the
 * character settings, and custom characters (VRM models) to the character
 * menu. It also covers two Wine
 * differences the game runs into since version 1.17 (patch_user32), and keeps
 * the game from refusing to launch over its own build check (guard_launch).
 *
 * The game renames its il2cpp API exports and crashes callers outside
 * GameAssembly.dll and UnityPlayer.dll. il2cpp-map.txt (scripts/il2cpp-map.py)
 * gives the real names, and the caller check is widened to accept us. The game's
 * own classes are renamed too, with every version. So Unity classes and the UI
 * element names from the game's layout files are used, and the few classes of
 * the game that are needed are found by what they look like (game_find).
 *
 * Debugging: write an element name (and optionally a depth) to
 * /dev/shm/ghost-bridge/dmhook.dump and the subtree is written to dmhook.log;
 * "*" dumps every UI document, "@Namespace.Class" writes a class's fields and
 * methods, "#Class" those of every class with that bare name, "?text" lists the
 * classes whose name contains text, "$text" the fields and methods whose types
 * do, and "!file.vrm" clicks that model in the character menu.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RUN_DIR   "Z:\\dev\\shm\\ghost-bridge\\"
#define MAP_PATH  RUN_DIR "il2cpp-map.txt"
#define LOG_PATH  RUN_DIR "dmhook.log"
#define DUMP_PATH RUN_DIR "dmhook.dump"
#define CONF_DIR  RUN_DIR "config-dir"
#define TICK_MS   500
#define WM_DMHOOK (WM_APP + 0x444d)
#define DRAG_POLL 10  /* ms between mouse button checks */

static FILE *g_log;
static HMODULE g_ga;

static void logf_(const char *fmt, ...)
{
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(g_log, "%lu ", (unsigned long)GetTickCount());
    vfprintf(g_log, fmt, ap);
    fputc('\n', g_log);
    fflush(g_log);
    va_end(ap);
}

/* renamed export -> il2cpp name */

static struct { char renamed[64], real[64]; } g_map[300];
static int g_nmap;

static int load_map(void)
{
    FILE *f = fopen(MAP_PATH, "r");
    if (!f) return 0;
    while (g_nmap < 300 && fscanf(f, "%63s %63s", g_map[g_nmap].renamed, g_map[g_nmap].real) == 2) g_nmap++;
    fclose(f);
    return g_nmap;
}

static void *api(const char *real)
{
    for (int i = 0; i < g_nmap; ++i)
        if (!strcmp(g_map[i].real, real)) return (void *)GetProcAddress(g_ga, g_map[i].renamed);
    return NULL;
}

/* target of a rip-relative operand: displacement at p+off, instruction length len */
static uint8_t *rip_target(uint8_t *p, int off, int len)
{
    return p + len + *(int32_t *)(p + off);
}

/* A protected export starts with InitOnceBeginInitialize(&once, ...), which
 * fills the GameAssembly and UnityPlayer address ranges, then compares its
 * return address against them with cmp rax,[rip+x]. Mark the init done and
 * make the GameAssembly range cover everything. */
static int widen_caller_check(uint8_t *fn)
{
    void *begin = (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "InitOnceBeginInitialize");
    uint64_t *once = NULL, *ranges[4];
    int nr = 0;
    for (uint8_t *p = fn; p < fn + 0x400 && nr < 4; ++p) {
        /* lea r64,[rip+x] followed by call [rip+iat] with *iat == InitOnceBeginInitialize */
        if (!once && (p[0] == 0x48 || p[0] == 0x4c) && p[1] == 0x8d && (p[2] & 0xc7) == 0x05) {
            for (uint8_t *q = p + 7; q < p + 24; ++q)
                if (q[0] == 0xff && q[1] == 0x15 && *(void **)rip_target(q, 2, 6) == begin) {
                    once = (uint64_t *)rip_target(p, 3, 7);
                    break;
                }
        }
        /* cmp rax,[rip+x] */
        if (once && p[0] == 0x48 && p[1] == 0x3b && p[2] == 0x05)
            ranges[nr++] = (uint64_t *)rip_target(p, 3, 7);
    }
    if (!once || nr < 4) {
        logf_("caller check not found (%d compares)", nr);
        return 0;
    }
    if ((*once & 3) != 2) *once = 2;
    *ranges[0] = 0;
    *ranges[1] = UINT64_MAX;
    return 1;
}

/* il2cpp API */

static void *(*il_domain_get)(void);
static void **(*il_domain_get_assemblies)(void *, size_t *);
static void *(*il_assembly_get_image)(void *);
static void *(*il_class_from_name)(void *, const char *, const char *);
static void *(*il_class_get_method_from_name)(void *, const char *, int);
static const char *(*il_class_get_name)(void *);
static void *(*il_class_get_type)(void *);
static void *(*il_type_get_object)(void *);
static void *(*il_object_get_class)(void *);
static void *(*il_object_unbox)(void *);
static void *(*il_object_new)(void *);
static void *(*il_runtime_invoke)(void *, void *, void **, void **);
static void *(*il_string_new)(const char *);
static uint16_t *(*il_string_chars)(void *);
static int32_t (*il_string_length)(void *);
static void *(*il_class_get_field_from_name)(void *, const char *);
static void (*il_field_get_value)(void *, void *, void *);
static uint32_t (*il_gchandle_new)(void *, int);
static void (*il_gchandle_free)(uint32_t);
static void *(*il_class_get_methods)(void *, void **);
static const char *(*il_method_get_name)(void *);
static uint32_t (*il_method_get_param_count)(void *);
static void *(*il_method_get_param)(void *, uint32_t);
static char *(*il_type_get_name)(void *);
static void *(*il_class_get_parent)(void *);
static void (*il_field_set_value)(void *, void *, void *);

/* introspection, for the dmhook.dump "@" and "?" requests */
static void *(*il_class_get_fields)(void *, void **);
static const char *(*il_field_get_name)(void *);
static void *(*il_field_get_type)(void *);
static void *(*il_method_get_return_type)(void *);
static const char *(*il_class_get_namespace)(void *);
static size_t (*il_image_get_class_count)(void *);
static void *(*il_image_get_class)(void *, size_t);
static uint32_t (*il_field_get_offset)(void *);
static void (*il_field_static_get_value)(void *, void *);
static uint32_t (*il_field_get_flags)(void *);

static int resolve_api(void)
{
#define R(f) if (!(il_##f = api("il2cpp_" #f))) { logf_("missing il2cpp_" #f); return 0; }
    R(domain_get) R(domain_get_assemblies) R(assembly_get_image) R(class_from_name)
    R(class_get_method_from_name) R(class_get_name) R(class_get_type) R(type_get_object)
    R(object_get_class) R(object_unbox) R(object_new) R(runtime_invoke) R(string_new)
    R(string_chars) R(string_length) R(class_get_field_from_name) R(field_get_value)
    R(gchandle_new) R(gchandle_free) R(class_get_methods) R(method_get_name) R(method_get_param_count)
    R(method_get_param) R(type_get_name) R(class_get_parent) R(field_set_value)
    R(class_get_fields) R(field_get_name) R(field_get_type) R(method_get_return_type)
    R(class_get_namespace) R(image_get_class_count) R(image_get_class) R(field_get_offset)
    R(field_static_get_value) R(field_get_flags)
#undef R
    return 1;
}

static void *find_class(const char *ns, const char *name)
{
    size_t n = 0;
    void **asms = il_domain_get_assemblies(il_domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        void *k = il_class_from_name(il_assembly_get_image(asms[i]), ns, name);
        if (k) return k;
    }
    logf_("class %s.%s not found", ns, name);
    return NULL;
}

/* method of klass or a base class */
static void *method(void *klass, const char *name, int argc)
{
    void *m = klass ? il_class_get_method_from_name(klass, name, argc) : NULL;
    if (!m) logf_("method %s/%d not found", name, argc);
    return m;
}

static void *invoke(void *m, void *obj, void **args)
{
    void *exc = NULL;
    if (!m) return NULL;
    void *r = il_runtime_invoke(m, obj, args, &exc);
    if (exc) {
        logf_("managed exception");
        return NULL;
    }
    return r;
}

static int unbox_int(void *boxed)
{
    return boxed ? *(int32_t *)il_object_unbox(boxed) : -1;
}

static void to_ascii(void *str, char *out, int size)
{
    int n = str ? il_string_length(str) : 0, o = 0;
    uint16_t *c = str ? il_string_chars(str) : NULL;
    for (int i = 0; i < n && o < size - 1; ++i) out[o++] = c[i] < 128 ? (char)c[i] : '?';
    out[o] = 0;
}

/* reference-type field of obj, looked up on its class and base classes */
static void *field_obj(void *obj, const char *name)
{
    void *f = il_class_get_field_from_name(il_object_get_class(obj), name), *v = NULL;
    if (f) il_field_get_value(obj, f, &v);
    return v;
}

/* UI Toolkit */

static struct {
    void *element, *document, *label, *toggle, *slider, *application, *prefs, *light, *object;
    void *find_objects, *root, *child_count, *element_at, *get_name, *set_name;
    void *add, *add_class, *get_parent, *get_style;
} ui;

static int resolve_ui(void)
{
    void *object = find_class("UnityEngine", "Object");
    ui.document = find_class("UnityEngine.UIElements", "UIDocument");
    ui.element = find_class("UnityEngine.UIElements", "VisualElement");
    ui.label = find_class("UnityEngine.UIElements", "Label");
    ui.toggle = find_class("UnityEngine.UIElements", "Toggle");
    ui.slider = find_class("UnityEngine.UIElements", "Slider");
    ui.application = find_class("UnityEngine", "Application");
    ui.prefs = find_class("UnityEngine", "PlayerPrefs");
    ui.light = find_class("UnityEngine", "Light");
    ui.object = object;
    if (!object || !ui.document || !ui.element || !ui.label || !ui.toggle || !ui.slider || !ui.application ||
        !ui.prefs || !ui.light) return 0;
    ui.find_objects = method(object, "FindObjectsByType", 2);
    ui.root = method(ui.document, "get_rootVisualElement", 0);
    ui.child_count = method(ui.element, "get_childCount", 0);
    ui.element_at = method(ui.element, "ElementAt", 1);
    ui.get_name = method(ui.element, "get_name", 0);
    ui.set_name = method(ui.element, "set_name", 1);
    ui.add = method(ui.element, "Add", 1);
    ui.add_class = method(ui.element, "AddToClassList", 1);
    ui.get_parent = method(ui.element, "get_parent", 0);
    ui.get_style = method(ui.element, "get_style", 0);
    return ui.find_objects && ui.root && ui.child_count && ui.element_at && ui.get_name &&
           ui.set_name && ui.add && ui.add_class && ui.get_parent && ui.get_style;
}

static void *element_at(void *e, int i)
{
    void *args[] = { &i };
    return invoke(ui.element_at, e, args);
}

static void *find_element(void *e, const char *name, int depth)
{
    char n[128];
    to_ascii(invoke(ui.get_name, e, NULL), n, sizeof n);
    if (!strcmp(n, name)) return e;
    if (depth > 40) return NULL;
    for (int i = 0, c = unbox_int(invoke(ui.child_count, e, NULL)); i < c; ++i) {
        void *f = find_element(element_at(e, i), name, depth + 1);
        if (f) return f;
    }
    return NULL;
}

static void *find_in_documents(const char *name)
{
    int none = 0;
    void *args[] = { il_type_get_object(il_class_get_type(ui.document)), &none };
    void *docs = invoke(ui.find_objects, NULL, args);
    /* Il2CppArray: object header, bounds, length at 0x18, elements from 0x20 */
    uintptr_t len = docs ? *(uintptr_t *)((char *)docs + 0x18) : 0;
    for (uintptr_t i = 0; i < len; ++i) {
        void *root = invoke(ui.root, ((void **)((char *)docs + 0x20))[i], NULL);
        void *e = root ? find_element(root, name, 0) : NULL;
        if (e) return e;
    }
    return NULL;
}

static int g_dump_depth = 12;
static void dump(void *e, int depth)
{
    char name[128], cls[512] = "", text[160] = "";
    void *k = il_object_get_class(e), *list = field_obj(e, "m_ClassList");
    to_ascii(invoke(ui.get_name, e, NULL), name, sizeof name);
    if (list) {
        void *lk = il_object_get_class(list);
        int n = unbox_int(invoke(method(lk, "get_Count", 0), list, NULL)), o = 0;
        for (int i = 0; i < n && o < (int)sizeof cls - 2; ++i) {
            void *args[] = { &i };
            char c[96];
            to_ascii(invoke(method(lk, "get_Item", 1), list, args), c, sizeof c);
            o += snprintf(cls + o, sizeof cls - o, "%s%s", o ? " " : "", c);
        }
    }
    if (il_class_get_field_from_name(k, "m_Text")) to_ascii(field_obj(e, "m_Text"), text, sizeof text);
    logf_("%*s%s [%s] .%s \"%s\"", depth * 2, "", name, il_class_get_name(k), cls, text);
    if (depth < g_dump_depth)
        for (int i = 0, c = unbox_int(invoke(ui.child_count, e, NULL)); i < c; ++i) dump(element_at(e, i), depth + 1);
}

/* Class introspection, for keeping up with the game's renamed classes.
   "@Namespace.Class" in dmhook.dump writes its methods (with the native
   address of each) and fields to the log; "?text" lists every class whose
   name or namespace contains text. */
static void dump_class(void *k)
{
    if (!k) {
        logf_("dump: class not found");
        return;
    }
    il_class_get_method_from_name(k, ".cctor", 0); /* makes il2cpp initialise the class */
    void *parent = il_class_get_parent(k);
    logf_("class %s.%s : %s", il_class_get_namespace(k), il_class_get_name(k),
          parent ? il_class_get_name(parent) : "-");
    void *iter = NULL, *f, *inst = NULL;
    void *kt = il_class_get_type(k);
    char *full = kt ? il_type_get_name(kt) : NULL;
    if (!full) full = "";
    while ((f = il_class_get_fields(k, &iter))) {
        void *t = il_field_get_type(f);
        char *tn = t ? il_type_get_name(t) : NULL;
        int stat = (il_field_get_flags(f) & 0x10) != 0;
        char val[256] = "";
        if (stat && tn && !strcmp(tn, "System.String")) {
            void *sv = NULL;
            il_field_static_get_value(f, &sv);
            to_ascii(sv, val, sizeof val);
        }
        /* only a field of the class's own type: a constant read into inst
           would be taken for an object */
        if (stat && !inst && !(il_field_get_flags(f) & 0x40) && tn && !strcmp(tn, full)) il_field_static_get_value(f, &inst);
        logf_("  field %s%s %s @0x%x %s", stat ? "static " : "", tn ? tn : "?",
              il_field_get_name(f), (unsigned)il_field_get_offset(f), val);
    }
    /* string fields of the first static instance, if the class keeps one */
    if (inst) {
        void *ik = il_object_get_class(inst);
        if (ik == k) {
            iter = NULL;
            while ((f = il_class_get_fields(k, &iter))) {
                void *t = il_field_get_type(f);
                char *tn = t ? il_type_get_name(t) : NULL;
                if (!tn || strcmp(tn, "System.String") || (il_field_get_flags(f) & 0x10)) continue;
                void *sv = NULL;
                char val[256];
                il_field_get_value(inst, f, &sv);
                to_ascii(sv, val, sizeof val);
                logf_("  instance %s = \"%s\"", il_field_get_name(f), val);
            }
        }
    }
    iter = NULL;
    void *m;
    while ((m = il_class_get_methods(k, &iter))) {
        char sig[768];
        void *rt = il_method_get_return_type(m);
        char *rn = rt ? il_type_get_name(rt) : NULL;
        int o = snprintf(sig, sizeof sig, "  method %p %s %s(", *(void **)m, rn ? rn : "?",
                         il_method_get_name(m));
        uint32_t n = il_method_get_param_count(m);
        for (uint32_t i = 0; i < n && o < (int)sizeof sig - 2; ++i) {
            void *pt = il_method_get_param(m, i);
            char *pn = pt ? il_type_get_name(pt) : NULL;
            o += snprintf(sig + o, sizeof sig - o, "%s%s", i ? ", " : "", pn ? pn : "?");
        }
        snprintf(sig + o, sizeof sig - o, ")");
        logf_("%s", sig);
    }
}

static void list_classes(const char *text)
{
    size_t na = 0;
    void **asms = il_domain_get_assemblies(il_domain_get(), &na);
    for (size_t i = 0; i < na; ++i) {
        void *img = il_assembly_get_image(asms[i]);
        size_t n = il_image_get_class_count(img);
        for (size_t j = 0; j < n; ++j) {
            void *k = il_image_get_class(img, j);
            const char *ns = k ? il_class_get_namespace(k) : NULL, *nm = k ? il_class_get_name(k) : NULL;
            if (nm && ((ns && strstr(ns, text)) || strstr(nm, text)))
                logf_("  %s.%s", ns ? ns : "", nm);
        }
    }
}

/* "@Namespace.Class": the namespace is everything before the last dot */
static void dump_class_request(const char *full)
{
    char ns[192] = "", name[192];
    const char *dot = strrchr(full, '.');
    if (dot) {
        snprintf(ns, sizeof ns, "%.*s", (int)(dot - full), full);
        snprintf(name, sizeof name, "%s", dot + 1);
    } else {
        snprintf(name, sizeof name, "%s", full);
    }
    dump_class(find_class(ns, name));
}

/* "#Name": a class by its bare name, which also finds nested ones such as the
 * state machines of async methods ("#<LoadVrm>d__0") */
static void dump_named(const char *name)
{
    size_t na = 0;
    void **asms = il_domain_get_assemblies(il_domain_get(), &na);
    for (size_t i = 0; i < na; ++i) {
        void *img = il_assembly_get_image(asms[i]);
        size_t n = il_image_get_class_count(img);
        for (size_t j = 0; j < n; ++j) {
            void *k = il_image_get_class(img, j);
            const char *nm = k ? il_class_get_name(k) : NULL;
            if (nm && !strcmp(nm, name)) dump_class(k);
        }
    }
}

/* "$Text": every field and method with Text in one of its types */
static void list_uses(const char *text)
{
    size_t na = 0;
    void **asms = il_domain_get_assemblies(il_domain_get(), &na);
    for (size_t i = 0; i < na; ++i) {
        void *img = il_assembly_get_image(asms[i]);
        size_t n = il_image_get_class_count(img);
        for (size_t j = 0; j < n; ++j) {
            void *k = il_image_get_class(img, j), *iter = NULL, *x;
            if (!k) continue;
            const char *ns = il_class_get_namespace(k), *nm = il_class_get_name(k);
            while ((x = il_class_get_fields(k, &iter))) {
                void *type = il_field_get_type(x);
                char *tn = type ? il_type_get_name(type) : NULL;
                if (tn && strstr(tn, text))
                    logf_("  %s.%s field %s %s @0x%x", ns, nm, tn, il_field_get_name(x), (unsigned)il_field_get_offset(x));
            }
            iter = NULL;
            while ((x = il_class_get_methods(k, &iter))) {
                void *type = il_method_get_return_type(x);
                char *tn = type ? il_type_get_name(type) : NULL;
                int hit = tn && strstr(tn, text);
                char sig[768];
                int o = snprintf(sig, sizeof sig, "%.200s %s(", tn ? tn : "?", il_method_get_name(x));
                uint32_t np = il_method_get_param_count(x);
                for (uint32_t q = 0; q < np && o < (int)sizeof sig - 210; ++q) {
                    type = il_method_get_param(x, q);
                    tn = type ? il_type_get_name(type) : NULL;
                    hit |= tn && strstr(tn, text);
                    o += snprintf(sig + o, sizeof sig - o, "%s%.200s", q ? ", " : "", tn ? tn : "?");
                }
                if (hit) logf_("  %s.%s method %s)", ns, nm, sig);
            }
        }
    }
}

static void click_named(const char *file);

static void dump_request(void)
{
    char name[128];
    FILE *f = fopen(DUMP_PATH, "r");
    if (!f) return;
    /* "NAME [DEPTH]"; NAME * dumps every document */
    int ok = fscanf(f, "%127s", name) == 1;
    if (fscanf(f, "%d", &g_dump_depth) != 1) g_dump_depth = 12;
    fclose(f);
    DeleteFileA(DUMP_PATH);
    if (ok && name[0] == '@') {
        dump_class_request(name + 1);
        return;
    }
    if (ok && name[0] == '!') {
        click_named(name + 1);
        return;
    }
    if (ok && name[0] == '#') {
        dump_named(name + 1);
        return;
    }
    if (ok && name[0] == '$') {
        logf_("uses of %s", name + 1);
        list_uses(name + 1);
        return;
    }
    if (ok && name[0] == '?') {
        logf_("classes matching %s", name + 1);
        list_classes(name + 1);
        return;
    }
    if (ok && !strcmp(name, "*")) {
        int none = 0;
        void *args[] = { il_type_get_object(il_class_get_type(ui.document)), &none };
        void *docs = invoke(ui.find_objects, NULL, args);
        uintptr_t len = docs ? *(uintptr_t *)((char *)docs + 0x18) : 0;
        for (uintptr_t i = 0; i < len; ++i) {
            void *d = ((void **)((char *)docs + 0x20))[i];
            char dn[96];
            to_ascii(invoke(method(ui.object, "get_name", 0), d, NULL), dn, sizeof dn);
            logf_("document %s", dn);
            void *root = invoke(ui.root, d, NULL);
            if (root) dump(root, 1);
        }
        return;
    }
    void *e = ok ? find_in_documents(name) : NULL;
    if (e) dump(e, 0);
    else logf_("dump: %s not found", name);
}

static void *new_element(void *klass, const char *text, const char *classes, const char *name)
{
    void *e = il_object_new(klass);
    void *args[] = { text ? il_string_new(text) : NULL };
    invoke(method(klass, ".ctor", text ? 1 : 0), e, args);
    char buf[256];
    snprintf(buf, sizeof buf, "%s", classes ? classes : "");
    for (char *c = strtok(buf, " "); c; c = strtok(NULL, " ")) {
        void *a[] = { il_string_new(c) };
        invoke(ui.add_class, e, a);
    }
    if (name) {
        void *a[] = { il_string_new(name) };
        invoke(ui.set_name, e, a);
    }
    return e;
}

static void add_child(void *parent, void *child)
{
    void *a[] = { child };
    invoke(ui.add, parent, a);
}

/* inline style; IStyle is implemented explicitly, so try both names */
static void style_set(void *e, const char *prop, void *value)
{
    void *st = invoke(ui.get_style, e, NULL);
    if (!st) return;
    char name[128];
    snprintf(name, sizeof name, "set_%s", prop);
    void *m = il_class_get_method_from_name(il_object_get_class(st), name, 1);
    if (!m) {
        snprintf(name, sizeof name, "UnityEngine.UIElements.IStyle.set_%s", prop);
        m = method(il_object_get_class(st), name, 1);
    }
    void *a[] = { value };
    invoke(m, st, a);
}

/* StyleLength, StyleFloat and StyleColor, keyword Undefined */
static void style_px(void *e, const char *prop, float px)
{
    struct { float v; int32_t unit, keyword; } l = { px, 0, 0 };
    style_set(e, prop, &l);
}

static void style_float(void *e, const char *prop, float v)
{
    struct { float v; int32_t keyword; } f = { v, 0 };
    style_set(e, prop, &f);
}

static void style_color(void *e, const char *prop, float r, float g, float b, float a)
{
    struct { float r, g, b, a; int32_t keyword; } c = { r, g, b, a, 0 };
    style_set(e, prop, &c);
}

/* StyleEnum: DisplayStyle, Visibility, TextAnchor, FontStyle */
static void style_enum(void *e, const char *prop, int v)
{
    struct { int32_t v, keyword; } x = { v, 0 };
    style_set(e, prop, &x);
}

/* back to what the style sheet says */
static void style_unset(void *e, const char *prop)
{
    struct { int32_t v, keyword; } x = { 0, 1 };
    style_set(e, prop, &x);
}

static void label_style(void *label, float size, int bold, float alpha)
{
    style_color(label, "color", 1, 1, 1, alpha);
    style_px(label, "fontSize", size);
    style_enum(label, "unityFontStyleAndWeight", bold);
}

/* like the pictures the game has for headings */
static void add_title(void *parent, const char *text)
{
    void *l = new_element(ui.label, text, NULL, NULL);
    label_style(l, 17, 0, 1);
    style_color(l, "color", 0.76f, 0.76f, 0.76f, 1);
    style_px(l, "letterSpacing", 1);
    style_px(l, "marginTop", 8);
    style_px(l, "marginBottom", 6);
    add_child(parent, l);
}

static void add_note(void *parent, const char *text)
{
    void *l = new_element(ui.label, text, NULL, NULL);
    label_style(l, 10, 0, 0.75f);
    style_enum(l, "whiteSpace", 0);     /* Normal: wraps */
    style_enum(l, "unityTextAlign", 4); /* MiddleCenter */
    add_child(parent, l);
}

static void *add_toggle(void *parent, const char *name, const char *caption, int on)
{
    void *t = new_element(ui.toggle, NULL, "unity-base-field--no-label menu-checkbox", name);
    void *box = find_element(t, "unity-checkmark", 0);
    if (box) {
        /* the game's unchecked box is part of a picture with its caption */
        static const char *const corners[] = { "TopLeft", "TopRight", "BottomRight", "BottomLeft" };
        char n[64];
        style_color(box, "backgroundColor", 1, 1, 1, 1);
        for (int i = 0; i < 4; ++i) {
            snprintf(n, sizeof n, "border%sRadius", corners[i]);
            style_px(box, n, 3);
        }
        /* or a long caption squeezes it */
        style_px(invoke(ui.get_parent, box, NULL), "minWidth", 20);
        style_px(invoke(ui.get_parent, box, NULL), "maxWidth", 20);
    }
    void *label = new_element(ui.label, caption, NULL, NULL);
    label_style(label, 13, 0, 1);
    style_px(label, "marginLeft", 10);
    style_px(label, "height", 24);
    style_float(label, "flexShrink", 0);
    style_enum(label, "unityTextAlign", 3); /* MiddleLeft */
    style_enum(label, "whiteSpace", 1); /* NoWrap */
    style_px(t, "height", 27);
    style_px(t, "width", 176);
    style_enum(t, "flexDirection", 2);  /* Row */
    style_enum(t, "justifyContent", 0); /* FlexStart */
    style_enum(t, "alignItems", 2);     /* Center */
    add_child(t, label);
    uint8_t v = (uint8_t)on;
    void *a[] = { &v };
    invoke(method(ui.toggle, "SetValueWithoutNotify", 1), t, a);
    add_child(parent, t);
    il_gchandle_new(t, 0); /* we keep pointers to it between ticks */
    return t;
}

/* settings, as shell variables in game.conf */

enum { FPS30, BRIDGE, DIRECT, NSETTINGS };
static const char *const g_captions[NSETTINGS] = { "Battery saver (30 FPS)", "Sit on windows", "Smooth animation" };
static int g_conf[NSETTINGS] = { 0, 1, 1 }, g_saved[NSETTINGS];
static void *g_toggles[NSETTINGS], *g_section;

/* Wine hides HOME from Windows programs; launch.sh writes the folder here */
static void conf_path(char *out, int size)
{
    char dir[400] = "";
    FILE *f = fopen(CONF_DIR, "r");
    if (f) {
        if (!fgets(dir, sizeof dir, f)) dir[0] = 0;
        fclose(f);
    }
    dir[strcspn(dir, "\r\n")] = 0;
    snprintf(out, size, "Z:%s/game.conf", dir);
}

static void load_conf(void)
{
    char path[512], line[128];
    conf_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (!strncmp(line, "DM_FPS=30", 9)) g_conf[FPS30] = 1;
            if (!strncmp(line, "DM_NO_BRIDGE=1", 14)) g_conf[BRIDGE] = 0;
            if (!strncmp(line, "DM_DIRECT=0", 11)) g_conf[DIRECT] = 0;
        }
        fclose(f);
    }
    memcpy(g_saved, g_conf, sizeof g_conf);
}

static void save_conf(void)
{
    char path[512], dir[512];
    conf_path(path, sizeof path);
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
        CreateDirectoryA(dir, NULL);
    }
    FILE *f = fopen(path, "w");
    if (!f) {
        logf_("cannot write %s", path);
        return;
    }
    fprintf(f, "# Written by the Linux section of Desktop Mate's settings page.\n");
    if (g_conf[FPS30]) fprintf(f, "DM_FPS=30\n");
    if (!g_conf[BRIDGE]) fprintf(f, "DM_NO_BRIDGE=1\n");
    if (!g_conf[DIRECT]) fprintf(f, "DM_DIRECT=0\n");
    fclose(f);
    memcpy(g_saved, g_conf, sizeof g_conf);
    logf_("saved: fps30 %d bridge %d direct %d", g_conf[FPS30], g_conf[BRIDGE], g_conf[DIRECT]);
}

static int g_dragging, g_drag_fps;

/* 60 FPS, 30 with the battery saver, the screen's refresh rate while the
   character is dragged so she keeps up with the pointer */
static void apply_fps(void)
{
    int fps = g_conf[FPS30] ? 30 : g_dragging ? g_drag_fps : 60;
    void *a[] = { &fps };
    invoke(method(ui.application, "set_targetFrameRate", 1), NULL, a);
}

static void build_section(void *common)
{
    void *box = new_element(ui.element, NULL, "setting-section", "linux-section");
    add_title(box, "Linux Settings");
    for (int i = 0; i < NSETTINGS; ++i) {
        char name[32];
        snprintf(name, sizeof name, "linux-toggle-%d", i);
        g_toggles[i] = add_toggle(box, name, g_captions[i], g_conf[i]);
    }
    add_note(box, "The last two apply on the next start.");
    add_child(box, new_element(ui.element, NULL, "setting-separator", NULL));
    add_child(common, box);
    il_gchandle_new(box, 0);
    g_section = box;
    logf_("settings section added");
}

/* Brightness, per character: the game lights the character with one
 * directional light, scaled here. Saved as "<character> <percent>" lines. */

#define BRIGHT_MIN 25
#define BRIGHT_MAX 150
static char g_character[128];
static int g_bright = 100;
static void *g_bright_slider, *g_bright_caption, *g_bright_section;
static struct { void *light; float base; } g_lights[8];
static int g_nlights;

static void bright_path(char *out, int size)
{
    conf_path(out, size);
    char *slash = strrchr(out, '/');
    if (slash) snprintf(slash + 1, size - (slash + 1 - out), "brightness.conf");
}

static int load_bright(const char *character)
{
    char path[512], id[128];
    int pct, found = 100;
    bright_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return found;
    while (fscanf(f, "%127s %d", id, &pct) == 2)
        if (!strcmp(id, character)) found = pct;
    fclose(f);
    return found < BRIGHT_MIN || found > BRIGHT_MAX ? 100 : found;
}

static void save_bright(const char *character, int value)
{
    char path[512], tmp[520], id[128], lines[64][160];
    int pct, n = 0;
    bright_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (f) {
        while (n < 63 && fscanf(f, "%127s %d", id, &pct) == 2)
            if (strcmp(id, character)) snprintf(lines[n++], sizeof lines[0], "%s %d", id, pct);
        fclose(f);
    }
    snprintf(lines[n++], sizeof lines[0], "%s %d", character, value);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (!(f = fopen(tmp, "w"))) {
        logf_("cannot write %s", tmp);
        return;
    }
    for (int i = 0; i < n; ++i) fprintf(f, "%s\n", lines[i]);
    fclose(f);
    MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

/* the character in the first slot, for example "Release/miku" */
static void current_character(char *out, int size)
{
    void *a[] = { il_string_new("CharacterSlot/0") };
    to_ascii(invoke(method(ui.prefs, "GetString", 1), NULL, a), out, size);
}

static void apply_bright(int find)
{
    if (find) {
        int none = 0;
        void *args[] = { il_type_get_object(il_class_get_type(ui.light)), &none };
        void *arr = invoke(ui.find_objects, NULL, args);
        uintptr_t n = arr ? *(uintptr_t *)((char *)arr + 0x18) : 0;
        for (uintptr_t i = 0; i < n; ++i) {
            void *l = ((void **)((char *)arr + 0x20))[i];
            int known = 0;
            for (int j = 0; j < g_nlights; ++j) known |= g_lights[j].light == l;
            if (known || g_nlights == 8) continue;
            void *r = invoke(method(ui.light, "get_intensity", 0), l, NULL);
            if (!r) continue;
            g_lights[g_nlights].light = l;
            g_lights[g_nlights].base = *(float *)il_object_unbox(r);
            il_gchandle_new(l, 0);
            g_nlights++;
        }
    }
    for (int j = 0; j < g_nlights; ++j) {
        float v = g_lights[j].base * g_bright / 100.0f;
        void *a[] = { &v };
        invoke(method(ui.light, "set_intensity", 1), g_lights[j].light, a);
    }
}

static void show_bright(void)
{
    char text[64];
    snprintf(text, sizeof text, "%d", g_bright);
    void *a[] = { il_string_new(text) };
    invoke(method(ui.label, "set_text", 1), g_bright_caption, a);
    float v = (float)g_bright;
    void *b[] = { &v };
    invoke(method(ui.slider, "SetValueWithoutNotify", 1), g_bright_slider, b);
}

/* the brightness slider of Character Settings */
static void build_bright(void *individual)
{
    void *box = new_element(ui.element, NULL, "setting-section", "linux-character-section");
    void *row = new_element(ui.element, NULL, "slider-row", NULL);
    add_title(row, "Brightness");
    g_bright_caption = new_element(ui.label, "", "slider-value", NULL);
    add_child(row, g_bright_caption);
    add_child(box, row);
    g_bright_slider = new_element(ui.slider, NULL, "unity-base-field--no-label menu-slider", "linux-brightness");
    float lo = BRIGHT_MIN, hi = BRIGHT_MAX;
    void *a[] = { &lo }, *b[] = { &hi };
    invoke(method(ui.slider, "set_lowValue", 1), g_bright_slider, a);
    invoke(method(ui.slider, "set_highValue", 1), g_bright_slider, b);
    add_child(box, g_bright_slider);
    add_child(box, new_element(ui.element, NULL, "setting-separator", NULL));
    add_child(individual, box);
    il_gchandle_new(box, 0);
    il_gchandle_new(g_bright_slider, 0);
    il_gchandle_new(g_bright_caption, 0);
    g_bright_section = box;
    show_bright();
    logf_("brightness slider added");
}

static void tick_bright(void)
{
    static int ticks;
    char character[128];
    current_character(character, sizeof character);
    if (character[0] && strcmp(character, g_character)) {
        snprintf(g_character, sizeof g_character, "%s", character);
        g_bright = load_bright(character);
        logf_("character %s, brightness %d%%", character, g_bright);
        if (g_bright_slider) show_bright();
        apply_bright(1);
    } else if (++ticks % 4 == 0) {
        apply_bright(1);  /* picks up a light the game created since */
    }
    if (!g_bright_section || !invoke(ui.get_parent, g_bright_section, NULL)) {
        void *individual = find_in_documents("individual-section");
        if (individual) build_bright(individual);
        return;
    }
    void *r = invoke(method(ui.slider, "get_value", 0), g_bright_slider, NULL);
    if (!r) return;
    int v = (int)(*(float *)il_object_unbox(r) + 0.5f);
    if (v != g_bright && g_character[0]) {
        g_bright = v;
        show_bright();
        apply_bright(0);
        save_bright(g_character, v);
    }
}

/* method by name and exact parameter types, for overloaded methods; walks
 * the base classes */
static void *method_typed(void *klass, const char *name, int argc, const char *const types[])
{
    for (void *k = klass; k; k = il_class_get_parent(k)) {
        void *iter = NULL, *m;
        while ((m = il_class_get_methods(k, &iter))) {
            if (strcmp(il_method_get_name(m), name) || (int)il_method_get_param_count(m) != argc) continue;
            int ok = 1;
            for (int i = 0; i < argc && ok; ++i) ok = !strcmp(il_type_get_name(il_method_get_param(m, i)), types[i]);
            if (ok) return m;
        }
    }
    logf_("method %s(%s...) not found", name, argc ? types[0] : "");
    return NULL;
}

/* all components of type cls under comp, including inactive ones */
static void *children_of_type(void *comp, void *cls)
{
    static const char *const sig[] = { "System.Type", "System.Boolean" };
    uint8_t yes = 1;
    void *a[] = { il_type_get_object(il_class_get_type(cls)), &yes };
    return invoke(method_typed(find_class("UnityEngine", "Component"), "GetComponentsInChildren", 2, sig), comp, a);
}

/* Her face drives the VRM's expressions: each VRM preset follows the
 * strongest of her matching blendshapes (0..100 -> 0..1). */
static const struct { const char *preset; const char *shapes[6]; } g_face_map[] = {
    { "get_BlinkLeft", { "facial_bs.eye_close_geo_L", "facial_bs.eyeBlinkLeft" } },
    { "get_BlinkRight", { "facial_bs.eye_close_geo_R", "facial_bs.eyeBlinkRight" } },
    { "get_Aa", { "facial_bs.mouth_a_geo_C" } },
    { "get_Ih", { "facial_bs.mouth_i_geo_C" } },
    { "get_Ou", { "facial_bs.mouth_u_geo_C" } },
    { "get_Ee", { "facial_bs.mouth_e_geo_C" } },
    { "get_Oh", { "facial_bs.mouth_o_geo_C", "facial_bs.mouth_oh_geo_C" } },
    { "get_Happy", { "facial_bs.eye_wink_geo_L", "facial_bs.eye_wink_geo_R" } },
    { "get_Angry", { "facial_bs.eye_angry_geo_L", "facial_bs.eye_angry_geo_R", "facial_bs.brow_angry_geo_L",
                     "facial_bs.brow_angry_geo_R" } },
    { "get_Sad", { "facial_bs.eye_sad_geo_L", "facial_bs.eye_sad_geo_R", "facial_bs.brow_troubled_geo_L",
                   "facial_bs.brow_troubled_geo_R" } },
    { "get_Surprised", { "facial_bs.eye_surprise_geo_L", "facial_bs.eye_surprise_geo_R", "facial_bs.brow_surprise_geo_L",
                         "facial_bs.brow_surprise_geo_R", "facial_bs.mouth_surprise_geo_C" } },
    { "get_Relaxed", { "facial_bs.eye_downcast_geo_L", "facial_bs.eye_downcast_geo_R" } },
};
#define FACE_KEYS (int)(sizeof g_face_map / sizeof g_face_map[0])
static void *g_face_keys[FACE_KEYS];

/* A custom character on the screen: a copy the game made of its prefab. Her
 * face shows what the base's face does. */
#define MAX_LIVE 6
struct live {
    char file[260];
    void *instance, *her, *face_mesh, *face_expression;
    int shapes[FACE_KEYS][6], found, nhandles, photographed, calm; /* calm: no expression */
    DWORD since;
    uint32_t handles[8];
};
static struct live g_live[MAX_LIVE];
static int g_faces; /* characters with a face to drive */

static void *keep(struct live *w, void *obj)
{
    if (obj && w->nhandles < 8) w->handles[w->nhandles++] = il_gchandle_new(obj, 0);
    return obj;
}

/* false once Unity destroyed the object behind obj */
static int alive(void *obj)
{
    if (!obj) return 0;
    void *a[] = { obj };
    void *r = invoke(method(ui.object, "op_Implicit", 1), NULL, a);
    return r && *(uint8_t *)il_object_unbox(r);
}

static void destroy(void *obj)
{
    if (!alive(obj)) return;
    void *a[] = { obj };
    invoke(method(ui.object, "Destroy", 1), NULL, a);
}

static void face_setup(struct live *w)
{
    void *smr = find_class("UnityEngine", "SkinnedMeshRenderer"), *mesh_class = find_class("UnityEngine", "Mesh");
    void *rs = children_of_type(w->her, smr), *mesh = NULL;
    uintptr_t n = rs ? *(uintptr_t *)((char *)rs + 0x18) : 0;
    for (uintptr_t i = 0; i < n && !mesh; ++i) {
        void *r = ((void **)((char *)rs + 0x20))[i];
        void *m = invoke(method(smr, "get_sharedMesh", 0), r, NULL);
        if (m && unbox_int(invoke(method(mesh_class, "get_blendShapeCount", 0), m, NULL)) > 0) {
            w->face_mesh = r;
            mesh = m;
        }
    }
    void *vrm_instance = find_class("UniVRM10", "Vrm10Instance"), *runtime_class = find_class("UniVRM10", "Vrm10Runtime");
    void *keys = find_class("UniVRM10", "ExpressionKey");
    void *runtime = invoke(method(vrm_instance, "get_Runtime", 0), w->instance, NULL);
    w->face_expression = runtime ? invoke(method(runtime_class, "get_Expression", 0), runtime, NULL) : NULL;
    if (!w->face_expression || !keys) {
        logf_("face: no expressions");
        w->face_expression = NULL;
        return;
    }
    keep(w, w->face_mesh);
    keep(w, w->face_expression);
    int found = 0;
    for (int k = 0; k < FACE_KEYS; ++k) {
        if (!g_face_keys[k] && (g_face_keys[k] = invoke(method(keys, g_face_map[k].preset, 0), NULL, NULL)))
            il_gchandle_new(g_face_keys[k], 0);
        for (int j = 0; j < 6; ++j) {
            w->shapes[k][j] = -1;
            if (!mesh || !g_face_map[k].shapes[j]) continue;
            void *a[] = { il_string_new(g_face_map[k].shapes[j]) };
            w->shapes[k][j] = unbox_int(invoke(method(mesh_class, "GetBlendShapeIndex", 1), mesh, a));
            found += w->shapes[k][j] >= 0;
        }
    }
    w->found = found;
    logf_("face: mirroring %d of her blendshapes onto %d expressions", found, FACE_KEYS);
}

static void face_tick(void)
{
    void *smr = find_class("UnityEngine", "SkinnedMeshRenderer");
    void *expr = find_class("UniVRM10", "Vrm10RuntimeExpression");
    static void *get_weight, *set_weight;
    if (!get_weight) get_weight = method(smr, "GetBlendShapeWeight", 1);
    if (!set_weight) set_weight = method(expr, "SetWeight", 2);
    g_faces = 0;
    for (int n = 0; n < MAX_LIVE; ++n) {
        struct live *w = &g_live[n];
        if (!w->face_expression || !alive(w->instance) || (w->found && !alive(w->face_mesh))) continue;
        g_faces++;
        w->calm = 1;
        /* A base with shapes of other names tells us nothing: just blink. The
           first two keys are the eyes. */
        DWORD phase = (GetTickCount() + 1700u * n) % 9100u;
        int shut = !w->found && (phase < 130 || (phase > 3900 && phase < 4030));
        for (int k = 0; k < (w->found ? FACE_KEYS : 2); ++k) {
            if (!g_face_keys[k]) continue;
            float v = (float)shut;
            for (int j = 0; j < 6; ++j) {
                int i = w->shapes[k][j];
                if (i < 0) continue;
                void *a[] = { &i };
                void *r = invoke(get_weight, w->face_mesh, a);
                float s = r ? *(float *)il_object_unbox(r) / 100.0f : 0;
                if (s > v) v = s;
            }
            if (v > 1) v = 1;
            if (v > 0.15f) w->calm = 0;
            void *b[] = { il_object_unbox(g_face_keys[k]), &v };
            invoke(set_weight, w->face_expression, b);
        }
    }
}

/* Shading like the game's characters. Their lilToon materials put the shadow
 * edge at half-lambert 0.36 with blur 0.14 and add a 30% rim light; in MToon
 * terms that is shift 0.28 and toony 0.86. The author's colors, textures and
 * outline stay; transparent parts (eyes) are left alone. */
static void vrm_game_look(void *m)
{
    void *material = find_class("UnityEngine", "Material");
    static const char *const s1[] = { "System.String" }, *const sf[] = { "System.String", "System.Single" };
    static const char *const sc[] = { "System.String", "UnityEngine.Color" };
    static const char *const st[] = { "System.String", "UnityEngine.Texture" };
    void *gf = method_typed(material, "GetFloat", 1, s1), *setf = method_typed(material, "SetFloat", 2, sf);
    void *gc = method_typed(material, "GetColor", 1, s1), *setc = method_typed(material, "SetColor", 2, sc);
    void *gt = method_typed(material, "GetTexture", 1, s1), *sett = method_typed(material, "SetTexture", 2, st);
    void *has = method_typed(material, "HasProperty", 1, s1);
    if (!gf || !setf || !gc || !setc || !has) return;
    void *am[] = { il_string_new("_AlphaMode") };
    void *h = invoke(has, m, am), *r;
    if (!h || !*(uint8_t *)il_object_unbox(h)) return;
    if ((r = invoke(gf, m, am)) && *(float *)il_object_unbox(r) >= 2) return;

    static const struct { const char *name; float value; } floats[] = {
        { "_ShadingShiftFactor", 0.28f }, { "_ShadingToonyFactor", 0.86f },
        { "_RimFresnelPower", 5 }, { "_RimLift", 0 }, { "_RimLightingMix", 1 },
    };
    for (size_t i = 0; i < sizeof floats / sizeof floats[0]; ++i) {
        float v = floats[i].value;
        void *a[] = { il_string_new(floats[i].name), &v };
        invoke(setf, m, a);
    }
    float rim[4] = { 0.3f, 0.3f, 0.3f, 1 };
    void *ra[] = { il_string_new("_RimColor"), rim };
    invoke(setc, m, ra);

    /* MToon shades with _ShadeColor times _ShadeTex; without a shade texture a
     * white shade color means no visible shadow at all */
    void *tn[] = { il_string_new("_ShadeTex") };
    void *tex = gt ? invoke(gt, m, tn) : NULL;
    void *sn[] = { il_string_new("_ShadeColor") };
    r = invoke(gc, m, sn);
    float *shade = r ? il_object_unbox(r) : NULL;
    if (!tex && sett) {
        void *main = invoke(method(material, "get_mainTexture", 0), m, NULL);
        void *a[] = { tn[0], main };
        if (main) invoke(sett, m, a);
    }
    if (shade && shade[0] > 0.99f && shade[1] > 0.99f && shade[2] > 0.99f) {
        float tint[4] = { 0.82f, 0.76f, 0.85f, 1 };
        void *a[] = { sn[0], tint };
        invoke(setc, m, a);
    }
}

/* the game's own MToon for VRM models ("Hidden/DesktopMate MToon"); it keeps
 * all MToon settings, while UniVRM's MToon only casts a shadow in its renderer */
static void *game_mtoon(void)
{
    static void *found;
    if (found) return found;
    void *shader = find_class("UnityEngine", "Shader"), *res = find_class("UnityEngine", "Resources");
    static const char *const tsig[] = { "System.Type" };
    void *ta[] = { il_type_get_object(il_class_get_type(shader)) };
    void *all = invoke(method_typed(res, "FindObjectsOfTypeAll", 1, tsig), NULL, ta);
    uintptr_t n = all ? *(uintptr_t *)((char *)all + 0x18) : 0;
    for (uintptr_t i = 0; i < n && !found; ++i) {
        void *sh = ((void **)((char *)all + 0x20))[i];
        char name[128];
        to_ascii(invoke(method(shader, "get_name", 0), sh, NULL), name, sizeof name);
        if (!strcmp(name, "Hidden/DesktopMate MToon")) found = sh;
    }
    if (found) il_gchandle_new(found, 0);
    else logf_("vrm: Hidden/DesktopMate MToon not found");
    return found;
}

/* Every .vrm in the characters folder is a custom character with a name and a
 * base, the official character whose animations and voice it uses. Saved in
 * characters.conf as "<file>\t<name>\t<base>\t<on>" lines. */
#define MAX_MODS 32
struct mod {
    char file[260], name[128], base[128];
    int on; /* out when the game last saved */
};
static struct mod g_mods[MAX_MODS];
static int g_nmods;

static void utf8_to_wide(const char *s, WCHAR *out, int n)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n)) out[0] = 0;
}

static void string_utf8(void *str, char *out, int size)
{
    int n = str ? WideCharToMultiByte(CP_UTF8, 0, (WCHAR *)il_string_chars(str), il_string_length(str), out, size - 1,
                                      NULL, NULL)
                : 0;
    out[n > 0 ? n : 0] = 0;
}

/* launch.sh writes the folder (Linux path) to characters-dir */
static int mods_dir(char *out, int size)
{
    char dir[400] = "";
    FILE *f = fopen(RUN_DIR "characters-dir", "r");
    if (!f) return 0;
    if (!fgets(dir, sizeof dir, f)) dir[0] = 0;
    fclose(f);
    dir[strcspn(dir, "\r\n")] = 0;
    snprintf(out, size, "Z:%s", dir);
    for (char *c = out; *c; ++c)
        if (*c == '/') *c = '\\';
    return dir[0] != 0;
}

static int mod_path(const struct mod *m, char *out, int size)
{
    char dir[512];
    if (!mods_dir(dir, sizeof dir)) return 0;
    snprintf(out, size, "%s\\%s", dir, m->file);
    return 1;
}

/* "Release/AHS_MiyamaiMoca" -> "Miyamai Moca" */
static void pretty_character(const char *id, char *out, int size)
{
    const char *tail = strrchr(id, '/');
    tail = tail ? tail + 1 : id;
    if (strchr(tail, '_')) tail = strchr(tail, '_') + 1;
    int o = 0;
    for (const char *c = tail; *c && o < size - 2; ++c) {
        if (c > tail && isupper((unsigned char)*c) && islower((unsigned char)c[-1])) out[o++] = ' ';
        out[o++] = *c;
    }
    out[o] = 0;
}

/* JSON string at p (after the opening quote) to UTF-8 */
static void json_string(const char *p, char *out, int size)
{
    int o = 0;
    while (*p && *p != '"' && o < size - 5) {
        unsigned c = (unsigned char)*p++;
        if (c == '\\') {
            char e = *p++;
            if (e == 'u') {
                unsigned u = 0;
                if (sscanf(p, "%4x", &u) != 1) break;
                p += 4;
                if (u >= 0xd800 && u < 0xdc00 && p[0] == '\\' && p[1] == 'u') {
                    unsigned lo = 0;
                    if (sscanf(p + 2, "%4x", &lo) == 1) {
                        u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
                        p += 6;
                    }
                }
                if (u < 0x80) out[o++] = (char)u;
                else if (u < 0x800) {
                    out[o++] = (char)(0xc0 | u >> 6);
                    out[o++] = (char)(0x80 | (u & 0x3f));
                } else if (u < 0x10000) {
                    out[o++] = (char)(0xe0 | u >> 12);
                    out[o++] = (char)(0x80 | ((u >> 6) & 0x3f));
                    out[o++] = (char)(0x80 | (u & 0x3f));
                } else {
                    out[o++] = (char)(0xf0 | u >> 18);
                    out[o++] = (char)(0x80 | ((u >> 12) & 0x3f));
                    out[o++] = (char)(0x80 | ((u >> 6) & 0x3f));
                    out[o++] = (char)(0x80 | (u & 0x3f));
                }
                continue;
            }
            c = e == 'n' || e == 't' || e == 'r' ? ' ' : (unsigned char)e;
        }
        out[o++] = (char)c;
    }
    out[o] = 0;
}

/* The model's own name from the glTF JSON of the .vrm: VRM 1.0 keeps it in
 * VRMC_vrm.meta.name, VRM 0.x in VRM.meta.title. */
static void vrm_meta_name(const char *path, char *out, int size)
{
    WCHAR wpath[600];
    utf8_to_wide(path, wpath, 600);
    FILE *f = _wfopen(wpath, L"rb");
    if (!f) return;
    uint32_t h[5];
    char *json = NULL;
    /* header "glTF", version, length; first chunk: length, "JSON" */
    if (fread(h, 4, 5, f) == 5 && h[0] == 0x46546c67 && h[4] == 0x4e4f534a && h[3] < (16u << 20) &&
        (json = malloc(h[3] + 1))) {
        if (fread(json, 1, h[3], f) == h[3]) {
            json[h[3]] = 0;
        } else {
            free(json);
            json = NULL;
        }
    }
    fclose(f);
    if (!json) return;
    const char *key = "\"name\"", *ext = strstr(json, "\"VRMC_vrm\":");
    if (!ext) {
        ext = strstr(json, "\"VRM\":");
        key = "\"title\"";
    }
    const char *meta = ext ? strstr(ext, "\"meta\"") : NULL, *p = meta ? strstr(meta, key) : NULL;
    if (p) {
        p += strlen(key);
        while (*p == ' ' || *p == ':' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (*p == '"') json_string(p + 1, out, size);
    }
    free(json);
}

static void mods_conf_path(char *out, int size)
{
    conf_path(out, size);
    char *slash = strrchr(out, '/');
    if (slash) snprintf(slash + 1, size - (slash + 1 - out), "characters.conf");
}

static void mods_save(void)
{
    char path[512], tmp[520];
    mods_conf_path(path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) {
        logf_("cannot write %s", tmp);
        return;
    }
    for (int i = 0; i < g_nmods; ++i)
        fprintf(f, "%s\t%s\t%s\t%d\n", g_mods[i].file, g_mods[i].name, g_mods[i].base, g_mods[i].on);
    fclose(f);
    MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

static void mods_load(void)
{
    char path[512], line[700];
    mods_conf_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (g_nmods < MAX_MODS && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *fields[4] = { line };
        int n = 1;
        for (char *c = line; *c && n < 4; ++c)
            if (*c == '\t') {
                *c = 0;
                fields[n++] = c + 1;
            }
        if (n < 4) continue;
        struct mod *m = &g_mods[g_nmods++];
        snprintf(m->file, sizeof m->file, "%s", fields[0]);
        snprintf(m->name, sizeof m->name, "%s", fields[1]);
        snprintf(m->base, sizeof m->base, "%s", fields[2]);
        m->on = atoi(fields[3]);
    }
    fclose(f);
}

static int mod_cmp(const void *a, const void *b)
{
    return _stricmp(((const struct mod *)a)->name, ((const struct mod *)b)->name);
}

/* matches the records to the .vrm files in the folder; 1 if anything changed */
static int mods_sync(void)
{
    static char files[MAX_MODS][260];
    char dir[512], pattern[540];
    WCHAR wpattern[600];
    WIN32_FIND_DATAW fd;
    int n = 0;
    if (mods_dir(dir, sizeof dir)) {
        snprintf(pattern, sizeof pattern, "%s\\*.vrm", dir);
        utf8_to_wide(pattern, wpattern, 600);
        HANDLE h = FindFirstFileW(wpattern, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n < MAX_MODS &&
                    WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, files[n], 260, NULL, NULL))
                    n++;
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
    static struct mod next[MAX_MODS];
    int changed = n != g_nmods;
    for (int i = 0; i < n; ++i) {
        int found = -1;
        for (int j = 0; j < g_nmods && found < 0; ++j)
            if (!strcmp(g_mods[j].file, files[i])) found = j;
        if (found >= 0) {
            next[i] = g_mods[found];
            continue;
        }
        changed = 1;
        struct mod *m = &next[i];
        memset(m, 0, sizeof *m);
        snprintf(m->file, sizeof m->file, "%s", files[i]);
        char path[800];
        if (mod_path(m, path, sizeof path)) vrm_meta_name(path, m->name, sizeof m->name);
        if (!m->name[0]) {
            snprintf(m->name, sizeof m->name, "%s", files[i]);
            char *dot = strrchr(m->name, '.');
            if (dot) *dot = 0;
        }
        current_character(m->base, sizeof m->base);
        logf_("mods: new %s, \"%s\", on %s", m->file, m->name, m->base);
    }
    if (!changed) return 0;
    memcpy(g_mods, next, sizeof next[0] * n);
    g_nmods = n;
    qsort(g_mods, n, sizeof g_mods[0], mod_cmp);
    return 1;
}

/* The game's character system. Its classes are renamed on every build, so they
 * are found by their shape:
 *
 *   info     interface: id, banner texture, release schedule. One per entry of
 *            the character menu.
 *   content  interface: Instantiate(Transform). A loaded character: its prefab
 *            and the asset bundle it came from.
 *   list     the infos the menu shows, an ObservableList: the menu follows it.
 *   cache    content by info, with a count of its users. A character in it is
 *            not loaded from disk; at zero users she and her bundle go.
 *   loader   interface: can this info be loaded, and load it.
 *
 * The objects come from the dependency container of MainLifetimeScope, one of
 * the few names the game keeps. */
static struct {
    int state; /* 0 not looked for, 1 ready, -1 missing */
    void *list, *cache, *loaders;
    char info_id[16], info_banner[16], cache_get[16], cache_add[16], cache_ref[16], can_load[16], load[16];
} g_game;

static const char *type_name(void *type)
{
    const char *n = type ? il_type_get_name(type) : NULL;
    return n ? n : "";
}

static const char *param_name(void *m, uint32_t i)
{
    return i < il_method_get_param_count(m) ? type_name(il_method_get_param(m, i)) : "";
}

/* calls the method an object has for an interface method's name */
static void *call(void *obj, const char *name, int argc, void **args)
{
    return obj ? invoke(method(il_object_get_class(obj), name, argc), obj, args) : NULL;
}

static void *resolve_type(void *container, void *klass)
{
    static const char *const sig[] = { "System.Type" };
    if (!container || !klass) return NULL;
    void *a[] = { il_type_get_object(il_class_get_type(klass)) };
    return invoke(method_typed(il_object_get_class(container), "Resolve", 1, sig), container, a);
}

static int guard_saves(void *store, const char *save);
static char g_out[16][200]; /* who is out, as of the last save */
static int g_nout;

static void game_find(void)
{
    void *scope = find_class("", "MainLifetimeScope");
    int none = 0;
    if (!scope) {
        g_game.state = -1;
        logf_("game: MainLifetimeScope not found");
        return;
    }
    void *fa[] = { il_type_get_object(il_class_get_type(scope)), &none };
    void *scopes = invoke(ui.find_objects, NULL, fa);
    if (!scopes || !*(uintptr_t *)((char *)scopes + 0x18)) return; /* not up yet */
    void *container = invoke(method(scope, "get_Container", 0), ((void **)((char *)scopes + 0x20))[0], NULL);
    if (!container) return;
    g_game.state = -1;

    size_t na = 0;
    void **asms = il_domain_get_assemblies(il_domain_get(), &na);
    DWORD t0 = GetTickCount();
    char info[64] = "", content[64] = "", want[160], ref[72];
    char save[16] = "";
    void *provider = NULL, *cache = NULL, *loaders = NULL, *store = NULL;
    /* the first pass finds the interfaces, the second what is made of them */
    for (size_t i = 0; i < 2 * na; ++i) {
        int pass = i >= na;
        if (pass && (!info[0] || !content[0])) break;
        void *img = il_assembly_get_image(asms[i % na]);
        size_t n = il_image_get_class_count(img);
        for (size_t j = 0; j < n; ++j) {
            void *k = il_image_get_class(img, j), *iter = NULL, *m;
            /* all of them are in the global namespace */
            if (!k || il_class_get_namespace(k)[0]) continue;
            int iface = !il_class_get_parent(k), nm = 0, id = 0, tex = 0, inst = 0;
            const char *kn = type_name(il_class_get_type(k));
            if (!pass) {
                char idn[16] = "", texn[16] = "";
                if (!iface || strlen(kn) >= sizeof info) continue;
                while ((m = il_class_get_methods(k, &iter))) {
                    const char *r = type_name(il_method_get_return_type(m));
                    ++nm;
                    if (!il_method_get_param_count(m) && !strcmp(r, "System.String")) ++id, snprintf(idn, sizeof idn, "%s", il_method_get_name(m));
                    if (!il_method_get_param_count(m) && !strcmp(r, "UnityEngine.Texture2D")) ++tex, snprintf(texn, sizeof texn, "%s", il_method_get_name(m));
                    if (!strcmp(param_name(m, 0), "UnityEngine.Transform") && strstr(r, "UniTask<UnityEngine.GameObject>")) ++inst;
                }
                if (nm == 3 && id == 1 && tex == 1) {
                    snprintf(info, sizeof info, "%s", kn);
                    snprintf(g_game.info_id, sizeof g_game.info_id, "%s", idn);
                    snprintf(g_game.info_banner, sizeof g_game.info_banner, "%s", texn);
                }
                if (nm == 1 && inst) snprintf(content, sizeof content, "%s", kn);
                continue;
            }
            if (iface && !store) {
                while ((m = il_class_get_methods(k, &iter)))
                    if (il_method_get_param_count(m) == 1 && !strcmp(param_name(m, 0), "App.Domain.Settings.SlotSetting[]")) {
                        store = k;
                        snprintf(save, sizeof save, "%s", il_method_get_name(m));
                    }
                iter = NULL;
            }
            char get[16] = "", add[16] = "", take[16] = "", can[16] = "", load[16] = "";
            snprintf(ref, sizeof ref, "%s&", content);
            while ((m = il_class_get_methods(k, &iter))) {
                const char *r = type_name(il_method_get_return_type(m)), *mn = il_method_get_name(m);
                uint32_t np = il_method_get_param_count(m);
                snprintf(want, sizeof want, "ObservableCollections.IReadOnlyObservableList<%s>", info);
                if (!iface && !np && !strcmp(r, want)) {
                    /* the one that merges the providers: built from all of them */
                    void *ctor = il_class_get_method_from_name(k, ".ctor", 1);
                    if (ctor && strstr(param_name(ctor, 0), "IEnumerable<")) provider = k;
                }
                if (strcmp(param_name(m, 0), info)) continue;
                snprintf(want, sizeof want, "Cysharp.Threading.Tasks.UniTask<%s>", content);
                if (np == 2 && !strcmp(param_name(m, 1), ref)) snprintf(get, sizeof get, "%s", mn);
                if (np == 2 && !strcmp(param_name(m, 1), content)) snprintf(add, sizeof add, "%s", mn);
                if (np == 1 && !strcmp(r, content)) snprintf(take, sizeof take, "%s", mn);
                if (np == 1 && strcmp(r, "System.Boolean") && strcmp(r, content) && !strstr(r, "UniTask")) snprintf(can, sizeof can, "%s", mn);
                if (np == 2 && !strcmp(r, want)) snprintf(load, sizeof load, "%s", mn);
            }
            if (iface && get[0] && add[0] && take[0]) {
                cache = k;
                strcpy(g_game.cache_get, get);
                strcpy(g_game.cache_add, add);
                strcpy(g_game.cache_ref, take);
            }
            if (iface && can[0] && load[0]) {
                strcpy(g_game.can_load, can);
                strcpy(g_game.load, load);
            }
            if (!iface && can[0] && load[0]) {
                /* the one that asks the others keeps them in an array */
                void *fi = NULL, *f = il_class_get_fields(k, &fi);
                const char *fn = f ? type_name(il_field_get_type(f)) : "";
                if (strlen(fn) > 2 && !strcmp(fn + strlen(fn) - 2, "[]")) loaders = k;
            }
        }
    }
    logf_("game: info %s, content %s, list %p, cache %p, loaders %p, load %s, %lu ms", info, content, provider, cache,
          loaders, g_game.load, (unsigned long)(GetTickCount() - t0));
    if (!provider || !cache || !loaders || !store || !g_game.load[0]) return;
    void *merged = resolve_type(container, provider), *all = resolve_type(container, loaders);
    g_game.cache = resolve_type(container, cache);
    void *iter = NULL, *f;
    snprintf(want, sizeof want, "ObservableCollections.IReadOnlyObservableList<%s>", info);
    while (merged && (f = il_class_get_fields(provider, &iter)))
        if (!strcmp(type_name(il_field_get_type(f)), want)) il_field_get_value(merged, f, &g_game.list);
    iter = NULL;
    f = il_class_get_fields(loaders, &iter);
    if (all && f) il_field_get_value(all, f, &g_game.loaders);
    if (!g_game.list || !g_game.cache || !g_game.loaders) {
        logf_("game: container gave list %p, cache %p, loaders %p", g_game.list, g_game.cache, g_game.loaders);
        return;
    }
    /* those restored before now */
    void *prefs = find_class("UnityEngine", "PlayerPrefs"), *ca[] = { il_string_new("CharacterCount"), &none };
    int out = unbox_int(invoke(method(prefs, "GetInt", 2), NULL, ca));
    for (g_nout = 0; g_nout < out && g_nout < 16; ++g_nout) {
        char key[40];
        snprintf(key, sizeof key, "CharacterSlot/%d", g_nout);
        void *a[] = { il_string_new(key) };
        to_ascii(invoke(method(prefs, "GetString", 1), NULL, a), g_out[g_nout], sizeof g_out[0]);
    }
    /* without this a custom character's id would end up in the saved slots */
    if (!guard_saves(resolve_type(container, store), save)) return;
    il_gchandle_new(g_game.list, 0);
    il_gchandle_new(g_game.cache, 0);
    il_gchandle_new(g_game.loaders, 0);
    g_game.state = 1;
}

/* 0 when a loader can load it (or it is loaded), else the lowest reason why not */
static int game_can_load(void *info, void **by)
{
    uintptr_t n = *(uintptr_t *)((char *)g_game.loaders + 0x18);
    int best = 99;
    for (uintptr_t i = 0; i < n; ++i) {
        void *l = ((void **)((char *)g_game.loaders + 0x20))[i], *a[] = { info };
        int v = unbox_int(call(l, g_game.can_load, 1, a));
        if (v < best) {
            best = v;
            if (by) *by = l;
        }
    }
    return best;
}

static void info_id(void *info, char *out, int size)
{
    to_ascii(call(info, g_game.info_id, 0, NULL), out, size);
}

static void copy_into(void *c, void *o)
{
    void *k = il_object_get_class(o), *iter = NULL, *f;
    while ((f = il_class_get_fields(k, &iter))) {
        if (il_field_get_flags(f) & 0x10) continue;
        uint64_t v[4] = { 0 };
        il_field_get_value(o, f, v);
        const char *tn = type_name(il_field_get_type(f));
        int value = !strncmp(tn, "System.", 7) && strcmp(tn, "System.String") && !strstr(tn, "[]");
        il_field_set_value(c, f, value ? (void *)v : (void *)v[0]);
    }
}

static void *array_item(void *arr, uintptr_t i)
{
    return ((void **)((char *)arr + 0x20))[i];
}

static uintptr_t array_len(void *arr)
{
    return arr ? *(uintptr_t *)((char *)arr + 0x18) : 0;
}

/* the info with this id, for example "Release/miku" */
static void *game_info(const char *id)
{
    void *k = il_object_get_class(g_game.list);
    int n = unbox_int(invoke(method(k, "get_Count", 0), g_game.list, NULL));
    for (int i = 0; i < n; ++i) {
        void *a[] = { &i }, *x = invoke(method(k, "get_Item", 1), g_game.list, a);
        char name[256];
        info_id(x, name, sizeof name);
        if (!strcmp(name, id)) return x;
    }
    return NULL;
}

static void *cached_content(void *info)
{
    void *content = NULL, *a[] = { info, &content };
    void *hit = call(g_game.cache, g_game.cache_get, 2, a);
    return hit && *(uint8_t *)il_object_unbox(hit) ? content : NULL;
}

/* the first field of the given type */
static void *field_typed(void *obj, const char *type)
{
    void *iter = NULL, *f, *v = NULL;
    while ((f = il_class_get_fields(il_object_get_class(obj), &iter)))
        if (!strcmp(type_name(il_field_get_type(f)), type)) {
            il_field_get_value(obj, f, &v);
            return v;
        }
    return NULL;
}

/* A custom character of its own. The VRM is not laid over somebody: it becomes
 * an entry of the game's character list, with its own slot, place, size and
 * settings. What it needs from an official character (the base) is what a VRM
 * file does not have: animations, voice, and the CharaData that names them.
 *
 *   1. The base is loaded with the game's own loader, which also checks that
 *      it may be used, and never shown.
 *   2. The VRM is loaded with the game's UniVRM.
 *   3. A copy of the base's prefab gets the VRM's skeleton, meshes and avatar.
 *      The base's Animator stays, because the setter for its controller was
 *      stripped from the game; with the new avatar it moves the VRM's bones.
 *      The colliders for dragging, stroking and sitting move over too.
 *   4. The prefab goes into the game's cache and a copy of the base's info,
 *      with its own id and banner, into the game's list.
 *
 * The loader finds the bundle by the id, so the id is a path that leads to the
 * base's file: "<model>/../<base>". */
enum { OWN_IDLE, OWN_BASE, OWN_MODEL, OWN_READY, OWN_FAILED };
struct own {
    char file[260], base[128], error[160], banner[64];
    int state, wanted; /* wanted: bring it out once it is ready */
    DWORD since;       /* ready, or last clicked */
    int tries;
    void *info, *task, *prefab, *texture;
    int gone;    /* its file was deleted */
    int standin; /* its base came back in its place and has to go */
};
static struct own g_own[MAX_MODS];

/* A base in use. We count as one of its users in the game's cache, so it stays
 * loaded when the character herself leaves. */
struct pin {
    char id[128];
    void *info, *box, *content, *prefab;
    int failed;
    DWORD since;
};
static struct pin g_pins[MAX_MODS];

static void *hold(void *obj)
{
    if (obj) il_gchandle_new(obj, 0);
    return obj;
}

static void *class_object(void *klass)
{
    return klass ? il_type_get_object(il_class_get_type(klass)) : NULL;
}

static void *transform_of(void *comp)
{
    return invoke(method(find_class("UnityEngine", "Component"), "get_transform", 0), comp, NULL);
}

static void *object_of(void *comp)
{
    return invoke(method(find_class("UnityEngine", "Component"), "get_gameObject", 0), comp, NULL);
}

static void *get_component(void *go, void *klass)
{
    static const char *const sig[] = { "System.Type" };
    void *a[] = { class_object(klass) };
    return klass ? invoke(method_typed(find_class("UnityEngine", "GameObject"), "GetComponent", 1, sig), go, a) : NULL;
}

static void *add_component(void *go, void *klass)
{
    static const char *const sig[] = { "System.Type" };
    void *a[] = { class_object(klass) };
    return klass ? invoke(method_typed(find_class("UnityEngine", "GameObject"), "AddComponent", 1, sig), go, a) : NULL;
}

static void destroy_now(void *obj)
{
    void *a[] = { obj };
    if (alive(obj)) invoke(method(ui.object, "DestroyImmediate", 1), NULL, a);
}

static void *instantiate(void *go, void *parent)
{
    static const char *const sig[] = { "UnityEngine.Object", "UnityEngine.Transform", "System.Boolean" };
    uint8_t world = 0;
    void *a[] = { go, parent, &world };
    return invoke(method_typed(ui.object, "Instantiate", 3, sig), NULL, a);
}

static void *new_game_object(const char *name)
{
    static const char *const sig[] = { "System.String" };
    void *k = find_class("UnityEngine", "GameObject"), *go = k ? il_object_new(k) : NULL;
    void *a[] = { il_string_new(name) };
    if (go) invoke(method_typed(k, ".ctor", 1, sig), go, a);
    return go;
}

/* inactive, so that what is under it neither runs nor shows */
static void *workshop(void)
{
    static void *t;
    if (t) return t;
    void *go = new_game_object("linux-characters"), *a[] = { go };
    uint8_t off = 0;
    void *b[] = { &off };
    if (!go) return NULL;
    invoke(method(find_class("UnityEngine", "GameObject"), "SetActive", 1), go, b);
    invoke(method(ui.object, "DontDestroyOnLoad", 1), NULL, a);
    t = hold(invoke(method(find_class("UnityEngine", "GameObject"), "get_transform", 0), go, NULL));
    return t;
}

static int same(void *a, void *b)
{
    /* two wrappers of one Unity object are different pointers */
    void *args[] = { a, b };
    void *r = a && b ? invoke(method(ui.object, "op_Equality", 2), NULL, args) : NULL;
    return r && *(uint8_t *)il_object_unbox(r);
}

static void set_vec(void *t, const char *setter, float *v)
{
    void *a[] = { v };
    invoke(method(find_class("UnityEngine", "Transform"), setter, 1), t, a);
}

static int get_vec(void *t, const char *getter, float *v, int n)
{
    void *r = invoke(method(find_class("UnityEngine", "Transform"), getter, 0), t, NULL);
    if (r) memcpy(v, il_object_unbox(r), sizeof *v * n);
    return r != NULL;
}

static void set_parent(void *t, void *parent, uint8_t stay)
{
    void *a[] = { parent, &stay };
    invoke(method(find_class("UnityEngine", "Transform"), "SetParent", 2), t, a);
}

/* the content object the game keeps for a loaded character, without a bundle */
static void *new_content(void *klass, void *prefab)
{
    void *c = il_object_new(klass), *iter = NULL, *f;
    while ((f = il_class_get_fields(klass, &iter)))
        if (!strcmp(type_name(il_field_get_type(f)), "UnityEngine.GameObject")) il_field_set_value(c, f, prefab);
    return c;
}

/* puts it in the cache, with us as a user */
static void cache_put(void *info, void *content)
{
    void *a[] = { info, content };
    if (!cached_content(info)) call(g_game.cache, g_game.cache_add, 2, a);
    call(g_game.cache, g_game.cache_ref, 1, a);
}

static struct pin *pin_base(const char *id)
{
    struct pin *p = NULL;
    for (int i = 0; i < MAX_MODS; ++i) {
        if (!strcmp(g_pins[i].id, id)) return &g_pins[i];
        if (!g_pins[i].id[0] && !p) p = &g_pins[i];
    }
    if (!p) return NULL;
    snprintf(p->id, sizeof p->id, "%s", id);
    p->info = hold(game_info(id));
    p->failed = 1;
    if (!p->info) {
        logf_("own: no character %s", id);
        return p;
    }
    p->failed = 0;
    p->since = GetTickCount();
    if ((p->content = cached_content(p->info))) return p;
    void *loader = NULL;
    int why = game_can_load(p->info, &loader);
    uint64_t token = 0;
    void *a[] = { p->info, &token };
    if (why) logf_("own: the game cannot load %s (%d)", id, why);
    p->failed = why || !(p->box = hold(call(loader, g_game.load, 2, a)));
    return p;
}

/* 1 when the base's prefab is there, -1 when it will not be */
static int pin_ready(struct pin *p)
{
    if (!p || p->failed) return -1;
    if (p->prefab) return 1;
    if (!p->content && p->box) {
        /* UniTask<T>: source, result, token */
        void **task = il_object_unbox(p->box);
        void *a[] = { &task[2] };
        int status = 1;
        if (task[0]) {
            void *s = call(task[0], "GetStatus", 1, a);
            status = s ? *(int32_t *)il_object_unbox(s) : -1;
            if (!status) return 0;
            if (status == 1) p->content = call(task[0], "GetResult", 1, a);
        } else {
            p->content = task[1];
        }
        p->box = NULL;
    }
    if (!p->content && !(p->content = cached_content(p->info))) {
        /* The game was loading her itself, and a bundle opens only once. She
           is in the cache when that is done. */
        if (GetTickCount() - p->since < 20000) return 0;
        p->failed = 1;
        logf_("own: loading %s failed", p->id);
        return -1;
    }
    hold(p->content);
    p->prefab = hold(field_typed(p->content, "UnityEngine.GameObject"));
    cache_put(p->info, p->content);
    logf_("own: %s loaded", p->id);
    return 1;
}

#define BONES 55 /* HumanBodyBones */
static int bones_of(void *animator, void **out)
{
    void *m = method(find_class("UnityEngine", "Animator"), "GetBoneTransform", 1);
    int n = 0;
    for (int i = 0; i < BONES; ++i) {
        void *a[] = { &i };
        n += (out[i] = hold(invoke(m, animator, a))) != NULL;
    }
    return n;
}

struct move {
    void *from[BONES], *to[BONES];
    float scale;
    int moved, remapped;
};

/* bone of the base's skeleton that t is, or hangs from */
static int bone_above(const struct move *mv, void *t, int *exact)
{
    void *parent = method(find_class("UnityEngine", "Transform"), "get_parent", 0);
    for (int up = 0; t && up < 24; ++up, t = invoke(parent, t, NULL))
        for (int i = 0; i < BONES; ++i)
            if (same(mv->from[i], t)) {
                *exact = !up;
                return i;
            }
    return -1;
}

/* hangs t from the VRM's bone the way it hung from the base's */
static void move_part(struct move *mv, void *t)
{
    int exact = 0, b = bone_above(mv, t, &exact);
    if (b < 0 || exact) return;
    /* a finger the model does not have: use the hand */
    void *to = mv->to[b];
    if (!to && b >= 24) to = mv->to[b < 39 ? 17 : 18];
    if (!to) return;
    float p[3], from[3], at[3], s[3];
    if (!get_vec(t, "get_position", p, 3) || !get_vec(mv->from[b], "get_position", from, 3) ||
        !get_vec(to, "get_position", at, 3) || !get_vec(t, "get_localScale", s, 3))
        return;
    set_parent(t, to, 1);
    for (int i = 0; i < 3; ++i) at[i] += (p[i] - from[i]) * mv->scale;
    set_vec(t, "set_position", at);
    ++mv->moved;
}

/* CharaData names bones and parts of the base; let it name the VRM's */
static void remap_chara(struct move *mv, void *chara)
{
    void *iter = NULL, *f, *k = il_object_get_class(chara);
    while ((f = il_class_get_fields(k, &iter))) {
        const char *tn = type_name(il_field_get_type(f));
        int many = !strcmp(tn, "UnityEngine.Transform[]");
        if (!many && strcmp(tn, "UnityEngine.Transform")) continue;
        void *v = NULL;
        il_field_get_value(chara, f, &v);
        for (uintptr_t i = 0, n = many ? array_len(v) : 1; v && i < n; ++i) {
            void *t = many ? array_item(v, i) : v;
            int exact = 0, b = alive(t) ? bone_above(mv, t, &exact) : -1;
            if (b < 0) continue;
            if (!exact) {
                move_part(mv, t);
                continue;
            }
            if (!mv->to[b]) continue;
            if (many) ((void **)((char *)v + 0x20))[i] = hold(mv->to[b]);
            else il_field_set_value(chara, f, mv->to[b]);
            ++mv->remapped;
        }
    }
}

static void copy_fields(void *from, void *to, const char *const names[], int n)
{
    void *k = il_object_get_class(from), *iter = NULL, *f;
    while ((f = il_class_get_fields(k, &iter))) {
        if (il_field_get_flags(f) & 0x10) continue;
        const char *fn = il_field_get_name(f), *tn = type_name(il_field_get_type(f));
        int want = !n;
        for (int i = 0; i < n; ++i) want |= !strcmp(fn, names[i]);
        if (!want) continue;
        uint64_t v[4] = { 0 };
        il_field_get_value(from, f, v);
        /* enums are the only values among them */
        int value = strstr(tn, "Types") != NULL;
        il_field_set_value(to, f, value ? (void *)v : (void *)v[0]);
    }
}

/* the materials on the game's MToon with shading like the official
 * characters', drawn on their layer and with their shadows */
static void dress(void *vrm, void *base)
{
    void *renderer = find_class("UnityEngine", "Renderer"), *material = find_class("UnityEngine", "Material");
    void *go_class = find_class("UnityEngine", "GameObject"), *transform = find_class("UnityEngine", "Transform");
    void *theirs = children_of_type(base, find_class("UnityEngine", "SkinnedMeshRenderer"));
    int layer = 0, cast = 1;
    if (array_len(theirs)) {
        layer = unbox_int(invoke(method(go_class, "get_layer", 0), object_of(array_item(theirs, 0)), NULL));
        cast = unbox_int(invoke(method(renderer, "get_shadowCastingMode", 0), array_item(theirs, 0), NULL));
    }
    void *ts = children_of_type(vrm, transform), *la[] = { &layer };
    for (uintptr_t i = 0; i < array_len(ts); ++i)
        invoke(method(go_class, "set_layer", 1), object_of(array_item(ts, i)), la);

    void *skinned = find_class("UnityEngine", "SkinnedMeshRenderer");
    void *mtoon = game_mtoon(), *rs = children_of_type(vrm, renderer);
    uint8_t off = 0, on = 1;
    for (uintptr_t i = 0; i < array_len(rs); ++i) {
        void *r = array_item(rs, i), *a[] = { &off }, *b[] = { &cast }, *c[] = { &on };
        /* the official characters receive no real-time shadows either */
        invoke(method(renderer, "set_receiveShadows", 1), r, a);
        invoke(method(renderer, "set_shadowCastingMode", 1), r, b);
        void *mats = mtoon ? invoke(method(renderer, "get_sharedMaterials", 0), r, NULL) : NULL;
        for (uintptr_t j = 0; j < array_len(mats); ++j) {
            void *m = array_item(mats, j);
            void *now = m ? invoke(method(material, "get_shader", 0), m, NULL) : NULL;
            if (!m || same(now, mtoon)) continue; /* shared by several meshes */
            int queue = unbox_int(invoke(method(material, "get_renderQueue", 0), m, NULL));
            void *sa[] = { mtoon }, *qa[] = { &queue };
            invoke(method(material, "set_shader", 1), m, sa);
            invoke(method(material, "set_renderQueue", 1), m, qa);
            vrm_game_look(m);
        }
        invoke(method(renderer, "set_enabled", 1), r, c); /* UniVRM loaded them hidden */
        /* Unity leaves out what it thinks is off the screen, going by a box
           that does not fit these meshes in every pose. */
        if (il_object_get_class(r) == skinned) invoke(method(skinned, "set_updateWhenOffscreen", 1), r, c);
    }
}

/* Of the base's own meshes only the face stays, for its blend shapes: the
 * animations and the lip sync move them and face_tick reads them. Without
 * materials it is not drawn. */
static void undress(void *base)
{
    void *smr = find_class("UnityEngine", "SkinnedMeshRenderer"), *mesh_class = find_class("UnityEngine", "Mesh");
    void *renderer = find_class("UnityEngine", "Renderer");
    void *rs = children_of_type(base, smr), *cloth = find_class("MagicaCloth2", "ClothBehaviour");
    static const char *const sig[] = { "System.Type", "System.Int32" };
    int none = 0;
    void *ca[] = { class_object(find_class("UnityEngine", "Material")), &none };
    void *empty = invoke(method_typed(find_class("System", "Array"), "CreateInstance", 2, sig), NULL, ca);
    for (uintptr_t i = 0; i < array_len(rs); ++i) {
        void *r = array_item(rs, i), *m = invoke(method(smr, "get_sharedMesh", 0), r, NULL);
        int face = m && unbox_int(invoke(method(mesh_class, "get_blendShapeCount", 0), m, NULL)) > 0;
        void *a[] = { empty };
        if (face && empty) invoke(method(renderer, "set_sharedMaterials", 1), r, a);
        else destroy_now(r);
    }
    /* cups, picks and other things in their hands */
    rs = children_of_type(base, find_class("UnityEngine", "MeshRenderer"));
    for (uintptr_t i = 0; i < array_len(rs); ++i) destroy_now(array_item(rs, i));
    rs = cloth ? children_of_type(base, cloth) : NULL;
    for (uintptr_t i = 0; i < array_len(rs); ++i) destroy_now(array_item(rs, i));
}

static int own_path(const struct own *o, char *out, int size)
{
    struct mod m;
    memset(&m, 0, sizeof m);
    snprintf(m.file, sizeof m.file, "%s", o->file);
    return mod_path(&m, out, size);
}

/* class by its full name, silently */
static void *find_quiet(const char *full)
{
    char ns[200];
    const char *dot = strrchr(full, '.');
    snprintf(ns, sizeof ns, "%.*s", dot ? (int)(dot - full) : 0, full);
    size_t n = 0;
    void **asms = il_domain_get_assemblies(il_domain_get(), &n);
    for (size_t i = 0; i < n; ++i) {
        void *k = il_class_from_name(il_assembly_get_image(asms[i]), ns, dot ? dot + 1 : full);
        if (k) return k;
    }
    return NULL;
}

/* The banner of a slot is a picture, like the official ones: the model's head
 * on the left and its name on the right. The head is photographed the first
 * time the model is out and kept as raw RGBA in portraits/ next to
 * characters.conf. */
enum { BANNER_W = 472, BANNER_H = 100, HEAD_W = 170 };

static void portrait_path(const struct own *o, char *out, int size)
{
    char conf[512];
    mods_conf_path(conf, sizeof conf);
    char *slash = strrchr(conf, '/');
    if (slash) *slash = 0;
    snprintf(out, size, "%s/portraits", conf);
    CreateDirectoryA(out, NULL);
    snprintf(out, size, "%s/portraits/%s.rgba", conf, o->banner + 6);
}

/* white text on black, as large as fits; read as coverage */
static uint8_t *draw_name(const char *name, int left, int right)
{
    static uint8_t cover[BANNER_W * BANNER_H];
    BITMAPINFO bi = { .bmiHeader = { sizeof bi.bmiHeader, BANNER_W, BANNER_H, 1, 32, BI_RGB } }; /* bottom up, as Unity */
    uint32_t *bits = NULL;
    WCHAR text[128];
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    memset(cover, 0, sizeof cover);
    if (!bmp) {
        DeleteDC(dc);
        return cover;
    }
    HGDIOBJ old = SelectObject(dc, bmp);
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    utf8_to_wide(name, text, 128);
    for (int px = 46; px >= 18; px -= 4) {
        HFONT font = CreateFontW(-px, 0, 0, 0, FW_BLACK, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Noto Sans");
        HGDIOBJ was = SelectObject(dc, font);
        RECT need = { 0, 0, right - left, 0 }, r = { left, 0, right, BANNER_H };
        int flags = DT_CENTER | DT_NOPREFIX | (px <= 30 ? DT_WORDBREAK : DT_SINGLELINE);
        DrawTextW(dc, text, -1, &need, flags | DT_CALCRECT);
        int fits = need.right <= right - left && need.bottom <= BANNER_H - 8;
        if (fits || px == 18) {
            r.top = (BANNER_H - need.bottom) / 2;
            DrawTextW(dc, text, -1, &r, flags | DT_END_ELLIPSIS);
        }
        SelectObject(dc, was);
        DeleteObject(font);
        if (fits) break;
    }
    GdiFlush();
    for (int i = 0; i < BANNER_W * BANNER_H; ++i) cover[i] = (uint8_t)(bits[i] >> 8);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    return cover;
}

static void own_draw_banner(struct own *o, const char *name)
{
    static const char *const sig[] = { "System.Int32", "System.Int32", "UnityEngine.TextureFormat", "System.Boolean" };
    static const char *const raw[] = { "System.IntPtr", "System.Int32" };
    static uint8_t px[BANNER_H][BANNER_W][4], head[BANNER_H][HEAD_W][4];
    char path[600];
    portrait_path(o, path, sizeof path);
    FILE *f = fopen(path, "rb");
    int have = f && fread(head, sizeof head, 1, f) == 1;
    if (f) fclose(f);

    /* the plate takes its colour from the hair: the upper half of the picture */
    float sum[3] = { 0 }, n = 0, plate[3] = { 0.36f, 0.37f, 0.36f };
    for (int y = BANNER_H / 2; have && y < BANNER_H; ++y)
        for (int x = 0; x < HEAD_W; ++x)
            if (head[y][x][3] > 200) {
                for (int c = 0; c < 3; ++c) sum[c] += head[y][x][c] / 255.0f;
                n += 1;
            }
    if (n > 0) {
        float grey = (sum[0] + sum[1] + sum[2]) / 3;
        for (int c = 0; c < 3; ++c) {
            float v = (grey + (sum[c] - grey) * 1.6f) / (grey > 0 ? grey : 1) * 0.36f;
            plate[c] = v < 0.08f ? 0.08f : v > 0.7f ? 0.7f : v;
        }
    }
    uint8_t *text = draw_name(name, have ? HEAD_W + 6 : 14, BANNER_W - 14);
    for (int y = 0; y < BANNER_H; ++y)
        for (int x = 0; x < BANNER_W; ++x) {
            float light = 0.85f + 0.45f * y / BANNER_H, a = have && x < HEAD_W ? head[y][x][3] / 255.0f : 0;
            float shade = y + 2 < BANNER_H && x >= 2 ? text[(y + 2) * BANNER_W + x - 2] / 255.0f * 0.45f : 0;
            float ink = text[y * BANNER_W + x] / 255.0f;
            for (int c = 0; c < 3; ++c) {
                float v = plate[c] * light;
                v = v * (1 - a) + (a > 0 ? head[y][x][c] / 255.0f : 0) * a;
                v *= 1 - shade;
                v = v * (1 - ink) + ink;
                px[y][x][c] = (uint8_t)((v > 1 ? 1 : v) * 255);
            }
            px[y][x][3] = 255;
        }

    void *k = find_class("UnityEngine", "Texture2D");
    if (!o->texture) {
        int w = BANNER_W, h = BANNER_H, rgba = 4;
        uint8_t mips = 0;
        void *a[] = { &w, &h, &rgba, &mips }, *t[] = { il_string_new(o->banner) };
        o->texture = hold(il_object_new(k));
        invoke(method_typed(k, ".ctor", 4, sig), o->texture, a);
        invoke(method(ui.object, "set_name", 1), o->texture, t);
    }
    void *bytes = px;
    int size = sizeof px;
    void *b[] = { &bytes, &size };
    invoke(method_typed(k, "LoadRawTextureData", 2, raw), o->texture, b);
    invoke(method_typed(k, "Apply", 0, NULL), o->texture, NULL);
}

static int own_fail(struct own *o, const char *why)
{
    snprintf(o->error, sizeof o->error, "%s", why);
    o->state = OWN_FAILED;
    o->wanted = 0;
    logf_("own: %s: %s", o->file, why);
    return 0;
}

/* instance: the Vrm10Instance UniVRM made. It stays in the workshop and owns
 * the meshes and textures; the prefab is made of a copy of it. */
static int own_build(struct own *o, struct pin *p, void *instance)
{
    void *animator = find_class("UnityEngine", "Animator"), *transform = find_class("UnityEngine", "Transform");
    void *vrm10 = find_class("UniVRM10", "Vrm10Instance"), *humanoid = find_class("UniHumanoid", "Humanoid");
    set_parent(transform_of(instance), workshop(), 0);
    void *base = instantiate(p->prefab, workshop());
    void *vrm = instantiate(object_of(instance), workshop());
    if (!base || !vrm) return own_fail(o, "The game could not copy it.");
    hold(base);
    hold(vrm);
    void *ba = get_component(base, animator), *va = get_component(vrm, animator);
    void *avatar = va ? invoke(method(animator, "get_avatar", 0), va, NULL) : NULL;
    if (!ba || !avatar) return own_fail(o, "The model has no humanoid skeleton.");
    void *bt = transform_of(ba), *vt = transform_of(va);

    struct move *mv = calloc(1, sizeof *mv);
    if (!mv) return own_fail(o, "Out of memory.");
    int nb = bones_of(ba, mv->from), nv = bones_of(va, mv->to);
    void *hs = invoke(method(animator, "get_humanScale", 0), ba, NULL), *vs = invoke(method(animator, "get_humanScale", 0), va, NULL);
    float theirs = hs ? *(float *)il_object_unbox(hs) : 0, ours = vs ? *(float *)il_object_unbox(vs) : 0;
    mv->scale = theirs > 0.01f && ours > 0.01f ? ours / theirs : 1;

    dress(va, ba);
    undress(ba);
    /* UniVRM's component that frees the meshes; the original has one too */
    void *owner = find_class("UniGLTF", "RuntimeGltfInstance");
    destroy_now(owner ? get_component(vrm, owner) : NULL);

    void *cs = children_of_type(ba, find_class("UnityEngine", "Collider"));
    for (uintptr_t i = 0; i < array_len(cs); ++i) move_part(mv, transform_of(array_item(cs, i)));
    void *chara = find_class("DesktopMate.Sdk.Character", "CharaData");
    void *cd = chara ? get_component(base, chara) : NULL;
    if (cd) remap_chara(mv, cd);

    /* the avatar finds its bones by their path below the Animator */
    int kids = unbox_int(invoke(method(transform, "get_childCount", 0), vt, NULL));
    void *kid[128];
    if (kids > 128) kids = 128;
    for (int i = 0; i < kids; ++i) {
        void *a[] = { &i };
        kid[i] = hold(invoke(method(transform, "GetChild", 1), vt, a));
    }
    for (int i = 0; i < kids; ++i) set_parent(kid[i], bt, 0);
    static const char *const fields[] = { "Vrm", "SpringBone", "UpdateType", "LookAtTargetType" };
    void *src = get_component(vrm, vrm10), *dst = add_component(base, vrm10);
    if (src && dst) copy_fields(src, dst, fields, 4);
    src = get_component(vrm, humanoid);
    dst = src ? get_component(base, humanoid) : NULL; /* added along with Vrm10Instance */
    if (src && !dst) dst = add_component(base, humanoid);
    if (dst) copy_fields(src, dst, NULL, 0);
    void *aa[] = { avatar };
    invoke(method(animator, "set_avatar", 1), ba, aa);
    hold(avatar);

    /* tells the copies the game makes of it apart */
    char mark[300];
    snprintf(mark, sizeof mark, "linux-mod:%s", o->file);
    void *tag = new_game_object(mark);
    if (tag) set_parent(invoke(method(find_class("UnityEngine", "GameObject"), "get_transform", 0), tag, NULL), bt, 0);
    destroy(vrm);
    logf_("own: %s built on %s: bones %d/%d, scale %.2f, %d parts moved, %d bones named", o->file, o->base, nv, nb,
          mv->scale, mv->moved, mv->remapped);
    free(mv);
    o->prefab = base;
    return 1;
}

static int own_load_model(struct own *o, const char *path)
{
    void *vrm10 = find_class("UniVRM10", "Vrm10");
    /* UniVRM's own choice is its URP one, whose shader is not in the game;
       MToon10 of the built-in pipeline is */
    void *gc = find_class("UniVRM10", "BuiltInVrm10MaterialDescriptorGenerator"), *gen = gc ? hold(il_object_new(gc)) : NULL;
    if (!vrm10 || !gen) return own_fail(o, "This version of the game has no VRM loader.");
    invoke(method(gc, ".ctor", 0), gen, NULL);
    /* by parameter type: their number changed between game versions */
    void *m = NULL, *iter = NULL, *x;
    while ((x = il_class_get_methods(vrm10, &iter)))
        if (!strcmp(il_method_get_name(x), "LoadPathAsync")) m = x;
    uint8_t yes = 1, no = 0;
    int rig = 0, bools = 0;
    uint64_t token = 0;
    void *a[16] = { 0 };
    uint32_t n = m ? il_method_get_param_count(m) : 0;
    if (!n || n > 16) return own_fail(o, "This version of the game loads VRM files differently.");
    for (uint32_t i = 0; i < n; ++i) {
        const char *tn = param_name(m, i);
        void *pt = il_method_get_param(m, i), *pk = NULL;
        (void)pt;
        if (!strcmp(tn, "System.String")) a[i] = il_string_new(path);
        else if (!strcmp(tn, "System.Boolean")) a[i] = bools++ ? &no : &yes; /* VRM 0.x too; meshes hidden */
        else if (strstr(tn, "ControlRigGenerationOption")) a[i] = &rig;
        else if (strstr(tn, "CancellationToken")) a[i] = &token;
        else if ((pk = find_quiet(tn)) && il_class_get_method_from_name(pk, "GetGltfDefault", 1)) a[i] = gen;
    }
    o->task = hold(invoke(m, NULL, a));
    return o->task ? 1 : own_fail(o, "The game did not start loading it.");
}

/* Makes the entry in the game's list, or fits it to another base. An entry
 * never leaves the list, the game's menu does not expect that. */
static int own_register(struct own *o, const char *base_id, const char *name)
{
    void *base = game_info(base_id);
    if (!base) return own_fail(o, "Its base character is not in the game.");
    int why = game_can_load(base, NULL);
    if (why) return own_fail(o, why == 1 ? "Its base character is not licensed." : "The game cannot load its base character.");
    const char *tail = strrchr(base_id, '/');
    char id[200], stem[48];
    int n = 0;
    uint32_t h = 2166136261u;
    for (const char *c = o->file; *c; ++c) {
        h = (h ^ (uint8_t)*c) * 16777619u;
        if (n < 32 && isalnum((unsigned char)*c)) stem[n++] = *c;
    }
    snprintf(stem + n, sizeof stem - n, "-%08x", (unsigned)h);
    snprintf(o->banner, sizeof o->banner, "linux-%s", stem);
    snprintf(id, sizeof id, "%s/../%s", o->banner, tail ? tail + 1 : base_id);
    own_draw_banner(o, name);
    void *k = il_object_get_class(base), *info = o->info ? o->info : hold(il_object_new(k)), *iter = NULL, *f;
    copy_into(info, base);
    while ((f = il_class_get_fields(k, &iter))) {
        const char *tn = type_name(il_field_get_type(f));
        if (!strcmp(tn, "System.String")) il_field_set_value(info, f, il_string_new(id));
        if (!strcmp(tn, "UnityEngine.Texture2D")) il_field_set_value(info, f, o->texture);
    }
    if (!o->info) {
        int at = 0;
        void *a[] = { &at, info };
        invoke(method(il_object_get_class(g_game.list), "Insert", 2), g_game.list, a);
        o->info = info;
    }
    if (o->prefab) destroy(o->prefab);
    o->prefab = NULL;
    o->error[0] = 0;
    o->state = OWN_IDLE;
    snprintf(o->base, sizeof o->base, "%s", base_id);
    return 1;
}

/* The game saves which character is in which slot, and at its next start it
 * expects every one of them in its list. Ours are not in it that early, or at
 * all without this patch, and it would stop halfway. So the slot is saved with
 * the base's name: she comes back at the start and the custom character takes
 * over from her. Its place and size are saved apart, under its own id. */
static struct own *own_for(const struct mod *m);
struct unitask { void *source; int64_t token; };
typedef struct unitask (*save_slots_t)(void *self, void *slots, void *method);
static save_slots_t g_save_slots;
static int g_restored; /* those that were out last time have been called */

static struct unitask save_slots(void *self, void *slots, void *mi)
{
    struct unitask r = g_save_slots(self, slots, mi);
    void *prefs = find_class("UnityEngine", "PlayerPrefs");
    char id[200];
    int n = (int)array_len(slots), ours = 0;
    for (g_nout = 0; g_nout < n && g_nout < 16; ++g_nout)
        to_ascii(call(array_item(slots, g_nout), "get_Identifier", 0, NULL), g_out[g_nout], sizeof g_out[0]);
    for (int i = 0; i < MAX_MODS; ++i) {
        struct own *o = &g_own[i]; /* deleted ones may still be out */
        struct mod *m = NULL;
        if (!o->info) continue;
        for (int j = 0; j < g_nmods; ++j)
            if (!strcmp(g_mods[j].file, o->file)) m = &g_mods[j];
        if (m && g_restored && !o->wanted) m->on = 0; /* else still on its way */
        for (int j = 0; j < n; ++j) {
            char slot[80], key[40];
            to_ascii(call(array_item(slots, j), "get_Identifier", 0, NULL), id, sizeof id);
            snprintf(slot, sizeof slot, "Release/%s/", o->banner);
            if (strncmp(id, slot, strlen(slot))) continue;
            snprintf(key, sizeof key, "CharacterSlot/%d", j);
            void *a[] = { il_string_new(key), il_string_new(o->base) };
            invoke(method(prefs, "SetString", 2), NULL, a);
            if (m) m->on = 1;
            ++ours;
        }
    }
    if (ours) invoke(method(prefs, "Save", 0), NULL, NULL);
    mods_save();
    return r;
}

/* An interface call takes the function from the object's class, where it stands
 * next to its MethodInfo; that begins with the function too. */
static int guard_saves(void *store, const char *save)
{
    void *k = store ? il_object_get_class(store) : NULL, *m = k ? il_class_get_method_from_name(k, save, 1) : NULL;
    if (!m) {
        logf_("game: nothing saves the slots");
        return 0;
    }
    void **p = k;
    for (int i = 0; i < 400 && !IsBadReadPtr(p + i, 16); ++i) {
        DWORD old;
        if (p[i + 1] != m || p[i] != *(void **)m) continue;
        if (!VirtualProtect(p + i, sizeof *p, PAGE_READWRITE, &old)) break;
        g_save_slots = (save_slots_t)p[i];
        p[i] = (void *)save_slots;
        VirtualProtect(p + i, sizeof *p, old, &old);
        logf_("game: slots are saved through us");
        return 1;
    }
    logf_("game: %s is not in its class", save);
    return 0;
}

static void own_tick(void)
{
    if (!g_game.state) game_find();
    if (g_game.state != 1) return;
    for (int i = 0; i < MAX_MODS; ++i) {
        struct own *o = &g_own[i];
        if (o->state != OWN_BASE && o->state != OWN_MODEL) continue;
        struct pin *p = pin_base(o->base);
        int r = pin_ready(p);
        if (r < 0) {
            if (p) memset(p, 0, sizeof *p); /* the next click tries again */
            own_fail(o, "The game cannot load its base character.");
        }
        if (r <= 0) return; /* one at a time */
        if (o->state == OWN_BASE) {
            char path[800];
            if (!own_path(o, path, sizeof path)) own_fail(o, "The file is gone.");
            else if (own_load_model(o, path)) o->state = OWN_MODEL;
            return;
        }
        void *k = il_object_get_class(o->task);
        void *done = invoke(method(k, "get_IsCompleted", 0), o->task, NULL);
        if (!done || !*(uint8_t *)il_object_unbox(done)) return;
        void *bad = invoke(method(k, "get_IsFaulted", 0), o->task, NULL);
        if (bad && *(uint8_t *)il_object_unbox(bad)) {
            char text[1024];
            void *ex = invoke(method(k, "get_Exception", 0), o->task, NULL);
            to_ascii(ex ? invoke(method(il_object_get_class(ex), "ToString", 0), ex, NULL) : NULL, text, sizeof text);
            logf_("own: %s: %s", o->file, text);
            own_fail(o, strstr(text, "Shader") ? "It uses a material this game has no shader for." : "The game cannot read this file as a VRM model.");
            return;
        }
        void *instance = hold(invoke(method(k, "get_Result", 0), o->task, NULL));
        o->task = NULL;
        if (!instance) {
            own_fail(o, "The game cannot read this file as a VRM model.");
        } else if (own_build(o, p, instance)) {
            cache_put(o->info, hold(new_content(il_object_get_class(p->content), o->prefab)));
            o->state = OWN_READY;
            o->since = GetTickCount();
            o->tries = 0;
        }
        return;
    }
}

static struct own *own_for(const struct mod *m)
{
    struct own *o = NULL;
    for (int i = 0; i < MAX_MODS; ++i) {
        if (!strcmp(g_own[i].file, m->file)) return &g_own[i];
        if (!g_own[i].file[0] && !o) o = &g_own[i];
    }
    if (o) {
        memset(o, 0, sizeof *o);
        snprintf(o->file, sizeof o->file, "%s", m->file);
    }
    return o;
}

/* The copies on the screen, by the tag own_build left in them. */
static void live_tick(void)
{
    static DWORD last;
    if (g_game.state != 1 || GetTickCount() - last < 400) return;
    last = GetTickCount();
    void *vrm10 = find_class("UniVRM10", "Vrm10Instance"), *transform = find_class("UnityEngine", "Transform");
    int none = 0;
    void *fa[] = { class_object(vrm10), &none };
    void *all = invoke(ui.find_objects, NULL, fa); /* active ones: not the prefabs */
    for (int i = 0; i < MAX_LIVE; ++i) {
        struct live *w = &g_live[i];
        if (!w->file[0] || alive(w->instance)) continue;
        for (int h = 0; h < w->nhandles; ++h) il_gchandle_free(w->handles[h]);
        logf_("own: %s left", w->file);
        memset(w, 0, sizeof *w);
    }
    for (uintptr_t i = 0; i < array_len(all); ++i) {
        void *x = array_item(all, i), *t = transform_of(x);
        struct live *slot = NULL;
        int known = 0;
        for (int j = 0; j < MAX_LIVE; ++j) {
            known |= g_live[j].file[0] && same(g_live[j].instance, x);
            if (!g_live[j].file[0] && !slot) slot = &g_live[j];
        }
        for (int j = 0; !known && slot && j < g_nmods; ++j) {
            char tag[300];
            snprintf(tag, sizeof tag, "linux-mod:%s", g_mods[j].file);
            void *a[] = { il_string_new(tag) };
            if (!alive(invoke(method(transform, "Find", 1), t, a))) continue;
            snprintf(slot->file, sizeof slot->file, "%s", g_mods[j].file);
            slot->instance = keep(slot, x);
            slot->her = keep(slot, get_component(object_of(x), find_class("UnityEngine", "Animator")));
            slot->since = GetTickCount();
            logf_("own: %s is out", slot->file);
            face_setup(slot);
            break;
        }
    }
}

/* A camera of our own in front of her head draws into a texture for a few
 * frames, then the texture is read back. */
static void portrait_tick(void)
{
    static void *cam_object, *cam, *target;
    static struct own *of;
    static DWORD since;
    static const char *const size3[] = { "System.Int32", "System.Int32", "System.Int32" };
    void *kcam = find_class("UnityEngine", "Camera"), *krt = find_class("UnityEngine", "RenderTexture");
    void *ktex = find_class("UnityEngine", "Texture2D"), *anim = find_class("UnityEngine", "Animator");
    if (cam_object) {
        if (GetTickCount() - since < 80) return;
        static uint8_t head[BANNER_H][HEAD_W][4];
        int w = HEAD_W, h = BANNER_H, rgba = 4, zero = 0, solid = 0;
        uint8_t mips = 0;
        static const char *const sig[] = { "System.Int32", "System.Int32", "UnityEngine.TextureFormat", "System.Boolean" };
        void *t = il_object_new(ktex), *a[] = { &w, &h, &rgba, &mips }, *on[] = { target }, *off[] = { NULL };
        uint32_t handle = il_gchandle_new(t, 0);
        invoke(method_typed(ktex, ".ctor", 4, sig), t, a);
        float rect[4] = { 0, 0, HEAD_W, BANNER_H };
        void *b[] = { rect, &zero, &zero };
        invoke(method(krt, "set_active", 1), NULL, on);
        invoke(method(ktex, "ReadPixels", 3), t, b);
        invoke(method(krt, "set_active", 1), NULL, off);
        void *data = invoke(method_typed(ktex, "GetRawTextureData", 0, NULL), t, NULL);
        if (array_len(data) == sizeof head) memcpy(head, (char *)data + 0x20, sizeof head);
        for (int i = 0; i < HEAD_W * BANNER_H; ++i) solid += head[i / HEAD_W][i % HEAD_W][3] > 200;
        if (array_len(data) == sizeof head && solid > HEAD_W * BANNER_H / 12) {
            char path[600];
            portrait_path(of, path, sizeof path);
            FILE *f = fopen(path, "wb");
            if (f) {
                fwrite(head, sizeof head, 1, f);
                fclose(f);
            }
            for (int i = 0; i < g_nmods; ++i)
                if (!strcmp(g_mods[i].file, of->file)) own_draw_banner(of, g_mods[i].name);
        }
        logf_("own: portrait of %s, %d of %d pixels", of->file, solid, HEAD_W * BANNER_H);
        invoke(method(kcam, "set_targetTexture", 1), cam, off);
        destroy(cam_object);
        destroy(target);
        destroy(t);
        il_gchandle_free(handle);
        cam_object = NULL;
        return;
    }
    for (int i = 0; i < MAX_LIVE; ++i) {
        struct live *w = &g_live[i];
        if (!w->file[0] || w->photographed || GetTickCount() - w->since < 5000) continue;
        /* not mid-blink, if there is a choice */
        if (!w->calm && GetTickCount() - w->since < 60000) continue;
        of = NULL;
        for (int j = 0; j < MAX_MODS; ++j)
            if (!strcmp(g_own[j].file, w->file)) of = &g_own[j];
        if (of && of->standin) { /* her base may stand in the same place */
            w->since = GetTickCount();
            continue;
        }
        w->photographed = 1;
        char path[600];
        if (!of) continue;
        portrait_path(of, path, sizeof path);
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) continue;

        int bone = 10, foot = 5; /* Head, LeftFoot */
        void *ha[] = { &bone }, *fa[] = { &foot };
        void *head = invoke(method(anim, "GetBoneTransform", 1), w->her, ha);
        void *low = invoke(method(anim, "GetBoneTransform", 1), w->her, fa);
        float p[3], q[3], fwd[3];
        if (!head || !low || !get_vec(head, "get_position", p, 3) || !get_vec(low, "get_position", q, 3) ||
            !get_vec(transform_of(w->her), "get_forward", fwd, 3))
            continue;
        float up[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] };
        float tall = up[1] > 0 ? up[1] : -up[1];
        float half = tall * 0.125f, clear[4] = { 0 }, front = tall * 0.7f, behind = tall * 1.4f;
        float at[3] = { p[0] + fwd[0] * tall, p[1] + tall * 0.05f, p[2] + fwd[2] * tall };
        int width = HEAD_W, height = BANNER_H, depth = 24, flags = 2 /* SolidColor */;
        int layers = 0;
        void *rs = children_of_type(w->her, find_class("UnityEngine", "SkinnedMeshRenderer"));
        for (uintptr_t j = 0; j < array_len(rs); ++j)
            layers |= 1 << unbox_int(invoke(method(find_class("UnityEngine", "GameObject"), "get_layer", 0), object_of(array_item(rs, j)), NULL));
        uint8_t yes = 1;
        void *ta[] = { &width, &height, &depth };
        target = hold(il_object_new(krt));
        invoke(method_typed(krt, ".ctor", 3, size3), target, ta);
        cam_object = hold(new_game_object("linux-portrait"));
        cam = hold(add_component(cam_object, kcam));
        void *t = transform_of(cam);
        set_vec(t, "set_position", at);
        float back[3] = { -fwd[0], 0, -fwd[2] };
        set_vec(t, "set_forward", back);
        struct { const char *name; void *v; } set[] = {
            { "set_orthographic", &yes }, { "set_orthographicSize", &half }, { "set_nearClipPlane", &front },
            { "set_farClipPlane", &behind }, { "set_clearFlags", &flags }, { "set_backgroundColor", clear },
            { "set_cullingMask", &layers }, { "set_targetTexture", target },
        };
        for (int j = 0; j < 8; ++j) {
            void *a[] = { set[j].v };
            invoke(method(kcam, set[j].name, 1), cam, a);
        }
        set_parent(t, head, 1); /* she keeps moving */
        since = GetTickCount();
        return;
    }
}

static int is_live(const struct mod *m)
{
    for (int i = 0; i < MAX_LIVE; ++i)
        if (!strcmp(g_live[i].file, m->file)) return 1;
    return 0;
}

/* The game's character list: the banner of each slot is named after the
 * character ("1stPLACE_IA"), its button brings the character out. */
#define MAX_CHARS 128
static char g_chars[MAX_CHARS][128];
static void *g_char_buttons[MAX_CHARS];
static uint32_t g_char_handles[MAX_CHARS];
static int g_nchars;

/* the banner texture's name: from the inline style the game sets in code,
 * or from the resolved style once the menu has been shown */
static void banner_name(void *e, char *out, int size)
{
    static void *resolved_bg;
    if (!resolved_bg)
        resolved_bg = il_class_get_method_from_name(ui.element, "UnityEngine.UIElements.IResolvedStyle.get_backgroundImage", 0);
    out[0] = 0;
    void *st = invoke(ui.get_style, e, NULL);
    void *m = st ? il_class_get_method_from_name(il_object_get_class(st), "get_backgroundImage", 0) : NULL;
    if (st && !m) m = il_class_get_method_from_name(il_object_get_class(st), "UnityEngine.UIElements.IStyle.get_backgroundImage", 0);
    for (int pass = 0; pass < 2 && !out[0]; ++pass) {
        void *r = pass ? (resolved_bg ? invoke(resolved_bg, e, NULL) : NULL) : (m ? invoke(m, st, NULL) : NULL);
        /* Background: texture, sprite, render texture, vector image (StyleBackground starts with it) */
        void **bg = r ? il_object_unbox(r) : NULL;
        for (int j = 0; bg && j < 4 && !out[0]; ++j)
            if (bg[j]) to_ascii(invoke(method(ui.object, "get_name", 0), bg[j], NULL), out, size);
    }
}

static void scan_characters(void *slots)
{
    int n = 0;
    for (int i = 0, c = unbox_int(invoke(ui.child_count, slots, NULL)); i < c && n < MAX_CHARS; ++i) {
        void *slot = element_at(slots, i);
        void *main = unbox_int(invoke(ui.child_count, slot, NULL)) ? element_at(slot, 0) : NULL;
        char name[96] = "";
        if (main) banner_name(main, name, sizeof name);
        if (!name[0]) continue;
        if (g_char_handles[n]) il_gchandle_free(g_char_handles[n]);
        snprintf(g_chars[n], sizeof g_chars[0], "Release/%s", name);
        g_char_handles[n] = il_gchandle_new(main, 0);
        g_char_buttons[n++] = main;
    }
    g_nchars = n;
}

/* by the id of a character, or "Release/" and the banner of one of ours */
static int is_out(const char *id)
{
    size_t n = strlen(id);
    for (int i = 0; i < g_nout; ++i)
        if (!strncmp(g_out[i], id, n) && (!g_out[i][n] || g_out[i][n] == '/')) return 1;
    return 0;
}

static void bring_out(const char *id)
{
    void *button = find_class("UnityEngine.UIElements", "Button");
    void *clickable = find_class("UnityEngine.UIElements", "Clickable");
    for (int i = 0; i < g_nchars; ++i) {
        if (strcmp(g_chars[i], id)) continue;
        void *c = invoke(method(button, "get_clickable", 0), g_char_buttons[i], NULL);
        void *a[] = { NULL };
        if (c) invoke(method(clickable, "Invoke", 1), c, a);
        logf_("mods: brought out %s", id);
        return;
    }
    logf_("mods: no slot for %s", id);
}

static void hide_input(void *toggle)
{
    void *mark = find_element(toggle, "unity-checkmark", 0);
    void *box = mark ? invoke(ui.get_parent, mark, NULL) : NULL;
    if (box) style_enum(box, "display", 1);
}

static void no_spacing(void *e)
{
    static const char *sides[] = { "Top", "Right", "Bottom", "Left" };
    char n[32];
    for (int i = 0; i < 4; ++i) {
        snprintf(n, sizeof n, "margin%s", sides[i]);
        style_px(e, n, 0);
        snprintf(n, sizeof n, "padding%s", sides[i]);
        style_px(e, n, 0);
    }
}

static void *new_label(const char *text, float size, int bold, float alpha)
{
    void *l = new_element(ui.label, text, NULL, NULL);
    label_style(l, size, bold, alpha);
    no_spacing(l);
    style_enum(l, "unityTextAlign", 4); /* MiddleCenter */
    return l;
}

static void set_text(void *label, const char *text)
{
    void *a[] = { il_string_new(text) };
    invoke(method(ui.label, "set_text", 1), label, a);
}

/* ---- custom characters in the menu ---- */

static void *g_add_slot, *g_add_card;
static void *g_vrm_box, *g_vrm_pick, *g_vrm_name, *g_vrm_base, *g_vrm_delete, *g_vrm_delete_label;
static int g_vrm_at, g_vrm_armed, g_vrm_stale;

static int toggled(void *t)
{
    void *r = t ? invoke(method(ui.toggle, "get_value", 0), t, NULL) : NULL;
    return r && *(uint8_t *)il_object_unbox(r);
}

static void set_toggle(void *t, int v)
{
    uint8_t b = (uint8_t)v;
    void *a[] = { &b };
    invoke(method(ui.toggle, "SetValueWithoutNotify", 1), t, a);
}

/* a white pill with dark text, like the buttons of the first menu page */
static void *add_pill(void *parent, const char *name, const char *caption, float height, void **label)
{
    static const char *const corners[] = { "TopLeft", "TopRight", "BottomRight", "BottomLeft" };
    static const char *const sides[] = { "Top", "Right", "Bottom", "Left" };
    char n[64];
    void *t = new_element(ui.toggle, NULL, "unity-base-field--no-label", name);
    hide_input(t);
    no_spacing(t);
    for (int i = 0; i < 4; ++i) {
        snprintf(n, sizeof n, "border%sWidth", sides[i]);
        style_float(t, n, 1);
        snprintf(n, sizeof n, "border%sColor", sides[i]);
        style_color(t, n, 0.8f, 0.8f, 0.8f, 1);
        snprintf(n, sizeof n, "border%sRadius", corners[i]);
        style_px(t, n, height / 2);
    }
    style_color(t, "backgroundColor", 1, 1, 1, 1);
    style_px(t, "height", height);
    style_enum(t, "justifyContent", 1); /* Center */
    style_enum(t, "alignItems", 2);     /* Center */
    void *l = new_label(caption, 14, 0, 1);
    style_color(l, "color", 0.30f, 0.31f, 0.29f, 1);
    add_child(t, l);
    if (label) *label = l;
    add_child(parent, t);
    il_gchandle_new(t, 0);
    return t;
}

static void click_mod(int i)
{
    struct mod *m = &g_mods[i];
    struct own *o = own_for(m);
    if (!o || !o->info) return;
    char slot[80];
    if (o->state == OWN_READY) {
        snprintf(slot, sizeof slot, "Release/%s", o->banner);
        bring_out(slot); /* its own slot; a second click dismisses it */
        return;
    }
    o->wanted = !o->wanted;
    if (o->state == OWN_IDLE || o->state == OWN_FAILED) {
        o->state = OWN_BASE;
        o->wanted = 1;
        o->error[0] = 0;
    }
    logf_("mods: %s %s", m->name, o->wanted ? "on" : "off");
}

/* the element's rectangle inside its parent */
static int get_rect(void *e, float *r)
{
    void *b = invoke(method(ui.element, "get_layout", 0), e, NULL);
    if (b) memcpy(r, il_object_unbox(b), 4 * sizeof *r);
    return b && r[2] > 1 && r[3] > 1;
}

/* A slot of ours whose model is not loaded yet: the game would load the base
 * character for it. Until the model is there, our element over the button
 * takes the click. The spinner and the label that says why a character
 * cannot be used are the game's. */
static void covers_tick(void *slots)
{
    static char names[MAX_CHARS + MAX_MODS][96];
    int count = unbox_int(invoke(ui.child_count, slots, NULL)), next = 0;
    if (count > MAX_CHARS + MAX_MODS) count = MAX_CHARS + MAX_MODS;
    for (int i = 0; i < count; ++i) banner_name(element_at(element_at(slots, i), 0), names[i], sizeof names[i]);
    /* The game puts new entries last, behind some fifty others. Ours go on
       top, below the characters that are out. */
    for (int pass = 0; pass < 2; ++pass)
        for (int i = next; i < count; ++i) {
            char id[110], name[96];
            snprintf(id, sizeof id, "Release/%s", names[i]);
            if (pass ? strncmp(names[i], "linux-", 6) != 0 : !is_out(id)) continue;
            if (i != next) {
                void *a[] = { &next, element_at(slots, i) };
                invoke(method(ui.element, "Insert", 2), slots, a);
                memcpy(name, names[i], sizeof name);
                memmove(names[next + 1], names[next], (size_t)(i - next) * sizeof names[0]);
                memcpy(names[next], name, sizeof name);
            }
            ++next;
        }
    for (int i = 0; i < count; ++i) {
        void *slot = element_at(slots, i), *main = element_at(slot, 0), *cover = find_element(slot, "linux-cover", 0);
        const char *name = names[i];
        struct own *o = NULL;
        for (int j = 0; j < MAX_MODS && !o; ++j)
            if (g_own[j].info && !strcmp(g_own[j].banner, name)) o = &g_own[j];
        if (o) style_enum(slot, "display", o->gone ? 1 : 0);
        int busy = o && (o->state == OWN_BASE || o->state == OWN_MODEL || (o->state == OWN_READY && o->wanted));
        int need = o && o->state != OWN_READY;
        void *shade = element_at(slot, 2), *reason = element_at(shade, 0), *spinner = element_at(slot, 4);
        if (cover && !need) {
            invoke(method(ui.element, "RemoveFromHierarchy", 0), cover, NULL);
            style_unset(spinner, "display");
            style_unset(shade, "display");
            style_unset(shade, "backgroundColor");
        }
        if (!need) continue;
        float r[4];
        if (!cover) {
            if (!get_rect(main, r)) continue;
            cover = new_element(ui.toggle, NULL, "unity-base-field--no-label", "linux-cover");
            hide_input(cover);
            no_spacing(cover);
            style_enum(cover, "position", 1); /* Absolute */
            style_px(cover, "left", r[0]);
            style_px(cover, "top", r[1]);
            style_px(cover, "width", r[2]);
            style_px(cover, "height", r[3]);
            int below_gear = 3;
            void *a[] = { &below_gear, cover };
            invoke(method(ui.element, "Insert", 2), slot, a);
            spinner = element_at(slot, 5);
        } else {
            spinner = element_at(slot, 5);
            if (toggled(cover)) {
                set_toggle(cover, 0);
                for (int j = 0; j < g_nmods; ++j)
                    if (!strcmp(g_mods[j].file, o->file)) click_mod(j);
            }
        }
        style_enum(spinner, "display", busy ? 0 : 1);
        style_enum(shade, "display", o->state == OWN_FAILED ? 0 : 1);
        if (o->state != OWN_FAILED) continue;
        style_color(shade, "backgroundColor", 0.12f, 0.12f, 0.12f, 0.9f);
        set_text(reason, o->error);
    }
}

static void build_add_slot(void *slots)
{
    void *parent = invoke(ui.get_parent, slots, NULL);
    if (!parent) return;
    void *ia[] = { slots };
    int at = unbox_int(invoke(method(ui.element, "IndexOf", 1), parent, ia));
    void *box = new_element(ui.element, NULL, NULL, "linux-mods");
    /* the game's list keeps 16 px on the left for the check icon */
    style_px(box, "paddingLeft", 17);
    style_px(box, "paddingRight", 15);
    style_px(box, "paddingTop", 8);
    style_px(box, "paddingBottom", 8);
    g_add_card = add_pill(box, "linux-mods-add", "+  Add a VRM model", 30, NULL);
    void *a[] = { &at, box };
    invoke(method(ui.element, "Insert", 2), parent, a);
    il_gchandle_new(box, 0);
    g_add_slot = box;
}

static void *new_dropdown(void *parent, const char *name)
{
    void *dd = find_class("UnityEngine.UIElements", "DropdownField");
    void *e = new_element(dd, NULL, "unity-base-field--no-label menu-dropdown", name);
    add_child(parent, e);
    il_gchandle_new(e, 0);
    return e;
}

static void set_choices(void *dropdown, const char (*names)[128], int n, int at)
{
    /* a List<string>, made from the class of the game's own dropdown list */
    void *dd = find_class("UnityEngine.UIElements", "DropdownField"), *other = find_in_documents("graphic-dropdown");
    void *like = other ? invoke(method(dd, "get_choices", 0), other, NULL) : NULL;
    void *list = like ? il_object_new(il_object_get_class(like)) : NULL;
    if (!list) return;
    invoke(method(il_object_get_class(like), ".ctor", 0), list, NULL);
    for (int i = 0; i < n; ++i) {
        void *a[] = { il_string_new(names[i]) };
        invoke(method(il_object_get_class(list), "Add", 1), list, a);
    }
    void *a[] = { list }, *b[] = { il_string_new(at >= 0 && at < n ? names[at] : "") };
    invoke(method(dd, "set_choices", 1), dropdown, a);
    invoke(method(dd, "SetValueWithoutNotify", 1), dropdown, b);
}

static int choice(void *dropdown)
{
    void *r = invoke(method(find_class("UnityEngine.UIElements", "DropdownField"), "get_index", 0), dropdown, NULL);
    return r ? *(int32_t *)il_object_unbox(r) : -1;
}

/* the characters a model can take its animations and voice from */
static char g_base_ids[MAX_CHARS][128]; /* the game reorders its list */
static int g_nbases;

static int base_names(const char *current, char (*names)[128], int *at)
{
    int n = 0;
    *at = -1;
    for (int c = 0; c < g_nchars; ++c) {
        if (strstr(g_chars[c], "/linux-")) continue;
        if (!strcmp(g_chars[c], current)) *at = n;
        snprintf(g_base_ids[n], sizeof g_base_ids[n], "%s", g_chars[c]);
        pretty_character(g_chars[c], names[n++], 128);
    }
    g_nbases = n;
    return n;
}

static void show_model(void)
{
    static char names[MAX_CHARS][128];
    int n = 0, at;
    if (g_vrm_at >= g_nmods) g_vrm_at = 0;
    for (int i = 0; i < g_nmods; ++i) snprintf(names[n++], 128, "%s", g_mods[i].name);
    set_choices(g_vrm_pick, names, n, g_vrm_at);
    void *a[] = { il_string_new(g_mods[g_vrm_at].name) };
    invoke(method(find_class("UnityEngine.UIElements", "TextField"), "SetValueWithoutNotify", 1), g_vrm_name, a);
    n = base_names(g_mods[g_vrm_at].base, names, &at);
    set_choices(g_vrm_base, names, n, at);
    g_vrm_armed = 0;
    set_text(g_vrm_delete_label, "Delete");
}

/* the VRM Models section of the global settings */
static void build_models(void *common)
{
    void *box = new_element(ui.element, NULL, "setting-section", "linux-models");
    add_title(box, "VRM Models");
    g_vrm_pick = new_dropdown(box, "linux-model");
    add_title(box, "Name");
    void *tf = find_class("UnityEngine.UIElements", "TextField");
    g_vrm_name = il_object_new(tf);
    invoke(method(tf, ".ctor", 0), g_vrm_name, NULL);
    void *input = find_element(g_vrm_name, "unity-text-input", 0);
    style_px(g_vrm_name, "width", 158);
    style_px(g_vrm_name, "height", 24);
    style_px(g_vrm_name, "marginBottom", 6);
    if (input) {
        style_color(input, "backgroundColor", 1, 1, 1, 1);
        style_color(input, "color", 0.30f, 0.31f, 0.29f, 1);
        no_spacing(input);
        style_px(input, "paddingLeft", 9);
        style_px(input, "fontSize", 14);
    }
    add_child(box, g_vrm_name);
    il_gchandle_new(g_vrm_name, 0);
    add_title(box, "Moves and Voice");
    g_vrm_base = new_dropdown(box, "linux-model-base");
    add_note(box, "Used the next time the model comes out.");
    g_vrm_delete = add_pill(box, "linux-model-delete", "Delete", 26, &g_vrm_delete_label);
    style_px(g_vrm_delete, "width", 158);
    style_px(g_vrm_delete, "marginTop", 6);
    style_px(g_vrm_delete, "marginBottom", 12);
    add_child(box, new_element(ui.element, NULL, "setting-separator", NULL));
    add_child(common, box);
    il_gchandle_new(box, 0);
    g_vrm_box = box;
    show_model();
}

static int multi_mode(void)
{
    char text[2048];
    void *a[] = { il_string_new("UserSetting") };
    to_ascii(invoke(method(ui.prefs, "GetString", 1), NULL, a), text, sizeof text);
    return strstr(text, "\"IsMultiCharacterMode\":true") != NULL;
}

static void delete_model(int i)
{
    struct mod *m = &g_mods[i];
    struct own *o = own_for(m);
    char path[800];
    WCHAR wpath[800];
    if (o) o->gone = 1; /* wanted_tick sends it away */
    if (mod_path(m, path, sizeof path)) {
        utf8_to_wide(path, wpath, 800);
        DeleteFileW(wpath);
    }
    logf_("mods: deleted %s", m->file);
    memmove(m, m + 1, (size_t)(g_nmods - i - 1) * sizeof *m);
    g_nmods--;
    g_vrm_stale = 1;
    mods_save();
}

static void models_tick(void)
{
    if (!g_nmods) {
        if (g_vrm_box) invoke(method(ui.element, "RemoveFromHierarchy", 0), g_vrm_box, NULL);
        g_vrm_box = NULL;
        return;
    }
    if (!g_vrm_box || !invoke(ui.get_parent, g_vrm_box, NULL)) {
        void *common = g_section && g_nchars ? find_in_documents("common-section") : NULL;
        if (common) build_models(common);
        return;
    }
    if (g_vrm_stale) {
        g_vrm_stale = 0;
        show_model();
        return;
    }
    int at = choice(g_vrm_pick);
    if (at >= 0 && at < g_nmods && at != g_vrm_at) {
        g_vrm_at = at;
        show_model();
        return;
    }
    struct mod *m = &g_mods[g_vrm_at];
    struct own *o = own_for(m);
    char text[128];
    string_utf8(invoke(method(find_class("UnityEngine.UIElements", "TextField"), "get_value", 0), g_vrm_name, NULL), text, sizeof text);
    for (char *c = text; *c; ++c)
        if (*c == '\t') *c = ' ';
    if (text[0] && strcmp(text, m->name)) {
        snprintf(m->name, sizeof m->name, "%s", text);
        if (o) own_draw_banner(o, m->name);
        mods_save();
    }
    int b = choice(g_vrm_base);
    if (b >= 0 && b < g_nbases && strcmp(g_base_ids[b], m->base)) {
        snprintf(m->base, sizeof m->base, "%s", g_base_ids[b]);
        mods_save();
        logf_("mods: %s now moves as %s", m->name, m->base);
    }
    if (!toggled(g_vrm_delete)) return;
    set_toggle(g_vrm_delete, 0);
    if (!g_vrm_armed++) {
        set_text(g_vrm_delete_label, "Click again to delete");
        return;
    }
    delete_model(g_vrm_at);
    g_vrm_at = 0;
}

/* Gives every model its slot and fits it to its base. Not while it is out: the
 * game holds on to it. */
static void slots_tick(void)
{
    for (int i = g_nmods - 1; i >= 0; --i) { /* each goes on top */
        struct mod *m = &g_mods[i];
        struct own *o = own_for(m);
        if (!o || o->state == OWN_BASE || o->state == OWN_MODEL || o->wanted || is_live(m)) continue;
        o->gone = 0;
        if (!strcmp(o->base, m->base) || own_register(o, m->base, m->name)) continue;
        /* a base this copy of the game does not have: whoever is out now */
        current_character(m->base, sizeof m->base);
        if (!m->base[0] || strstr(m->base, "/linux-")) continue;
        logf_("mods: %s moves as %s instead", m->name, m->base);
        if (!own_register(o, m->base, m->name)) snprintf(o->base, sizeof o->base, "%s", m->base);
        mods_save();
        g_vrm_stale = 1;
    }
    if (g_restored) return;
    /* The game may be loading the base this very moment, and only one of us
       can have the bundle open. */
    static DWORD since;
    if (!since) since = GetTickCount();
    int wait = 0;
    for (int i = 0; i < g_nmods; ++i) wait |= g_mods[i].on && !cached_content(game_info(g_mods[i].base));
    if (wait && GetTickCount() - since < 6000) return;
    g_restored = 1;
    for (int i = 0; i < g_nmods; ++i)
        if (g_mods[i].on) {
            struct own *o = own_for(&g_mods[i]);
            click_mod(i);
            if (o) o->standin = 1;
        }
}

static void wanted_tick(void)
{
    static DWORD sent;
    for (int i = 0; i < MAX_LIVE; ++i)
        for (int j = 0; j < MAX_MODS; ++j) {
            struct own *o = &g_own[j];
            if (!o->gone || !o->info || strcmp(o->file, g_live[i].file) || GetTickCount() - sent < 6000) continue;
            char slot[80];
            snprintf(slot, sizeof slot, "Release/%s", o->banner);
            scan_characters(find_in_documents("character-slots"));
            /* one character has to stay: alone, its base takes over */
            bring_out(multi_mode() ? slot : o->base);
            sent = GetTickCount();
        }
    for (int i = 0; i < g_nmods; ++i) {
        struct own *o = own_for(&g_mods[i]);
        if (!o || o->state != OWN_READY || (!o->wanted && !o->standin)) continue;
        int live = is_live(&g_mods[i]);
        if (live) o->wanted = 0;
        /* the game ignores a click while it is busy with somebody else */
        if (GetTickCount() - o->since < (o->tries ? 2500u : 500u)) continue;
        char slot[80];
        snprintf(slot, sizeof slot, "Release/%s", o->banner);
        /* With several characters the base stays until dismissed, and there may
           be no place for one more. The last one cannot go, so when she is
           alone that has to wait until after. */
        if (o->standin && (!multi_mode() || !is_out(o->base))) o->standin = 0;
        int dismiss = o->standin && g_nout > 1;
        if (!dismiss && (live || is_out(slot))) continue;
        o->since = GetTickCount();
        if (o->tries++ == 8) {
            o->wanted = o->standin = 0;
            logf_("own: the game would not bring %s out", o->file);
            continue;
        }
        scan_characters(find_in_documents("character-slots"));
        bring_out(dismiss ? o->base : slot);
    }
}

/* "!file.vrm": clicks that model, for tests */
static void click_named(const char *file)
{
    for (int i = 0; i < g_nmods; ++i)
        if (!strcmp(g_mods[i].file, file)) click_mod(i);
}

static void mods_tick(void)
{
    static DWORD last_files;
    static int loaded, asked;
    char picked[260] = "";
    if (!loaded) {
        mods_load();
        loaded = 1;
    }
    if (g_game.state != 1) return;
    /* launch.sh answers "Add a VRM model" with the copied file's name */
    FILE *f = asked ? fopen(RUN_DIR "pick-vrm.done", "r") : NULL;
    if (f) {
        asked = 0;
        if (!fgets(picked, sizeof picked, f)) picked[0] = 0;
        fclose(f);
        DeleteFileA(RUN_DIR "pick-vrm.done");
        picked[strcspn(picked, "\r\n")] = 0;
    }
    if (picked[0] || GetTickCount() - last_files > 2000) {
        last_files = GetTickCount();
        if (mods_sync()) {
            mods_save();
            g_vrm_stale = 1;
        }
    }
    void *slots = find_in_documents("character-slots");
    if (!slots) return;
    if (!g_add_slot || !invoke(ui.get_parent, g_add_slot, NULL)) build_add_slot(slots);
    if (!g_nchars) scan_characters(slots);
    slots_tick();
    wanted_tick();
    covers_tick(slots);
    models_tick();
    for (int i = 0; picked[0] && i < g_nmods; ++i) {
        struct own *o = own_for(&g_mods[i]);
        if (!strcmp(g_mods[i].file, picked) && o && !o->wanted && !is_live(&g_mods[i])) click_mod(i);
    }
    if (g_add_card && toggled(g_add_card)) {
        set_toggle(g_add_card, 0);
        if ((f = fopen(RUN_DIR "pick-vrm", "w"))) fclose(f);
        asked = 1;
        logf_("mods: asked for a file");
    }
}

/* Test switch: with Z:\dev\shm\ghost-bridge\dmhook.badversion present, the
   build identity the game validates is spoiled in memory, and the game then
   refuses to launch. Reproduces issue #38 on a copy that is up to date, which
   is the only way to test the launch guard below. */
static void spoil_version(void)
{
    static int done;
    if (done || GetFileAttributesA(RUN_DIR "dmhook.badversion") == INVALID_FILE_ATTRIBUTES) return;
    void *k = find_class("", "BuildVersion");
    void *f = k ? il_class_get_field_from_name(k, "_instance") : NULL;
    void *inst = NULL;
    if (f) il_field_static_get_value(f, &inst);
    void *idf = inst ? il_class_get_field_from_name(k, "UniqueIdentifier") : NULL;
    void *str = NULL;
    if (idf) il_field_get_value(inst, idf, &str);
    if (!str || il_string_length(str) < 4) return;
    done = 1;
    uint16_t *c = il_string_chars(str);
    for (int i = 0; i < 4; ++i) c[i] = 'z';
    char now[64];
    to_ascii(str, now, sizeof now);
    logf_("build identity spoiled: %s", now);
}

/* Launch refusal.
 *
 * The game checks its own build before it lets you use it: BuildValidator,
 * next to the Authenticode and Steam client checks in the same folder. When a
 * check fails it does not say which one: it loads one of its UsagePeriodExpired
 * scenes, which shows "Please update to the latest version", and quits. Of the
 * build's four scenes only Main (0) is the app; 1 and 2 are that dialog and 3
 * is UnrecoverableError.
 *
 * People hit it with a copy Steam reports as up to date (#38), and there is
 * nothing for a Linux user to update to, so drop the two dialog scenes: the
 * game stays in Main and goes on running. UnrecoverableError is left alone, so
 * the game can still report a real failure. DM_LAUNCH_GUARD=off turns this off.
 *
 * To check that it still works after a game update, create
 * /dev/shm/ghost-bridge/dmhook.badversion, which spoils the build identity the
 * game checks and makes it refuse to launch.
 */
static const char *const g_refusal[] = { "UsagePeriodExpired", "UsagePeriodExpiredVRMMate" };
#define NREFUSAL ((int)(sizeof g_refusal / sizeof *g_refusal))

static uint8_t *g_loadscene;
static uint8_t g_loadscene_save[12];

/* SceneManager.LoadSceneAsyncNameIndexInternal(string, int, LoadSceneParameters,
   bool): the one entry both LoadScene and LoadSceneAsync go through. */
typedef void *(*loadscene_fn)(void *name, int32_t index, int64_t params, int32_t sync, void *mi);
static void *guard_loadscene(void *name, int32_t index, int64_t params, int32_t sync, void *mi);

static void loadscene_patch(int on)
{
    DWORD old;
    if (!g_loadscene || !VirtualProtect(g_loadscene, 12, PAGE_EXECUTE_READWRITE, &old)) return;
    memcpy(g_loadscene, g_loadscene_save, sizeof g_loadscene_save);
    if (on) {
        void *to = (void *)guard_loadscene;
        g_loadscene[0] = 0x48;                      /* mov rax, to */
        g_loadscene[1] = 0xb8;
        memcpy(g_loadscene + 2, &to, sizeof to);
        g_loadscene[10] = 0xff;                     /* jmp rax */
        g_loadscene[11] = 0xe0;
    }
    VirtualProtect(g_loadscene, 12, old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_loadscene, 12);
}

static void *guard_loadscene(void *name, int32_t index, int64_t params, int32_t sync, void *mi)
{
    char n[128] = "";
    if (name) to_ascii(name, n, sizeof n);
    for (int i = 0; i < NREFUSAL; ++i)
        if (name ? !strcmp(n, g_refusal[i]) : index == i + 1) {
            logf_("the game refused to launch (scene %d %s); ignored", index, n);
            return NULL;
        }
    /* every other scene load goes through: they are rare and on this thread,
       so unpatching around the call is enough and needs no trampoline */
    loadscene_patch(0);
    void *r = ((loadscene_fn)g_loadscene)(name, index, params, sync, mi);
    loadscene_patch(1);
    return r;
}

/* Issue #42: the six Sanrio characters each ship an AllowList naming only the
 * other five, and that is what keeps them out of Multi-Character mode with
 * anyone else; every other character's list is empty. Emptying theirs leaves
 * them looking like all the rest. DenyList is deliberately left alone: that is
 * what stops a character sharing the screen with her own seasonal variant. */
static void sanrio_tick(void)
{
    static int mode;                     /* 0 unknown, 1 on, -1 off or gave up */
    static int tries;
    static void *klass, *db;
    static uint32_t off_entries, off_id, off_allow, stride;
    static DWORD at;

    if (mode == 0) {
        char off[8] = "";
        GetEnvironmentVariableA("DM_SANRIO_MULTI", off, sizeof off);
        mode = strcmp(off, "off") ? 1 : -1;
        if (mode < 0) logf_("sanrio unlock off");
    }
    if (mode < 0) return;
    if (at && GetTickCount() - at < 1000) return;    /* once a second is plenty */
    at = GetTickCount();

    if (!klass) {
        /* the database lives in an asset bundle, so it may not be loaded yet */
        if (++tries > 30) {
            logf_("sanrio: no character database after %d tries, giving up", tries - 1);
            mode = -1;
            return;
        }
        void **asms = NULL;
        size_t n = 0;
        asms = il_domain_get_assemblies(il_domain_get(), &n);
        for (size_t i = 0; i < n && !klass; ++i)
            klass = il_class_from_name(il_assembly_get_image(asms[i]),
                                       "DesktopMate.Sdk.Character", "CharacterTypeDatabase");
        if (!klass) return;
    }

    if (!stride) {
        void *e = find_class("DesktopMate.Sdk.Character", "CharacterTypeDatabase/Entry");
        if (!e) { mode = -1; return; }
        void *iter = NULL, *f;
        uint32_t last = 0;
        while ((f = il_class_get_fields(e, &iter))) {
            const char *n = il_field_get_name(f);
            uint32_t o = il_field_get_offset(f);
            if (!strcmp(n, "MascotId")) off_id = o;
            else if (!strcmp(n, "AllowList")) off_allow = o;
            if (o > last) last = o;
        }
        iter = NULL;
        while ((f = il_class_get_fields(klass, &iter)))
            if (!strcmp(il_field_get_name(f), "Entries")) off_entries = il_field_get_offset(f);
        if (!off_id || !off_allow || !off_entries) {
            logf_("sanrio: the character database is not laid out as expected");
            mode = -1;
            return;
        }
        /* Entry is a struct: its field offsets carry the 0x10 object header that
         * the unboxed array elements do not have, and its last field is a pointer */
        stride = last + 8 - 0x10;
        off_id -= 0x10;
        off_allow -= 0x10;
    }

    /* the first word of a live object is its class; if it no longer matches, the
     * database we cached is gone and writing to it would corrupt whatever took it */
    if (db && *(void **)db != klass) db = NULL;

    if (!db) {
        void *res = find_class("UnityEngine", "Resources");
        void *m = res ? il_class_get_method_from_name(res, "FindObjectsOfTypeAll", 1) : NULL;
        void *arr = NULL;
        if (m) {
            void *args[] = { il_type_get_object(il_class_get_type(klass)) };
            arr = invoke(m, NULL, args);
        }
        if (!arr && ui.find_objects) {
            int none = 0;
            void *args[] = { il_type_get_object(il_class_get_type(klass)), &none };
            arr = invoke(ui.find_objects, NULL, args);
        }
        uintptr_t n = arr ? *(uintptr_t *)((char *)arr + 0x18) : 0;
        if (!n) return;                  /* not loaded yet; try again next second */
        db = ((void **)((char *)arr + 0x20))[0];
    }

    void *entries = *(void **)((char *)db + off_entries);
    uintptr_t n = entries ? *(uintptr_t *)((char *)entries + 0x18) : 0;
    char *base = (char *)entries + 0x20;
    int freed = 0;
    for (uintptr_t i = 0; i < n; ++i) {
        char *e = base + i * stride;
        char name[64] = "";
        void *id = *(void **)(e + off_id);
        if (id) to_ascii(id, name, sizeof name);
        if (strncmp(name, "sanrio_", 7)) continue;
        void *allow = *(void **)(e + off_allow);
        if (!allow || !*(uintptr_t *)((char *)allow + 0x18)) continue;
        *(uintptr_t *)((char *)allow + 0x18) = 0;
        ++freed;
    }
    if (freed) logf_("sanrio: freed %d character%s for multi-character mode",
                     freed, freed > 1 ? "s" : "");
}

static void guard_launch(void)
{
    static int done;
    if (done) return;
    done = 1;
    char off[8] = "";
    GetEnvironmentVariableA("DM_LAUNCH_GUARD", off, sizeof off);
    if (!strcmp(off, "off")) {
        logf_("launch guard off");
        return;
    }
    void *mgr = find_class("UnityEngine.SceneManagement", "SceneManager");
    void *m = mgr ? il_class_get_method_from_name(mgr, "LoadSceneAsyncNameIndexInternal", 4) : NULL;
    if (!m) {
        logf_("launch guard: LoadSceneAsyncNameIndexInternal not found");
        return;
    }
    g_loadscene = *(uint8_t **)m;
    memcpy(g_loadscene_save, g_loadscene, sizeof g_loadscene_save);
    loadscene_patch(1);
    logf_("launch guard on");
}

/* Which scene the game is in: Main, or one of the three it switches to
   instead when it refuses to run. */
static void *g_scene_class, *g_scene_active, *g_scene_index, *g_scene_sname, *g_scene_count;
static void scene_tick(void)
{
    static int last = -99, tried;
    if (!tried) {
        tried = 1;
        void *mgr = find_class("UnityEngine.SceneManagement", "SceneManager");
        g_scene_class = find_class("UnityEngine.SceneManagement", "Scene");
        if (mgr && g_scene_class) {
            g_scene_active = method(mgr, "GetActiveScene", 0);
            g_scene_count = method(mgr, "get_sceneCount", 0);
            g_scene_index = method(g_scene_class, "get_buildIndex", 0);
            g_scene_sname = method(g_scene_class, "get_name", 0);
        }
    }
    if (!g_scene_active || !g_scene_index) return;
    void *boxed = invoke(g_scene_active, NULL, NULL);
    if (!boxed) return;
    void *scene = il_object_unbox(boxed);
    int idx = unbox_int(invoke(g_scene_index, scene, NULL));
    if (idx == last) return;
    last = idx;
    char n[96];
    to_ascii(invoke(g_scene_sname, scene, NULL), n, sizeof n);
    logf_("scene %d \"%s\", %d loaded", idx, n, unbox_int(invoke(g_scene_count, NULL, NULL)));
}

/* runs on the game's main thread */
static void tick(void)
{
    static int ready;
    guard_launch();
    if (!ready) {
        ready = resolve_ui() ? 1 : -1;
        logf_("ui %s", ready > 0 ? "ready" : "not available, giving up");
        if (ready > 0) {
            load_conf();
            if (g_conf[FPS30]) apply_fps();
        }
    }
    if (ready < 0) return;
    /* faces move with every frame, the rest has time */
    static DWORD last;
    if (g_faces) face_tick();
    if (GetTickCount() - last < TICK_MS - 20) return;
    last = GetTickCount();
    dump_request();
    spoil_version();
    sanrio_tick();
    scene_tick();
    tick_bright();
    own_tick();
    mods_tick();
    live_tick();
    portrait_tick();
    if (!g_faces) face_tick();

    /* the game builds every page at start; rebuild ours if it ever goes away */
    if (!g_section || !invoke(ui.get_parent, g_section, NULL)) {
        void *common = find_in_documents("common-section");
        if (common) build_section(common);
        return;
    }
    for (int i = 0; i < NSETTINGS; ++i) {
        void *r = invoke(method(ui.toggle, "get_value", 0), g_toggles[i], NULL);
        if (r) g_conf[i] = *(uint8_t *)il_object_unbox(r);
    }
    if (memcmp(g_conf, g_saved, sizeof g_conf)) {
        if (g_conf[FPS30] != g_saved[FPS30]) apply_fps();
        save_conf();
    }
}

static WNDPROC g_prev_proc;

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DMHOOK && wp) {
        g_dragging = wp == 1;
        if (g_section) apply_fps();
        return 0;
    }
    if (msg == WM_DMHOOK) {
        /* a message loop inside our own managed calls must not tick again */
        static int busy;
        if (!busy) {
            busy = 1;
            tick();
            busy = 0;
        }
        return 0;
    }
    return CallWindowProcW(g_prev_proc, hwnd, msg, wp, lp);
}

/* This thread never runs managed code: an il2cpp-attached thread that exits
 * without detaching makes the next garbage collection abort the game. */
static DWORD WINAPI worker(void *arg)
{
    (void)arg;
    g_log = fopen(LOG_PATH, "w");
    HWND game = NULL;
    for (int i = 0; i < 600 && !(game = FindWindowW(L"UnityWndClass", NULL)); ++i) Sleep(100);
    if (!game || !(g_ga = GetModuleHandleA("GameAssembly.dll"))) {
        logf_("game window or GameAssembly.dll not found");
        return 0;
    }
    if (!load_map()) {
        logf_("no %s", MAP_PATH);
        return 0;
    }
    if (!resolve_api() || !widen_caller_check((uint8_t *)il_class_from_name)) return 0;
    for (int i = 0; i < 600 && !il_domain_get(); ++i) Sleep(100);

    DEVMODEW mode = { .dmSize = sizeof mode };
    g_drag_fps = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 60
               ? (int)mode.dmDisplayFrequency : 60;
    logf_("%d FPS while dragging", g_drag_fps);
    /* window messages run on the main thread, where UI Toolkit may be used.
       The game can recreate its window, so follow it. Mouse buttons only
       reach the game when pressed on the character. */
    HWND hooked = NULL;
    int held = 0;
    for (DWORD waited = 0;; waited += DRAG_POLL) {
        /* the game's window plugin subclasses the window after us and calls
           our procedure in turn, so only a new window needs hooking */
        if (!hooked || !IsWindow(hooked)) {
            if (!(game = FindWindowW(L"UnityWndClass", NULL))) {
                Sleep(500);
                continue;
            }
            g_prev_proc = (WNDPROC)SetWindowLongPtrW(game, GWLP_WNDPROC, (LONG_PTR)wndproc);
            logf_("%s game window %p", hooked ? "re-hooked" : "hooked", (void *)game);
            hooked = game;
        }
        int now = GetAsyncKeyState(VK_LBUTTON) < 0;
        if (now != held && g_drag_fps > 60) {
            held = now;
            PostMessageW(hooked, WM_DMHOOK, held ? 1 : 2, 0);
        }
        if (waited >= (g_faces ? 16u : (DWORD)TICK_MS)) {
            PostMessageW(hooked, WM_DMHOOK, 0, 0);
            waited = 0;
        }
        Sleep(DRAG_POLL);
    }
    return 0;
}

/* Replaces the first bytes of a user32 export with a jump to `to`. The
   original is never called again, so no trampoline is needed. */
static void redirect(const char *name, void *to)
{
    uint8_t *f = (uint8_t *)GetProcAddress(GetModuleHandleA("user32.dll"), name);
    if (!f) return;
    uint8_t jmp[12] = { 0x48, 0xb8 };     /* mov rax, to; jmp rax */
    memcpy(jmp + 2, &to, sizeof to);
    jmp[10] = 0xff;
    jmp[11] = 0xe0;
    DWORD old;
    if (!VirtualProtect(f, sizeof jmp, PAGE_EXECUTE_READWRITE, &old)) return;
    memcpy(f, jmp, sizeof jmp);
    VirtualProtect(f, sizeof jmp, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, sizeof jmp);
}

/* Since 1.17 the game reads each monitor's scale with the undocumented
   DISPLAYCONFIG_DEVICE_INFO_GET_DPI_SCALE (-3) request, which Wine rejects
   with ERROR_INVALID_PARAMETER. Answer it like Windows at the recommended
   scale (all values 0) and pass every other request on to win32u. */
typedef LONG (WINAPI *devinfo_fn)(DISPLAYCONFIG_DEVICE_INFO_HEADER *);
static devinfo_fn g_devinfo;

static LONG WINAPI devinfo(DISPLAYCONFIG_DEVICE_INFO_HEADER *h)
{
    if (h && (int)h->type == -3 && h->size >= sizeof *h + 3 * sizeof(INT32)) {
        memset(h + 1, 0, 3 * sizeof(INT32));
        return ERROR_SUCCESS;
    }
    return g_devinfo(h);
}

/* Since 1.17 the game also creates a message window on a second thread, and
   Wine gives that thread a "Default IME" window above the game window. The
   game and LibUniWinC both take the first window of the process from
   EnumWindows as their own, so they made the IME window borderless and moved
   it instead of the game window. Hide the process's windows other than
   UnityWndClass from EnumWindows; windows of other processes are unchanged. */
struct enum_filter { WNDENUMPROC cb; LPARAM lp; DWORD pid; };

static BOOL CALLBACK filter_window(HWND h, LPARAM lp)
{
    struct enum_filter *f = (struct enum_filter *)lp;
    DWORD pid = 0;
    WCHAR cls[32];
    GetWindowThreadProcessId(h, &pid);
    if (pid == f->pid && (!GetClassNameW(h, cls, 32) || wcscmp(cls, L"UnityWndClass")))
        return TRUE;
    return f->cb(h, f->lp);
}

static BOOL WINAPI enum_windows(WNDENUMPROC cb, LPARAM lp)
{
    struct enum_filter f = { cb, lp, GetCurrentProcessId() };
    return EnumDesktopWindows(NULL, filter_window, (LPARAM)&f);
}

static void patch_user32(void)
{
    HMODULE w = LoadLibraryA("win32u.dll");
    g_devinfo = w ? (devinfo_fn)GetProcAddress(w, "NtUserDisplayConfigGetDeviceInfo") : NULL;
    if (g_devinfo) redirect("DisplayConfigGetDeviceInfo", (void *)devinfo);
    redirect("EnumWindows", (void *)enum_windows);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        patch_user32();
        CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
    }
    return TRUE;
}
