/* Commander: a two-panel file manager for the R36S in the style of Norton Commander and Midnight Commander,
 * drawn with the r3i6nos-ansiapps theme (theme/r3i6nos_ansiapps.h, docs/R3I6NOS-ANSIAPPS-THEME.md).
 *
 * Native ARM64 C and SDL2, a default app built into r3i6nos. The screen is 64x24 cells of 10x20: row 0 the top bar, rows 1-20
 * two 32-column panels, rows 21-23 the command line (reply, prompt, status). Nothing scrolls: a long folder turns whole pages.
 *
 * Controls (the mapping of docs/r3i6nos-mapping.md, rule 17; a keyboard works too):
 *   D-pad up/down   move             D-pad left/right  switch panel          R1+Up/Down  page     R1+Left/Right  top/bottom
 *   A  open a folder, or view a file B  go to the parent folder               X  tag/untag + down  Y  tag all / none
 *   Start or L2+R2  the commands menu (copy, move, rename, new folder, delete, sort, hidden files)   Fn  the other panel
 *   L1+R1  the main menu (About, Colour theme, Keymap, Device report, Rec demo, Quit: only its Quit leaves the app)
 *   Keyboard: F2 rename, F3 view, F5 copy, F6 move, F7 new folder, F8 delete, ` main menu, \ commands, Tab switch panel, Insert/Space tag.
 *
 * The viewer (A on a file) knows what the file is and opens it in tabs, Left/Right (or X/Y) to switch, Up/Down and L1/R1 to page:
 *   Info      the type (by its bytes, as the ansiapps catalogue Diskette identifies files: formats.h) and its details: picture size
 *             and camera, sound format, length and tags, a module's channels, a program's machine, a font's names, an archive's size...
 *   Picture   PNG, JPEG, GIF, BMP, ICO, TGA, QOI, PCX, PNM drawn in the display view (images.h)
 *   Art       ANSI, NFO/DIZ, BIN, XBin, ADF, IDF drawn with the VGA font at 8x16, 25 rows a page (ansiart.h)
 *   Contents  what is inside an archive, package or disk image; or Text out of a document (PDF, RTF, HTML, docx, odt, epub);
 *             a module's instruments, a MIDI's words, a database's tables, a program's libraries (fmt_*.h)
 *   Text      the file itself as text (UTF-8, UTF-16 or code page 437), when it is text
 *   Hex       the bytes
 *
 * Safety: copy and move never overwrite unasked (a name that exists opens a dialog: Overwrite, Keep both as "name (2)", or Skip; B cancels all); delete asks, with No preselected; links are
 * never followed (a link is copied as a link and deleted as a link); a folder is never copied into itself; "/" is never moved or
 * deleted. Work runs in small slices from the main loop with a progress bar, and B cancels it.
 *
 * `--selftest` checks the logic against a temporary folder and prints one R3I6NOS_SMOKE line; `--screenshot out.bmp` draws the
 * real screen once, without a window (`--view FILE [--tab N] [--page N]` first opens the viewer on FILE). `--info FILE` and
 * `--content FILE` print the viewer's Info and Content pages as text. `--report` opens the real window and writes the device report
 * (docs/DEVICE-REPORTS.md) to $R3I6NOS_APP_DATA/r36s-report.txt (CLAUDE.md rule 16: the data card's Commander folder, else the system card's): system, card, memory and the power section (CLAUDE.md rule 14: the app
 * idle, then identifying the test corpus). */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdarg.h>
#include <strings.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#define R3_WITH_MONO 1                  /* the file icons are ANSIapps Mono glyphs (docs/ANSIAPPS-MONO-FONT.md) */
#include "r3i6nos_ansiapps.h"
#include "r3i6nos_themes.h"
#include "r3i6nos_toast.h"
#include "r3i6nos_input.h"
#include "r3i6nos_mainmenu.h"
#include "r3i6nos_keymap.h"
#include "r3i6nos_appdata.h"
#include "r3i6nos_report.h"
#include "r3i6nos_reportbar.h"
#include "filekind.h"
#include "formats.h"
#include "ansiart.h"
#include "player.h"
#include "playback_report.h"
#include "selftest_data.h"
#include "selftest_ase.h"

#ifndef R3_BUILD_COMMIT
#define R3_BUILD_COMMIT "dev"           /* scripts/build_native_app.sh passes the git commit */
#endif
#define BUILD_LINE R3_BUILD_COMMIT " " __DATE__
#define VERSION "1.1"
#define PANE_W 32
#define PANE_ROWS (R3_DISPLAY_ROWS - 2) /* entries a page */
#define MAX_OPS 500000
#define MAX_DEPTH 64
#define COPY_CHUNK (128 * 1024)

/* ---- small helpers ------------------------------------------------------------------------------------------------- */

static unsigned now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned)(ts.tv_sec * 1000u + (unsigned)(ts.tv_nsec / 1000000));
}

static void copy_str(char *dst, size_t cap, const char *src) {
    snprintf(dst, cap, "%s", src);
}

/* dir + "/" + name into out; 0, or -1 when it does not fit. */
static int path_join(char *out, size_t cap, const char *dir, const char *name) {
    int n = (strcmp(dir, "/") == 0) ? snprintf(out, cap, "/%s", name) : snprintf(out, cap, "%s/%s", dir, name);
    return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}

static const char *base_name(const char *path) {
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

/* The last max cells of a path as UTF-8, starting with "«" when something was cut (never cuts inside a character). */
static void utf8_tail(const char *s, int max, char *out, size_t cap) {
    const unsigned char *p = (const unsigned char *)s, *end = p + strlen(s);
    const unsigned char *starts[1024];
    int n = 0;
    while (p < end && n < 1024) { starts[n++] = p; r3_utf8_next(&p, end); }
    if (n <= max) { snprintf(out, cap, "%s", s); return; }
    snprintf(out, cap, "\xC2\xAB%s", (const char *)starts[n - (max - 1)]);
}

/* 1234 -> "1.2K", 12345678 -> "12M". */
static void fmt_size(unsigned long long n, char *out, size_t cap) {
    static const char unit[] = "KMGT";
    if (n < 1024) { snprintf(out, cap, "%llu", n); return; }
    double v = (double)n;
    int u = -1;
    while (v >= 1024.0 && u < 3) { v /= 1024.0; u++; }
    if (v < 10.0) snprintf(out, cap, "%.1f%c", v, unit[u]);
    else snprintf(out, cap, "%.0f%c", v, unit[u]);
}

/* ---- folders: entries, sorting, loading ---------------------------------------------------------------------------- */

typedef struct {
    char name[256];
    int is_dir, is_link, tagged;
    off_t size;
    time_t mtime;
    mode_t mode;
} Entry;

typedef struct {
    char path[PATH_MAX];
    Entry *e;
    int n, cap, sel;
} Pane;

enum { SORT_NAME, SORT_SIZE, SORT_TIME };
static const char *const SORT_NAMES[] = {"name", "size", "time"};

typedef struct { int sort, hidden; } Opts;

static int g_sort_key;

static int cmp_entries(const void *pa, const void *pb) {
    const Entry *a = pa, *b = pb;
    int ua = strcmp(a->name, "..") == 0, ub = strcmp(b->name, "..") == 0;
    if (ua != ub) return ua ? -1 : 1;
    if (a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;
    if (g_sort_key == SORT_SIZE && !a->is_dir && a->size != b->size) return a->size > b->size ? -1 : 1;
    if (g_sort_key == SORT_TIME && a->mtime != b->mtime) return a->mtime > b->mtime ? -1 : 1;
    return strcasecmp(a->name, b->name) ? strcasecmp(a->name, b->name) : strcmp(a->name, b->name);
}

static void pane_free(Pane *p) {
    free(p->e);
    p->e = NULL;
    p->n = p->cap = 0;
}

static int pane_add(Pane *p, const Entry *e) {
    if (p->n == p->cap) {
        int cap = p->cap ? p->cap * 2 : 64;
        Entry *ne = realloc(p->e, (size_t)cap * sizeof *ne);
        if (!ne) return -1;
        p->e = ne;
        p->cap = cap;
    }
    p->e[p->n++] = *e;
    return 0;
}

static int pane_find(const Pane *p, const char *name) {
    for (int i = 0; i < p->n; i++)
        if (strcmp(p->e[i].name, name) == 0) return i;
    return -1;
}

/* (Re)read p->path. Tags are kept for names still there; the selection stays on keep (a name), else on the same index.
 * Returns 0, or -1 with *err set (the old listing is kept). */
static int pane_load(Pane *p, const Opts *o, const char *keep, char *err, size_t errsz) {
    DIR *d = opendir(p->path);
    if (!d) { snprintf(err, errsz, "%s: %s", base_name(p->path), strerror(errno)); return -1; }
    Pane fresh;
    memset(&fresh, 0, sizeof fresh);
    copy_str(fresh.path, sizeof fresh.path, p->path);
    if (strcmp(p->path, "/") != 0) {
        Entry up;
        memset(&up, 0, sizeof up);
        copy_str(up.name, sizeof up.name, "..");
        up.is_dir = 1;
        pane_add(&fresh, &up);
    }
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        if (!o->hidden && de->d_name[0] == '.') continue;
        Entry e;
        memset(&e, 0, sizeof e);
        copy_str(e.name, sizeof e.name, de->d_name);
        char full[PATH_MAX];
        struct stat st;
        if (path_join(full, sizeof full, p->path, de->d_name) == 0 && lstat(full, &st) == 0) {
            e.is_link = S_ISLNK(st.st_mode);
            e.size = st.st_size;
            e.mtime = st.st_mtime;
            e.mode = st.st_mode;
            e.is_dir = S_ISDIR(st.st_mode);
            if (e.is_link) {
                struct stat ts;
                if (stat(full, &ts) == 0 && S_ISDIR(ts.st_mode)) e.is_dir = 1;
            }
        }
        int old = pane_find(p, de->d_name);
        if (old >= 0 && p->e[old].tagged) e.tagged = 1;
        if (pane_add(&fresh, &e) != 0) { closedir(d); pane_free(&fresh); snprintf(err, errsz, "out of memory"); return -1; }
    }
    closedir(d);
    g_sort_key = o->sort;
    qsort(fresh.e, (size_t)fresh.n, sizeof *fresh.e, cmp_entries);
    int sel = p->sel;
    pane_free(p);
    *p = fresh;
    int at = keep ? pane_find(p, keep) : -1;
    p->sel = at >= 0 ? at : (sel < p->n ? sel : (p->n ? p->n - 1 : 0));
    return 0;
}

/* Go to a folder (canonical path); keep is the name to select afterwards. */
static int pane_cd(Pane *p, const Opts *o, const char *target, const char *keep, char *err, size_t errsz) {
    char real[PATH_MAX];
    if (!realpath(target, real)) { snprintf(err, errsz, "%s: %s", base_name(target), strerror(errno)); return -1; }
    Pane trial;
    memset(&trial, 0, sizeof trial);
    copy_str(trial.path, sizeof trial.path, real);
    if (pane_load(&trial, o, keep, err, errsz) != 0) return -1;
    pane_free(p);
    *p = trial;
    return 0;
}

static int pane_tagged(const Pane *p) {
    int n = 0;
    for (int i = 0; i < p->n; i++) n += p->e[i].tagged;
    return n;
}

/* ---- work: copy, move and delete as a plan of small operations -------------------------------------------------------- */

enum { OP_MKDIR, OP_COPY, OP_LINK, OP_RMFILE, OP_RMDIR, OP_RENAME };
enum { J_COPY, J_MOVE, J_DELETE };
/* what to do with a top-level item whose name exists at the destination (Job.policy, one per item; 0 = skip, as before) */
enum { POL_SKIP0, POL_OVERWRITE, POL_KEEP_BOTH, POL_SKIP };

typedef struct {
    int type, item;
    char *src, *dst;
    off_t size;
    mode_t mode;
    time_t mtime;
    int over;                    /* the destination may exist: a file is truncated, a link replaced, a folder merged into */
} Op;

typedef struct {
    int kind;
    Op *ops;
    int nops, cap, cur;
    int nitems;
    unsigned char *failed;       /* per top-level item: something went wrong, so keep its source */
    off_t total_bytes, done_bytes;
    int fd_in, fd_out;
    char *buf;
    int skipped_exists, skipped_special, errors;
    char first_error[300];
    char current[PATH_MAX];      /* what is being worked on, for the status row */
    int finished, cancelled;
    int force_copy;              /* tests: plan a move as copy + delete even on one filesystem */
    int depth_err;
    const unsigned char *policy; /* per top-level item, or NULL: every name that exists is skipped */
    int plan_over;               /* while planning: the item being planned overwrites */
} Job;

static void job_error(Job *j, const char *what, const char *why) {
    j->errors++;
    if (!j->first_error[0]) snprintf(j->first_error, sizeof j->first_error, "%s: %s", what, why);
}

static int job_add(Job *j, int type, int item, const char *src, const char *dst, off_t size, mode_t mode, time_t mtime) {
    if (j->nops >= MAX_OPS) return -1;
    if (j->nops == j->cap) {
        int cap = j->cap ? j->cap * 2 : 256;
        Op *no = realloc(j->ops, (size_t)cap * sizeof *no);
        if (!no) return -1;
        j->ops = no;
        j->cap = cap;
    }
    Op *op = &j->ops[j->nops];
    memset(op, 0, sizeof *op);
    op->type = type;
    op->item = item;
    op->src = src ? strdup(src) : NULL;
    op->dst = dst ? strdup(dst) : NULL;
    if ((src && !op->src) || (dst && !op->dst)) { free(op->src); free(op->dst); return -1; }
    op->size = size;
    op->mode = mode;
    op->mtime = mtime;
    op->over = j->plan_over;
    j->nops++;
    return 0;
}

static void job_free(Job *j) {
    for (int i = 0; i < j->nops; i++) { free(j->ops[i].src); free(j->ops[i].dst); }
    free(j->ops);
    free(j->failed);
    free(j->buf);
    if (j->fd_in >= 0) close(j->fd_in);
    if (j->fd_out >= 0) close(j->fd_out);
    memset(j, 0, sizeof *j);
    j->fd_in = j->fd_out = -1;
}

/* Plan the copy of src to dst (which must not exist): folders first, then what is in them. Links are copied as links. */
static int plan_copy_tree(Job *j, int item, const char *src, const char *dst, int depth) {
    struct stat st;
    if (lstat(src, &st) != 0) { job_error(j, base_name(src), strerror(errno)); return 0; }
    if (S_ISDIR(st.st_mode)) {
        if (depth >= MAX_DEPTH) { job_error(j, base_name(src), "folders nested too deeply"); return 0; }
        if (job_add(j, OP_MKDIR, item, src, dst, 0, st.st_mode, st.st_mtime) != 0) return -1;
        DIR *d = opendir(src);
        if (!d) { job_error(j, base_name(src), strerror(errno)); return 0; }
        struct dirent *de;
        int rc = 0;
        while (rc == 0 && (de = readdir(d))) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            char s2[PATH_MAX], d2[PATH_MAX];
            if (path_join(s2, sizeof s2, src, de->d_name) || path_join(d2, sizeof d2, dst, de->d_name)) {
                job_error(j, de->d_name, "path too long");
                continue;
            }
            rc = plan_copy_tree(j, item, s2, d2, depth + 1);
        }
        closedir(d);
        return rc;
    }
    if (S_ISLNK(st.st_mode)) return job_add(j, OP_LINK, item, src, dst, 0, st.st_mode, st.st_mtime) ? -1 : 0;
    if (S_ISREG(st.st_mode)) {
        j->total_bytes += st.st_size;
        return job_add(j, OP_COPY, item, src, dst, st.st_size, st.st_mode, st.st_mtime) ? -1 : 0;
    }
    j->skipped_special++;
    return 0;
}

/* Plan the removal of path: what is inside first, then the folder; links are removed, never followed. */
static int plan_delete_tree(Job *j, int item, const char *path, int depth) {
    struct stat st;
    if (lstat(path, &st) != 0) { job_error(j, base_name(path), strerror(errno)); return 0; }
    if (S_ISDIR(st.st_mode)) {
        if (depth >= MAX_DEPTH) { job_error(j, base_name(path), "folders nested too deeply"); return 0; }
        DIR *d = opendir(path);
        if (!d) { job_error(j, base_name(path), strerror(errno)); return 0; }
        struct dirent *de;
        int rc = 0;
        while (rc == 0 && (de = readdir(d))) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            char p2[PATH_MAX];
            if (path_join(p2, sizeof p2, path, de->d_name)) { job_error(j, de->d_name, "path too long"); continue; }
            rc = plan_delete_tree(j, item, p2, depth + 1);
        }
        closedir(d);
        if (rc != 0) return rc;
        return job_add(j, OP_RMDIR, item, path, NULL, 0, 0, 0) ? -1 : 0;
    }
    return job_add(j, OP_RMFILE, item, path, NULL, 0, 0, 0) ? -1 : 0;
}

/* Is dst the same as src or somewhere inside it? */
static int is_inside(const char *src, const char *dst) {
    size_t n = strlen(src);
    return strncmp(dst, src, n) == 0 && (dst[n] == '/' || dst[n] == 0);
}

/* "name (2).ext", "name (3).ext", ... : the first that does not exist in dir (a folder: "name (2)"). 0 on success. */
static int unique_name(const char *dir, const char *base, int is_dir, char *out, size_t cap) {
    const char *dot = is_dir ? NULL : strrchr(base, '.');
    if (dot == base) dot = NULL;                      /* ".bashrc" has no extension */
    size_t stem = dot ? (size_t)(dot - base) : strlen(base);
    for (int k = 2; k < 1000; k++) {
        char name[NAME_MAX + 1];
        if (snprintf(name, sizeof name, "%.*s (%d)%s", (int)stem, base, k, dot ? dot : "") >= (int)sizeof name) return -1;
        struct stat st;
        char full[PATH_MAX];
        if (path_join(full, sizeof full, dir, name)) return -1;
        if (lstat(full, &st) != 0) { copy_str(out, cap, full); return 0; }
    }
    return -1;
}

/* Plan a job for the given absolute paths. dstdir is the target folder for copy and move (NULL for delete).
 * Returns 0 and a plan (possibly empty: see the counters), or -1 with err set. */
static int job_plan(Job *j, int kind, char **srcs, int n, const char *dstdir, char *err, size_t errsz) {
    j->kind = kind;
    j->fd_in = j->fd_out = -1;
    j->failed = calloc((size_t)(n > 0 ? n : 1), 1);
    if (!j->failed) { snprintf(err, errsz, "out of memory"); return -1; }
    struct stat dst_st;
    if (kind != J_DELETE && stat(dstdir, &dst_st) != 0) { snprintf(err, errsz, "%s: %s", base_name(dstdir), strerror(errno)); return -1; }
    for (int i = 0; i < n; i++) {
        const char *src = srcs[i];
        if (!strcmp(src, "/") || !*src) { snprintf(err, errsz, "will not touch the root folder"); return -1; }
        j->nitems++;
        int item = i;
        if (kind == J_DELETE) {
            if (plan_delete_tree(j, item, src, 0) != 0) { snprintf(err, errsz, "too many files"); return -1; }
            continue;
        }
        char dst[PATH_MAX];
        if (path_join(dst, sizeof dst, dstdir, base_name(src))) { job_error(j, base_name(src), "path too long"); j->failed[item] = 1; continue; }
        struct stat sst, dlst;
        if (lstat(src, &sst) != 0) { job_error(j, base_name(src), strerror(errno)); j->failed[item] = 1; continue; }
        j->plan_over = 0;
        if (lstat(dst, &dlst) == 0) {
            int pol = j->policy ? j->policy[item] : POL_SKIP0;
            int same = dlst.st_dev == sst.st_dev && dlst.st_ino == sst.st_ino;
            if (same || (pol != POL_OVERWRITE && pol != POL_KEEP_BOTH)) { j->skipped_exists++; j->failed[item] = 1; continue; }
            if (pol == POL_KEEP_BOTH) {
                if (unique_name(dstdir, base_name(src), S_ISDIR(sst.st_mode), dst, sizeof dst) != 0) {
                    job_error(j, base_name(src), "no free name to keep both");
                    j->failed[item] = 1;
                    continue;
                }
            } else {
                /* overwrite: a file over a file, a link over a link or file, a folder merged into a folder; never across kinds */
                int sdir = S_ISDIR(sst.st_mode), ddir = S_ISDIR(dlst.st_mode);
                if (sdir != ddir) { job_error(j, base_name(src), sdir ? "a file has that name" : "a folder has that name"); j->failed[item] = 1; continue; }
                if (!sdir && !S_ISREG(dlst.st_mode) && !S_ISLNK(dlst.st_mode)) { job_error(j, base_name(src), "cannot overwrite that"); j->failed[item] = 1; continue; }
                j->plan_over = 1;
            }
        }
        if (S_ISDIR(sst.st_mode) && is_inside(src, dst)) {
            job_error(j, base_name(src), "cannot go into itself");
            j->failed[item] = 1;
            continue;
        }
        if (kind == J_MOVE && !j->force_copy && sst.st_dev == dst_st.st_dev && !(j->plan_over && S_ISDIR(sst.st_mode))) {
            if (job_add(j, OP_RENAME, item, src, dst, 0, 0, 0) != 0) { snprintf(err, errsz, "too many files"); return -1; }
            continue;
        }
        if (plan_copy_tree(j, item, src, dst, 0) != 0) { snprintf(err, errsz, "too many files"); return -1; }
        if (kind == J_MOVE && plan_delete_tree(j, item, src, 0) != 0) { snprintf(err, errsz, "too many files"); return -1; }
    }
    j->plan_over = 0;
    return 0;
}

static void item_fail(Job *j, const Op *op, const char *why) {
    j->failed[op->item] = 1;
    job_error(j, base_name(op->src ? op->src : op->dst), why);
}

static void close_copy(Job *j, int remove_partial, const Op *op) {
    if (j->fd_in >= 0) close(j->fd_in);
    if (j->fd_out >= 0) close(j->fd_out);
    if (remove_partial && j->fd_out >= 0 && op->dst) unlink(op->dst);
    j->fd_in = j->fd_out = -1;
}

/* Do one slice of work (about budget_ms). Returns 1 while more remains, 0 when the job is over. */
static int job_step(Job *j, unsigned budget_ms) {
    unsigned deadline = now_ms() + budget_ms;
    if (!j->buf) j->buf = malloc(COPY_CHUNK);
    if (!j->buf) { job_error(j, "copy", "out of memory"); j->cur = j->nops; }
    while (j->cur < j->nops) {
        Op *op = &j->ops[j->cur];
        copy_str(j->current, sizeof j->current, base_name(op->src ? op->src : op->dst));
        int advance = 1;
        if (j->failed[op->item] && op->type != OP_COPY && op->type != OP_MKDIR && op->type != OP_LINK) {
            /* a delete after a failed copy: keep the source */
        } else if (j->failed[op->item] && j->kind != J_DELETE && (op->type == OP_COPY || op->type == OP_MKDIR || op->type == OP_LINK)) {
            /* the rest of a copy whose item already failed: stop adding to the mess */
        } else {
            switch (op->type) {
            case OP_MKDIR:
                if (mkdir(op->dst, (op->mode & 0777) | 0700) != 0) {
                    struct stat ds;
                    if (!(op->over && errno == EEXIST && lstat(op->dst, &ds) == 0 && S_ISDIR(ds.st_mode))) item_fail(j, op, strerror(errno));
                }
                break;
            case OP_LINK: {
                char target[PATH_MAX];
                ssize_t n = readlink(op->src, target, sizeof target - 1);
                if (n < 0) { item_fail(j, op, strerror(errno)); break; }
                target[n] = 0;
                if (op->over) {
                    struct stat ds;
                    if (lstat(op->dst, &ds) == 0 && !S_ISDIR(ds.st_mode)) unlink(op->dst);
                }
                if (symlink(target, op->dst) != 0) item_fail(j, op, strerror(errno));
                break;
            }
            case OP_COPY:
                if (j->fd_in < 0) {
                    j->fd_in = open(op->src, O_RDONLY);
                    if (j->fd_in < 0) { item_fail(j, op, strerror(errno)); break; }
                    int flags = O_WRONLY | O_CREAT | O_EXCL;
                    if (op->over) {
                        struct stat ds;
                        if (lstat(op->dst, &ds) == 0) {
                            /* only a plain file is written over; a link is replaced, never followed */
                            if (S_ISLNK(ds.st_mode)) unlink(op->dst);
                            else if (S_ISREG(ds.st_mode)) flags = O_WRONLY | O_CREAT | O_TRUNC;
                            else { close(j->fd_in); j->fd_in = -1; item_fail(j, op, "cannot overwrite that"); break; }
                        }
                    }
                    j->fd_out = open(op->dst, flags, (op->mode & 0777) | 0600);
                    if (j->fd_out < 0) { int e = errno; close(j->fd_in); j->fd_in = -1; item_fail(j, op, strerror(e)); break; }
                }
                for (;;) {
                    ssize_t r = read(j->fd_in, j->buf, COPY_CHUNK);
                    if (r < 0) { int e = errno; close_copy(j, 1, op); item_fail(j, op, strerror(e)); break; }
                    if (r == 0) {
                        struct timespec ts[2] = {{op->mtime, 0}, {op->mtime, 0}};
                        futimens(j->fd_out, ts);
                        if (close(j->fd_out) != 0) { int e = errno; j->fd_out = -1; close_copy(j, 0, op); unlink(op->dst); item_fail(j, op, strerror(e)); break; }
                        j->fd_out = -1;
                        close_copy(j, 0, op);
                        break;
                    }
                    ssize_t off = 0;
                    while (off < r) {
                        ssize_t w = write(j->fd_out, j->buf + off, (size_t)(r - off));
                        if (w < 0) { if (errno == EINTR) continue; break; }
                        off += w;
                    }
                    if (off < r) { int e = errno ? errno : EIO; close_copy(j, 1, op); item_fail(j, op, strerror(e)); break; }
                    j->done_bytes += r;
                    if (now_ms() >= deadline) { advance = 0; break; }
                }
                break;
            case OP_RMFILE:
                if (unlink(op->src) != 0) item_fail(j, op, strerror(errno));
                break;
            case OP_RMDIR:
                if (rmdir(op->src) != 0) item_fail(j, op, strerror(errno));
                break;
            case OP_RENAME:
                if (rename(op->src, op->dst) != 0) item_fail(j, op, errno == EXDEV ? "different filesystems" : strerror(errno));
                break;
            }
        }
        if (advance) j->cur++;
        if (now_ms() >= deadline) break;
    }
    if (j->cur >= j->nops) {
        if (!j->finished) sync();
        j->finished = 1;
        return 0;
    }
    return 1;
}

/* Stop now: the file being copied is removed, what was done stays. */
static void job_cancel(Job *j) {
    if (j->cur < j->nops && j->ops[j->cur].type == OP_COPY) close_copy(j, 1, &j->ops[j->cur]);
    j->cancelled = 1;
    j->finished = 1;
}

static int job_percent(const Job *j) {
    if (j->kind != J_DELETE && j->total_bytes > 0) return (int)(j->done_bytes * 100 / j->total_bytes);
    return j->nops ? j->cur * 100 / j->nops : 100;
}

static int job_items_ok(const Job *j) {
    int ok = 0;
    for (int i = 0; i < j->nitems; i++) ok += !j->failed[i];
    return ok;
}

/* The one-line result for the reply row, and its style. */
static int job_summary(const Job *j, char *out, size_t cap) {
    static const char *const verb[] = {"Copied", "Moved", "Deleted"};
    char extra[200] = "";
    size_t k = 0;
    if (j->skipped_exists) k += (size_t)snprintf(extra + k, sizeof extra - k, ", %d skipped (name exists)", j->skipped_exists);
    if (j->skipped_special) k += (size_t)snprintf(extra + k, sizeof extra - k, ", %d special files left out", j->skipped_special);
    int ok = job_items_ok(j) - j->skipped_exists;
    if (ok < 0) ok = 0;
    if (j->cancelled) { snprintf(out, cap, "Cancelled after %d of %d items%s", ok, j->nitems, extra); return R3_ST_WARN; }
    if (j->errors) {
        snprintf(out, cap, "%s %d of %d items; %d errors, first: %.160s%s", verb[j->kind], ok, j->nitems, j->errors, j->first_error, extra);
        return R3_ST_ERROR;
    }
    snprintf(out, cap, "%s %d item%s%s", verb[j->kind], ok, ok == 1 ? "" : "s", extra);
    return (j->skipped_exists || j->skipped_special) ? R3_ST_WARN : R3_ST_OK;
}

/* ---- rename and new folder --------------------------------------------------------------------------------------------- */

/* NULL if name is usable as one file name, else why not. */
static const char *name_problem(const char *name) {
    if (!*name) return "the name is empty";
    if (!strcmp(name, ".") || !strcmp(name, "..")) return "that name is reserved";
    if (strchr(name, '/')) return "a name cannot contain /";
    if (strlen(name) > 255) return "the name is too long";
    return NULL;
}

static int do_rename(const char *dir, const char *old, const char *neu, char *err, size_t errsz) {
    const char *bad = name_problem(neu);
    if (bad) { snprintf(err, errsz, "%s", bad); return -1; }
    char a[PATH_MAX], b[PATH_MAX];
    if (path_join(a, sizeof a, dir, old) || path_join(b, sizeof b, dir, neu)) { snprintf(err, errsz, "path too long"); return -1; }
    if (!strcmp(old, neu)) return 0;
    struct stat st;
    if (lstat(b, &st) == 0) { snprintf(err, errsz, "'%s' already exists", neu); return -1; }
    if (rename(a, b) != 0) { snprintf(err, errsz, "%s", strerror(errno)); return -1; }
    return 0;
}

static int do_mkdir(const char *dir, const char *name, char *err, size_t errsz) {
    const char *bad = name_problem(name);
    if (bad) { snprintf(err, errsz, "%s", bad); return -1; }
    char p[PATH_MAX];
    if (path_join(p, sizeof p, dir, name)) { snprintf(err, errsz, "path too long"); return -1; }
    if (mkdir(p, 0755) != 0) { snprintf(err, errsz, "%s", errno == EEXIST ? "that name already exists" : strerror(errno)); return -1; }
    return 0;
}

/* ---- the viewer: whole pages in tabs (Info, the file's content, its text, hex) ------------------------------------------------- */

#define VIEW_W (R3_COLS - 2)
#define VIEW_ROWS (R3_DISPLAY_ROWS - 2)
#define VIEW_MAX_BYTES (4 * 1024 * 1024)
#define VIEW_MAX_LINES 200000
#define PIC_W R3_W                                /* a picture or art page: the whole display view, no frame */
#define PIC_H (R3_DISPLAY_ROWS * R3_CELL_H)
#define PIC_Y (R3_DISPLAY_TOP * R3_CELL_H)

/* Lines of cells: one tab's text. */
typedef struct {
    unsigned char *cells;      /* lines x VIEW_W code page 437 indices */
    unsigned char *fg;         /* lines x VIEW_W colours (0: the body style) */
    unsigned char *len;        /* cells used on each line */
    int n, cap, hex, page, truncated;
    off_t filesize;
    char title[256];
} View;

static void view_free(View *v) {
    free(v->cells);
    free(v->fg);
    free(v->len);
    memset(v, 0, sizeof *v);
}

static int view_line(View *v) {
    if (v->n >= VIEW_MAX_LINES) { v->truncated = 1; return -1; }
    if (v->n == v->cap) {
        int cap = v->cap ? v->cap * 2 : 256;
        unsigned char *c = realloc(v->cells, (size_t)cap * VIEW_W);
        if (c) v->cells = c;
        unsigned char *f = realloc(v->fg, (size_t)cap * VIEW_W);
        if (f) v->fg = f;
        unsigned char *l = realloc(v->len, (size_t)cap);
        if (l) v->len = l;
        if (!c || !f || !l) return -1;
        v->cap = cap;
    }
    memset(v->cells + (size_t)v->n * VIEW_W, 32, VIEW_W);
    memset(v->fg + (size_t)v->n * VIEW_W, 0, VIEW_W);
    v->len[v->n] = 0;
    return v->n++;
}

static void view_put_c(View *v, int line, int ch, int fg) {
    if (v->len[line] < VIEW_W) {
        v->cells[(size_t)line * VIEW_W + v->len[line]] = (unsigned char)ch;
        v->fg[(size_t)line * VIEW_W + v->len[line]++] = (unsigned char)fg;
    }
}

static void view_put(View *v, int line, int ch) { view_put_c(v, line, ch, 0); }

static int view_pages(const View *v) { return v->n ? (v->n + VIEW_ROWS - 1) / VIEW_ROWS : 1; }

enum { AS_AUTO, AS_TEXT, AS_HEX };

