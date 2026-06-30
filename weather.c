/*
 * weather.app — PocketBook 614W self-refreshing e-ink weather display.
 *
 * Fully hands-off, no root required. Uses the inkview "hard timer", which
 * wakes the device from deep sleep on schedule, so the device can stay asleep
 * (Wi-Fi off, CPU suspended) between refreshes and only wake briefly to:
 *
 *     wake -> NetConnect -> download JPEG -> draw -> NetDisconnect -> re-arm -> sleep
 *
 * This replaces the browser + Pi-side SSH push. The Pi only needs to serve the
 * image over HTTP (server.py).
 *
 * Build: see BUILD.md (PocketBook SDK cross-compile via build.sh).
 * Install: copy the binary to /mnt/ext1/applications/weather.app
 *
 * A step-by-step log is written to /mnt/ext1/weather.log for debugging.
 */

#include "inkview.h"

/* Some SDK_481 headers don't define these key codes — fall back to the
 * standard inkview values so the manual-exit handler still compiles. */
#ifndef KEY_BACK
#define KEY_BACK 0x1b
#endif
#ifndef KEY_POWER
#define KEY_POWER 0x01
#endif

/* ---- CONFIG ------------------------------------------------------------- */
/* Where the Pi serves the image. This is a RAW inkview bitmap (.ibm):
 * an 8-byte header (u16 width,height,depth,scanline, little-endian) + pixel
 * data. The on-device JPEG decoder is broken, so we skip it entirely and feed
 * DrawBitmap a native bitmap directly. The Pi builds the .ibm (see make_ibm). */
#define IMG_URL        "http://192.168.68.113:8888/kindle_weather.ibm"

/* Drop Wi-Fi after each refresh to save battery. */
#define DO_NETDISCONNECT 1

/* Refresh interval in milliseconds. 6 hours = 6*3600*1000. */
#define REFRESH_MS     (1 * 3600 * 1000)

/* Download timeout (seconds). */
#define DL_TIMEOUT     30

/* Local paths. ext1 = internal flash. */
#define IMG_PATH       "/mnt/ext1/system/weather.ibm"
#define LOG_PATH       "/mnt/ext1/weather.log"
/* ------------------------------------------------------------------------- */

static ifont *g_font = NULL;

static void LOG(const char *fmt, ...) {
    FILE *f = fopen(LOG_PATH, "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void msg(const char *s) {
    LOG("msg: %s", s);
    ClearScreen();
    if (g_font == NULL) g_font = OpenFont(DEFAULTFONT, 28, 1);
    if (g_font != NULL) {
        SetFont(g_font, BLACK);
        DrawString(30, 40, s);
    }
    FullUpdate();
}

/* Log the first bytes of a file (FF D8 FF = JPEG; 3C = HTML/'<'). */
static void log_magic(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { LOG("magic: cannot open %s", path); return; }
    unsigned char b[4] = {0,0,0,0};
    int n = fread(b, 1, 4, f);
    fclose(f);
    LOG("magic %s: %02x %02x %02x %02x (n=%d)", path, b[0], b[1], b[2], b[3], n);
}

/* Draw the raw inkview bitmap (.ibm) currently at IMG_PATH.
 * The file IS an ibitmap: 8-byte header + pixel data, so we read it whole and
 * cast the buffer directly — no decoding. */
static void draw_image(void) {
    FILE *f = fopen(IMG_PATH, "rb");
    if (f == NULL) { LOG("draw_image: no file %s", IMG_PATH); msg("Resim yok."); return; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 8) { fclose(f); LOG("draw_image: file too small (%ld)", n); msg("Resim bozuk."); return; }
    unsigned char *buf = malloc(n);
    if (buf == NULL) { fclose(f); LOG("draw_image: malloc fail"); return; }
    int rd = fread(buf, 1, n, f);
    fclose(f);

    ibitmap *bm = (ibitmap *)buf;
    LOG("draw_image: file=%ld read=%d bm w=%d h=%d depth=%d scanline=%d",
        n, rd, bm->width, bm->height, bm->depth, bm->scanline);

    ClearScreen();
    DrawBitmap(0, 0, bm);
    FullUpdate();
    free(buf);
    LOG("draw_image: drawn ok");
}

/* The core cycle. Runs at startup and on every hard-timer wake. */
/* Minimum plausible size of a valid .ibm (8-byte header + some data). */
#define MIN_IBM_SIZE 1000

static void refresh(void) {
    LOG("refresh: begin");
    int rc = NetConnect(NULL);
    LOG("refresh: NetConnect rc=%d", rc);

    /* auto_connect can return before the link is actually usable; wait until
     * QueryNetwork reports CONNECTED (up to ~20s). */
    int online = 0;
    int i;
    for (i = 0; i < 40; i++) {
        if (QueryNetwork() & NET_CONNECTED) { online = 1; break; }
        usleep(500000);  /* 0.5s */
    }
    LOG("refresh: online=%d after %d polls (qn=0x%x)", online, i, QueryNetwork());

    /* Download with retries; only overwrite the cached image on a full result. */
    int ok = 0;
    if (online) {
        int attempt;
        for (attempt = 0; attempt < 4 && !ok; attempt++) {
            int sz = 0;
            void *data = QuickDownload(IMG_URL, &sz, DL_TIMEOUT);
            LOG("refresh: try %d QuickDownload ptr=%p sz=%d", attempt, data, sz);
            if (data != NULL && sz >= MIN_IBM_SIZE) {
                FILE *f = fopen(IMG_PATH, "wb");
                if (f != NULL) {
                    int w = fwrite(data, 1, sz, f);
                    fclose(f);
                    ok = (w == sz);
                    LOG("refresh: wrote %d/%d bytes -> ok=%d", w, sz, ok);
                }
            }
            if (data != NULL) free(data);
            if (!ok) usleep(1500000);  /* wait 1.5s and retry */
        }
    }
    LOG("refresh: download ok=%d", ok);

    /* Arm the next wake regardless, so the schedule always survives. */
    SetHardTimer("WREFRESH", refresh, REFRESH_MS);
    LOG("refresh: timer armed");

    /* Draw the cached image (last good one if this fetch failed). */
    draw_image();

#if DO_NETDISCONNECT
    if (online) {
        LOG("refresh: calling NetDisconnect...");
        int dr = NetDisconnect();
        LOG("refresh: NetDisconnect rc=%d", dr);
    }
#else
    LOG("refresh: NetDisconnect skipped");
#endif
    LOG("refresh: end");
}

static int handler(int type, int par1, int par2) {
    if (type == EVT_INIT)  LOG("EVT_INIT");
    if (type == EVT_SHOW)  { LOG("EVT_SHOW"); refresh(); }
    if (type == EVT_EXIT)  { LOG("EVT_EXIT"); ClearTimer(refresh); }
    if (type == EVT_KEYPRESS) {
        LOG("EVT_KEYPRESS par1=%d", par1);
        if (par1 == KEY_BACK || par1 == KEY_POWER) {
            ClearTimer(refresh);
            CloseApp();
        }
    }
    return 0;
}

int main(void) {
    LOG("=== weather.app start ===");
    InkViewMain(handler);
    LOG("=== InkViewMain returned (app exit) ===");
    return 0;
}