/* Bytes as lines: text (UTF-8, UTF-16 with a byte-order mark, or else code page 437 byte for byte) wrapped at VIEW_W, or hex. */
static void view_from_bytes(View *v, const unsigned char *data, size_t got, int as) {
    size_t probe = got < 4096 ? got : 4096;
    int binary = 0, ctrl = 0;
    int utf16 = got >= 2 && ((data[0] == 0xFF && data[1] == 0xFE) || (data[0] == 0xFE && data[1] == 0xFF));
    for (size_t i = 0; i < probe && !utf16; i++) {
        if (data[i] == 0) binary = 1;
        if (data[i] < 9 || (data[i] > 13 && data[i] < 32 && data[i] != 27 && data[i] != 26)) ctrl++;
    }
    if (probe && ctrl * 10 > (int)probe) binary = 1;
    v->hex = as == AS_HEX || (as == AS_AUTO && binary);
    if (v->hex) {
        for (size_t off = 0; off < got; off += 8) {
            int line = view_line(v);
            if (line < 0) break;
            char txt[80];
            int k = snprintf(txt, sizeof txt, "%06zX ", off);
            for (size_t b = 0; b < 8; b++) {
                if (off + b < got) k += snprintf(txt + k, sizeof txt - (size_t)k, " %02X", data[off + b]);
                else k += snprintf(txt + k, sizeof txt - (size_t)k, "   ");
            }
            k += snprintf(txt + k, sizeof txt - (size_t)k, "  |");
            for (size_t b = 0; b < 8 && off + b < got; b++) txt[k++] = (data[off + b] >= 32 && data[off + b] < 127) ? (char)data[off + b] : '.';
            txt[k++] = '|';
            for (int c = 0; c < k; c++) view_put(v, line, (unsigned char)txt[c]);
        }
        if (v->n == 0) view_line(v);
        return;
    }
    char *conv = NULL;
    if (utf16) { /* to UTF-8 first */
        size_t cap = got * 2 + 4;
        conv = malloc(cap);
        if (conv) { utf16_to_utf8(conv, cap, data, got, data[0] == 0xFE); data = (const unsigned char *)conv; got = strlen(conv); }
    }
    int non_ascii, utf8 = utf8_valid(data, got, &non_ascii);
    int line = view_line(v);
    const unsigned char *p = data, *end = data + got;
    if (got >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) p += 3;
    while (line >= 0 && p < end) {
        if (*p == '\n') { p++; line = view_line(v); continue; }
        if (*p == '\r') { p++; continue; }
        if (*p == 26 && !utf8) break; /* DOS end of file: a SAUCE record may follow */
        if (*p == '\t') {
            int stop = (v->len[line] / 4 + 1) * 4;
            p++;
            while (v->len[line] < stop) {
                if (v->len[line] >= VIEW_W) { line = view_line(v); if (line < 0) break; }
                view_put(v, line, 32);
            }
            continue;
        }
        int ch;
        if (utf8) ch = r3_cp437_of(r3_utf8_next(&p, end));
        else { ch = *p < 32 || *p == 127 ? 32 : *p; p++; } /* not UTF-8: the bytes are code page 437, as DOS wrote them */
        if (v->len[line] >= VIEW_W) { line = view_line(v); if (line < 0) break; }
        view_put(v, line, ch);
    }
    free(conv);
    if (v->n == 0) view_line(v);
}

/* A file as text or hex (as), at most VIEW_MAX_BYTES of it. */
static int view_load_as(View *v, const char *path, int as, char *err, size_t errsz) {
    memset(v, 0, sizeof *v);
    int fd = open(path, O_RDONLY);
    if (fd < 0) { snprintf(err, errsz, "%s: %s", base_name(path), strerror(errno)); return -1; }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); snprintf(err, errsz, "%s is not a plain file", base_name(path)); return -1; }
    v->filesize = st.st_size;
    copy_str(v->title, sizeof v->title, base_name(path));
    size_t want = st.st_size > VIEW_MAX_BYTES ? VIEW_MAX_BYTES : (size_t)st.st_size;
    unsigned char *data = malloc(want + 1);
    if (!data) { close(fd); snprintf(err, errsz, "out of memory"); return -1; }
    size_t got = 0;
    while (got < want) {
        ssize_t r = read(fd, data + got, want - got);
        if (r < 0) { if (errno == EINTR) continue; int e = errno; close(fd); free(data); snprintf(err, errsz, "%s", strerror(e)); return -1; }
        if (r == 0) break;
        got += (size_t)r;
    }
    close(fd);
    if ((off_t)got < st.st_size) v->truncated = 1;
    int cut = v->truncated;
    view_from_bytes(v, data, got, as);
    v->truncated |= cut;
    free(data);
    return 0;
}

static int view_load(View *v, const char *path, char *err, size_t errsz) { return view_load_as(v, path, AS_AUTO, err, errsz); }

/* The Info rows as lines: the label in the hint colour, the value after it, wrapped under itself. */
static void view_from_info(View *v, const FInfo *in) {
    enum { KEY_W = 15 };
    for (int i = 0; i < in->n; i++) {
        int line = view_line(v);
        if (line < 0) return;
        unsigned char key[KEY_W + 1], val[600];
        int kn = r3_fit(in->r[i].k, KEY_W, key), vn = r3_decode(in->r[i].v, val, (int)sizeof val);
        for (int c = 0; c < kn; c++) view_put_c(v, line, key[c], R3_LIGHT_CYAN);
        while (v->len[line] < KEY_W + 1) view_put(v, line, ' ');
        for (int c = 0; c < vn; c++) {
            if (v->len[line] >= VIEW_W) {
                line = view_line(v);
                if (line < 0) return;
                while (v->len[line] < KEY_W + 1) view_put(v, line, ' ');
            }
            view_put(v, line, val[c]);
        }
    }
    if (v->n == 0) view_line(v);
}

enum { TAB_LINES, TAB_PICTURE, TAB_ART, TAB_PLAY };
enum { LOAD_READY, LOAD_TEXT, LOAD_HEX };
#define MAX_TABS 4

typedef struct {
    int kind, load;            /* what it shows; LOAD_TEXT/LOAD_HEX: read the file when first shown */
    char name[16];
    View v;
} Tab;

typedef struct {
    char path[PATH_MAX], title[256];
    FType type;
    off_t filesize;
    Tab tab[MAX_TABS];
    int ntabs, cur;
    FImage pic;                /* fitted to PIC_W x PIC_H */
    int pic_w, pic_h;          /* as decoded */
    uint8_t *ase_buf;          /* an Aseprite sprite: its file in memory (ase.h indexes into it), the index, and the frame on show */
    Ase ase;
    int has_ase, frame;
    Art art;
    int art_page;
    Player pl;                 /* the Play tab: a Rec demo, a WAV or a video (player.h) */
    unsigned gen;              /* changes whenever the pixels shown change */
    Arc arc;                   /* the members of an archive, when the Contents tab is a list to pick from */
    int has_arc, arc_tab, arc_line0, sel; /* the tab, the line the first member is on, and the member picked */
} Viewer;

static void viewer_free(Viewer *w) {
    for (int i = 0; i < w->ntabs; i++) view_free(&w->tab[i].v);
    img_free(&w->pic);
    if (w->has_ase) ase_free(&w->ase);
    free(w->ase_buf);
    art_free(&w->art);
    pl_close(&w->pl);
    arc_free(&w->arc);
    unsigned gen = w->gen;
    memset(w, 0, sizeof *w);
    w->gen = gen + 1;
}

static Tab *viewer_tab(Viewer *w) { return &w->tab[w->cur]; }

static Tab *viewer_add(Viewer *w, int kind, const char *name) {
    if (w->ntabs >= MAX_TABS) return NULL;
    Tab *t = &w->tab[w->ntabs++];
    memset(t, 0, sizeof *t);
    t->kind = kind;
    copy_str(t->name, sizeof t->name, name);
    copy_str(t->v.title, sizeof t->v.title, w->title);
    return t;
}

/* Show tab i, reading the file for it the first time. */
static void viewer_show(Viewer *w, int i, char *err, size_t errsz) {
    if (i < 0 || i >= w->ntabs) return;
    if (w->tab[w->cur].kind == TAB_PLAY && w->cur != i) pl_pause(&w->pl, 1);   /* leaving the Play tab stops the sound */
    w->cur = i;
    w->gen++;
    Tab *t = &w->tab[i];
    if (t->load == LOAD_READY) return;
    int as = t->load == LOAD_HEX ? AS_HEX : AS_TEXT;
    t->load = LOAD_READY;
    if (view_load_as(&t->v, w->path, as, err, errsz) != 0) { view_line(&t->v); return; }
}

static int pages_of(const Viewer *w) {
    const Tab *t = &w->tab[w->cur];
    if (t->kind == TAB_ART) return art_pages(&w->art, PIC_H);
    if (t->kind == TAB_PICTURE || t->kind == TAB_PLAY) return 1;
    return view_pages(&t->v);
}

static int page_of(const Viewer *w) {
    const Tab *t = &w->tab[w->cur];
    return t->kind == TAB_ART ? w->art_page : (t->kind == TAB_PICTURE || t->kind == TAB_PLAY) ? 0 : t->v.page;
}

static void set_page(Viewer *w, int page) {
    int pages = pages_of(w);
    if (page < 0) page = 0;
    if (page > pages - 1) page = pages - 1;
    Tab *t = &w->tab[w->cur];
    if (t->kind == TAB_ART) w->art_page = page;
    else if (t->kind == TAB_LINES) t->v.page = page;
    w->gen++;
}

static int is_picture_kind(int k) {
    return k == K_PNG || k == K_JPEG || k == K_GIF || k == K_BMP || k == K_ICO || k == K_TGA || k == K_QOI || k == K_PCX || k == K_PNM;
}

/* How a kind plays (player.h): a Rec demo's frames and a PCM WAV by themselves, other sound and video through ffmpeg, MIDI, modules, music as text and Monkey's Audio
 * (which ffmpeg-min does not read) through nttplay. */
static int play_mode(int k) {
    if (k == K_R3F) return PL_R3F;
    if (k == K_WAV) return PL_WAV;
    if (k == K_MP4 || k == K_AVI || k == K_MKV || k == K_ASF || k == K_FLV || k == K_MPEGPS || k == K_MPEGTS) return PL_VIDEO;
    if (k == K_AIFF || k == K_FLAC || k == K_MP3 || k == K_OGG || k == K_WAVPACK) return PL_AUDIO;
    /* what Neumetik plays, through nttplay (ROADMAP section 27): MIDI, the Tracker's formats, music written as text */
    if (k == K_MIDI || k == K_RMID || k == K_MOD || k == K_S3M || k == K_XM || k == K_IT || k == K_MTM || k == K_STM || k == K_669 || k == K_MED ||
        k == K_OKT || k == K_TRACKER || k == K_UMF || k == K_MUSICTEXT || k == K_APE) return PL_NTT;
    return PL_NONE;
}

/* Pictures drawn by ffmpeg (player.h pl_still) when the unit has one: Info reads their size from the header, ffmpeg gives the pixels. */
static int is_ffmpeg_still_kind(int k) { return k == K_WEBP || k == K_TIFF || k == K_PSD; }

/* The picture ffmpeg decodes, at the size Info read from its header: full.px (w*h ARGB) is allocated, 0; else -1 and `*why`. */
static int still_via_ffmpeg(const char *path, const FInfo *info, FImage *full, const char **why) {
    int sw = 0, sh = 0;
    for (int i = 0; i < info->n; i++) if (!strcmp(info->r[i].k, "Dimensions")) sscanf(info->r[i].v, "%d x %d", &sw, &sh);
    memset(full, 0, sizeof *full);
    if (sw <= 0 || sh <= 0 || (long long)sw * sh > 24000000LL) { *why = "its size is not known or is over 24 megapixels"; return -1; }
    full->px = (uint32_t *)malloc((size_t)sw * sh * sizeof(uint32_t));
    if (!full->px) { *why = "out of memory"; return -1; }
    *why = NULL;
    if (pl_still(path, sw, sh, full->px, why) != 0) { free(full->px); full->px = NULL; return -1; }
    full->w = sw;
    full->h = sh;
    return 0;
}

static int is_art_kind(int k) { return k == K_ANSI || k == K_BINART || k == K_XBIN || k == K_ADF || k == K_IDF; }

/* An archive's members as lines, one each (a long name keeps its end, after "..."), so the line a member is on is its number plus the
 * lines before it. A .deb's control file and a heading come first. Returns the line the first member is on. */
static int view_from_members(View *v, const Arc *arc, const FText *head) {
    if (head && head->s && head->n) view_from_bytes(v, (const unsigned char *)head->s, head->n, AS_TEXT);
    if (v->n == 1 && v->len[0] == 0) v->n = 0; /* view_from_bytes makes one empty line for nothing */
    if (arc->note[0]) {
        int line = view_line(v);
        if (line >= 0) for (const char *c = arc->note; *c; c++) view_put(v, line, (unsigned char)*c);
    }
    int line0 = v->n;
    for (int i = 0; i < arc->n; i++) {
        const ArcMem *m = &arc->m[i];
        int line = view_line(v);
        if (line < 0) break;
        char sz[16], head_s[48];
        if (m->type == AM_DIR) snprintf(sz, sizeof sz, "<DIR>");
        else if (m->type == AM_LINK) snprintf(sz, sizeof sz, "link");
        else fmt_bytes(m->size, sz, sizeof sz);
        int hn = snprintf(head_s, sizeof head_s, "%9s  %-16.16s  ", sz, m->when);
        for (int c = 0; c < hn; c++) view_put(v, line, (unsigned char)head_s[c]);
        unsigned char cells[420];
        int nn = r3_decode(m->name, cells, (int)sizeof cells);
        int room = VIEW_W - hn;
        if (nn <= room) { for (int c = 0; c < nn; c++) view_put(v, line, cells[c]); }
        else {
            for (int c = 0; c < 3; c++) view_put(v, line, '.');
            for (int c = nn - (room - 3); c < nn; c++) view_put(v, line, cells[c]);
        }
    }
    if (arc->more > 0) {
        int line = view_line(v);
        char more[48];
        snprintf(more, sizeof more, "... and %d more", arc->more);
        if (line >= 0) for (const char *c = more; *c; c++) view_put(v, line, (unsigned char)*c);
    }
    if (v->n == 0) view_line(v);
    return line0;
}

/* Draw frame i of the open Aseprite sprite into the Picture tab's picture (fitted like any other); the frame stays as it was on failure. */
static int ase_show_frame(Viewer *w, int i, char *err, size_t errsz) {
    FImage full, fit;
    if (ase_render(&w->ase, i, &full, err, errsz) != 0) return -1;
    if (img_fit(&full, PIC_W, PIC_H, &fit) != 0) { img_free(&full); snprintf(err, errsz, "out of memory"); return -1; }
    img_free(&w->pic);
    w->pic = fit;
    w->pic_w = full.w;
    w->pic_h = full.h;
    w->frame = i;
    w->gen++;
    img_free(&full);
    return 0;
}

/* What `nttplay probe` knows and Info does not say yet: the readers in formats.h go first, a row they made is never repeated. */
static void info_from_probe(FInfo *in, const char *probe, const char *path) {
    static const char *keys[][2] = {{"title", "Title"}, {"artist", "Artist"}, {"album", "Album"}, {"genre", "Genre"}, {"date", "Date"}, {"copyright", "Copyright"},
                                    {"duration", "Duration"}, {"channels", "Channels"}, {"loop", "Loop"}, {"message", "Message"}};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        char v[232], from[32], d[32];
        if (!pl_probe_value(probe, keys[i][0], v, sizeof v)) continue;
        int have = 0;
        for (int r = 0; r < in->n; r++) if (!strcmp(in->r[r].k, keys[i][1])) have = 1;
        if (have) continue;
        if (!strcmp(keys[i][0], "title")) {                  /* a piece with no title of its own is given the file's name: not a tag */
            const char *name = base_name(path), *dot = strrchr(name, '.');
            if (dot && strlen(v) == (size_t)(dot - name) && !strncmp(v, name, strlen(v))) continue;
        }
        if (!strcmp(keys[i][0], "duration")) {
            double secs = strtod(v, NULL);
            if (!(secs > 0 && secs < 1e7)) continue;
            fmt_duration(secs, d, sizeof d);
            info_add(in, keys[i][1], "%s", d);
        } else if (!strcmp(keys[i][0], "channels")) {
            if (atoi(v) > 0) info_add(in, keys[i][1], "%s", v);
        } else if (!strcmp(keys[i][0], "loop")) {
            if (!strcmp(v, "whole")) info_add(in, keys[i][1], "the whole piece");
            else if (!strcmp(v, "from") && pl_probe_value(probe, "loop_start", from, sizeof from)) info_add(in, keys[i][1], "from %.1f s", strtod(from, NULL));
        } else info_add(in, keys[i][1], "%s", v);
    }
}

/* Open a file in the viewer: work out what it is, then make its tabs. Returns -1 (and err) only when it cannot be read at all. */
static int viewer_open_as(Viewer *w, const char *path, const char *title, char *err, size_t errsz) {
    viewer_free(w);
    FFile f;
    if (ff_open(&f, path, err, errsz) != 0) {
        char why[200];
        copy_str(why, sizeof why, err);
        snprintf(err, errsz, "%s: %s", base_name(path), why);
        return -1;
    }
    copy_str(w->path, sizeof w->path, path);
    copy_str(w->title, sizeof w->title, title ? title : base_name(path));
    w->filesize = f.size;
    w->type = ff_identify(&f);
    int k = w->type.kind;
    FInfo info = {0, 0, 0};
    ff_info(&f, w->type, &info);

    Tab *t = viewer_add(w, TAB_LINES, "Info");
    int content = -1;
    if (k == K_ASE) {
        size_t n;
        char why[160] = "";
        w->ase_buf = ff_load(&f, 0, FF_MAX_LOAD, &n);
        if (w->ase_buf && n < (size_t)f.size) snprintf(why, sizeof why, "the file is too big to draw here");
        else if (w->ase_buf && ase_open(&w->ase, w->ase_buf, n, why, sizeof why) == 0) w->has_ase = 1;
        if (w->has_ase && ase_show_frame(w, 0, why, sizeof why) == 0) { content = w->ntabs; viewer_add(w, TAB_PICTURE, "Picture"); }
        else {
            if (w->has_ase) { ase_free(&w->ase); w->has_ase = 0; }
            free(w->ase_buf);
            w->ase_buf = NULL;
            info_add(&info, "Picture", "not shown: %s", why[0] ? why : "the file could not be read");
        }
    } else if (is_picture_kind(k)) {
        size_t n;
        uint8_t *b = ff_load(&f, 0, FF_MAX_LOAD, &n);
        FImage full;
        char why[160] = "";
        if (b && img_decode(img_kind(b, n, f.ext), b, n, &full, why, sizeof why) == 0) {
            if (k == K_JPEG) img_orient(&full, ff_jpeg_orientation(&f));
            w->pic_w = full.w;
            w->pic_h = full.h;
            if (img_fit(&full, PIC_W, PIC_H, &w->pic) == 0) { content = w->ntabs; viewer_add(w, TAB_PICTURE, "Picture"); }
            img_free(&full);
        } else {
            /* a progressive JPEG (not drawn by images.h) goes to ffmpeg, which reads it exactly as a baseline one; arithmetic coding fails there too */
            const char *fwhy = NULL;
            FImage via;
            if (k == K_JPEG && still_via_ffmpeg(path, &info, &via, &fwhy) == 0) {
                img_orient(&via, ff_jpeg_orientation(&f));
                w->pic_w = via.w;
                w->pic_h = via.h;
                if (img_fit(&via, PIC_W, PIC_H, &w->pic) == 0) { content = w->ntabs; viewer_add(w, TAB_PICTURE, "Picture"); }
                img_free(&via);
            }
            if (content < 0) {
                if (k == K_JPEG && fwhy) info_add(&info, "Picture", "not shown: %s; ffmpeg: %s", why[0] ? why : "the file could not be read", fwhy);
                else info_add(&info, "Picture", "not shown: %s", why[0] ? why : "the file could not be read");
            }
        }
        free(b);
    } else if (is_ffmpeg_still_kind(k)) {
        const char *why = NULL;
        FImage full;
        if (still_via_ffmpeg(path, &info, &full, &why) == 0) {
            w->pic_w = full.w;
            w->pic_h = full.h;
            if (img_fit(&full, PIC_W, PIC_H, &w->pic) == 0) { content = w->ntabs; viewer_add(w, TAB_PICTURE, "Picture"); }
            img_free(&full);
        }
        if (content < 0) info_add(&info, "Picture", "not shown: %s", why ? why : "it could not be drawn");
    } else if (is_art_kind(k)) {
        char why[160];
        if (art_load(&w->art, &f, k, why, sizeof why) == 0) { content = w->ntabs; viewer_add(w, TAB_ART, "Art"); }
        else info_add(&info, "Art", "not shown: %s", why);
    }
    if (content < 0 && play_mode(k) != PL_NONE) {
        const char *why = NULL;
        int mode = play_mode(k);
        if (pl_open(&w->pl, path, mode, (double)SDL_GetTicks(), &why) != 0 && mode == PL_WAV) {
            const char *via = NULL;    /* a WAV that is not plain PCM may still play through ffmpeg */
            if (pl_open(&w->pl, path, PL_AUDIO, (double)SDL_GetTicks(), &via) == 0) why = NULL;
        }
        if (w->pl.mode == PL_NTT) info_from_probe(&info, w->pl.probe, path);
        if (w->pl.mode) { content = w->ntabs; viewer_add(w, TAB_PLAY, "Play"); }
        else info_add(&info, "Play", "not played: %s", why ? why : "it could not be opened");
    }
    if (content < 0 && arc_kind_listable(k) && arc_open(&w->arc, path, k) == 0 && w->arc.n > 0) {
        FText head = {0, 0, 0, 0, 0};
        if (k == K_DEB) deb_control_ex(&f, NULL, &head, 0);
        content = w->ntabs;
        w->has_arc = 1;
        w->arc_tab = content;
        Tab *c = viewer_add(w, TAB_LINES, "Contents");
        w->arc_line0 = view_from_members(&c->v, &w->arc, &head);
        text_free(&head);
    } else if (content < 0) {
        arc_free(&w->arc);
    }
    if (content < 0) {
        FText txt = {0, 0, 0, 0, 0};
        uint8_t *raw = NULL;
        size_t rawn = 0;
        char name[32];
        int fc = ff_content(&f, w->type, &txt, &raw, &rawn, name, sizeof name);
        if (fc != FC_NONE) {
            content = w->ntabs;
            Tab *c = viewer_add(w, TAB_LINES, name);
            if (fc == FC_BYTES) view_from_bytes(&c->v, raw, rawn, AS_AUTO);
            else view_from_bytes(&c->v, (const unsigned char *)(txt.s ? txt.s : ""), txt.n, AS_TEXT);
            if (txt.cut) c->v.truncated = 1;
        }
        free(raw);
        text_free(&txt);
    }
    int text = -1;
    if (ff_looks_text(f.head, f.hn) && k != K_EMPTY) {
        text = w->ntabs;
        Tab *s = viewer_add(w, TAB_LINES, content >= 0 && !strcmp(w->tab[content].name, "Text") ? "Source" : "Text");
        s->load = LOAD_TEXT;
    }
    int hex = w->ntabs;
    Tab *h = viewer_add(w, TAB_LINES, "Hex");
    h->load = LOAD_HEX;
    ff_close(&f);
    t = &w->tab[0];
    view_from_info(&t->v, &info);
    info_free(&info);
    for (int i = 0; i < w->ntabs; i++) w->tab[i].v.filesize = w->filesize;
    int first = content >= 0 ? content : text >= 0 ? text : (k == K_UNKNOWN || k == K_EMPTY) ? hex : 0;
    viewer_show(w, first, err, errsz);
    if (w->has_arc) set_page(w, w->arc_line0 / VIEW_ROWS);
    return 0;
}

static int viewer_open(Viewer *w, const char *path, char *err, size_t errsz) { return viewer_open_as(w, path, NULL, err, errsz); }

/* The pixels over the display view while a picture or art tab shows. */
static void viewer_overlay(const Viewer *w, uint32_t *px) {
    const Tab *t = &w->tab[w->cur];
    if (w->ntabs == 0) return;
    if (t->kind == TAB_ART && w->art.ch) {
        art_draw(&w->art, w->art_page, px, PIC_Y, PIC_H);
    } else if (t->kind == TAB_PLAY && w->pl.has_video && w->pl.px) {
        memcpy(px + (size_t)PIC_Y * R3_W, w->pl.px, (size_t)PIC_W * PIC_H * sizeof(uint32_t));
    } else if (t->kind == TAB_PICTURE && w->pic.px) {
        for (int y = 0; y < PIC_H; y++) memset(px + (size_t)(PIC_Y + y) * R3_W, 0, R3_W * sizeof(uint32_t));
        int x0 = (PIC_W - w->pic.w) / 2, y0 = PIC_Y + (PIC_H - w->pic.h) / 2;
        for (int y = 0; y < w->pic.h; y++) {
            uint32_t *dst = px + (size_t)(y0 + y) * R3_W + x0;
            memcpy(dst, w->pic.px + (size_t)y * w->pic.w, (size_t)w->pic.w * sizeof(uint32_t));
        }
    }
}

/* ---- the application ---------------------------------------------------------------------------------------------------------- */

enum { M_BROWSE, M_MENU, M_CONFIRM, M_INPUT, M_VIEW, M_JOB, M_THEME, M_CONFLICT, M_MAIN, M_ABOUT, M_KEYMAP, M_RPTASK };
enum { C_VIEW, C_COPY, C_MOVE, C_RENAME, C_MKDIR, C_DELETE, C_TAGALL, C_UNTAG, C_SORT, C_HIDDEN, C_SWAP, C_SAME, C_FILECOLORS, C_FILEICONS, C_COUNT };

static const struct { const char *label, *key; } MENU[C_COUNT] = {
    {"View", "F3"}, {"Copy", "F5"}, {"Move", "F6"}, {"Rename", "F2"}, {"Make directory", "F7"}, {"Delete", "F8"},
    {"Tag all", ""}, {"Untag all", ""}, {"Sort by", ""}, {"Hidden files", ""}, {"Swap panels", ""},
    {"Other panel: this folder", ""}, {"File colours", ""}, {"File icons", ""},
};

#define VIEW_DEPTH 4
typedef struct {
    char path[PATH_MAX], title[256], tmpfile[PATH_MAX], tmpdir[PATH_MAX];
    int sel, tab, page;
} ViewFrame;

typedef struct {
    Pane p[2];
    int act;
    Opts opt;
    int mode, quit;
    char reply[512];
    int reply_style;
    int menu_sel;
    /* confirmation */
    int conf_sel, conf_cmd;
    /* a name that exists at the destination: Overwrite, Keep both or Skip, asked for each */
    char **cf_srcs;
    unsigned char *cf_pol;
    int cf_n, cf_i, cf_sel, cf_kind;
    char conf_title[128], conf_yes[192];
    /* a line being typed */
    char buf[256];
    int in_cmd;
    char in_prompt[200], in_old[256];
    /* the viewer and the running job */
    Viewer view;
    ViewFrame vstack[VIEW_DEPTH]; /* the archives above the file in the viewer, which B goes back to */
    int vdepth;
    char vtmpfile[PATH_MAX], vtmpdir[PATH_MAX]; /* the viewer's file when it was taken out of an archive */
    Job job;
    int job_active;
    char **job_srcs;
    int job_nsrcs;
    char job_dst[PATH_MAX];
    /* rule 17: the mapping's reader, the main menu (L1+R1), the Keymap, where the menu was opened from, a device report asked for */
    R3Input in;
    R3MainMenu mm;
    R3Keymap km;
    int mm_from, pending_report;
    /* colour: the theme in use (an index into r3_themes), the one the picker is on, and whether files are coloured by kind (0: yes) */
    int theme, theme_sel, no_file_colors, no_file_icons;
    /* where a blocking open draws its wait screen (set by main; NULL in tests and unattended runs, which just run it), and a test's stand-in */
    R3Video *wait_video; SDL_Renderer *wait_r; void (*wait_hook)(const R3Screen *); int wait_threaded;
    Uint32 job_t0;
} App;

static void say(App *a, int style, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(App *a, int style, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->reply, sizeof a->reply, fmt, ap);
    va_end(ap);
    a->reply_style = style;
}

/* ---- app data (CLAUDE.md rule 16, docs/APP-DATA.md): Commander's own files (settings.conf, r36s-report.txt, Demo/) live in the folder
 * r3_appdata_init settled on at start, $R3I6NOS_APP_DATA: the data card's Commander folder when a valid data card is in, else the system card's.
 * Never built from "/roms" here, except by a run that did not settle one (--screenshot, a test), which keeps the old place. */

static void app_data_dir(char *out, size_t cap) {
    const char *d = getenv("R3I6NOS_APP_DATA");
    if (d && *d) { copy_str(out, cap, d); return; }
    const char *roms = getenv("R3I6NOS_ROMS") && *getenv("R3I6NOS_ROMS") ? getenv("R3I6NOS_ROMS") : "/roms";
    snprintf(out, cap, "%s/Commander", roms);
}

/* ---- settings: the colour theme and the file colours, kept in <app data>/settings.conf (R3I6NOS_COMMANDER_CONF names another) ------------ */

static void settings_path(char *out, size_t cap) {
    const char *conf = getenv("R3I6NOS_COMMANDER_CONF");
    if (conf && *conf) { copy_str(out, cap, conf); return; }
    char dir[PATH_MAX];
    app_data_dir(dir, sizeof dir);
    snprintf(out, cap, "%s/settings.conf", dir);
}

/* "theme=<name>", "file_colours=on|off" and "file_icons=on|off", one a line; anything else is ignored. Sets the palette. No file, or a name no theme has: the defaults (Nord). */
static void load_settings(App *a) {
    char path[PATH_MAX], line[256];
    { int nord = r3_theme_find("Nord"); a->theme = nord >= 0 ? nord : 0; } /* Nord is the default colour theme (the UI kit, 2026-12-03); a saved choice below replaces it */
    a->no_file_colors = 0;
    a->no_file_icons = 0;
    settings_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "theme=", 6)) { int t = r3_theme_find(line + 6); if (t >= 0) a->theme = t; }
            else if (!strcmp(line, "file_colours=off")) a->no_file_colors = 1;
            else if (!strcmp(line, "file_icons=off")) a->no_file_icons = 1;
        }
        fclose(f);
    }
    r3_theme_apply(a->theme);
}

/* Written whole to a new file and renamed over the old, so a pulled card never leaves half a file. 0: saved. */
static int save_settings(const App *a) {
    char path[PATH_MAX], tmp[PATH_MAX + 8];
    settings_path(path, sizeof path);
    copy_str(tmp, sizeof tmp, path);
    char *slash = strrchr(tmp, '/');
    if (slash) { *slash = 0; if (mkdir(tmp, 0777) != 0 && errno != EEXIST) return -1; *slash = '/'; }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    int ok = fprintf(f, "theme=%s\nfile_colours=%s\nfile_icons=%s\n", r3_themes[a->theme].name, a->no_file_colors ? "off" : "on", a->no_file_icons ? "off" : "on") > 0;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, path) != 0) { unlink(tmp); return -1; }
    return 0;
}

static Pane *cur(App *a) { return &a->p[a->act]; }
static Pane *other(App *a) { return &a->p[1 - a->act]; }

static void refresh(App *a, int which, const char *keep) {
    char err[256];
    if (pane_load(&a->p[which], &a->opt, keep, err, sizeof err) != 0) say(a, R3_ST_ERROR, "%s", err);
}

static void refresh_all(App *a) {
    refresh(a, 0, NULL);
    refresh(a, 1, NULL);
}

/* ---- a wait that blocks (rule 18): open a big file, list or extract from an archive, plan a big folder ------------------------------------------------ */

/* The work runs on a thread and the main one draws: the file's name and size, a moving indicator and the seconds (the total of a decode is unknown
 * until it ends, so the bar cannot be a percentage). Under 400 ms nothing is drawn (no flicker for the usual file). No cancel: the work cannot be
 * interrupted from outside, and no input is read meanwhile. With no window (tests, --report) it runs on the caller's thread. */
typedef struct { int (*fn)(void *); void *arg; int rc; SDL_atomic_t done; } Blocking;

static int blocking_main(void *p) {
    Blocking *b = p;
    b->rc = b->fn(b->arg);
    SDL_AtomicSet(&b->done, 1);
    return 0;
}

static int run_blocking(App *a, const char *what, const char *name, unsigned long long size, int (*fn)(void *), void *arg) {
    if (!(a->wait_video && a->wait_r) && !a->wait_hook && !a->wait_threaded) return fn(arg);
    Blocking b = {fn, arg, 0, {0}};
    SDL_Thread *th = SDL_CreateThread(blocking_main, "commander-wait", &b);
    if (!th) return fn(arg);
    Uint32 t0 = SDL_GetTicks();
    int drawn = 0;
    while (!SDL_AtomicGet(&b.done)) {
        SDL_Delay(25);
        Uint32 ms = SDL_GetTicks() - t0;
        if (ms < 400 || ms / 100 == (Uint32)drawn) continue;
        drawn = (int)(ms / 100);
        char l1[96], l2[96], stat[32];
        R3Screen s;
        char sz[16];
        fmt_size(size, sz, sizeof sz);
        snprintf(l1, sizeof l1, "%s", name);
        if (size) snprintf(l2, sizeof l2, "%s bytes: this can take a while.", sz);
        else snprintf(l2, sizeof l2, "This can take a while.");
        snprintf(stat, sizeof stat, "%u s", (unsigned)(ms / 1000));
        r3_wait_screen_t(&s, "Commander", what, what, l1, l2, "Working...", -1, (int)(ms / 250), stat, NULL);
        if (a->wait_hook) a->wait_hook(&s);
        else r3_video_draw(a->wait_video, a->wait_r, &s, 1);
        SDL_PumpEvents();
    }
    SDL_WaitThread(th, NULL);
    return b.rc;
}

typedef struct { Viewer *w; const char *path, *title; char *err; size_t errsz; } OpenArgs;
static int open_main(void *p) { OpenArgs *o = p; return viewer_open_as(o->w, o->path, o->title, o->err, o->errsz); }

/* viewer_open_as, as a wait when the file is big or slow to read. */
static int viewer_open_wait(App *a, const char *path, const char *title, char *err, size_t errsz) {
    struct stat st;
    unsigned long long size = stat(path, &st) == 0 ? (unsigned long long)st.st_size : 0;
    OpenArgs o = {&a->view, path, title, err, errsz};
    return run_blocking(a, "Opening", base_name(path), size, open_main, &o);
}

typedef struct { const Arc *arc; int idx; size_t *n; char *why; size_t whysz; uint8_t *out; } ReadArgs;
static int read_main(void *p) { ReadArgs *r = p; r->out = arc_read(r->arc, r->idx, r->n, r->why, r->whysz); return r->out != NULL; }

/* arc_read, as a wait: the member's name and size shown while it is decompressed. */
static uint8_t *arc_read_wait(App *a, const char *what, const char *name, unsigned long long size, const Arc *arc, int idx, size_t *n, char *why, size_t whysz) {
    ReadArgs ra = {arc, idx, n, why, whysz, NULL};
    run_blocking(a, what, name, size, read_main, &ra);
    return ra.out;
}

/* ---- opening and extracting an archive's members from the viewer's Contents list ---------------------------------------------- */

static void tmp_remove(char *file, char *dir) {
    if (file[0]) unlink(file);
    if (dir[0]) rmdir(dir);
    file[0] = dir[0] = 0;
}

/* Close the viewer and every archive above it, taking away the files made to show members. */
static void viewer_close_all(App *a) {
    viewer_free(&a->view);
    tmp_remove(a->vtmpfile, a->vtmpdir);
    for (int i = 0; i < a->vdepth; i++) tmp_remove(a->vstack[i].tmpfile, a->vstack[i].tmpdir);
    a->vdepth = 0;
}

/* B in the viewer: back to the archive a member was opened from, or out of the viewer. */
static void viewer_up(App *a) {
    if (a->vdepth == 0) { a->mode = M_BROWSE; viewer_free(&a->view); return; }
    ViewFrame *fr = &a->vstack[--a->vdepth];
    tmp_remove(a->vtmpfile, a->vtmpdir);
    char err[256];
    if (viewer_open_wait(a, fr->path, fr->title, err, sizeof err) != 0) {
        say(a, R3_ST_ERROR, "%s", err);
        tmp_remove(fr->tmpfile, fr->tmpdir);
        viewer_close_all(a);
        a->mode = M_BROWSE;
        return;
    }
    copy_str(a->vtmpfile, sizeof a->vtmpfile, fr->tmpfile);
    copy_str(a->vtmpdir, sizeof a->vtmpdir, fr->tmpdir);
    fr->tmpfile[0] = fr->tmpdir[0] = 0;
    char e2[64] = "";
    viewer_show(&a->view, fr->tab, e2, sizeof e2);
    if (a->view.has_arc) {
        a->view.sel = fr->sel < a->view.arc.n ? fr->sel : 0;
        set_page(&a->view, fr->page);
    }
}

/* A member's name as a plain file name: what follows the last /, with nothing a file system would refuse for control characters. */
static void member_file_name(const char *name, char *out, size_t cap) {
    const char *b = strrchr(name, '/');
    b = b ? b + 1 : name;
    size_t k = 0;
    for (; *b && k + 1 < cap && k < 200; b++) out[k++] = (unsigned char)*b < 32 || *b == 127 ? '_' : *b;
    out[k] = 0;
    if (!k || !strcmp(out, ".") || !strcmp(out, "..")) copy_str(out, cap, "member");
}

static int write_file_excl(const char *path, const uint8_t *b, size_t n, mode_t mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, mode);
    if (fd < 0) return -1;
    size_t done = 0;
    while (done < n) {
        ssize_t w = write(fd, b + done, n - done);
        if (w < 0) { if (errno == EINTR) continue; int e = errno; close(fd); unlink(path); errno = e; return -1; }
        done += (size_t)w;
    }
    if (close(fd) != 0) { int e = errno; unlink(path); errno = e; return -1; }
    return 0;
}

/* A on a member: take it out into a temporary file and open that in the viewer; B comes back to the list. */
static void member_open(App *a) {
    Viewer *w = &a->view;
    if (w->sel < 0 || w->sel >= w->arc.n) return;
    const ArcMem *m = &w->arc.m[w->sel];
    char fname[256], why[160];
    member_file_name(m->name, fname, sizeof fname);
    if (a->vdepth >= VIEW_DEPTH) { say(a, R3_ST_WARN, "Archives inside archives open %d deep at most", VIEW_DEPTH); return; }
    size_t n;
    uint8_t *b = arc_read_wait(a, "Opening", fname, (unsigned long long)m->size, &w->arc, w->sel, &n, why, sizeof why);
    if (!b) { say(a, R3_ST_WARN, "%s: %s", fname, why); return; }
    const char *root = getenv("TMPDIR");
    char dir[PATH_MAX], file[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/commander-XXXXXX", root && *root ? root : "/tmp");
    if (!mkdtemp(dir)) { say(a, R3_ST_ERROR, "Cannot make a temporary folder: %s", strerror(errno)); free(b); return; }
    path_join(file, sizeof file, dir, fname);
    if (write_file_excl(file, b, n, 0600) != 0) {
        say(a, R3_ST_ERROR, "Cannot write a temporary file: %s", strerror(errno));
        rmdir(dir);
        free(b);
        return;
    }
    free(b);
    char title[256];
    const char *parent = strstr(w->title, " > ");
    while (parent && strstr(parent + 3, " > ")) parent = strstr(parent + 3, " > ");
    snprintf(title, sizeof title, "%.60s > %.150s", parent ? parent + 3 : w->title, m->name);
    ViewFrame *fr = &a->vstack[a->vdepth];
    copy_str(fr->path, sizeof fr->path, w->path);
    copy_str(fr->title, sizeof fr->title, w->title);
    copy_str(fr->tmpfile, sizeof fr->tmpfile, a->vtmpfile);
    copy_str(fr->tmpdir, sizeof fr->tmpdir, a->vtmpdir);
    fr->sel = w->sel;
    fr->tab = w->cur;
    fr->page = page_of(w);
    a->vdepth++;
    copy_str(a->vtmpfile, sizeof a->vtmpfile, file);
    copy_str(a->vtmpdir, sizeof a->vtmpdir, dir);
    char err[256];
    if (viewer_open_wait(a, file, title, err, sizeof err) != 0) {
        viewer_up(a); /* back to the list, and the file made for it is removed */
        say(a, R3_ST_ERROR, "%s", err);
    }
}

/* Start on a member: write it into the other panel's folder, under its own name; never over a file that is there. */
static void member_extract(App *a) {
    Viewer *w = &a->view;
    if (w->sel < 0 || w->sel >= w->arc.n) return;
    const ArcMem *m = &w->arc.m[w->sel];
    char fname[256], why[160], dest[PATH_MAX];
    member_file_name(m->name, fname, sizeof fname);
    size_t n;
    uint8_t *b = arc_read_wait(a, "Extracting", fname, (unsigned long long)m->size, &w->arc, w->sel, &n, why, sizeof why);
    if (!b) { say(a, R3_ST_WARN, "%s: %s", fname, why); return; }
    Pane *to = other(a);
    path_join(dest, sizeof dest, to->path, fname);
    struct stat st;
    if (lstat(dest, &st) == 0) { say(a, R3_ST_WARN, "%s is already in the other panel: not overwritten", fname); free(b); return; }
    if (write_file_excl(dest, b, n, 0644) != 0) { say(a, R3_ST_ERROR, "Cannot extract %s: %s", fname, strerror(errno)); free(b); return; }
    free(b);
    char sz[16];
    fmt_size(n, sz, sizeof sz);
    say(a, R3_ST_OK, "Extracted %s (%s bytes) to the other panel", fname, sz);
    refresh(a, 1 - a->act, fname);
}

/* Up/Down pick the member above or below; L1/R1 a page. The page follows the pick. */
static void list_move(Viewer *w, int action) {
    int n = w->arc.n, sel = w->sel;
    if (action == R3_UP) sel--;
    else if (action == R3_DOWN) sel++;
    else if (action == R3_PAGEUP) sel -= VIEW_ROWS;
    else if (action == R3_PAGEDOWN) sel += VIEW_ROWS;
    else if (action == R3_HOME) sel = 0;
    else if (action == R3_END) sel = n - 1;
    if (sel < 0) sel = 0;
    if (sel > n - 1) sel = n - 1;
    w->sel = sel;
    if (action == R3_HOME) set_page(w, 0);
    else set_page(w, (w->arc_line0 + sel) / VIEW_ROWS);
}

static void app_init(App *a, const char *left, const char *right) {
    char err[256];
    memset(a, 0, sizeof *a);
    a->job.fd_in = a->job.fd_out = -1;
    r3_input_init(&a->in);
    r3_mm_init(&a->mm, 0);          /* Benchmark is hidden: the report times the playback and the identifying, there is no separate benchmark yet */
    a->mm.own[a->mm.n_own++] = "Commands";
    const char *start[2] = {left, right};
    for (int i = 0; i < 2; i++) {
        if (pane_cd(&a->p[i], &a->opt, start[i], NULL, err, sizeof err) != 0 && pane_cd(&a->p[i], &a->opt, "/", NULL, err, sizeof err) != 0)
            fprintf(stderr, "commander: cannot read %s: %s\n", start[i], err);
    }
}

static void app_free(App *a) {
    pane_free(&a->p[0]);
    pane_free(&a->p[1]);
    viewer_close_all(a);
    job_free(&a->job);
    for (int i = 0; i < a->job_nsrcs; i++) free(a->job_srcs[i]);
    free(a->job_srcs);
}

/* The full paths to work on: the tagged entries of the active panel, else the one under the cursor. Never "..". */
static int targets(App *a, char ***out) {
    Pane *p = cur(a);
    int tagged = pane_tagged(p), n = 0;
    char **list = calloc((size_t)(p->n > 0 ? p->n : 1), sizeof *list);
    if (!list) return -1;
    for (int i = 0; i < p->n; i++) {
        int use = tagged ? p->e[i].tagged : (i == p->sel);
        if (!use || !strcmp(p->e[i].name, "..")) continue;
        char full[PATH_MAX];
        if (path_join(full, sizeof full, p->path, p->e[i].name)) continue;
        list[n] = strdup(full);
        if (!list[n]) break;
        n++;
    }
    *out = list;
    return n;
}

static void free_list(char **l, int n) {
    for (int i = 0; i < n; i++) free(l[i]);
    free(l);
}

static void open_confirm(App *a, int cmd, const char *title, const char *yes, int sel) {
    a->mode = M_CONFIRM;
    a->conf_cmd = cmd;
    a->conf_sel = sel;
    copy_str(a->conf_title, sizeof a->conf_title, title);
    copy_str(a->conf_yes, sizeof a->conf_yes, yes);
}

static void open_input(App *a, int cmd, const char *prompt, const char *initial, const char *old) {
    a->mode = M_INPUT;
    a->in_cmd = cmd;
    copy_str(a->in_prompt, sizeof a->in_prompt, prompt);
    copy_str(a->buf, sizeof a->buf, initial);
    copy_str(a->in_old, sizeof a->in_old, old ? old : "");
}

/* Does the name of src exist in the destination folder (and is not src itself)? */
static int name_exists_there(const char *src, const char *dstdir) {
    char dst[PATH_MAX];
    struct stat ss, ds;
    if (path_join(dst, sizeof dst, dstdir, base_name(src)) || lstat(dst, &ds) != 0) return 0;
    return !(lstat(src, &ss) == 0 && ss.st_dev == ds.st_dev && ss.st_ino == ds.st_ino);
}

static void conflict_free(App *a) {
    free_list(a->cf_srcs, a->cf_n);
    free(a->cf_pol);
    a->cf_srcs = NULL;
    a->cf_pol = NULL;
    a->cf_n = 0;
}

typedef struct { Job *j; int kind; char **srcs; int n; const char *dst; char *err; size_t errsz; } PlanArgs;
static int plan_main(void *p) { PlanArgs *x = p; return job_plan(x->j, x->kind, x->srcs, x->n, x->dst, x->err, x->errsz); }

/* Plan and run the job; a->cf_pol (or NULL) says what to do with names that exist. Takes srcs (n of them). */
static void launch_job(App *a, int kind, char **srcs, int n, const unsigned char *pol) {
    job_free(&a->job);
    a->job.fd_in = a->job.fd_out = -1;
    a->job.policy = pol;
    char err[256] = "";
    const char *dst = kind == J_DELETE ? NULL : other(a)->path;
    PlanArgs pa = {&a->job, kind, srcs, n, dst, err, sizeof err};
    if (run_blocking(a, kind == J_DELETE ? "Deleting" : kind == J_MOVE ? "Moving" : "Copying", "Counting the files first", 0, plan_main, &pa) != 0) {
        free_list(srcs, n);
        job_free(&a->job);
        say(a, R3_ST_ERROR, "%s", err);
        a->mode = M_BROWSE;
        return;
    }
    for (int i = 0; i < a->job_nsrcs; i++) free(a->job_srcs[i]);
    free(a->job_srcs);
    a->job_srcs = srcs;
    a->job_nsrcs = n;
    a->job_active = 1;
    a->job_t0 = SDL_GetTicks();
    a->mode = M_JOB;
}

/* The next item from `from` on whose name exists in the other panel's folder, or -1. */
static int conflict_find(const App *a, int from) {
    for (int i = from; i < a->cf_n; i++)
        if (name_exists_there(a->cf_srcs[i], other((App *)a)->path)) return i;
    return -1;
}

/* Start the job that was confirmed. A copy or move onto names that exist first asks, for each, what to do. */
static void start_job(App *a, int kind) {
    char **srcs;
    int n = targets(a, &srcs);
    if (n <= 0) { if (n == 0) free(srcs); say(a, R3_ST_WARN, "Nothing selected"); a->mode = M_BROWSE; return; }
    if (kind != J_DELETE) {
        conflict_free(a);
        a->cf_srcs = srcs;
        a->cf_n = n;
        a->cf_pol = calloc((size_t)n, 1);
        a->cf_kind = kind;
        a->cf_i = a->cf_pol ? conflict_find(a, 0) : -1;
        if (a->cf_i >= 0) { a->cf_sel = 0; a->mode = M_CONFLICT; return; }
        /* nothing exists there: no questions; the job owns the list now */
        free(a->cf_pol);
        a->cf_srcs = NULL;
        a->cf_pol = NULL;
        a->cf_n = 0;
    }
    launch_job(a, kind, srcs, n, NULL);
}

/* The answer for the name being asked about; asks the next, or starts the job after the last. */
static void conflict_answer(App *a, int pol) {
    a->cf_pol[a->cf_i] = (unsigned char)pol;
    a->cf_i = conflict_find(a, a->cf_i + 1);
    a->cf_sel = 0;
    if (a->cf_i >= 0) return;
    char **srcs = a->cf_srcs;
    int n = a->cf_n;
    unsigned char *polv = a->cf_pol;
    a->cf_srcs = NULL;
    a->cf_pol = NULL;
    a->cf_n = 0;
    launch_job(a, a->cf_kind, srcs, n, polv);
    a->job.policy = NULL;                   /* it was read while planning */
    free(polv);
}

static void finish_job(App *a) {
    char msg[512];
    int style = job_summary(&a->job, msg, sizeof msg);
    say(a, style, "%s", msg);
    a->job_active = 0;
    a->mode = M_BROWSE;
    for (int i = 0; i < 2; i++) refresh(a, i, NULL);
    if (a->job.kind != J_DELETE || a->job.errors == 0)
        for (int i = 0; i < a->p[a->act].n; i++) a->p[a->act].e[i].tagged = 0;
    job_free(&a->job);
}

static void run_cmd(App *a, int cmd);

/* One slice of a running job; called from the main loop. */
static void app_tick(App *a, unsigned budget_ms) {
    if (a->mode == M_VIEW && a->view.ntabs && a->view.tab[a->view.cur].kind == TAB_PLAY) {
        if (pl_pump(&a->view.pl, (double)SDL_GetTicks())) a->view.gen++;
        return;
    }
    if (a->mode != M_JOB || !a->job_active) return;
    if (!job_step(&a->job, budget_ms) || a->job.finished) finish_job(a);
}

/* A Play tab is playing: the loop wakes about every frame. */
static int app_playing(const App *a) {
    return a->mode == M_VIEW && a->view.ntabs && a->view.tab[a->view.cur].kind == TAB_PLAY && a->view.pl.playing && !a->view.pl.ended;
}

static void run_cmd(App *a, int cmd) {
    Pane *p = cur(a);
    Entry *e = (p->n > 0) ? &p->e[p->sel] : NULL;
    char title[128], yes[192];
    char **t;
    int n;
    switch (cmd) {
    case C_VIEW: {
        if (!e || !strcmp(e->name, "..")) { say(a, R3_ST_WARN, "Pick a file to view"); break; }
        if (e->is_dir) { say(a, R3_ST_WARN, "%s is a folder: A opens it", e->name); break; }
        char full[PATH_MAX], err[256];
        path_join(full, sizeof full, p->path, e->name);
        if (viewer_open_wait(a, full, NULL, err, sizeof err) != 0) { say(a, R3_ST_ERROR, "%s", err); break; }
        a->mode = M_VIEW;
        break;
    }
    case C_COPY:
    case C_MOVE:
        n = targets(a, &t);
        if (n <= 0) { if (n == 0) free(t); say(a, R3_ST_WARN, "Nothing selected: pick a file or tag some with X"); break; }
        free_list(t, n);
        if (!strcmp(p->path, other(a)->path)) { say(a, R3_ST_WARN, "Both panels show the same folder: change the other one first"); break; }
        snprintf(title, sizeof title, "%s %d item%s?", cmd == C_COPY ? "Copy" : "Move", n, n == 1 ? "" : "s");
        {
            char dest[128];
            utf8_tail(other(a)->path, 26, dest, sizeof dest);
            snprintf(yes, sizeof yes, "Yes, %s to %s", cmd == C_COPY ? "copy" : "move", dest);
        }
        open_confirm(a, cmd, title, yes, 0);
        break;
    case C_DELETE: {
        n = targets(a, &t);
        if (n <= 0) { if (n == 0) free(t); say(a, R3_ST_WARN, "Nothing selected: pick a file or tag some with X"); break; }
        int dirs = 0;
        for (int i = 0; i < n; i++) {
            struct stat st;
            if (lstat(t[i], &st) == 0 && S_ISDIR(st.st_mode)) dirs++;
        }
        free_list(t, n);
        snprintf(title, sizeof title, "Delete %d item%s?", n, n == 1 ? "" : "s");
        snprintf(yes, sizeof yes, dirs ? "Yes, delete (folders and all inside)" : "Yes, delete (cannot be undone)");
        open_confirm(a, cmd, title, yes, 1);
        break;
    }
    case C_RENAME:
        if (!e || !strcmp(e->name, "..")) { say(a, R3_ST_WARN, "Pick something to rename"); break; }
        snprintf(title, sizeof title, "Rename %.100s to:", e->name);
        open_input(a, cmd, title, e->name, e->name);
        break;
    case C_MKDIR:
        open_input(a, cmd, "New folder name:", "New folder", NULL);
        break;
    case C_FILECOLORS:
        a->no_file_colors = !a->no_file_colors;
        if (save_settings(a) == 0) say(a, R3_ST_OK, "File colours %s", a->no_file_colors ? "off" : "on");
        else say(a, R3_ST_WARN, "File colours %s (not saved: cannot write the settings)", a->no_file_colors ? "off" : "on");
        break;
    case C_FILEICONS:
        a->no_file_icons = !a->no_file_icons;
        if (save_settings(a) == 0) say(a, R3_ST_OK, "File icons %s", a->no_file_icons ? "off" : "on");
        else say(a, R3_ST_WARN, "File icons %s (not saved: cannot write the settings)", a->no_file_icons ? "off" : "on");
        break;
    case C_TAGALL:
        for (int i = 0; i < p->n; i++) p->e[i].tagged = strcmp(p->e[i].name, "..") != 0;
        say(a, R3_ST_HINT, "%d tagged", pane_tagged(p));
        break;
    case C_UNTAG:
        for (int i = 0; i < p->n; i++) p->e[i].tagged = 0;
        say(a, R3_ST_HINT, "Nothing tagged");
        break;
    case C_SORT:
        a->opt.sort = (a->opt.sort + 1) % 3;
        refresh_all(a);
        say(a, R3_ST_HINT, "Sorted by %s", SORT_NAMES[a->opt.sort]);
        break;
    case C_HIDDEN:
        a->opt.hidden = !a->opt.hidden;
        refresh_all(a);
        say(a, R3_ST_HINT, "Hidden files %s", a->opt.hidden ? "shown" : "hidden");
        break;
    case C_SWAP: {
        Pane tmp = a->p[0];
        a->p[0] = a->p[1];
        a->p[1] = tmp;
        say(a, R3_ST_HINT, "Panels swapped");
        break;
    }
    case C_SAME: {
        char err[256];
        if (pane_cd(other(a), &a->opt, p->path, NULL, err, sizeof err) != 0) say(a, R3_ST_ERROR, "%s", err);
        else say(a, R3_ST_HINT, "Other panel is here too");
        break;
    }
    }
}

static const char CHARS[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ._-()[]+,&'~";

/* Step the last character of the typed line through CHARS (by delta), or start with one. */
static void input_cycle(App *a, int delta) {
    size_t n = strlen(a->buf);
    int idx = -1;
    if (n > 0) {
        const char *at = strchr(CHARS, a->buf[n - 1]);
        if (at && a->buf[n - 1]) idx = (int)(at - CHARS);
    }
    int total = (int)strlen(CHARS);
    if (n == 0 || idx < 0) {
        if (n + 1 < sizeof a->buf) { a->buf[n] = CHARS[0]; a->buf[n + 1] = 0; }
        return;
    }
    a->buf[n - 1] = CHARS[((idx + delta) % total + total) % total];
}

static void input_backspace(App *a) {
    size_t n = strlen(a->buf);
    while (n > 0 && ((unsigned char)a->buf[n - 1] & 0xC0) == 0x80) n--;
    if (n > 0) n--;
    a->buf[n] = 0;
}

/* Typed text (a keyboard); only a line being typed takes it. */
static void app_text(App *a, const char *utf8) {
    if (a->mode != M_INPUT) return;
    size_t n = strlen(a->buf), m = strlen(utf8);
    if (n + m < sizeof a->buf) memcpy(a->buf + n, utf8, m + 1);
}

static void accept_input(App *a) {
    char err[256];
    Pane *p = cur(a);
    if (a->in_cmd == C_RENAME) {
        if (do_rename(p->path, a->in_old, a->buf, err, sizeof err) != 0) { say(a, R3_ST_ERROR, "Not renamed: %s", err); a->mode = M_BROWSE; return; }
        refresh(a, a->act, a->buf);
        refresh(a, 1 - a->act, NULL);
        say(a, R3_ST_OK, "Renamed to %s", a->buf);
    } else {
        if (do_mkdir(p->path, a->buf, err, sizeof err) != 0) { say(a, R3_ST_ERROR, "No folder made: %s", err); a->mode = M_BROWSE; return; }
        refresh(a, a->act, a->buf);
        refresh(a, 1 - a->act, NULL);
        say(a, R3_ST_OK, "Made folder %s", a->buf);
    }
    a->mode = M_BROWSE;
}

static void browse_action(App *a, int action) {
    Pane *p = cur(a);
    Entry *e = p->n > 0 ? &p->e[p->sel] : NULL;
    char err[256], full[PATH_MAX];
    switch (action) {
    case R3_UP: case R3_DOWN: case R3_PAGEUP: case R3_PAGEDOWN: case R3_HOME: case R3_END:
        p->sel = r3_list_key(p->sel, p->n, PANE_ROWS, action);
        break;
    case R3_LEFT:
    case R3_RIGHT:
        a->act = action == R3_LEFT ? 0 : 1;
        break;
    case R3_ACCEPT:
        if (!e) break;
        if (e->is_dir) {
            char old[PATH_MAX];
            copy_str(old, sizeof old, base_name(p->path));
            path_join(full, sizeof full, p->path, e->name);
            if (pane_cd(p, &a->opt, full, !strcmp(e->name, "..") ? old : NULL, err, sizeof err) != 0) say(a, R3_ST_ERROR, "%s", err);
            else a->reply[0] = 0;
        } else {
            run_cmd(a, C_VIEW);
        }
        break;
    case R3_BACK:
        if (strcmp(p->path, "/") != 0) {
            char old[PATH_MAX];
            copy_str(old, sizeof old, base_name(p->path));
            path_join(full, sizeof full, p->path, "..");
            if (pane_cd(p, &a->opt, full, old, err, sizeof err) != 0) say(a, R3_ST_ERROR, "%s", err);
            else a->reply[0] = 0;
        }
        break;
    case R3_X:
        if (e && strcmp(e->name, "..") != 0) e->tagged = !e->tagged;
        if (p->n) p->sel = (p->sel + 1) % p->n == 0 ? p->sel : p->sel + 1;
        break;
    case R3_Y: {
        int all_tagged = 1;
        for (int i = 0; i < p->n; i++)
            if (strcmp(p->e[i].name, "..") != 0 && !p->e[i].tagged) all_tagged = 0;
        run_cmd(a, all_tagged ? C_UNTAG : C_TAGALL);
        break;
    }
    case R3_MORE:
        a->mode = M_MENU;
        break;
    default:
        break;
    }
}

static void menu_values(const App *a, R3Item *items) {
    for (int i = 0; i < C_COUNT; i++) {
        copy_str(items[i].label, sizeof items[i].label, MENU[i].label);
        items[i].value[0] = 0;
        if (MENU[i].key[0]) copy_str(items[i].value, sizeof items[i].value, MENU[i].key);
    }
    copy_str(items[C_SORT].value, sizeof items[C_SORT].value, SORT_NAMES[a->opt.sort]);
    copy_str(items[C_HIDDEN].value, sizeof items[C_HIDDEN].value, a->opt.hidden ? "shown" : "hidden");
    copy_str(items[C_FILECOLORS].value, sizeof items[C_FILECOLORS].value, a->no_file_colors ? "off" : "on");
    copy_str(items[C_FILEICONS].value, sizeof items[C_FILEICONS].value, a->no_file_icons ? "off" : "on");
}

/* One action (a button or a key already mapped) in whatever mode the app is in. */
static const R3KmRow KM_BROWSE[] = {
    {"Up", "Move up the list"}, {"Down", "Move down the list"}, {"Left", "The left panel"}, {"Right", "The right panel"}, {"A", "Open the folder, or view the file"},
    {"B", "Go to the parent folder"}, {"X", "Tag or untag, then move down"}, {"Y", "Tag all, or none"}, {"Start", "The commands menu (also L2+R2)"}, {"Select", "Nothing here"},
    {"Fn", "The other panel"}, {"R1+Up/Down", "Page up, page down"}, {"R1+Left/Right", "First, last entry"},
};
static const R3KmRow KM_VIEWER[] = {
    {"Left", "The tab before (a picture's frame before)"}, {"Right", "The next tab (a picture's next frame)"}, {"Y", "The tab before"}, {"X", "The next tab"},
    {"Up", "The page before"}, {"Down", "The next page"}, {"A", "Play or pause; in a list, open the member"}, {"B", "Back to the folder"},
    {"Start", "In an archive's list, take the member out"}, {"Fn", "The next tab"}, {"R1+Up/Down", "Page up, page down"},
};
static const R3KmPage KM_PAGES[] = {{"Folders", KM_BROWSE, (int)(sizeof KM_BROWSE / sizeof KM_BROWSE[0])}, {"Viewer", KM_VIEWER, (int)(sizeof KM_VIEWER / sizeof KM_VIEWER[0])}};

/* The keys of the pad do not live in the one switch below for the chords: those are the same in every mode (rule 17), so they are settled first. */
static int chord_action(App *a, int action) {
    int browse = a->mode == M_BROWSE, view = a->mode == M_VIEW;
    switch (action) {
    case R3_MENU:
        if (browse || view) { a->mm_from = a->mode; r3_mm_open(&a->mm); a->mode = M_MAIN; return 1; }
        return 0;                                   /* the main menu closes itself on it; elsewhere it does nothing */
    case R3_CONTEXT:
        if (browse) { a->menu_sel = 0; a->mode = M_MENU; return 1; }
        if (a->mode == M_MENU) { a->mode = M_BROWSE; return 1; }
        return view || a->mode == M_MAIN || a->mode == M_KEYMAP || a->mode == M_ABOUT || a->mode == M_THEME || a->mode == M_RPTASK;
    case R3_PANEL_NEXT: case R3_PANEL_PREV:
        if (browse) { a->act = 1 - a->act; return 1; }
        if (view) { Viewer *w = &a->view; char err[256] = ""; if (w->ntabs > 1) viewer_show(w, (w->cur + (action == R3_PANEL_NEXT ? 1 : w->ntabs - 1)) % w->ntabs, err, sizeof err); if (err[0]) say(a, R3_ST_ERROR, "%s", err); return 1; }
        return 0;
    case R3_PANEL_FIRST:
        if (browse) { a->act = 0; return 1; }
        if (view) { Viewer *w = &a->view; char err[256] = ""; viewer_show(w, 0, err, sizeof err); if (err[0]) say(a, R3_ST_ERROR, "%s", err); return 1; }
        return 0;
    case R3_L3: case R3_R3:
        if (browse) { say(a, R3_ST_HINT, "Commander has no virtual %s.", action == R3_L3 ? "mouse" : "keyboard"); return 1; }
        return 0;
    default: return 0;
    }
}

static void app_action(App *a, int action) {
    if (action == R3_START) action = R3_MORE;       /* Start is the commands menu, as it always was here */
    if (chord_action(a, action)) return;
    switch (a->mode) {
    case M_MAIN: {
        int id = r3_mm_key(&a->mm, action);
        if (id == R3MM_NOTHING) break;
        a->mode = a->mm_from;
        switch (id) {
        case R3MM_ABOUT: a->mode = M_ABOUT; break;
        case R3MM_THEME: a->theme_sel = a->theme; a->mode = M_THEME; break;
        case R3MM_KEYMAP: r3_km_open(&a->km, KM_PAGES, 2, a->mm_from == M_VIEW ? 1 : 0); a->mode = M_KEYMAP; break;
        case R3MM_REPORT: a->mode = M_RPTASK; break;
        case R3MM_DEMO: say(a, R3_ST_WARN, "Rec demo is not built for Commander yet."); break;
        case R3MM_QUIT: a->quit = 1; break;
        case R3MM_OWN0: if (a->mm_from == M_BROWSE) { a->menu_sel = 0; a->mode = M_MENU; } break;
        default: break;
        }
        break;
    }
    case M_ABOUT:
        a->mode = a->mm_from;
        break;
    case M_KEYMAP:
        if (r3_km_key(&a->km, action)) a->mode = a->mm_from;
        break;
    case M_RPTASK:
        if (action == R3_ACCEPT) { a->pending_report = 1; a->mode = a->mm_from; say(a, R3_ST_WARN, "Writing the device report (about a minute; no input meanwhile)..."); }
        else if (action == R3_BACK) { a->mode = a->mm_from; say(a, R3_ST_HINT, "Device report cancelled"); }
        break;
    case M_BROWSE:
        browse_action(a, action);
        break;
    case M_MENU:
        if (action == R3_BACK || action == R3_MORE) { a->mode = M_BROWSE; break; }
        if (action == R3_ACCEPT) { int c = a->menu_sel; a->mode = M_BROWSE; run_cmd(a, c); break; }
        a->menu_sel = r3_list_key(a->menu_sel, C_COUNT, r3_list_rows(C_COUNT + 2), action);
        break;
    case M_THEME:    /* the picker shows each theme as the cursor reaches it; A keeps it and saves, B puts the old one back */
        if (action == R3_BACK || action == R3_MENU) { r3_theme_apply(a->theme); a->mode = a->mm_from; break; }
        if (action == R3_ACCEPT) {
            a->theme = a->theme_sel;
            a->mode = a->mm_from;
            if (save_settings(a) == 0) say(a, R3_ST_OK, "Theme: %s", r3_themes[a->theme].name);
            else say(a, R3_ST_WARN, "Theme: %s (not saved: cannot write the settings)", r3_themes[a->theme].name);
            break;
        }
        a->theme_sel = r3_list_key(a->theme_sel, R3_THEME_COUNT, r3_list_rows(R3_THEME_COUNT + 2), action);
        r3_theme_apply(a->theme_sel);
        break;
    case M_CONFIRM:
        if (action == R3_BACK) { a->mode = M_BROWSE; break; }
        if (action == R3_ACCEPT) {
            if (a->conf_sel == 0) start_job(a, a->conf_cmd == C_COPY ? J_COPY : (a->conf_cmd == C_MOVE ? J_MOVE : J_DELETE));
            else a->mode = M_BROWSE;
            break;
        }
        if (action == R3_UP || action == R3_DOWN) a->conf_sel = 1 - a->conf_sel;
        break;
    case M_CONFLICT:
        if (action == R3_BACK) { conflict_free(a); a->mode = M_BROWSE; say(a, R3_ST_HINT, "Cancelled: nothing was copied"); break; }
        if (action == R3_ACCEPT) { conflict_answer(a, a->cf_sel == 0 ? POL_OVERWRITE : (a->cf_sel == 1 ? POL_KEEP_BOTH : POL_SKIP)); break; }
        if (action == R3_DOWN) a->cf_sel = (a->cf_sel + 1) % 3;
        if (action == R3_UP) a->cf_sel = (a->cf_sel + 2) % 3;
        break;
    case M_INPUT:
        switch (action) {
        case R3_ACCEPT: accept_input(a); break;
        case R3_BACK: a->mode = M_BROWSE; say(a, R3_ST_HINT, "Cancelled"); break;
        case R3_UP: input_cycle(a, 1); break;
        case R3_DOWN: input_cycle(a, -1); break;
        case R3_PAGEUP: input_cycle(a, 10); break;
        case R3_PAGEDOWN: input_cycle(a, -10); break;
        case R3_RIGHT: if (strlen(a->buf) + 1 < sizeof a->buf) { size_t n = strlen(a->buf); a->buf[n] = CHARS[0]; a->buf[n + 1] = 0; } break;
        case R3_LEFT: input_backspace(a); break;
        case R3_HOME: a->buf[0] = 0; break;
        default: break;
        }
        break;
    case M_VIEW: {
        Viewer *w = &a->view;
        char err[256] = "";
        int on_list = w->has_arc && w->cur == w->arc_tab;
        if (on_list && action == R3_ACCEPT) { member_open(a); break; }
        if (on_list && action == R3_MORE) { member_extract(a); break; }
        if (w->tab[w->cur].kind == TAB_PLAY && action == R3_ACCEPT) {   /* A: pause, resume, or play again from the start */
            Player *pl = &w->pl;
            if (pl->ended) {
                char path[sizeof pl->path];
                const char *why = NULL;
                int mode = pl->mode;
                copy_str(path, sizeof path, pl->path);
                if (pl_open(pl, path, mode, (double)SDL_GetTicks(), &why) != 0) say(a, R3_ST_ERROR, "Cannot play again: %s", why ? why : "?");
            } else {
                pl_pause(pl, pl->playing);
            }
            w->gen++;
            break;
        }
        if (action == R3_BACK || action == R3_ACCEPT) { viewer_up(a); break; }
        if (on_list && (action == R3_UP || action == R3_DOWN || action == R3_PAGEUP || action == R3_PAGEDOWN || action == R3_HOME || action == R3_END)) {
            list_move(w, action);
            break;
        }
        if (w->tab[w->cur].kind == TAB_PICTURE && w->has_ase && w->ase.nframes > 1 && (action == R3_LEFT || action == R3_RIGHT)) {
            if (ase_show_frame(w, (w->frame + (action == R3_RIGHT ? 1 : w->ase.nframes - 1)) % w->ase.nframes, err, sizeof err) != 0) say(a, R3_ST_ERROR, "%s", err);
            break;
        }
        if (action == R3_LEFT || action == R3_Y) viewer_show(w, (w->cur + w->ntabs - 1) % w->ntabs, err, sizeof err);
        else if (action == R3_RIGHT || action == R3_X) viewer_show(w, (w->cur + 1) % w->ntabs, err, sizeof err);
        else if (action == R3_UP || action == R3_PAGEUP) set_page(w, page_of(w) - 1);
        else if (action == R3_DOWN || action == R3_PAGEDOWN) set_page(w, page_of(w) + 1);
        else if (action == R3_HOME) set_page(w, 0);
        else if (action == R3_END) set_page(w, pages_of(w) - 1);
        if (err[0]) say(a, R3_ST_ERROR, "%s", err);
        break;
    }
    case M_JOB:
        if (action == R3_BACK) { job_cancel(&a->job); finish_job(a); }
        break;
    }
}

/* Keyboard keys that are not buttons: the function keys, Tab, Insert, Backspace. Returns 1 if used. */
static int app_key(App *a, SDL_Keycode k) {
    if (a->mode == M_INPUT && k == SDLK_BACKSPACE) { input_backspace(a); return 1; }
    if (a->mode != M_BROWSE) return 0;
    switch (k) {
    case SDLK_F2: run_cmd(a, C_RENAME); return 1;
    case SDLK_F3: run_cmd(a, C_VIEW); return 1;
    case SDLK_F5: run_cmd(a, C_COPY); return 1;
    case SDLK_F6: run_cmd(a, C_MOVE); return 1;
    case SDLK_F7: run_cmd(a, C_MKDIR); return 1;
    case SDLK_F8: run_cmd(a, C_DELETE); return 1;
    case SDLK_TAB: a->act = 1 - a->act; return 1;
    case SDLK_INSERT: case SDLK_SPACE: browse_action(a, R3_X); return 1;
    case SDLK_BACKSPACE: browse_action(a, R3_BACK); return 1;
    case SDLK_F9: app_action(a, R3_MORE); return 1;
    default: return 0;
    }
}

/* A keyboard key as an action; while a line is being typed, letters belong to the line. */
static int key_action(const App *a, SDL_Keycode k) {
    if (a->mode == M_INPUT) {
        switch (k) {
        case SDLK_RETURN: case SDLK_KP_ENTER: return R3_ACCEPT;
        case SDLK_ESCAPE: return R3_BACK;
        case SDLK_UP: return R3_UP;
        case SDLK_DOWN: return R3_DOWN;
        default: return R3_NONE;
        }
    }
    if (k == SDLK_BACKQUOTE || k == SDLK_BACKSLASH) return r3_input_key(k);
    int act = r3_key_action(k);
    if (act == R3_MORE && (k == SDLK_TAB || k == SDLK_s)) return R3_NONE; /* Tab is the panel switch here, S is not a command */
    return act;
}

/* ---- drawing ------------------------------------------------------------------------------------------------------------------ */

static void mode_string(mode_t m, char out[11]) {
    out[0] = S_ISDIR(m) ? 'd' : (S_ISLNK(m) ? 'l' : '-');
    const char *rwx = "rwxrwxrwx";
    for (int i = 0; i < 9; i++) out[1 + i] = (m & (1u << (8 - i))) ? rwx[i] : '-';
    out[10] = 0;
}

static void draw_pane(const App *a, R3Screen *s, int idx) {
    const Pane *p = &a->p[idx];
    int col = idx * PANE_W, active = (idx == a->act);
    int page, pages;
    r3_list_window(p->n, p->sel, PANE_ROWS, &page, &pages);
    char right[32], foot[48];
    snprintf(right, sizeof right, "%d/%d", page, pages);
    foot[0] = 0;
    int tagged = pane_tagged(p);
    if (tagged) {
        unsigned long long bytes = 0;
        for (int i = 0; i < p->n; i++)
            if (p->e[i].tagged && !p->e[i].is_dir) bytes += (unsigned long long)p->e[i].size;
        char sz[16];
        fmt_size(bytes, sz, sizeof sz);
        snprintf(foot, sizeof foot, "%d tagged %s", tagged, sz);
    }
    char title[PATH_MAX + 4];
    utf8_tail(p->path, PANE_W - 8 - (int)strlen(right) - 1, title, sizeof title);
    R3Box b = {active, title, right, foot[0] ? foot : NULL, 0};
    r3_box(s, col, R3_DISPLAY_TOP, PANE_W, R3_DISPLAY_ROWS, &b);
    int first = (page - 1) * PANE_ROWS;
    for (int i = first; i < p->n && i < first + PANE_ROWS; i++) {
        const Entry *e = &p->e[i];
        int y = R3_DISPLAY_TOP + 1 + (i - first), x = col + 1;
        int st = R3_ST_BODY;
        if (i == p->sel) st = active ? R3_ST_SELECT : R3_ST_DIM;
        else if (e->tagged) st = R3_ST_WARN;
        else if (e->is_dir) st = R3_ST_STRONG;
        int ink = r3_styles[st][0];
        if (st == R3_ST_BODY || st == R3_ST_STRONG) { /* an ordinary row takes its file kind's colour (a theme's own slot, same ground) */
            int k = a->no_file_colors ? R3_FK_PLAIN : fk_of(e->name, e->is_dir, e->is_link);
            if (k != R3_FK_PLAIN) ink = r3_fk_slot(k);
        }
        r3_fill(s, x, y, PANE_W - 2, 1, 32, R3_ST(st));
        r3_put(s, x, y, e->tagged ? '*' : ' ', R3_ST(st));
        char label[300];
        snprintf(label, sizeof label, "%s%s", e->is_dir ? "/" : "", e->name);
        int lx = x + 1, lw = 21;
        if (!a->no_file_icons) {   /* a two-cell ANSIapps Mono icon of the file's kind, then a space: the name has 3 cells less */
            const char *ic = file_icon(e->name, e->is_dir, e->is_link);
            if (ic) { r3_puts_mono(s, lx, y, ic, ink, r3_styles[st][1]); lx += 3; lw -= 3; }
        }
        r3_text_fit(s, lx, y, label, lw, ink, r3_styles[st][1]);
        char size[24];
        if (!strcmp(e->name, "..")) copy_str(size, sizeof size, "UP--DIR");
        else if (e->is_dir) copy_str(size, sizeof size, "<DIR>");
        else fmt_size((unsigned long long)e->size, size, sizeof size);
        r3_text_right(s, x + PANE_W - 3, y, size, R3_ST(st));
    }
}

/* The top bar's free space. app_compose runs every loop, and a statvfs on a big exFAT card is not free (the unit's first power report, 2026-11-22: idle at
 * 2.3% of a core and 62 wake-ups/s, goal 2 and 25; this call is the suspect, not yet measured), so the answer is kept for 5 s for the same path. */
static void free_space(const char *path, char *out, size_t cap) {
    static char kept_path[PATH_MAX], kept_txt[48];
    static Uint32 kept_at;
    Uint32 now = SDL_GetTicks();
    if (kept_txt[0] && now - kept_at < 5000 && strcmp(kept_path, path) == 0) {
        snprintf(out, cap, "%s", kept_txt);
        return;
    }
    struct statvfs sv;
    out[0] = 0;
    if (statvfs(path, &sv) == 0) {
        char sz[16];
        fmt_size((unsigned long long)sv.f_bavail * sv.f_frsize, sz, sizeof sz);
        snprintf(out, cap, "%s free", sz);
    }
    snprintf(kept_path, sizeof kept_path, "%s", path);
    snprintf(kept_txt, sizeof kept_txt, "%s", out);
    kept_at = now;
}

static void centered_list(R3Screen *s, const char *title, const R3Item *items, int n, int sel, const char *foot, int w) {
    int h = n + 2;
    R3List l = {(R3_COLS - w) / 2, R3_DISPLAY_TOP + (R3_DISPLAY_ROWS - h) / 2, w, h, title, foot, items, n, sel, {NULL}};
    r3_list_dialog(s, &l);
}

/* The whole screen for the app as it is now. */
static void app_compose(const App *a, R3Screen *s) {
    r3_clear(s);
    char free_txt[48];
    free_space(a->p[a->act].path, free_txt, sizeof free_txt);
    r3_top_bar(s, "Commander", free_txt);

    R3Cmd c;
    memset(&c, 0, sizeof c);
    c.reply = a->reply[0] ? a->reply : "A open  B up  X tag  Start commands  L1+R1 menu";
    c.reply_style = a->reply[0] ? a->reply_style : R3_ST_HINT;
    char line[PATH_MAX + 4], left[160], right[64];
    left[0] = right[0] = 0;

    if (a->mode == M_VIEW) {
        const Viewer *w = &a->view;
        const Tab *t = &w->tab[w->cur];
        int pages = pages_of(w), page = page_of(w);
        char pg[32], tabs[80];
        snprintf(pg, sizeof pg, "Page %d/%d", page + 1, pages);
        /* the tab strip: the one shown in brackets */
        int k = 0;
        for (int i = 0; i < w->ntabs && k < (int)sizeof tabs - 20; i++)
            k += snprintf(tabs + k, sizeof tabs - (size_t)k, i == w->cur ? "[%s]" : " %s ", w->tab[i].name);
        if (t->kind == TAB_LINES) {
            const View *v = &t->v;
            R3Box b = {1, w->title, pages > 1 ? pg : NULL, tabs, 0};
            r3_box(s, 0, R3_DISPLAY_TOP, R3_COLS, R3_DISPLAY_ROWS, &b);
            for (int r = 0; r < VIEW_ROWS; r++) {
                int ln = v->page * VIEW_ROWS + r;
                if (ln >= v->n) break;
                const unsigned char *cells = v->cells + (size_t)ln * VIEW_W, *fg = v->fg + (size_t)ln * VIEW_W;
                if (w->has_arc && w->cur == w->arc_tab && ln == w->arc_line0 + w->sel) { /* the member picked */
                    r3_fill(s, 1, R3_DISPLAY_TOP + 1 + r, VIEW_W, 1, 32, R3_ST(R3_ST_SELECT));
                    for (int c = 0; c < v->len[ln]; c++) r3_put(s, 1 + c, R3_DISPLAY_TOP + 1 + r, cells[c], r3_styles[R3_ST_SELECT][0], r3_styles[R3_ST_SELECT][1]);
                    continue;
                }
                for (int c = 0; c < v->len[ln]; c++) r3_put(s, 1 + c, R3_DISPLAY_TOP + 1 + r, cells[c], fg[c] ? fg[c] : R3_LIGHT_GRAY, R3_BLACK);
            }
        } else {
            r3_fill(s, 0, R3_DISPLAY_TOP, R3_COLS, R3_DISPLAY_ROWS, 32, R3_ST(R3_ST_BODY)); /* the pixels go over this */
            if (t->kind == TAB_PLAY && !w->pl.has_video) {   /* sound only: a title, the state and a bar, in cells */
                const Player *pl = &w->pl;
                R3Box b = {1, w->title, NULL, tabs, 0};
                r3_box(s, 0, R3_DISPLAY_TOP, R3_COLS, R3_DISPLAY_ROWS, &b);
                char now[16], tot[16], line[96];
                pl_time(now, sizeof now, pl->now);
                pl_time(tot, sizeof tot, pl->total);
                snprintf(line, sizeof line, "%s  %s / %s", pl->ended ? "Finished" : pl->playing ? "Playing" : "Paused", now, pl->total > 0 ? tot : "?:??");
                r3_text(s, 4, R3_DISPLAY_TOP + 8, line, R3_LIGHT_GRAY, R3_BLACK);
                int cells = R3_COLS - 8, done = pl->total > 0 ? (int)(cells * (pl->now > pl->total ? 1.0 : pl->now / pl->total)) : 0;
                for (int i = 0; i < cells; i++) r3_put(s, 4 + i, R3_DISPLAY_TOP + 10, i < done ? 219 : 176, R3_LIGHT_GREEN, R3_BLACK);
            }
        }
        char sz[16];
        fmt_size((unsigned long long)w->filesize, sz, sizeof sz);
        if (t->kind == TAB_PICTURE && w->has_ase)
            snprintf(left, sizeof left, "%dx%d, frame %d/%d, %u ms%s", w->pic_w, w->pic_h, w->frame + 1, w->ase.nframes, (unsigned)w->ase.dur[w->frame],
                     w->ase.n_tile + w->ase.n_blend + w->ase.n_group ? ", some layers not drawn" : "");
        else if (t->kind == TAB_PICTURE)
            snprintf(left, sizeof left, "%s, %dx%d%s", w->type.label, w->pic_w, w->pic_h,
                     w->pic.w > w->pic_w ? " (enlarged)" : w->pic.w < w->pic_w ? " (made smaller)" : "");
        else if (t->kind == TAB_PLAY) {
            char now[16], tot[16];
            pl_time(now, sizeof now, w->pl.now);
            pl_time(tot, sizeof tot, w->pl.total);
            snprintf(left, sizeof left, "%s  %s / %s", w->type.label, now, w->pl.total > 0 ? tot : "?:??");
        } else if (t->kind == TAB_ART) snprintf(left, sizeof left, "%s, %d columns  %s", w->type.label, w->art.w, pages > 1 ? pg : "");
        else snprintf(left, sizeof left, "%s, %s bytes", w->type.label, sz);
        static char reply[160];
        if (t->kind == TAB_PLAY) snprintf(reply, sizeof reply, "%s", w->pl.note[0] ? w->pl.note : w->pl.ended ? "A play again  Left/Right tab  B close" : "A pause or play  Left/Right tab  B close");
        else if (t->kind == TAB_PICTURE && w->has_ase && w->ase.nframes > 1) snprintf(reply, sizeof reply, "%s  Left/Right frame  X/Y tab", tabs);
        else if (t->kind != TAB_LINES) snprintf(reply, sizeof reply, "%s  Left/Right tab", tabs);
        else if (w->has_arc && w->cur == w->arc_tab) snprintf(reply, sizeof reply, "Up/Down pick  A open  Start extract  B %s", a->vdepth ? "back" : "close");
        else snprintf(reply, sizeof reply, "%s", t->v.truncated ? "Only the first part is shown" : a->vdepth ? "Left/Right tab  Up/Down page  B back" : "Left/Right tab  Up/Down page  B close");
        c.reply = a->reply[0] && a->reply_style == R3_ST_ERROR ? a->reply : reply;
        c.reply_style = a->reply[0] && a->reply_style == R3_ST_ERROR ? R3_ST_ERROR : (t->kind == TAB_LINES && t->v.truncated ? R3_ST_WARN : R3_ST_HINT);
        c.line = w->title;
        c.left = left;
        r3_command_line(s, &c);
        return;
    }

    draw_pane(a, s, 0);
    draw_pane(a, s, 1);
    const Pane *p = &a->p[a->act];
    snprintf(line, sizeof line, "%s", p->path);
    c.line = line;

    if (p->n > 0) {
        const Entry *e = &p->e[p->sel];
        if (strcmp(e->name, "..") != 0) {
            char ms[11], sz[16], when[24] = "";
            mode_string(e->mode, ms);
            fmt_size((unsigned long long)e->size, sz, sizeof sz);
            struct tm tmv;
            if (localtime_r(&e->mtime, &tmv)) strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tmv);
            snprintf(left, sizeof left, "%s %s%s  %s", ms, e->is_dir ? "" : sz, e->is_dir ? "" : "  ", when);
        } else {
            snprintf(left, sizeof left, "Parent folder");
        }
        snprintf(right, sizeof right, "%d/%d", p->sel + 1, p->n);
        c.left = left;
        c.right = right;
    }

    if (a->mode == M_JOB) {
        static const char *const verb[] = {"Copying", "Moving", "Deleting"};
        snprintf(left, sizeof left, "%s %.100s", verb[a->job.kind], a->job.current);
        char pct[8];
        snprintf(pct, sizeof pct, "%d%%", job_percent(&a->job));
        r3_text_fit(s, 1, R3_COMMAND_TOP + 2, left, 26, R3_ST(R3_ST_BODY));
        c.left = NULL;
        c.right = NULL;
        char step[64];
        snprintf(step, sizeof step, "%s %d of %d, %u s  B cancels", verb[a->job.kind], a->job.cur < a->job.nops ? a->job.cur + 1 : a->job.nops, a->job.nops, (unsigned)((SDL_GetTicks() - a->job_t0) / 1000));
        c.reply = step;
        c.reply_style = R3_ST_WARN;
        r3_command_line(s, &c);
        r3_text_fit(s, 1, R3_COMMAND_TOP + 2, left, 26, R3_ST(R3_ST_BODY));
        r3_progress(s, 29, R3_COMMAND_TOP + 2, 29, job_percent(&a->job));
        r3_text_right(s, R3_COLS - 2, R3_COMMAND_TOP + 2, pct, R3_ST(R3_ST_HINT));
        return;
    }

    if (a->mode == M_INPUT) {
        c.reply = a->in_prompt;
        c.reply_style = R3_ST_HINT;
        c.line = a->buf;
        c.caret = 1;
        c.left = "Up/Down letter  Right new  Left del  A ok  B cancel";
        c.right = NULL;
    }
    r3_command_line(s, &c);

    if (a->mode == M_MENU) {
        R3Item items[C_COUNT];
        menu_values(a, items);
        centered_list(s, "Commander", items, C_COUNT, a->menu_sel, "A Choose  B Close", 40);
    } else if (a->mode == M_MAIN) {
        r3_mm_draw(s, &a->mm, r3_themes[a->theme].name);
    } else if (a->mode == M_ABOUT) {
        static const char *const lines[] = {"A two-panel file manager and viewer for about 150", "formats, with a Play tab for sound and video.",
                                            "Font: ANSIapps Mono, SIL OFL 1.1.", "Code: MIT. No network, no telemetry.", NULL};
        r3_about_draw(s, "Commander", VERSION, BUILD_LINE, lines);
    } else if (a->mode == M_KEYMAP) {
        r3_km_draw(s, &a->km);
    } else if (a->mode == M_RPTASK) {
        r3_box(s, 6, 6, 52, 10, &(R3Box){1, "Device report", NULL, "A run  B cancel", 0});
        r3_text_fit(s, 8, 8, "Writes r36s-report.txt in Commander's data folder.", 48, R3_ST(R3_ST_BODY));
        r3_text_fit(s, 8, 9, "It times how every kind of file plays, to find what", 48, R3_ST(R3_ST_BODY));
        r3_text_fit(s, 8, 10, "can be made faster: about a minute, no input.", 48, R3_ST(R3_ST_BODY));
        r3_text_fit(s, 8, 12, "For the battery's draw, unplug the charger first.", 48, R3_ST(R3_ST_STRONG));
        r3_text_fit(s, 8, 13, "A video in MusiCue's video folder is played if there is one.", 48, R3_ST(R3_ST_HINT));
    } else if (a->mode == M_THEME) {
        R3Item items[R3_THEME_COUNT];
        memset(items, 0, sizeof items);
        for (int i = 0; i < R3_THEME_COUNT; i++) {
            copy_str(items[i].label, sizeof items[i].label, r3_themes[i].name);
            snprintf(items[i].value, sizeof items[i].value, "%s%s", r3_themes[i].look, i == a->theme ? " *" : "");
        }
        centered_list(s, "Colour theme", items, R3_THEME_COUNT, a->theme_sel, "A Use  B Cancel", 34);
    } else if (a->mode == M_CONFLICT) {
        R3Item items[3];
        memset(items, 0, sizeof items);
        copy_str(items[0].label, sizeof items[0].label, "Overwrite");
        copy_str(items[1].label, sizeof items[1].label, "Keep both");
        copy_str(items[2].label, sizeof items[2].label, "Skip");
        char nm[64], title[128];
        utf8_tail(base_name(a->cf_srcs[a->cf_i]), 30, nm, sizeof nm);
        snprintf(title, sizeof title, "Exists: %s", nm);
        centered_list(s, title, items, 3, a->cf_sel, "A Choose  B Cancel all", 44);
    } else if (a->mode == M_CONFIRM) {
        R3Item items[2];
        memset(items, 0, sizeof items);
        copy_str(items[0].label, sizeof items[0].label, a->conf_yes);
        copy_str(items[1].label, sizeof items[1].label, "No");
        centered_list(s, a->conf_title, items, 2, a->conf_sel, "A Choose  B Back", 48);
    }
}

/* The screen's pixels: the cells, then a picture or art page over the display view. */
static void app_render(const App *a, const R3Screen *s, uint32_t *px) {
    r3_render(s, px);
    if (a->mode == M_VIEW) viewer_overlay(&a->view, px);
}

/* A video's picture on the GPU: the IYUV texture of the Player's own size (player.h, the YUV path), scaled by the renderer into the display view with black either
 * side (the same fit ffmpeg's scale and pad made on the old BGRA path). `tex` is made again when the size changes; `last` is the frame number it holds. */
typedef struct { SDL_Texture *tex; int w, h; unsigned last; } YuvView;

static int yuv_upload(YuvView *y, SDL_Renderer *r, const Player *p) {
    if (!y->tex || y->w != p->vw || y->h != p->vh) {
        if (y->tex) SDL_DestroyTexture(y->tex);
        y->tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, p->vw, p->vh);
        y->w = p->vw;
        y->h = p->vh;
        y->last = 0;
    }
    if (!y->tex) return 0;
    if (p->yseq != y->last) {
        const unsigned char *Y = p->ybuf, *U = Y + (size_t)p->vw * p->vh, *V = U + (size_t)(p->vw / 2) * (p->vh / 2);
        SDL_UpdateYUVTexture(y->tex, NULL, Y, p->vw, U, p->vw / 2, V, p->vw / 2);
        y->last = p->yseq;
    }
    return 1;
}

static void yuv_copy(YuvView *y, SDL_Renderer *r) {
    double k = 640.0 / y->w < 400.0 / y->h ? 640.0 / y->w : 400.0 / y->h;
    SDL_Rect dst = {0, 0, (int)(y->w * k), (int)(y->h * k)};
    dst.x = (PIC_W - dst.w) / 2;
    dst.y = PIC_Y + (PIC_H - dst.h) / 2;
    SDL_RenderCopy(r, y->tex, NULL, &dst);
}

/* r3_video_draw, with the viewer's pixels: a change of picture or page redraws even when the cells stay the same. A playing video's new frame is not a change of
 * the cells: it uploads the YUV frame and presents, without composing and uploading the 640 x 480 screen again (the cost of the old path). */
static void app_video_draw(R3Video *v, SDL_Renderer *r, const R3Screen *s, const App *a, int force) {
    static unsigned last_gen = ~0u;
    static YuvView yv;
    const Player *pl = (a->mode == M_VIEW && a->view.ntabs && a->view.tab[a->view.cur].kind == TAB_PLAY) ? &a->view.pl : NULL;
    int yuv = pl && pl->yuv && pl->ybuf;
    unsigned gen = a->mode == M_VIEW && !yuv ? a->view.gen * 2 + 1 : 0;
    int changed = force || !v->have_prev || gen != last_gen || memcmp(&v->prev, s, sizeof *s) != 0;
    int fresh = yuv && pl->yseq != yv.last;     /* a new picture (or a new size) to show */
    if (changed) {
        app_render(a, s, v->px);
        SDL_UpdateTexture(v->tex, NULL, v->px, R3_W * (int)sizeof(uint32_t));
        v->prev = *s;
        v->have_prev = 1;
        last_gen = gen;
    }
    if (r3_video_due(v, changed || fresh)) {
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        SDL_RenderClear(r);
        SDL_RenderCopy(r, v->tex, NULL, NULL);
        if (yuv && pl->yseq && yuv_upload(&yv, r, pl)) yuv_copy(&yv, r);
        SDL_RenderPresent(r);
    }
}

/* Open the viewer on a file at start (--view), on tab number `tab` (1 is Info; 0 keeps the one it opens on) and page `page`. */
static int start_viewer(App *a, const char *file, int tab, int page) {
    char err[256];
    if (viewer_open_wait(a, file, NULL, err, sizeof err) != 0) { fprintf(stderr, "commander: %s\n", err); return -1; }
    a->mode = M_VIEW;
    if (tab > 0) viewer_show(&a->view, tab - 1, err, sizeof err);
    if (page > 1) set_page(&a->view, page - 1);
    return 0;
}

/* ---- the tests that need no display ----------------------------------------------------------------------------------------------- */

static int g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { g_fail++; fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static int write_file(const char *path, const char *data, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t w = fwrite(data, 1, n, f);
    return fclose(f) == 0 && w == n ? 0 : -1;
}

/* mkdir -p, without a shell (the smoke test runs under qemu, where /bin/sh is another architecture). */
static int mkdir_p(const char *path) {
    char tmp[PATH_MAX];
    copy_str(tmp, sizeof tmp, path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
        *p = '/';
    }
    return (mkdir(tmp, 0755) != 0 && errno != EEXIST) ? -1 : 0;
}

/* rm -rf, never following links; makes folders writable first (the tests leave an unreadable file behind on purpose). */
static void rm_rf(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        chmod(path, 0700);
        DIR *d = opendir(path);
        struct dirent *de;
        while (d && (de = readdir(d))) {
            char sub[PATH_MAX];
            if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..") && path_join(sub, sizeof sub, path, de->d_name) == 0) rm_rf(sub);
        }
        if (d) closedir(d);
        rmdir(path);
    } else {
        unlink(path);
    }
}

static int exists(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0;
}

static char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = malloc(1 << 20);
    *n = buf ? fread(buf, 1, 1 << 20, f) : 0;
    fclose(f);
    return buf;
}

static void run_job_to_end(Job *j) {
    for (int guard = 0; guard < 100000 && job_step(j, 50); guard++) {}
}

static int wait_calls; static char wait_last[2048];
static void wait_capture(const R3Screen *s) {
    wait_calls++;
    wait_last[0] = 0;
    for (int r = 0; r < R3_ROWS; r++) {
        for (int c = 0; c < R3_COLS && strlen(wait_last) < sizeof wait_last - 2; c++) { int ch = s->ch[r * R3_COLS + c]; size_t n = strlen(wait_last); wait_last[n] = ch >= 32 && ch < 127 ? (char)ch : '#'; wait_last[n + 1] = 0; }
        strcat(wait_last, "\n");
    }
}
static int wait_fast(void *p) { (void)p; return 7; }
static int wait_slow(void *p) { (void)p; SDL_Delay(750); return 9; }

static int dump_has(const R3Screen *s, const char *text) {
    char d[R3_ROWS][R3_COLS + 1];
    r3_dump(s, d);
    for (int r = 0; r < R3_ROWS; r++)
        if (strstr(d[r], text)) return 1;
    return 0;
}

static int row_has(const R3Screen *s, int row, const char *text) {
    char d[R3_ROWS][R3_COLS + 1];
    r3_dump(s, d);
    return strstr(d[row], text) != NULL;
}

/* With R3I6NOS_FM_SHOTS set to a folder, the self-test saves the screen in each state there as <name>.bmp. */
static void shot(const App *a, const R3Screen *s, const char *name) {
    const char *dir = getenv("R3I6NOS_FM_SHOTS");
    if (!dir || !*dir) return;
    uint32_t *px = malloc((size_t)R3_W * R3_H * 4);
    if (!px) return;
    app_render(a, s, px);
    SDL_Surface *surf = SDL_CreateRGBSurfaceFrom(px, R3_W, R3_H, 32, R3_W * 4, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s.bmp", dir, name);
    if (surf) { SDL_SaveBMP(surf, path); SDL_FreeSurface(surf); }
    free(px);
}

static void test_theme(void) {
    CHECK(r3_glyph_hash() == R3_GLYPH_HASH, "glyph hash %08x differs from the Lua theme's %08x", r3_glyph_hash(), R3_GLYPH_HASH);
    unsigned char g[32];
    CHECK(r3_decode("A\xC3\x96z", g, 32) == 3 && g[0] == 'A' && g[1] == 153 && g[2] == 'z', "decode: A, O-umlaut, z");
    CHECK(r3_decode("\xE2\x94\x80", g, 32) == 1 && g[0] == 196, "decode: box line");
    CHECK(r3_decode("\xE6\x97\xA5", g, 32) == 1 && g[0] == '?', "decode: unknown is ?");
    CHECK(r3_decode("\xFF", g, 32) == 1 && g[0] == '?', "decode: bad byte is ?");
    CHECK(r3_decode("a\tb", g, 32) == 3 && g[1] == 32, "decode: tab is a space");
    int n = r3_fit("abcdef", 4, g);
    CHECK(n == 4 && g[3] == 175, "fit ends in >>");
    n = r3_fit_tail("/aaa/bbb/ccc", 6, g);
    CHECK(n == 6 && g[0] == 174 && g[1] == 'b', "tail starts with <<");
    for (int i = 0; i < R3_ST_COUNT; i++)
        CHECK(r3_contrast(r3_styles[i][0], r3_styles[i][1]) >= 4.5, "style %d fails 4.5:1", i);
    CHECK(r3_contrast(R3_DARK_GRAY, R3_BLACK) < 4.5, "dark gray on black must fail");
    CHECK(r3_pad_action(8) == R3_UP && r3_pad_action(9) == R3_DOWN && r3_pad_action(10) == R3_LEFT && r3_pad_action(11) == R3_RIGHT, "d-pad");
    CHECK(r3_pad_action(1) == R3_ACCEPT && r3_pad_action(0) == R3_BACK && r3_pad_action(13) == R3_MORE, "A, B, Start");
    CHECK(r3_pad_action(2) == R3_X && r3_pad_action(3) == R3_Y && r3_pad_action(12) == R3_SELECT, "X, Y, Select");
    CHECK(r3_list_key(0, 40, 18, R3_UP) == 39 && r3_list_key(39, 40, 18, R3_DOWN) == 0, "list wraps");
    CHECK(r3_list_key(5, 40, 18, R3_PAGEDOWN) == 23 && r3_list_key(30, 40, 18, R3_PAGEDOWN) == 39, "page clamps");
    CHECK(r3_list_key(5, 40, 18, R3_PAGEUP) == 0 && r3_list_key(20, 40, 18, R3_HOME) == 0 && r3_list_key(20, 40, 18, R3_END) == 39, "page up, home, end");
}

static void test_files(const char *root) {
    char p[PATH_MAX], q[PATH_MAX], err[256];
    const char *tree[] = {"src/sub", "dst", "outside"};
    for (int i = 0; i < 3; i++) {
        path_join(p, sizeof p, root, tree[i]);
        CHECK(mkdir_p(p) == 0, "mkdir %s", tree[i]);
    }
    path_join(p, sizeof p, root, "src/a.txt");
    write_file(p, "hello\n", 6);
    path_join(p, sizeof p, root, "src/sub/b.bin");
    char *big = malloc(300000);
    for (int i = 0; i < 300000; i++) big[i] = (char)(i * 7);
    write_file(p, big, 300000);
    path_join(p, sizeof p, root, "outside/keep.txt");
    write_file(p, "keep", 4);
    path_join(p, sizeof p, root, "src/sub/link");
    path_join(q, sizeof q, root, "outside");
    CHECK(symlink(q, p) == 0, "make a link to a folder outside");
    path_join(p, sizeof p, root, "src/alink");
    CHECK(symlink("a.txt", p) == 0, "make a relative link");

    char src[PATH_MAX], dst[PATH_MAX];
    path_join(src, sizeof src, root, "src");
    path_join(dst, sizeof dst, root, "dst");

    /* copy a folder: contents, link kept as a link, bytes equal */
    Job j;
    memset(&j, 0, sizeof j);
    char *list[1] = {src};
    CHECK(job_plan(&j, J_COPY, list, 1, dst, err, sizeof err) == 0, "plan copy: %s", err);
    run_job_to_end(&j);
    CHECK(j.errors == 0 && j.skipped_exists == 0, "copy errors=%d exists=%d %s", j.errors, j.skipped_exists, j.first_error);
    path_join(p, sizeof p, root, "dst/src/sub/b.bin");
    size_t n = 0;
    char *back = slurp(p, &n);
    CHECK(back && n == 300000 && memcmp(back, big, 300000) == 0, "copied bytes are equal (%zu)", n);
    free(back);
    path_join(p, sizeof p, root, "dst/src/alink");
    char target[64] = "";
    ssize_t tl = readlink(p, target, sizeof target - 1);
    CHECK(tl == 5 && !strncmp(target, "a.txt", 5), "a link is copied as a link");
    path_join(p, sizeof p, root, "dst/src/sub/link");
    struct stat ls;
    CHECK(lstat(p, &ls) == 0 && S_ISLNK(ls.st_mode), "a link to a folder is copied as a link, not followed");
    path_join(p, sizeof p, root, "src/a.txt");
    path_join(q, sizeof q, root, "dst/src/a.txt");
    struct stat s1, s2;
    CHECK(stat(p, &s1) == 0 && stat(q, &s2) == 0 && s1.st_mtime == s2.st_mtime, "modification time kept");
    job_free(&j);

    /* again: nothing is overwritten */
    memset(&j, 0, sizeof j);
    CHECK(job_plan(&j, J_COPY, list, 1, dst, err, sizeof err) == 0, "plan again");
    CHECK(j.skipped_exists == 1 && j.nops == 0, "second copy skips (exists=%d ops=%d)", j.skipped_exists, j.nops);
    job_free(&j);

    /* with a policy: overwrite replaces, keep both adds " (2)", skip skips */
    {
        unsigned char pol[1] = { POL_OVERWRITE };
        memset(&j, 0, sizeof j);
        j.policy = pol;
        CHECK(job_plan(&j, J_COPY, list, 1, dst, err, sizeof err) == 0, "plan overwrite");
        run_job_to_end(&j);
        CHECK(j.errors == 0 && j.skipped_exists == 0 && j.nops > 0, "overwrite a folder merges into it (errors=%d %s)", j.errors, j.first_error);
        job_free(&j);
        pol[0] = POL_KEEP_BOTH;
        memset(&j, 0, sizeof j);
        j.policy = pol;
        CHECK(job_plan(&j, J_COPY, list, 1, dst, err, sizeof err) == 0, "plan keep both");
        run_job_to_end(&j);
        path_join(p, sizeof p, root, "dst/src (2)/a.txt");
        CHECK(j.errors == 0 && exists(p), "keep both copies a folder as 'src (2)' (%s)", j.first_error);
        job_free(&j);
        char un[PATH_MAX];
        CHECK(unique_name(dst, "x.tar.gz", 0, un, sizeof un) == 0 && strstr(un, "x.tar (2).gz"), "unique name keeps the last extension: %s", un);
        CHECK(unique_name(dst, ".hidden", 0, un, sizeof un) == 0 && strstr(un, ".hidden (2)"), "a dot file has no extension: %s", un);
    }

    /* a folder cannot go into itself */
    memset(&j, 0, sizeof j);
    char inside[PATH_MAX];
    path_join(inside, sizeof inside, root, "src/sub");
    CHECK(job_plan(&j, J_COPY, list, 1, inside, err, sizeof err) == 0 && j.errors == 1 && j.nops == 0, "refuses to copy into itself");
    job_free(&j);

    /* move on one filesystem is a rename; forced copy+delete removes the source after a good copy */
    char mv[PATH_MAX];
    path_join(mv, sizeof mv, root, "dst/src");
    char *mlist[1] = {mv};
    char mdst[PATH_MAX];
    path_join(mdst, sizeof mdst, root, "outside");
    memset(&j, 0, sizeof j);
    CHECK(job_plan(&j, J_MOVE, mlist, 1, mdst, err, sizeof err) == 0 && j.nops == 1 && j.ops[0].type == OP_RENAME, "move on one filesystem is one rename");
    run_job_to_end(&j);
    path_join(p, sizeof p, root, "outside/src/a.txt");
    CHECK(j.errors == 0 && exists(p) && !exists(mv), "renamed: it is there and not here");
    job_free(&j);
    path_join(mv, sizeof mv, root, "outside/src");
    mlist[0] = mv;
    path_join(mdst, sizeof mdst, root, "dst");
    memset(&j, 0, sizeof j);
    j.force_copy = 1;
    CHECK(job_plan(&j, J_MOVE, mlist, 1, mdst, err, sizeof err) == 0 && j.nops > 5, "forced move plans copy + delete");
    run_job_to_end(&j);
    path_join(p, sizeof p, root, "dst/src/sub/b.bin");
    CHECK(j.errors == 0 && exists(p) && !exists(mv), "copy + delete move: source gone, copy there (errors=%d %s)", j.errors, j.first_error);
    path_join(p, sizeof p, root, "outside/keep.txt");
    CHECK(exists(p), "deleting a link did not follow it into the folder it points at");
    job_free(&j);

    /* a failed copy keeps its source (not as root: root can read anything) */
    if (geteuid() != 0) {
        path_join(p, sizeof p, root, "src/secret.txt");
        write_file(p, "x", 1);
        chmod(p, 0);
        path_join(mv, sizeof mv, root, "src");
        mlist[0] = mv;
        char dst2[PATH_MAX];
        path_join(dst2, sizeof dst2, root, "outside");
        memset(&j, 0, sizeof j);
        j.force_copy = 1;
        CHECK(job_plan(&j, J_MOVE, mlist, 1, dst2, err, sizeof err) == 0, "plan move with an unreadable file");
        run_job_to_end(&j);
        CHECK(j.errors >= 1 && exists(p), "an unreadable file is reported and its source is kept (errors=%d)", j.errors);
        path_join(q, sizeof q, root, "outside/src/secret.txt");
        CHECK(!exists(q), "no partial copy of the unreadable file");
        job_free(&j);
        chmod(p, 0644);
    }

    /* delete: never follows links, never the root */
    path_join(p, sizeof p, root, "dst/src");
    char *dlist[1] = {p};
    memset(&j, 0, sizeof j);
    CHECK(job_plan(&j, J_DELETE, dlist, 1, NULL, err, sizeof err) == 0, "plan delete");
    run_job_to_end(&j);
    CHECK(j.errors == 0 && !exists(p), "deleted the tree (errors=%d %s)", j.errors, j.first_error);
    path_join(q, sizeof q, root, "outside/keep.txt");
    CHECK(exists(q), "delete did not follow the link out of the tree");
    job_free(&j);
    char *rootl[1] = {"/"};
    memset(&j, 0, sizeof j);
    CHECK(job_plan(&j, J_DELETE, rootl, 1, NULL, err, sizeof err) != 0, "refuses to delete /");
    job_free(&j);
    memset(&j, 0, sizeof j);
    CHECK(job_plan(&j, J_MOVE, rootl, 1, dst, err, sizeof err) != 0, "refuses to move /");
    job_free(&j);

    /* cancel removes the half-copied file */
    path_join(p, sizeof p, root, "big.bin");
    write_file(p, big, 300000);
    path_join(dst, sizeof dst, root, "outside");
    char *clist[1] = {p};
    memset(&j, 0, sizeof j);
    CHECK(job_plan(&j, J_COPY, clist, 1, dst, err, sizeof err) == 0, "plan cancel test");
    job_step(&j, 0);
    job_cancel(&j);
    path_join(q, sizeof q, root, "outside/big.bin");
    CHECK(j.cancelled && !exists(q), "a cancelled copy leaves no partial file");
    job_free(&j);

    /* rename and new folder */
    path_join(p, sizeof p, root, "one.txt");
    write_file(p, "1", 1);
    path_join(p, sizeof p, root, "two.txt");
    write_file(p, "2", 1);
    CHECK(do_rename(root, "one.txt", "uno.txt", err, sizeof err) == 0, "rename ok: %s", err);
    CHECK(do_rename(root, "uno.txt", "two.txt", err, sizeof err) != 0 && strstr(err, "exists"), "rename onto an existing name is refused: %s", err);
    CHECK(do_rename(root, "uno.txt", "a/b", err, sizeof err) != 0, "rename with / refused");
    CHECK(do_rename(root, "uno.txt", "..", err, sizeof err) != 0, "rename to .. refused");
    CHECK(do_rename(root, "uno.txt", "", err, sizeof err) != 0, "rename to nothing refused");
    CHECK(do_mkdir(root, "New folder", err, sizeof err) == 0, "mkdir ok: %s", err);
    CHECK(do_mkdir(root, "New folder", err, sizeof err) != 0, "mkdir on an existing name refused");
    free(big);
}

/* The true-colour themes and the colour of each kind of file (theme/r3i6nos_themes.h, filekind.h). */
static void test_colour(const char *root) {
    char dir[PATH_MAX], p[PATH_MAX], conf[PATH_MAX];
    path_join(dir, sizeof dir, root, "colour");
    CHECK(mkdir_p(dir) == 0, "mkdir colour");
    static const struct { const char *name; int kind; } names[] = {
        {"a.zip", R3_FK_ARCHIVE}, {"B.TAR.GZ", R3_FK_ARCHIVE}, {"pic.png", R3_FK_IMAGE}, {"art.ANS", R3_FK_IMAGE}, {"song.mp3", R3_FK_AUDIO},
        {"tune.nsf", R3_FK_AUDIO}, {"clip.mp4", R3_FK_VIDEO}, {"demo.r3f", R3_FK_VIDEO}, {"notes.txt", R3_FK_DOC}, {"README.md", R3_FK_DOC},
        {"main.c", R3_FK_CODE}, {"run.sh", R3_FK_CODE}, {"disk.iso", R3_FK_DISK}, {"pkg.deb", R3_FK_DISK}, {"setup.exe", R3_FK_EXEC},
        {".profile", R3_FK_HIDDEN}, {"Makefile", R3_FK_PLAIN}, {"noext.", R3_FK_PLAIN}, {"weird.verylongextension", R3_FK_PLAIN}, {"x.unknown", R3_FK_PLAIN},
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        CHECK(fk_of(names[i].name, 0, 0) == names[i].kind, "file kind of %s is %d, not %d", names[i].name, fk_of(names[i].name, 0, 0), names[i].kind);
    CHECK(fk_of("dir.zip", 1, 0) == R3_FK_DIR && fk_of("l.zip", 0, 1) == R3_FK_LINK, "a folder or link is that kind whatever its name says");
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        path_join(p, sizeof p, dir, names[i].name);
        if (names[i].name[0] != '.' || 1) write_file(p, "x", 1);
    }
    path_join(p, sizeof p, dir, "folder");
    mkdir_p(p);

    /* the themes: every pair on screen passes 4.5:1 in every mode, and the first is the VGA palette */
    path_join(conf, sizeof conf, root, "colour-settings.conf");
    unlink(conf);
    setenv("R3I6NOS_COMMANDER_CONF", conf, 1);
    CHECK(R3_THEME_COUNT >= 8, "a list of common themes (%d)", R3_THEME_COUNT);
    CHECK(strcmp(r3_themes[0].name, "VGA Classic") == 0, "the first theme is VGA Classic");
    for (int i = 0; i < 16; i++)
        CHECK(r3_themes[0].vga[i] == ((uint32_t)r3_rgb[i][0] << 16 | (uint32_t)r3_rgb[i][1] << 8 | r3_rgb[i][2]), "VGA Classic slot %d is the VGA colour", i);
    App a;
    app_init(&a, dir, dir);
    R3Screen s;
    for (int t = 0; t < R3_THEME_COUNT; t++) {
        r3_theme_apply(t);
        for (int m = 0; m < 7; m++) {
            a.mode = m == 0 ? M_BROWSE : m == 1 ? M_MENU : m == 2 ? M_THEME : m == 3 ? M_MAIN : m == 4 ? M_ABOUT : m == 5 ? M_KEYMAP : M_RPTASK;
            if (m == 3) { a.mm_from = M_BROWSE; r3_mm_open(&a.mm); }
            if (m == 5) r3_km_open(&a.km, KM_PAGES, 2, 0);
            a.theme_sel = t;
            app_compose(&a, &s);
            int bad = 0;
            for (int i = 0; i < R3_COLS * R3_ROWS; i++)
                if (s.ch[i] != 32 && s.ch[i] != 0 && r3_contrast_pal(s.fg[i], s.bg[i]) < 4.5) bad++;
            CHECK(bad == 0, "theme %s, mode %d: %d cells under 4.5:1", r3_themes[t].name, m, bad);
        }
        CHECK(r3_contrast_pal(R3_BLACK, R3_LIGHT_GREEN) >= 4.5 && r3_contrast_pal(R3_WHITE, R3_RED) >= 4.5, "theme %s: the toast's two grounds", r3_themes[t].name);
        for (int k = 1; k < R3_FK_COUNT; k++)
            CHECK(r3_contrast_pal(r3_fk_slot(k), R3_BLACK) >= 4.5, "theme %s: kind %d on the page", r3_themes[t].name, k);
        CHECK(strcasecmp(r3_themes[t].name, r3_themes[(t + 1) % R3_THEME_COUNT].name) != 0, "names differ");
        CHECK(r3_theme_find(r3_themes[t].name) == t, "theme %s is found by name", r3_themes[t].name);
    }
    CHECK(r3_theme_find("no such theme") < 0 && r3_theme_find("dracula") >= 0, "find: unknown is -1, case does not matter");
    r3_theme_apply(0);
    a.mode = M_BROWSE;

    /* a row takes its kind's colour; with file colours off it does not */
    unsigned g0 = r3_pal_gen;
    app_compose(&a, &s);
    int row = -1, namecol = -1;
    for (int r = 0; r < R3_DISPLAY_ROWS - 2 && row < 0; r++)
        for (int c = 1; c < 12; c++)
            if (!memcmp(&s.ch[(R3_DISPLAY_TOP + 1 + r) * R3_COLS + c], "a.zip", 5)) { row = R3_DISPLAY_TOP + 1 + r; namecol = c; break; }
    CHECK(row >= 0, "a.zip is in the panel");
    if (row >= 0) {
        /* file icons (ANSIapps Mono): a two-cell icon of the kind, a space, then the name; off, the name is where it was */
        CHECK(namecol == 5 && s.ux[row * R3_COLS + 2] != 0 && s.ux[row * R3_COLS + 3] == s.ux[row * R3_COLS + 2] + 1,
              "a.zip has its archive icon (two adjacent glyphs) and its name 3 cells on (name at column %d)", namecol);
        const char *want = r3mono_name("icon.file.archive");
        const unsigned char *u = (const unsigned char *)want;
        unsigned cp = (unsigned)(u[0] & 7) << 18 | (unsigned)(u[1] & 63) << 12 | (unsigned)(u[2] & 63) << 6 | (unsigned)(u[3] & 63);
        CHECK(s.ux[row * R3_COLS + 2] == cp, "the icon is icon.file.archive (U+%X, not U+%X)", s.ux[row * R3_COLS + 2], cp);
        int cell = row * R3_COLS + namecol;
        CHECK(s.fg[cell] == r3_fk_slot(R3_FK_ARCHIVE), "a.zip is in the archive colour (slot %d)", s.fg[cell]);
        a.no_file_colors = 1;
        app_compose(&a, &s);
        CHECK(s.fg[cell] == R3_LIGHT_GRAY, "file colours off: the body colour");
        a.no_file_colors = 0;
        a.no_file_icons = 1;
        app_compose(&a, &s);
        CHECK(!memcmp(&s.ch[row * R3_COLS + 2], "a.zip", 5) && s.ux[row * R3_COLS + 2] == 0, "file icons off: the name is where it was");
        a.no_file_icons = 0;
        CHECK(!strcmp(fk_icon_name("x.mid", 0, 0), "icon.file.midi") && !strcmp(fk_icon_name("x.XM", 0, 0), "icon.file.tracker") &&
              !strcmp(fk_icon_name("..", 1, 0), "icon.file.folder.open") && !strcmp(fk_icon_name("d", 1, 0), "icon.file.folder") &&
              !strcmp(fk_icon_name("l", 0, 1), "icon.file.link") && !strcmp(fk_icon_name("a.txt", 0, 0), "icon.file.text") &&
              !strcmp(fk_icon_name("a.ttf", 0, 0), "icon.file.font") && !strcmp(fk_icon_name("Makefile", 0, 0), "icon.file") &&
              !strcmp(fk_icon_name("a.mp3", 0, 0), "icon.file.music") && !strcmp(fk_icon_name("run.sh", 0, 0), "icon.file.code"),
              "the icons by kind and by extension");
        for (int k = 0; k < R3_FK_COUNT; k++) CHECK(file_icon("a.zip", 0, 0) != NULL && file_icon("x", 1, 0) != NULL, "every icon name exists in the font");
    }
    CHECK(g0 == r3_pal_gen, "drawing does not change the palette");

    /* the main menu (rule 17): L1+R1 opens it, its items are the fixed ones in order, then Commands; Colour theme opens the picker, which shows each theme as the
     * cursor reaches it, B puts the old one back, A keeps and saves */
    a.mode = M_BROWSE;
    app_action(&a, R3_MENU);
    CHECK(a.mode == M_MAIN, "L1+R1 opens the main menu");
    char mmsg[160];
    CHECK(r3_mm_selftest(&a.mm, mmsg, sizeof mmsg) == 0, "%s", mmsg);
    app_compose(&a, &s);
    CHECK(dump_has(&s, "About") && dump_has(&s, "Colour theme") && dump_has(&s, "Keymap") && dump_has(&s, "Device report") && dump_has(&s, "Rec demo") && dump_has(&s, "Quit") && dump_has(&s, "Commands") && !dump_has(&s, "Benchmark"), "the main menu has its items, Benchmark hidden");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE && !a.quit, "B closes the main menu and does not leave");
    app_action(&a, R3_MENU);
    app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_THEME && a.theme_sel == 0, "the menu opens the theme picker on the theme in use");
    app_action(&a, R3_DOWN);
    CHECK(a.theme_sel == 1 && r3_pal[R3_BLACK] == (0xFF000000u | r3_themes[1].vga[R3_BLACK]), "moving shows the theme");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE && a.theme == 0 && r3_pal[R3_BLACK] == 0xFF000000u && access(conf, F_OK) != 0, "B puts the old theme back and saves nothing");
    app_action(&a, R3_MENU);
    app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    app_action(&a, R3_DOWN);
    app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_BROWSE && a.theme == 2 && access(conf, F_OK) == 0, "A keeps the theme and saves it");
    run_cmd(&a, C_FILECOLORS);
    CHECK(a.no_file_colors == 1, "the menu turns file colours off");
    run_cmd(&a, C_FILEICONS);
    CHECK(a.no_file_icons == 1, "the menu turns file icons off");
    App b;
    app_init(&b, dir, dir);
    r3_theme_apply(0);
    load_settings(&b);
    CHECK(b.theme == 2 && b.no_file_colors == 1 && r3_pal[R3_LIGHT_GRAY] == (0xFF000000u | r3_themes[2].vga[R3_LIGHT_GRAY]), "the next start loads the theme and the file colours");
    CHECK(b.no_file_icons == 1, "...and the file icons setting");
    FILE *f = fopen(conf, "w");
    if (f) { fputs("theme=No Such Theme\nfile_colours=on\njunk\n", f); fclose(f); }
    load_settings(&b);
    CHECK(b.theme == r3_theme_find("Nord") && b.no_file_colors == 0, "an unknown theme name in the file is the default (Nord)");
    unlink(conf);
    load_settings(&b);
    CHECK(b.theme == r3_theme_find("Nord") && r3_pal[R3_BLACK] == (0xFF000000u | r3_themes[b.theme].vga[R3_BLACK]), "no file is the default (Nord), and it is applied");
    app_free(&b);
    app_free(&a);
    unsetenv("R3I6NOS_COMMANDER_CONF");
    r3_theme_apply(0);
}

static void test_ui(const char *root) {
    char p[PATH_MAX], err[256];
    const char *tree[] = {"ui/left/Zeta", "ui/left/alpha", "ui/right"};
    for (int i = 0; i < 3; i++) {
        path_join(p, sizeof p, root, tree[i]);
        CHECK(mkdir_p(p) == 0, "mkdir %s", tree[i]);
    }
    char left[PATH_MAX], right[PATH_MAX];
    path_join(left, sizeof left, root, "ui/left");
    path_join(right, sizeof right, root, "ui/right");
    for (int i = 0; i < 40; i++) {
        char name[32];
        snprintf(name, sizeof name, "file%02d.txt", i);
        path_join(p, sizeof p, left, name);
        write_file(p, "0123456789", 10);
    }
    path_join(p, sizeof p, left, ".hidden");
    write_file(p, "h", 1);
    path_join(p, sizeof p, left, "Notes.txt");
    write_file(p, "line one\nline two\n\ttabbed\n", 26);
    path_join(p, sizeof p, left, "data.bin");
    write_file(p, "\x00\x01\x02" "ABC" "\xff\xfe", 8);

    App a;
    app_init(&a, left, right);
    R3Screen s;
    app_compose(&a, &s);
    CHECK(row_has(&s, 0, "Commander"), "top bar names the app");
    CHECK(row_has(&s, 0, "free"), "top bar shows free space");
    /* entries: .. then folders (alpha, Zeta) then files, case-insensitively */
    CHECK(!strcmp(a.p[0].e[0].name, ".."), "first entry is ..");
    CHECK(!strcmp(a.p[0].e[1].name, "alpha") && !strcmp(a.p[0].e[2].name, "Zeta"), "folders first, case-insensitive: %s %s", a.p[0].e[1].name, a.p[0].e[2].name);
    CHECK(pane_find(&a.p[0], ".hidden") < 0, "hidden files are hidden");
    CHECK(a.p[0].n == 1 + 2 + 40 + 2, "entry count %d", a.p[0].n);
    CHECK(row_has(&s, 3, "/alpha") || row_has(&s, 2, "/alpha"), "a folder shows with a slash");
    CHECK(dump_has(&s, "<DIR>") && dump_has(&s, "UP--DIR"), "folder markers");
    CHECK(dump_has(&s, "10") && dump_has(&s, "1/3"), "sizes and page 1/3 (45 entries, 18 a page)");
    CHECK(row_has(&s, 22, "ui/left") || row_has(&s, 22, "left"), "prompt shows the folder");
    CHECK(row_has(&s, 21, "A open"), "idle tip");
    shot(&a, &s, "1-browse");
    /* the three rows of the command line and the top row are the only things outside the panels */
    for (int c = 0; c < R3_COLS; c++) CHECK(s.bg[c] == R3_BLUE, "top bar is blue");

    /* paging: whole pages */
    app_action(&a, R3_PAGEDOWN);
    CHECK(a.p[0].sel == 18, "page down moves 18");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "2/3"), "page 2 of 3");
    app_action(&a, R3_END);
    CHECK(a.p[0].sel == a.p[0].n - 1, "end");
    app_action(&a, R3_HOME);
    CHECK(a.p[0].sel == 0, "home");

    /* every cell with text passes 4.5:1 */
    for (int i = 0; i < R3_COLS * R3_ROWS; i++)
        if (s.ch[i] != 32 && s.ch[i] != 0) CHECK(r3_contrast_pal(s.fg[i], s.bg[i]) >= 4.5, "low contrast at cell %d (%d on %d)", i, s.fg[i], s.bg[i]);

    /* tagging and the status row */
    a.p[0].sel = pane_find(&a.p[0], "file00.txt");
    app_action(&a, R3_X);
    app_action(&a, R3_X);
    CHECK(pane_tagged(&a.p[0]) == 2, "X tags and moves down (%d)", pane_tagged(&a.p[0]));
    app_compose(&a, &s);
    CHECK(dump_has(&s, "2 tagged 20"), "foot shows the tagged count and bytes");
    app_action(&a, R3_Y);
    CHECK(pane_tagged(&a.p[0]) == a.p[0].n - 1, "Y tags all but ..");
    app_action(&a, R3_Y);
    CHECK(pane_tagged(&a.p[0]) == 0, "Y again untags all");

    /* switch panel with left/right */
    app_action(&a, R3_RIGHT);
    CHECK(a.act == 1, "right switches to the right panel");
    app_action(&a, R3_LEFT);
    CHECK(a.act == 0, "left switches back");

    /* enter a folder and come back, the folder stays selected */
    a.p[0].sel = pane_find(&a.p[0], "alpha");
    app_action(&a, R3_ACCEPT);
    CHECK(strstr(a.p[0].path, "alpha") != NULL, "A enters the folder");
    app_action(&a, R3_BACK);
    CHECK(!strcmp(a.p[0].e[a.p[0].sel].name, "alpha"), "B goes up and keeps the folder selected");

    /* the menu */
    app_action(&a, R3_MORE);
    CHECK(a.mode == M_MENU, "Start opens the menu");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Make directory") && !dump_has(&s, "Quit") && dump_has(&s, "Hidden files"), "menu items (Quit is the main menu's alone)");
    shot(&a, &s, "2-menu");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE, "B closes the menu");

    /* hidden files and sorting from the menu */
    run_cmd(&a, C_HIDDEN);
    CHECK(pane_find(&a.p[0], ".hidden") >= 0, "hidden files shown");
    run_cmd(&a, C_HIDDEN);
    run_cmd(&a, C_SORT);
    CHECK(a.opt.sort == SORT_SIZE, "sort by size");
    run_cmd(&a, C_SORT);
    run_cmd(&a, C_SORT);
    CHECK(a.opt.sort == SORT_NAME, "sort cycles back to name");

    /* copy needs two different folders and asks first, with Yes preselected */
    a.p[0].sel = pane_find(&a.p[0], "file01.txt");
    run_cmd(&a, C_COPY);
    CHECK(a.mode == M_CONFIRM && a.conf_sel == 0, "copy asks, Yes first");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Copy 1 item?") && dump_has(&s, "Yes, copy to"), "copy confirmation text");
    shot(&a, &s, "3-confirm-copy");
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_JOB, "A starts the job");
    app_compose(&a, &s);
    CHECK(row_has(&s, 21, "B cancels"), "job tip");
    CHECK(row_has(&s, 21, "Copying 1 of 1, 0 s"), "the job row says the step and the seconds (rule 18)");
    shot(&a, &s, "4-job");
    for (int g = 0; g < 1000 && a.mode == M_JOB; g++) app_tick(&a, 50);
    CHECK(a.mode == M_BROWSE && strstr(a.reply, "Copied 1 item"), "copy finished: %s", a.reply);
    path_join(p, sizeof p, right, "file01.txt");
    CHECK(exists(p), "copied into the other panel");
    CHECK(pane_find(&a.p[1], "file01.txt") >= 0, "the other panel was refreshed");
    /* again: the name exists, so a dialog asks; Skip is reported as a warning */
    run_cmd(&a, C_COPY);
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_CONFLICT && a.cf_sel == 0, "a name that exists asks, Overwrite first");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Exists: file01.txt") && dump_has(&s, "Overwrite") && dump_has(&s, "Keep both") && dump_has(&s, "Skip"), "conflict dialog text");
    shot(&a, &s, "3b-conflict");
    app_action(&a, R3_DOWN);
    app_action(&a, R3_DOWN);
    CHECK(a.cf_sel == 2, "down twice reaches Skip");
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_JOB, "the answer starts the job");
    for (int g = 0; g < 1000 && a.mode == M_JOB; g++) app_tick(&a, 50);
    CHECK(strstr(a.reply, "skipped") && a.reply_style == R3_ST_WARN, "second copy is reported as skipped: %s", a.reply);
    /* B on the dialog cancels everything */
    run_cmd(&a, C_COPY);
    app_action(&a, R3_ACCEPT);
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE && a.cf_srcs == NULL, "B cancels the whole copy");
    /* Keep both: the new copy is "file01 (2).txt", the old one is untouched */
    run_cmd(&a, C_COPY);
    app_action(&a, R3_ACCEPT);
    app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    for (int g = 0; g < 1000 && a.mode == M_JOB; g++) app_tick(&a, 50);
    path_join(p, sizeof p, right, "file01 (2).txt");
    CHECK(exists(p) && strstr(a.reply, "Copied 1 item"), "keep both makes 'file01 (2).txt': %s", a.reply);
    /* Overwrite: different content in the destination is replaced */
    path_join(p, sizeof p, right, "file01.txt");
    { FILE *f = fopen(p, "w"); if (f) { fputs("old", f); fclose(f); } }
    run_cmd(&a, C_COPY);
    app_action(&a, R3_ACCEPT);
    app_action(&a, R3_ACCEPT);
    for (int g = 0; g < 1000 && a.mode == M_JOB; g++) app_tick(&a, 50);
    { size_t ln = 0; char *got = slurp(p, &ln); CHECK(got && ln != 3, "overwrite replaced the old content (%zu bytes)", ln); free(got); }

    /* delete asks with No preselected: A alone deletes nothing */
    a.p[0].sel = pane_find(&a.p[0], "file02.txt");
    run_cmd(&a, C_DELETE);
    CHECK(a.mode == M_CONFIRM && a.conf_sel == 1, "delete asks, No first");
    app_action(&a, R3_ACCEPT);
    path_join(p, sizeof p, left, "file02.txt");
    CHECK(a.mode == M_BROWSE && exists(p), "A on the default No keeps the file");
    run_cmd(&a, C_DELETE);
    app_action(&a, R3_UP);
    CHECK(a.conf_sel == 0, "up moves to Yes");
    app_action(&a, R3_ACCEPT);
    for (int g = 0; g < 1000 && a.mode == M_JOB; g++) app_tick(&a, 50);
    CHECK(!exists(p) && strstr(a.reply, "Deleted 1 item"), "delete done: %s", a.reply);

    /* B cancels a running job */
    a.p[0].sel = pane_find(&a.p[0], "file03.txt");
    run_cmd(&a, C_COPY);
    app_action(&a, R3_ACCEPT);
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE && strstr(a.reply, "Cancelled"), "B cancels: %s", a.reply);

    /* rename with the pad: Up/Down cycle the last letter, Right adds one, Left deletes */
    a.p[0].sel = pane_find(&a.p[0], "file04.txt");
    run_cmd(&a, C_RENAME);
    CHECK(a.mode == M_INPUT && !strcmp(a.buf, "file04.txt"), "rename starts with the old name");
    app_action(&a, R3_LEFT);
    app_action(&a, R3_LEFT);
    app_action(&a, R3_LEFT);
    app_action(&a, R3_LEFT);
    CHECK(!strcmp(a.buf, "file04"), "Left deletes: %s", a.buf);
    app_action(&a, R3_UP);
    CHECK(!strcmp(a.buf, "file05"), "Up steps the last character: %s", a.buf);
    app_action(&a, R3_RIGHT);
    CHECK(!strcmp(a.buf, "file05a"), "Right adds a letter: %s", a.buf);
    app_action(&a, R3_DOWN);
    CHECK(!strcmp(a.buf, "file05~"), "Down steps back through the list (a wraps to the end of it): '%s'", a.buf);
    app_text(&a, "x.txt");
    CHECK(!strcmp(a.buf, "file05~x.txt"), "typed text is added: %s", a.buf);
    app_compose(&a, &s);
    CHECK(row_has(&s, 21, "Rename file04.txt to:") && row_has(&s, 22, "file05~x.txt"), "the line is shown on the prompt row");
    shot(&a, &s, "5-rename");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE, "B cancels typing");
    path_join(p, sizeof p, left, "file04.txt");
    CHECK(exists(p), "a cancelled rename changes nothing");
    run_cmd(&a, C_RENAME);
    a.buf[0] = 0;
    app_text(&a, "renamed.txt");
    app_action(&a, R3_ACCEPT);
    path_join(p, sizeof p, left, "renamed.txt");
    CHECK(exists(p) && !strcmp(a.p[0].e[a.p[0].sel].name, "renamed.txt"), "renamed and selected: %s", a.reply);
    run_cmd(&a, C_RENAME);
    a.buf[0] = 0;
    app_text(&a, "file05.txt");
    app_action(&a, R3_ACCEPT);
    CHECK(strstr(a.reply, "already exists") && a.reply_style == R3_ST_ERROR, "an existing name is refused: %s", a.reply);

    /* new folder */
    run_cmd(&a, C_MKDIR);
    CHECK(a.mode == M_INPUT && !strcmp(a.buf, "New folder"), "new folder starts with a name");
    app_action(&a, R3_ACCEPT);
    path_join(p, sizeof p, left, "New folder");
    CHECK(exists(p), "folder made: %s", a.reply);

    /* the viewer: text wraps into pages, a binary file is hex */
    a.p[0].sel = pane_find(&a.p[0], "Notes.txt");
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_VIEW && !viewer_tab(&a.view)->v.hex && viewer_tab(&a.view)->v.n >= 3, "text view (%d lines)", viewer_tab(&a.view)->v.n);
    app_compose(&a, &s);
    CHECK(dump_has(&s, "line one") && dump_has(&s, "    tabbed") && !dump_has(&s, "Page 1/1"), "text and tab shown, no page number for one page");
    shot(&a, &s, "6-view-text");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE, "B closes the viewer");
    a.p[0].sel = pane_find(&a.p[0], "data.bin");
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_VIEW && viewer_tab(&a.view)->v.hex, "binary shows as hex");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "000000  00 01 02 41 42 43 FF FE  |...ABC..|"), "hex line");
    shot(&a, &s, "7-view-hex");
    app_action(&a, R3_BACK);

    /* a long line wraps at 62 and pages by 18 */
    char *longtxt = malloc(62 * 40 + 1);
    memset(longtxt, 'w', 62 * 40);
    path_join(p, sizeof p, left, "long.txt");
    write_file(p, longtxt, 62 * 40);
    free(longtxt);
    View v;
    CHECK(view_load(&v, p, err, sizeof err) == 0 && v.n == 40 && view_pages(&v) == 3, "62 columns a line, 18 lines a page (%d lines)", v.n);
    view_free(&v);

    /* quit: only the main menu's Quit leaves (rule 17): not B, not Select + Start, not a key */
    a.mode = M_BROWSE;
    app_action(&a, R3_BACK);
    app_action(&a, R3_SELECT);
    app_action(&a, R3_START);
    app_action(&a, R3_BACK);
    CHECK(!a.quit, "no one-touch button leaves");
    app_action(&a, R3_MENU);
    for (int i = 0; i < 5; i++) app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    CHECK(a.quit, "Quit in the main menu leaves");
    a.quit = 0;
    /* the chords: Fn turns the panels, L2+R2 is the commands menu, the Keymap opens on the folders' page and its test shows presses */
    a.mode = M_BROWSE; a.act = 0;
    app_action(&a, R3_PANEL_NEXT);
    CHECK(a.act == 1, "Fn is the other panel");
    app_action(&a, R3_PANEL_FIRST);
    CHECK(a.act == 0, "L1+Fn is the first panel");
    app_action(&a, R3_CONTEXT);
    CHECK(a.mode == M_MENU, "L2+R2 opens the commands menu");
    app_action(&a, R3_CONTEXT);
    CHECK(a.mode == M_BROWSE, "L2+R2 closes it");
    app_action(&a, R3_MENU);
    for (int i = 0; i < 2; i++) app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_KEYMAP && a.km.page == 1, "Keymap opens on the folders page");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Keymap: Folders") && dump_has(&s, "Tag or untag"), "the Keymap shows the folders' buttons");
    char kmsg[160];
    CHECK(r3_km_selftest(KM_PAGES, 2, kmsg, sizeof kmsg) == 0, "%s", kmsg);
    app_action(&a, R3_END);
    r3_km_button(&a.km, R3_BTN_X, 1, NULL);
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Last: X") && dump_has(&s, "Tag or untag"), "the test page names what X does here");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_KEYMAP, "B only shows on the test page");
    app_action(&a, R3_MENU);
    CHECK(a.mode == M_BROWSE, "L1+R1 leaves the Keymap's test");
    app_action(&a, R3_MENU);
    for (int i = 0; i < 3; i++) app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_RPTASK, "Device report asks first");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "unplug the charger"), "it says what the report needs");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE && !a.pending_report, "B cancels it");
    app_action(&a, R3_MENU);
    for (int i = 0; i < 3; i++) app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_BROWSE && a.pending_report, "A runs it");
    a.pending_report = 0;
    app_free(&a);
}

/* ---- the formats: identification, Info, Content, pictures and art (fixtures from selftest_data.h) ------------------------------ */

static char g_fxdir[PATH_MAX];

static const Fixture *fx_find(const char *id) {
    for (size_t i = 0; i < sizeof FIXTURES / sizeof FIXTURES[0]; i++)
        if (!strcmp(FIXTURES[i].id, id)) return &FIXTURES[i];
    for (size_t i = 0; i < sizeof ASE_FIXTURES / sizeof ASE_FIXTURES[0]; i++)
        if (!strcmp(ASE_FIXTURES[i].id, id)) return &ASE_FIXTURES[i];
    return NULL;
}

/* The fixture written to the test folder; its path. */
static const char *fx_path(const char *id) {
    static char p[PATH_MAX];
    const Fixture *fx = fx_find(id);
    if (!fx) return "";
    path_join(p, sizeof p, g_fxdir, fx->name);
    if (!exists(p)) write_file(p, (const char *)fx->data, fx->len);
    return p;
}

static FType fx_type(const char *id) {
    FFile f;
    char err[256];
    FType t = {"", "", -1};
    if (ff_open(&f, fx_path(id), err, sizeof err) != 0) return t;
    t = ff_identify(&f);
    ff_close(&f);
    return t;
}

/* Whether the Info page has row `key` whose value contains `want`. */
static int fx_info(const char *id, const char *key, const char *want) {
    FFile f;
    char err[256];
    if (ff_open(&f, fx_path(id), err, sizeof err) != 0) return 0;
    FInfo in = {0, 0, 0};
    ff_info(&f, ff_identify(&f), &in);
    ff_close(&f);
    int ok = 0;
    for (int i = 0; i < in.n; i++)
        if (!strcmp(in.r[i].k, key) && strstr(in.r[i].v, want)) ok = 1;
    if (!ok) {
        fprintf(stderr, "  %s Info has:\n", id);
        for (int i = 0; i < in.n; i++) fprintf(stderr, "    %s: %s\n", in.r[i].k, in.r[i].v);
    }
    info_free(&in);
    return ok;
}

/* Whether the Content page (lines or unpacked bytes) contains `want` (and says what it has when not, unless quiet). */
static int fx_content_q(const char *id, const char *want, int quiet) {
    FFile f;
    char err[256], name[32];
    if (ff_open(&f, fx_path(id), err, sizeof err) != 0) return 0;
    FText t = {0, 0, 0, 0, 0};
    uint8_t *raw = NULL;
    size_t rawn = 0;
    int fc = ff_content(&f, ff_identify(&f), &t, &raw, &rawn, name, sizeof name);
    ff_close(&f);
    int ok = (fc == FC_LINES && t.s && strstr(t.s, want)) || (fc == FC_BYTES && raw && memmem(raw, rawn, want, strlen(want)));
    if (!ok && !quiet) fprintf(stderr, "  %s Content (%s): %s\n", id, name, fc == FC_LINES && t.s ? t.s : "(none)");
    free(raw);
    text_free(&t);
    return ok;
}

static int fx_content(const char *id, const char *want) { return fx_content_q(id, want, 0); }

static void test_formats(const char *root) {
    path_join(g_fxdir, sizeof g_fxdir, root, "formats");
    CHECK(mkdir_p(g_fxdir) == 0, "fixtures folder");

    /* identification */
    static const struct { const char *id; int kind; } kinds[] = {
        {"jpeg_base", K_JPEG}, {"jpeg_prog", K_JPEG}, {"png_rgba", K_PNG}, {"png_adam7", K_PNG}, {"gif", K_GIF}, {"bmp8", K_BMP}, {"tga", K_TGA},
        {"pcx", K_PCX}, {"ppm", K_PNM}, {"ico", K_ICO}, {"qoi", K_QOI}, {"wav", K_WAV}, {"midi", K_MIDI}, {"mod", K_MOD}, {"mp3", K_MP3},
        {"flac", K_FLAC}, {"docx", K_OOXML}, {"targz", K_GZIP}, {"gz", K_GZIP}, {"tarxz", K_XZ}, {"xz", K_XZ}, {"tarzst", K_ZSTD}, {"zst", K_ZSTD}, {"deb_xz", K_DEB}, {"deb_zst", K_DEB}, {"sqlite", K_SQLITE}, {"pdf", K_PDF}, {"rtf", K_RTF},
        {"html", K_HTML}, {"mbr", K_DISK}, {"ansi", K_ANSI}, {"xbin", K_XBIN},
        {"ase_rgba", K_ASE}, {"ase_gray", K_ASE}, {"ase_idx", K_ASE}, {"ase_oldpal", K_ASE},
    };
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        FType t = fx_type(kinds[i].id);
        CHECK(t.kind == kinds[i].kind, "%s is identified as %s (kind %d, want %d)", kinds[i].id, t.label, t.kind, kinds[i].kind);
    }

    /* Info */
    CHECK(fx_info("jpeg_base", "Dimensions", "24 x 16") && fx_info("jpeg_base", "Coding", "baseline"), "JPEG size and coding");
    CHECK(fx_info("jpeg_prog", "Coding", "progressive"), "progressive JPEG is named");
    CHECK(fx_info("png_adam7", "Colour", "palette, 2 bits") && fx_info("png_adam7", "Colour", "interlaced") && fx_info("png_adam7", "Title", "Adam7 test"), "PNG header and text");
    CHECK(fx_info("gif", "Dimensions", "10 x 6"), "GIF size");
    CHECK(fx_info("wav", "Sound", "mono, 8000 Hz, 16-bit") && fx_info("wav", "Duration", "0.05 s") && fx_info("wav", "Coding", "PCM"), "WAV");
    CHECK(fx_info("midi", "Title", "Test song") && fx_info("midi", "Duration", "2.00 s") && fx_info("midi", "Notes", "4 on 1 channel"), "MIDI: name, length, notes");
    CHECK(fx_info("midi", "Tempo", "120 BPM"), "MIDI tempo");
    CHECK(fx_info("mod", "Title", "commander test") && fx_info("mod", "Channels", "4"), "MOD");
    CHECK(fx_info("mp3", "Title", "Mp3 title") && fx_info("mp3", "Bit rate", "128 kbit/s") && fx_info("mp3", "Sound", "44100 Hz"), "MP3 tag and frame");
    CHECK(fx_info("flac", "Sound", "stereo, 44100 Hz, 16-bit") && fx_info("flac", "Title", "Flacky"), "FLAC");
    CHECK(fx_info("docx", "Title", "Docx title") && fx_info("docx", "Author", "Commander"), "docx properties");
    CHECK(fx_info("targz", "Contents", "a TAR archive, 2 entries"), "tar.gz holds a TAR");
    CHECK(fx_info("gz", "Original name", "notes.txt") && fx_info("gz", "Unpacked", "64 B"), "gzip name and size");
    CHECK(fx_info("tarxz", "Contents", "a TAR archive, 2 entries") && fx_info("xz", "Contents", "text") && fx_info("xz", "Check", "CRC64"), ".tar.xz holds a TAR; an .xz of text");
    CHECK(fx_info("tarzst", "Contents", "a TAR archive, 2 entries") && fx_info("zst", "Contents", "text"), ".tar.zst holds a TAR; a .zst of text");
    CHECK(fx_info("deb_xz", "Package", "hello-test") && fx_info("deb_xz", "Control part", "xz") && fx_info("deb_zst", "Package", "hello-test") && fx_info("deb_zst", "Control part", "zstd"), "a .deb's control part in xz and in zstd");
    CHECK(fx_info("sqlite", "Tables", "songs") && fx_info("sqlite", "Schema", "1 tables, 1 indexes"), "SQLite schema");
    CHECK(fx_info("pdf", "Pages", "2") && fx_info("pdf", "Title", "PDF title") && fx_info("pdf", "Author", "Ann"), "PDF pages and info");
    CHECK(fx_info("rtf", "Title", "RTF title"), "RTF title");
    CHECK(fx_info("html", "Title", "Page title"), "HTML title");
    CHECK(fx_info("mbr", "Partition 1", "FAT32") && fx_info("mbr", "Partition 1", "R36S CARD") && fx_info("mbr", "Partition 1", "boot"), "MBR partition and label");
    CHECK(fx_info("xbin", "Characters", "3 x 1"), "XBin size");
    CHECK(fx_info("ase_rgba", "Dimensions", "8 x 6") && fx_info("ase_rgba", "Colour", "RGBA, 32 bits") && fx_info("ase_rgba", "Frames", "3, 450 ms") && fx_info("ase_rgba", "Durations", "100, 200, 150 ms"), "Aseprite: size, colour, frames and durations");
    CHECK(fx_info("ase_rgba", "Layers", "8") && fx_info("ase_rgba", "Layer 1", "Background") && fx_info("ase_rgba", "Layer 3", "Hidden (hidden)") && fx_info("ase_rgba", "Layer 4", "Fx (group) (hidden)") &&
          fx_info("ase_rgba", "Layer 5", "InFx (hidden)") && fx_info("ase_rgba", "Layer 8", "Tiles (tilemap)"), "Aseprite: layers, groups, hidden and tilemap");
    CHECK(fx_info("ase_rgba", "Tag 1", "walk, frames 1-2, forward") && fx_info("ase_rgba", "Tag 2", "back, frames 2-3, ping-pong"), "Aseprite: tags");
    CHECK(fx_info("ase_rgba", "Not drawn", "1 tilemap layer") && fx_info("ase_rgba", "Not drawn", "1 layer with a hue"), "Aseprite: what is not drawn is said");
    CHECK(fx_info("ase_gray", "Colour", "grayscale, 16 bits") && fx_info("ase_gray", "Dimensions", "4 x 4"), "Aseprite: grayscale");
    CHECK(fx_info("ase_idx", "Colour", "indexed, 8 bits") && fx_info("ase_idx", "Palette", "4 colours") && fx_info("ase_idx", "Transparent index", "0"), "Aseprite: indexed, palette and transparent index");
    CHECK(fx_info("ase_oldpal", "Palette", "3 colours") && fx_info("ase_oldpal", "Transparent index", "255"), "Aseprite: the old palette chunk");

    /* Content */
    CHECK(fx_content("docx", "Hello from a docx") && fx_content("docx", "Second & last"), "docx text");
    CHECK(fx_content("targz", "game/main.lua") && fx_content("targz", "game/readme.txt"), "tar.gz listing");
    CHECK(fx_content("gz", "gzip says hello"), "gzip unpacked");
    CHECK(fx_content("tarxz", "game/main.lua") && fx_content("tarxz", "game/readme.txt") && fx_content("xz", "xz says hello"), ".tar.xz listed, .xz unpacked");
    CHECK(fx_content("tarzst", "game/main.lua") && fx_content("tarzst", "game/readme.txt") && fx_content("zst", "zstd says hello"), ".tar.zst listed, .zst unpacked");
    CHECK(fx_content("deb_xz", "usr/bin/hello") && fx_content("deb_xz", "Version: 1.2-3") && fx_content("deb_zst", "usr/bin/hello") && fx_content("deb_zst", "Version: 1.2-3"), "a .deb's files and control, xz and zstd");
    CHECK(fx_content("pdf", "Hello PDF") && fx_content("pdf", "Second page"), "PDF text, plain and Flate");
    CHECK(fx_content("rtf", "Hello RTF") && fx_content("rtf", "Caf\xC3\xA9") && !fx_content_q("rtf", "Arial;", 1), "RTF text without the font table");
    CHECK(fx_content("html", "One & two") && fx_content("html", "Heading"), "HTML text");
    CHECK(fx_content("midi", "la la") && fx_content("midi", "Test song"), "MIDI names and lyrics");
    CHECK(fx_content("mod", "bass drum"), "MOD sample names");
    CHECK(fx_content("sqlite", "table    songs") && fx_content("sqlite", "index    by_plays"), "SQLite schema list");
    CHECK(fx_content("mbr", "FAT32"), "MBR partition list");

    /* pictures: the decoders against Pillow */
    for (size_t i = 0; i < sizeof FIXTURE_PIXELS / sizeof FIXTURE_PIXELS[0]; i++) {
        const FixturePixel *px = &FIXTURE_PIXELS[i];
        const Fixture *fx = fx_find(px->id);
        FImage im;
        char err[160] = "";
        const char *dot = strrchr(fx->name, '.');
        int rc = img_decode(img_kind(fx->data, fx->len, dot ? dot + 1 : ""), fx->data, fx->len, &im, err, sizeof err);
        CHECK(rc == 0, "%s decodes: %s", px->id, err);
        if (rc != 0) continue;
        uint32_t c = im.px[(size_t)px->y * im.w + px->x];
        int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255), al = (int)(c >> 24);
        int tol = !strncmp(px->id, "jpeg", 4) ? 10 : 0;
        CHECK(abs(r - px->r) <= tol && abs(g - px->g) <= tol && abs(b - px->b) <= tol && abs(al - px->a) <= tol,
              "%s at %d,%d is %d,%d,%d,%d; Pillow says %d,%d,%d,%d", px->id, px->x, px->y, r, g, b, al, px->r, px->g, px->b, px->a);
        img_free(&im);
    }
    {
        const Fixture *fx = fx_find("qoi");
        FImage im;
        char err[160];
        CHECK(img_decode(IMG_QOI, fx->data, fx->len, &im, err, sizeof err) == 0 && im.w == 2 && im.px[1] == 0xFFC86432u && im.px[3] == 0x80FFFFFFu, "QOI pixels");
        img_free(&im);
        fx = fx_find("jpeg_prog");
        CHECK(img_decode(IMG_JPEG, fx->data, fx->len, &im, err, sizeof err) != 0 && strstr(err, "progressive"), "a progressive JPEG says why it is not drawn");
        FImage small = {2, 1, NULL}, fit;
        uint32_t two[2] = {0xFFFF0000u, 0x00000000u};
        small.px = two;
        CHECK(img_fit(&small, 640, 400, &fit) == 0 && fit.w == 640 && fit.h == 320 && fit.px[0] == 0xFFFF0000u, "a small picture grows by a whole number");
        CHECK(fit.px && (fit.px[639] & 0xFFFFFF) != 0 && (fit.px[639] & 0xFFFFFF) < 0x505050, "transparency shows the checkerboard");
        img_free(&fit);
        unsigned char zbuf[64];
        static const unsigned char bad[] = {0x78, 0x9C, 0xFF, 0xFF, 0xFF};
        CHECK(fi_zlib(bad, sizeof bad, zbuf, sizeof zbuf, NULL) < 0, "damaged DEFLATE is refused");
    }

    /* Aseprite: every probed pixel of every frame against the plain composite make_ase.py wrote (to within 1 for rounding) */
    for (size_t i = 0; i < sizeof ASE_PIXELS / sizeof ASE_PIXELS[0]; i++) {
        const AsePixel *px = &ASE_PIXELS[i];
        const Fixture *fx = fx_find(px->id);
        Ase ase;
        FImage im;
        char err[160] = "";
        CHECK(ase_open(&ase, fx->data, fx->len, err, sizeof err) == 0, "%s opens: %s", px->id, err);
        if (ase.nframes == 0) continue;
        CHECK(ase_render(&ase, px->frame, &im, err, sizeof err) == 0, "%s frame %d draws: %s", px->id, px->frame, err);
        if (im.px) {
            uint32_t c = im.px[(size_t)px->y * im.w + px->x];
            int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255), al = (int)(c >> 24);
            CHECK(abs(r - px->r) <= 1 && abs(g - px->g) <= 1 && abs(b - px->b) <= 1 && abs(al - px->a) <= 1,
                  "%s frame %d at %d,%d is %d,%d,%d,%d; the plain composite says %d,%d,%d,%d", px->id, px->frame, px->x, px->y, r, g, b, al, px->r, px->g, px->b, px->a);
        }
        img_free(&im);
        ase_free(&ase);
    }
    {
        /* cut short at every length and with a byte damaged anywhere: an answer or an error, never a crash (tests/test_ase.sh repeats this under the sanitizers) */
        static const char *ids[] = {"ase_rgba", "ase_gray", "ase_idx", "ase_oldpal"};
        long opened = 0, tries = 0;
        for (size_t k = 0; k < sizeof ids / sizeof ids[0]; k++) {
            const Fixture *fx = fx_find(ids[k]);
            uint8_t *copy = (uint8_t *)malloc(fx->len);
            for (unsigned len = 0; len <= fx->len; len++) {
                for (int dmg = 0; dmg < 2; dmg++) {
                    memcpy(copy, fx->data, len);
                    if (dmg && len > 0) copy[len - 1] ^= 0xFF;
                    Ase ase;
                    char err[96];
                    tries++;
                    if (ase_open(&ase, copy, len, err, sizeof err) == 0) {
                        opened++;
                        for (int fr = 0; fr < ase.nframes; fr++) {
                            FImage im;
                            if (ase_render(&ase, fr, &im, err, sizeof err) == 0) img_free(&im);
                        }
                        ase_free(&ase);
                    }
                }
            }
            free(copy);
        }
        CHECK(tries > 2000 && opened > 0 && opened < tries, "damaged and cut-short Aseprite files: %ld tries, %ld still open", tries, opened);
        const Fixture *fx = fx_find("ase_rgba");
        uint8_t small[128];
        memcpy(small, fx->data, 128);
        Ase ase;
        char err[96];
        CHECK(ase_open(&ase, small, 128, err, sizeof err) != 0, "a header with no frame is refused");
        CHECK(!ase_header_ok(fx->data, 100, fx->len) && ase_header_ok(fx->data, fx->len, fx->len), "the header check needs the whole 128 bytes");
    }

    /* art */
    {
        FFile f;
        char err[160];
        Art art;
        CHECK(ff_open(&f, fx_path("ansi"), err, sizeof err) == 0 && art_load(&art, &f, K_ANSI, err, sizeof err) == 0, "ANSI loads");
        CHECK(art.ch[0] == 'H' && art.at[0] == 0x0E && art.ch[2] == ' ' && art.at[2] == 0x17 && art.ch[3] == 'X' && art.at[3] == 0x14, "ANSI colours: bold yellow, blue background, red");
        CHECK(art.h == 2 && art.ch[art.w + 2] == 'Z', "ANSI cursor move to the right (%d rows)", art.h);
        art_free(&art);
        ff_close(&f);
        CHECK(ff_open(&f, fx_path("xbin"), err, sizeof err) == 0 && art_load(&art, &f, K_XBIN, err, sizeof err) == 0 && art.w == 3 && art.ch[2] == 'C' && art.at[2] == 0x4A, "XBin cells");
        art_free(&art);
        ff_close(&f);
    }

#ifdef __linux__
    {
        FFile f;
        char err[160];
        if (ff_open(&f, "/proc/self/exe", err, sizeof err) == 0) {
            FType t = ff_identify(&f);
            CHECK(t.kind == K_ELF, "this program is an ELF (%s)", t.label);
            FInfo in = {0, 0, 0};
            ff_info(&f, t, &in);
            int kind_row = 0;
            for (int i = 0; i < in.n; i++) if (!strcmp(in.r[i].k, "Kind")) kind_row = 1;
            CHECK(kind_row, "ELF details");
#ifdef __aarch64__
            int r36s = 0;
            for (int i = 0; i < in.n; i++) if (!strcmp(in.r[i].k, "On the R36S") && strstr(in.r[i].v, "right kind")) r36s = 1;
            CHECK(r36s, "an ARM64 program is the R36S's kind");
#endif
            info_free(&in);
            ff_close(&f);
        }
    }
#endif
}

/* Opening a file inside an archive from the viewer's Contents list, and extracting it to the other panel. */
static void test_archive_members(const char *root) {
    char out[PATH_MAX], dest[PATH_MAX], body[256];
    path_join(out, sizeof out, root, "extracted");
    CHECK(mkdir_p(out) == 0, "extract folder");
    App a;
    app_init(&a, g_fxdir, out);
    R3Screen s;

    {   /* a blocking open is a wait (rule 18): drawn only when it takes over 400 ms, with the name, a moving indicator and the seconds */
        wait_calls = 0; wait_last[0] = 0;
        a.wait_hook = wait_capture; a.wait_threaded = 1;
        int quick = run_blocking(&a, "Opening", "quick.bin", 10, wait_fast, NULL);
        CHECK(quick == 7 && wait_calls == 0, "a quick open draws no wait screen (%d calls)", wait_calls);
        int slow = run_blocking(&a, "Opening", "big archive.tar.xz", 5000000, wait_slow, NULL);
        CHECK(slow == 9 && wait_calls >= 2, "a slow open returns its result and draws the wait screen (%d draws)", wait_calls);
        CHECK(strstr(wait_last, "big archive.tar.xz") && strstr(wait_last, " bytes: this can take a while."), "the wait screen names the file and its size: %s", wait_last);
        CHECK(strstr(wait_last, "Opening") && strstr(wait_last, " s") && strstr(wait_last, "[") , "and says what it is doing, the seconds, and a moving indicator: %s", wait_last);
        wait_calls = 0;
        CHECK(start_viewer(&a, fx_path("targz"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 2 && wait_calls == 0, "an open on the thread gives the same viewer as one on the caller's");
        a.wait_hook = NULL; a.wait_threaded = 0;
    }
    /* a tar.gz: the list, picking, opening a member, and back */
    CHECK(start_viewer(&a, fx_path("targz"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 2, "tar.gz opens as a list of 2 members");
    CHECK(!strcmp(a.view.arc.m[0].name, "game/main.lua") && a.view.sel == 0, "the first member is picked");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "game/main.lua") && dump_has(&s, "Up/Down pick  A open  Start extract  B close"), "the list and its hint are drawn");
    app_action(&a, R3_DOWN);
    CHECK(a.view.sel == 1, "Down picks the next member");
    app_action(&a, R3_DOWN);
    CHECK(a.view.sel == 1, "Down stops at the last member");
    app_action(&a, R3_UP);
    CHECK(a.view.sel == 0, "Up picks the one above");
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_VIEW && a.vdepth == 1 && !a.view.has_arc && strstr(a.view.title, "game/main.lua"), "A opens the member (title %s)", a.view.title);
    char tmpfile[PATH_MAX];
    copy_str(tmpfile, sizeof tmpfile, a.vtmpfile);
    CHECK(tmpfile[0] && exists(tmpfile), "the member is a temporary file");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "print('hi')") && dump_has(&s, "B back"), "the member's text is shown, and B goes back");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_VIEW && a.vdepth == 0 && a.view.has_arc && a.view.cur == a.view.arc_tab && a.view.sel == 0, "B returns to the list");
    CHECK(!exists(tmpfile) && !a.vtmpfile[0], "the temporary file is gone");

    /* extract the second member to the other panel */
    app_action(&a, R3_DOWN);
    app_action(&a, R3_MORE);
    path_join(dest, sizeof dest, out, "readme.txt");
    CHECK(exists(dest), "Start extracts into the other panel's folder");
    FILE *f = fopen(dest, "rb");
    size_t got = f ? fread(body, 1, sizeof body - 1, f) : 0;
    if (f) fclose(f);
    body[got] = 0;
    CHECK(got == 80 && !strncmp(body, "read me\nread me\n", 16), "the extracted file has the member's bytes (%zu)", got);
    CHECK(a.reply_style == R3_ST_OK && strstr(a.reply, "Extracted readme.txt"), "it says so: %s", a.reply);
    int found = 0;
    for (int i = 0; i < other(&a)->n; i++) if (!strcmp(other(&a)->e[i].name, "readme.txt")) found = 1;
    CHECK(found, "the other panel lists it");
    write_file(dest, "mine", 4);
    app_action(&a, R3_MORE);
    f = fopen(dest, "rb");
    got = f ? fread(body, 1, sizeof body - 1, f) : 0;
    if (f) fclose(f);
    CHECK(got == 4 && a.reply_style == R3_ST_WARN && strstr(a.reply, "not overwritten"), "a name that is there is never overwritten: %s", a.reply);
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE, "B closes the viewer");

    /* a ZIP holding a folder, a tar.gz and a text file: a folder says so, and archives open inside archives */
    CHECK(start_viewer(&a, fx_path("zip_nested"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 3, "a ZIP lists 3 members");
    app_action(&a, R3_ACCEPT);
    CHECK(a.vdepth == 0 && a.reply_style == R3_ST_WARN && strstr(a.reply, "a folder"), "a folder member is not opened: %s", a.reply);
    app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    CHECK(a.vdepth == 1 && a.view.has_arc && a.view.arc.n == 2 && strstr(a.view.title, "bundle.zip > inner/game.tar.gz"), "a tar.gz inside the ZIP opens as a list (title %s)", a.view.title);
    char outer[PATH_MAX];
    copy_str(outer, sizeof outer, a.vtmpfile);
    app_action(&a, R3_ACCEPT);
    CHECK(a.vdepth == 2 && !a.view.has_arc && strstr(a.view.title, "bundle.zip > inner/game.tar.gz > game/main.lua") == NULL && strstr(a.view.title, "game/main.lua"), "and a member of that opens too (title %s)", a.view.title);
    char innerf[PATH_MAX];
    copy_str(innerf, sizeof innerf, a.vtmpfile);
    app_action(&a, R3_BACK);
    CHECK(a.vdepth == 1 && a.view.has_arc && a.view.sel == 0 && !exists(innerf) && exists(outer), "B goes up one level at a time");
    app_action(&a, R3_BACK);
    CHECK(a.vdepth == 0 && a.view.has_arc && a.view.sel == 1 && !exists(outer), "back in the ZIP at the member left from");
    app_action(&a, R3_ACCEPT);
    app_action(&a, R3_ACCEPT);
    CHECK(a.vdepth == 2, "opened again");
    app_free(&a);
    CHECK(!exists(outer) && !exists(innerf), "closing the app removes the temporary files");

    /* xz, zstd and .deb members */
    app_init(&a, g_fxdir, out);
    CHECK(start_viewer(&a, fx_path("tarxz"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 2, ".tar.xz is a list");
    app_action(&a, R3_ACCEPT);
    app_compose(&a, &s);
    CHECK(a.vdepth == 1 && dump_has(&s, "print('hi')"), "a member of a .tar.xz opens");
    app_action(&a, R3_BACK);
    CHECK(start_viewer(&a, fx_path("tarzst"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 2, ".tar.zst is a list");
    app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    app_compose(&a, &s);
    CHECK(a.vdepth == 1 && dump_has(&s, "read me"), "a member of a .tar.zst opens");
    app_action(&a, R3_BACK);
    CHECK(start_viewer(&a, fx_path("deb_xz"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 2 && !strcmp(a.view.arc.m[0].name, "./usr/bin/hello"), "a .deb (xz) lists its files");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "-- files (data.tar, xz) --") && dump_has(&s, "usr/bin/hello"), "with its heading");
    app_action(&a, R3_ACCEPT);
    app_compose(&a, &s);
    CHECK(a.vdepth == 1 && dump_has(&s, "echo hello"), "a file from a .deb opens");
    app_action(&a, R3_BACK);
    CHECK(start_viewer(&a, fx_path("deb_zst"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 2, "a .deb (zstd) lists its files");

    CHECK(start_viewer(&a, fx_path("cpio_newc"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 3 && a.view.arc.m[0].type == AM_DIR, "a cpio lists 3 members");
    app_action(&a, R3_DOWN);
    app_action(&a, R3_ACCEPT);
    app_compose(&a, &s);
    CHECK(a.vdepth == 1 && dump_has(&s, "echo hello from cpio"), "a file from a cpio opens");
    app_action(&a, R3_BACK);

    /* many members: paging with the pick, a long name keeps its end */
    CHECK(start_viewer(&a, fx_path("tar_many"), 0, 0) == 0 && a.view.has_arc && a.view.arc.n == 41, "41 members");
    int rows = VIEW_ROWS;
    for (int i = 0; i < rows; i++) app_action(&a, R3_DOWN);
    CHECK(a.view.sel == rows && viewer_tab(&a.view)->v.page == (a.view.arc_line0 + rows) / rows && viewer_tab(&a.view)->v.page == 1, "the page follows the pick (sel %d page %d)", a.view.sel, viewer_tab(&a.view)->v.page);
    app_action(&a, R3_PAGEDOWN);
    CHECK(a.view.sel == 2 * rows && viewer_tab(&a.view)->v.page == 2, "R1 pages down");
    app_action(&a, R3_END);
    app_compose(&a, &s);
    CHECK(a.view.sel == 40 && dump_has(&s, "...") && dump_has(&s, "long-member-name.txt"), "a long name is cut at its start, so its end shows");
    app_action(&a, R3_HOME);
    CHECK(a.view.sel == 0 && viewer_tab(&a.view)->v.page == 0, "Home goes to the first member");
    app_action(&a, R3_LEFT);
    CHECK(a.view.cur != a.view.arc_tab, "Left still switches tabs");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE && a.vdepth == 0, "B on another tab closes the viewer at the top level");
    app_free(&a);
}

/* The viewer's tabs on real files, through the app. */
static void test_viewer_tabs(const char *root) {
    (void)root;
    App a;
    app_init(&a, g_fxdir, g_fxdir);
    R3Screen s;
    char err[256];

    CHECK(start_viewer(&a, fx_path("png_rgba"), 0, 0) == 0 && a.mode == M_VIEW, "picture opens");
    CHECK(viewer_tab(&a.view)->kind == TAB_PICTURE && a.view.ntabs == 3 && !strcmp(a.view.tab[0].name, "Info"), "a picture opens on its Picture tab");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "[Picture]") && dump_has(&s, "5x3 (enlarged)"), "picture status line");
    uint32_t *px = malloc((size_t)R3_W * R3_H * 4);
    if (px) {
        app_render(&a, &s, px);
        uint32_t mid = px[(size_t)(PIC_Y + PIC_H / 2) * R3_W + R3_W / 2];
        CHECK((mid & 0xFFFFFF) != 0, "the picture is drawn over the display view (%08x)", mid);
    }
    shot(&a, &s, "8-view-picture");
    app_action(&a, R3_LEFT);
    CHECK(a.view.cur == 0, "Left goes to Info");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Dimensions") && dump_has(&s, "5 x 3 pixels") && dump_has(&s, "[Info]"), "Info page");
    shot(&a, &s, "9-view-info");
    app_action(&a, R3_LEFT);
    CHECK(a.view.cur == 2 && viewer_tab(&a.view)->v.hex && viewer_tab(&a.view)->v.n > 0, "Left again wraps to Hex, read when first shown");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE, "B closes");

    CHECK(start_viewer(&a, fx_path("ansi"), 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_ART, "ANSI opens on Art");
    app_compose(&a, &s);
    if (px) {
        app_render(&a, &s, px);
        int cw, chh;
        art_cell(&a.view.art, &cw, &chh);
        uint32_t c = px[(size_t)(PIC_Y + chh / 2) * R3_W + (R3_W - a.view.art.w * cw) / 2 + 1]; /* the left stroke of the H */
        CHECK((c & 0xFFFFFF) != 0, "art drawn (%08x)", c);
    }
    shot(&a, &s, "10-view-art");
    app_action(&a, R3_BACK);

    CHECK(start_viewer(&a, fx_path("targz"), 0, 0) == 0 && !strcmp(viewer_tab(&a.view)->name, "Contents"), "an archive opens on Contents");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "game/main.lua"), "listing shown");
    shot(&a, &s, "11-view-contents");
    app_action(&a, R3_BACK);

    CHECK(start_viewer(&a, fx_path("html"), 0, 0) == 0 && !strcmp(viewer_tab(&a.view)->name, "Text") && a.view.ntabs == 4 && !strcmp(a.view.tab[2].name, "Source"), "HTML: Text, then Source");
    app_action(&a, R3_RIGHT);
    app_compose(&a, &s);
    CHECK(dump_has(&s, "<!DOCTYPE html>"), "Source shows the markup");
    app_action(&a, R3_BACK);

    setenv("R3I6NOS_FFMPEG", "/nonexistent/ffmpeg", 1);   /* the host may have an ffmpeg: this checks the picture without one */
    CHECK(start_viewer(&a, fx_path("jpeg_prog"), 0, 0) == 0 && a.view.cur == 0, "a picture that cannot be drawn opens on Info");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "progressive"), "Info says why");
    app_action(&a, R3_BACK);
    /* with ffmpeg (a stand-in that writes the picture's w*h*4 bytes) the progressive JPEG is drawn, as a baseline one is */
    {
        FFile jf;
        FInfo ji = {0, 0, 0};
        int jw = 0, jh = 0;
        if (ff_open(&jf, fx_path("jpeg_prog"), err, sizeof err) == 0) { ff_info(&jf, ff_identify(&jf), &ji); ff_close(&jf); }
        for (int i = 0; i < ji.n; i++) if (!strcmp(ji.r[i].k, "Dimensions")) sscanf(ji.r[i].v, "%d x %d", &jw, &jh);
        info_free(&ji);
        char ffs[PATH_MAX], script[256];
        path_join(ffs, sizeof ffs, root, "fake-ffmpeg-jpeg");
        snprintf(script, sizeof script, "#!/bin/sh\nexport LC_ALL=C\nhead -c %d /dev/zero | tr '\\000' '\\377'\n", jw * jh * 4);
        write_file(ffs, script, strlen(script));
        chmod(ffs, 0755);
        setenv("R3I6NOS_FFMPEG", ffs, 1);
        CHECK(jw > 0 && jh > 0 && start_viewer(&a, fx_path("jpeg_prog"), 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PICTURE, "a progressive JPEG opens on Picture with ffmpeg (%dx%d)", jw, jh);
        CHECK(a.view.pic_w == jw && a.view.pic_h == jh && a.view.pic.px && a.view.pic.px[0] == 0xFFFFFFFFu, "drawn from ffmpeg's pixels");
        app_action(&a, R3_BACK);
        setenv("R3I6NOS_FFMPEG", "/nonexistent/ffmpeg", 1);
        CHECK(start_viewer(&a, fx_path("jpeg_prog"), 0, 0) == 0 && viewer_tab(&a.view)->kind != TAB_PICTURE, "without ffmpeg it is Info again");
        app_compose(&a, &s);
        CHECK(dump_has(&s, "ffmpeg"), "Info says ffmpeg could not draw it");
        app_action(&a, R3_BACK);
    }
    unsetenv("R3I6NOS_FFMPEG");

    /* an Aseprite sprite: opens on Picture, Left/Right step the frames (and wrap), X/Y change the tab */
    CHECK(start_viewer(&a, fx_path("ase_rgba"), 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PICTURE && a.view.ntabs == 3 && a.view.has_ase && !strcmp(a.view.tab[0].name, "Info"), "an Aseprite sprite opens on Picture (Info, Picture, Hex)");
    {
        int k = a.view.pic.w / 8;
        CHECK(a.view.frame == 0 && a.view.pic_w == 8 && a.view.pic_h == 6 && k >= 1, "frame 1 of 3, 8x6, drawn %d times as big", k);
        #define CELL(cx, cy) a.view.pic.px[(size_t)((cy) * k + k / 2) * a.view.pic.w + (size_t)((cx) * k + k / 2)]
        CHECK(CELL(0, 0) == 0xFF000064u && CELL(2, 1) == 0xFFFF0000u, "frame 1: the background and the red art cel (%08x %08x)", CELL(0, 0), CELL(2, 1));
        app_compose(&a, &s);
        CHECK(dump_has(&s, "frame 1/3") && dump_has(&s, "100 ms") && dump_has(&s, "some layers not drawn") && dump_has(&s, "Left/Right frame"), "the foot says the frame, its time and the keys");
        shot(&a, &s, "12-view-aseprite");
        app_action(&a, R3_RIGHT);
        CHECK(a.view.frame == 1 && viewer_tab(&a.view)->kind == TAB_PICTURE && CELL(0, 0) == 0xFF000064u && CELL(3, 2) != CELL(0, 0), "Right: frame 2 (the tab does not change)");
        app_compose(&a, &s);
        CHECK(dump_has(&s, "frame 2/3") && dump_has(&s, "200 ms"), "frame 2's time");
        app_action(&a, R3_RIGHT);
        CHECK(a.view.frame == 2 && CELL(4, 3) == 0xFFFF0000u, "Right: frame 3 (a linked cel at its own offset)");
        app_action(&a, R3_RIGHT);
        CHECK(a.view.frame == 0, "Right after the last frame wraps to the first");
        app_action(&a, R3_LEFT);
        CHECK(a.view.frame == 2, "Left from the first frame goes to the last");
        #undef CELL
        app_action(&a, R3_Y);
        CHECK(a.view.cur == 0 && a.view.frame == 2, "Y goes to the Info tab, the frame stays");
        app_compose(&a, &s);
        CHECK(dump_has(&s, "Tint") && dump_has(&s, "walk") && dump_has(&s, "Page 1/2"), "Info lists the layers and tags");
        shot(&a, &s, "13-view-aseprite-info");
        app_action(&a, R3_DOWN);
        app_compose(&a, &s);
        CHECK(dump_has(&s, "Not drawn") && dump_has(&s, "tilemap layer") && dump_has(&s, "Page 2/2"), "page 2 of Info says what is not drawn");
        app_action(&a, R3_BACK);
    }
    CHECK(start_viewer(&a, fx_path("ase_gray"), 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PICTURE, "a one-frame sprite opens on Picture");
    app_action(&a, R3_RIGHT);
    CHECK(a.view.cur == 2 && a.view.frame == 0, "with one frame, Right changes the tab");
    app_compose(&a, &s);
    app_action(&a, R3_BACK);
    {
        /* too many pixels or a damaged cel: the sprite opens on Info and says why */
        const Fixture *fx = fx_find("ase_gray");
        char big[PATH_MAX];
        unsigned char cut[230];
        memcpy(cut, fx->data, fx->len < sizeof cut ? fx->len : sizeof cut);
        cut[8] = 0xFF; cut[9] = 0xFF; cut[10] = 0xFF; cut[11] = 0xFF;      /* a 65535 x 65535 canvas */
        path_join(big, sizeof big, g_fxdir, "huge.ase");
        write_file(big, (const char *)cut, fx->len);
        CHECK(start_viewer(&a, big, 0, 0) == 0 && viewer_tab(&a.view)->kind != TAB_PICTURE, "a canvas too big to draw opens on Info");
        app_compose(&a, &s);
        CHECK(dump_has(&s, "too big"), "Info says it is too big");
        app_action(&a, R3_BACK);
    }

    CHECK(viewer_open(&a.view, "/nonexistent/file", err, sizeof err) != 0 && strstr(err, "file"), "a missing file is an error");
    free(px);
    app_free(&a);
}

/* ---- Play: what Rec demo makes, a WAV, and video through a stand-in ffmpeg ------------------------------------------------------- */

static void put_le(unsigned char *p, unsigned long v, int n) { for (int i = 0; i < n; i++) p[i] = (unsigned char)(v >> (8 * i)); }

/* A mono 16-bit 8000 Hz WAV of `seconds` of silence. */
static void write_wav(const char *path, int seconds) {
    unsigned long data = 8000ul * 2 * (unsigned long)seconds;
    unsigned char h[44] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\0\0\0\0\0\0\0\0\2\0\x10\0data";
    put_le(h + 4, 36 + data, 4);
    put_le(h + 24, 8000, 4);
    put_le(h + 28, 16000, 4);
    put_le(h + 40, data, 4);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(h, 1, 44, f);
    for (unsigned long i = 0; i < data; i++) fputc(0, f);
    fclose(f);
}

/* Rec demo's kept frames: three screens that stay 30, 15 and 45 frames (3.0 s). */
static void write_r3f(const char *path) {
    static const struct { uint32_t run; const char *text; } rec[3] = {{30, "ONE"}, {15, "TWO"}, {45, "THREE"}};
    FILE *f = fopen(path, "wb");
    if (!f) return;
    for (int i = 0; i < 3; i++) {
        R3Screen s;
        r3_clear(&s);
        r3_text(&s, 2, 2, rec[i].text, R3_WHITE, R3_BLUE);
        fwrite(&rec[i].run, sizeof rec[i].run, 1, f);
        fwrite(&s, sizeof s, 1, f);
    }
    fclose(f);
}

static FType fx_type_of(const char *path) {
    FFile f;
    char err[256];
    FType t = {"", "", -1};
    if (ff_open(&f, path, err, sizeof err) != 0) return t;
    t = ff_identify(&f);
    ff_close(&f);
    return t;
}

static void test_play(const char *root) {
    char p[PATH_MAX], wav[PATH_MAX], err[256];
    App a;
    app_init(&a, root, root);
    setenv("R3I6NOS_FM_NOAUDIO", "1", 1);   /* silent, on the test's own clock */
    path_join(p, sizeof p, root, "demo-20261111-143005-frames.r3f");
    path_join(wav, sizeof wav, root, "demo-20261111-143005.wav");
    write_r3f(p);
    write_wav(wav, 3);

    CHECK(fx_type_of(p).kind == K_R3F, "a kept frames file is recognised");
    {
        FFile f;
        FInfo in = {0, 0, 0};
        int ok = ff_open(&f, p, err, sizeof err) == 0;
        if (ok) { ff_info(&f, ff_identify(&f), &in); ff_close(&f); }
        int screens = 0, dur = 0;
        for (int i = 0; i < in.n; i++) {
            if (!strcmp(in.r[i].k, "Screens") && strstr(in.r[i].v, "3 different, 90 frames")) screens = 1;
            if (!strcmp(in.r[i].k, "Duration") && strstr(in.r[i].v, "3.0 s")) dur = 1;
        }
        CHECK(ok && screens && dur, "frames Info: screens and duration");
        info_free(&in);
    }
    CHECK(start_viewer(&a, p, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "a Rec demo's frames open on Play");
    Player *pl = &a.view.pl;
    CHECK(pl->mode == PL_R3F && pl->has_video && pl->has_audio && pl->playing && !pl->ended, "frames play, with the .wav beside them");
    CHECK(pl->total > 2.99 && pl->total < 3.01, "length 3 s (%.2f)", pl->total);
    CHECK(app_playing(&a), "the loop wakes while it plays");
    double t0 = pl->last_ms;
    CHECK(pl->px && pl->px[(size_t)(2 * R3_CELL_H + 4) * PL_W + 20 + (PL_W - PL_W * PL_H / R3_H) / 2] != 0, "the first screen is drawn");
    pl_pump(pl, t0 + 100);
    CHECK(pl->frame_end == 30 && pl->rec_left == 2, "0.1 s: still the first screen");
    CHECK(pl_pump(pl, t0 + 1100) && pl->frame_end == 45 && pl->rec_left == 1, "1.1 s: the second screen");
    pl_pump(pl, t0 + 1600);
    CHECK(pl->frame_end == 90 && pl->rec_left == 0 && !pl->ended, "1.6 s: the third");
    app_action(&a, R3_ACCEPT);
    CHECK(!pl->playing && a.mode == M_VIEW, "A pauses");
    double held = pl->now;
    pl_pump(pl, t0 + 2600);
    CHECK(pl->now == held, "a paused recording does not move");
    app_action(&a, R3_ACCEPT);
    CHECK(pl->playing, "A plays on");
    pl_pump(pl, t0 + 2700);
    pl_pump(pl, t0 + 4800);
    CHECK(pl->ended && pl->now > 2.99, "it ends at 3 s");
    app_action(&a, R3_ACCEPT);
    CHECK(a.mode == M_VIEW && pl->playing && !pl->ended && pl->now == 0 && pl->rec_left == 2, "A after the end plays again from the start");
    app_action(&a, R3_RIGHT);
    CHECK(!pl->playing && viewer_tab(&a.view)->kind != TAB_PLAY, "leaving the Play tab pauses");
    app_action(&a, R3_BACK);
    CHECK(a.mode == M_BROWSE, "B closes");

    /* a damaged frames file does not play, and Info says so */
    char bad[PATH_MAX];
    path_join(bad, sizeof bad, root, "demo-20261111-150000-frames.r3f");
    write_file(bad, "xyz", 3);
    CHECK(start_viewer(&a, bad, 0, 0) == 0 && viewer_tab(&a.view)->kind != TAB_PLAY, "a damaged frames file opens on Info");
    app_action(&a, R3_BACK);

    /* a WAV, by itself */
    char plain[PATH_MAX];
    path_join(plain, sizeof plain, root, "plain.wav");
    write_wav(plain, 2);
    CHECK(start_viewer(&a, plain, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "a WAV opens on Play");
    pl = &a.view.pl;
    CHECK(pl->mode == PL_WAV && !pl->has_video && pl->total > 1.99 && pl->total < 2.01, "WAV: sound only, 2 s");
    t0 = pl->last_ms;
    pl_pump(pl, t0 + 1000);
    CHECK(!pl->ended && pl->now > 0.9, "WAV: one second in");
    pl_pump(pl, t0 + 2500);
    CHECK(pl->ended, "WAV: ends");
    R3Screen s;
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Finished"), "a sound-only Play tab says it finished");
    app_action(&a, R3_BACK);

    /* the sound device itself (SDL's dummy driver in CI drains in real time; with no driver the note says so and it plays silently) */
    unsetenv("R3I6NOS_FM_NOAUDIO");
    CHECK(start_viewer(&a, plain, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "a WAV opens with the sound device");
    pl = &a.view.pl;
    t0 = pl->last_ms;
    for (int i = 0; i < 10; i++) { usleep(50000); pl_pump(pl, t0 + 50.0 * (i + 1)); }
    CHECK(pl->dev ? (pl->fed > 0 && pl->primed && pl->now > 0) : pl->note[0] != 0, "sound: queued and heard, or a note says why not (fed %llu, now %.2f, %s)", pl->fed, pl->now, pl->note);
    app_action(&a, R3_BACK);
    setenv("R3I6NOS_FM_NOAUDIO", "1", 1);

    /* a video, with a stand-in ffmpeg that writes ten white frames and a second of sound */
    char mp4[PATH_MAX], ff[PATH_MAX];
    path_join(mp4, sizeof mp4, root, "demo-20261111-143005.mp4");
    write_file(mp4, "\0\0\0\x18" "ftypisom\0\0\0\0isommp41", 24);
    path_join(ff, sizeof ff, root, "fake-ffmpeg");
    FILE *fx = fopen(ff, "w");
    if (fx) {
        fputs("#!/bin/sh\n"
              "export LC_ALL=C\n"
              "case \"$*\" in\n"
              " *-hide_banner*) if [ -n \"$FAKE_VIDEO_SIZE\" ]; then echo \"  Stream #0:0(und): Video: h264 (avc1 / 0x31637661), yuv420p, $FAKE_VIDEO_SIZE [SAR 1:1 DAR 4:3], 30 fps\" >&2; [ -n \"$FAKE_NO_AUDIO\" ] || echo \"  Stream #0:1(und): Audio: aac, 44100 Hz, stereo\" >&2; fi; exit 1 ;;\n"
              " *yuv420p*) [ -n \"$FAKE_LOG\" ] && echo run >> \"$FAKE_LOG\"\n"
              "   case \"$*\" in *pipe:3*) head -c 176400 /dev/zero >&3 ;; esac\n"
              "   fb=${FAKE_FB:-$((64*48*3/2))}\n"
              "   head -c $((fb*${FAKE_FRAMES:-10})) /dev/zero | tr '\\000' '\\377'\n"
              "   if [ -n \"$FAKE_STALL\" ]; then sleep $FAKE_STALL; head -c $((fb*${FAKE_FRAMES2:-10})) /dev/zero | tr '\\000' '\\377'; fi ;;\n"
              " *-an*) head -c $((640*400*4*10)) /dev/zero | tr '\\000' '\\377' ;;\n"
              " *) head -c 176400 /dev/zero ;;\n"
              "esac\n", fx);
        fclose(fx);
        chmod(ff, 0755);
    }
    setenv("R3I6NOS_FFMPEG", "/nonexistent/ffmpeg", 1);
    CHECK(start_viewer(&a, mp4, 0, 0) == 0 && viewer_tab(&a.view)->kind != TAB_PLAY, "no ffmpeg: a video opens on Info");
    CHECK(strstr(a.view.tab[0].name, "Info") != NULL, "Info is the first tab");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "needs ffmpeg"), "Info says playing needs ffmpeg");
    app_action(&a, R3_BACK);
    setenv("R3I6NOS_FFMPEG", ff, 1);
    CHECK(start_viewer(&a, mp4, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "with ffmpeg a video opens on Play");
    pl = &a.view.pl;
    CHECK(pl->mode == PL_VIDEO && pl->has_video, "video through ffmpeg");
    t0 = pl->last_ms;
    for (int i = 0; i < 200 && pl->vidx < 3; i++) { usleep(20000); pl_pump(pl, t0 + 400 + 50.0 * i); }
    CHECK(pl->vidx >= 3, "frames arrive from the pipe (%ld)", pl->vidx);
    CHECK(pl->px[0] == 0xFFFFFFFFu && pl->px[PL_FRAME_BYTES / 4 - 1] == 0xFFFFFFFFu, "and are drawn (%08x)", pl->px[0]);
    for (int i = 0; i < 200 && !pl->ended; i++) { usleep(20000); pl_pump(pl, t0 + 400 + 50.0 * (200 + i)); }
    CHECK(pl->ended, "the video ends when ffmpeg's output does");
    app_action(&a, R3_BACK);
    CHECK(a.view.pl.vpid == 0 && a.view.pl.vfd <= 0, "closing leaves no ffmpeg running");
    /* the same video where ffmpeg reports a size: the YUV path (even size, planes kept for the GPU), not the BGRA one */
    char flog[PATH_MAX];
    path_join(flog, sizeof flog, root, "fake-ffmpeg.log");
    setenv("FAKE_LOG", flog, 1);
    setenv("FAKE_VIDEO_SIZE", "65x48", 1);
    CHECK(start_viewer(&a, mp4, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "a video with a known size opens on Play");
    pl = &a.view.pl;
    CHECK(pl->vpid > 0 && pl->apid == 0 && pl->afd >= 0 && pl->has_audio, "picture and sound come from one ffmpeg (one pid, two pipes)");
    CHECK(pl->yuv && pl->vw == 64 && pl->vh == 48 && pl->yframe == 64 * 48 * 3 / 2, "YUV path: an odd width is made even (%dx%d)", pl->vw, pl->vh);
    t0 = pl->last_ms;
    for (int i = 0; i < 200 && pl->vidx < 3; i++) { usleep(20000); pl_pump(pl, t0 + 400 + 50.0 * i); }
    CHECK(pl->vidx >= 3 && pl->yseq != 0 && pl->ybuf[0] == 0xFF && pl->ybuf[pl->yframe - 1] == 0xFF, "YUV frames arrive and are kept (%d)", pl->ybuf ? pl->ybuf[0] : -1);
    app_compose(&a, &s);
    CHECK(dump_has(&s, "Commander"), "the screen still composes with a YUV video playing");
    for (int i = 0; i < 200 && !pl->ended; i++) { usleep(20000); pl_pump(pl, t0 + 400 + 50.0 * (200 + i)); }
    CHECK(pl->ended, "the YUV video ends when ffmpeg's output does");
    app_action(&a, R3_BACK);
    CHECK(a.view.pl.ybuf == NULL && a.view.pl.vfd <= 0 && a.view.pl.afd <= 0, "closing frees the YUV frame and leaves no ffmpeg running");
    {   FILE *lf = fopen(flog, "r");
        int runs = 0, ch;
        while (lf && (ch = fgetc(lf)) != EOF) if (ch == '\n') runs++;
        if (lf) fclose(lf);
        CHECK(runs == 1, "ffmpeg ran once for the picture and the sound (%d)", runs);
    }
    /* a video with no sound stream: the picture alone from one process, the clock is the wall clock */
    setenv("FAKE_NO_AUDIO", "1", 1);
    CHECK(start_viewer(&a, mp4, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "a silent video opens on Play");
    pl = &a.view.pl;
    CHECK(pl->yuv && !pl->has_audio && pl->afd < 0, "a silent video has no sound pipe");
    t0 = pl->last_ms;
    for (int i = 0; i < 300 && !pl->ended; i++) { usleep(20000); pl_pump(pl, t0 + 400 + 50.0 * i); }
    CHECK(pl->ended && pl->vidx == 10, "and plays all ten frames (%ld)", pl->vidx);
    app_action(&a, R3_BACK);
    unsetenv("FAKE_NO_AUDIO");
    {   int w = 0, h = 0;
        CHECK(pl_parse_size("Stream #0:0: Video: h264 (avc1 / 0x31637661), yuv420p(tv), 1920x1080 [SAR 1:1 DAR 16:9], 30 fps", &w, &h) == 0 && w == 1920 && h == 1080, "the size is read past a hex tag");
        char vf[96]; int yw, yh;
        pl_yuv_size(1920, 1080, &yw, &yh, vf, sizeof vf);
        CHECK(yw == 852 && yh == 480 && strstr(vf, "scale=852:480") != NULL, "a big picture is scaled to fit inside 854 x 480, to even sizes (%dx%d %s)", yw, yh, vf);
        pl_yuv_size(640, 480, &yw, &yh, vf, sizeof vf);
        CHECK(yw == 640 && yh == 480 && strcmp(vf, "fps=30") == 0, "a picture that fits is left alone");
        CHECK(pl_parse_size("Audio: aac, 44100 Hz", &w, &h) != 0, "no video, no size");
    }

    /* a start-up buffer: with R3I6NOS_FM_PREBUF the clock stands and no picture is taken until the ring holds that many frames; it also goes when the video ends first
     * or ffmpeg is too slow (5 s on the caller's clock) */
    setenv("FAKE_VIDEO_SIZE", "64x48", 1);
    setenv("FAKE_NO_AUDIO", "1", 1);
    setenv("R3I6NOS_FM_AHEAD", "8", 1);
    setenv("R3I6NOS_FM_PREBUF", "6", 1);
    CHECK(start_viewer(&a, mp4, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "a video opens with a start-up buffer");
    pl = &a.view.pl;
    CHECK(pl->hold && pl->prebuf == 6 && pl->rn == 8, "it starts holding for 6 frames (ring %d)", pl->rn);
    t0 = pl->last_ms;
    {   int held_clean = 1, released = 0;
        for (int i = 0; i < 300 && !released; i++) {
            usleep(10000);
            int was = pl->hold;
            pl_pump(pl, t0 + 40.0 * (i + 1));
            if (was && pl->hold && (pl->vidx != 0 || pl->now != 0)) held_clean = 0;
            if (!pl->hold) released = 1;
        }
        CHECK(released && held_clean, "no picture and no clock while it holds, then it goes");
        CHECK(pl->vidx >= 1 && pl->first_ms >= 0, "the first picture follows the release (%.0f ms)", pl->first_ms);
    }
    app_action(&a, R3_BACK);
    setenv("FAKE_FRAMES", "3", 1);
    CHECK(start_viewer(&a, mp4, 0, 0) == 0, "a video shorter than the buffer opens");
    pl = &a.view.pl;
    t0 = pl->last_ms;
    for (int i = 0; i < 300 && pl->hold; i++) { usleep(10000); pl_pump(pl, t0 + 40.0 * (i + 1)); }
    CHECK(!pl->hold && pl->v_eof && pl->rcount <= 3, "the hold ends when the video does (%d frames)", pl->rcount);
    app_action(&a, R3_BACK);
    setenv("FAKE_FRAMES", "2", 1);
    setenv("FAKE_FRAMES2", "0", 1);
    setenv("FAKE_STALL", "8", 1);
    CHECK(start_viewer(&a, mp4, 0, 0) == 0, "a slow ffmpeg opens");
    pl = &a.view.pl;
    t0 = pl->last_ms;
    for (int i = 0; i < 40; i++) { usleep(10000); pl_pump(pl, t0 + 100.0 * (i + 1)); }
    CHECK(pl->hold && pl->rcount == 2, "it is still holding at 4 s of the caller's clock (%d frames)", pl->rcount);
    pl_pump(pl, t0 + 6000.0);
    CHECK(!pl->hold, "and goes after 5 s with fewer frames than asked");
    app_action(&a, R3_BACK);
    unsetenv("FAKE_STALL"); unsetenv("FAKE_FRAMES"); unsetenv("FAKE_FRAMES2");
    unsetenv("R3I6NOS_FM_PREBUF");

    /* does a deeper read-ahead absorb a stall in the decoder? 45 frames of 320 x 240, a 0.8 s stall, 20 more, played on the real clock: with 8 frames of read-ahead
     * (the ring and the pipe hold about 0.6 s) the picture falls behind when it stalls, with 45 (1.8 s) it does not */
    setenv("FAKE_VIDEO_SIZE", "320x240", 1);
    setenv("FAKE_FB", "115200", 1);
    setenv("FAKE_FRAMES", "45", 1);
    setenv("FAKE_FRAMES2", "20", 1);
    setenv("FAKE_STALL", "0.8", 1);
    unsigned late_at[2] = {0, 0};
    double worst_at[2] = {0, 0};
    for (int v = 0; v < 2; v++) {
        setenv("R3I6NOS_FM_AHEAD", v ? "45" : "8", 1);
        CHECK(start_viewer(&a, mp4, 0, 0) == 0, "the stalling decoder opens (read-ahead %s)", v ? "45" : "8");
        pl = &a.view.pl;
        double ts = (double)SDL_GetTicks();
        pl->last_ms = ts;
        while (!pl->ended && (double)SDL_GetTicks() - ts < 8000.0) { pl_pump(pl, (double)SDL_GetTicks()); usleep(4000); }
        late_at[v] = pl->late;
        worst_at[v] = pl->max_late_ms;
        CHECK(pl->ended && pl->vidx == 65, "all 65 frames play (%ld)", pl->vidx);
        app_action(&a, R3_BACK);
    }
    fprintf(stderr, "selftest buffer: read-ahead 8: %u late, worst %.0f ms; read-ahead 45: %u late, worst %.0f ms\n", late_at[0], worst_at[0], late_at[1], worst_at[1]);
    CHECK(late_at[0] >= 2 && worst_at[0] > 100.0, "with 8 frames of read-ahead the stall shows (%u late, worst %.0f ms)", late_at[0], worst_at[0]);
    CHECK(late_at[1] < late_at[0] && worst_at[1] < worst_at[0], "with 45 it is absorbed or smaller (%u late, worst %.0f ms)", late_at[1], worst_at[1]);
    unsetenv("FAKE_STALL"); unsetenv("FAKE_FRAMES"); unsetenv("FAKE_FRAMES2"); unsetenv("FAKE_FB");
    unsetenv("R3I6NOS_FM_AHEAD"); unsetenv("FAKE_NO_AUDIO");
    unsetenv("FAKE_VIDEO_SIZE");
    unsetenv("FAKE_LOG");

    /* MIDI through nttplay, with a stand-in: probe says one second, decode writes a second of sound; a file whose name has "bad" in it is refused */
    {
        char mid[PATH_MAX], badmid[PATH_MAX], nt[PATH_MAX];
        static const char hdr[] = "MThd\0\0\0\6\0\0\0\1\1\340MTrk\0\0\0\4\0\377\57\0";
        path_join(mid, sizeof mid, root, "tune.mid");
        path_join(badmid, sizeof badmid, root, "bad.mid");
        path_join(nt, sizeof nt, root, "fake-nttplay");
        write_file(mid, hdr, sizeof hdr - 1);
        write_file(badmid, hdr, sizeof hdr - 1);
        FILE *fn = fopen(nt, "w");
        if (fn) {
            fputs("#!/bin/sh\ncase \"$1\" in\n probe) case \"$2\" in *bad*) echo \"nttplay: $2: not a MIDI file\" >&2; exit 1 ;; esac; echo kind=midi; echo title=tune; echo artist=A.Person; echo copyright=Nobody; echo channels=3; echo duration=1.000; echo loop=from; echo loop_start=0.500 ;;\n decode) head -c 176400 /dev/zero ;;\nesac\n", fn);
            fclose(fn);
            chmod(nt, 0755);
        }
        setenv("R3I6NOS_NTTPLAY", "/nonexistent/nttplay", 1);
        CHECK(start_viewer(&a, mid, 1, 0) == 0 && viewer_tab(&a.view)->kind != TAB_PLAY, "no nttplay: MIDI does not open on Play");
        app_compose(&a, &s);
        CHECK(dump_has(&s, "needs nttplay"), "Info says playing needs nttplay");
        app_action(&a, R3_BACK);
        setenv("R3I6NOS_NTTPLAY", nt, 1);
        CHECK(start_viewer(&a, mid, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY, "with nttplay a MIDI file opens on Play");
        pl = &a.view.pl;
        CHECK(pl->mode == PL_NTT && pl->has_audio && !pl->has_video, "MIDI is sound only, through nttplay");
        CHECK(pl->total > 0.99 && pl->total < 1.01, "its length comes from probe (%.3f)", pl->total);
        t0 = pl->last_ms;
        for (int i = 0; i < 300 && !pl->ended; i++) { usleep(20000); pl_pump(pl, t0 + 50.0 * i); }
        CHECK(pl->ended, "it ends when nttplay's output does");
        CHECK(pl->fed > 0 || !pl->dev, "its sound reached the device queue (or there is no device)");
        app_action(&a, R3_BACK);
        CHECK(a.view.pl.apid == 0 && a.view.pl.afd <= 0, "closing leaves no nttplay running");
        CHECK(start_viewer(&a, mid, 1, 0) == 0, "the MIDI file opens on Info");
        app_compose(&a, &s);
        CHECK(dump_has(&s, "A.Person") && dump_has(&s, "Nobody") && dump_has(&s, "from 0.5 s"), "Info shows probe's artist, copyright and loop");
        CHECK(!dump_has(&s, "Title"), "the file's own name is not shown as a title");
        app_action(&a, R3_BACK);
        /* Monkey's Audio: by its bytes, played through nttplay; "MAC " as words is text */
        char ape[PATH_MAX], mac[PATH_MAX];
        path_join(ape, sizeof ape, root, "tune.ape");
        path_join(mac, sizeof mac, root, "mac.txt");
        write_file(ape, "MAC \x96\x0f\0\0\0\0\0\0\0\0\0\0", 16);
        write_file(mac, "MAC address list\n", 17);
        CHECK(fx_type_of(ape).kind == K_APE, "a Monkey's Audio file is known (%s)", fx_type_of(ape).label);
        CHECK(fx_type_of(mac).kind == K_TEXT, "text starting with MAC is text (%s)", fx_type_of(mac).label);
        CHECK(start_viewer(&a, ape, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PLAY && a.view.pl.mode == PL_NTT, "it plays through nttplay");
        app_action(&a, R3_BACK);
        CHECK(start_viewer(&a, badmid, 1, 0) == 0 && viewer_tab(&a.view)->kind != TAB_PLAY, "a file nttplay cannot read does not open on Play");
        app_compose(&a, &s);
        CHECK(dump_has(&s, "not a MIDI file") && !dump_has(&s, "nttplay:"), "Info gives nttplay's own reason, without its prefix");
        app_action(&a, R3_BACK);
    }
    /* a Photoshop file (only its header matters here: 4 x 2 pixels), drawn by a stand-in ffmpeg that writes 4 x 2 x 4 white bytes */
    char psd[PATH_MAX], ffs[PATH_MAX];
    path_join(psd, sizeof psd, root, "pic.psd");
    path_join(ffs, sizeof ffs, root, "fake-ffmpeg-still");
    {
        static const unsigned char hdr[] = "8BPS\0\1\0\0\0\0\0\0\0\3\0\0\0\2\0\0\0\4\0\10\0\3\0\0\0\0\0\0\0\0\0\0\0\0\0\0";
        write_file(psd, (const char *)hdr, sizeof hdr - 1);
        FILE *fs = fopen(ffs, "w");
        if (fs) { fputs("#!/bin/sh\nexport LC_ALL=C\nhead -c 32 /dev/zero | tr '\\000' '\\377'\n", fs); fclose(fs); chmod(ffs, 0755); }
    }
    setenv("R3I6NOS_FFMPEG", "/nonexistent/ffmpeg", 1);
    CHECK(start_viewer(&a, psd, 0, 0) == 0 && viewer_tab(&a.view)->kind != TAB_PICTURE, "no ffmpeg: a Photoshop file opens on Info");
    app_compose(&a, &s);
    CHECK(dump_has(&s, "needs ffmpeg"), "Info says the picture needs ffmpeg");
    app_action(&a, R3_BACK);
    setenv("R3I6NOS_FFMPEG", ffs, 1);
    CHECK(start_viewer(&a, psd, 0, 0) == 0 && viewer_tab(&a.view)->kind == TAB_PICTURE, "with ffmpeg a Photoshop file opens on Picture");
    CHECK(a.view.pic_w == 4 && a.view.pic_h == 2 && a.view.pic.px && a.view.pic.px[0] == 0xFFFFFFFFu, "drawn from ffmpeg's pixels (%dx%d %08x)", a.view.pic_w, a.view.pic_h, a.view.pic.px ? a.view.pic.px[0] : 0);
    app_action(&a, R3_BACK);
    /* UTF-16 text with a byte-order mark (FF FE) is text, not an MPEG audio frame (found by the test corpus) */
    {
        char u16[PATH_MAX];
        path_join(u16, sizeof u16, root, "utf16.txt");
        write_file(u16, "\xff\xfeU\0T\0F\0-\0" "1\0" "6\0 \0t\0e\0x\0t\0\n\0", 24);
        CHECK(fx_type_of(u16).kind == K_TEXT, "a UTF-16 text file with a BOM is text, not MPEG audio (%s)", fx_type_of(u16).label);
    }
    unsetenv("R3I6NOS_FFMPEG");
    unsetenv("R3I6NOS_FM_NOAUDIO");
    app_free(&a);
}

/* The start-up screen (rule 12): name, tagline, the build line "v<version> <commit> <date>" and the load's step; drawn at once at start. */
static void splash_screen(R3Screen *s, const char *what, int percent) {
    r3_splash(s, "Commander", VERSION, BUILD_LINE, "Two-panel file manager", what, percent);
}

static int splash_has(const R3Screen *s, const char *text) {
    char row[R3_COLS + 1];
    for (int y = 0; y < R3_ROWS; y++) {
        for (int x = 0; x < R3_COLS; x++) { int c = s->ch[y * R3_COLS + x]; row[x] = c >= 32 && c < 127 ? (char)c : ' '; }
        row[R3_COLS] = 0;
        if (strstr(row, text)) return 1;
    }
    return 0;
}

static int selftest_logic(void) {
    {
        R3Screen sp;
        splash_screen(&sp, "Looking for your data", 50);
        CHECK(splash_has(&sp, "v" VERSION " " R3_BUILD_COMMIT " "), "the splash says the version, the commit and the date");
        CHECK(splash_has(&sp, "Looking for your data") && splash_has(&sp, "Two-panel file manager"), "the splash says what is loading");
    }
    char templ[PATH_MAX];
    const char *tmp = getenv("TMPDIR");
    snprintf(templ, sizeof templ, "%s/r3i6nos-commander.XXXXXX", tmp && *tmp ? tmp : "/tmp");
    char *root = mkdtemp(templ);
    if (!root) { perror("commander: mkdtemp"); return 1; }
    char *real = realpath(root, NULL); /* macOS: /var is a link to /private/var, and the app shows real paths */
    test_theme();
    test_files(real ? real : root);
    test_ui(real ? real : root);
    test_colour(real ? real : root);
    test_formats(real ? real : root);
    test_viewer_tabs(real ? real : root);
    test_archive_members(real ? real : root);
    test_play(real ? real : root);
    rm_rf(root);
    if (real) { rm_rf(real); free(real); }
    return g_fail;
}

/* ---- main ----------------------------------------------------------------------------------------------------------------------- */

static int g_theme_arg = -1; /* --theme NAME: the theme this run uses, whatever settings.conf says */

static int save_screenshot(const char *path, const char *left, const char *right, const char *file, int tab, int page) {
    App a;
    app_init(&a, left, right);
    if (g_theme_arg >= 0) { a.theme = g_theme_arg; r3_theme_apply(a.theme); }
    if (file && start_viewer(&a, file, tab, page) != 0) { app_free(&a); return 1; }
    R3Screen s;
    app_compose(&a, &s);
    uint32_t *px = malloc((size_t)R3_W * R3_H * 4);
    if (!px) return 1;
    app_render(&a, &s, px);
    SDL_Surface *surf = SDL_CreateRGBSurfaceFrom(px, R3_W, R3_H, 32, R3_W * 4, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
    int rc = surf ? SDL_SaveBMP(surf, path) : 1;
    if (surf) SDL_FreeSurface(surf);
    free(px);
    app_free(&a);
    return rc;
}

/* --info FILE: what the viewer's Info page says, as text (and --content: its Content page). For trying the formats on a laptop. */
static int print_info(const char *file, int content) {
    char err[256];
    FFile f;
    if (ff_open(&f, file, err, sizeof err) != 0) { fprintf(stderr, "commander: %s: %s\n", file, err); return 1; }
    FType ty = ff_identify(&f);
    if (!content) {
        FInfo in = {0, 0, 0};
        ff_info(&f, ty, &in);
        for (int i = 0; i < in.n; i++) printf("%-15s %s\n", in.r[i].k, in.r[i].v);
        info_free(&in);
    } else {
        FText t = {0, 0, 0, 0, 0};
        uint8_t *raw = NULL;
        size_t rawn = 0;
        char name[32];
        int fc = ff_content(&f, ty, &t, &raw, &rawn, name, sizeof name);
        printf("== %s\n", fc == FC_NONE ? "(no content page)" : name);
        if (fc == FC_LINES && t.s) fwrite(t.s, 1, t.n, stdout);
        if (fc == FC_BYTES) fwrite(raw, 1, rawn, stdout);
        free(raw);
        text_free(&t);
    }
    ff_close(&f);
    return 0;
}

static void open_pads(void) {
    for (int i = 0; i < SDL_NumJoysticks(); i++) SDL_JoystickOpen(i);
}

/* SDL_WaitEventTimeout polls every millisecond under KMSDRM, which has no native wait (Neumetik's and TinyNTT's first power reports on the unit:
 * about 920 wake-ups a second idle, goal 25). So this waits itself: poll, then nap `step` ms between looks until `ms` have passed. */
static int wait_event(SDL_Event *e, int ms, int step) {
    Uint32 end = SDL_GetTicks() + (Uint32)ms;
    for (;;) {
        if (SDL_PollEvent(e)) return 1;
        int left = (int)(end - SDL_GetTicks());
        if (left <= 0) return 0;
        SDL_Delay((Uint32)(left < step ? left : step));
    }
}

/* ---- the device report: `commander --report` (docs/DEVICE-REPORTS.md; the power section is CLAUDE.md rule 14, docs/POWER.md) ---------- */

typedef struct { App *app; SDL_Renderer *r; R3Video *video; R3Toast *toast; R3Screen screen; } ReportCtx;

/* One pass of the idle loop as main runs it, minus input (a report in progress takes none): wait for an event, a quarter of a second
 * when nothing is changing, and draw. */
static void report_idle_turn(void *arg) {
    ReportCtx *c = arg;
    SDL_Event e;
    int busy = c->video->settle > 0 || r3_toast_active(c->toast);
    if (wait_event(&e, busy ? 16 : 250, busy ? 16 : 100)) {
        while (SDL_PollEvent(&e)) { /* dropped */ }
    }
    app_tick(c->app, 25);
    r3_toast_poll(c->toast, SDL_GetTicks());
    app_compose(c->app, &c->screen);
    r3_toast_draw(c->toast, &c->screen);
    r3_reportbar_overlay(&c->screen);           /* only while a report runs (rule 18) */
    app_video_draw(c->video, c->r, &c->screen, c->app, 0);
}

/* Every regular file under dir (up to four levels, up to `cap`, none over 8 MB: the report times the identifying, not the card). */
static int corpus_walk(const char *dir, int depth, char **out, int n, int cap) {
    DIR *d = opendir(dir);
    if (!d) return n;
    struct dirent *e;
    while ((e = readdir(d)) && n < cap) {
        if (e->d_name[0] == '.') continue;
        char path[PATH_MAX];
        struct stat st;
        if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path || lstat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode) && depth < 4) n = corpus_walk(path, depth + 1, out, n, cap);
        else if (S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= 8 * 1024 * 1024) out[n++] = strdup(path);
    }
    closedir(d);
    return n;
}


/* ---- the report's playback section: the SDL half (the sound device, the screen, the whole Player); the ffmpeg half is playback_report.h --------------------- */

static void pb_report_audio_device(R3Report *rep) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { r3_report_line(rep, R3_SKIP, "sound device", "SDL audio would not start: %s", SDL_GetError()); return; }
    const char *drv = SDL_GetCurrentAudioDriver();
    SDL_AudioSpec want, got;
    SDL_zero(want);
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 2048;
    double t0 = r3_report_ms();
    SDL_AudioDeviceID d = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);   /* as the player opens it: SDL converts */
    double open_ms = r3_report_ms() - t0;
    if (!d) { r3_report_line(rep, R3_FAIL, "sound device", "driver %s: the player's own open (44100 Hz, 16-bit stereo, 2048 samples) failed: %s", drv ? drv : "?", SDL_GetError()); return; }
    SDL_CloseAudioDevice(d);
    SDL_AudioSpec nat;
    d = SDL_OpenAudioDevice(NULL, 0, &want, &nat, SDL_AUDIO_ALLOW_ANY_CHANGE);   /* what the device itself takes */
    if (!d) nat = got; else SDL_CloseAudioDevice(d);
    double lat = nat.freq > 0 ? 1000.0 * nat.samples / nat.freq : 0;
    r3_report_line(rep, R3_PASS, "sound device", "driver %s opened in %.0f ms; the device itself takes %d Hz, %d channels, %d samples a buffer (%.0f ms of latency), format 0x%04x%s",
                   drv ? drv : "?", open_ms, nat.freq, nat.channels, nat.samples, lat, nat.format,
                   nat.freq != 44100 ? "; it is not 44100 Hz, so SDL resamples every sound the player queues (a cost, and a place to gain by asking for the device's own rate)" : "");
}

static void pb_report_screen(R3Report *rep, ReportCtx *c) {
    SDL_RendererInfo ri;
    if (SDL_GetRendererInfo(c->r, &ri) != 0) { r3_report_line(rep, R3_SKIP, "renderer", "SDL gave no renderer info: %s", SDL_GetError()); return; }
    int accel = (ri.flags & SDL_RENDERER_ACCELERATED) != 0;
    r3_report_line(rep, R3_INFO, "renderer", "%s via the %s video driver: %s%s, max texture %dx%d%s", ri.name, SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?",
                   accel ? "accelerated (the GPU)" : "software (the CPU)", (ri.flags & SDL_RENDERER_PRESENTVSYNC) ? ", vsync on" : ", no vsync", ri.max_texture_width, ri.max_texture_height,
                   accel ? "" : "; software means every frame is drawn and scaled by the CPU, which the decode must share");
    double tc = 0, td = 0;
    const int N = 60;
    for (int i = 0; i < N; i++) {
        double a = r3_report_ms();
        app_compose(c->app, &c->screen);
        double b = r3_report_ms();
        app_video_draw(c->video, c->r, &c->screen, c->app, 1);
        double e = r3_report_ms();
        tc += b - a;
        td += e - b;
    }
    r3_report_line(rep, R3_INFO, "screen frame", "composing the app's screen %.2f ms, drawing and presenting it %.2f ms (a frame: %.1f fps at most%s)", tc / N, td / N, td / N > 0 ? 1000.0 / (td / N + tc / N) : 0,
                   td / N > 14 ? "; near 16.7 ms is vsync's wait, not work" : "");
    /* a video frame uploaded as BGRA at 640x400, and as YUV at 854x480 with the renderer scaling it to 640x400 */
    uint32_t *bgra = calloc((size_t)640 * 400, 4);
    unsigned char *yuv = calloc(1, (size_t)854 * 480 * 3 / 2);
    SDL_Texture *tb = SDL_CreateTexture(c->r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 640, 400);
    SDL_Texture *ty = SDL_CreateTexture(c->r, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, 854, 480);
    SDL_Rect dst = {0, 0, 640, 400};
    double ms_b = -1, ms_y = -1;
    if (bgra && tb) {
        double t0 = r3_report_ms();
        for (int i = 0; i < N; i++) { SDL_UpdateTexture(tb, NULL, bgra, 640 * 4); SDL_RenderCopy(c->r, tb, NULL, &dst); }
        SDL_RenderPresent(c->r);
        ms_b = (r3_report_ms() - t0) / N;
    }
    if (yuv && ty) {
        memset(yuv, 128, (size_t)854 * 480 * 3 / 2);
        double t0 = r3_report_ms();
        for (int i = 0; i < N; i++) { SDL_UpdateYUVTexture(ty, NULL, yuv, 854, yuv + 854 * 480, 427, yuv + 854 * 480 + 427 * 240, 427); SDL_RenderCopy(c->r, ty, NULL, &dst); }
        SDL_RenderPresent(c->r);
        ms_y = (r3_report_ms() - t0) / N;
    }
    if (ms_b >= 0 && ms_y >= 0)
        r3_report_line(rep, R3_INFO, "texture upload", "a 640x400 BGRA frame %.2f ms; an 854x480 YUV frame (IYUV, the renderer scaling it to 640x400) %.2f ms, %s: %s", ms_b, ms_y, ms_y <= ms_b ? "no dearer" : "dearer",
                       !accel ? "this renderer is software, so YUV is converted and scaled on the CPU here; the GPU's figure needs a unit with its driver" : ms_y <= ms_b * 1.3 ? "the GPU takes the YUV frame, so ffmpeg need not scale or convert (see the pixel-format advice above)" : "uploading YUV costs more than BGRA on this GPU path");
    else r3_report_line(rep, R3_SKIP, "texture upload", "this renderer could not make the BGRA or the YUV texture");
    if (tb) SDL_DestroyTexture(tb);
    if (ty) SDL_DestroyTexture(ty);
    free(bgra);
    free(yuv);
}

/* The real Player on the clip for `secs` of the real clock, drawing each new frame as the viewer does (an upload, a copy and a present). */
/* `full`: the main run, with the power and drift lines. Otherwise a short run with the read-ahead `ahead` frames and a start-up hold of `prebuf` frames
 * (R3I6NOS_FM_AHEAD, R3I6NOS_FM_PREBUF: player.h), which writes one line of what the buffer did: ms to the first picture, pictures shown more than 50 ms late,
 * the worst lateness, the sound running dry, the memory the ring takes. Whether a buffer helps is answered by comparing those lines. */
static void pb_report_player(R3Report *rep, ReportCtx *c, const char *clip, double secs, int full, int ahead, int prebuf) {
    char ev[16];
    if (ahead > 0) { snprintf(ev, sizeof ev, "%d", ahead); setenv("R3I6NOS_FM_AHEAD", ev, 1); }
    else unsetenv("R3I6NOS_FM_AHEAD");
    snprintf(ev, sizeof ev, "%d", prebuf);
    if (prebuf > 0) setenv("R3I6NOS_FM_PREBUF", ev, 1);
    else unsetenv("R3I6NOS_FM_PREBUF");
    Player *p = calloc(1, sizeof *p);
    if (!p) return;
    pl_zero(p);
    const char *why = NULL;
    double start = (double)SDL_GetTicks();
    if (pl_open(p, clip, PL_VIDEO, start, &why) != 0) { r3_report_line(rep, R3_FAIL, "whole path", "the Player would not open the clip: %s", why ? why : "?"); free(p); return; }
    SDL_Texture *t = p->yuv ? NULL : SDL_CreateTexture(c->r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, PL_W, PL_H);
    SDL_Rect dst = {0, R3_DISPLAY_TOP * R3_CELL_H, PL_W, PL_H};
    YuvView yv = {NULL, 0, 0, 0};       /* the YUV path draws as the viewer does (an IYUV texture, scaled by the GPU) */
    R3Power pw;
    if (full) r3_power_begin(&pw);
    long frames = 0, tick = 0;
    double now = start, next_sample = 10000.0;
    char lags[160] = "";
    double first_lag = 0, last_lag = 0;
    int have_lag = 0;
    while (now - start < secs * 1000.0 && !p->ended) {
        now = (double)SDL_GetTicks();
        int moved = pl_pump(p, now);
        if (moved && p->yuv) {
            if (yuv_upload(&yv, c->r, p)) {
                SDL_SetRenderDrawColor(c->r, 0, 0, 0, 255);
                SDL_RenderClear(c->r);
                yuv_copy(&yv, c->r);
                SDL_RenderPresent(c->r);
                frames++;
            }
        } else if (moved && t) {
            SDL_UpdateTexture(t, NULL, p->px, PL_W * 4);
            SDL_RenderCopy(c->r, t, NULL, &dst);
            SDL_RenderPresent(c->r);
            frames++;
        }
        if (full && (++tick & 31) == 0) r3_power_sample(&pw);
        if (now - start >= next_sample) {       /* how far behind the sound the picture is, every 10 s: a number that grows is a drift */
            double lg = p->now - (double)p->vidx / PL_FPS;
            size_t u = strlen(lags);
            if (u + 16 < sizeof lags) snprintf(lags + u, sizeof lags - u, "%s%.0f", u ? ", " : "", lg * 1000.0);
            if (!have_lag) { first_lag = lg; have_lag = 1; }
            last_lag = lg;
            next_sample += 10000.0;
        }
        SDL_Delay(8);
        SDL_PumpEvents();
    }
    double wall = ((double)SDL_GetTicks() - start) / 1000.0;
    R3PowerResult res;
    if (full) r3_report_power_end(rep, &pw, "playing", 0, 0, &res);
    double lag = p->now - (double)p->vidx / PL_FPS;
    if (!full) {
        r3_report_line(rep, R3_INFO, "buffer test", "read-ahead %d frames, hold %d before the start: first picture after %.0f ms, %u of %ld pictures more than 50 ms late (worst %.0f ms), the sound ran dry %u times, the ring holds %.1f MB, %.1f s played",
                       p->rn, prebuf, p->first_ms, p->late, p->vidx, p->max_late_ms, p->underruns, (double)p->rn * (double)(p->yuv ? p->yframe : PL_FRAME_BYTES) / 1e6, wall);
        if (t) SDL_DestroyTexture(t);
        if (yv.tex) SDL_DestroyTexture(yv.tex);
        pl_close(p);
        free(p);
        return;
    }
    if (have_lag)
        r3_report_line(rep, last_lag - first_lag > 0.1 ? R3_FAIL : R3_PASS, "sync drift", "the picture's lag behind the sound every 10 s: %s ms (a rise of more than 100 ms between the first and the last is a drift: the sound's clock and the picture's are not the same rate)", lags);
    r3_report_line(rep, lag <= 0.25 ? R3_PASS : R3_FAIL, "whole path", "the Player on %s for %.1f s: %ld picture changes and %ld frames taken, picture %.0f ms behind the %s clock (goal 250 ms or less); first picture after %.0f ms, %u pictures more than 50 ms late (worst %.0f ms), the sound ran dry %u times%s%s",
                   clip, wall, frames, p->vidx, lag * 1000.0, p->dev ? "sound" : "wall", p->first_ms, p->late, p->max_late_ms, p->underruns, p->note[0] ? "; " : "", p->note);
    if (t) SDL_DestroyTexture(t);
    if (yv.tex) SDL_DestroyTexture(yv.tex);
    pl_close(p);
    free(p);
}

static void report_playback(R3Report *rep, ReportCtx *c, char **list, int n) {
    r3_report_at(rep, 4, "Playback: the machine");
    r3_report_section(rep, "playback");
    const char *bench = getenv("R3I6NOS_PLAYBACK_BENCH");
    if (bench && !strcmp(bench, "0")) { r3_report_line(rep, R3_SKIP, "playback", "R3I6NOS_PLAYBACK_BENCH=0"); return; }
    char ff[PATH_MAX], clip[PATH_MAX + 64] = "";
    int have_ff = pl_find_ffmpeg(ff, sizeof ff), has_audio = 0;
    if (!have_ff) snprintf(ff, sizeof ff, "ffmpeg");
    pb_report_machine(rep, ff);
    r3_report_at(rep, 5, "Playback: ffmpeg's own speed");
    double secs = 0;
    char work[PATH_MAX] = "";
    if (have_ff) {
        snprintf(work, sizeof work, "%s/commander-playback-XXXXXX", getenv("TMPDIR") && *getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
        if (!mkdtemp(work)) work[0] = 0;
        if (work[0]) secs = pb_report_ffmpeg(rep, ff, work, clip, sizeof clip, &has_audio);
        if (secs > 0) pb_report_sound(rep, ff, clip, secs, has_audio);
    }
    r3_report_at(rep, 6, "Playback: nttplay, the sound device and the screen");
    pb_report_ntt(rep, list, n);
    pb_report_audio_device(rep);
    pb_report_screen(rep, c);
    r3_report_at(rep, 7, "Playback: the whole player on a clip");
    double play = getenv("R3I6NOS_PLAYBACK_PLAY_S") && atof(getenv("R3I6NOS_PLAYBACK_PLAY_S")) > 0 ? atof(getenv("R3I6NOS_PLAYBACK_PLAY_S")) : (secs < 6 ? secs : 6);
    if (secs > 0) {
        pb_report_player(rep, c, clip, play, 1, 0, 0);
        /* does a buffer help? the same clip with a deeper read-ahead and a hold before the start (0.5 s and 1 s of picture); compare the "buffer test" lines with "whole path" */
        pb_report_player(rep, c, clip, play, 0, 8, 0);
        pb_report_player(rep, c, clip, play, 0, 30, 15);
        pb_report_player(rep, c, clip, play, 0, 45, 30);
        unsetenv("R3I6NOS_FM_AHEAD");
        unsetenv("R3I6NOS_FM_PREBUF");
    }
    if (work[0]) {
        char p[PATH_MAX + 32];
        snprintf(p, sizeof p, "%s/clip480.mp4", work); unlink(p);
        snprintf(p, sizeof p, "%s/sine.wav", work); unlink(p);
        rmdir(work);
    }
    r3_report_line(rep, R3_INFO, "reading this", "the app path must beat 1.5x real time with room for the menu and the sound; what each 'advice' line says is a change to try in player.h, measured here before and after. Cores: one busy core and three idle means the decode is serial and the rest are free; the GPU lines say whether SDL can take the scaling. The VPU needs the nodes above and a decoder in ffmpeg that uses them (docs/VIDEO-DECODE.md)");
}

static int g_report_missed = -1;   /* the milestones the last report never reached (the self-test wants 0: rule 18) */
#define CMD_REPORT_STEPS 8   /* the milestones of commander_report, for its progress bar (rule 18) */
#define REPORT_IDENTIFY_PER_S 20.0   /* files a second the viewer's identify and info may take: a first guess, set before any measurement */

static int commander_report(App *app, SDL_Renderer *r, R3Video *video, R3Toast *toast, int quiet) {
    char dir[PATH_MAX];
    app_data_dir(dir, sizeof dir);
    R3Report rep;
    memset(&rep, 0, sizeof rep);
    rep.quiet = quiet;
    if (r3_report_open_named(&rep, dir, "r36s-report.txt", "Commander", VERSION, "r36s-commander-native", "commander --report", "r3i6nos") != 0) {
        fprintf(stderr, "commander: cannot write the report in %s: %s\n", dir, strerror(errno));
        return 1;
    }
    R3ReportBar bar = {video, r, "Commander"};
    r3_reportbar_begin(&bar, &rep, CMD_REPORT_STEPS);          /* rule 18: the bar, from the first check to the last */
    r3_report_at(&rep, 1, "System, card and memory");
    r3_report_system(&rep);
    r3_report_card(&rep, dir);
    r3_report_memory(&rep);
    r3_report_power_section(&rep);
    ReportCtx c;
    memset(&c, 0, sizeof c);
    c.app = app;
    c.r = r;
    c.video = video;
    c.toast = toast;
    R3PowerResult idle, work;
    memset(&work, 0, sizeof work);
    r3_report_at(&rep, 2, "Power: idle, nothing pressed");
    r3_report_power_idle(&rep, r3_report_power_seconds(10), report_idle_turn, &c, &idle);
    r3_report_at(&rep, 3, "Power: identifying the test files");
    /* working: identify the files of the test corpus as the viewer's Info page does, as fast as it will, for a few seconds */
    const char *corpus = getenv("R3I6NOS_TEST_FILES") && *getenv("R3I6NOS_TEST_FILES") ? getenv("R3I6NOS_TEST_FILES") : "/opt/loveos/test-files";
    char **list = calloc(600, sizeof *list);
    int n = list ? corpus_walk(corpus, 0, list, 0, 600) : 0;
    if (n == 0) {
        r3_report_line(&rep, R3_SKIP, "working", "no test files in %s: the image has them (corpus/README.md)", corpus);
    } else {
        R3Power p;
        r3_power_begin(&p);
        double t0 = r3_report_ms(), secs = r3_report_power_seconds(5);
        long done = 0;
        for (int i = 0; r3_report_ms() - t0 < secs * 1000.0; i = (i + 1) % n) {
            char err[256];
            FFile f;
            if (ff_open(&f, list[i], err, sizeof err) == 0) {
                FInfo in = {0, 0, 0};
                ff_info(&f, ff_identify(&f), &in);
                info_free(&in);
                ff_close(&f);
                done++;
            }
            if ((done & 15) == 0) { r3_power_sample(&p); r3_report_tick(&rep); }
        }
        double wall = (r3_report_ms() - t0) / 1000.0;
        r3_report_power_end(&rep, &p, "working", 0, 0, &work);
        double rate = wall > 0 ? (double)done / wall : 0;
        r3_report_line(&rep, rate >= REPORT_IDENTIFY_PER_S ? R3_PASS : R3_FAIL, "identify speed", "%.0f files a second over %d files (goal at least %.0f)", rate, n, REPORT_IDENTIFY_PER_S);
    }
    r3_report_power_advice(&rep, &idle, &work);
    report_playback(&rep, &c, list, n);
    r3_report_at(&rep, CMD_REPORT_STEPS, "Writing the report");
    r3_reportbar_end(&rep);
    for (int i = 0; i < n; i++) free(list[i]);
    free(list);
    int pass = rep.pass, fail = rep.fail, skip = rep.skip;
    int closed = r3_report_close(&rep);
    g_report_missed = rep.step_missed;
    if (closed != 0) { fprintf(stderr, "commander: cannot write the report in %s\n", dir); return 1; }
    if (!quiet) printf("Written: %s/r36s-report.txt (PASS %d FAIL %d SKIP %d)\n", dir, pass, fail, skip);
    return 0;
}

int main(int argc, char **argv) {
    int selftest = 0, report = 0, tab = 0, page = 0;
    const char *shot = NULL, *view = NULL;
    const char *left = getenv("R3I6NOS_FM_LEFT"), *right = getenv("R3I6NOS_FM_RIGHT");
    const char *home = getenv("HOME") && *getenv("HOME") ? getenv("HOME") : "/";
    int left_set = left && *left, right_set = right && *right;     /* an override (tests, a caller) beats the data-card default below */
    if (!left_set) left = access("/roms", R_OK) == 0 ? "/roms" : home;
    if (!right_set) right = home;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest")) selftest = 1;
        else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--report")) report = 1;
        else if (!strcmp(argv[i], "--version")) { puts("commander " VERSION); return 0; }
        else if ((!strcmp(argv[i], "--info") || !strcmp(argv[i], "--content")) && i + 1 < argc) return print_info(argv[i + 1], argv[i][2] == 'c');
        else if (!strcmp(argv[i], "--view") && i + 1 < argc) view = argv[++i];
        else if (!strcmp(argv[i], "--tab") && i + 1 < argc) tab = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--page") && i + 1 < argc) page = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--theme") && i + 1 < argc) {
            g_theme_arg = r3_theme_find(argv[++i]);
            if (g_theme_arg < 0) {
                fprintf(stderr, "commander: no theme called %s; the themes:", argv[i]);
                for (int t = 0; t < R3_THEME_COUNT; t++) fprintf(stderr, "%s \"%s\"", t ? "," : "", r3_themes[t].name);
                fputc('\n', stderr);
                return 2;
            }
        }
        else {
            fprintf(stderr, "usage: %s [--selftest | --report | --version | --info FILE | --content FILE | [--theme NAME] [--view FILE [--tab N] [--page N]] [--screenshot out.bmp]]\n", argv[0]);
            return 2;
        }
    }
    if (shot) {
        int rc = save_screenshot(shot, left, right, view, tab, page);
        return rc;
    }
    if (selftest) {
        int bad = selftest_logic();
        if (bad) { fprintf(stderr, "commander: %d selftest check(s) failed\n", bad); return 1; }
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) != 0) {
        fprintf(stderr, "commander: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_ShowCursor(SDL_DISABLE);
    SDL_Window *win = SDL_CreateWindow("Commander", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, R3_W, R3_H,
                                       selftest ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!win) { fprintf(stderr, "commander: window: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
    SDL_Renderer *r = SDL_CreateRenderer(win, -1, selftest ? SDL_RENDERER_SOFTWARE : SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!r) r = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE); /* no GPU: the software path still draws */
    if (!r) { fprintf(stderr, "commander: renderer: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
    R3Video video;
    R3Toast toast;                  /* the hot-plug toast over the top bar (docs/HOTPLUG.md) */
    r3_toast_init(&toast);
    if (!r3_video_init(&video, r)) { fprintf(stderr, "commander: texture: %s\n", SDL_GetError()); SDL_Quit(); return 1; }

    /* the splash first (rule 12), then where the data lives (rule 16): a question may be asked, and the settings are in that folder */
    R3AppData data;
    memset(&data, 0, sizeof data);
    if (!selftest) {
        R3Screen splash;
        splash_screen(&splash, "Looking for your data", 50);
        for (int i = 0; i < R3_VIDEO_SETTLE; i++) r3_video_draw(&video, r, &splash, i == 0);
        open_pads();
        if (report || view) {
            r3_appdata_quiet(&data, "Commander");       /* unattended runs never ask and never move anything */
        } else {
            R3AppDataUI adui = { r, &video, &toast, NULL, NULL, NULL };
            r3_appdata_init(&data, "Commander", &adui);
            if (data.quit) { r3_video_free(&video); SDL_DestroyRenderer(r); SDL_DestroyWindow(win); SDL_Quit(); return 0; }
        }
    }

    /* Start folders: with a valid data card, left on it (/roms2) and right on the system card (/roms); otherwise left on /roms and right on the home folder. */
    if (data.data_card[0] && !selftest) {
        if (!left_set && access(data.data_card, R_OK) == 0) left = data.data_card;
        if (!right_set && access("/roms", R_OK) == 0) right = "/roms";
    }
    App app;
    app_init(&app, left, right);
    app.wait_video = &video; app.wait_r = r;
    if (!selftest) load_settings(&app);
    if (data.notice[0]) say(&app, R3_ST_WARN, "%s", data.notice);
    if (g_theme_arg >= 0) { app.theme = g_theme_arg; r3_theme_apply(app.theme); }
    if (view && !selftest && start_viewer(&app, view, tab, page) != 0) { app_free(&app); SDL_Quit(); return 1; }
    R3Screen screen;

    if (selftest) {
        app_compose(&app, &screen);
        app_video_draw(&video, r, &screen, &app, 1);
        SDL_version v;
        SDL_GetVersion(&v);
        printf("R3I6NOS_SMOKE ok commander=%s sdl=%d.%d.%d joysticks=%d renderer=%s\n", VERSION, v.major, v.minor, v.patch,
               SDL_NumJoysticks(), SDL_GetCurrentVideoDriver());
        /* the report, with short power windows, into a throwaway folder: the power section must be in it */
        char tmpl[PATH_MAX];
        snprintf(tmpl, sizeof tmpl, "%s/commander-selftest-XXXXXX", getenv("TMPDIR") && *getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
        char *tdir = mkdtemp(tmpl);
        int rbad = 1;
        if (tdir) {
            char adir[PATH_MAX + 16];
            snprintf(adir, sizeof adir, "%s/Commander", tdir);
            setenv("R3I6NOS_APP_DATA", adir, 1);
            setenv("R3I6NOS_REPORT_POWER_S", "0.2", 1);
            char pfile[PATH_MAX + 24];
            snprintf(pfile, sizeof pfile, "%s/progress", tdir);
            setenv("R3I6NOS_REPORT_PROGRESS", pfile, 1);
            R3Toast ttoast;
            r3_toast_init(&ttoast);
            char path[PATH_MAX + 64], text[24576] = "";
            if (commander_report(&app, r, &video, &ttoast, 1) == 0) {
                snprintf(path, sizeof path, "%s/Commander/r36s-report.txt", tdir);
                FILE *f = fopen(path, "r");
                size_t got = f ? fread(text, 1, sizeof text - 1, f) : 0;
                text[got] = 0;
                if (f) fclose(f);
                char pg[256] = "";
                FILE *pf = fopen(pfile, "r");
                if (pf) { size_t pn = fread(pg, 1, sizeof pg - 1, pf); pg[pn] = 0; fclose(pf); }
                int prog_ok = g_report_missed == 0 && strstr(pg, "step=8\nsteps=8\n") != NULL;      /* rule 18: the bar reached its last step */
                if (!prog_ok) fprintf(stderr, "commander: the report's progress did not reach its last step (missed %d, file: %s)\n", g_report_missed, pg);
                rbad = !prog_ok || !(strstr(text, "== power ==") && strstr(text, "idle cpu: ") && strstr(text, "cut first: ") && strstr(text, "\nend\n"));
            }
            unsetenv("R3I6NOS_APP_DATA");
            unsetenv("R3I6NOS_REPORT_PROGRESS");
            char cmd[PATH_MAX + 16];
            snprintf(cmd, sizeof cmd, "rm -rf '%s'", tdir);
            if (system(cmd) != 0) fprintf(stderr, "could not remove %s\n", tdir);
        }
        printf("R3I6NOS_SMOKE power-report %s\n", rbad ? "missing" : "ok");
        if (rbad) { fprintf(stderr, "commander: the report has no power section\n"); app_free(&app); r3_video_free(&video); SDL_DestroyRenderer(r); SDL_DestroyWindow(win); SDL_Quit(); return 1; }
        app_free(&app);
        r3_video_free(&video);
        SDL_DestroyRenderer(r);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 0;
    }

    if (report) {
        open_pads();
        int rc = commander_report(&app, r, &video, &toast, 0);
        app_free(&app);
        r3_video_free(&video);
        SDL_DestroyRenderer(r);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return rc;
    }
    open_pads();
    int typing = 0, force = 1;
    Uint32 last_input = 0;
    while (!app.quit) {
        SDL_Event e;
        /* a job polls; so does a screen still being presented (app_video_draw owes presents after a change); else wait */
        int busy = force || video.settle > 0 || app_playing(&app) || r3_toast_active(&toast) || r3_input_stick_active(&app.in);
        int recent = last_input && SDL_GetTicks() - last_input < 2000;   /* a press in the last 2 s keeps the looks quick */
        int have = (app.mode == M_JOB) ? SDL_PollEvent(&e) : wait_event(&e, busy ? 16 : 250, busy ? 16 : recent ? 10 : 100);
        if (have) last_input = SDL_GetTicks();
        while (have) {
            switch (e.type) {
            case SDL_QUIT: app.quit = 1; break;
            case SDL_WINDOWEVENT: force = 1; break;
            case SDL_JOYDEVICEADDED: SDL_JoystickOpen(e.jdevice.which); break;
            case SDL_JOYAXISMOTION: r3_input_axis(&app.in, e.jaxis.axis, e.jaxis.value / 32768.0f); break;   /* axes 2 and 3 are the right stick */
            case SDL_JOYBUTTONUP:
                r3_input_button(&app.in, e.jbutton.button, 0);
                if (app.mode == M_KEYMAP) r3_km_button(&app.km, e.jbutton.button, 0, NULL);
                break;
            case SDL_JOYBUTTONDOWN: {
                if (r3_toast_key(&toast)) break; /* the key that clears a failure toast is used up */
                int act = r3_input_button(&app.in, e.jbutton.button, 1);    /* the reader: modifiers, chords, R1 held as increase */
                if (app.mode == M_KEYMAP) r3_km_button(&app.km, e.jbutton.button, 1, NULL);
                if (act != R3_NONE) app_action(&app, act);
                break;
            }
            case SDL_KEYDOWN: {
                SDL_Keycode k = e.key.keysym.sym;
                if (r3_toast_key(&toast)) break;
                if (app_key(&app, k)) break;
                int act = key_action(&app, k);
                if (act != R3_NONE) app_action(&app, act);
                break;
            }
            case SDL_TEXTINPUT: app_text(&app, e.text.text); break;
            default: break;
            }
            have = SDL_PollEvent(&e);
        }
        {   /* the right stick as the D-pad, at its own rate */
            int acts[8], n = r3_input_tick(&app.in, SDL_GetTicks(), acts, 8);
            for (int i = 0; i < n; i++) app_action(&app, acts[i]);
        }
        app_tick(&app, 25);
        if (app.pending_report) {       /* the Device report: show that it is working, then run it (no input is read meanwhile) */
            app.pending_report = 0;
            app_compose(&app, &screen);
            app_video_draw(&video, r, &screen, &app, 1);
            int rc = commander_report(&app, r, &video, &toast, 1);
            char dir[PATH_MAX];
            app_data_dir(dir, sizeof dir);
            if (rc == 0) say(&app, R3_ST_OK, "Report written: %s/r36s-report.txt", dir);
            else say(&app, R3_ST_ERROR, "The report could not be written in %s", dir);
            force = 1;
        }
        if ((app.mode == M_INPUT) != typing) {
            typing = app.mode == M_INPUT;
            if (typing) SDL_StartTextInput();
            else SDL_StopTextInput();
        }
        r3_toast_poll(&toast, SDL_GetTicks());
        app_compose(&app, &screen);
        r3_toast_draw(&toast, &screen);
        app_video_draw(&video, r, &screen, &app, force);
        force = 0;
    }
    app_free(&app);
    r3_video_free(&video);
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
