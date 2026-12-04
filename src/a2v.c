#include <ctype.h>
/* =====================================================================================
   A2O Vita - a small rhythm-dance player for PS Vita (and Linux/Windows for testing).
   It plays the songs and shows the avatar exported from YOUR Audition 2 install by
   export_for_vita.py (ux0:data/A2V). All code and art here are original.

   Controls (Vita)            Controls (PC test build)
     D-pad      arrows          arrow keys / numpad 8462
     Cross      dance beat      Space or Ctrl
     Circle     back            Escape / Backspace
     L / R      filter, offset  Q / E
     Triangle   options         Tab
     Start      pause           Enter (in game)
   ===================================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#ifdef A2_3DS
/* ---- Nintendo 3DS build: libctru + citro3d (PICA200), ndsp audio, data on the SD card. */
#define G4 0
#include "3ds_platform.h"
#include <citro3d.h>
#include "c3d_compat.h"
static const char *g_data = "sdmc:/3ds/A2O/";
#define DATA g_data
#elif defined(A2_G4)
/* ---- iMac G4 build (Mac OS X 10.4, PowerPC): GLUT + CoreAudio, data in A2G4_data */
#define G4 1
#include "g4_platform.h"
#define DATA g4_data
#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#define glCompressedTexImage2D(a, b, c, d, e, f, g, h) ((void)0)   /* the G4 exporter writes plain textures */
#else
#define G4 0
#if defined(A2_ANDROID)
#include <SDL.h>                 /* SDL's Android build exposes headers flat (jni/SDL/include) */
#else
#include <SDL2/SDL.h>
#endif

#ifdef __vita__
#include <vitaGL.h>
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#define DATA "ux0:data/A2V/"
/* a bigger heap (the app runs in extended memory mode): the default one is too small to hold the
   wardrobe pieces, dance moves and a Chinese font at the same time, so pieces silently failed to load */
int _newlib_heap_size_user = 200 * 1024 * 1024;
#elif defined(A2_GLES)
/* ---- OpenGL ES 2.0 build (UWP via ANGLE, and a headless Linux proof): a shader-based shim stands
   in for the fixed-function calls the engine uses. glCompressedTexImage2D is core in ES2. */
#include "gles_compat.h"
static const char *g_data = "A2V_data/";
#define DATA g_data
#else
#include <GL/gl.h>
#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
static const char *g_data = "A2V_data/";
#define DATA g_data
typedef void (*PFNCTI)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *);
static PFNCTI p_glCompressedTexImage2D;
#define glCompressedTexImage2D p_glCompressedTexImage2D
#endif

#endif /* A2_G4 */

/* platform branding (title subtitle + the "no songs" hint) */
#if defined(A2_3DS)
#define PLAT_SUB    "3 D S"
#define PLAT_NOSONG "No songs - copy your A2V_data to sdmc:/3ds/A2O/ (songs in songs/, add font.ttf)"
#elif defined(A2_G4)
#define PLAT_SUB    "G 4"
#define PLAT_NOSONG "No songs - run build_A2G4.bat and copy the A2G4_data folder next to the app"
#elif defined(A2_ANDROID)
#define PLAT_SUB    "A N D R O I D"
#define PLAT_NOSONG "No songs - copy A2V_data to Android/data/.../files (songs in songs/, add font.ttf)"
#elif defined(A2_GLES)
#define PLAT_SUB    "U W P"
#define PLAT_NOSONG "No songs - copy your A2V_data (avatar, stages, songs) into the app's storage folder"
#else
#define PLAT_SUB    "V I T A"
#define PLAT_NOSONG "No songs - run export_for_vita.py and copy A2V_data to ux0:data/A2V"
#endif

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define W 960
#define H 544
#define PI 3.14159265f

/* ------------------------------------------------------------------ small helpers */
static unsigned C_NEON, C_NEON2, C_DIM, C_TXT, C_SUB, C_BG0, C_BG1, C_REV;   /* theme colours, set in main() */
struct Song; static int g_mode; static void build_touch(struct Song *s, int diff);
static void build_osu(struct Song *s, int diff);
enum { MODE_STANDARD, MODE_TOUCH, MODE_SHOOT, MODE_HELL, MODE_FLASH };
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static double now_s(void) { return SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }

static char *read_file(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(n + 1);
    if (b && fread(b, 1, n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[n] = 0; if (len) *len = n; }
    return b;
}
static const char *path(const char *rel)
{
    static char buf[4][1200]; static int k;
    k = (k + 1) & 3; snprintf(buf[k], 1200, "%s%s", DATA, rel); return buf[k];
}
#include <stdarg.h>
/* G4 build: a plain-text log next to the game data (a2g4_log.txt), so problems on the iMac can be read */
static void g4_log(const char *fmt, ...)
{
    if (!G4) return;
    static int fresh = 1; FILE *f = fopen(path("a2g4_log.txt"), fresh ? "w" : "a"); fresh = 0;
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap); fputc('\n', f); fclose(f);
}

/* ------------------------------------------------------------------ input */
enum { B_UP = 1, B_DOWN = 2, B_LEFT = 4, B_RIGHT = 8, B_HIT = 16, B_BACK = 32, B_L = 64, B_R = 128,
       B_OPT = 256, B_START = 512, B_OK = 1024, B_SQ = 2048, B_SEL = 4096 };
static unsigned g_held, g_pressed;
static int g_tap, g_tap_x, g_tap_y;          /* a finished tap this frame, in 960x544 screen units */
static int g_touchpad;                        /* 1 on touch devices (Vita front touch, UWP phone): show the arrow pad */
static int g_pad_want;                        /* set by the HUD each frame while the on-screen pad is drawn */
static int g_t_down, g_t_x0, g_t_y0, g_t_x, g_t_y; static double g_t_t0;
static unsigned touch_gesture(int down, int x, int y);
static unsigned touch_pad(int down, int x, int y);
static int g_quit;
/* mouse state for the G4 osu-style mode (cursor in 960x544 units, plus press/release edges) */
static int g_ms_x = 480, g_ms_y = 272, g_ms_down, g_ms_pdown, g_ms_px = 480, g_ms_py = 272, g_ms_press, g_ms_rel;
static void mouse_track(int x, int y, int down)
{
    g_ms_px = g_ms_x; g_ms_py = g_ms_y; g_ms_x = x; g_ms_y = y;
    g_ms_press = down && !g_ms_pdown; g_ms_rel = !down && g_ms_pdown; g_ms_pdown = g_ms_down = down;
}

#if defined(A2_G4)
/* keyboard: WASD or arrows, Space = dance beat / OK, Return = OK / pause, Esc or Delete = back,
   Tab = options, Q / E = filter, F or / = search */
static void g4_key(unsigned char k, int x, int y)
{
    (void)x; (void)y;
    if (g4_text_mode) { g4_type(k); return; }
    switch (k) {
    case ' ': g4_events |= B_HIT | B_OK; break;
    case '\r': case '\n': g4_events |= B_OK | B_START; break;
    case 27: case 8: case 127: g4_events |= B_BACK; break;
    case '\t': g4_events |= B_OPT; break;
    case 'q': case 'Q': g4_events |= B_L; break;
    case 'e': case 'E': g4_events |= B_R; break;
    case 'f': case 'F': case '/': g4_events |= B_START | 0x10000; break;    /* 0x10000: "search" (not pause) */
    case 'v': case 'V': g4_events |= B_SEL; break;
    case 'm': case 'M': g4_events |= B_SQ; break;
    case 'w': case 'W': g4_events |= B_UP; break; case 's': case 'S': g4_events |= B_DOWN; break;
    case 'a': case 'A': g4_events |= B_LEFT; break; case 'd': case 'D': g4_events |= B_RIGHT; break;
    case '8': g4_events |= B_UP; break; case '2': g4_events |= B_DOWN; break;
    case '4': g4_events |= B_LEFT; break; case '6': g4_events |= B_RIGHT; break;
    case '5': g4_events |= B_HIT | B_OK; break;
    }
}
static void g4_special(int k, int x, int y)
{
    (void)x; (void)y;
    switch (k) {
    case GLUT_KEY_UP: g4_events |= B_UP; break; case GLUT_KEY_DOWN: g4_events |= B_DOWN; break;
    case GLUT_KEY_LEFT: g4_events |= B_LEFT; break; case GLUT_KEY_RIGHT: g4_events |= B_RIGHT; break;
    }
}
static void poll_input(void)
{
    unsigned e = g4_events; g4_events = 0;
    mouse_track(g4_mx, g4_my, g4_mdown);
    g_pressed = (e & 0xffff) | touch_pad(g4_mdown, g4_mx, g4_my) | touch_gesture(g4_mdown, g4_mx, g4_my);
    if (e & 0x10000) g_pressed &= ~B_OK;
}
#elif defined(A2_3DS)
static void poll_input(void)
{
    hidScanInput();
    u32 kd = hidKeysDown(), kh = hidKeysHeld();
    unsigned e = 0;
    if (kd & (KEY_DUP | KEY_CPAD_UP))       e |= B_UP;
    if (kd & (KEY_DDOWN | KEY_CPAD_DOWN))   e |= B_DOWN;
    if (kd & (KEY_DLEFT | KEY_CPAD_LEFT))   e |= B_LEFT;
    if (kd & (KEY_DRIGHT | KEY_CPAD_RIGHT)) e |= B_RIGHT;
    if (kd & KEY_A) e |= B_HIT | B_OK;
    if (kd & KEY_B) e |= B_BACK;
    if (kd & KEY_X) e |= B_SQ;
    if (kd & KEY_Y) e |= B_SEL;
    if (kd & KEY_START)  e |= B_START;
    if (kd & KEY_SELECT) e |= B_OPT;
    if (kd & KEY_L) e |= B_L;
    if (kd & KEY_R) e |= B_R;
    int down = 0, tx = 0, ty = 0;
    if (kh & KEY_TOUCH) { touchPosition tp; hidTouchRead(&tp); down = 1; tx = tp.px * 960 / 320; ty = tp.py * 544 / 240; }
    mouse_track(tx, ty, down);
    g_pressed = e | touch_pad(down, tx, ty) | touch_gesture(down, tx, ty);   /* touch drives osu/touch modes */
}
#elif defined(__vita__)
static void poll_input(void)
{
    SceCtrlData c; sceCtrlPeekBufferPositive(0, &c, 1);
    unsigned b = 0;
    if (c.buttons & SCE_CTRL_UP) b |= B_UP;     if (c.buttons & SCE_CTRL_DOWN) b |= B_DOWN;
    if (c.buttons & SCE_CTRL_LEFT) b |= B_LEFT; if (c.buttons & SCE_CTRL_RIGHT) b |= B_RIGHT;
    if (c.buttons & SCE_CTRL_CROSS) b |= B_HIT | B_OK;
    if (c.buttons & SCE_CTRL_CIRCLE) b |= B_BACK;
    if (c.buttons & SCE_CTRL_LTRIGGER) b |= B_L; if (c.buttons & SCE_CTRL_RTRIGGER) b |= B_R;
    if (c.buttons & SCE_CTRL_TRIANGLE) b |= B_OPT; if (c.buttons & SCE_CTRL_START) b |= B_START;
    if (c.buttons & SCE_CTRL_SQUARE) b |= B_SQ;
    if (c.buttons & SCE_CTRL_SELECT) b |= B_SEL;
    g_pressed = b & ~g_held; g_held = b;
    SceTouchData td; int down = 0, tx = 0, ty = 0;
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1) > 0 && td.reportNum > 0) { down = 1; tx = td.report[0].x / 2; ty = td.report[0].y / 2; }
    mouse_track(tx, ty, down);
    g_pressed |= touch_pad(down, tx, ty) | touch_gesture(down, tx, ty);
}
#else
static unsigned g_kb_events;
static void poll_input(void)
{
    SDL_Event e; g_kb_events = 0;
    static int mdown, mx, my;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) g_quit = 1;
        if (e.type == SDL_MOUSEBUTTONDOWN) { mdown = 1; mx = e.button.x; my = e.button.y; }
        if (e.type == SDL_MOUSEBUTTONUP) mdown = 0;
        if (e.type == SDL_MOUSEMOTION) { mx = e.motion.x; my = e.motion.y; }
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            switch (e.key.keysym.sym) {
            case SDLK_UP: case SDLK_KP_8: g_kb_events |= B_UP; break;
            case SDLK_DOWN: case SDLK_KP_2: g_kb_events |= B_DOWN; break;
            case SDLK_LEFT: case SDLK_KP_4: g_kb_events |= B_LEFT; break;
            case SDLK_RIGHT: case SDLK_KP_6: g_kb_events |= B_RIGHT; break;
            case SDLK_SPACE: case SDLK_LCTRL: case SDLK_RCTRL: case SDLK_KP_5: g_kb_events |= B_HIT | B_OK; break;
            case SDLK_RETURN: g_kb_events |= B_OK | B_START; break;
            case SDLK_ESCAPE: case SDLK_BACKSPACE: g_kb_events |= B_BACK; break;
            case SDLK_q: g_kb_events |= B_L; break;
            case SDLK_e: g_kb_events |= B_R; break;
            case SDLK_TAB: g_kb_events |= B_OPT; break;
            case SDLK_c: g_kb_events |= B_SQ; break;
            case SDLK_v: g_kb_events |= B_SEL; break;
            case SDLK_m: g_kb_events |= B_SQ; break;
            case SDLK_f: g_kb_events |= B_START; break;
            }
        }
        if (e.type == SDL_CONTROLLERDEVICEADDED) SDL_GameControllerOpen(e.cdevice.which);   /* Xbox pad */
        if (e.type == SDL_CONTROLLERBUTTONDOWN) switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP:    g_kb_events |= B_UP; break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  g_kb_events |= B_DOWN; break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  g_kb_events |= B_LEFT; break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: g_kb_events |= B_RIGHT; break;
            case SDL_CONTROLLER_BUTTON_A:          g_kb_events |= B_HIT | B_OK; break;
            case SDL_CONTROLLER_BUTTON_B:          g_kb_events |= B_BACK; break;
            case SDL_CONTROLLER_BUTTON_X:          g_kb_events |= B_SQ; break;
            case SDL_CONTROLLER_BUTTON_Y:          g_kb_events |= B_SEL; break;
            case SDL_CONTROLLER_BUTTON_START:      g_kb_events |= B_START; break;
            case SDL_CONTROLLER_BUTTON_BACK:       g_kb_events |= B_OPT; break;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  g_kb_events |= B_L; break;
            case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: g_kb_events |= B_R; break;
        }
    }
    mouse_track(mx, my, mdown);
    g_pressed = g_kb_events | touch_pad(mdown, mx, my) | touch_gesture(mdown, mx, my);
}
#endif

/* a quick flick = an arrow in that direction; a short touch that barely moves = a tap (the dance
   beat in a song, or "press here" in the menus) */
static unsigned touch_gesture(int down, int x, int y)
{
    unsigned out = 0; g_tap = 0;
    if (down && !g_t_down) { g_t_down = 1; g_t_x0 = g_t_x = x; g_t_y0 = g_t_y = y; g_t_t0 = now_s(); return 0; }
    if (down) {
        g_t_x = x; g_t_y = y;
        int dx = x - g_t_x0, dy = y - g_t_y0;
        if (dx * dx + dy * dy > 45 * 45) {                     /* flick: fire as soon as it is clear */
            if (abs(dx) > abs(dy)) out = dx > 0 ? B_RIGHT : B_LEFT; else out = dy > 0 ? B_DOWN : B_UP;
            g_t_x0 = x; g_t_y0 = y; g_t_t0 = -1;                /* chain flicks without lifting */
        }
        return out;
    }
    if (g_t_down) {
        g_t_down = 0;
        int dx = g_t_x - g_t_x0, dy = g_t_y - g_t_y0;
        if (g_t_t0 > 0 && dx * dx + dy * dy < 25 * 25 && now_s() - g_t_t0 < 0.5) { g_tap = 1; g_tap_x = g_t_x; g_tap_y = g_t_y; }
    }
    return 0;
}
static int tapped(float x, float y, float w, float h) { return g_tap && g_tap_x >= x && g_tap_x < x + w && g_tap_y >= y && g_tap_y < y + h; }

/* on-screen arrow pad for touch phones (no d-pad): a cross of four arrow keys on the left and a big
   STEP button on the right. Tap the arrows in order, then tap STEP on the beat - Audition's own flow.
   Single-touch (one finger): a fresh touch inside a button fires that input once. */
#define PAD_N 5
static const struct { unsigned bit; short cx, cy, hs, dir; } g_pad[PAD_N] = {
    { B_UP,    150, 330, 46, 0 }, { B_DOWN, 150, 486, 46, 1 },
    { B_LEFT,   72, 408, 46, 2 }, { B_RIGHT, 228, 408, 46, 3 },
    { B_HIT | B_OK, 812, 430, 78, 9 },      /* STEP / beat */
};
static int g_pad_hit;                        /* the live touch is on a pad button (suppress the flick) */
static unsigned touch_pad(int down, int x, int y)
{
    static int pdown; unsigned out = 0; g_pad_hit = 0;
    if (!g_pad_want) { pdown = 0; return 0; }
    int z = -1;
    if (down)
        for (int i = 0; i < PAD_N; i++) {
            float dx = x - g_pad[i].cx, dy = y - g_pad[i].cy;
            if (dx * dx + dy * dy <= (float)g_pad[i].hs * g_pad[i].hs) { z = i; break; }
        }
    if (z >= 0) g_pad_hit = 1;
    if (down && !pdown) { pdown = 1; if (z >= 0) out = g_pad[z].bit; }   /* edge: fire once per press */
    else if (!down) pdown = 0;
    return out;
}

/* ------------------------------------------------------------------ audio */
typedef struct { short *pcm; int len, pos; float vol; } Sfx;
static SDL_AudioDeviceID g_dev;
static stb_vorbis *g_vorb;          /* the playing song (decoded inside the callback) */
static int g_rate = 44100;
static volatile int64_t g_frames;    /* sample frames handed to the device since play() */
static volatile int g_playing, g_early_end;
static float g_music_vol = 1.0f, g_fade = 1.0f, g_fade_step;
static Sfx g_sfx[20];
static int g_sfx_n;

static void audio_cb(void *u, Uint8 *stream, int bytes)
{
    (void)u;
    short *out = (short *)stream; int frames = bytes / 4;
    memset(stream, 0, bytes);
    if (g_playing && g_vorb) {
        int got = 0;
        while (got < frames) {
            int n = stb_vorbis_get_samples_short_interleaved(g_vorb, 2, out + got * 2, (frames - got) * 2);
            if (n <= 0) { if (g_frames < 44100) g_early_end = 1; g_playing = 0; break; }
            got += n;
        }
        float v = g_music_vol;
        for (int i = 0; i < frames * 2; i++) {
            if ((i & 1) == 0 && g_fade_step != 0) { g_fade = clampf(g_fade + g_fade_step, 0, 1); }
            out[i] = (short)(out[i] * v * g_fade);
        }
        g_frames += frames;
    }
    for (int s = 0; s < g_sfx_n; s++) {
        Sfx *x = &g_sfx[s];
        for (int i = 0; i < frames && x->pos < x->len; i++, x->pos++) {
            int smp = (int)(x->pcm[x->pos] * x->vol);
            for (int c = 0; c < 2; c++) {
                int v = out[i * 2 + c] + smp;
                out[i * 2 + c] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
        }
    }
}

static void music_stop(void)
{
    SDL_LockAudioDevice(g_dev);
    g_playing = 0; if (g_vorb) stb_vorbis_close(g_vorb); g_vorb = NULL;
    SDL_UnlockAudioDevice(g_dev);
}
static int music_play(const char *file, float start_s, int fade_in)
{
    music_stop();
    int err = 0; stb_vorbis *v = stb_vorbis_open_filename(file, &err, NULL);
    if (!v) { FILE *f = fopen(file, "rb"); g4_log("music: cannot open %s (%s, decoder error %d)", file, f ? "file exists" : "file not found", err); if (f) fclose(f); return 0; }
    stb_vorbis_info inf = stb_vorbis_get_info(v);
    g4_log("music: %s  %d Hz, %d ch, %.1f s", file, inf.sample_rate, inf.channels, stb_vorbis_stream_length_in_seconds(v));
    if (start_s > 0) stb_vorbis_seek(v, (unsigned)(start_s * inf.sample_rate));
    SDL_LockAudioDevice(g_dev);
    g_vorb = v; g_rate = inf.sample_rate; g_frames = (int64_t)(start_s * inf.sample_rate);
    g_fade = fade_in ? 0 : 1; g_fade_step = fade_in ? 1.0f / (inf.sample_rate * 0.8f) : 0;
    g_playing = 1;
    SDL_UnlockAudioDevice(g_dev);
    return 1;
}
static float song_len(const char *file)
{
    int err; stb_vorbis *v = stb_vorbis_open_filename(file, &err, NULL);
    if (!v) return 0;
    float s = stb_vorbis_stream_length_in_seconds(v); stb_vorbis_close(v); return s;
}

/* playback clock: device frames, smoothed with the wall clock between callbacks */
static double g_clock_base_t, g_clock_base_s, g_out_lat;
static double music_time(void)
{
    double dev = (double)g_frames / g_rate - g_out_lat, t = now_s();
    double est = g_clock_base_s + (t - g_clock_base_t);
    if (fabs(est - dev) > 0.05 || !g_playing) { g_clock_base_s = dev; g_clock_base_t = t; return dev; }
    g_clock_base_s = lerpf((float)est, (float)dev, 0.02f); g_clock_base_t = t;
    return g_clock_base_s;
}

/* tiny synthesised UI/judge sounds (original) */
static void make_sfx(int id, float f0, float f1, float dur, float vol, int noise)
{
    Sfx *x = &g_sfx[id]; int n = (int)(44100 * dur);
    x->pcm = malloc(n * 2); x->len = n; x->pos = n; x->vol = vol;
    float ph = 0; unsigned r = 1234567;
    for (int i = 0; i < n; i++) {
        float t = (float)i / n, f = lerpf(f0, f1, t);
        ph += 2 * PI * f / 44100;
        float env = (1 - t) * (1 - t) * fminf(1, i / 60.0f);
        float s = sinf(ph) * 0.6f + sinf(ph * 2.01f) * 0.25f;
        if (noise) { r = r * 1103515245 + 12345; s = s * 0.4f + ((r >> 16) / 32768.0f - 1) * 0.6f; }
        x->pcm[i] = (short)(s * env * 20000);
    }
    if (id + 1 > g_sfx_n) g_sfx_n = id + 1;
}
/* Load a real Audition 2 sound (OGG) into an SFX slot: decode, downmix to mono, resample to 44100.
   Returns 1 on success; on failure the slot keeps whatever synthesised sound it had. No GCC-only
   extensions, so this also compiles under MSVC for the UWP build. */
static int load_sfx_ogg(int id, const char *file, float vol)
{
    int ch = 0, rate = 0; short *data = NULL;
    int n = stb_vorbis_decode_filename(file, &ch, &rate, &data);   /* n = samples per channel */
    if (n <= 0 || !data || ch < 1) { free(data); return 0; }
    if (rate <= 0) rate = 44100;
    long long outn = (long long)n * 44100 / rate; if (outn < 1) outn = 1;
    short *mono = (short *)malloc((size_t)outn * 2);
    if (!mono) { free(data); return 0; }
    for (long long i = 0; i < outn; i++) {
        double sp = (double)i * rate / 44100.0; long long si = (long long)sp; float fr = (float)(sp - si);
        long long s1i = si + 1 < n ? si + 1 : n - 1;
        int a = 0, b = 0;
        for (int c = 0; c < ch; c++) { a += data[si * ch + c]; b += data[s1i * ch + c]; }
        a /= ch; b /= ch;
        mono[i] = (short)(a + (int)((b - a) * fr));
    }
    free(data);
    Sfx *x = &g_sfx[id]; free(x->pcm); x->pcm = mono; x->len = (int)outn; x->pos = (int)outn; x->vol = vol;
    if (id + 1 > g_sfx_n) g_sfx_n = id + 1;
    return 1;
}
static void sfx(int id) { SDL_LockAudioDevice(g_dev); g_sfx[id].pos = 0; SDL_UnlockAudioDevice(g_dev); }
enum { S_TICK, S_OK, S_ARROW, S_PERFECT, S_GREAT, S_COOL, S_GOOD, S_BAD, S_MISS, S_BACK,
       S_FINISH, S_READY, S_GO, S_WIN, S_LOSE, S_CHEER, S_NSFX };
static const int JSFX[5] = { S_PERFECT, S_GREAT, S_COOL, S_BAD, S_MISS };   /* J_PERFECT..J_MISS -> real word */

/* ------------------------------------------------------------------ math / GL helpers */
typedef struct { float m[16]; } M4;
static M4 m_ident(void) { M4 r = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}}; return r; }
static M4 m_mul(M4 a, M4 b)
{
    M4 r; for (int c = 0; c < 4; c++) for (int rr = 0; rr < 4; rr++) {
        float s = 0; for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k]; r.m[c * 4 + rr] = s; }
    return r;
}
static M4 m_persp(float fovy, float asp, float zn, float zf)
{
    float f = 1 / tanf(fovy / 2); M4 r = {{0}};
    r.m[0] = f / asp; r.m[5] = f; r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1; r.m[14] = 2 * zf * zn / (zn - zf);
    return r;
}
static M4 m_ortho(float l, float r_, float b, float t)
{
    M4 r = m_ident(); r.m[0] = 2 / (r_ - l); r.m[5] = 2 / (t - b); r.m[10] = -1;
    r.m[12] = -(r_ + l) / (r_ - l); r.m[13] = -(t + b) / (t - b); return r;
}
static M4 m_trans(float x, float y, float z) { M4 r = m_ident(); r.m[12] = x; r.m[13] = y; r.m[14] = z; return r; }
static M4 m_roty(float a) { M4 r = m_ident(); r.m[0] = cosf(a); r.m[8] = sinf(a); r.m[2] = -sinf(a); r.m[10] = cosf(a); return r; }
static M4 m_rotx(float a) { M4 r = m_ident(); r.m[5] = cosf(a); r.m[9] = -sinf(a); r.m[6] = sinf(a); r.m[10] = cosf(a); return r; }
static M4 m_scale(float x, float y, float z) { M4 r = m_ident(); r.m[0] = x; r.m[5] = y; r.m[10] = z; return r; }

/* immediate-style batched 2D quads (vertex arrays; cheap on vitaGL) */
#define QMAX 4096
static float qv[QMAX * 6 * 2], qt[QMAX * 6 * 2]; static unsigned char qc[QMAX * 6 * 4];
static int qn; static GLuint q_tex;
static GLuint g_white;
static void q_flush(void)
{
    if (!qn) return;
    glBindTexture(GL_TEXTURE_2D, q_tex);
    glVertexPointer(2, GL_FLOAT, 0, qv); glTexCoordPointer(2, GL_FLOAT, 0, qt); glColorPointer(4, GL_UNSIGNED_BYTE, 0, qc);
    glDrawArrays(GL_TRIANGLES, 0, qn * 6); qn = 0;
}
static void q_tri(GLuint tex, const float *xy, const float *uv, unsigned col)
{
    if (tex != q_tex || qn >= QMAX) { q_flush(); q_tex = tex; }
    /* a triangle is stored as a degenerate quad slot (3 verts + 3 repeats) to keep one draw call */
    int b = qn * 6;
    for (int i = 0; i < 6; i++) {
        int k = i < 3 ? i : 2;
        qv[(b + i) * 2] = xy[k * 2]; qv[(b + i) * 2 + 1] = xy[k * 2 + 1];
        qt[(b + i) * 2] = uv ? uv[k * 2] : 0.5f; qt[(b + i) * 2 + 1] = uv ? uv[k * 2 + 1] : 0.5f;
        memcpy(&qc[(b + i) * 4], &col, 4);
    }
    qn++;
}
static unsigned rgba(int r, int g, int b, int a)
{
    unsigned c; unsigned char *p = (unsigned char *)&c; p[0] = r; p[1] = g; p[2] = b; p[3] = a; return c;
}
static unsigned with_a(unsigned c, float a) { unsigned char *p = (unsigned char *)&c; p[3] = (unsigned char)(p[3] * clampf(a, 0, 1)); return c; }
static void q_quad4(GLuint tex, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                    unsigned ctl, unsigned ctr, unsigned cbl, unsigned cbr)
{
    if (tex != q_tex || qn >= QMAX) { q_flush(); q_tex = tex; }
    int b = qn * 6;
    float X[6] = {x0, x1, x1, x0, x1, x0}, Y[6] = {y0, y0, y1, y0, y1, y1};
    float U[6] = {u0, u1, u1, u0, u1, u0}, V[6] = {v0, v0, v1, v0, v1, v1};
    unsigned C[6] = {ctl, ctr, cbr, ctl, cbr, cbl};
    for (int i = 0; i < 6; i++) {
        qv[(b + i) * 2] = X[i]; qv[(b + i) * 2 + 1] = Y[i]; qt[(b + i) * 2] = U[i]; qt[(b + i) * 2 + 1] = V[i];
        memcpy(&qc[(b + i) * 4], &C[i], 4);
    }
    qn++;
}
static void rect(float x, float y, float w, float h, unsigned c) { q_quad4(g_white, x, y, x + w, y + h, 0, 0, 1, 1, c, c, c, c); }
static void rect_v(float x, float y, float w, float h, unsigned top, unsigned bot) { q_quad4(g_white, x, y, x + w, y + h, 0, 0, 1, 1, top, top, bot, bot); }
static __attribute__((unused)) void rect_h(float x, float y, float w, float h, unsigned l, unsigned r) { q_quad4(g_white, x, y, x + w, y + h, 0, 0, 1, 1, l, r, l, r); }
static __attribute__((unused)) void frame(float x, float y, float w, float h, float t, unsigned c)
{ rect(x, y, w, t, c); rect(x, y + h - t, w, t, c); rect(x, y, t, h, c); rect(x + w - t, y, t, h, c); }


/* ---- glossy UI pieces (original): rounded glass panels with a vertical gradient, a soft highlight
   over the top half, a bright rim on the top edge and a coloured outline */
static unsigned mix(unsigned a, unsigned b, float t)
{
    unsigned char *A = (unsigned char *)&a, *B = (unsigned char *)&b; unsigned r; unsigned char *R = (unsigned char *)&r;
    for (int i = 0; i < 4; i++) R[i] = (unsigned char)(A[i] + (B[i] - A[i]) * clampf(t, 0, 1));
    return r;
}
static void q_tri3(const float *xy, unsigned c0, unsigned c1, unsigned c2)
{
    if (g_white != q_tex || qn >= QMAX) { q_flush(); q_tex = g_white; }
    int b = qn * 6; unsigned C[3] = {c0, c1, c2};
    for (int i = 0; i < 6; i++) {
        int k = i < 3 ? i : 2;
        qv[(b + i) * 2] = xy[k * 2]; qv[(b + i) * 2 + 1] = xy[k * 2 + 1];
        qt[(b + i) * 2] = 0.5f; qt[(b + i) * 2 + 1] = 0.5f; memcpy(&qc[(b + i) * 4], &C[k], 4);
    }
    qn++;
}
/* ---- Audition 4 kinetic-UI palette + shape helpers (used by HUD and menus) ---- */
#define A4_RED   rgba(222,  12,  32, 255)
#define A4_RED2  rgba(150,   4,  20, 255)
#define A4_INK   rgba(12,    6,   9, 255)
#define A4_INK2  rgba(32,   10,  16, 255)
#define A4_WHT   rgba(246, 240, 242, 255)
/* a top->bottom parallelogram (skewed full-height band) */
static void a4_skew(float xtop, float w, float skew, unsigned c)
{
    float xy1[6] = { xtop, -30, xtop + w, -30, xtop + w + skew, H + 30 };
    float xy2[6] = { xtop, -30, xtop + w + skew, H + 30, xtop + skew, H + 30 };
    q_tri3(xy1, c, c, c); q_tri3(xy2, c, c, c);
}
/* a bounded skewed rectangle (parallelogram) - for buttons/plates, NOT full height */
static void a4_plate(float x, float y, float w, float h, float skew, unsigned c)
{
    float pa[6] = { x + skew, y, x + w + skew, y, x + w, y + h };
    float pb[6] = { x + skew, y, x + w, y + h, x, y + h };
    q_tri3(pa, c, c, c); q_tri3(pb, c, c, c);
}
/* a free filled triangle shard */
static void a4_shard(float cx, float cy, float r, float rot, unsigned c)
{
    float xy[6];
    for (int i = 0; i < 3; i++) { float a = rot + i * 2.0944f; xy[i * 2] = cx + cosf(a) * r; xy[i * 2 + 1] = cy + sinf(a) * r * 1.15f; }
    q_tri3(xy, c, c, c);
}
/* rounded rectangle, colour by height: top -> bot (only the top corners rounded if flat_bottom) */
static void rrect_grad(float x, float y, float w, float h, float r, unsigned top, unsigned bot, int flat_bottom)
{
    if (r > h / 2) r = h / 2; if (r > w / 2) r = w / 2;
    float P[40][2]; int n = 0; const int seg = 5;
    float cx[4] = {x + w - r, x + r, x + r, x + w - r}, cy[4] = {y + r, y + r, y + h - r, y + h - r};
    for (int c = 0; c < 4; c++) {
        int flat = flat_bottom && c >= 2;
        for (int i = 0; i <= seg; i++) {
            float a = (c * 90 + i * 90.0f / seg) * PI / 180;
            if (flat) { P[n][0] = c == 2 ? x : x + w; P[n][1] = y + h; n++; break; }
            P[n][0] = cx[c] + cosf(a) * r; P[n][1] = cy[c] - sinf(a) * r; n++;
        }
    }
    float mx = x + w / 2, my = y + h / 2; unsigned cm = mix(top, bot, 0.5f);
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float xy[6] = {mx, my, P[i][0], P[i][1], P[j][0], P[j][1]};
        q_tri3(xy, cm, mix(top, bot, (P[i][1] - y) / h), mix(top, bot, (P[j][1] - y) / h));
    }
}
/* G4 look: white-to-grey frosted panels, and sky-blue (or tinted) glossy gel "bubble" buttons */
static int g_aero_now;                                /* 1 while an Aero (Frutiger-style) menu is drawing */
static void aqua_glass(float x, float y, float w, float h, float r, unsigned base, float shine)
{
    unsigned char *B = (unsigned char *)&base;
    int mx = B[0] > B[1] ? (B[0] > B[2] ? B[0] : B[2]) : (B[1] > B[2] ? B[1] : B[2]);
    int mn = B[0] < B[1] ? (B[0] < B[2] ? B[0] : B[2]) : (B[1] < B[2] ? B[1] : B[2]);
    int a = B[3] < 170 ? 170 : B[3], warm = B[0] > B[1] + 20 && B[0] > B[2];
    if (mx - mn > 55 && mx > 90) {                               /* a highlighted button: glossy gel bubble */
        unsigned top, mid, bot, rim;
        if (g_aero_now) {
            if (warm) { top = rgba(255, 210, 160, 255); mid = rgba(255, 150, 70, 255); bot = rgba(230, 110, 30, 255); rim = rgba(170, 80, 20, 255); }
            else { top = rgba(205, 240, 255, 255); mid = rgba(70, 180, 245, 255); bot = rgba(20, 120, 210, 255); rim = rgba(12, 86, 150, 255); }
        } else if (warm) { top = rgba(255, 175, 190, 255); mid = rgba(230, 70, 105, 255); bot = rgba(190, 30, 70, 255); rim = rgba(140, 20, 50, 255); }
        else { top = rgba(255, 150, 150, 255); mid = rgba(215, 30, 40, 255); bot = rgba(150, 8, 18, 255); rim = rgba(90, 0, 8, 255); }
        r = h / 2 < r * 1.8f ? h / 2 : r * 1.8f;
        rrect_grad(x - 1.5f, y - 1.5f, w + 3, h + 3, r + 1.5f, with_a(rim, 0.9f), with_a(rim, 0.6f), 0);
        rrect_grad(x, y, w, h * 0.55f, r, top, mid, 1);
        rrect_grad(x, y + h * 0.5f, w, h * 0.5f, r, mid, bot, 0);
        rect(x + r * 0.4f, y + h * 0.5f, w - r * 0.8f, 1, mid);
        rrect_grad(x + r * 0.5f + 2, y + 2, w - r - 4, h * 0.42f, r * 0.8f, rgba(255, 255, 255, (int)(235 * shine)), rgba(255, 255, 255, (int)(40 * shine)), 0);
        rrect_grad(x + r * 0.6f, y + h * 0.72f, w - r * 1.2f, h * 0.24f, r * 0.5f, rgba(255, 255, 255, 0), with_a(top, 0.5f * shine), 0);
        return;
    }
    if (g_aero_now) {                                           /* frosted white-aqua panel */
        rrect_grad(x - 1.5f, y - 1.5f, w + 3, h + 3, r + 1.5f, rgba(150, 200, 235, a), rgba(90, 150, 200, a), 0);
        rrect_grad(x, y, w, h, r, rgba(250, 253, 255, a), rgba(205, 230, 248, a), 0);
        rrect_grad(x + 2, y + 2, w - 4, h * 0.5f, r - 1, rgba(255, 255, 255, (int)(200 * shine)), rgba(255, 255, 255, (int)(30 * shine)), 1);
        rect(x + r, y + 1, w - 2 * r, 1, rgba(255, 255, 255, 235));
        return;
    }
    rrect_grad(x - 1, y - 1, w + 2, h + 2, r + 1, rgba(78, 78, 84, a), rgba(40, 40, 44, a), 0);         /* graphite outline */
    rrect_grad(x, y, w, h, r, rgba(34, 34, 38, a), rgba(6, 6, 8, a), 0);
    rrect_grad(x + 2, y + 2, w - 4, h * 0.46f, r - 1, rgba(255, 255, 255, (int)(55 * shine)), rgba(255, 255, 255, 0), 1);
    rect(x + r, y + 1, w - 2 * r, 1, rgba(255, 255, 255, 90));
}
static void glass(float x, float y, float w, float h, float r, unsigned base, unsigned edge, float shine)
{
    if (G4 || g_aero_now) { (void)edge; aqua_glass(x, y, w, h, r, base, shine < 0.6f ? 0.6f : shine); return; }
    unsigned top = mix(base, rgba(255, 255, 255, 255), 0.10f), bot = mix(base, rgba(0, 0, 0, 255), 0.35f);
    unsigned char *B = (unsigned char *)&base; ((unsigned char *)&top)[3] = B[3]; ((unsigned char *)&bot)[3] = B[3];
    if (((unsigned char *)&edge)[3]) rrect_grad(x - 1.5f, y - 1.5f, w + 3, h + 3, r + 1.5f, edge, mix(edge, rgba(0, 0, 0, 255), 0.5f), 0);
    rrect_grad(x, y, w, h, r, top, bot, 0);
    /* the gloss: a bright sheet over the upper half that fades out downward */
    rrect_grad(x + 2, y + 2, w - 4, h * 0.48f, r - 1, rgba(255, 255, 255, (int)(70 * shine)), rgba(255, 255, 255, (int)(8 * shine)), 1);
    rect(x + r, y + 1, w - 2 * r, 1, rgba(255, 255, 255, (int)(110 * shine)));
}

/* screen wash behind menus: darkens on the Vita, frosts white on the G4's light theme */
#define OVERLAY(a) rgba(0, 0, 0, (a))
static void blend_add(int on) { q_flush(); glBlendFunc(GL_SRC_ALPHA, on ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA); }

static void begin_2d(void)
{
    glMatrixMode(GL_PROJECTION); M4 o = m_ortho(0, W, H, 0); glLoadMatrixf(o.m);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
}

/* ------------------------------------------------------------------ text (stb_truetype, glyph cache) */
#define ATLAS 1024
typedef struct { int cp, px; float u0, v0, u1, v1, xoff, yoff, adv; int w, h; } Glyph;
static stbtt_fontinfo f_latin, f_cjk; static int has_cjk;
static unsigned char *atlas_px; static GLuint atlas_tex; static int ax, ay, arow, atlas_dirty, dirty_y0 = ATLAS, dirty_y1;
static Glyph *glyphs; static int nglyphs, capglyphs, atlas_gen;

static unsigned char *g_font_latin;
static void text_init(void)
{
    /* the Latin font ships inside the app (app0:font.ttf on the Vita) instead of being compiled in */
#ifdef __vita__
    g_font_latin = (unsigned char *)read_file("app0:font.ttf", NULL);
#else
    g_font_latin = (unsigned char *)read_file("font.ttf", NULL);
    if (!g_font_latin) g_font_latin = (unsigned char *)read_file("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", NULL);
#endif
    if (!g_font_latin) g_font_latin = (unsigned char *)read_file(path("latin.ttf"), NULL);
    if (!g_font_latin) g_font_latin = (unsigned char *)read_file(path("font.ttf"), NULL);
    if (g_font_latin) stbtt_InitFont(&f_latin, g_font_latin, 0);
    long n; char *b = read_file(path("font.ttc"), &n);
    if (!b) b = read_file(path("font.ttf"), &n);
    if (b) has_cjk = stbtt_InitFont(&f_cjk, (unsigned char *)b, stbtt_GetFontOffsetForIndex((unsigned char *)b, 0));
    atlas_px = calloc(ATLAS * ATLAS, 4);
    glGenTextures(1, &atlas_tex); glBindTexture(GL_TEXTURE_2D, atlas_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ATLAS, ATLAS, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas_px);
}
static Glyph *glyph(int cp, int px)
{
    for (int i = 0; i < nglyphs; i++) if (glyphs[i].cp == cp && glyphs[i].px == px) return &glyphs[i];
    stbtt_fontinfo *f = &f_latin;
    if (!stbtt_FindGlyphIndex(&f_latin, cp) && has_cjk && stbtt_FindGlyphIndex(&f_cjk, cp)) f = &f_cjk;
    float sc = stbtt_ScaleForPixelHeight(f, (float)px);
    int adv, lsb, x0, y0, x1, y1;
    stbtt_GetCodepointHMetrics(f, cp, &adv, &lsb);
    stbtt_GetCodepointBitmapBox(f, cp, sc, sc, &x0, &y0, &x1, &y1);
    int w = x1 - x0 + 2, h = y1 - y0 + 2;
    if (ax + w >= ATLAS) { ax = 0; ay += arow; arow = 0; }
    if (ay + h >= ATLAS) { ax = ay = arow = 0; nglyphs = 0; atlas_gen++; memset(atlas_px, 0, ATLAS * ATLAS * 4); dirty_y0 = 0; dirty_y1 = ATLAS; }  /* full: start over */
    unsigned char *tmp = calloc(w * h, 1);
    stbtt_MakeCodepointBitmap(f, tmp + w + 1, w - 2, h - 2, w, sc, sc, cp);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        unsigned char *p = &atlas_px[((ay + y) * ATLAS + ax + x) * 4]; p[0] = p[1] = p[2] = 255; p[3] = tmp[y * w + x]; }
    free(tmp);
    if (nglyphs == capglyphs) { capglyphs = capglyphs ? capglyphs * 2 : 256; glyphs = realloc(glyphs, capglyphs * sizeof(Glyph)); }
    Glyph *g = &glyphs[nglyphs++];
    g->cp = cp; g->px = px; g->w = w; g->h = h; g->xoff = (float)x0 - 1; g->yoff = (float)y0 - 1; g->adv = adv * sc;
    g->u0 = (float)ax / ATLAS; g->v0 = (float)ay / ATLAS; g->u1 = (float)(ax + w) / ATLAS; g->v1 = (float)(ay + h) / ATLAS;
    ax += w; if (h > arow) arow = h; atlas_dirty = 1;
    if (ay < dirty_y0) dirty_y0 = ay; if (ay + h > dirty_y1) dirty_y1 = ay + h;
    return g;
}
static int utf8_next(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s; int c = *p;
    if (c < 0x80) { *s += 1; return c; }
    if ((c & 0xE0) == 0xC0) { *s += 2; return ((c & 31) << 6) | (p[1] & 63); }
    if ((c & 0xF0) == 0xE0) { *s += 3; return ((c & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63); }
    *s += 4; return ((c & 7) << 18) | ((p[1] & 63) << 12) | ((p[2] & 63) << 6) | (p[3] & 63);
}
static float text_w(const char *s, int px)
{
    float w = 0; while (*s) w += glyph(utf8_next(&s), px)->adv; return w;
}
static void text_upload(void)
{
    if (!atlas_dirty) return;
    q_flush(); glBindTexture(GL_TEXTURE_2D, atlas_tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ATLAS, ATLAS, GL_RGBA, GL_UNSIGNED_BYTE, atlas_px);
    atlas_dirty = 0; dirty_y0 = ATLAS; dirty_y1 = 0;
}
/* align: 0 left, 1 centre, 2 right. y = baseline */
static float text(const char *s, float x, float y, int px, unsigned col, int align)
{
    int gen;                                 /* make sure all glyphs of THIS string coexist, even if */
    do { gen = atlas_gen; const char *t = s; /* the atlas wraps/wipes partway through creating them   */
         while (*t) glyph(utf8_next(&t), px); } while (gen != atlas_gen);
    text_upload();
    float w = text_w(s, px);
    if (align == 1) x -= w / 2; else if (align == 2) x -= w;
    while (*s) {
        Glyph *g = glyph(utf8_next(&s), px);
        if (g->w > 2) q_quad4(atlas_tex, x + g->xoff, y + g->yoff, x + g->xoff + g->w, y + g->yoff + g->h,
                              g->u0, g->v0, g->u1, g->v1, col, col, col, col);
        x += g->adv;
    }
    return w;
}
static void text_glow(const char *s, float x, float y, int px, unsigned col, unsigned glow, int align)
{
    if (G4 || g_aero_now) {     /* light theme: a soft halo instead of a neon glow */
        unsigned halo = g_aero_now ? rgba(255, 255, 255, 190) : rgba(0, 0, 0, 170);
        text(s, x + 1.5f, y + 2, px, with_a(glow, 0.5f), align);
        for (int i = 0; i < 4; i++) text(s, x + (i & 1 ? 1.2f : -1.2f), y + (i & 2 ? 1.2f : -1.2f), px, halo, align);
        text(s, x, y, px, col, align);
        return;
    }
    for (int i = 0; i < 8; i++) {
        float a = i * PI / 4; text(s, x + cosf(a) * 2.5f, y + sinf(a) * 2.5f, px, glow, align);
    }
    text(s, x, y, px, col, align);
}
static void text_fit(const char *s, float x, float y, int px, unsigned col, float maxw)
{
    /* clip long titles with an ellipsis */
    if (text_w(s, px) <= maxw) { text(s, x, y, px, col, 0); return; }
    char buf[512]; int n = 0; const char *p = s; float w = text_w("...", px);
    while (*p && n < 500) {
        const char *q = p; int cp = utf8_next(&q); w += glyph(cp, px)->adv;
        if (w > maxw) break;
        memcpy(buf + n, p, q - p); n += (int)(q - p); p = q;
    }
    strcpy(buf + n, "..."); text(buf, x, y, px, col, 0);
}

/* ------------------------------------------------------------------ textures (DDS) */
static GLuint tex_white(void)
{
    GLuint t; unsigned px[4] = {0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return t;
}
static uint32_t rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
/* the data files are little-endian; a PowerPC Mac is big-endian, so numbers read straight from a file
   into memory are byte-swapped there */
#ifdef __BIG_ENDIAN__
static void swap32s(void *v, long n) { unsigned char *b = (unsigned char *)v, t; for (long i = 0; i < n; i++, b += 4) { t = b[0]; b[0] = b[3]; b[3] = t; t = b[1]; b[1] = b[2]; b[2] = t; } }
static void swap16s(void *v, long n) { unsigned char *b = (unsigned char *)v, t; for (long i = 0; i < n; i++, b += 2) { t = b[0]; b[0] = b[1]; b[1] = t; } }
#else
#define swap32s(v, n) ((void)0)
#define swap16s(v, n) ((void)0)
#endif
/* -> texture, *alpha = 1 if the texture has an alpha channel worth testing */
#ifdef A2_LOWSPEC
/* Heavily-compressed build (e.g. 600MHz ARMv6 + Adreno 200): that GPU has no S3TC, so DXT is
   decoded in software to RGBA, and every texture is capped small to save memory + bandwidth. */
#ifndef LOWSPEC_CAP
#define LOWSPEC_CAP 128        /* texture size cap; override at build (A5 uses 256) */
#endif
static void ls_dxt_colors(unsigned short c0, unsigned short c1, unsigned char col[4][4])
{
    unsigned char r0=(c0>>11)&31,g0=(c0>>5)&63,b0=c0&31, r1=(c1>>11)&31,g1=(c1>>5)&63,b1=c1&31;
    col[0][0]=r0<<3;col[0][1]=g0<<2;col[0][2]=b0<<3;col[0][3]=255;
    col[1][0]=r1<<3;col[1][1]=g1<<2;col[1][2]=b1<<3;col[1][3]=255;
    for(int i=0;i<3;i++){col[2][i]=(2*col[0][i]+col[1][i])/3;col[3][i]=(col[0][i]+2*col[1][i])/3;} col[2][3]=col[3][3]=255;
}
static unsigned char *ls_dxt_decode(const unsigned char *s, int w, int h, int dxt)   /* dxt=1/3/5 -> RGBA */
{
    unsigned char *out=malloc(w*h*4); if(!out) return NULL;
    int bw=(w+3)/4, bh=(h+3)/4, bs=(dxt==1)?8:16;
    for(int by=0;by<bh;by++) for(int bx=0;bx<bw;bx++){
        const unsigned char *blk=s+(by*bw+bx)*bs, *cb=blk+(dxt==1?0:8);
        unsigned short c0=cb[0]|(cb[1]<<8), c1=cb[2]|(cb[3]<<8); unsigned char col[4][4]; ls_dxt_colors(c0,c1,col);
        unsigned bits=cb[4]|(cb[5]<<8)|(cb[6]<<16)|(cb[7]<<24);
        for(int py=0;py<4;py++) for(int px=0;px<4;px++){ int x=bx*4+px,y=by*4+py; if(x>=w||y>=h) continue;
            int ci=(bits>>(2*(py*4+px)))&3; unsigned char *o=out+(y*w+x)*4; o[0]=col[ci][0];o[1]=col[ci][1];o[2]=col[ci][2];
            unsigned char a=255;
            if(dxt==5){ unsigned char a0=blk[0],a1=blk[1]; unsigned long long ab=0; for(int i=0;i<6;i++) ab|=(unsigned long long)blk[2+i]<<(8*i);
                int ai=(ab>>(3*(py*4+px)))&7; if(ai==0)a=a0; else if(ai==1)a=a1; else if(a0>a1)a=((8-ai)*a0+(ai-1)*a1)/7; else{ if(ai==6)a=0; else if(ai==7)a=255; else a=((6-ai)*a0+(ai-1)*a1)/5; } }
            else if(dxt==3){ int ai=py*4+px; a=((blk[ai/2]>>((ai&1)*4))&0xF)*17; }
            o[3]=a; }
    }
    return out;
}
/* box-downscale RGBA by an integer factor until it fits cap; always returns a fresh buffer */
static unsigned char *ls_shrink(const unsigned char *src, int w, int h, int cap, int *ow, int *oh)
{
    int f=1; while((w/f>cap || h/f>cap) && (w/f)>1 && (h/f)>1) f*=2;
    int nw=w/f, nh=h/f; if(nw<1)nw=1; if(nh<1)nh=1;
    unsigned char *o=malloc(nw*nh*4); if(!o){ *ow=w;*oh=h; unsigned char*c=malloc(w*h*4); memcpy(c,src,w*h*4); return c; }
    for(int y=0;y<nh;y++) for(int x=0;x<nw;x++){ int r=0,g=0,b=0,a=0,cnt=0;
        for(int dy=0;dy<f;dy++) for(int dx=0;dx<f;dx++){ int sx=x*f+dx, sy=y*f+dy; if(sx>=w||sy>=h) continue;
            const unsigned char *s=src+(sy*w+sx)*4; r+=s[0];g+=s[1];b+=s[2];a+=s[3];cnt++; }
        unsigned char *d=o+(y*nw+x)*4; d[0]=r/cnt;d[1]=g/cnt;d[2]=b/cnt;d[3]=a/cnt; }
    *ow=nw; *oh=nh; return o;
}
#endif

static GLuint load_dds(const char *file, int *alpha)
{
    long n; unsigned char *d = (unsigned char *)read_file(file, &n);
    *alpha = 0;
    if (!d || n < 128 || memcmp(d, "DDS ", 4)) { free(d); return 0; }
    int h = rd32(d + 12), w = rd32(d + 16), mips = rd32(d + 28); if (mips < 1) mips = 1;
    uint32_t pf_flags = rd32(d + 80), four = rd32(d + 84), bits = rd32(d + 88);
    GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    unsigned char *p = d + 128; int ok = 0, levels = 0;
    if (pf_flags & 4) {                                     /* FourCC: DXT1/3/5 */
        int dxtn = (four == 0x31545844) ? 1 : (four == 0x33545844) ? 3 : (four == 0x35545844) ? 5 : 0;
        if (!dxtn) { free(d); return 0; }
        *alpha = 1;
#ifdef A2_LOWSPEC
        /* no S3TC on this GPU: decode DXT in software, shrink, upload as RGBA */
        unsigned char *rgba = ls_dxt_decode(p, w, h, dxtn);
        if (rgba) { int ow, oh; unsigned char *sm = ls_shrink(rgba, w, h, LOWSPEC_CAP, &ow, &oh);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ow, oh, 0, GL_RGBA, GL_UNSIGNED_BYTE, sm);
            free(rgba); free(sm); levels = 1; ok = 1; }
#else
        GLenum fmt = dxtn == 1 ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT : dxtn == 3 ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
        int bs = dxtn == 1 ? 8 : 16;
        int ww = w, hh = h;
#ifdef __vita__
        /* half-size textures (a quarter of the memory) - frees room for effects */
        if (mips > 1 && w >= 256 && h >= 256) {
            p += ((ww + 3) / 4) * ((hh + 3) / 4) * bs; ww /= 2; hh /= 2; mips--;
        }
#endif
        for (int l = 0; l < mips && ww && hh; l++) {
            int sz = ((ww + 3) / 4) * ((hh + 3) / 4) * bs;
            if (p + sz > d + n) break;
            glCompressedTexImage2D(GL_TEXTURE_2D, l, fmt, ww, hh, 0, sz, p);
            p += sz; ww = ww > 1 ? ww / 2 : 1; hh = hh > 1 ? hh / 2 : 1; levels++;
            if (ww < 4 || hh < 4) break;                      /* tiny tails are not needed */
#ifdef __vita__
            break;                                            /* vitaGL: top level only */
#endif
        }
        ok = levels > 0;
#endif
    } else if (bits == 32 || bits == 24) {                  /* uncompressed BGR(A) */
        int bpp = bits / 8; unsigned char *rgba_ = malloc(w * h * 4);
        uint32_t amask = rd32(d + 104);
        for (int i = 0; i < w * h && p + i * bpp + bpp <= d + n; i++) {
            rgba_[i * 4] = p[i * bpp + 2]; rgba_[i * 4 + 1] = p[i * bpp + 1]; rgba_[i * 4 + 2] = p[i * bpp];
            rgba_[i * 4 + 3] = (bpp == 4 && amask) ? p[i * bpp + 3] : 255;
        }
#ifdef A2_LOWSPEC
        { int ow, oh; unsigned char *sm = ls_shrink(rgba_, w, h, LOWSPEC_CAP, &ow, &oh);
          glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ow, oh, 0, GL_RGBA, GL_UNSIGNED_BYTE, sm); free(sm); }
#else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba_);
#endif
        free(rgba_); levels = 1; ok = 1; *alpha = amask != 0;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
#ifndef __vita__
    glTexParameteri(GL_TEXTURE_2D, 0x813D /*GL_TEXTURE_MAX_LEVEL*/, levels - 1);
#endif
    free(d);
    if (!ok) { glDeleteTextures(1, &t); return 0; }
    return t;
}

/* ------------------------------------------------------------------ avatar (skinned, posed in code) */
typedef struct { GLuint tex, decal; int alpha, nv, ni, group; float *base, *v; unsigned char *bw; unsigned short *idx; unsigned char *col; } Part;
/* a group = one mesh file. slot -1 = always worn (face, hands); 0 hair, 1 top, 2 bottom, 3 shoes */
typedef struct { char file[64], label[96]; int slot, on; } Group;
static Group g_groups[96]; static int g_ngroups;
static char g_avdir[32] = "avatar_power/";      /* avatar_power/ or avatar_cool/ (old exports: avatar/) */
static int g_style;                            /* 0 powerful, 1 cool */
static int g_wear[4] = {-1, -1, -1, -1};            /* chosen group per slot */
static int g_ward_listed, g_ward_loaded, g_ward_found; static char g_ward_err[96];
#define PART_ON(pt) (g_groups[(pt)->group].on)
static Part *g_parts; static int g_nparts;
static float g_av_min[3] = {1e9f, 1e9f, 1e9f}, g_av_max[3] = {-1e9f, -1e9f, -1e9f};

#define MAXB 64
typedef struct { char name[40]; int parent; float lq[4], lr[9], lt[3]; float br[9], bt[3]; float wr[9], wt[3]; float sr[9], st[3]; } Bone;
static Bone g_bones[MAXB]; static int g_nb;
static int B_ROOT = -1, B_PELVIS = -1, B_SPINE = -1, B_SPINE1 = -1, B_NECK = -1, B_HEAD = -1,
           B_LUA = -1, B_RUA = -1, B_LFA = -1, B_RFA = -1, B_LTH = -1, B_RTH = -1, B_LCA = -1, B_RCA = -1, B_LCL = -1, B_RCL = -1;

static const char *path_av(const char *f) { static char b[96]; snprintf(b, sizeof b, "%s%s", g_avdir, f); return path(b); }
static void m3_quat(float *m, float x, float y, float z, float w)
{
    m[0] = 1 - 2 * (y * y + z * z); m[1] = 2 * (x * y - z * w); m[2] = 2 * (x * z + y * w);
    m[3] = 2 * (x * y + z * w); m[4] = 1 - 2 * (x * x + z * z); m[5] = 2 * (y * z - x * w);
    m[6] = 2 * (x * z - y * w); m[7] = 2 * (y * z + x * w); m[8] = 1 - 2 * (x * x + y * y);
}
static void m3_mul(float *r, const float *a, const float *b)     /* r = a*b (row-major 3x3) */
{
    float t[9];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
    memcpy(r, t, sizeof t);
}
static void m3_vec(float *r, const float *m, const float *v)
{
    float t[3] = {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2], m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
    memcpy(r, t, sizeof t);
}
static void m3_axis(float *m, float ax, float ay, float az, float a)   /* rotation about a unit axis */
{
    float c = cosf(a), s = sinf(a), t = 1 - c;
    m[0] = t * ax * ax + c; m[1] = t * ax * ay - s * az; m[2] = t * ax * az + s * ay;
    m[3] = t * ax * ay + s * az; m[4] = t * ay * ay + c; m[5] = t * ay * az - s * ax;
    m[6] = t * ax * az - s * ay; m[7] = t * ay * az + s * ax; m[8] = t * az * az + c;
}

static void load_skeleton(void)
{
    char *b = read_file(path_av("skeleton.txt"), NULL); if (!b) return;
    char *save = NULL;
    for (char *ln = strtok_r(b, "\r\n", &save); ln && g_nb < MAXB; ln = strtok_r(NULL, "\r\n", &save)) {
        Bone *bo = &g_bones[g_nb]; char *tab = strchr(ln, '\t'); if (!tab) continue;
        *tab = 0; snprintf(bo->name, sizeof bo->name, "%s", ln);
        float q[4], t[3];
        if (sscanf(tab + 1, "%d %f %f %f %f %f %f %f", &bo->parent, &q[0], &q[1], &q[2], &q[3], &t[0], &t[1], &t[2]) != 8) continue;
        m3_quat(bo->lr, q[0], q[1], q[2], q[3]); memcpy(bo->lq, q, 16); memcpy(bo->lt, t, sizeof t);
        if (bo->parent < 0 || bo->parent >= g_nb) { memcpy(bo->br, bo->lr, 36); memcpy(bo->bt, t, 12); bo->parent = -1; }
        else {
            Bone *p = &g_bones[bo->parent]; m3_mul(bo->br, p->br, bo->lr);
            m3_vec(bo->bt, p->br, t); for (int k = 0; k < 3; k++) bo->bt[k] += p->bt[k];
        }
        const char *n = bo->name; int i = g_nb;
        if (!strcmp(n, "Bip01")) B_ROOT = i; else if (!strcmp(n, "Bip01 Pelvis")) B_PELVIS = i;
        else if (!strcmp(n, "Bip01 Spine")) B_SPINE = i; else if (!strcmp(n, "Bip01 Spine1")) B_SPINE1 = i;
        else if (!strcmp(n, "Bip01 Neck")) B_NECK = i; else if (!strcmp(n, "Bip01 Head")) B_HEAD = i;
        else if (!strcmp(n, "Bip01 L UpperArm")) B_LUA = i; else if (!strcmp(n, "Bip01 R UpperArm")) B_RUA = i;
        else if (!strcmp(n, "Bip01 L Forearm")) B_LFA = i; else if (!strcmp(n, "Bip01 R Forearm")) B_RFA = i;
        else if (!strcmp(n, "Bip01 L Thigh")) B_LTH = i; else if (!strcmp(n, "Bip01 R Thigh")) B_RTH = i;
        else if (!strcmp(n, "Bip01 L Calf")) B_LCA = i; else if (!strcmp(n, "Bip01 R Calf")) B_RCA = i;
        else if (!strcmp(n, "Bip01 L Clavicle")) B_LCL = i; else if (!strcmp(n, "Bip01 R Clavicle")) B_RCL = i;
        g_nb++;
    }
    free(b);
}

static void arm_bases(void);
static int slot_of(const char *file)
{
    if (strstr(file, "_har_")) return 0; if (strstr(file, "_jak_")) return 1;
    if (strstr(file, "_pat_")) return 2; if (strstr(file, "_shs_")) return 3; return -1;
}
/* Vertex-cluster decimation: snap vertices to a coarse grid and merge each cell to one vertex, then
   rebuild triangles and drop the ones that collapse. Cuts the per-frame CPU skinning cost a lot for
   low-end hardware, at the cost of a blockier model. Compiled on all builds; CALLED only when the
   build is A2_LOWSPEC or the 'lowpoly' setting is on (opt-in on Vita to reduce dance lag). */
static int g_ls_vbefore, g_ls_vafter, g_lowpoly;   /* g_lowpoly: 0 off (full detail), 1..3 = stronger */
static void decimate_part(Part *pt)
{
    if (pt->nv < 96) { g_ls_vbefore += pt->nv; g_ls_vafter += pt->nv; return; }
    g_ls_vbefore += pt->nv;
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    for (int i = 0; i < pt->nv; i++) { float *q = pt->base + i * 8; for (int k = 0; k < 3; k++) { if (q[k] < mn[k]) mn[k] = q[k]; if (q[k] > mx[k]) mx[k] = q[k]; } }
    float dim = mx[0] - mn[0]; if (mx[1] - mn[1] > dim) dim = mx[1] - mn[1]; if (mx[2] - mn[2] > dim) dim = mx[2] - mn[2];
    if (dim <= 1e-6f) { g_ls_vafter += pt->nv; return; }
    /* higher K = finer grid = more detail kept. LOWSPEC (3DS/old Android) is aggressive; the Vita
       'lowpoly' levels are gentler so the model stays smooth while skinning gets cheaper. */
#ifdef A2_LOWSPEC
    int K = 20;
#else
    int K = g_lowpoly >= 3 ? 24 : g_lowpoly == 2 ? 30 : 38;    /* 1 light, 2 medium, 3 strong */
#endif
    float cell = dim / K;                          /* ~K cells across the largest axis */
    int gx = (int)((mx[0] - mn[0]) / cell) + 2, gy = (int)((mx[1] - mn[1]) / cell) + 2, gz = (int)((mx[2] - mn[2]) / cell) + 2;
    long cells = (long)gx * gy * gz; if (cells > 400000) { g_ls_vafter += pt->nv; return; }
    int *grid = malloc(cells * sizeof(int)); for (long i = 0; i < cells; i++) grid[i] = -1;
    int *remap = malloc(pt->nv * sizeof(int));
    float *nb = malloc(pt->nv * 32); unsigned char *nbw = malloc(pt->nv * 8); int nn = 0;
    for (int i = 0; i < pt->nv; i++) { float *q = pt->base + i * 8;
        int cx = (int)((q[0] - mn[0]) / cell), cy = (int)((q[1] - mn[1]) / cell), cz = (int)((q[2] - mn[2]) / cell);
        long key = ((long)cx * gy + cy) * gz + cz;
        if (grid[key] < 0) { grid[key] = nn; memcpy(nb + nn * 8, q, 32); memcpy(nbw + nn * 8, pt->bw + i * 8, 8); remap[i] = nn++; }
        else remap[i] = grid[key];
    }
    unsigned short *ni2 = malloc(pt->ni * 2); int nc = 0;
    for (int t = 0; t + 2 < pt->ni; t += 3) { int a = remap[pt->idx[t]], b = remap[pt->idx[t + 1]], c = remap[pt->idx[t + 2]];
        if (a != b && b != c && a != c) { ni2[nc++] = a; ni2[nc++] = b; ni2[nc++] = c; } }
    if (nn < pt->nv && nc > 0) {
        free(pt->base); free(pt->bw); free(pt->idx); free(pt->v); free(pt->col);
        pt->base = nb; pt->bw = nbw; pt->idx = ni2;
        pt->v = malloc(nn * 32); memcpy(pt->v, pt->base, nn * 32); pt->col = malloc(nn * 4);
        pt->nv = nn; pt->ni = nc;
    } else { free(nb); free(nbw); free(ni2); }
    free(grid); free(remap);
    g_ls_vafter += pt->nv;
}

static int load_mesh_file(const char *ln, int slot, const char *label, int bounds)
{
    for (int g = 0; g < g_ngroups; g++) if (!strcmp(g_groups[g].file, ln)) return g;
    if (g_ngroups >= 96) return -1;
    int grp = g_ngroups;
    {
        char rel[300]; snprintf(rel, sizeof rel, "%s%s", g_avdir, ln);
        long n; unsigned char *d = (unsigned char *)read_file(path(rel), &n);
        if (!d || n < 8 || (memcmp(d, "A2M1", 4) && memcmp(d, "A2M2", 4) && memcmp(d, "A2M3", 4))) { free(d); return -1; }
        int ver = d[3] - '0', skinned = ver >= 2, stride = skinned ? 40 : 32;
        unsigned char *p = d + 4; int ns = rd32(p); p += 4;
        for (int s = 0; s < ns && p < d + n; s++) {
            int tl = rd32(p); p += 4; char tname[260] = {0}; memcpy(tname, p, tl < 250 ? tl : 250); p += tl;
            char dname[260] = {0};
            if (ver >= 3) { int dl = rd32(p); p += 4; memcpy(dname, p, dl < 250 ? dl : 250); p += dl; }
            int nv = rd32(p), ni = rd32(p + 4); p += 8;
            if (nv <= 0 || nv > 65535 || ni <= 0 || p + (long)nv * stride + ni * 2 > d + n) break;   /* damaged file */
            g_parts = realloc(g_parts, (g_nparts + 1) * sizeof(Part)); Part *pt = &g_parts[g_nparts++];
            pt->nv = nv; pt->ni = ni; pt->group = grp;
            pt->base = malloc(nv * 32); pt->v = malloc(nv * 32); pt->bw = calloc(nv, 8);
            for (int i = 0; i < nv; i++) {
                memcpy(pt->base + i * 8, p + i * stride, 32);
                if (skinned) memcpy(pt->bw + i * 8, p + i * stride + 32, 8); else pt->bw[i * 8 + 4] = 255;
            }
            swap32s(pt->base, (long)nv * 8);
            /* a part that is not skinned and sits around the origin is stored in head-bone space
               (the game attaches faces to the head): place it on the head and let it follow the head */
            if (B_HEAD >= 0) {
                int rigid = 1; float r2 = 0;
                for (int i = 0; i < nv && rigid; i++) {
                    unsigned char *w = pt->bw + i * 8;
                    if (w[0] != 0 || w[4] != 255) rigid = 0;
                    float *q = pt->base + i * 8; float d = q[0] * q[0] + q[1] * q[1] + q[2] * q[2]; if (d > r2) r2 = d;
                }
                if (rigid && r2 < 4.0f * 4.0f) {
                    Bone *hb = &g_bones[B_HEAD];
                    for (int i = 0; i < nv; i++) {
                        float *q = pt->base + i * 8, t[3];
                        m3_vec(t, hb->br, q); for (int k = 0; k < 3; k++) q[k] = t[k] + hb->bt[k];
                        m3_vec(t, hb->br, q + 3); memcpy(q + 3, t, 12);
                        pt->bw[i * 8] = (unsigned char)B_HEAD;
                    }
                }
            }
            memcpy(pt->v, pt->base, nv * 32); p += nv * stride;
            pt->idx = malloc(ni * 2); memcpy(pt->idx, p, ni * 2); swap16s(pt->idx, ni); p += ni * 2;
            pt->col = malloc(nv * 4);
            if (bounds) for (int i = 0; i < nv; i++) for (int k = 0; k < 3; k++) {
                float c = pt->base[i * 8 + k];
                if (c < g_av_min[k]) g_av_min[k] = c; if (c > g_av_max[k]) g_av_max[k] = c; }
#ifdef A2_LOWSPEC
            decimate_part(pt);                              /* low-spec builds always decimate */
#else
            if (g_lowpoly) decimate_part(pt);               /* Vita: opt-in via the 'lowpoly' setting */
#endif
            char tf[300]; snprintf(tf, sizeof tf, "%s%s.dds", g_avdir, tname);
            pt->tex = load_dds(path(tf), &pt->alpha);
            if (!pt->tex) pt->tex = g_white;
            pt->decal = 0;
            if (dname[0]) { int da; char df[300]; snprintf(df, sizeof df, "%s%s.dds", g_avdir, dname); pt->decal = load_dds(path(df), &da); }
            /* only hair (and lashes) use the texture's alpha as a cut-out; on faces, skin and clothes the
               alpha channel holds other data (gloss masks) and would punch holes in the model */
            pt->alpha = pt->alpha && (strstr(tname, "har") || strstr(tname, "eye") || strstr(tname, "lash"));
        }
        free(d);
    }
    Group *g = &g_groups[g_ngroups++];
    snprintf(g->file, sizeof g->file, "%s", ln);
    if (label && *label) snprintf(g->label, sizeof g->label, "%s", label);
    else {                                              /* "msexy_har_0069.a2m" -> "HAR_0069" */
        const char *u = strchr(ln, '_'); snprintf(g->label, sizeof g->label, "%s", u ? u + 1 : ln);
        char *dot = strrchr(g->label, '.'); if (dot) *dot = 0;
        for (char *c = g->label; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
    }
    g->slot = slot; g->on = slot < 0;
    return grp;
}

static void wear(int slot, int grp)
{
    for (int g = 0; g < g_ngroups; g++) if (g_groups[g].slot == slot) g_groups[g].on = 0;
    if (grp >= 0 && grp < g_ngroups) { g_groups[grp].on = 1; g_wear[slot] = grp; }
}

static int g_cool_missing;
static void pick_avdir(void)
{
    snprintf(g_avdir, sizeof g_avdir, "%s", g_style ? "avatar_cool/" : "avatar_power/");
    FILE *f = fopen(path_av("avatar.txt"), "rb");
    if (f) { fclose(f); return; }
    if (g_style) { g_style = 0; g_cool_missing = 1; pick_avdir(); return; }   /* no Cool export yet: stay Powerful */
    snprintf(g_avdir, sizeof g_avdir, "avatar/");
}
/* free the current avatar (switching style) */
static void unload_avatar(void)
{
    for (int p = 0; p < g_nparts; p++) {
        Part *pt = &g_parts[p];
        if (pt->tex && pt->tex != g_white) glDeleteTextures(1, &pt->tex);
        if (pt->decal) glDeleteTextures(1, &pt->decal);
        free(pt->base); free(pt->v); free(pt->bw); free(pt->idx); free(pt->col);
    }
    free(g_parts); g_parts = NULL; g_nparts = 0; g_ngroups = 0; g_nb = 0;
    for (int i = 0; i < 4; i++) g_wear[i] = -1;
    for (int k = 0; k < 3; k++) { g_av_min[k] = 1e9f; g_av_max[k] = -1e9f; }
    B_ROOT = B_PELVIS = B_SPINE = B_SPINE1 = B_NECK = B_HEAD = B_LUA = B_RUA = B_LFA = B_RFA = B_LTH = B_RTH = B_LCA = B_RCA = B_LCL = B_RCL = -1;
}
static void load_avatar(void)
{
    pick_avdir();
    load_skeleton(); arm_bases();
    char *list = read_file(path_av("avatar.txt"), NULL);
    if (!list) return;
    char *save = NULL;
    for (char *ln = strtok_r(list, "\r\n", &save); ln; ln = strtok_r(NULL, "\r\n", &save)) {
        int sl = slot_of(ln), g = load_mesh_file(ln, sl, NULL, 1);
        if (g >= 0 && sl >= 0) wear(sl, g);
    }
    free(list);
    /* the wardrobe: other pieces exported from your install (slot, file, name) */
    char *wl = read_file(path_av("wardrobe.txt"), NULL);
    g_ward_found = wl != NULL;
    if (wl) {
        save = NULL;
        for (char *ln = strtok_r(wl, "\r\n", &save); ln; ln = strtok_r(NULL, "\r\n", &save)) {
            /* line: game slot (6 hair, 3 top, 2 bottoms, 5 shoes) <tab> item code <tab> mesh file */
            char *code = strchr(ln, '\t'); if (!code) continue; *code++ = 0;
            char *f = strchr(code, '\t'); if (!f) continue; *f++ = 0;
            int gs = atoi(ln), sl = gs == 6 ? 0 : gs == 3 ? 1 : gs == 2 ? 2 : gs == 5 ? 3 : -1;
            if (sl < 0) continue;
            g_ward_listed++;
            int g = load_mesh_file(f, sl, code, 0);
            if (g >= 0) { g_ward_loaded++; snprintf(g_groups[g].label, sizeof g_groups[g].label, "%s", code); }
            else snprintf(g_ward_err, sizeof g_ward_err, "could not load %s", f);
        }
        free(wl);
    }
#ifdef A2_LOWSPEC
    fprintf(stderr, "LOWSPEC decimation: %d -> %d avatar vertices (%.0f%% of original)\n", g_ls_vbefore, g_ls_vafter, g_ls_vbefore?100.0*g_ls_vafter/g_ls_vbefore:100.0);
#endif
}

/* ---- dancing: every pose is built from small world-space rotations on top of the bind pose.
   Axes of the model: +Y up, +X the character's left, -Z the front. */
typedef struct { float rot[MAXB][4]; float drop, sway; } Pose;   /* per bone: axis xyz + angle */
static void pose_set(Pose *p, int b, float ax, float ay, float az, float a)
{ if (b >= 0) { p->rot[b][0] = ax; p->rot[b][1] = ay; p->rot[b][2] = az; p->rot[b][3] = a; } }

/* arms come down from the T-pose: about Z for left/right, about X for forward/back */
/* the bind pose's arms already slope down a little: angles below are absolute (0 = level, PI/2 = hanging) */
static float g_arm_base_l, g_arm_base_r;
static void arm_bases(void)
{
    if (B_LUA >= 0 && B_LFA >= 0) { float *a = g_bones[B_LUA].bt, *b = g_bones[B_LFA].bt; g_arm_base_l = atan2f(a[1] - b[1], fabsf(b[0] - a[0])); }
    if (B_RUA >= 0 && B_RFA >= 0) { float *a = g_bones[B_RUA].bt, *b = g_bones[B_RFA].bt; g_arm_base_r = atan2f(a[1] - b[1], fabsf(b[0] - a[0])); }
}
static void arms(Pose *p, float l_down, float r_down, float l_fwd, float r_fwd, float l_elbow, float r_elbow)
{
    /* one rotation per upper arm: about the front axis (down/up), tilted toward the side axis (swing forward) */
    float lz = cosf(l_fwd), lx = sinf(l_fwd), rz = cosf(r_fwd), rx = sinf(r_fwd);
    pose_set(p, B_LUA, lx, 0, -lz, l_down - g_arm_base_l);
    pose_set(p, B_RUA, rx, 0, rz, r_down - g_arm_base_r);
    pose_set(p, B_LFA, 1, 0, 0, l_elbow);          /* elbows bend toward the front */
    pose_set(p, B_RFA, 1, 0, 0, r_elbow);
}

static void make_pose(Pose *p, float beat, int move, float amt)
{
    memset(p, 0, sizeof *p);
    float ph = beat - floorf(beat), b2 = fmodf(beat, 2.0f) / 2.0f;
    float bounce = 0.5f - 0.5f * cosf(ph * 2 * PI);              /* down on every beat */
    float sw = sinf(b2 * 2 * PI);                                   /* side to side over two beats */
    float down = 1.40f;                                             /* ~80 deg below level: relaxed arms */
    switch (move) {
    default:   /* idle: breathing, small sway */
        arms(p, down, down, 0.10f, 0.10f, 0.25f, 0.25f);
        pose_set(p, B_SPINE, 0, 0, 1, sinf(beat * 0.5f) * 0.03f);
        p->drop = 0.02f * bounce; break;
    case 1:    /* groove: knees bounce, shoulders and hips counter-sway, arms swing */
        arms(p, down - 0.15f * sw, down + 0.15f * sw, 0.35f + 0.25f * sw, 0.35f - 0.25f * sw, 0.9f, 0.9f);
        pose_set(p, B_SPINE, 0, 1, 0, sw * 0.18f);
        pose_set(p, B_HEAD, 1, 0, 0, bounce * 0.12f);
        p->drop = 0.07f * bounce * amt; p->sway = sw * 0.04f; break;
    case 2:    /* pump: alternate fists up on each beat */
        { int side = ((int)beat) & 1; float up = 0.6f + 0.9f * (1 - bounce);
          arms(p, side ? down - up : down - 0.1f, side ? down - 0.1f : down - up, 0.5f, 0.5f, side ? 1.6f : 0.7f, side ? 0.7f : 1.6f); }
        pose_set(p, B_SPINE, 0, 0, 1, sw * 0.08f);
        pose_set(p, B_HEAD, 1, 0, 0, bounce * 0.15f);
        p->drop = 0.06f * bounce; break;
    case 3:    /* wave: arms high, swaying overhead */
        arms(p, -0.75f + 0.25f * sw, -0.75f - 0.25f * sw, 0.15f, 0.15f, 0.35f, 0.35f);
        pose_set(p, B_SPINE, 0, 0, 1, sw * 0.12f);
        p->drop = 0.05f * bounce; p->sway = sw * 0.06f; break;
    case 4:    /* point: right arm points out on 1 and 3, left on the hip */
        { float hit = expf(-ph * 5) * (((int)beat & 1) ? 0 : 1);
          arms(p, down - 0.15f, 0.05f - 0.25f * hit, 0.6f, 0.9f, 1.5f, 0.1f); }
        pose_set(p, B_SPINE, 0, 1, 0, -0.2f);
        pose_set(p, B_HEAD, 0, 1, 0, -0.3f);
        p->drop = 0.04f * bounce; break;
    }
    /* everyone grooves a little: eased side sway of the torso and a head bob */
    if (move) {
        float e = sinf(beat * PI);                              /* -1..1 once per two beats, smooth */
        if (p->rot[B_SPINE1 >= 0 ? B_SPINE1 : 0][3] == 0) pose_set(p, B_SPINE1, 0, 0, 1, e * 0.06f);
        if (p->rot[B_NECK >= 0 ? B_NECK : 0][3] == 0) pose_set(p, B_NECK, 1, 0, 0, 0.05f + 0.06f * bounce);
        p->sway += e * 0.015f;
    }
    /* knees follow the drop */
    float k = p->drop * 4.0f;
    pose_set(p, B_LTH, 1, 0, 0, -k * 0.8f); pose_set(p, B_RTH, 1, 0, 0, -k * 0.8f);
    pose_set(p, B_LCA, 1, 0, 0, k * 1.5f);  pose_set(p, B_RCA, 1, 0, 0, k * 1.5f);
}

static void pose_blend(Pose *o, const Pose *a, const Pose *b, float t)
{
    for (int i = 0; i < MAXB; i++) {
        /* blend axis-angle as scaled axes (fine for the small/moderate angles used here) */
        float va[3], vb[3];
        for (int k = 0; k < 3; k++) { va[k] = a->rot[i][k] * a->rot[i][3]; vb[k] = b->rot[i][k] * b->rot[i][3]; }
        float v[3]; for (int k = 0; k < 3; k++) v[k] = lerpf(va[k], vb[k], t);
        float ang = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (ang < 1e-6f) { memset(o->rot[i], 0, 16); continue; }
        o->rot[i][0] = v[0] / ang; o->rot[i][1] = v[1] / ang; o->rot[i][2] = v[2] / ang; o->rot[i][3] = ang;
    }
    o->drop = lerpf(a->drop, b->drop, t); o->sway = lerpf(a->sway, b->sway, t);
}

static void apply_pose(const Pose *ps, float height)
{
    for (int i = 0; i < g_nb; i++) {
        Bone *b = &g_bones[i];
        float wr[9], wt[3];
        if (b->parent < 0) { memcpy(wr, b->lr, 36); memcpy(wt, b->lt, 12); }
        else { Bone *p = &g_bones[b->parent]; m3_mul(wr, p->wr, b->lr); m3_vec(wt, p->wr, b->lt); for (int k = 0; k < 3; k++) wt[k] += p->wt[k]; }
        if (ps->rot[i][3] != 0) { float d[9]; m3_axis(d, ps->rot[i][0], ps->rot[i][1], ps->rot[i][2], ps->rot[i][3]); m3_mul(wr, d, wr); }
        if (i == B_ROOT) { wt[1] -= ps->drop * height; wt[0] += ps->sway * height; }
        memcpy(b->wr, wr, 36); memcpy(b->wt, wt, 12);
        /* skin matrix = world * inverse(bind):  R = Wr * Br^T,  T = Wt - R * Bt */
        float bt[9] = {b->br[0], b->br[3], b->br[6], b->br[1], b->br[4], b->br[7], b->br[2], b->br[5], b->br[8]};
        m3_mul(b->sr, wr, bt); float rb[3]; m3_vec(rb, b->sr, b->bt);
        for (int k = 0; k < 3; k++) b->st[k] = wt[k] - rb[k];
    }
}


/* ---- real dance clips: the game's own .xsm motions, exported from YOUR install into dances/.
   Each clip holds per-bone local rotation keys (and root position keys) in the same space as the
   skeleton, so a pose is simply: local = clip (or the clip's rest pose), world = parent * local. */
typedef struct { int nk; float *k; } Track;           /* rotations: x y z w t ; positions: x y z t */
typedef struct { float dur; Track rot[MAXB], pos[MAXB]; float prot[MAXB][4], ppos[MAXB][3]; unsigned char has[MAXB]; } Clip;
static Clip *g_clips; static int g_nclips;

static int bone_index(const char *name) { for (int i = 0; i < g_nb; i++) if (!strcmp(g_bones[i].name, name)) return i; return -1; }

/* A2D1 (written by export_for_vita.py): f32 duration, u32 tracks; per track: name, rot keys (t x y z w),
   position keys (t x y z) */
static int load_a2d(const char *file, Clip *c)
{
    long n; unsigned char *d = (unsigned char *)read_file(file, &n);
    if (!d || n < 12 || memcmp(d, "A2D1", 4)) { free(d); return 0; }
    memset(c, 0, sizeof *c);
    memcpy(&c->dur, d + 4, 4); swap32s(&c->dur, 1); int nt = rd32(d + 8); long p = 12;
    for (int i = 0; i < nt && p + 4 <= n; i++) {
        int ln = rd32(d + p); char name[64] = {0}; memcpy(name, d + p + 4, ln < 63 ? ln : 63); p += 4 + ln;
        int nr = rd32(d + p); p += 4; long rp = p; p += 20L * nr;
        int np = rd32(d + p); p += 4; long pp = p; p += 16L * np;
        if (p > n) break;
        int b = bone_index(name); if (b < 0) continue;
        c->has[b] = 1;
        if (nr) { c->rot[b].nk = nr; c->rot[b].k = malloc(nr * 20); memcpy(c->rot[b].k, d + rp, nr * 20); swap32s(c->rot[b].k, (long)nr * 5); memcpy(c->prot[b], c->rot[b].k + 1, 16); }
        else memcpy(c->prot[b], g_bones[b].lq, 16);
        if (np) { c->pos[b].nk = np; c->pos[b].k = malloc(np * 16); memcpy(c->pos[b].k, d + pp, np * 16); swap32s(c->pos[b].k, (long)np * 4); memcpy(c->ppos[b], c->pos[b].k + 1, 12); }
        else memcpy(c->ppos[b], g_bones[b].lt, 12);
    }
    free(d);
    return c->dur > 0.2f;
}

/* dance moves load a few per frame after the title is up, so start-up is instant even with
   hundreds of moves on the memory card; at most MAXCLIPS are used */
#define MAXCLIPS 150
static char **g_dance_names; static int g_ndance_names, g_dance_next;
static const char *g_dancedir = "dances";
static void load_dances(void)
{
    char *list = NULL;
    g_dancedir = "dances";
    if (g_style && (list = read_file(path("dances_cool.txt"), NULL))) g_dancedir = "dances_cool";   /* Cool style's own moves */
    if (!list) list = read_file(path("dances.txt"), NULL);
    if (!list || !g_nb) { free(list); return; }
    char *save = NULL;
    for (char *ln = strtok_r(list, "\r\n", &save); ln && g_ndance_names < MAXCLIPS; ln = strtok_r(NULL, "\r\n", &save)) {
        char *tab = strchr(ln, '\t'); if (tab) *tab = 0;
        if (!*ln) continue;
        g_dance_names = realloc(g_dance_names, (g_ndance_names + 1) * sizeof(char *));
        g_dance_names[g_ndance_names++] = strdup(ln);
    }
    free(list);
    g_clips = calloc(g_ndance_names ? g_ndance_names : 1, sizeof(Clip));
}
static void reset_dances(void)
{
    for (int c = 0; c < g_nclips; c++) for (int b = 0; b < MAXB; b++) { free(g_clips[c].rot[b].k); free(g_clips[c].pos[b].k); }
    free(g_clips); g_clips = NULL;
    for (int i = 0; i < g_ndance_names; i++) free(g_dance_names[i]);
    free(g_dance_names); g_dance_names = NULL; g_ndance_names = 0;
    g_nclips = 0; g_dance_next = 0;
    load_dances();
}
static void load_dances_step(int n)
{
    while (n-- > 0 && g_dance_next < g_ndance_names) {
        char rel[300]; snprintf(rel, sizeof rel, "%s/%s.a2d", g_dancedir, g_dance_names[g_dance_next++]);
        if (load_a2d(path(rel), &g_clips[g_nclips])) g_nclips++;
    }
}

static void qnorm(float *q) { float l = sqrtf(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]) + 1e-9f; for (int i = 0; i < 4; i++) q[i] /= l; }
static void qlerp(float *o, const float *a, const float *b, float t)          /* shortest-path nlerp */
{
    float dot = a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3], sg = dot < 0 ? -1.0f : 1.0f;
    for (int i = 0; i < 4; i++) o[i] = a[i] * (1 - t) + b[i] * sg * t;
    qnorm(o);
}
/* local rotation (quat) and position of every bone at time t of a clip */
static void clip_sample(const Clip *c, float t, float q[MAXB][4], float pp[MAXB][3])
{
    for (int b = 0; b < g_nb; b++) {
        Bone *bo = &g_bones[b];
        /* rest: the bone's bind local transform */
        memcpy(q[b], bo->lq, 16); memcpy(pp[b], bo->lt, 12);
        if (!c->has[b]) continue;
        memcpy(q[b], c->prot[b], 16); memcpy(pp[b], c->ppos[b], 12);
        const Track *r = &c->rot[b];
        if (r->nk) {
            const float *k = r->k; int i = 0;
            while (i + 1 < r->nk && k[(i + 1) * 5] <= t) i++;
            if (i + 1 < r->nk) { float t0 = k[i*5], t1 = k[(i+1)*5]; qlerp(q[b], k + i*5 + 1, k + (i+1)*5 + 1, clampf((t - t0) / (t1 - t0 + 1e-6f), 0, 1)); }
            else { memcpy(q[b], k + i*5 + 1, 16); }
        }
        const Track *ps = &c->pos[b];
        if (ps->nk) {
            const float *k = ps->k; int i = 0;
            while (i + 1 < ps->nk && k[(i + 1) * 4] <= t) i++;
            if (i + 1 < ps->nk) { float t0 = k[i*4], t1 = k[(i+1)*4], u = clampf((t - t0) / (t1 - t0 + 1e-6f), 0, 1);
                for (int j = 0; j < 3; j++) pp[b][j] = lerpf(k[i*4+1+j], k[(i+1)*4+1+j], u); }
            else memcpy(pp[b], k + i*4 + 1, 12);
        }
    }
}

/* clip-driven pose: blend two clips, keep the dancer centred on the stage */
static void apply_clip_pose(int ca, float ta, int cb, float tb, float blend)
{
    static float qa[MAXB][4], pa[MAXB][3], qb[MAXB][4], pb[MAXB][3];
    clip_sample(&g_clips[ca], ta, qa, pa);
    if (blend > 0) clip_sample(&g_clips[cb], tb, qb, pb);
    for (int i = 0; i < g_nb; i++) {
        Bone *b = &g_bones[i];
        float q[4], t[3];
        if (blend > 0) { qlerp(q, qa[i], qb[i], blend); for (int k = 0; k < 3; k++) t[k] = lerpf(pa[i][k], pb[i][k], blend); }
        else { memcpy(q, qa[i], 16); memcpy(t, pa[i], 12); }
        if (i == B_ROOT) { t[0] = b->lt[0] + (t[0] - b->lt[0]) * 0.15f; t[2] = b->lt[2] + (t[2] - b->lt[2]) * 0.15f; }  /* travel kept small */
        float lr[9], wr[9], wt[3]; m3_quat(lr, q[0], q[1], q[2], q[3]);
        if (b->parent < 0) { memcpy(wr, lr, 36); memcpy(wt, t, 12); }
        else { Bone *p = &g_bones[b->parent]; m3_mul(wr, p->wr, lr); m3_vec(wt, p->wr, t); for (int k = 0; k < 3; k++) wt[k] += p->wt[k]; }
        memcpy(b->wr, wr, 36); memcpy(b->wt, wt, 12);
        float bt[9] = {b->br[0], b->br[3], b->br[6], b->br[1], b->br[4], b->br[7], b->br[2], b->br[5], b->br[8]};
        m3_mul(b->sr, wr, bt); float rb[3]; m3_vec(rb, b->sr, b->bt);
        for (int k = 0; k < 3; k++) b->st[k] = wt[k] - rb[k];
    }
}

/* CPU skinning + per-vertex lighting (key + fill + rim); the GPU only textures */
static int g_av_mode, g_cel = 1;   /* toon/cel shading on the player */
static int g_outline = 0;          /* inverted-hull toon outline: off by default (toon shading stays) */
static int g_perf_starved;         /* AUTO res is at its floor and still under target: drop extra passes */
static float g_sk_sx, g_sk_sy;     /* smoothed sway of the dancer (body-heights) for the tracking camera */
static int g_tint; static float g_place_z, g_place_s = 1;
static M4 g_player_mvp; static int g_player_mvp_ok;
static void skin_and_light(float yaw)
{
    int still = g_av_mode == 1;
    float c = cosf(yaw), s = sinf(yaw);
    float key[3] = {-0.45f, 0.62f, 0.64f}, fill[3] = {0.7f, 0.15f, 0.6f};      /* model faces -Z, camera on that side */
    float mnx = 1e9f, mxx = -1e9f, mny = 1e9f, mxy = -1e9f;                     /* live skinned bounds -> camera track */
    for (int p = 0; p < g_nparts; p++) {
        Part *pt = &g_parts[p]; if (!PART_ON(pt)) continue;
        for (int i = 0; i < pt->nv; i++) {
            const float *src = pt->base + i * 8; float *dst = pt->v + i * 8;
            float P[3] = {0, 0, 0}, N[3] = {0, 0, 0};
            if (g_nb && !still) for (int k = 0; k < 4; k++) {
                int w = pt->bw[i * 8 + 4 + k]; if (!w) continue;
                int bi = pt->bw[i * 8 + k]; if (bi >= g_nb) continue;
                Bone *b = &g_bones[bi]; float fw = w / 255.0f, tp[3], tn[3];
                m3_vec(tp, b->sr, src); m3_vec(tn, b->sr, src + 3);
                for (int q = 0; q < 3; q++) { P[q] += (tp[q] + b->st[q]) * fw; N[q] += tn[q] * fw; }
            }
            else { memcpy(P, src, 12); memcpy(N, src + 3, 12); }
            /* safety: a vertex thrown far away means bad skinning data - keep it at its bind position */
            if (!(fabsf(P[0] - src[0]) < 1e4f && fabsf(P[1] - src[1]) < 1e4f && fabsf(P[2] - src[2]) < 1e4f)) { memcpy(P, src, 12); memcpy(N, src + 3, 12); }
            dst[0] = P[0]; dst[1] = P[1]; dst[2] = P[2];
            if (P[0] < mnx) mnx = P[0]; if (P[0] > mxx) mxx = P[0];
            if (P[1] < mny) mny = P[1]; if (P[1] > mxy) mxy = P[1];
            float l = sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]) + 1e-6f;
            float nx = N[0] / l, ny = N[1] / l, nz = N[2] / l;
            dst[3] = nx; dst[4] = ny; dst[5] = nz;                   /* keep the skinned normal (outline hull uses it) */
            float rx = nx * c - nz * s, rz = nx * s + nz * c;        /* into the view's yaw */
            float kd = rx * key[0] + ny * key[1] - rz * key[2], f = rx * fill[0] + ny * fill[1] - rz * fill[2];
            kd = clampf((kd + 0.3f) / 1.3f, 0, 1); f = clampf(f * 0.5f + 0.5f, 0, 1);
            float e = clampf(1 - fabsf(rz), 0, 1);
            float rim, L;
            if (g_cel && !g_tint) {        /* TOON: snap the key light into a few flat bands (ToonRamp shape) */
                float band = kd < 0.30f ? 0.78f : kd < 0.62f ? 0.90f : 1.0f;
                /* glossy hotspot = kd^11, built from multiplies (no powf) so it adds no real cost */
                float k = clampf(kd, 0, 1), k2 = k * k, k4 = k2 * k2;
                float spec = g_perf_starved ? 0 : (k4 * k4 * k2 * k) * 0.40f;
                float ao = 0.90f + 0.10f * clampf(ny * 0.5f + 0.5f, 0, 1);  /* soft AO: downward faces a touch darker */
                L = (band + 0.08f * f) * ao + spec;
                rim = e * e * 0.60f;       /* anime edge light, power-2 via multiply (NO powf -> lighter than before) */
            } else { L = 0.34f + 0.60f * kd + 0.16f * f; rim = e * e * e * 0.35f; }  /* realistic rim, power-3 via multiply */
            if (g_tint) {          /* backup crew: dark bodies lit by a neon rim, so the player stays the star */
                float rr = rim * 4.0f;
                pt->col[i * 4] = (unsigned char)clampf(L * 28 + rr * 50, 0, 255);
                pt->col[i * 4 + 1] = (unsigned char)clampf(L * 60 + rr * 255, 0, 255);
                pt->col[i * 4 + 2] = (unsigned char)clampf(L * 50 + rr * 140, 0, 255);
            } else {
            pt->col[i * 4] = (unsigned char)clampf((L + rim * 0.55f) * 236, 0, 255);
            pt->col[i * 4 + 1] = (unsigned char)clampf((L + rim * 0.85f) * 240, 0, 255);
            pt->col[i * 4 + 2] = (unsigned char)clampf((L + rim * 1.0f) * 240, 0, 255);
            }
            pt->col[i * 4 + 3] = 255;
        }
    }
    if (!g_tint && mxx > mnx) {                       /* follow the player's sway, in body-heights */
        float hgt = g_av_max[1] - g_av_min[1]; if (hgt < 1e-3f) hgt = 1;
        float sx = ((mnx + mxx) * 0.5f - (g_av_min[0] + g_av_max[0]) * 0.5f) / hgt;
        float sy = ((mny + mxy) * 0.5f - (g_av_min[1] + g_av_max[1]) * 0.5f) / hgt;
        g_sk_sx += (sx - g_sk_sx) * 0.15f; g_sk_sy += (sy - g_sk_sy) * 0.15f;
    }
}

static void draw_avatar(M4 proj, M4 view, float x, float yaw)
{
    if (!g_nparts) return;
    q_flush();
    float hgt = g_av_max[1] - g_av_min[1]; if (hgt <= 0) return;
    float sc = 1.75f / hgt;                                   /* normalise to ~1.75 m tall */
    float cx = (g_av_min[0] + g_av_max[0]) / 2, cz = (g_av_min[2] + g_av_max[2]) / 2;
    sc *= g_place_s;
    M4 model = m_mul(m_trans(x, 0, g_place_z), m_mul(m_roty(yaw),
                     m_mul(m_scale(sc, sc, -sc), m_trans(-cx, -g_av_min[1], -cz))));  /* D3D left-handed -> GL: flip z */
    glMatrixMode(GL_PROJECTION); glLoadMatrixf(proj.m);
    glMatrixMode(GL_MODELVIEW); M4 mv = m_mul(view, model); glLoadMatrixf(mv.m);
    if (!g_tint) { g_player_mvp = m_mul(proj, mv); g_player_mvp_ok = 1; }
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f);
    /* TOON outline: draw an expanded dark hull with front faces culled, so a clean line rings the body.
       It is a full extra geometry pass, so AUTO drops it when the GPU still can't hold up at min res. */
    if (g_cel && g_outline && !g_tint && !g_perf_starved) {
        static float *ob; static int obcap;
        float ow = (g_av_max[1] - g_av_min[1]) * 0.0065f;
        glDisableClientState(GL_COLOR_ARRAY); glDisable(GL_TEXTURE_2D); glDisable(GL_ALPHA_TEST);
        glColor4ub(20, 20, 26, 255); glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
        for (int p = 0; p < g_nparts; p++) {
            Part *pt = &g_parts[p]; if (!PART_ON(pt) || pt->alpha != 0) continue;
            if (pt->nv * 3 > obcap) { obcap = pt->nv * 3 + 64; ob = realloc(ob, obcap * sizeof(float)); }
            for (int i = 0; i < pt->nv; i++) { const float *v = pt->v + i * 8;
                ob[i * 3] = v[0] + v[3] * ow; ob[i * 3 + 1] = v[1] + v[4] * ow; ob[i * 3 + 2] = v[2] + v[5] * ow; }
            glVertexPointer(3, GL_FLOAT, 0, ob);
            glDrawElements(GL_TRIANGLES, pt->ni, GL_UNSIGNED_SHORT, pt->idx);
        }
        glCullFace(GL_BACK); glDisable(GL_CULL_FACE); glEnable(GL_TEXTURE_2D); glEnable(GL_ALPHA_TEST);
        glEnableClientState(GL_COLOR_ARRAY); glColor4ub(255, 255, 255, 255);
    }
    glEnableClientState(GL_COLOR_ARRAY);
    for (int pass = 0; pass < 2; pass++)
        for (int p = 0; p < g_nparts; p++) {
            Part *pt = &g_parts[p];
            if (!PART_ON(pt) || pt->alpha != pass) continue;                  /* opaque first, then cut-out (hair) */
            glBindTexture(GL_TEXTURE_2D, pt->tex);
            glVertexPointer(3, GL_FLOAT, 32, pt->v); glTexCoordPointer(2, GL_FLOAT, 32, pt->v + 6);
            glColorPointer(4, GL_UNSIGNED_BYTE, 0, pt->col);
            glDrawElements(GL_TRIANGLES, pt->ni, GL_UNSIGNED_SHORT, pt->idx);
        }
    /* decals (eyes, brows, prints) drawn over their part with the decal's own alpha */
    glDisable(GL_ALPHA_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE);
    for (int p = 0; p < g_nparts; p++) {
        Part *pt = &g_parts[p];
        if (!pt->decal || !PART_ON(pt)) continue;
        glBindTexture(GL_TEXTURE_2D, pt->decal);
        glVertexPointer(3, GL_FLOAT, 32, pt->v); glTexCoordPointer(2, GL_FLOAT, 32, pt->v + 6);
        glColorPointer(4, GL_UNSIGNED_BYTE, 0, pt->col);
        glDrawElements(GL_TRIANGLES, pt->ni, GL_UNSIGNED_SHORT, pt->idx);
    }
    glDepthMask(GL_TRUE); glDepthFunc(GL_LESS);
    glDisable(GL_ALPHA_TEST); glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glMatrixMode(GL_PROJECTION); M4 o = m_ortho(0, W, H, 0); glLoadMatrixf(o.m);
}


/* ------------------------------------------------------------------ effects: particles and trails */
#define MAXP 420
typedef struct { float x, y, vx, vy, life, max, size; unsigned col; } Particle;
static Particle g_pt[MAXP]; static int g_npt;
static unsigned g_rs = 12345;
static float frand(void) { g_rs = g_rs * 1664525u + 1013904223u; return (g_rs >> 8) / 16777216.0f; }
static void burst(float x, float y, int n, unsigned col, float speed, float up)
{
#ifdef A2_LOWSPEC
    n = (n + 2) / 3;                      /* far fewer particles on a 600MHz single core */
#endif
    for (int i = 0; i < n && g_npt < MAXP; i++) {
        Particle *p = &g_pt[g_npt++]; float a = frand() * 2 * PI, v = speed * (0.35f + frand());
        p->x = x; p->y = y; p->vx = cosf(a) * v; p->vy = sinf(a) * v - up * (0.5f + frand());
        p->max = p->life = 0.35f + frand() * 0.45f; p->size = 2 + frand() * 3.5f; p->col = col;
    }
}
static void particles_step_draw(float dt)
{
    blend_add(1);
    for (int i = 0; i < g_npt; i++) {
        Particle *p = &g_pt[i];
        p->life -= dt;
        if (p->life <= 0) { g_pt[i--] = g_pt[--g_npt]; continue; }
        p->vy += 520 * dt; p->vx *= 1 - 1.8f * dt;
        p->x += p->vx * dt; p->y += p->vy * dt;
        float a = p->life / p->max, sz = p->size * (0.6f + 0.4f * a);
        rect(p->x - sz * 2.2f, p->y - sz * 2.2f, sz * 4.4f, sz * 4.4f, with_a(p->col, 0.18f * a));    /* soft glow */
        rect(p->x - sz * 0.5f, p->y - sz * 0.5f, sz, sz, with_a(rgba(255, 255, 255, 255), 0.9f * a));   /* hot core */
    }
    blend_add(0);
}

/* light trails behind the player's hands and feet */
#define TRL 14
static float g_trail[4][TRL][2]; static int g_trail_n, g_trail_head;
static int g_trail_bones[4] = {-2, -2, -2, -2};
static void trails_record(void)
{
    if (!g_player_mvp_ok || !g_nb) return;
    if (g_trail_bones[0] == -2) {
        const char *nm[4] = {"Bip01 L Hand", "Bip01 R Hand", "Bip01 L Foot", "Bip01 R Foot"};
        for (int i = 0; i < 4; i++) { g_trail_bones[i] = -1; for (int b = 0; b < g_nb; b++) if (!strcmp(g_bones[b].name, nm[i])) g_trail_bones[i] = b; }
    }
    g_trail_head = (g_trail_head + 1) % TRL; if (g_trail_n < TRL) g_trail_n++;
    for (int i = 0; i < 4; i++) {
        int b = g_trail_bones[i]; float *o = g_trail[i][g_trail_head];
        if (b < 0) { o[0] = o[1] = -1; continue; }
        const float *p = g_bones[b].wt; M4 m = g_player_mvp;
        float x = m.m[0]*p[0] + m.m[4]*p[1] + m.m[8]*p[2] + m.m[12], y = m.m[1]*p[0] + m.m[5]*p[1] + m.m[9]*p[2] + m.m[13];
        float w = m.m[3]*p[0] + m.m[7]*p[1] + m.m[11]*p[2] + m.m[15];
        if (w <= 1e-4f) { o[0] = o[1] = -1; continue; }
        o[0] = (x / w * 0.5f + 0.5f) * W; o[1] = (0.5f - y / w * 0.5f) * H;
    }
}
static void trails_draw(void)
{
    const unsigned tc[4] = {0, 0, 0, 0}; (void)tc;
    blend_add(1);
    for (int i = 0; i < 4; i++) {
        unsigned c = i < 2 ? C_NEON : C_NEON2;
        for (int k = 0; k + 1 < g_trail_n; k++) {
            int a = (g_trail_head - k + TRL) % TRL, b = (g_trail_head - k - 1 + TRL) % TRL;
            float *p0 = g_trail[i][a], *p1 = g_trail[i][b];
            if (p0[0] < 0 || p1[0] < 0) continue;
            float f = 1 - (float)k / g_trail_n, dx = p1[0] - p0[0], dy = p1[1] - p0[1], l = sqrtf(dx*dx + dy*dy) + 1e-3f;
            if (l > 120) continue;
            float r = 1.0f + 4.5f * f, nx = -dy / l * r, ny = dx / l * r, uv[6] = {0};
            float t1[6] = {p0[0] + nx, p0[1] + ny, p1[0] + nx * 0.7f, p1[1] + ny * 0.7f, p1[0] - nx * 0.7f, p1[1] - ny * 0.7f};
            float t2[6] = {p0[0] + nx, p0[1] + ny, p1[0] - nx * 0.7f, p1[1] - ny * 0.7f, p0[0] - nx, p0[1] - ny};
            q_tri(g_white, t1, uv, with_a(c, 0.42f * f)); q_tri(g_white, t2, uv, with_a(c, 0.42f * f));
        }
    }
    blend_add(0);
}

/* ------------------------------------------------------------------ songs */
typedef struct Song {
    char name[32], title[200], artist[120]; float bpm; int total, i1, i2, st, fin, brk, st2, close, a2o;
    float len; int best[3]; char grade[3][3];
} Song;
static Song *g_songs; static int g_nsongs;
static int g_view[4096], g_nview, g_filter;      /* 0 all, 1 A2O, 2 stock */
static const char *FILTER_NAME[3] = {"ALL TRACKS", "AUDITION 4", "CLASSIC"};

static void load_scores(void)
{
    char *b = read_file(path("scores.txt"), NULL); if (!b) return;
    char *save = NULL;
    for (char *ln = strtok_r(b, "\r\n", &save); ln; ln = strtok_r(NULL, "\r\n", &save)) {
        char nm[32], g[3]; int d, sc;
        if (sscanf(ln, "%31s %d %d %2s", nm, &d, &sc, g) == 4 && d >= 0 && d < 3)
            for (int i = 0; i < g_nsongs; i++) if (!strcmp(g_songs[i].name, nm)) { g_songs[i].best[d] = sc; strcpy(g_songs[i].grade[d], g); }
    }
    free(b);
}
static void save_scores(void)
{
    FILE *f = fopen(path("scores.txt"), "w"); if (!f) return;
    for (int i = 0; i < g_nsongs; i++) for (int d = 0; d < 3; d++)
        if (g_songs[i].best[d]) fprintf(f, "%s %d %d %s\n", g_songs[i].name, d, g_songs[i].best[d], g_songs[i].grade[d]);
    fclose(f);
}
static void load_songs(void)
{
    char *b = read_file(path("songs.txt"), NULL); if (!b) return;
    char *save = NULL;
    for (char *ln = strtok_r(b, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
        char *col[16]; int nc = 0; char *p = ln;
        while (nc < 16) { col[nc++] = p; p = strchr(p, '\t'); if (!p) break; *p++ = 0; }
        if (nc < 13) continue;
        g_songs = realloc(g_songs, (g_nsongs + 1) * sizeof(Song)); Song *s = &g_songs[g_nsongs++];
        memset(s, 0, sizeof *s);
        snprintf(s->name, sizeof s->name, "%s", col[0]); snprintf(s->title, sizeof s->title, "%s", col[1]);
        snprintf(s->artist, sizeof s->artist, "%s", col[2]); s->bpm = (float)atof(col[3]);
        s->total = atoi(col[4]); s->i1 = atoi(col[5]); s->i2 = atoi(col[6]); s->st = atoi(col[7]);
        s->fin = atoi(col[8]); s->brk = atoi(col[9]); s->st2 = atoi(col[10]); s->close = atoi(col[11]);
        s->a2o = nc > 12 ? atoi(col[12]) : 0;
        if (s->bpm < 40 || s->bpm > 300) g_nsongs--;
    }
    free(b);
    load_scores();
}
/* song search: START on the song list opens a keyboard; the list filters as you type */
static int g_sel, g_style_cli = -1;
static void draw_keyboard(double t);
static char g_search[24]; static int g_kb_open, g_kb_r, g_kb_c;
static const char *KB_ROWS[4] = {"ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789 &<>"};   /* ' ' space, '<' delete, '>' done */
static int has_ci(const char *hay, const char *needle)
{
    if (!*needle) return 1;
    for (; *hay; hay++) {
        const char *h = hay, *n = needle;
        while (*h && *n && tolower((unsigned char)*h) == tolower((unsigned char)*n)) { h++; n++; }
        if (!*n) return 1;
    }
    return 0;
}
static void build_view(void)
{
    g_nview = 0;
    for (int i = 0; i < g_nsongs && g_nview < 4096; i++)
        if ((g_filter == 0 || (g_filter == 1) == (g_songs[i].a2o != 0)) &&
            (has_ci(g_songs[i].title, g_search) || has_ci(g_songs[i].artist, g_search) || has_ci(g_songs[i].name, g_search)))
            g_view[g_nview++] = i;
    if (g_sel >= g_nview) g_sel = g_nview ? g_nview - 1 : 0;
}
static const char *song_file(Song *s) { static char b[64]; snprintf(b, 64, "songs/%s.ogg", s->name); return path(b); }

/* ------------------------------------------------------------------ chart (built from the song's measure plan) */
#define MAXSEQ 256
#define MAXARR 12
typedef struct { double start, target, end; int n, arrows[MAXARR], finish; int done; int judge; } Seq;
static Seq g_seq[MAXSEQ]; static int g_nseq;
static const int DIFF_BASE[3] = {3, 4, 5}, DIFF_MAX[3] = {6, 8, 10};
static const char *DIFF_NAME[3] = {"EASY", "NORMAL", "HARD"};
static unsigned g_rng;
static int rnd(int n) { g_rng = g_rng * 1664525u + 1013904223u; return (int)((g_rng >> 8) % (unsigned)n); }

/* song layout (chronological): intro (i1+i2) | dance (st, 2-bar sequences) | break | dance (st2, 2-bar)
   | finish (fin, 1-bar sequences) | close. Every bar is 4 beats; the song starts on a downbeat. */
static void build_chart(Song *s, int diff, int half_time)
{
    double beat = 60.0 / s->bpm, bar = beat * 4;
    int m = s->i1 + s->i2; g_nseq = 0;
    g_rng = 0x9E3779B9u ^ (unsigned)(s->bpm * 1000) ^ (unsigned)(diff * 7919);
    int total = s->st / 2 + s->st2 / 2 + s->fin / 2, k = 0;
    for (int part = 0; part < 3; part++) {
        int bars = part == 0 ? s->st : part == 1 ? s->st2 : s->fin, len = 2;   /* finish too: 2 bars to type */
        for (int b = 0; b + len <= bars && g_nseq < MAXSEQ; b += len, k++) {
            Seq *q = &g_seq[g_nseq++]; memset(q, 0, sizeof *q);
            q->start = (m + b) * bar; q->target = q->start + (len * 4 - 1) * beat; q->end = q->start + len * bar;   /* hit on the last beat: a full bar+ to type */
            if (half_time) q->start = q->target - (q->target - q->start) * 0.5;   /* HELL: half the time to enter the arrows */
            float prog = total > 1 ? (float)k / (total - 1) : 0;
            q->n = DIFF_BASE[diff] + (int)((DIFF_MAX[diff] - DIFF_BASE[diff]) * fminf(1, prog * 1.35f) + 0.5f);
            q->finish = part == 2;
            if (q->finish) q->n = DIFF_MAX[diff] - 1;
            if (q->n > MAXARR) q->n = MAXARR;
            for (int a = 0; a < q->n; a++) {
                q->arrows[a] = rnd(4);                         /* 0 up 1 down 2 left 3 right */
                if (diff == 2 && prog > 0.25f && rnd(6) == 0) q->arrows[a] |= 4;   /* reverse arrow: press the opposite */
            }
        }
        m += bars + (part == 0 ? s->brk : 0);
    }
}

/* ------------------------------------------------------------------ game state */
enum { ST_TITLE, ST_SELECT, ST_PLAY, ST_RESULT, ST_OPTIONS, ST_WARDROBE };
static int g_state = ST_TITLE, g_sel, g_diff = 1, g_offset_ms = 0, g_av_mode = 0, g_show_fps = 1, g_crew = 1;
static float g_fps;
static const char *AV_MODE[3] = {"dancing", "still", "hidden"};
static double g_state_t;
enum { J_PERFECT, J_GREAT, J_COOL, J_BAD, J_MISS };
static const char *J_NAME[5] = {"PERFECT", "GREAT", "COOL", "BAD", "MISS"};
static int g_cur, g_inpos, g_count[5], g_combo, g_maxcombo, g_paused, g_ended;
static long g_score; static double g_flash_t = -9, g_wrong_t = -9; static int g_last_j = -1;
static Song *g_song; static double g_last_dt = 9; static int g_autoplay, g_shot_sel;
static float g_spin;
static float g_cz = -4.3f, g_cy = -0.95f, g_cp = 0.06f, g_cam_yaw, g_cam_close; static int g_cam_seg = -999;   /* beat-driven camera */
static double g_anim_beat, g_last_mb;   /* dance clock: runs slower than the music while the camera is close */
static M4 g_playview; static int g_cinecam;   /* cinematic camera active (gameplay only) */
static M4 g_trackview; static int g_trackcam; /* zoomed camera that gently tracks the dancer (gameplay) */
static char g_toast[128]; static double g_toast_t = -9;

static unsigned jcol(int j) { const unsigned char c[5][3] = {{90,255,150},{90,220,255},{255,215,90},{255,150,70},{255,70,90}}; return rgba(c[j][0], c[j][1], c[j][2], 255); }

/* our A2O victory theme (Results Theme v4), shipped inside the app */
static void play_victory(void)
{
#ifdef __vita__
    if (!music_play("app0:victory.ogg", 0, 0)) music_play(path("victory.ogg"), 0, 0);
#else
    if (!music_play("victory.ogg", 0, 0)) music_play(path("victory.ogg"), 0, 0);
#endif
}

static void start_song(void)
{
    g_song = &g_songs[g_view[g_sel]];
    if (g_mode == MODE_TOUCH) build_touch(g_song, g_diff);
    else if (g_mode == MODE_SHOOT) build_osu(g_song, g_diff);
    else build_chart(g_song, g_diff, g_mode == MODE_HELL);
    g_npt = 0; g_trail_n = 0;
    memset(g_count, 0, sizeof g_count); g_combo = g_maxcombo = 0; g_score = 0; g_cur = 0; g_inpos = 0;
    g_paused = 0; g_ended = 0; g_last_j = -1; g_flash_t = -9; g_spin = 0;
    g_early_end = 0; g_cam_seg = -999; g_cz = -4.3f; g_cy = -0.95f; g_cp = 0.06f; g_cam_yaw = 0; g_cam_close = 0; g_anim_beat = 0; g_last_mb = 0;
    if (!music_play(song_file(g_song), 0, 0)) {
        snprintf(g_toast, sizeof g_toast, "Could not play %s - see a2g4_log.txt", song_file(g_song)); g_toast_t = now_s();
        g4_log("start: could not start %s", song_file(g_song));
        return;
    }
    g4_log("start: playing \"%s\", %d sequences in the chart", g_song->title, g_nseq);
    g_state = ST_PLAY; g_state_t = now_s();
}

static int score_for(int j, Seq *q)
{
    static const int base[5] = {1000, 700, 400, 150, 0};
    int s = (int)(base[j] * (0.5f + q->n / 4.0f));
    if (j <= J_GREAT) s += g_combo * 20;
    return q->finish ? s * 2 : s;
}
static void judge(Seq *q, int j)
{
    q->done = 1; q->judge = j; g_count[j]++;
    if (j <= J_COOL) { g_combo++; if (g_combo > g_maxcombo) g_maxcombo = g_combo; } else g_combo = 0;
    g_score += score_for(j, q); g_last_j = j; g_flash_t = now_s();
    if (j == J_PERFECT && q->finish) g_spin = 2 * PI;
    if (j <= J_GREAT) burst(W / 2, 452, j == J_PERFECT ? 26 : 14, j == J_PERFECT ? C_NEON : C_NEON2, 330, 160);
    if (j == J_PERFECT && q->finish) sfx(S_FINISH); else sfx(JSFX[j]);   /* real judgement word */
}

static void update_play(double t)
{
    if (g_cur >= g_nseq) return;
    Seq *q = &g_seq[g_cur];
    double off = g_offset_ms / 1000.0;
    /* arrows */
    if (t >= q->start - 0.05 && g_inpos < q->n) {
        int want = q->arrows[g_inpos], dir = want & 3; if (want & 4) dir ^= 1;     /* reverse: up<->down, left<->right */
        unsigned bits[4] = {B_UP, B_DOWN, B_LEFT, B_RIGHT};
        if (g_autoplay && t > q->start + (q->target - q->start) * (g_inpos + 1) / (q->n + 2)) g_pressed |= bits[dir];
        for (int d = 0; d < 4; d++) if (g_pressed & bits[d]) {
            if (d == dir) {
                float sz = q->n > 9 ? 22 : 26, gap = sz * 2.25f, x0 = W / 2 - gap * (q->n - 1) / 2;
                burst(x0 + g_inpos * gap, 452, 6, C_NEON, 160, 60);
                g_inpos++; sfx(S_ARROW);
            }
            else { g_inpos = 0; g_wrong_t = now_s(); sfx(S_BACK); }    /* a wrong arrow resets the sequence */
            break;
        }
    }
    /* the dance beat */
    double dt = t - off - q->target;
    if (g_autoplay && dt >= -0.012 && g_inpos == q->n) g_pressed |= B_HIT;
    if ((g_pressed & B_HIT) && t >= q->start) {
        double a = fabs(dt);
        g_last_dt = dt;
        if (g_inpos < q->n || a > 0.25) judge(q, J_MISS);
        else judge(q, a <= 0.060 ? J_PERFECT : a <= 0.110 ? J_GREAT : a <= 0.165 ? J_COOL : J_BAD);
    } else if (dt > 0.25) { g_last_dt = 9; judge(q, J_MISS); }
    if (q->done) { g_cur++; g_inpos = 0; }
}

/* ------------------------------------------------------------------ drawing: stage + HUD (original art) */
static const unsigned NEON = 0xff7dff3c; /* placeholder, replaced at init by rgba() */
static unsigned C_NEON, C_NEON2, C_DIM, C_TXT, C_SUB, C_BG0, C_BG1, C_REV;

static int g_stage;
static const char *STAGE_NAME[6] = {"NEON GRID", "NIGHT CITY", "LASER CLUB", "SYNTH SUNSET", "AQUA SKY", "BUBBLE POOL"};
static void grid_floor(float hor, float beat_phase, unsigned line, unsigned top, unsigned bot)
{
    rect_v(0, hor, W, H - hor, top, bot);
    float vx = W / 2, uv[6] = {0};
    blend_add(1);
    for (int i = -12; i <= 12; i++) {
        float x0 = vx + i * 18, x1 = vx + i * 140;
        float a[6] = {x0 - 0.6f, hor, x1 - 2, H, x1 + 2, H}, b[6] = {x0 - 0.6f, hor, x0 + 0.6f, hor, x1 + 2, H};
        q_tri(g_white, a, uv, with_a(line, 0.22f)); q_tri(g_white, b, uv, with_a(line, 0.22f));
    }
    for (int i = 0; i < 10; i++) {
        float z = fmodf(i + beat_phase, 10.0f) / 10.0f, y = hor + (H - hor) * z * z;
        rect(0, y, W, 1 + 2 * z, with_a(line, 0.08f + 0.3f * z));
    }
    blend_add(0);
}
static void stage_disc(float energy, unsigned a, unsigned b)
{
    blend_add(1);
    for (int r = 0; r < 3; r++) {
        float rad = 120 - r * 24 + energy * 8, cy = 372;
        for (int k = 0; k < 48; k++) {
            float a0 = k * 2 * PI / 48, a1 = (k + 1) * 2 * PI / 48, uv[6] = {0};
            float xy[6] = {W / 2, cy, W / 2 + cosf(a0) * rad, cy + sinf(a0) * rad * 0.22f, W / 2 + cosf(a1) * rad, cy + sinf(a1) * rad * 0.22f};
            q_tri(g_white, xy, uv, with_a(r == 0 ? a : b, 0.08f + 0.05f * r + 0.12f * energy));
        }
    }
    blend_add(0);
}
/* NIGHT CITY: skyline with lit windows under a violet sky, magenta grid street */
static void stage_city(double t, float bp, float e)
{
    rect_v(0, 0, W, 270, rgba(8, 6, 26, 255), rgba(58, 22, 80, 255));
    blend_add(1); for (int k = 0; k < 20; k++) { float r = 40 + k * 3; rect(760 - r, 80 - r, 2 * r, 2 * r, rgba(255, 230, 255, 3)); } blend_add(0);
    rrect_grad(740, 60, 40, 40, 20, rgba(250, 240, 255, 255), rgba(220, 200, 255, 255), 0);
    for (int layer = 0; layer < 2; layer++) {
        float x = -20; unsigned h = 1234 + layer * 999;
        while (x < W) {
            h = h * 1103515245 + 12345;
            float bw = 40 + (h >> 16) % 70, bh = (layer ? 90 : 60) + (h >> 8) % (layer ? 150 : 110);
            unsigned c = layer ? rgba(10, 8, 22, 255) : rgba(26, 18, 46, 255);
            rect(x, 270 - bh, bw - 4, bh, c);
            if (layer) for (float wy = 270 - bh + 8; wy < 262; wy += 11) for (float wx = x + 5; wx < x + bw - 12; wx += 9) {
                unsigned hh = (unsigned)(wx * 7 + wy * 13); if ((hh >> 3) % 3) continue;
                float fl = ((hh >> 5) % 7 == 0) ? (0.5f + 0.5f * sinf((float)t * 3 + hh)) : 1;
                rect(wx, wy, 4, 5, rgba(255, 200 + (hh % 50), 120, (int)(150 * fl)));
            }
            x += bw;
        }
    }
    grid_floor(270, bp, rgba(255, 70, 190, 255), rgba(14, 6, 20, 255), rgba(4, 2, 8, 255));
    stage_disc(e, rgba(255, 70, 190, 255), rgba(40, 200, 255, 255));
}
/* LASER CLUB: dark room, sweeping laser fans, a glitter ball and LED floor tiles on the beat */
static void stage_club(double t, float bp, float e)
{
    rect_v(0, 0, W, H, rgba(2, 2, 6, 255), rgba(8, 6, 16, 255));
    float uv[6] = {0};
    blend_add(1);
    for (int f = 0; f < 3; f++) {
        float ox = 160 + f * 320, oy = -10, base = sinf((float)t * (0.6f + f * 0.2f) + f) * 0.6f;
        unsigned c = f == 0 ? rgba(60, 255, 125, 255) : f == 1 ? rgba(255, 60, 160, 255) : rgba(40, 200, 255, 255);
        for (int k = 0; k < 7; k++) {
            float a = base + (k - 3) * 0.16f, ex = ox + sinf(a) * 700, ey = oy + cosf(a) * 700;
            float nx = -cosf(a) * 1.2f, ny = sinf(a) * 1.2f;
            float tri[6] = {ox, oy, ex + nx, ey + ny, ex - nx, ey - ny};
            q_tri(g_white, tri, uv, with_a(c, 0.25f + 0.35f * e));
        }
    }
    /* glitter ball */
    for (int k = 0; k < 30; k++) {
        float a = k * 2.4f + (float)t * 0.8f, r = 8 + (k % 5) * 6;
        float x = W / 2 + cosf(a) * r * 1.4f, y = 60 + sinf(a) * r * 0.9f, br = 0.4f + 0.6f * fabsf(sinf((float)t * 4 + k));
        rect(x - 2, y - 2, 4, 4, rgba(255, 255, 255, (int)(200 * br)));
    }
    for (int k = 0; k < 40; k++) {                                   /* reflected sparkles on the walls */
        unsigned h = (unsigned)(k * 2654435761u); float x = fmodf((h % W) + (float)t * 40 * ((k & 1) ? 1 : -1) + W, (float)W), y = 20 + (h >> 12) % 240;
        rect(x - 1.5f, y - 1.5f, 3, 3, rgba(255, 255, 255, 120));
    }
    blend_add(0);
    /* LED floor */
    float hor = 290;
    rect(0, hor, W, H - hor, rgba(4, 4, 10, 255));
    int beat = (int)floorf(bp);
    for (int row = 0; row < 7; row++) {
        float z0 = row / 7.0f, z1 = (row + 1) / 7.0f, y0 = hor + (H - hor) * z0 * z0, y1 = hor + (H - hor) * z1 * z1;
        for (int col = -8; col < 8; col++) {
            float w0 = 60 + 240 * z0, w1 = 60 + 240 * z1;
            unsigned hh = (unsigned)((row * 31 + col * 17 + beat * 7) * 2654435761u);
            int lit = (hh >> 13) % 4 == 0;
            unsigned c = lit ? ((hh >> 20) & 1 ? rgba(60, 255, 125, 255) : rgba(255, 60, 160, 255)) : rgba(20, 20, 34, 255);
            float a = lit ? 0.35f + 0.4f * e : 1;
            float xa = W / 2 + col * w0 / 2 + 1, xb = W / 2 + (col + 1) * w0 / 2 - 1, xc = W / 2 + (col + 1) * w1 / 2 - 1, xd = W / 2 + col * w1 / 2 + 1;
            float t1[6] = {xa, y0 + 1, xb, y0 + 1, xc, y1 - 1}, t2[6] = {xa, y0 + 1, xc, y1 - 1, xd, y1 - 1};
            if (lit) blend_add(1);
            q_tri(g_white, t1, uv, with_a(c, a)); q_tri(g_white, t2, uv, with_a(c, a));
            if (lit) blend_add(0);
        }
    }
}
/* SYNTH SUNSET: striped setting sun, layered mountains, a purple grid */
static void stage_sunset(double t, float bp, float e)
{
    rect_v(0, 0, W, 150, rgba(20, 8, 40, 255), rgba(120, 30, 110, 255));
    rect_v(0, 150, W, 120, rgba(120, 30, 110, 255), rgba(255, 120, 90, 255));
    float cx = W / 2, cy = 200, r = 110, uv[6] = {0};
    for (int k = 0; k < 64; k++) {                                   /* the sun, with cut-out stripes low down */
        float a0 = PI + k * PI / 64, a1 = PI + (k + 1) * PI / 64;
        float xy[6] = {cx, cy, cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r};
        q_tri(g_white, xy, uv, mix(rgba(255, 230, 90, 255), rgba(255, 70, 140, 255), (sinf(a0) + 1) * 0.5f + 0.5f));
    }
    rect_v(cx - r, cy, 2 * r, 70, rgba(255, 70, 140, 255), rgba(255, 70, 140, 0));
    for (int k = 0; k < 6; k++) { float y = cy - 50 + k * 14 + fmodf((float)t * 6, 14.0f); if (y < cy) rect(cx - r, y, 2 * r, 2 + k * 0.6f, rgba(120, 30, 110, 255)); }
    for (int layer = 0; layer < 2; layer++) {                         /* mountains */
        unsigned c = layer ? rgba(30, 10, 46, 255) : rgba(70, 20, 80, 255); float base = 270, x = 0; unsigned h = 77 + layer * 31;
        while (x < W) {
            h = h * 1103515245 + 12345; float w = 80 + (h >> 16) % 120, ht = (layer ? 50 : 80) + (h >> 8) % 60;
            float tri[6] = {x, base, x + w / 2, base - ht, x + w, base}; q_tri(g_white, tri, uv, c); x += w * 0.7f;
        }
    }
    grid_floor(270, bp, rgba(255, 80, 220, 255), rgba(30, 6, 40, 255), rgba(8, 2, 14, 255));
    stage_disc(e, rgba(255, 80, 220, 255), rgba(255, 200, 90, 255));
}


/* stages exported from YOUR install (stages.txt + stages/<name>_bg.dds, _floor.dds): a flat backdrop
   and the floor texture laid in perspective. Only the stage on screen is kept in video memory. */
#define MAXGS 48
static char g_gs_name[MAXGS][40]; static int g_gs_floor[MAXGS], g_ngs;
static GLuint g_gs_bg, g_gs_fl; static int g_gs_loaded = -1;
static void load_game_stages(void)
{
    char *b = read_file(path("stages.txt"), NULL); if (!b) return;
    char *save = NULL;
    for (char *ln = strtok_r(b, "\r\n", &save); ln && g_ngs < MAXGS; ln = strtok_r(NULL, "\r\n", &save)) {
        char *t = strchr(ln, '\t'); if (t) *t++ = 0;
        snprintf(g_gs_name[g_ngs], 40, "%s", ln); g_gs_floor[g_ngs] = t ? atoi(t) : 0; g_ngs++;
    }
    free(b);
}
static void fan_disc(float cx, float cy, float rx, float ry, unsigned c)
{
    float uv[6] = {0};
    for (int k = 0; k < 24; k++) { float a0 = k * PI / 12, a1 = (k + 1) * PI / 12;
        float o[6] = {cx, cy, cx + cosf(a0) * rx, cy + sinf(a0) * ry, cx + cosf(a1) * rx, cy + sinf(a1) * ry};
        q_tri(g_white, o, uv, c); }
}
static void sky_bubble(float cx, float cy, float r, float al)
{
    fan_disc(cx, cy, r, r, with_a(rgba(185, 228, 255, 255), 0.20f * al));
    float uv[6] = {0};
    for (int k = 0; k < 20; k++) { float a0 = k * PI / 10, a1 = (k + 1) * PI / 10;
        float q1[6] = {cx + cosf(a0) * (r - 2), cy + sinf(a0) * (r - 2), cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r};
        float q2[6] = {cx + cosf(a0) * (r - 2), cy + sinf(a0) * (r - 2), cx + cosf(a1) * r, cy + sinf(a1) * r, cx + cosf(a1) * (r - 2), cy + sinf(a1) * (r - 2)};
        q_tri(g_white, q1, uv, with_a(rgba(255, 255, 255, 255), 0.55f * al)); q_tri(g_white, q2, uv, with_a(rgba(255, 255, 255, 255), 0.55f * al)); }
    fan_disc(cx - r * 0.32f, cy - r * 0.38f, r * 0.30f, r * 0.30f, with_a(rgba(255, 255, 255, 255), 0.85f * al));
}
/* AQUA SKY / BUBBLE POOL: bright Frutiger-Aero gameplay backdrops - sky, light blooms, glossy
   bubbles drifting up, and a reflective aqua floor. A dark-haired dancer reads well against them. */
static void aero_stage(int v, double t, float bp, float e)
{
    float hor = 276;
    if (v == 1) rect_v(0, 0, W, hor, rgba(150, 212, 250, 255), rgba(232, 248, 255, 255));
    else rect_v(0, 0, W, hor, rgba(116, 193, 244, 255), rgba(206, 237, 255, 255));
    blend_add(1);
    fan_disc(W * 0.30f, 56, 210, 150, rgba(255, 255, 255, 55)); fan_disc(W * 0.80f, 36, 160, 120, rgba(200, 236, 255, 70));
    float pulse = expf(-(bp - floorf(bp)) * 5) * e;
    fan_disc(W / 2, 150, 120 + pulse * 40, 120 + pulse * 40, rgba(255, 255, 255, (int)(40 * pulse)));
    blend_add(0);
    rect_v(0, hor - 26, W, 52, rgba(255, 255, 255, 150), rgba(255, 255, 255, 0));          /* glossy horizon */
    grid_floor(hor, bp, rgba(120, 200, 245, 255), rgba(226, 245, 255, 255), rgba(176, 214, 240, 255));
    int N = v == 1 ? 16 : 11;
    for (int i = 0; i < N; i++) {
        float sp = 14 + (i * 37 % 22), x = 40 + (i * 149 % (W - 80)) + sinf((float)t * 0.5f + i) * 16;
        float y = H + 40 - fmodf((float)t * sp + i * 97, H + 120);
        sky_bubble(x, y, 10 + (i * 53 % 26), 0.85f);
    }
    stage_disc(e, rgba(120, 200, 245, 255), rgba(255, 255, 255, 255));
}
static const char *G4_STAGE[3] = {"BLACK DOME", "RED BUBBLES", "PINSTRIPE"};
static int stage_count(void) { return G4 ? 3 : 6 + g_ngs; }
static const char *stage_label(int i)
{
    static char b[48];
    if (G4) return G4_STAGE[i % 3];
    if (i < 6) return STAGE_NAME[i];
    snprintf(b, sizeof b, "%s", g_gs_name[i - 6]);
    for (char *c = b; *c; c++) { if (*c >= 'a' && *c <= 'z') *c -= 32; if (*c == '_') *c = ' '; }
    return b;
}
static void game_stage(int gi, double t, float bp, float e)
{
    if (g_gs_loaded != gi) {
        if (g_gs_bg) glDeleteTextures(1, &g_gs_bg); if (g_gs_fl) glDeleteTextures(1, &g_gs_fl);
        g_gs_bg = g_gs_fl = 0; int a; char f[96];
        snprintf(f, sizeof f, "stages/%s_bg.dds", g_gs_name[gi]); g_gs_bg = load_dds(path(f), &a);
        if (g_gs_floor[gi]) { snprintf(f, sizeof f, "stages/%s_floor.dds", g_gs_name[gi]); g_gs_fl = load_dds(path(f), &a); }
        g_gs_loaded = gi;
    }
    float hor = 300;
    q_flush();
    if (g_gs_bg) q_quad4(g_gs_bg, 0, 0, W, hor, 0, 0, 1, 1, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff);
    else rect_v(0, 0, W, hor, C_BG0, C_BG1);
    if (g_gs_fl) {
        /* floor in perspective: strips get wider toward the bottom, texture repeats into the distance */
        int strips = 12;
        for (int i = 0; i < strips; i++) {
            float z0 = (float)i / strips, z1 = (float)(i + 1) / strips;
            float y0 = hor + (H - hor) * z0 * z0, y1 = hor + (H - hor) * z1 * z1;
            float w0 = 240 + 900 * z0, w1 = 240 + 900 * z1, v0 = 1 / (0.15f + z0), v1 = 1 / (0.15f + z1);
            unsigned c = rgba((int)(160 + 95 * z0), (int)(160 + 95 * z0), (int)(160 + 95 * z0), 255);
            float a6[6] = {W / 2 - w0, y0, W / 2 + w0, y0, W / 2 + w1, y1}, b6[6] = {W / 2 - w0, y0, W / 2 + w1, y1, W / 2 - w1, y1};
            float ua[6] = {0, v0 * 0.25f, 2, v0 * 0.25f, 2, v1 * 0.25f}, ub[6] = {0, v0 * 0.25f, 2, v1 * 0.25f, 0, v1 * 0.25f};
            q_tri(g_gs_fl, a6, ua, c); q_tri(g_gs_fl, b6, ub, c);
        }
    } else rect_v(0, hor, W, H - hor, rgba(20, 20, 26, 255), rgba(4, 4, 6, 255));
    rect_v(0, hor - 30, W, 60, rgba(0, 0, 0, 0), rgba(0, 0, 0, 90));      /* soften the seam */
    stage_disc(e, C_NEON, C_NEON2);
    (void)t; (void)bp;
}

static void draw_stage_neon(double t, float beat_phase, float energy);
/* ---- G4 stages (original): smooth white-and-grey gradients, sky blue, glossy bubbles. All flat 2D,
   a few dozen triangles each, so an 800 MHz G4 spends its time on the dancer instead */
static void ellipse_grad(float cx, float cy, float rx, float ry, unsigned cin, unsigned cout)
{
    for (int k = 0; k < 28; k++) {
        float a0 = k * 2 * PI / 28, a1 = (k + 1) * 2 * PI / 28;
        float xy[6] = {cx, cy, cx + cosf(a0) * rx, cy + sinf(a0) * ry, cx + cosf(a1) * rx, cy + sinf(a1) * ry};
        q_tri3(xy, cin, cout, cout);
    }
}
static void bubble(float cx, float cy, float r, float a)
{
    ellipse_grad(cx, cy, r, r, rgba(120, 10, 20, (int)(60 * a)), rgba(230, 50, 60, (int)(170 * a)));       /* rim brighter */
    ellipse_grad(cx - r * 0.3f, cy - r * 0.38f, r * 0.42f, r * 0.26f, rgba(255, 230, 230, (int)(220 * a)), rgba(255, 255, 255, 0));
}
static void g4_floor(unsigned top, unsigned bot, float e)
{
    float hor = 292;
    rect_v(0, hor, W, H - hor, top, bot);
    rect_v(0, hor, W, 22, rgba(255, 255, 255, 40), rgba(255, 255, 255, 0));             /* glossy horizon */
    ellipse_grad(W / 2, 374, 190 + e * 10, 40 + e * 3, rgba(255, 60, 60, 90), rgba(255, 60, 60, 0));   /* red spotlight */
    ellipse_grad(W / 2, 376, 70, 14, rgba(0, 0, 0, 160), rgba(0, 0, 0, 0));             /* the dancer's shadow */
}
static void g4_stage(double t, float bp, float e)
{
    float pulse = expf(-bp * 4) * e;                 /* bp: phase within the beat */
    if (g_stage == 1) {                              /* RED BUBBLES */
        rect_v(0, 0, W, 300, rgba(70, 4, 10, 255), rgba(8, 0, 2, 255));
        for (int i = 0; i < 14; i++) {
            float sp = 18 + (i * 37 % 23), y = 330 - fmodf((float)t * sp + i * 71, 420), x = 40 + (i * 131 % 880) + sinf((float)t * 0.7f + i) * 14;
            bubble(x, y, 10 + (i * 53 % 26), 0.85f);
        }
        g4_floor(rgba(18, 4, 6, 255), rgba(0, 0, 0, 255), e);
        return;
    }
    if (g_stage == 2) {                              /* PINSTRIPE */
        rect(0, 0, W, 300, rgba(10, 10, 12, 255));
        for (int y = 0; y < 300; y += 4) rect(0, (float)y, W, 2, rgba(22, 22, 26, 255));
        rect_v(0, 0, W, 60, rgba(255, 255, 255, 25), rgba(255, 255, 255, 0));
        for (int i = 0; i < 5; i++) {                /* glossy red orbs that swell on the beat */
            float x = 120 + i * 180, r = 26 + pulse * 6 * ((i & 1) ? 1 : 0.6f);
            ellipse_grad(x, 150, r * 1.7f, r * 1.7f, rgba(255, 40, 50, (int)(50 + 70 * pulse)), rgba(255, 40, 50, 0));
            ellipse_grad(x, 150, r, r, rgba(250, 80, 80, 255), rgba(140, 6, 16, 255));
            ellipse_grad(x - r * 0.25f, 150 - r * 0.42f, r * 0.62f, r * 0.34f, rgba(255, 240, 240, 235), rgba(255, 255, 255, 20));
        }
        g4_floor(rgba(26, 26, 30, 255), rgba(4, 4, 6, 255), e);
        return;
    }
    /* BLACK DOME: a glossy black dome to dance on, under a dark graphite sky */
    rect_v(0, 0, W, 300, rgba(2, 2, 4, 255), rgba(34, 34, 40, 255));
    ellipse_grad(W / 2, 120, 520, 200, rgba(120, 20, 28, 70), rgba(120, 20, 28, 0));
    g4_floor(rgba(20, 20, 24, 255), rgba(0, 0, 0, 255), e);
    ellipse_grad(W / 2, 382, 230, 52, rgba(52, 52, 58, 255), rgba(14, 14, 16, 255));                    /* the dome's top */
    rect_v(W / 2 - 230, 382, 460, 30, rgba(14, 14, 16, 255), rgba(4, 4, 6, 255));
    ellipse_grad(W / 2, 412, 230, 22, rgba(4, 4, 6, 255), rgba(0, 0, 0, 255));
    ellipse_grad(W / 2, 378, 150, 30, rgba(255, 40, 50, (int)(110 * pulse + 30)), rgba(255, 40, 50, 0));   /* red glow on the beat */
    ellipse_grad(W / 2 - 60, 368, 120, 14, rgba(255, 255, 255, 80), rgba(255, 255, 255, 0));            /* shine */
}
static void draw_stage(double t, float beat_phase, float energy)
{
    if (G4) { g4_stage(t, beat_phase - floorf(beat_phase), energy); return; }
    if (!G4 && g_stage == 4) { aero_stage(0, t, beat_phase, energy); return; }
    if (!G4 && g_stage == 5) { aero_stage(1, t, beat_phase, energy); return; }
    if (g_stage >= 6 && g_stage - 6 < g_ngs) { game_stage(g_stage - 6, t, beat_phase, energy); return; }
    if (g_stage == 1) { stage_city(t, beat_phase, energy); return; }
    if (g_stage == 2) { stage_club(t, beat_phase, energy); return; }
    if (g_stage == 3) { stage_sunset(t, beat_phase, energy); return; }
    draw_stage_neon(t, beat_phase, energy);
}
static void draw_stage_neon(double t, float beat_phase, float energy)
{
    rect_v(0, 0, W, H, C_BG0, C_BG1);
    /* horizon glow */
    blend_add(1);
    rect_v(0, 150, W, 120, with_a(C_NEON, 0), with_a(C_NEON, 0.10f + 0.10f * energy));
    rect_v(0, 270, W, 60, with_a(C_NEON, 0.10f + 0.10f * energy), with_a(C_NEON, 0));
    /* sweeping light beams */
    for (int i = 0; i < 4; i++) {
        float a = sinf((float)t * 0.6f + i * 1.7f) * 0.5f, x = 120 + i * 240;
        float tx = x + sinf(a) * 380, a0 = 0.10f + 0.10f * energy;
        float xy[6] = {x, -10, tx - 70, 330, tx + 70, 330}, uv[6] = {0};
        unsigned c = with_a(i & 1 ? C_NEON2 : C_NEON, a0);
        q_tri(g_white, xy, uv, c);
    }
    blend_add(0);
    /* perspective floor grid, scrolling on the beat */
    float hor = 270, vx = W / 2;
    rect_v(0, hor, W, H - hor, rgba(6, 14, 10, 255), rgba(2, 4, 3, 255));
    blend_add(1);
    for (int i = -12; i <= 12; i++) {
        float x0 = vx + i * 18, x1 = vx + i * 140;
        float xy[6] = {x0 - 0.6f, hor, x1 - 2, H, x1 + 2, H}, uv[6] = {0};
        q_tri(g_white, xy, uv, with_a(C_NEON, 0.22f));
        float xy2[6] = {x0 - 0.6f, hor, x0 + 0.6f, hor, x1 + 2, H};
        q_tri(g_white, xy2, uv, with_a(C_NEON, 0.22f));
    }
    for (int i = 0; i < 10; i++) {
        float z = fmodf(i + beat_phase, 10.0f) / 10.0f, y = hor + (H - hor) * z * z;
        rect(0, y, W, 1 + 2 * z, with_a(C_NEON, 0.08f + 0.3f * z));
    }
    /* stage disc under the dancer */
    for (int r = 0; r < 3; r++) {
        float rad = 120 - r * 24 + energy * 8, cy = 372;
        for (int k = 0; k < 48; k++) {
            float a0 = k * 2 * PI / 48, a1 = (k + 1) * 2 * PI / 48;
            float xy[6] = {W / 2, cy, W / 2 + cosf(a0) * rad, cy + sinf(a0) * rad * 0.22f, W / 2 + cosf(a1) * rad, cy + sinf(a1) * rad * 0.22f}, uv[6] = {0};
            q_tri(g_white, xy, uv, with_a(r == 0 ? C_NEON : C_NEON2, 0.08f + 0.05f * r + 0.12f * energy));
        }
    }
    blend_add(0);
}

/* ------------------------------------------------------------------ faithful note sprites
   Real Audition 2 note tiles, sliced from the game's own note skin (ui/note_04) into a 4x4
   atlas: columns = up,down,left,right; rows = pending(blue), reverse(red), done(gray).
   hud/hud_notes.dds (BGRA) + hud/hud_hit.dds (the game's close-note spark, DXT5). When the
   assets are present the dance HUD draws these instead of the procedural chevrons. */
static GLuint g_tex_notes, g_tex_hit; static int g_hud_tried;
static void hud_load(void)
{
    if (g_hud_tried) return; g_hud_tried = 1; int a;
    g_tex_notes = load_dds(path("hud/hud_notes.dds"), &a);
    g_tex_hit   = load_dds(path("hud/hud_hit.dds"), &a);
}
/* dir: 0 up 1 down 2 left 3 right ; state: 0 pending 1 reverse 2 done */
static void draw_note_tile(float cx, float cy, float half, int dir, int state, float alpha)
{
    float u0 = dir * 0.25f, v0 = state * 0.25f;         /* 64px tiles in a 256px atlas */
    unsigned c = rgba(255, 255, 255, (int)(alpha * 255 + 0.5f));
    q_quad4(g_tex_notes, cx - half, cy - half, cx + half, cy + half, u0, v0, u0 + 0.25f, v0 + 0.25f, c, c, c, c);
}

static void draw_arrow(float cx, float cy, float s, int a, unsigned fill, unsigned edge)
{
    int dir = a & 3;
    float rot = dir == 0 ? 0 : dir == 1 ? PI : dir == 2 ? -PI / 2 : PI / 2;
    /* chevron arrow: a head triangle and a stem, rotated */
    float pts[7][2] = {{0, -1}, {0.9f, -0.05f}, {0.38f, -0.05f}, {0.38f, 0.9f}, {-0.38f, 0.9f}, {-0.38f, -0.05f}, {-0.9f, -0.05f}};
    float P[7][2], c = cosf(rot), sn = sinf(rot);
    for (int i = 0; i < 7; i++) { P[i][0] = cx + (pts[i][0] * c - pts[i][1] * sn) * s; P[i][1] = cy + (pts[i][0] * sn + pts[i][1] * c) * s; }
    float uv[6] = {0};
    for (int pass = 0; pass < 2; pass++) {
        float k = pass ? 0.78f : 1.0f; unsigned col = pass ? fill : edge;
        float Q[7][2]; for (int i = 0; i < 7; i++) { Q[i][0] = cx + (P[i][0] - cx) * k; Q[i][1] = cy + (P[i][1] - cy) * k; }
        float t1[6] = {Q[0][0], Q[0][1], Q[1][0], Q[1][1], Q[6][0], Q[6][1]};
        float t2[6] = {Q[2][0], Q[2][1], Q[3][0], Q[3][1], Q[4][0], Q[4][1]};
        float t3[6] = {Q[2][0], Q[2][1], Q[4][0], Q[4][1], Q[5][0], Q[5][1]};
        q_tri(g_white, t1, uv, col); q_tri(g_white, t2, uv, col); q_tri(g_white, t3, uv, col);
    }
}


/* ------------------------------------------------------------------ TOUCH TOUCH mode
   This build's own take on the mode (listed as SENSE_TOUCH in your game's ModeOption table, with a
   straight-combo gauge and a "performance" bonus): keynotes fly along the panel into a ring on the
   beat; press the matching key - or tap the screen - as each one lands. A run of clean hits fills
   the gauge; a full gauge fires a PERFORMANCE worth +50,000. Keys: Easy ◀▶, Normal the D-pad,
   Hard the D-pad plus △○×□. */
enum { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_TRI, K_CIR, K_CRO, K_SQU };
static const unsigned KEYBIT[8] = {B_UP, B_DOWN, B_LEFT, B_RIGHT, B_OPT, B_BACK, B_HIT, B_SQ};
#define MAXN 2400
typedef struct { double t; int key, done, j; } TNote;
static TNote g_tn[MAXN]; static int g_ntn, g_tn_first, g_gauge, g_perf_n; static double g_perf_t = -9;
static int g_mode;                                   /* 0 standard, 1 touch touch */
static const char *MODE_NAME[5] = {"STANDARD", "TOUCH TOUCH", "SHOOTING STAR", "HELL", "FLASH BEAT"};
/* internal 3D resolution globals (declared early; used by settings and options) */
static int g_vpw, g_vph;                             /* real viewport (window) pixels */
static int g_res = -1;                               /* 0 AUTO, 1..5 = 100/85/75/65/50 %%; -1 until set */
static float g_rscale = 0.92f;                       /* fraction in use (AUTO moves it to hold 60) */
static const float RES_TBL[6] = {0.0f, 1.0f, 0.85f, 0.75f, 0.65f, 0.5f};
static const char *RES_NAME[6] = {"AUTO", "100%", "85%", "75%", "65%", "50%"};
static GLuint g_scene_tex; static int g_scene_pot = 1024, g_scene_iw, g_scene_ih;

/* allowed modes per platform (G4 has no touchscreen, so Touch Touch is left out there) */
static int mode_cycle(int m, int dir)
{
    static const int g4m[4] = {MODE_STANDARD, MODE_SHOOT, MODE_HELL, MODE_FLASH};
    static const int allm[5] = {MODE_STANDARD, MODE_TOUCH, MODE_SHOOT, MODE_HELL, MODE_FLASH};
    const int *L = G4 ? g4m : allm; int n = G4 ? 4 : 5, i = 0;
    for (int k = 0; k < n; k++) if (L[k] == m) i = k;
    return L[((i + dir) % n + n) % n];
}
#define GAUGE_MAX 40
#define RING_X 205.0f
#define LANE_Y 452.0f

static void build_touch(Song *s, int diff)
{
    double beat = 60.0 / s->bpm, bar = beat * 4;
    int keys = diff == 0 ? 2 : diff == 1 ? 4 : 8, base = diff == 0 ? 2 : 0;    /* easy uses ◀ ▶ */
    g_rng = 0xC0FFEEu ^ (unsigned)(s->bpm * 1000) ^ (unsigned)(diff * 7919);
    g_ntn = 0; g_tn_first = 0; g_gauge = 0; g_perf_n = 0; g_perf_t = -9;
    int start = s->i1 + s->i2, b0 = start, b1 = start + s->st, b2 = b1 + s->brk, b3 = b2 + s->st2 + s->fin;
    int last = -1, rep = 0;
    for (int m = b0; m < b3 && g_ntn < MAXN - 16; m++) {
        if (m >= b1 && m < b2) continue;                                  /* the break stays quiet */
        int fin = m >= b3 - s->fin;
        int steps = diff == 2 || fin ? 8 : 4;                             /* grid: 8ths on hard / finish */
        for (int k = 0; k < steps; k++) {
            int on_beat = steps == 4 || (k & 1) == 0;
            int keep = diff == 0 ? (k % 2 == 0 || rnd(10) < 3) : on_beat ? 1 : rnd(10) < (diff == 2 ? 6 : 3);
            if (diff == 0 && steps == 8) keep = on_beat && (k % 4 == 0 || rnd(10) < 3);
            if (!keep) continue;
            int key = base + rnd(keys);
            if (key == last && ++rep >= 2) { key = base + (key - base + 1 + rnd(keys - 1)) % keys; rep = 0; }
            else if (key != last) rep = 0;
            last = key;
            TNote *n = &g_tn[g_ntn++]; n->t = m * bar + k * (bar / steps); n->key = key; n->done = 0; n->j = -1;
        }
    }
}

/* SHOOTING STAR (G4 only): an osu!-style mouse mode. Notes appear in the play area and you aim the
   mouse: click a circle as its approach ring lands on it (CLICK), press-and-drag a comet along its
   path (SLIDER), or flick across an arrow in its direction (SWIPE). Original design + art. */
#define MAXON 2000
typedef struct { double t, t2; float x, y, x2, y2; int type; int done, j, got_head, holding; } ONote;
static ONote g_on[MAXON]; static int g_non, g_on_first; static float g_osu_ar = 0.9f;
static int g_osu_hitx, g_osu_hity; static double g_osu_hit_t = -9;   /* last hit spot, for the burst */

static void build_osu(Song *s, int diff)
{
    double beat = 60.0 / s->bpm, bar = beat * 4;
    g_rng = 0x05u ^ (unsigned)(s->bpm * 1000) ^ (unsigned)(diff * 7919);
    g_non = 0; g_on_first = 0; g_gauge = 0; g_perf_n = 0; g_perf_t = -9;
    g_osu_ar = diff == 0 ? 1.10f : diff == 1 ? 0.90f : 0.74f;
    int start = s->i1 + s->i2, b1 = start + s->st, b2 = b1 + s->brk, b3 = b2 + s->st2 + s->fin;
    double inc = diff == 0 ? beat * 2 : diff == 1 ? beat : beat * 0.5;   /* note spacing */
    float px = 480, py = 272;
    for (double tt = (double)start * bar; tt < (double)b3 * bar && g_non < MAXON - 2; tt += inc) {
        int m = (int)(tt / bar); if (m >= b1 && m < b2) continue;        /* skip the break */
        int fin = m >= b3 - s->fin;
        float nx = 0, ny = 0;
        for (int tries = 0; tries < 8; tries++) {                        /* jump, but not too tiny a jump */
            nx = 185 + rnd(590); ny = 150 + rnd(285);
            if (hypotf(nx - px, ny - py) > 95) break;
        }
        int r = rnd(100), type = 0;
        if (diff >= 1 && r < (fin ? 8 : 14)) type = 1;                   /* slider */
        else if (r < (diff == 0 ? 14 : 24)) type = 2;                    /* swipe */
        ONote *n = &g_on[g_non++]; memset(n, 0, sizeof *n);
        n->t = tt; n->x = nx; n->y = ny; n->type = type; n->j = -1;
        if (type == 1) {
            n->t2 = tt + beat * (diff == 2 ? 1.0 : 1.5);
            float ang = rnd(628) / 100.0f, L = 95 + rnd(95);
            n->x2 = clampf(nx + cosf(ang) * L, 175, 785); n->y2 = clampf(ny + sinf(ang) * L, 145, 435);
            tt += beat * 0.5;                                            /* a slider eats a little time */
            px = n->x2; py = n->y2;
        } else if (type == 2) {
            int d = rnd(4); const float dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0};
            n->x2 = dx[d]; n->y2 = dy[d]; px = nx; py = ny;             /* unit flick direction */
        } else { px = nx; py = ny; }
    }
}
static void osu_judge(ONote *n, int j)
{
    n->done = 1; n->j = j; g_count[j]++;
    if (j <= J_COOL) { g_combo++; if (g_combo > g_maxcombo) g_maxcombo = g_combo; } else g_combo = 0;
    static const int base[5] = {320, 210, 110, 30, 0};
    g_score += base[j] + (j <= J_GREAT ? g_combo * 6 : 0);
    g_last_j = j; g_flash_t = now_s(); g_osu_hitx = (int)n->x; g_osu_hity = (int)n->y; g_osu_hit_t = now_s();
    if (j <= J_GREAT) {
        burst(n->type == 1 ? n->x2 : n->x, n->type == 1 ? n->y2 : n->y, j == J_PERFECT ? 16 : 9,
              j == J_PERFECT ? C_NEON : C_NEON2, 260, 120);
        if (++g_gauge >= GAUGE_MAX) { g_gauge = 0; g_perf_n++; g_perf_t = now_s(); g_score += 50000; g_spin = 2 * PI;
            for (int k = 0; k < 6; k++) burst(W / 2 + (k - 2.5f) * 90, 250, 14, k & 1 ? C_NEON2 : C_NEON, 420, 240); sfx(S_PERFECT); }
    } else if (j >= J_BAD) g_gauge = 0;
    sfx(JSFX[j]);   /* real judgement word */
}
static int osu_grade(double a) { return a <= 0.06 ? J_PERFECT : a <= 0.11 ? J_GREAT : a <= 0.16 ? J_COOL : J_BAD; }
static void update_osu(double t)
{
    double off = g_offset_ms / 1000.0, tt = t - off;
    while (g_on_first < g_non && g_on[g_on_first].done) g_on_first++;
    /* autoplay (screenshots / demo): aim at the next note and hit it on time */
    if (g_autoplay) {
        for (int i = g_on_first; i < g_non && g_on[i].t < tt + 0.02; i++) {
            ONote *n = &g_on[i]; if (n->done) continue;
            if (n->type == 1) { if (tt >= n->t2 - 0.01) { g_ms_x = (int)n->x2; g_ms_y = (int)n->y2; osu_judge(n, J_PERFECT); } else { g_ms_x = (int)(n->x + (n->x2 - n->x) * (tt - n->t) / (n->t2 - n->t)); g_ms_y = (int)(n->y + (n->y2 - n->y) * (tt - n->t) / (n->t2 - n->t)); } }
            else if (tt >= n->t - 0.01) { g_ms_x = (int)n->x; g_ms_y = (int)n->y; osu_judge(n, J_PERFECT); }
        }
        return;
    }
    /* misses: a note whose window has fully passed */
    for (int i = g_on_first; i < g_non; i++) {
        ONote *n = &g_on[i]; if (n->done) continue;
        double end = n->type == 1 ? n->t2 : n->t;
        if (tt > end + 0.18) { g_last_dt = 9; osu_judge(n, J_MISS); }
    }
    float mx = g_ms_x, my = g_ms_y;
    /* clicking a circle or a slider head */
    if (g_ms_press) {
        int best = -1; double bd = 1e9;
        for (int i = g_on_first; i < g_non && g_on[i].t < tt + 0.2; i++) {
            ONote *n = &g_on[i]; if (n->done || n->type == 2) continue;
            if (hypotf(mx - n->x, my - n->y) > 46) continue;
            double d = fabs(tt - n->t); if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0) {
            ONote *n = &g_on[best];
            if (n->type == 0) { if (bd <= 0.18) { g_last_dt = tt - n->t; osu_judge(n, osu_grade(bd)); } }
            else { n->got_head = 1; n->holding = 1; }         /* slider: grabbed the head */
        }
    }
    /* sliders in progress: must keep the button down and the cursor near the comet */
    for (int i = g_on_first; i < g_non; i++) {
        ONote *n = &g_on[i]; if (n->done || n->type != 1 || !n->got_head) continue;
        float u = clampf((float)((tt - n->t) / (n->t2 - n->t)), 0, 1);
        float cx = n->x + (n->x2 - n->x) * u, cy = n->y + (n->y2 - n->y) * u;
        if (!g_ms_down || hypotf(mx - cx, my - cy) > 70) n->holding = 0;
        if (tt >= n->t2 - 0.02) { g_last_dt = 0; osu_judge(n, n->holding ? J_PERFECT : J_BAD); }
    }
    /* swipes: flick the mouse across the arrow in its direction, around its time */
    for (int i = g_on_first; i < g_non && g_on[i].t < tt + 0.2; i++) {
        ONote *n = &g_on[i]; if (n->done || n->type != 2) continue;
        if (tt < n->t - 0.16) continue;
        float vx = g_ms_x - g_ms_px, vy = g_ms_y - g_ms_py;
        float proj = vx * n->x2 + vy * n->y2;
        int near = hypotf(mx - n->x, my - n->y) < 70;
        if (near && proj > 14) { g_last_dt = tt - n->t; osu_judge(n, osu_grade(fabs(tt - n->t))); }
    }
}
static void touch_judge(TNote *n, int j)
{
    n->done = 1; n->j = j; g_count[j]++;
    if (j <= J_COOL) { g_combo++; if (g_combo > g_maxcombo) g_maxcombo = g_combo; } else g_combo = 0;
    static const int base[5] = {300, 200, 100, 30, 0};
    g_score += base[j] + (j <= J_GREAT ? g_combo * 5 : 0);
    g_last_j = j; g_flash_t = now_s();
    if (j <= J_GREAT) {
        burst(RING_X, LANE_Y, j == J_PERFECT ? 16 : 9, j == J_PERFECT ? C_NEON : C_NEON2, 260, 140);
        if (++g_gauge >= GAUGE_MAX) {                                     /* PERFORMANCE */
            g_gauge = 0; g_perf_n++; g_perf_t = now_s(); g_score += 50000; g_spin = 2 * PI;
            for (int k = 0; k < 6; k++) burst(W / 2 + (k - 2.5f) * 90, 250, 14, k & 1 ? C_NEON2 : C_NEON, 420, 260);
            sfx(S_PERFECT);
        }
    } else if (j >= J_BAD) g_gauge = 0;
    sfx(JSFX[j]);   /* real judgement word */
}

static void update_touch(double t)
{
    double off = g_offset_ms / 1000.0, tt = t - off;
    while (g_tn_first < g_ntn && g_tn[g_tn_first].done) g_tn_first++;
    /* missed notes */
    for (int i = g_tn_first; i < g_ntn && g_tn[i].t < tt - 0.2; i++) if (!g_tn[i].done) { g_last_dt = 9; touch_judge(&g_tn[i], J_MISS); }
    /* auto-play for screenshots */
    if (g_autoplay) for (int i = g_tn_first; i < g_ntn && g_tn[i].t <= tt + 0.01; i++) if (!g_tn[i].done && tt >= g_tn[i].t - 0.01) g_pressed |= KEYBIT[g_tn[i].key];
    unsigned keys = g_pressed; int tap = g_tap;
    if (!keys && !tap) return;
    for (int k = 0; k < 8; k++) {
        if (!(keys & KEYBIT[k]) && !(tap && k == 0)) continue;
        /* nearest undone note in the window; a tap counts for whichever key is due */
        int best = -1; double bd = 1e9;
        for (int i = g_tn_first; i < g_ntn && g_tn[i].t < tt + 0.25; i++) {
            if (g_tn[i].done || (!tap && g_tn[i].key != k) ) continue;
            double d = fabs(g_tn[i].t - tt); if (d < bd) { bd = d; best = i; }
        }
        if (best < 0) continue;
        double dt = tt - g_tn[best].t, a = fabs(dt);
        if (a > 0.2) continue;                                            /* too early: ignore, no penalty */
        g_last_dt = dt;
        touch_judge(&g_tn[best], a <= 0.05 ? J_PERFECT : a <= 0.10 ? J_GREAT : a <= 0.15 ? J_COOL : J_BAD);
        if (tap) break;
    }
}

static void key_glyph(float x, float y, float r, int key, unsigned col)
{
    float uv[6] = {0};
    if (key <= K_RIGHT) { draw_arrow(x, y, r * 0.86f, key, rgba(255, 255, 255, 255), rgba(0, 0, 0, 255)); return; }
    if (key == K_TRI) { float t[6] = {x, y - r * 0.8f, x + r * 0.75f, y + r * 0.55f, x - r * 0.75f, y + r * 0.55f}; q_tri(g_white, t, uv, rgba(235, 255, 242, 255));
                        float u[6] = {x, y - r * 0.45f, x + r * 0.45f, y + r * 0.33f, x - r * 0.45f, y + r * 0.33f}; q_tri(g_white, u, uv, col); }
    else if (key == K_CIR) { for (int k = 0; k < 20; k++) { float a0 = k * PI / 10, a1 = (k + 1) * PI / 10;
                        float o[6] = {x, y, x + cosf(a0) * r * 0.75f, y + sinf(a0) * r * 0.75f, x + cosf(a1) * r * 0.75f, y + sinf(a1) * r * 0.75f}; q_tri(g_white, o, uv, rgba(235, 255, 242, 255));
                        float i2[6] = {x, y, x + cosf(a0) * r * 0.45f, y + sinf(a0) * r * 0.45f, x + cosf(a1) * r * 0.45f, y + sinf(a1) * r * 0.45f}; q_tri(g_white, i2, uv, col); } }
    else if (key == K_CRO) { float w = r * 0.22f, L = r * 0.72f;
        for (int d = 0; d < 2; d++) { float c = 0.7071f, sx = d ? -1 : 1;
            float ax = x - L * c * sx, ay = y - L * c, bx = x + L * c * sx, by = y + L * c, nx = w * c, ny = -w * c * sx;
            float t1[6] = {ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny}, t2[6] = {ax + nx, ay + ny, bx - nx, by - ny, ax - nx, ay - ny};
            q_tri(g_white, t1, uv, rgba(235, 255, 242, 255)); q_tri(g_white, t2, uv, rgba(235, 255, 242, 255)); } }
    else { rect(x - r * 0.62f, y - r * 0.62f, r * 1.24f, r * 1.24f, rgba(235, 255, 242, 255)); rect(x - r * 0.38f, y - r * 0.38f, r * 0.76f, r * 0.76f, col); }
}
static unsigned key_col(int k)
{
    static const unsigned char c[8][3] = {{60,255,125},{60,255,125},{40,200,255},{40,200,255},{120,255,90},{255,80,190},{80,170,255},{190,120,255}};
    return rgba(c[k][0], c[k][1], c[k][2], 255);
}

static void draw_touch_hud(double t)
{
    char buf[96]; Song *s = g_song; double beat = 60.0 / s->bpm, travel = beat * 2;
    double tt = t - g_offset_ms / 1000.0;
    glass(-10, -10, W + 20, 64, 12, rgba(6, 16, 11, 215), with_a(C_NEON, 0.45f), 0.6f);
    text_fit(s->title, 18, 26, 22, C_TXT, 520); text_fit(s->artist, 18, 46, 15, C_SUB, 520);
    sprintf(buf, "%07ld", g_score); text_glow(buf, W - 18, 32, 30, C_TXT, with_a(C_NEON, 0.25f), 2);
    sprintf(buf, "TOUCH TOUCH  ·  %s  ·  %.0f BPM", DIFF_NAME[g_diff], s->bpm); text(buf, W - 18, 50, 14, C_SUB, 2);
    float len = s->len > 1 ? s->len : 1;
    rect(0, 0, W, 3, rgba(30, 40, 34, 255)); rect(0, 0, W * clampf((float)(t / len), 0, 1), 3, C_NEON);
    /* lane */
    float px = 120, pw = 720;
    glass(px, LANE_Y - 38, pw, 76, 26, rgba(8, 20, 14, 190), with_a(C_NEON, 0.7f), 1.0f);
    float ph = (float)(tt / beat - floor(tt / beat)), pulse = expf(-ph * 6);
    blend_add(1);
    for (int k = 0; k < 24; k++) {                                      /* the ring */
        float a0 = k * PI / 12, a1 = (k + 1) * PI / 12, r0 = 27 + pulse * 3, r1 = 33 + pulse * 3, uv[6] = {0};
        float q1[6] = {RING_X + cosf(a0) * r0, LANE_Y + sinf(a0) * r0, RING_X + cosf(a0) * r1, LANE_Y + sinf(a0) * r1, RING_X + cosf(a1) * r1, LANE_Y + sinf(a1) * r1};
        float q2[6] = {RING_X + cosf(a0) * r0, LANE_Y + sinf(a0) * r0, RING_X + cosf(a1) * r1, LANE_Y + sinf(a1) * r1, RING_X + cosf(a1) * r0, LANE_Y + sinf(a1) * r0};
        q_tri(g_white, q1, uv, with_a(C_NEON, 0.6f + 0.4f * pulse)); q_tri(g_white, q2, uv, with_a(C_NEON, 0.6f + 0.4f * pulse));
    }
    blend_add(0);
    /* beat lines moving with the notes */
    for (int b = 0; b < 10; b++) {
        double bt = (floor(tt / beat) + b) * beat; float x = RING_X + (float)((bt - tt) / travel) * (px + pw - 40 - RING_X);
        if (x > RING_X && x < px + pw - 20) rect(x - 1, LANE_Y - 26, 2, 52, with_a(C_SUB, 0.25f));
    }
    /* notes: drawn far-to-near so the next one is on top */
    int lastv = g_tn_first; while (lastv < g_ntn && g_tn[lastv].t < tt + travel) lastv++;
    for (int i = lastv - 1; i >= g_tn_first; i--) {
        TNote *n = &g_tn[i]; if (n->done) continue;
        float u = (float)((n->t - tt) / travel), x = RING_X + u * (px + pw - 40 - RING_X);
        if (x < RING_X - 40) continue;
        x = floorf(x + 0.5f);                    /* whole pixels: no shimmering edges while it slides */
        float r = 25; unsigned c = key_col(n->key);
        /* crisp, high-contrast note: dark rim, solid colour disc, a thin top highlight, bold white symbol */
        float uv[6] = {0};
        for (int k = 0; k < 24; k++) {
            float a0 = k * PI / 12, a1 = (k + 1) * PI / 12;
            float o[6] = {x, LANE_Y, x + cosf(a0) * (r + 3), LANE_Y + sinf(a0) * (r + 3), x + cosf(a1) * (r + 3), LANE_Y + sinf(a1) * (r + 3)};
            q_tri(g_white, o, uv, rgba(0, 0, 0, 255));
            float m[6] = {x, LANE_Y, x + cosf(a0) * r, LANE_Y + sinf(a0) * r, x + cosf(a1) * r, LANE_Y + sinf(a1) * r};
            q_tri(g_white, m, uv, mix(c, rgba(0, 0, 0, 255), 0.25f));
        }
        rrect_grad(x - r * 0.62f, LANE_Y - r * 0.86f, r * 1.24f, r * 0.5f, r * 0.25f, rgba(255, 255, 255, 70), rgba(255, 255, 255, 0), 1);
        key_glyph(x, LANE_Y, r * 0.85f, n->key, rgba(0, 0, 0, 255));
    }
    /* straight-combo gauge */
    float gx = px + 20, gy = LANE_Y + 46, gw = pw - 40;
    glass(gx, gy - 1, gw, 12, 6, rgba(10, 24, 16, 230), with_a(C_NEON, 0.5f), 0.8f);
    float f = (float)g_gauge / GAUGE_MAX;
    if (f > 0) { rrect_grad(gx + 2, gy + 1, (gw - 4) * f, 8, 4, C_NEON2, C_NEON, 0); }
    text("PERFORMANCE", gx + gw - 4, gy - 4, 11, with_a(C_SUB, 0.8f), 2);
    /* judgement */
    double since = now_s() - g_flash_t;
    if (g_last_j >= 0 && since < 0.7) {
        float pop = 1 + 0.3f * expf(-(float)since * 14), a = clampf((float)(0.7 - since) * 3, 0, 1);
        text_glow(J_NAME[g_last_j], RING_X, LANE_Y - 50, (int)(26 * pop), with_a(C_TXT, a), with_a(jcol(g_last_j), a * 0.6f), 1);
        if (g_combo > 1) { sprintf(buf, "%d COMBO", g_combo); text(buf, W * 0.79f, 250, 22, with_a(jcol(g_last_j), a), 1); }
    }
    if (now_s() - g_perf_t < 1.6) {
        float a = clampf((float)(1.6 - (now_s() - g_perf_t)) * 2, 0, 1), pop = 1 + 0.4f * expf(-(float)(now_s() - g_perf_t) * 8);
        text_glow("PERFORMANCE!", W / 2, 150, (int)(46 * pop), with_a(C_TXT, a), with_a(C_REV, a * 0.7f), 1);
        text("+50,000", W / 2, 182, 22, with_a(C_NEON, a), 1);
    }
    if (g_autoplay) text("AUTO", 18, 70, 14, C_REV, 0);
}

static void draw_osu_cursor(void)
{
    float x = g_ms_x, y = g_ms_y; float uv[6] = {0};
    for (int k = 0; k < 16; k++) { float a0 = k * PI / 8, a1 = (k + 1) * PI / 8;
        float o[6] = {x, y, x + cosf(a0) * 13, y + sinf(a0) * 13, x + cosf(a1) * 13, y + sinf(a1) * 13};
        q_tri(g_white, o, uv, rgba(255, 255, 255, g_ms_down ? 230 : 120)); }
    for (int k = 0; k < 16; k++) { float a0 = k * PI / 8, a1 = (k + 1) * PI / 8;
        float o[6] = {x, y, x + cosf(a0) * 8, y + sinf(a0) * 8, x + cosf(a1) * 8, y + sinf(a1) * 8};
        q_tri(g_white, o, uv, g_ms_down ? C_NEON : rgba(40, 40, 46, 255)); }
}
static void ring(float x, float y, float r, float thick, unsigned c)
{
    float uv[6] = {0};
    for (int k = 0; k < 32; k++) { float a0 = k * PI / 16, a1 = (k + 1) * PI / 16;
        float q1[6] = {x + cosf(a0) * r, y + sinf(a0) * r, x + cosf(a0) * (r + thick), y + sinf(a0) * (r + thick), x + cosf(a1) * (r + thick), y + sinf(a1) * (r + thick)};
        float q2[6] = {x + cosf(a0) * r, y + sinf(a0) * r, x + cosf(a1) * (r + thick), y + sinf(a1) * (r + thick), x + cosf(a1) * r, y + sinf(a1) * r};
        q_tri(g_white, q1, uv, c); q_tri(g_white, q2, uv, c); }
}
static void disc(float x, float y, float r, unsigned c)
{
    float uv[6] = {0};
    for (int k = 0; k < 28; k++) { float a0 = k * PI / 14, a1 = (k + 1) * PI / 14;
        float o[6] = {x, y, x + cosf(a0) * r, y + sinf(a0) * r, x + cosf(a1) * r, y + sinf(a1) * r};
        q_tri(g_white, o, uv, c); }
}
/* SHOOTING STAR (osu-style, mouse): approach rings, circles, slider comets and swipe arrows */
static void draw_osu_hud(double t)
{
    char buf[96]; Song *s = g_song; double tt = t - g_offset_ms / 1000.0;
    glass(-10, -10, W + 20, 60, 12, rgba(6, 16, 11, 205), with_a(C_NEON, 0.4f), 0.6f);
    text_fit(s->title, 18, 24, 20, C_TXT, 520); text_fit(s->artist, 18, 44, 14, C_SUB, 520);
    sprintf(buf, "%07ld", g_score); text_glow(buf, W - 18, 30, 28, C_TXT, with_a(C_NEON, 0.25f), 2);
    sprintf(buf, "SHOOTING STAR  \xc2\xb7  %s  \xc2\xb7  %s", DIFF_NAME[g_diff], G4 ? "aim with the mouse" : "tap and drag"); text(buf, W - 18, 48, 13, C_SUB, 2);
    float len = s->len > 1 ? s->len : 1;
    rect(0, 0, W, 3, rgba(30, 40, 34, 255)); rect(0, 0, W * clampf((float)(t / len), 0, 1), 3, C_NEON);
    /* draw upcoming notes far-to-near so the most imminent is on top */
    int lastv = g_on_first; while (lastv < g_non && g_on[lastv].t < tt + g_osu_ar) lastv++;
    for (int i = lastv - 1; i >= g_on_first; i--) {
        ONote *n = &g_on[i]; if (n->done) continue;
        double appear = n->t - g_osu_ar;
        if (tt < appear) continue;
        float fade = clampf((float)((tt - appear) / (g_osu_ar * 0.4f)), 0, 1);
        unsigned col = n->type == 1 ? rgba(255, 120, 60, 255) : n->type == 2 ? rgba(120, 180, 255, 255) : C_NEON2;
        if (n->type == 1) {                                   /* slider: path, ends, moving comet */
            ring(n->x2, n->y2, 30, 4, with_a(col, 0.5f * fade));
            float steps = 10; for (int k = 0; k <= steps; k++) { float u = k / steps; disc(n->x + (n->x2 - n->x) * u, n->y + (n->y2 - n->y) * u, 6, with_a(col, 0.18f * fade)); }
            disc(n->x, n->y, 30, with_a(rgba(10, 16, 20, 255), fade)); ring(n->x, n->y, 30, 5, with_a(col, fade));
            if (tt >= n->t && n->got_head) { float u = clampf((float)((tt - n->t) / (n->t2 - n->t)), 0, 1);
                disc(n->x + (n->x2 - n->x) * u, n->y + (n->y2 - n->y) * u, 16, with_a(C_NEON, 0.9f)); }
            else { float ar = 30 + 70 * (1 - (float)((tt - appear) / g_osu_ar)); ring(n->x, n->y, ar, 3, with_a(rgba(255, 255, 255, 255), 0.7f * fade)); }
        } else if (n->type == 2) {                            /* swipe arrow */
            float ang = atan2f(n->y2, n->x2);
            disc(n->x, n->y, 28, with_a(rgba(10, 16, 24, 255), fade)); ring(n->x, n->y, 28, 4, with_a(col, fade));
            float uv[6] = {0}, cx = n->x, cy = n->y, c = cosf(ang), sn = sinf(ang), L = 22, Wd = 13;
            float tip[2] = {cx + c * L, cy + sn * L}, bl[2] = {cx - sn * Wd, cy + c * Wd}, br[2] = {cx + sn * Wd, cy - c * Wd};
            float tri[6] = {tip[0], tip[1], bl[0], bl[1], br[0], br[1]}; q_tri(g_white, tri, uv, rgba(235, 245, 255, (int)(255 * fade)));
            float ar = 28 + 70 * (1 - (float)((tt - appear) / g_osu_ar)); ring(n->x, n->y, ar, 3, with_a(rgba(255, 255, 255, 255), 0.6f * fade));
        } else {                                              /* hit circle + shrinking approach ring */
            disc(n->x, n->y, 30, with_a(rgba(10, 16, 20, 255), fade)); ring(n->x, n->y, 30, 5, with_a(col, fade));
            disc(n->x, n->y, 22, with_a(col, 0.35f * fade));
            float ar = 30 + 78 * (1 - clampf((float)((tt - appear) / g_osu_ar), 0, 1));
            ring(n->x, n->y, ar, 3, with_a(rgba(255, 255, 255, 255), 0.85f * fade));
        }
    }
    /* hit spark */
    if (now_s() - g_osu_hit_t < 0.25) { float a = (float)(0.25 - (now_s() - g_osu_hit_t)) * 4; ring(g_osu_hitx, g_osu_hity, 30 + (1 - a) * 30, 4, with_a(C_NEON, a)); }
    if (G4 || g_ms_down) draw_osu_cursor();
    /* performance gauge */
    float gx = 150, gy = H - 24, gw = W - 300;
    glass(gx, gy - 1, gw, 12, 6, rgba(10, 24, 16, 230), with_a(C_NEON, 0.5f), 0.8f);
    float f = (float)g_gauge / GAUGE_MAX; if (f > 0) rrect_grad(gx + 2, gy + 1, (gw - 4) * f, 8, 4, C_NEON2, C_NEON, 0);
    text("PERFORMANCE", gx + gw - 4, gy - 4, 11, with_a(C_SUB, 0.8f), 2);
    double since = now_s() - g_flash_t;
    if (g_last_j >= 0 && since < 0.6) {
        float pop = 1 + 0.3f * expf(-(float)since * 14), a = clampf((float)(0.6 - since) * 3, 0, 1);
        text_glow(J_NAME[g_last_j], g_osu_hitx, g_osu_hity - 44, (int)(24 * pop), with_a(C_TXT, a), with_a(jcol(g_last_j), a * 0.6f), 1);
    }
    if (g_combo > 1) { sprintf(buf, "%d COMBO", g_combo); text(buf, W / 2, H - 44, 20, with_a(C_NEON2, 0.9f), 1); }
    if (now_s() - g_perf_t < 1.6) {
        float a = clampf((float)(1.6 - (now_s() - g_perf_t)) * 2, 0, 1), pop = 1 + 0.4f * expf(-(float)(now_s() - g_perf_t) * 8);
        text_glow("SHOOTING STAR!", W / 2, 110, (int)(42 * pop), with_a(C_TXT, a), with_a(C_REV, a * 0.7f), 1);
        text("+50,000", W / 2, 140, 20, with_a(C_NEON, a), 1);
    }
    if (g_autoplay) text("AUTO", 18, 66, 14, C_REV, 0);
}
static void fmt_time(char *b, float s) { sprintf(b, "%d:%02d", (int)s / 60, (int)s % 60); }

/* gameplay HUD laid out like the PC game: player + score panel top-left, song + time top-right,
   a wide dark key band at the bottom with the level on the left, the beat bar under it with the
   target zone near the right end, and the judgement called out over the dancer. */
static void stage_disc_at(float cx, float cy, float rad, unsigned c)
{
    for (int k = 0; k < 20; k++) {
        float a0 = k * 2 * PI / 20, a1 = (k + 1) * 2 * PI / 20, uv[6] = {0};
        float xy[6] = {cx, cy, cx + cosf(a0) * rad, cy + sinf(a0) * rad, cx + cosf(a1) * rad, cy + sinf(a1) * rad};
        q_tri(g_white, xy, uv, c);
    }
}
#define HUD_BLUE  rgba(236, 36, 56, 255)      /* Audition 4: kinetic red HUD accent */
#define HUD_DEEP  rgba(16, 7, 11, 224)         /* ink panel base */
static void draw_hud(double t)
{
    char buf[128];
    hud_load();                                     /* load the real note sprites once */
    Song *s = g_song; double beat = 60.0 / s->bpm;
    float len = s->len > 1 ? s->len : 1;
    /* top-left: player panel */
    glass(10, 10, 300, 62, 12, HUD_DEEP, with_a(HUD_BLUE, 0.8f), 0.8f);
    text(g_style ? "COOL" : "POWERFUL", 24, 32, 13, with_a(HUD_BLUE, 1), 0);
    if (g_mode == MODE_HELL) { text("HELL", 296, 19, 13, C_REV, 2); text(DIFF_NAME[g_diff], 296, 35, 12, C_SUB, 2); }
    else text(DIFF_NAME[g_diff], 296, 32, 13, C_SUB, 2);
    sprintf(buf, "%07ld", g_score); text_glow(buf, 24, 62, 28, C_TXT, with_a(HUD_BLUE, 0.35f), 0);
    if (g_combo > 1) { sprintf(buf, "x%d", g_combo); text(buf, 296, 62, 18, rgba(255, 220, 90, 255), 2); }
    /* top-right: song + time left */
    glass(W - 370, 10, 360, 62, 12, HUD_DEEP, with_a(HUD_BLUE, 0.8f), 0.8f);
    text_fit(s->title, W - 356, 34, 18, C_TXT, 250); text_fit(s->artist, W - 356, 58, 13, C_SUB, 250);
    char tm[16]; fmt_time(tm, fmax(0, len - t)); text(tm, W - 24, 34, 18, C_TXT, 2);
    sprintf(buf, "%.0f BPM", s->bpm); text(buf, W - 24, 58, 13, C_SUB, 2);
    rect(W - 356, 64, 332, 3, rgba(20, 30, 50, 255)); rect(W - 356, 64, 332 * clampf((float)(t / len), 0, 1), 3, HUD_BLUE);

    /* bottom key band */
    float py = 446;
    if (G4) rect_v(0, py - 44, W, 98, rgba(10, 10, 12, 170), rgba(0, 0, 0, 235));
    else rect_v(0, py - 44, W, 98, rgba(18, 6, 10, 150), rgba(4, 2, 4, 235));
    rect(0, py - 44, W, 2, with_a(HUD_BLUE, 0.8f));
    a4_plate(0, py - 44, 150, 2, 40, with_a(A4_RED, 0.9f));   /* kinetic red streak on the band edge */
    Seq *q = g_cur < g_nseq ? &g_seq[g_cur] : NULL;
    int show = q && t >= q->start - 0.25;
    glass(14, py - 30, 92, 60, 12, rgba(40, 12, 18, 235), HUD_BLUE, 0.9f);
    text("LEVEL", 60, py - 10, 11, C_SUB, 1);
    sprintf(buf, "%d", show ? q->n : 0); text_glow(buf, 60, py + 22, 28, C_TXT, with_a(HUD_BLUE, 0.4f), 1);
    if (show) {
        float sz = q->n > 9 ? 22 : 25, gap = sz * 2.3f, x0 = W / 2 + 40 - gap * (q->n - 1) / 2;
        float shake = (now_s() - g_wrong_t < 0.2) ? sinf((float)(now_s() * 90)) * 5 : 0;
        int next = g_inpos;                                 /* the tile to press now: give it a pop */
        /* FLASH BEAT: show the arrows only briefly, then hide them - press from memory */
        double rt = q->target - q->start;
        int flash_hide = (g_mode == MODE_FLASH) && t > q->start + rt * 0.40;
        if (g_mode == MODE_FLASH) {
            if (!flash_hide) text_glow("MEMORIZE", W / 2 + 40, py - 52, 18, A4_WHT, with_a(A4_RED, 0.7f), 1);
            else text_glow("RECALL!", W / 2 + 40, py - 52, 18, A4_WHT, with_a(A4_RED, 0.8f), 1);
        }
        for (int i = 0; i < q->n; i++) {
            int done = i < g_inpos, rev = q->arrows[i] & 4, dir = q->arrows[i] & 3;
            float x = x0 + i * gap + shake;
            if (flash_hide && !done) {                      /* hidden tile: a red "?" slot */
                int active = (i == next);
                glass(x - sz * 0.98f, py - sz * 0.98f, sz * 1.96f, sz * 1.96f, 8,
                      active ? rgba(70, 16, 24, 235) : rgba(28, 12, 18, 210), with_a(A4_RED, active ? 0.9f : 0.5f), active ? 0.9f : 0.5f);
                text("?", x, py + sz * 0.5f, (int)(sz * 1.3f), with_a(A4_WHT, active ? 0.9f : 0.5f), 1);
                continue;
            }
            if (g_tex_notes) {                              /* faithful: the game's own note sprites */
                float pop = (i == next && !done) ? 1.0f + 0.10f * sinf((float)(now_s() * 6)) : 1.0f;
                int state = done ? 2 : rev ? 1 : 0;
                if (i == next && !done)                     /* soft glow ring behind the active note */
                    { blend_add(1); stage_disc_at(x, py, sz * 1.35f, with_a(rev ? rgba(255, 90, 60, 255) : HUD_BLUE, 0.28f)); blend_add(0); }
                draw_note_tile(x, py, sz * 1.02f * pop, dir, state, done ? 0.55f : 1.0f);
            } else {
                glass(x - sz * 0.98f, py - sz * 0.98f, sz * 1.96f, sz * 1.96f, 8,
                      done ? rgba(20, 24, 34, 220) : rev ? rgba(120, 20, 40, 235) : rgba(20, 50, 120, 235),
                      done ? rgba(70, 80, 100, 200) : rgba(230, 240, 255, 255), done ? 0.3f : 0.9f);
                draw_arrow(x, py, sz * 0.78f, q->arrows[i], done ? rgba(70, 80, 100, 255) : rgba(255, 255, 255, 255),
                           done ? rgba(40, 46, 60, 255) : rev ? rgba(255, 90, 110, 255) : HUD_BLUE);
            }
        }
        if (q->finish) text_glow("FINISH MOVE", W / 2 + 40, py - 52, 18, C_TXT, with_a(rgba(255, 200, 60, 255), 0.6f), 1);
    } else if (g_cur < g_nseq) {
        double wait = g_seq[g_cur].start - t;
        int lead = g_cur == 0 || (g_cur > 0 && g_seq[g_cur].start - g_seq[g_cur - 1].end > 4 * beat);
        if (lead && wait > 0 && wait < 4 * beat) { sprintf(buf, "READY  %d", (int)(wait / beat) + 1); text(buf, W / 2 + 40, py + 9, 24, C_SUB, 1); }
        else if (g_cur > 0 && wait > 4 * beat * 2) text("BREAK TIME", W / 2 + 40, py + 9, 24, C_SUB, 1);
    }
    /* beat bar: a ball runs left to right; press when it is inside the lit zone */
    float by = py + 42, bw = 600, bx = W / 2 + 40 - bw / 2;
    glass(bx - 4, by - 8, bw + 8, 16, 8, rgba(2, 6, 16, 240), with_a(HUD_BLUE, 0.7f), 0.6f);
    if (q) {
        float tot = (float)(q->end - q->start), tx = bx + bw * (float)(q->target - q->start) / tot;
        int nb = (int)(tot / beat + 0.5);
        for (int b = 1; b < nb; b++) rect(bx + bw * (float)(b * beat / tot) - 1, by - 5, 2, 10, rgba(90, 110, 150, 200));
        blend_add(1); rect(tx - 12, by - 7, 24, 14, rgba(255, 200, 60, 150)); blend_add(0);
        rect(tx - 1, by - 9, 2, 18, rgba(255, 230, 140, 255));
        float cur = clampf((float)((t - g_offset_ms / 1000.0 - q->start) / tot), 0, 1), cx = bx + bw * cur;
        rect_v(bx, by - 3, cx - bx, 6, with_a(HUD_BLUE, 0.2f), with_a(HUD_BLUE, 0.8f));
        blend_add(1); stage_disc_at(cx, by, 11, rgba(140, 200, 255, 200)); blend_add(0);
        stage_disc_at(cx, by, 5, rgba(255, 255, 255, 255));
    }
    text("\xc3\x97", bx - 10, by + 6, 16, C_SUB, 2);
    /* judgement over the dancer */
    double since = now_s() - g_flash_t;
    if (g_tex_hit && g_last_j >= 0 && g_last_j <= J_GREAT && since < 0.34) {   /* the game's own close-note spark */
        float k = (float)(since / 0.34), a = (1 - k) * (g_last_j == J_PERFECT ? 1.0f : 0.7f);
        float r = 46 + 60 * k; unsigned c = rgba(255, 255, 255, (int)(a * 255));
        blend_add(1);
        q_quad4(g_tex_hit, W / 2 - r, 150 - r * 0.5f, W / 2 + r, 150 + r * 0.5f, 0, 0, 1, 1, c, c, c, c);
        blend_add(0);
    }
    if (g_last_j >= 0 && since < 0.9) {
        float pop = 1 + 0.35f * expf(-(float)since * 14), a = clampf((float)(0.9 - since) * 3, 0, 1);
        if (g_combo > 1 && g_last_j != J_MISS) sprintf(buf, "%s x%d", J_NAME[g_last_j], g_combo); else sprintf(buf, "%s", J_NAME[g_last_j]);
        text_glow(buf, W / 2, 150, (int)(42 * pop), with_a(C_TXT, a), with_a(jcol(g_last_j), a * 0.7f), 1);
        if (fabs(g_last_dt) < 1.0) {
            sprintf(buf, "%s %+d ms", g_last_dt < 0 ? "EARLY" : "LATE", (int)(g_last_dt * 1000));
            text(buf, W / 2, 178, 14, with_a(C_SUB, a), 1);
        }
    }
    if (g_autoplay) text("AUTO", 24, 92, 14, C_REV, 0);
}

static int g_accent;
static const char *ACCENT_NAME[5] = {"NEON GREEN", "ICE CYAN", "HOT PINK", "GOLD", "CRIMSON"};
static void apply_accent(void)
{
    if (G4) return;                     /* the G4 build has one fixed Aqua-style colour scheme */
    static const unsigned char A[5][2][3] = {{{60,255,125},{40,200,255}}, {{40,220,255},{120,140,255}}, {{255,70,190},{255,150,80}},
                                             {{255,210,70},{255,120,60}}, {{255,60,80},{255,170,60}}};
    int a = g_accent < 0 || g_accent > 4 ? 0 : g_accent;
    C_NEON = rgba(A[a][0][0], A[a][0][1], A[a][0][2], 255); C_NEON2 = rgba(A[a][1][0], A[a][1][1], A[a][1][2], 255);
    C_BG1 = rgba(A[a][0][0] / 25, A[a][0][1] / 9 + 2, A[a][0][2] / 12 + 2, 255);
}

/* ---- WARDROBE: swap hair / top / bottom / shoes among the pieces exported from your install,
   and pick the glow colour used for the UI, trails and backup crew */
static int g_wrow;
static const char *SLOT_NAME[4] = {"HAIR", "TOP", "BOTTOM", "SHOES"};
static int slot_count(int sl) { int n = 0; for (int g = 0; g < g_ngroups; g++) if (g_groups[g].slot == sl) n++; return n; }
static void slot_step(int sl, int dir)
{
    int list[96], n = 0, cur = 0;
    for (int g = 0; g < g_ngroups; g++) if (g_groups[g].slot == sl) { if (g == g_wear[sl]) cur = n; list[n++] = g; }
    if (n < 2) return;
    wear(sl, list[(cur + dir + n) % n]);
}
static int g_bidx_ready, CB[24];
static void save_settings(void);
static void switch_style(void)
{
    g_style = !g_style;
    g_cool_missing = 0; unload_avatar(); load_avatar();
    if (g_style && B_HEAD < 0) {          /* an old, broken Cool export (face only, no body): don't show it */
        g_style = 0; unload_avatar(); load_avatar(); g_cool_missing = 1;
    }
    if (g_cool_missing) { snprintf(g_toast, sizeof g_toast, "Cool style not exported yet - run build_A2V.bat again"); g_toast_t = now_s(); }
    reset_dances(); g_bidx_ready = 0; g_trail_bones[0] = -2; g_player_mvp_ok = 0;
    save_settings();
}
static void update_wardrobe(void)
{
    if (g_pressed & B_UP) { g_wrow = (g_wrow + 4) % 5; sfx(S_TICK); }
    if (g_pressed & B_DOWN) { g_wrow = (g_wrow + 1) % 5; sfx(S_TICK); }
    int d = (g_pressed & B_RIGHT) ? 1 : (g_pressed & B_LEFT) ? -1 : 0;
    for (int r = 0; r < 5; r++) {                                     /* touch: tap ◀ or ▶ on a row */
        if (tapped(40, 120 + r * 62, 70, 50)) { g_wrow = r; d = -1; }
        if (tapped(360, 120 + r * 62, 70, 50)) { g_wrow = r; d = 1; }
    }
    if (d) {
        if (g_wrow < 4) slot_step(g_wrow, d); else { g_accent = (g_accent + d + 5) % 5; apply_accent(); }
        sfx(S_TICK);
    }
    if ((g_pressed & (B_BACK | B_OK)) || tapped(40, 440, 390, 44)) { save_settings(); g_state = ST_TITLE; sfx(S_OK); }
}
static void draw_dancer(double t, float beat, float x, int big, int dancing);
static void draw_wardrobe(double t)
{
    draw_stage(t, (float)t, 0.3f);
    rect(0, 0, W, H, OVERLAY(90));
    text_glow("WARDROBE", 40, 80, 34, C_TXT, with_a(C_NEON, 0.3f), 0);
    char buf[160];
    for (int r = 0; r < 5; r++) {
        float y = 120 + r * 62; int sel = r == g_wrow;
        glass(40, y, 390, 52, 14, sel ? mix(C_NEON, rgba(0, 0, 0, 255), 0.45f) : rgba(10, 22, 16, 200), sel ? C_NEON : rgba(60, 110, 80, 140), sel ? 1 : 0.5f);
        text(r < 4 ? SLOT_NAME[r] : "GLOW", 58, y + 21, 13, C_SUB, 0);
        if (r < 4) {
            int n = slot_count(r), g = g_wear[r];
            if (g >= 0) text_fit(g_groups[g].label, 58, y + 42, 17, C_TXT, 290);
            else text("-", 58, y + 42, 17, C_TXT, 0);
            sprintf(buf, "%d", n); text(buf, 420, y + 21, 12, C_SUB, 2);
        } else {
            text(ACCENT_NAME[g_accent], 58, y + 42, 17, C_TXT, 0);
            rrect_grad(330, y + 16, 60, 20, 10, C_NEON, C_NEON2, 0);
        }
        text("◀", 22, y + 34, 16, sel ? C_TXT : C_SUB, 0); text("▶", 436, y + 34, 16, sel ? C_TXT : C_SUB, 0);
    }
    glass(40, 440, 390, 44, 14, rgba(20, 60, 40, 230), C_NEON, 0.9f);
    text("DONE", 235, 469, 18, C_TXT, 1);
    text("▲▼ choose   ◀▶ change   × / ○ done", 40, 520, 13, C_SUB, 0);
    /* what was found on the memory card, so a missing or broken wardrobe is easy to see */
    if (!g_ward_found) sprintf(buf, "no avatar/wardrobe.txt found - only your current outfit");
    else sprintf(buf, "wardrobe: %d of %d pieces loaded%s%s", g_ward_loaded, g_ward_listed, g_ward_err[0] ? "  ·  " : "", g_ward_err);
    text_fit(buf, 40, 104, 12, g_ward_found && g_ward_loaded ? C_SUB : C_REV, 520);
    q_flush();
    draw_dancer(t, (float)t * 2, 1.15f, 0, 0);
}

static void save_settings(void)
{
    FILE *f = fopen(path("settings.txt"), "w"); if (!f) return;
    fprintf(f, "# A2O settings - edit with any text editor, no rebuild needed.\n");
    fprintf(f, "# cel: 1 = toon shading on, 0 = off.   outline: 1 = outline on, 0 = off.\n");
    fprintf(f, "# lowpoly: 0 full detail, 1 light / 2 medium / 3 strong (reduces avatar polys to cut dance lag).\n");
    fprintf(f, "lowpoly %d\n", g_lowpoly);
    fprintf(f, "offset %d\navatar %d\ncrew %d\nstage %d\naccent %d\nstyle %d\nres %d\ncel %d\noutline %d\n", g_offset_ms, g_av_mode, g_crew, g_stage, g_accent, g_style, g_res < 0 ? (G4 ? 0 : 1) : g_res, g_cel, g_outline);
    for (int sl = 0; sl < 4; sl++) if (g_wear[sl] >= 0) fprintf(f, "wear%d %s\n", sl, g_groups[g_wear[sl]].file);
    fclose(f);
}
static void load_settings(void)
{
    char *st = read_file(path("settings.txt"), NULL);
    if (!st) { save_settings(); return; }   /* first run: drop an editable config file with defaults */
    char *save = NULL;
    for (char *ln = strtok_r(st, "\r\n", &save); ln; ln = strtok_r(NULL, "\r\n", &save)) {
        int v; char f[64];
        if (sscanf(ln, "offset %d", &v) == 1) g_offset_ms = v;
        else if (sscanf(ln, "avatar %d", &v) == 1 && v >= 0 && v <= 2) g_av_mode = v;
        else if (sscanf(ln, "crew %d", &v) == 1) g_crew = v != 0;
        else if (sscanf(ln, "stage %d", &v) == 1 && v >= 0 && v < 64) g_stage = v;
        else if (sscanf(ln, "style %d", &v) == 1) g_style = 0;   /* style selection removed: single avatar */
        else if (sscanf(ln, "accent %d", &v) == 1 && v >= 0 && v < 5) g_accent = v;
        else if (sscanf(ln, "res %d", &v) == 1 && v >= 0 && v < 6) g_res = v;
        else if (sscanf(ln, "cel %d", &v) == 1) g_cel = v != 0;
        else if (sscanf(ln, "outline %d", &v) == 1) g_outline = v != 0;
        else if (sscanf(ln, "lowpoly %d", &v) == 1 && v >= 0 && v <= 3) g_lowpoly = v;
        else if (sscanf(ln, "wear%d %63s", &v, f) == 2 && v >= 0 && v < 4)
            for (int g = 0; g < g_ngroups; g++) if (g_groups[g].slot == v && !strcmp(g_groups[g].file, f)) wear(v, g);
    }
    free(st);
}

/* ---- Frutiger-Aero menu theme (Vita): swap in a light aqua palette while a menu draws ---- */
static unsigned AERO_SAVED[8];
static void aero_push(void)
{
    if (G4) return;
    g_aero_now = 1;
    AERO_SAVED[0] = C_NEON; AERO_SAVED[1] = C_NEON2; AERO_SAVED[2] = C_DIM; AERO_SAVED[3] = C_TXT;
    AERO_SAVED[4] = C_SUB; AERO_SAVED[5] = C_BG0; AERO_SAVED[6] = C_BG1; AERO_SAVED[7] = C_REV;
    C_NEON = rgba(0, 140, 222, 255); C_NEON2 = rgba(120, 210, 255, 255); C_DIM = rgba(180, 205, 225, 255);
    C_TXT = rgba(18, 46, 74, 255); C_SUB = rgba(78, 120, 156, 255); C_BG0 = rgba(200, 232, 255, 255);
    C_BG1 = rgba(242, 251, 255, 255); C_REV = rgba(255, 120, 55, 255);
}
/* Audition 4 theme: dark kinetic red/ink. Keeps g_aero_now=0 so glass() uses its dark path. */
static int g_a4_now;
static void a4_push(void)
{
    if (G4) return;
    g_a4_now = 1;
    AERO_SAVED[0] = C_NEON; AERO_SAVED[1] = C_NEON2; AERO_SAVED[2] = C_DIM; AERO_SAVED[3] = C_TXT;
    AERO_SAVED[4] = C_SUB; AERO_SAVED[5] = C_BG0; AERO_SAVED[6] = C_BG1; AERO_SAVED[7] = C_REV;
    C_NEON = rgba(222, 12, 32, 255); C_NEON2 = rgba(255, 70, 90, 255); C_DIM = rgba(70, 30, 38, 255);
    C_TXT = rgba(246, 240, 242, 255); C_SUB = rgba(206, 150, 162, 255); C_BG0 = rgba(20, 8, 12, 255);
    C_BG1 = rgba(8, 4, 6, 255); C_REV = rgba(255, 210, 60, 255);
}
static void a4_pop(void)
{
    if (G4 || !g_a4_now) return;
    C_NEON = AERO_SAVED[0]; C_NEON2 = AERO_SAVED[1]; C_DIM = AERO_SAVED[2]; C_TXT = AERO_SAVED[3];
    C_SUB = AERO_SAVED[4]; C_BG0 = AERO_SAVED[5]; C_BG1 = AERO_SAVED[6]; C_REV = AERO_SAVED[7];
    g_a4_now = 0;
}
static void aero_pop(void)
{
    if (G4 || !g_aero_now) return;
    C_NEON = AERO_SAVED[0]; C_NEON2 = AERO_SAVED[1]; C_DIM = AERO_SAVED[2]; C_TXT = AERO_SAVED[3];
    C_SUB = AERO_SAVED[4]; C_BG0 = AERO_SAVED[5]; C_BG1 = AERO_SAVED[6]; C_REV = AERO_SAVED[7];
    g_aero_now = 0;
}
/* sky gradient, soft light blooms, and glossy bubbles drifting up - the Frutiger Aero signature */
static void aero_bubble(float cx, float cy, float rad, float al)
{
    disc(cx, cy, rad, with_a(rgba(180, 225, 255, 255), 0.22f * al));
    for (int k = 0; k < 24; k++) { float a0 = k * PI / 12, a1 = (k + 1) * PI / 12, uv[6] = {0};
        float q1[6] = {cx + cosf(a0) * (rad - 2), cy + sinf(a0) * (rad - 2), cx + cosf(a0) * rad, cy + sinf(a0) * rad, cx + cosf(a1) * rad, cy + sinf(a1) * rad};
        float q2[6] = {cx + cosf(a0) * (rad - 2), cy + sinf(a0) * (rad - 2), cx + cosf(a1) * rad, cy + sinf(a1) * rad, cx + cosf(a1) * (rad - 2), cy + sinf(a1) * (rad - 2)};
        q_tri(g_white, q1, uv, with_a(rgba(255, 255, 255, 255), 0.5f * al)); q_tri(g_white, q2, uv, with_a(rgba(255, 255, 255, 255), 0.5f * al)); }
    disc(cx - rad * 0.32f, cy - rad * 0.38f, rad * 0.30f, with_a(rgba(255, 255, 255, 255), 0.85f * al));   /* highlight */
    disc(cx + rad * 0.28f, cy + rad * 0.33f, rad * 0.16f, with_a(rgba(210, 240, 255, 255), 0.5f * al));    /* bounce light */
}
static void aero_bg(double t)
{
    rect_v(0, 0, W, H * 0.62f, rgba(96, 178, 240, 255), rgba(196, 232, 255, 255));   /* sky */
    rect_v(0, H * 0.60f, W, H * 0.40f, rgba(224, 244, 255, 255), rgba(248, 253, 255, 255));
    blend_add(1);
    disc(W * 0.26f, 70, 240, rgba(255, 255, 255, 60)); disc(W * 0.8f, 40, 180, rgba(190, 230, 255, 70));   /* light blooms */
    blend_add(0);
    rect_v(0, H * 0.58f, W, 46, rgba(255, 255, 255, 150), rgba(255, 255, 255, 0));   /* glossy horizon band */
    for (int i = 0; i < 12; i++) {
        float sp = 12 + (i * 37 % 20), ph = i * 0.6f;
        float x = 40 + (i * 149 % (W - 80)) + sinf((float)t * 0.5f + ph) * 18;
        float y = H + 40 - fmodf((float)t * sp + i * 97, H + 120);
        aero_bubble(x, y, 11 + (i * 53 % 30), 0.85f);
    }
    rect_v(0, 0, W, H, rgba(255, 255, 255, 0), rgba(255, 255, 255, 0));              /* (reserved) */
}
/* ===================  AUDITION 4  -  kinetic "Persona-5" styled UI  =================== */
/* the animated A4 backdrop: ink base, drifting red diagonals, halftone, floating shards */
static void a4_bg(double t, float energy)
{
    rect_v(0, 0, W, H, A4_INK2, A4_INK);
    float span = W + 520;
    for (int i = 0; i < 6; i++) {                                   /* parallax red/ink diagonals */
        float sp = 26 + i * 15 + energy * 40;
        float off = fmodf((float)t * sp + i * 237.0f, span) - 360;
        unsigned c = (i & 1) ? A4_RED2 : rgba(26, 9, 14, 255);
        a4_skew(off, 90 + i * 22, 230, with_a(c, i & 1 ? 0.92f : 0.8f));
    }
    blend_add(1);                                                   /* halftone glow dots along a diagonal */
    for (int i = 0; i < 22; i++) {
        float p = fmodf((float)t * 40 + i * 71.0f, span) - 260;
        float x = p, y = H - 40 - (p * 0.33f);
        disc(x, y, 5 + (i * 29 % 9), with_a(A4_RED, 0.5f));
    }
    blend_add(0);
    for (int i = 0; i < 7; i++) {                                   /* slow drifting white/red shards */
        float ph = i * 1.7f, sp = 10 + (i * 37 % 14);
        float x = 60 + (i * 157 % (W - 120)) + sinf((float)t * 0.4f + ph) * 40;
        float y = H + 60 - fmodf((float)t * sp + i * 123, H + 160);
        a4_shard(x, y, 10 + (i * 19 % 16), (float)t * 0.6f + ph, with_a(i & 1 ? A4_RED : A4_WHT, 0.5f));
    }
}
/* draw a string one glyph per call (each its own atlas upload) so big headings never hit the
   multi-glyph row-wrap corruption. align: 0 left (x is left), 1 centre. returns total width. */
static float a4_text(const char *s, float x, float y, int px, unsigned col, int centre)
{
    float ww = text_w(s, px);
    float cx = centre ? x - ww / 2 : x;
    char ch[2] = {0, 0};
    for (const char *p = s; *p; p++) { ch[0] = *p; cx += text(ch, cx, y, px, col, 0); }
    return ww;
}
/* a parallelogram slab by top-left corner, width/height, skew and colour */
static void a4_slab(float x, float y, float w, float h, float sk, unsigned c)
{
    float pa[6] = { x + sk, y, x + w + sk, y, x + w, y + h };
    float pb[6] = { x + sk, y, x + w, y + h, x, y + h };
    q_tri3(pa, c, c, c); q_tri3(pb, c, c, c);
}
/* a 6-point burst (two opposed triangles) - an emblem mark */
static void a4_burst(float cx, float cy, float r, float rot, unsigned c)
{
    a4_shard(cx, cy, r, rot, c); a4_shard(cx, cy, r, rot + 3.14159f, c);
}
/* the AUDITION 4 logo lockup: depth shadow, white edge, burst emblem, tagline bar */
static void a4_logo(float cx, float cy, double t)
{
    float bob = sinf((float)t * 1.6f) * 4; cy += bob;
    float ww = text_w("AUDITION", 72);
    float sx = cx - ww / 2 - 10, sw = ww + 26, sy = cy - 52, sh = 70, sk = 18;
    a4_slab(sx + 7, sy + 9, sw, sh, sk, rgba(70, 0, 10, 235));           /* drop shadow (depth) */
    a4_slab(sx - 3, sy - 3, sw + 6, sh + 6, sk, A4_WHT);                 /* white outline border */
    a4_slab(sx, sy, sw, sh, sk, A4_RED);                                 /* main red plate */
    a4_slab(sx, sy, sw, 5, sk, with_a(A4_WHT, 0.9f));                    /* top edge highlight */
    a4_slab(sx, sy + sh - 4, sw, 4, sk, rgba(90, 0, 12, 255));           /* bottom shade */
    /* small accent slash, upper-left of the mark */
    a4_shard(sx + 6, sy - 10, 13, (float)t * 0.8f, A4_WHT);
    a4_text("AUDITION", cx - 6, cy, 72, A4_WHT, 1);
    /* the "4" as a layered burst emblem to the right */
    float bx = cx + ww / 2 + 36, by = cy - 2;
    blend_add(1); a4_burst(bx, by, 60 + 4 * sinf((float)t * 2.2f), (float)t * 0.25f, with_a(A4_RED, 0.3f)); blend_add(0);
    a4_burst(bx, by, 50, 0.2f, A4_WHT);
    a4_burst(bx, by, 42, 0.2f, A4_RED2);
    a4_burst(bx, by, 34, 0.2f + 0.5f, A4_RED);
    a4_text("4", bx, by + 17, 56, A4_WHT, 1);
    /* tagline bar with flanking ticks */
    float ty = cy + 42;
    a4_slab(cx - 118, ty, 236, 24, 10, rgba(16, 7, 11, 235));
    a4_shard(cx - 128, ty + 12, 8, 0, A4_RED); a4_shard(cx + 130, ty + 12, 8, 3.14159f, A4_RED);
    text("F O R   P S   V I T A", cx, ty + 17, 15, A4_WHT, 1);
}
static void draw_title(double t)
{
    float e = 0.5f + 0.5f * sinf((float)t * 2);
    if (G4) { draw_stage(t, (float)t, e * 0.5f); rect(0, 0, W, H, OVERLAY(120)); }
    else { a4_push(); a4_bg(t, 0.15f); }
    /* big diagonal title slash */
    a4_skew(-160, 640, 230, with_a(A4_RED, 0.14f));
    a4_logo(300, 196, t);
    if (((int)(t * 2)) & 1) {
        float pw = 300, px = W / 2 - pw / 2, py = 388;
        a4_shard(px - 8, py + 16, 14, (float)t, A4_WHT);
        text(G4 ? "PRESS  SPACE  TO START" : "PRESS   X   TO START", W / 2 + 6, py + 22, 22, A4_WHT, 1);
    }
    char b[96];
    if (g_dance_next < g_ndance_names) sprintf(b, "%d tracks   loading dance moves %d / %d", g_nsongs, g_dance_next, g_ndance_names);
    else sprintf(b, "%d tracks   %s   %d dance moves", g_nsongs, g_nparts ? "avatar ready" : "no avatar", g_nclips);
    text(b, W / 2, 520, 14, with_a(A4_WHT, 0.7f), 1);
    if (!g_nsongs) text(PLAT_NOSONG, W / 2, 476, 16, A4_RED, 1);
    a4_pop();
}


static double g_preview_t; static int g_preview_for = -1;
/* ---- pixel-exact PC Audition 2 UI skin (kept available, OFF by default) ----
   Audition 4 ships the new kinetic UI, so the AU2 PC skin is disabled unless explicitly built
   with -DA2_AU2 (legacy A2O look). */
#if defined(A2_AU2)
static int g_au2 = 1;
#else
static int g_au2 = 0;
#endif
static GLuint g_au2_list, g_au2_title, g_au2_result, g_au2_opt; static int g_au2_tried;
static float g_rc_cel[4], g_rc_out[4];   /* live toggle-row hitboxes, set by whichever options draw runs */
/* Load an Au2 texture: prefer the data folder (ux0:data/A2V/au2/), then fall back to the
   copy baked into the VPK itself so a VPK-only install still gets the skin. */
static GLuint au2_tex(const char *name)
{
    int a; char rel[96];
    snprintf(rel, sizeof rel, "au2/%s", name);
    GLuint t = load_dds(path(rel), &a);                 /* ux0:data/A2V/au2/<name>  */
    if (t) return t;
#if defined(__vita__)
    char ap[96]; snprintf(ap, sizeof ap, "app0:/au2/%s", name);  /* bundled inside the VPK */
    t = load_dds(ap, &a);
#endif
    return t;
}
static void au2_load(void)
{
    if (g_au2_tried) return; g_au2_tried = 1;
    g_au2_list   = au2_tex("window_13.dds");       /* song-list table */
    g_au2_title  = au2_tex("login_background.dds"); /* title backdrop  */
    g_au2_result = au2_tex("window_08.dds");       /* results panel    */
    g_au2_opt    = au2_tex("popup_21.dds");        /* settings dialog  */
}
static int au2_ok(void) { au2_load(); return g_au2 && g_au2_list; }  /* skin on + assets present */
/* the 4:3 play box centred on the Vita's 16:9 screen (black side bars) */
static void au2_box(float *px, float *py, float *pw, float *ph)
{ *ph = H; *pw = H * 4.0f / 3.0f; *px = (W - *pw) / 2; *py = 0; }

static void draw_select_au2(double t)
{
    (void)t; au2_load();
    rect(0, 0, W, H, rgba(8, 6, 16, 255));                         /* black-ish pillarbox bg */
    float bx, by, bw, bh; au2_box(&bx, &by, &bw, &bh);
    /* the window_13 panel content is 506x454 inside a 512 texture; draw it centred in the 4:3 box */
    float ph = bh * 0.92f, pw = ph * 506.0f / 454.0f, px = bx + (bw - pw) / 2, py = by + bh * 0.04f;
    unsigned wc = rgba(255, 255, 255, 255);
    if (g_au2_list) q_quad4(g_au2_list, px, py, px + pw, py + ph, 0, 0, 506 / 512.0f, 454 / 512.0f, wc, wc, wc, wc);
    q_flush();
    /* overlay the live song titles into the panel's rows (table body starts ~y56, rows ~24px, of 454) */
    float rowh = ph * 24.0f / 454.0f, ty0 = py + ph * 58.0f / 454.0f, tx = px + pw * 0.14f;
    int rows = (int)((ph * (440 - 58) / 454.0f) / rowh); if (rows < 1) rows = 1;
    int top = g_sel - rows / 2; if (top > g_nview - rows) top = g_nview - rows; if (top < 0) top = 0;
    for (int r = 0; r < rows && top + r < g_nview; r++) {
        int i = top + r; Song *s = &g_songs[g_view[i]]; float y = ty0 + r * rowh;
        if (i == g_sel) rect(px + pw * 0.06f, y + rowh * 0.08f, pw * 0.88f, rowh * 0.9f, rgba(255, 215, 80, 150));
        unsigned tc = rgba(15, 12, 24, 255);                       /* black: readable on the light panel */
        text_fit(s->title, tx, y + rowh * 0.72f, 13, tc, pw * 0.52f);
        if (s->best[g_diff]) text(s->grade[g_diff], px + pw * 0.80f, y + rowh * 0.72f, 13, tc, 1);
    }
    q_flush();
}

static void draw_select(double t)
{
    if (G4) { draw_stage(t, (float)t * 0.5f, 0.2f); rect(0, 0, W, H, OVERLAY(120)); }
    else { a4_push(); a4_bg(t, 0.08f); }
    char buf[160];
    /* list */
    float lx = 24, ly = 70, rowh = 38; int rows = 11;
    a4_plate(lx - 8, 30, 300, 30, 14, with_a(A4_RED, 0.95f));   /* header tab */
    if (*g_search) { snprintf(buf, sizeof buf, "SEARCH: %s", g_search); text_fit(buf, lx, 50, 19, A4_WHT, 380); }
    else text(FILTER_NAME[g_filter], lx, 50, 19, A4_WHT, 0);
    if (!g_nview && *g_search) text(G4 ? "no songs match - press F to change the search" : "no songs match - START to change the search", lx, 110, 16, A4_WHT, 0);
    sprintf(buf, "%d", g_nview); text(buf, lx + 420, 50, 16, with_a(A4_WHT, 0.8f), 2);
    int top = g_sel - rows / 2; if (top > g_nview - rows) top = g_nview - rows; if (top < 0) top = 0;
    for (int r = 0; r < rows && top + r < g_nview; r++) {
        int i = top + r; Song *s = &g_songs[g_view[i]]; float y = ly + r * rowh;
        int sel = i == g_sel;
        if (sel) { a4_plate(lx - 6, y, 440, rowh - 4, 14, A4_RED); rect(lx - 6, y, 440, rowh - 4, with_a(A4_WHT, 0.0f)); }
        else a4_plate(lx - 6, y, 440, rowh - 4, 10, rgba(18, 10, 14, 180));
        if (s->a2o) rect(lx, y + 8, 5, rowh - 20, A4_WHT);
        text_fit(s->title, lx + 12, y + 18, 17, sel ? A4_WHT : with_a(A4_WHT, 0.82f), 300);
        text_fit(s->artist, lx + 12, y + 31, 11, sel ? with_a(A4_WHT, 0.85f) : rgba(190, 150, 160, 255), 300);
        if (s->best[g_diff]) text(s->grade[g_diff], lx + 425, y + 24, 18, A4_WHT, 2);
    }
    /* details */
    if (g_nview) {
        Song *s = &g_songs[g_view[g_sel]]; float dx = 500, dy = 70;
        glass(dx, dy, 436, 300, 16, rgba(16, 8, 12, 215), with_a(A4_RED, 0.7f), 0.8f);
        a4_plate(dx + 8, dy + 14, 150, 8, 6, A4_RED);
        text_fit(s->title, dx + 18, dy + 44, 26, A4_WHT, 400);
        text_fit(s->artist, dx + 18, dy + 68, 17, rgba(210, 170, 180, 255), 400);
        if (!s->len) s->len = song_len(song_file(s));
        char tm[16]; fmt_time(tm, s->len);
        sprintf(buf, "%.0f BPM   ·   %s   ·   %d sequences", s->bpm, tm, s->st / 2 + s->st2 / 2 + s->fin);
        text(buf, dx + 18, dy + 100, 15, C_SUB, 0);
        for (int d = 0; d < 3; d++) {
            float bx = dx + 18 + d * 136, by = dy + 130; int on = d == g_diff;
            if (on) a4_plate(bx, by, 124, 44, 10, A4_RED); else glass(bx, by, 124, 44, 12, rgba(20, 12, 16, 220), with_a(A4_RED, 0.4f), 0.5f);
            text(DIFF_NAME[d], bx + 62, by + 28, 17, on ? A4_WHT : rgba(200, 160, 170, 255), 1);
        }
        text(G4 ? "← →  difficulty" : "◀ ▶  difficulty", dx + 18, dy + 196, 13, C_SUB, 0);
        if (s->best[g_diff]) { sprintf(buf, "BEST  %07d   %s", s->best[g_diff], s->grade[g_diff]); text(buf, dx + 418, dy + 196, 15, C_NEON, 2); }
        else text("not played yet", dx + 418, dy + 196, 13, C_SUB, 2);
        if (s->a2o) text("AUDITION 4", dx + 418, dy + 284, 13, C_NEON, 2);
        /* mode chip (□ or tap to switch) */
        {
            unsigned mc = g_mode == MODE_HELL ? rgba(170, 30, 30, 235) : g_mode == MODE_SHOOT ? rgba(60, 60, 150, 235)
                        : g_mode == MODE_TOUCH ? rgba(160, 40, 130, 235) : g_mode == MODE_FLASH ? rgba(150, 20, 70, 235) : rgba(60, 20, 28, 230);
            glass(dx + 18, dy + 252, 210, 32, 12, mc, g_mode ? C_REV : C_NEON, 0.9f);
            sprintf(buf, "%s", MODE_NAME[g_mode]); text(buf, dx + 123, dy + 274, 14, C_TXT, 1);
            text(G4 ? "M mode" : "□ mode", dx + 236, dy + 274, 12, C_SUB, 0);
        }
        glass(dx + 18, dy + 214 - 6, 210, 30, 12, rgba(16, 30, 40, 230), C_NEON2, 0.8f);
        text_fit(stage_label(g_stage), dx + 26, dy + 229, 14, C_TXT, 196);
        text(G4 ? "V  stage" : "SELECT stage", dx + 236, dy + 229, 12, C_SUB, 0);
    }
    if (g_touchpad) {
        /* touch: big Audition-style action buttons instead of the key-hint bar */
        if (g_nview) {
            glass(W - 236, H - 84, 220, 72, 18, rgba(40, 200, 110, 245), C_NEON, 1.0f);
            text("\xe2\x96\xb6  PLAY", W - 126, H - 42, 26, rgba(0, 0, 0, 255), 1);
        }
        glass(20, H - 84, 150, 72, 18, rgba(18, 38, 56, 225), C_NEON2, 0.85f);
        text("BACK", 95, H - 42, 22, C_TXT, 1);
        glass(186, H - 84, 150, 72, 18, rgba(18, 30, 48, 220), with_a(C_NEON2, 0.7f), 0.7f);
        text("OPTIONS", 261, H - 42, 18, C_SUB, 1);
    } else {
        glass(-10, H - 34, W + 20, 44, 12, rgba(6, 16, 11, 220), with_a(C_NEON, 0.4f), 0.5f);
        if (G4) sprintf(buf, "SPACE play   ESC back   M mode   F search   Q/E filter   V stage   TAB options   %+d ms", g_offset_ms);
        else sprintf(buf, "×  play   ○  back   START  search   L/R  filter   □  mode   △  options   %+d ms", g_offset_ms);
        text(buf, W / 2, H - 12, 15, C_SUB, 1);
    }
    if (g_kb_open) draw_keyboard(t);
    a4_pop();
}

static void draw_result(double t)
{
    if (G4) { draw_stage(t, (float)t * 0.3f, 0.3f); rect(0, 0, W, H, OVERLAY(140)); }
    else { a4_push(); a4_bg(t, 0.06f); }
    char buf[160]; Song *s = g_song;
    int tot = 0; for (int j = 0; j < 5; j++) tot += g_count[j];
    float acc = tot ? (g_count[0] * 1.0f + g_count[1] * 0.8f + g_count[2] * 0.5f + g_count[3] * 0.2f) / tot : 0;
    const char *gr = acc >= 0.95f ? "S" : acc >= 0.85f ? "A" : acc >= 0.7f ? "B" : acc >= 0.5f ? "C" : "D";
    float k = clampf((float)(t - g_state_t) * 1.5f, 0, 1);
    /* header band */
    a4_skew(-120, 760, 230, with_a(A4_RED, 0.12f));
    a4_plate(44, 44, 250, 30, 14, A4_RED);
    a4_text("RESULT", 60, 66, 22, A4_WHT, 0);
    text_fit(s->title, 60, 108, 24, A4_WHT, 520); text_fit(s->artist, 60, 134, 16, rgba(206, 150, 162, 255), 520);
    /* judgement rows (left) */
    for (int j = 0; j < 5; j++) {
        float y = 172 + j * 40;
        a4_plate(60, y, 360, 32, 12, rgba(20, 10, 14, 205));
        rect(60, y, 6, 32, jcol(j));
        text(J_NAME[j], 82, y + 23, 19, A4_WHT, 0);
        sprintf(buf, "%d", (int)(g_count[j] * k + 0.5f)); text(buf, 404, y + 24, 22, jcol(j), 2);
    }
    sprintf(buf, "MAX COMBO   %d", g_maxcombo); text(buf, 76, 406, 19, rgba(255, 210, 90, 255), 0);
    if (g_mode == MODE_TOUCH || g_mode == MODE_SHOOT) { sprintf(buf, "PERFORMANCES   %d", g_perf_n); text(buf, 76, 432, 18, C_REV, 0); }
    /* grade badge (right) - big letter on a tilted red shard */
    float gx = 720, gy = 300;
    blend_add(1); a4_shard(gx, gy, 128 + 6 * sinf((float)t * 2), (float)t * 0.3f, with_a(A4_RED, 0.25f)); blend_add(0);
    a4_shard(gx, gy, 104, 0.52f, A4_RED2); a4_shard(gx, gy, 92, 0.52f + 3.1416f, A4_RED);
    text(gr, gx, gy + 40, 128, A4_WHT, 1);
    /* score plate above, accuracy below */
    a4_plate(gx - 150, 150, 300, 44, 16, rgba(20, 10, 14, 220));
    sprintf(buf, "%07ld", (long)(g_score * k)); text(buf, gx, 182, 40, A4_WHT, 1);
    sprintf(buf, "%.1f%%", acc * 100); text(buf, gx, 448, 24, A4_WHT, 1);
    if (g_score >= s->best[g_diff] && g_score > 0) { a4_plate(gx - 70, 206, 140, 26, 12, C_REV); text("NEW BEST", gx, 224, 15, rgba(40, 20, 0, 255), 1); }
    rect(0, H - 40, W, 40, rgba(10, 4, 7, 230)); a4_plate(0, H - 40, 150, 2, 40, A4_RED);
    text(G4 ? "SPACE  continue" : "X  continue", W / 2, H - 14, 15, A4_WHT, 1); a4_pop();
}

static void draw_title_au2(double t)
{
    (void)t; au2_load();
    rect(0, 0, W, H, rgba(8, 6, 16, 255));
    float bx, by, bw, bh; au2_box(&bx, &by, &bw, &bh); unsigned wc = rgba(255, 255, 255, 255);
    if (g_au2_title) { q_quad4(g_au2_title, bx, by, bx + bw, by + bh, 0, 0, 1, 1, wc, wc, wc, wc); q_flush(); }
    char b[96];
    snprintf(b, sizeof b, "STYLE: %s   (SELECT)", g_style ? "COOL" : "POWERFUL");
    text(b, bx + bw / 2, by + bh - 66, 20, rgba(255, 255, 255, 255), 1);
    text(G4 ? "SPACE  start" : "\xc3\x97  start", bx + bw / 2, by + bh - 38, 18, rgba(255, 255, 255, 255), 1);
    q_flush();
}

static void draw_result_au2(double t)
{
    au2_load();
    rect(0, 0, W, H, rgba(8, 6, 16, 255));
    float bx, by, bw, bh; au2_box(&bx, &by, &bw, &bh);
    float ph = bh * 0.92f, pw = ph * 506.0f / 454.0f, px = bx + (bw - pw) / 2, py = by + bh * 0.04f;
    unsigned wc = rgba(255, 255, 255, 255);
    if (g_au2_result) { q_quad4(g_au2_result, px, py, px + pw, py + ph, 0, 0, 506 / 512.0f, 454 / 512.0f, wc, wc, wc, wc); q_flush(); }
    char buf[80]; int tot = 0; for (int j = 0; j < 5; j++) tot += g_count[j];
    float acc = tot ? (g_count[0] * 1.0f + g_count[1] * 0.8f + g_count[2] * 0.5f + g_count[3] * 0.2f) / tot : 0;
    const char *gr = acc >= 0.95f ? "S" : acc >= 0.85f ? "A" : acc >= 0.7f ? "B" : acc >= 0.5f ? "C" : "D";
    float k = clampf((float)(t - g_state_t) * 1.5f, 0, 1);
    unsigned tc = rgba(15, 12, 24, 255);
    text_fit(g_song->title, px + pw * 0.10f, py + ph * 0.15f, 16, tc, pw * 0.8f);
    for (int j = 0; j < 5; j++) {
        float y = py + ph * (0.30f + j * 0.072f);
        text(J_NAME[j], px + pw * 0.16f, y, 14, tc, 0);
        snprintf(buf, sizeof buf, "%d", (int)(g_count[j] * k + 0.5f)); text(buf, px + pw * 0.56f, y, 15, tc, 2);
    }
    snprintf(buf, sizeof buf, "SCORE  %07ld", (long)(g_score * k)); text(buf, px + pw * 0.50f, py + ph * 0.76f, 18, tc, 1);
    snprintf(buf, sizeof buf, "%.1f%%   %s", acc * 100, gr); text(buf, px + pw * 0.50f, py + ph * 0.85f, 18, tc, 1);
    text(G4 ? "SPACE  continue" : "\xc3\x97  continue", bx + bw / 2, by + bh - 22, 14, rgba(255, 255, 255, 255), 1);
    q_flush();
}

/* Settings screen skinned with the PC options dialog (popup_21 = 遊戲設定). Foreign title kept
   per the Au2 look; functional rows overlaid in light text on the purple interior. */
static void draw_options_au2(double t)
{
    au2_load();
    draw_select_au2(t);                                   /* same song-room behind, like the PC popup */
    rect(0, 0, W, H, rgba(8, 6, 16, 150));                /* dim the room while the dialog is up       */
    float bx, by, bw, bh; au2_box(&bx, &by, &bw, &bh);
    /* dialog body is the top 404px of the 512 texture */
    float ph = bh * 0.84f, pw = ph * 512.0f / 404.0f;
    if (pw > bw * 0.96f) { pw = bw * 0.96f; ph = pw * 404.0f / 512.0f; }
    float px = bx + (bw - pw) / 2, py = by + (bh - ph) / 2;
    unsigned wc = rgba(255, 255, 255, 255);
    if (g_au2_opt) { q_quad4(g_au2_opt, px, py, px + pw, py + ph, 0, 0, 512 / 512.0f, 404 / 512.0f, wc, wc, wc, wc); q_flush(); }
    else { glass(px, py, pw, ph, 16, rgba(60, 48, 92, 245), C_NEON, 0.9f); }
    /* interior of the purple panel, in texture fractions: x 20..498, y 48..352 of 512 */
    float ix = px + pw * 20.0f / 512.0f, iw = pw * 478.0f / 512.0f;
    float iy = py + ph * 108.0f / 404.0f, ih = ph * 248.0f / 404.0f;
    unsigned tc = rgba(248, 246, 255, 255), sub = rgba(198, 190, 224, 255);
    char b[96];
    float lx = ix + iw * 0.06f;
    sprintf(b, "Audio latency   %+d ms", g_offset_ms); text(b, lx, iy + ih * 0.06f, 19, tc, 0);
    text(G4 ? "< > change (5 ms)   Q/E +-50 ms" : "L/R change    shoulders +-50 ms", lx, iy + ih * 0.15f, 13, sub, 0);
    sprintf(b, "Avatar   %s", AV_MODE[g_av_mode]); text(b, lx, iy + ih * 0.28f, 17, tc, 0);
    sprintf(b, "FPS counter   %s", g_show_fps ? "on" : "off"); text(b, lx, iy + ih * 0.38f, 15, sub, 0);
    { int ri = g_res < 0 ? 0 : g_res; sprintf(b, "Internal 3D res   %s", RES_NAME[ri]); text(b, lx, iy + ih * 0.47f, 15, sub, 0); }
    /* two tappable toggle rows */
    float rw = iw * 0.9f, rx = ix + iw * 0.05f, rh = ih * 0.11f;
    float cy = iy + ih * 0.58f, oy = iy + ih * 0.73f;
    g_rc_cel[0] = rx; g_rc_cel[1] = cy; g_rc_cel[2] = rw; g_rc_cel[3] = rh;
    g_rc_out[0] = rx; g_rc_out[1] = oy; g_rc_out[2] = rw; g_rc_out[3] = rh;
    rect(rx, cy, rw, rh, g_cel ? rgba(90, 200, 130, 150) : rgba(30, 24, 48, 120));
    sprintf(b, "Toon shading   %s", g_cel ? "ON" : "off"); text(b, rx + rw * 0.04f, cy + rh * 0.68f, 16, tc, 0);
    text("tap", rx + rw * 0.93f, cy + rh * 0.68f, 13, sub, 2);
    rect(rx, oy, rw, rh, g_outline ? rgba(90, 200, 130, 150) : rgba(30, 24, 48, 120));
    sprintf(b, "Outline   %s", g_outline ? "ON" : "off"); text(b, rx + rw * 0.04f, oy + rh * 0.68f, 16, tc, 0);
    text("tap", rx + rw * 0.93f, oy + rh * 0.68f, 13, sub, 2);
    text(G4 ? "ESC  close" : "circle / triangle  close", bx + bw / 2, py + ph * 0.96f, 13, sub, 1);
    q_flush();
}

static void draw_options(double t)
{
    draw_select(t);
    if (G4) rect(0, 0, W, H, OVERLAY(170));
    else { aero_push(); rect(0, 0, W, H, rgba(232, 244, 255, 185)); }
    glass(230, 110, 500, 356, 20, g_aero_now ? rgba(250, 253, 255, 250) : rgba(8, 20, 14, 245), C_NEON, 0.9f);
    text("OPTIONS", W / 2, 158, 26, C_TXT, 1);
    char b[96]; sprintf(b, "Audio latency   %+d ms", g_offset_ms); text(b, 270, 206, 20, C_TXT, 0);
    text(G4 ? "← → change (5 ms)   Q/E  ±50 ms" : "◀ ▶ change (5 ms)   L/R  ±50 ms", 270, 230, 14, C_SUB, 0);
    text("If your hits are judged late, use a positive value.", 270, 252, 14, C_SUB, 0);
    sprintf(b, "Avatar   %s   (▲ ▼ change)", AV_MODE[g_av_mode]); text(b, 270, 292, 18, C_TXT, 0);
    sprintf(b, G4 ? "FPS counter   %s   (SPACE)" : "FPS counter   %s   (×)", g_show_fps ? "on" : "off"); text(b, 270, 314, 15, C_SUB, 0);
    { int ri = g_res < 0 ? 0 : g_res; sprintf(b, "Internal 3D res   %s   (%s)", RES_NAME[ri], G4 ? "V" : "SELECT"); text(b, 270, 336, 15, C_SUB, 0); }
    /* Toon shading + outline toggles (tap the row to flip) */
    g_rc_cel[0] = 260; g_rc_cel[1] = 356; g_rc_cel[2] = 440; g_rc_cel[3] = 30;
    g_rc_out[0] = 260; g_rc_out[1] = 392; g_rc_out[2] = 440; g_rc_out[3] = 30;
    { glass(260, 356, 440, 30, 8, g_cel ? rgba(40, 150, 90, 180) : rgba(60, 60, 70, 150), C_NEON, 0.6f);
      sprintf(b, "Toon shading   %s", g_cel ? "ON" : "off"); text(b, 270, 362, 16, C_TXT, 0);
      text("tap", 660, 362, 14, C_SUB, 0); }
    { glass(260, 392, 440, 30, 8, g_outline ? rgba(40, 150, 90, 180) : rgba(60, 60, 70, 150), C_NEON, 0.6f);
      sprintf(b, "Outline   %s", g_outline ? "ON" : "off"); text(b, 270, 398, 16, C_TXT, 0);
      text("tap", 660, 398, 14, C_SUB, 0); }
    text(G4 ? "ESC / TAB  close" : "○ / △  close", W / 2, 440, 15, C_SUB, 1);
    aero_pop();
}

/* ------------------------------------------------------------------ main loop */
static M4 g_proj, g_view3;

/* backup crew as silhouettes: each vertex follows only its strongest bone and nothing is lit or
   textured, so a crew member costs a fraction of the player and no extra memory (same buffers) */
static __attribute__((unused)) void skin_fast(void)
{
    for (int p = 0; p < g_nparts; p++) {
        Part *pt = &g_parts[p]; if (!PART_ON(pt)) continue;
        for (int i = 0; i < pt->nv; i++) {
            const float *src = pt->base + i * 8; float *dst = pt->v + i * 8;
            int bi = pt->bw[i * 8]; if (bi >= g_nb) bi = 0;
            Bone *b = &g_bones[bi]; float tp[3]; m3_vec(tp, b->sr, src);
            dst[0] = tp[0] + b->st[0]; dst[1] = tp[1] + b->st[1]; dst[2] = tp[2] + b->st[2];
        }
    }
}
static unsigned char *g_silcol[2]; static int g_silcap;
static __attribute__((unused)) void draw_silhouette(M4 proj, M4 view, float x, float z, float s, float yaw, unsigned glow)
{
    if (!g_nparts) return;
    q_flush();
    float hgt = g_av_max[1] - g_av_min[1]; if (hgt <= 0) return;
    float sc = 1.75f / hgt * s, cx = (g_av_min[0] + g_av_max[0]) / 2, cz = (g_av_min[2] + g_av_max[2]) / 2;
    /* flat colours go through colour arrays + the white texture, the same path everything else
       uses (some vitaGL builds skip draws that have texturing on but no texture coordinates) */
    int maxv = 0; for (int p = 0; p < g_nparts; p++) if (g_parts[p].nv > maxv) maxv = g_parts[p].nv;
    if (maxv > g_silcap) {
        for (int k = 0; k < 2; k++) g_silcol[k] = realloc(g_silcol[k], maxv * 4);
        g_silcap = maxv;
    }
    unsigned char *gc = (unsigned char *)&glow;
    for (int i = 0; i < maxv; i++) {
        unsigned char *a = g_silcol[0] + i * 4, *b = g_silcol[1] + i * 4;
        a[0] = gc[0]; a[1] = gc[1]; a[2] = gc[2]; a[3] = 110;
        b[0] = 6; b[1] = 12; b[2] = 9; b[3] = 255;
    }
    glMatrixMode(GL_PROJECTION); glLoadMatrixf(proj.m);
    glBindTexture(GL_TEXTURE_2D, g_white);
    for (int pass = 0; pass < 2; pass++) {
        /* pass 0: a slightly bigger neon copy (the rim glow); pass 1: the dark body on top */
        float k = pass ? 1.0f : 1.04f;
        M4 model = m_mul(m_trans(x, (k - 1) * -0.4f, z), m_mul(m_roty(yaw),
                         m_mul(m_scale(sc * k, sc * k, -sc * k), m_trans(-cx, -g_av_min[1], -cz))));
        glMatrixMode(GL_MODELVIEW); M4 mv = m_mul(view, model); glLoadMatrixf(mv.m);
        if (pass == 0) { glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); }
        else { glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); }
        for (int p = 0; p < g_nparts; p++) {
            Part *pt = &g_parts[p]; if (!PART_ON(pt)) continue;
            glVertexPointer(3, GL_FLOAT, 32, pt->v); glTexCoordPointer(2, GL_FLOAT, 32, pt->v + 6);
            glColorPointer(4, GL_UNSIGNED_BYTE, 0, g_silcol[pass]);
            glDrawElements(GL_TRIANGLES, pt->ni, GL_UNSIGNED_SHORT, pt->idx);
        }
    }
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glMatrixMode(GL_PROJECTION); M4 o = m_ortho(0, W, H, 0); glLoadMatrixf(o.m);
}


/* backup crew as flat 2D neon figures: only the skeleton is posed (a few dozen bones, no mesh
   skinning at all), the joints are projected to the screen and drawn as thick glowing strokes
   in the same batched 2D pass as the UI - next to nothing for the Vita to do */
static void crew_bones(void)
{
    const char *names[24] = {"Bip01 Pelvis", "Bip01 Spine1", "Bip01 Neck", "Bip01 Head",
        "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand", "Bip01 R UpperArm", "Bip01 R Forearm", "Bip01 R Hand",
        "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 L Toe0", "Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot", "Bip01 R Toe0",
        "Bip01 Spine2", "Bip01 L Clavicle", "Bip01 R Clavicle", "Bip01 HeadNub", "Bip01 L Finger1", "Bip01 R Finger1"};
    for (int i = 0; i < 24; i++) CB[i] = bone_index(names[i]);
    g_bidx_ready = 1;
}
static int project(M4 mvp, const float *p, float *sx, float *sy)
{
    float x = mvp.m[0] * p[0] + mvp.m[4] * p[1] + mvp.m[8] * p[2] + mvp.m[12];
    float y = mvp.m[1] * p[0] + mvp.m[5] * p[1] + mvp.m[9] * p[2] + mvp.m[13];
    float w = mvp.m[3] * p[0] + mvp.m[7] * p[1] + mvp.m[11] * p[2] + mvp.m[15];
    if (w <= 1e-4f) return 0;
    *sx = (x / w * 0.5f + 0.5f) * W; *sy = (0.5f - y / w * 0.5f) * H; return 1;
}
static void stroke(float x0, float y0, float x1, float y1, float r, unsigned c)
{
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy) + 1e-4f, nx = -dy / l * r, ny = dx / l * r;
    float a[6] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny}, b[6] = {x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny}, uv[6] = {0};
    q_tri(g_white, a, uv, c); q_tri(g_white, b, uv, c);
    for (int e = 0; e < 2; e++) {                               /* round joints */
        float cx = e ? x1 : x0, cy = e ? y1 : y0;
        for (int k = 0; k < 8; k++) {
            float a0 = k * PI / 4, a1 = (k + 1) * PI / 4;
            float t[6] = {cx, cy, cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r};
            q_tri(g_white, t, uv, c);
        }
    }
}
static void draw_crew2d(M4 view, float x, float z, float s)
{
    if (!g_bidx_ready) crew_bones();
    float hgt = g_av_max[1] - g_av_min[1]; if (hgt <= 0 || CB[0] < 0) return;
    float sc = 1.75f / hgt * s, cx = (g_av_min[0] + g_av_max[0]) / 2, cz = (g_av_min[2] + g_av_max[2]) / 2;
    M4 model = m_mul(m_trans(x, 0, z), m_mul(m_scale(sc, sc, -sc), m_trans(-cx, -g_av_min[1], -cz)));
    M4 mvp = m_mul(g_proj, m_mul(view, model));
    float P[24][2]; int ok[24];
    for (int i = 0; i < 24; i++) ok[i] = CB[i] >= 0 && project(mvp, g_bones[CB[i]].wt, &P[i][0], &P[i][1]);
    float u = H * 0.0075f * s;                                   /* stroke unit, scales with distance */
    static const int seg[][3] = {      /* from, to, thickness */
        {0, 18, 7}, {18, 2, 6}, {19, 4, 4}, {20, 7, 4}, {4, 5, 3}, {5, 6, 3}, {7, 8, 3}, {8, 9, 3},
        {0, 10, 4}, {0, 14, 4}, {10, 11, 4}, {11, 12, 3}, {14, 15, 4}, {15, 16, 3}, {12, 13, 2}, {16, 17, 2},
        {2, 19, 3}, {2, 20, 3}, {6, 22, 2}, {9, 23, 2}};
    int nseg = sizeof seg / sizeof seg[0];
    for (int pass = 0; pass < 2; pass++) {
        unsigned c = pass ? rgba(6, 12, 9, 255) : with_a(C_NEON, 0.55f);
        float grow = pass ? 0 : u * 0.9f;
        if (!pass) blend_add(1);
        for (int k = 0; k < nseg; k++) {
            int a = seg[k][0], b = seg[k][1];
            if (ok[a] && ok[b]) stroke(P[a][0], P[a][1], P[b][0], P[b][1], seg[k][2] * u * 0.5f + grow, c);
        }
        if (ok[3]) {                                            /* head: a skull-and-jaw outline, tilted with the neck */
            float hx = P[3][0], hy = P[3][1], upx = 0, upy = -1;
            if (ok[21]) { hx = (P[3][0] + P[21][0]) / 2; hy = (P[3][1] + P[21][1]) / 2; upx = P[21][0] - P[3][0]; upy = P[21][1] - P[3][1]; }
            else if (ok[2]) { upx = P[3][0] - P[2][0]; upy = P[3][1] - P[2][1]; }
            float ul = sqrtf(upx * upx + upy * upy) + 1e-4f; upx /= ul; upy /= ul;
            float sdx = -upy, sdy = upx, r = 5.0f * u + grow;
            /* half outline from crown to chin (x = side, y = up, in head radii); mirrored for the other side */
            static const float HO[][2] = {{0, 1.22f}, {0.42f, 1.16f}, {0.74f, 0.95f}, {0.9f, 0.6f}, {0.93f, 0.25f},
                                          {0.88f, -0.05f}, {0.8f, -0.35f}, {0.62f, -0.68f}, {0.38f, -0.92f}, {0.14f, -1.04f}, {0, -1.06f}};
            const int nh = sizeof HO / sizeof HO[0];
            float pts[2 * 11 - 2][2]; int np = 0;
            for (int i = 0; i < nh; i++) { pts[np][0] = HO[i][0]; pts[np][1] = HO[i][1]; np++; }
            for (int i = nh - 2; i > 0; i--) { pts[np][0] = -HO[i][0]; pts[np][1] = HO[i][1]; np++; }
            float uv[6] = {0};
            for (int k = 0; k < np; k++) {
                int j = (k + 1) % np;
                float ax = hx + (pts[k][0] * sdx + pts[k][1] * upx) * r * 0.82f, ay = hy + (pts[k][0] * sdy + pts[k][1] * upy) * r * 0.82f;
                float bx = hx + (pts[j][0] * sdx + pts[j][1] * upx) * r * 0.82f, by = hy + (pts[j][0] * sdy + pts[j][1] * upy) * r * 0.82f;
                float t[6] = {hx, hy, ax, ay, bx, by};
                q_tri(g_white, t, uv, c);
            }
        }
        if (!pass) blend_add(0);
    }
    q_flush();
}

static unsigned g_dseed;
/* ---- beat-driven camera: cuts between framings and pushes into the face/bust on intense parts,
   orbiting a little, so the dancer's style reads. Only the gameplay (non-title) view uses it. */
static M4 play_cam(double t, float beat)
{
    float sect = 0.4f;                                        /* how intense this section is (0..1) */
    if (g_song) {
        double bar = beat / 4; int st0 = g_song->i1 + g_song->i2, b1 = st0 + g_song->st,
               b2 = b1 + g_song->brk, b3 = b2 + g_song->st2 + g_song->fin;
        if (bar < st0) sect = 0.12f; else if (bar < b1) sect = 0.5f; else if (bar < b2) sect = 0.18f;
        else if (bar > b3 - g_song->fin) sect = 1.0f; else sect = 0.82f;
    }
    int seg = (int)floorf(beat / 8.0f);
    unsigned h = (unsigned)seg * 2654435761u ^ (g_song ? (unsigned)g_song->bpm * 131u : 0u);
    float r = (h % 1000) / 1000.0f, shot;
#if !defined(__vita__)
    { const char *fs = getenv("A2V_SHOT"); if (fs) { shot = atof(fs); goto shot_set; } }
#endif
    if (sect > 0.75f) shot = r < 0.38f ? 2 : r < 0.66f ? 3 : r < 0.88f ? 4 : 1;   /* close / hero / face */
    else if (sect > 0.45f) shot = r < 0.4f ? 1 : r < 0.68f ? 2 : r < 0.85f ? 0 : 3;
    else shot = r < 0.6f ? 0 : 1;                                                 /* wide */
#if !defined(__vita__)
    shot_set:;
#endif
    float tz, ty, tp, tyaw, orb = (float)t;
    switch ((int)shot) {
    case 1:  tz = -3.5f; ty = -1.08f; tp = 0.05f; tyaw = sinf(orb * 0.6f) * 0.20f; break;   /* MEDIUM, soft orbit */
    case 2:  tz = -2.35f; ty = -1.60f; tp = 0.02f; tyaw = sinf(orb * 0.85f) * 0.34f; break; /* CLOSE BUST */
    case 3:  tz = -3.0f; ty = -0.55f; tp = -0.13f; tyaw = sinf(orb * 0.5f) * 0.24f; break;  /* LOW HERO (looking up) */
    case 4:  tz = -1.95f; ty = -1.82f; tp = 0.0f;  tyaw = sinf(orb * 0.7f) * 0.14f; break;  /* FACE */
    default: tz = -4.5f; ty = -0.95f; tp = 0.06f;  tyaw = 0; break;                          /* WIDE */
    }
    float bp = beat - floorf(beat), punch = expf(-bp * 6);    /* a little zoom push on every beat */
    tz += punch * (0.10f + 0.45f * sect);
    float lp = 0.07f;                                         /* ease toward the target framing */
    if (seg != g_cam_seg) { g_cam_seg = seg; if (sect > 0.7f && (h & 1)) lp = 1.0f; }   /* hard cut on strong parts */
    g_cz += (tz - g_cz) * lp; g_cy += (ty - g_cy) * lp; g_cp += (tp - g_cp) * lp; g_cam_yaw += (tyaw - g_cam_yaw) * lp;
    g_cam_close = clampf((4.5f + g_cz) / 2.55f, 0, 1);   /* 0 wide .. 1 face */
#if !defined(__vita__)
    { static double lp2; if (getenv("A2V_CAMDBG") && now_s()-lp2>1){ lp2=now_s(); fprintf(stderr,"CAM shot=%.0f cz=%.2f cy=%.2f close=%.2f\n",shot,g_cz,g_cy,g_cam_close);} }
#endif
    return m_mul(m_trans(0.0f, g_cy, g_cz), m_rotx(g_cp));
}
static void draw_dancer(double t, float beat, float x, int big, int dancing)
{
    if (!g_nparts || g_av_mode == 2) return;
    static const int order[8] = {1, 2, 1, 3, 1, 4, 2, 3};
    float ab = beat;
    if (g_cinecam) {                                          /* slow the dance down as the camera pushes in */
        double dmb = beat - g_last_mb; g_last_mb = beat; if (dmb < 0 || dmb > 2) dmb = 0;
        g_anim_beat += dmb * (1.0f - 0.58f * g_cam_close);
        if (g_cam_close < 0.12f) g_anim_beat += (beat - g_anim_beat) * 0.04f;   /* re-sync when wide */
        if (g_anim_beat > beat) g_anim_beat = beat;           /* never run ahead of the music */
        ab = (float)g_anim_beat;
    }
    int seg = (int)floorf(ab / 8.0f);                         /* a new move every 2 bars */
    if (g_nclips && g_av_mode == 0) {
        /* real moves: clip k plays stretched over 2 bars (or 1 bar for short clips), seeded per song */
        unsigned h = (unsigned)(dancing ? (g_song ? (unsigned)(g_song->bpm * 977) : 7u) : 3u) + g_dseed;
        int cur = (int)((h + (unsigned)seg * 2654435761u) % (unsigned)g_nclips);
        int prv = (int)((h + (unsigned)(seg - 1) * 2654435761u) % (unsigned)g_nclips);
        if (!dancing) cur = prv = 0;
        float in = ab - seg * 8.0f;                           /* 0..8 beats into the segment */
        Clip *c = &g_clips[cur], *pc = &g_clips[prv];
        float bars_c = c->dur > 3.0f ? 2 : 1, bars_p = pc->dur > 3.0f ? 2 : 1;
        float tc = fmodf(in / (bars_c * 4), 1.0f) * c->dur, tp = pc->dur * 0.999f;
        (void)bars_p;
        float blend = clampf(in / 0.5f, 0, 1);                /* cross-fade over the first half beat */
        if (blend < 1) apply_clip_pose(prv, tp, cur, tc, blend * blend * (3 - 2 * blend));
        else apply_clip_pose(cur, tc, cur, tc, 0);
        M4 v = g_cinecam ? g_playview : (g_trackcam && big ? g_trackview : (big ? g_view3 : m_mul(m_trans(0.0f, -0.95f, -4.2f), m_rotx(0.06f))));
        float yaw = g_spin + (g_cinecam ? g_cam_yaw : 0);
        if (g_tint) { draw_crew2d(v, x, g_place_z, g_place_s); return; }
        skin_and_light(yaw);
        draw_avatar(g_proj, v, x, yaw);
        return;
    }
    float in_seg = (ab - seg * 8.0f) / 8.0f;
    int m0 = dancing ? order[((seg - 1) % 8 + 8) % 8] : 0, m1 = dancing ? order[seg % 8] : 0;
    Pose a, b, out;
    make_pose(&a, ab, m0, 1); make_pose(&b, ab, m1, 1);
    float k = clampf(in_seg * 4, 0, 1); k = k * k * (3 - 2 * k);     /* ease over the first 2 beats */
    pose_blend(&out, &a, &b, k);
    apply_pose(&out, g_av_max[1] - g_av_min[1]);
    float yaw = (dancing ? sinf(ab * PI / 4) * 0.25f : sinf((float)t * 0.5f) * 0.3f) + g_spin;
#ifndef __vita__
    { const char *e = getenv("A2V_YAW"); if (e) yaw = (float)atof(e); const char *m = getenv("A2V_MOVE"); if (m) { make_pose(&out, beat, atoi(m), 1); apply_pose(&out, g_av_max[1] - g_av_min[1]); } }
#endif
    M4 v = g_cinecam ? g_playview : (g_trackcam && big ? g_trackview : (big ? g_view3 : m_mul(m_trans(0.0f, -0.95f, -4.2f), m_rotx(0.06f))));
    if (g_cinecam) yaw += g_cam_yaw;
    if (g_tint) { draw_crew2d(v, x, g_place_z, g_place_s); return; }
    skin_and_light(yaw);
    draw_avatar(g_proj, v, x, yaw);
}

/* ---- internal 3D resolution: the stage + dancers are rendered into a smaller area and scaled up,
   so the heaviest (fill-bound) part runs at fewer pixels while the HUD and text stay crisp. Holds
   a steady 60 on an 800 MHz G4 where full resolution would wander around 50. */
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
static float cur_scale(void)
{
    if (g_res <= 0) {                                /* AUTO: hold ~60 fps, drop internal res as far as needed */
        static double last; double n = now_s();
        if (g_state == ST_PLAY && n - last > 0.20) {
            last = n;
            if (g_fps > 1 && g_fps < 56) {           /* fall faster the further below target we are */
                float d = g_fps < 40 ? 0.08f : 0.04f;
                g_rscale -= d;
            } else if (g_fps > 61 && g_rscale < 1.0f) g_rscale += 0.02f;
            g_rscale = clampf(g_rscale, 0.50f, 1.0f);   /* AUTO may go down to 50%% to keep it smooth */
            g_perf_starved = (g_rscale <= 0.52f && g_fps > 1 && g_fps < 48);
        }
        return g_rscale;
    }
    g_perf_starved = 0;
    return RES_TBL[g_res];
}
static void scene_begin(void)
{
    g_scene_iw = 0;
    float sc = cur_scale();
    if (sc >= 0.999f || g_vpw <= 0) return;
    int iw = (int)(g_vpw * sc), ih = (int)(g_vph * sc);
    if (iw < 32) iw = 32; if (ih < 32) ih = 32;
    if (iw > g_scene_pot) iw = g_scene_pot; if (ih > g_scene_pot) ih = g_scene_pot;
    g_scene_iw = iw; g_scene_ih = ih;
    glViewport(0, 0, iw, ih);
}
static void scene_end(void)
{
    if (!g_scene_iw) return;
    q_flush();
    if (!g_scene_tex) {
        glGenTextures(1, &g_scene_tex); glBindTexture(GL_TEXTURE_2D, g_scene_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, g_scene_pot, g_scene_pot, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    }
    glBindTexture(GL_TEXTURE_2D, g_scene_tex);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, g_scene_iw, g_scene_ih);
    glViewport(0, 0, g_vpw, g_vph); begin_2d();
    float um = (float)g_scene_iw / g_scene_pot, vm = (float)g_scene_ih / g_scene_pot;   /* V flipped: GL origin is bottom-left */
    q_quad4(g_scene_tex, 0, 0, W, H, 0, vm, um, 0, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff);
    q_flush();
    g_scene_iw = 0;
}
/* draw the on-screen arrow pad (touch phones). Sets g_pad_want so the input layer activates it. */
static void draw_touch_pad(void)
{
    if (!g_touchpad) return;
    if (g_mode != MODE_STANDARD && g_mode != MODE_HELL && g_mode != MODE_FLASH) return;
    g_pad_want = 1;
    for (int i = 0; i < PAD_N; i++) {
        float cx = g_pad[i].cx, cy = g_pad[i].cy, hs = g_pad[i].hs;
        int pressed = (g_held & g_pad[i].bit) == g_pad[i].bit;
        if (g_pad[i].dir == 9) {                                    /* STEP / beat button */
            unsigned fill = pressed ? rgba(90, 150, 255, 235) : rgba(24, 48, 110, 205);
            glass(cx - hs, cy - hs, hs * 2, hs * 2, hs, fill, rgba(190, 225, 255, 255), 0.9f);
            blend_add(1); stage_disc_at(cx, cy, hs * 0.5f, with_a(rgba(170, 210, 255, 255), pressed ? 0.5f : 0.28f)); blend_add(0);
            text("STEP", cx, cy + 8, 24, rgba(255, 255, 255, 255), 1);
        } else if (g_tex_notes) {
            draw_note_tile(cx, cy, hs * (pressed ? 0.92f : 1.0f), g_pad[i].dir, 0, pressed ? 1.0f : 0.95f);
        } else {
            glass(cx - hs, cy - hs, hs * 2, hs * 2, 10, rgba(20, 50, 120, 220), rgba(230, 240, 255, 255), 0.9f);
            draw_arrow(cx, cy, hs * 0.7f, g_pad[i].dir, rgba(255, 255, 255, 255), HUD_BLUE);
        }
    }
}
static void frame_draw(double t)
{
    g_pad_want = 0; g_trackcam = 0;                                 /* cleared each frame; gameplay re-arms them */
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    begin_2d();
    if (g_state == ST_TITLE) { if (au2_ok()) draw_title_au2(t); else { draw_title(t); q_flush(); draw_dancer(t, (float)t * 2, 1.25f, 0, 1); } }
    else if (g_state == ST_SELECT) { if (au2_ok()) draw_select_au2(t); else draw_select(t); q_flush(); }
    else if (g_state == ST_OPTIONS) { if (au2_ok()) draw_options_au2(t); else draw_options(t); }
    else if (g_state == ST_WARDROBE) { draw_wardrobe(t); }
    else if (g_state == ST_PLAY) {
        double mt = music_time(); Song *s = g_song; double beat = 60.0 / s->bpm;
        float bphase = (float)(mt / beat);
        float energy = clampf(1 - (bphase - floorf(bphase)) * 2.5f, 0, 1);
        scene_begin();
        draw_stage(t, bphase, energy); q_flush();
        /* zoomed camera that gently tracks the dancer and keeps him framed the whole song */
        float zoom = -4.15f;                               /* closer than the -4.9 wide shot: a slight zoom-in */
        float px = clampf(-g_sk_sx * 1.9f, -0.55f, 0.55f); /* follow his sway by a fraction, so he never leaves frame */
        float py = -0.55f + clampf(g_sk_sy * 1.1f, -0.28f, 0.28f);
        g_trackview = m_mul(m_trans(px, py, zoom), m_rotx(0.10f)); g_trackcam = 1;
        g_playview = play_cam(t, bphase); g_cinecam = 0;   /* play_cam still called (no slow-mo); cinecam off */
        int danc = mt > (g_song->i1 + g_song->i2) * beat * 4 - beat * 2;
        draw_dancer(t, bphase, 0, 1, danc);
        g_cinecam = 0;
        if (danc && !G4) { trails_record(); trails_draw(); }
        scene_end();
        if (g_mode == MODE_TOUCH) draw_touch_hud(mt);
        else if (g_mode == MODE_SHOOT) draw_osu_hud(mt);
        else { draw_hud(mt); draw_touch_pad(); }
        { static double last; double nt = now_s(); float dt = last ? (float)fmin(0.05, nt - last) : 0.016f; last = nt; particles_step_draw(dt); }
        if (g_paused) {
            rect(0, 0, W, H, OVERLAY(170));
            glass(W / 2 - 200, 180, 400, 140, 20, rgba(8, 20, 14, 245), C_NEON, 0.9f);
            text("PAUSED", W / 2, 240, 40, C_TXT, 1); text(G4 ? "RETURN  resume      ESC  quit" : "START  resume      ○  quit", W / 2, 290, 18, C_SUB, 1);
        }
    } else if (g_state == ST_RESULT) { if (au2_ok()) draw_result_au2(t); else draw_result(t); }
    if (now_s() - g_toast_t < 3.0) text(g_toast, W / 2, 30, 16, C_REV, 1);
    if (g_show_fps) { char fb[24]; sprintf(fb, "%.0f FPS", g_fps); text(fb, W - 10, H - 40, 13, C_SUB, 2); }
    q_flush();
}

static void kb_key(char ch)
{
    size_t n = strlen(g_search);
    if (ch == '<') { if (n) g_search[n - 1] = 0; }
    else if (ch == '>') { g_kb_open = 0; }
    else if (n < sizeof g_search - 1) { g_search[n] = ch; g_search[n + 1] = 0; }
    g_sel = 0; g_preview_for = -1; build_view(); sfx(S_TICK);
}
#define KB_X 160
#define KB_Y 250
#define KB_K 62
static void update_keyboard(void)
{
    if (g_pressed & B_UP) g_kb_r = (g_kb_r + 3) % 4; if (g_pressed & B_DOWN) g_kb_r = (g_kb_r + 1) % 4;
    if (g_pressed & B_LEFT) g_kb_c = (g_kb_c + 9) % 10; if (g_pressed & B_RIGHT) g_kb_c = (g_kb_c + 1) % 10;
    if (g_pressed & B_OK) kb_key(KB_ROWS[g_kb_r][g_kb_c]);
    if (g_pressed & B_BACK) { if (*g_search) kb_key('<'); else { g_kb_open = 0; sfx(S_BACK); } }
    if (g_pressed & B_OPT) { g_search[0] = 0; g_sel = 0; build_view(); sfx(S_TICK); }   /* triangle clears */
    if ((g_pressed & B_START) && !(g_pressed & B_OK)) { g_kb_open = 0; sfx(S_OK); }
    for (int r = 0; r < 4; r++) for (int c = 0; c < 10; c++)
        if (tapped(KB_X + c * KB_K, KB_Y + r * KB_K, KB_K - 6, KB_K - 6)) { g_kb_r = r; g_kb_c = c; kb_key(KB_ROWS[r][c]); }
}
static void draw_keyboard(double t)
{
    rect(0, 0, W, H, OVERLAY(150));
    glass(KB_X - 24, KB_Y - 120, 10 * KB_K + 42, 4 * KB_K + 150, 20, rgba(8, 20, 14, 245), C_NEON, 0.9f);
    text("SEARCH SONGS", W / 2, KB_Y - 88, 20, C_TXT, 1);
    glass(KB_X, KB_Y - 70, 10 * KB_K - 6, 44, 12, rgba(0, 0, 0, 200), with_a(C_NEON, 0.7f), 0.6f);
    char b[64]; snprintf(b, sizeof b, "%s%s", g_search, fmod(t, 1.0) < 0.5 ? "_" : " ");
    text(b, KB_X + 14, KB_Y - 40, 22, C_TXT, 0);
    snprintf(b, sizeof b, "%d found", g_nview); text(b, KB_X + 10 * KB_K - 20, KB_Y - 40, 14, C_SUB, 2);
    for (int r = 0; r < 4; r++) for (int c = 0; c < 10; c++) {
        char ch = KB_ROWS[r][c]; int on = r == g_kb_r && c == g_kb_c;
        float x = KB_X + c * KB_K, y = KB_Y + r * KB_K;
        glass(x, y, KB_K - 6, KB_K - 6, 10, on ? rgba(40, 200, 100, 245) : rgba(16, 30, 22, 230), on ? C_NEON : rgba(60, 110, 80, 160), on ? 1.0f : 0.5f);
        const char *lab = ch == ' ' ? "SPC" : ch == '<' ? "DEL" : ch == '>' ? "OK" : (b[0] = ch, b[1] = 0, b);
        text(lab, x + (KB_K - 6) / 2, y + 38, ch == ' ' || ch == '<' || ch == '>' ? 15 : 22, on ? rgba(0, 0, 0, 255) : C_TXT, 1);
    }
    text(G4 ? "type on your keyboard     DELETE  erase     RETURN  done     ESC  close" : "×  type     ○  delete     △  clear     START  done", W / 2, KB_Y + 4 * KB_K + 18, 14, C_SUB, 1);
}
static void update(double t)
{
    if (g_state == ST_TITLE) {
        if ((g_pressed & (B_OK | B_START)) || g_tap) { g_state = ST_SELECT; sfx(S_OK); build_view(); }
    } else if (g_state == ST_SELECT) {
        if (g_kb_open) { update_keyboard(); return; }
        if (((g_pressed & B_START) && !(g_pressed & B_OK)) || tapped(24, 22, 300, 30)) { g_kb_open = 1; music_stop(); g_preview_for = -1; sfx(S_OK); return; }
        if (!g_nview) { if (g_pressed & (B_L | B_R)) { g_filter = (g_filter + 1) % 3; build_view(); } if (g_pressed & B_BACK) { if (*g_search) { g_search[0] = 0; build_view(); } else g_state = ST_TITLE; } return; }
        static double hold_t; static unsigned hold_b;
        unsigned nav = g_pressed;
        if (g_held & (B_UP | B_DOWN)) { if (!hold_b) { hold_b = g_held; hold_t = t + 0.35; } else if (t > hold_t) { nav |= g_held & (B_UP | B_DOWN); hold_t = t + 0.06; } }
        else hold_b = 0;
        if (nav & B_UP) { g_sel = (g_sel + g_nview - 1) % g_nview; sfx(S_TICK); }
        if (nav & B_DOWN) { g_sel = (g_sel + 1) % g_nview; sfx(S_TICK); }
        if (g_pressed & B_LEFT) { g_diff = (g_diff + 2) % 3; sfx(S_TICK); }
        if (g_pressed & B_RIGHT) { g_diff = (g_diff + 1) % 3; sfx(S_TICK); }
        if (g_pressed & (B_L | B_R)) { g_filter = (g_filter + (g_pressed & B_R ? 1 : 2)) % 3; build_view(); g_sel = 0; g_preview_for = -1; sfx(S_TICK); }
        if (g_pressed & B_OPT) { g_state = ST_OPTIONS; sfx(S_OK); }
        if ((g_pressed & B_SQ) || tapped(518, 322, 210, 32)) { g_mode = mode_cycle(g_mode, 1); sfx(S_TICK); }
        if (g_pressed & B_SEL || tapped(518, 278, 210, 30)) { g_stage = (g_stage + 1) % stage_count(); sfx(S_TICK); save_settings(); }
        for (int d = 0; d < 3; d++) if (tapped(518 + d * 136, 200, 124, 44)) { g_diff = d; sfx(S_TICK); }
        if (g_tap && g_tap_x < 470 && g_tap_y >= 70 && g_tap_y < 70 + 11 * 38) {        /* tap a song: pick it, tap again: play */
            int rows = 11, top = g_sel - rows / 2; if (top > g_nview - rows) top = g_nview - rows; if (top < 0) top = 0;
            int i = top + (g_tap_y - 70) / 38;
            if (i < g_nview) { if (i == g_sel) g_pressed |= B_OK; else { g_sel = i; sfx(S_TICK); } }
        }
        if (g_touchpad) {                               /* on-screen PLAY / BACK / OPTIONS buttons */
            if (g_nview && tapped(W - 236, H - 84, 220, 72)) g_pressed |= B_OK;
            if (tapped(20, H - 84, 150, 72)) g_pressed |= B_BACK;
            if (tapped(186, H - 84, 150, 72)) { g_state = ST_OPTIONS; sfx(S_OK); return; }
        }
        if (g_pressed & B_BACK) { music_stop(); if (*g_search) { g_search[0] = 0; build_view(); g_preview_for = -1; } else g_state = ST_TITLE; sfx(S_BACK); }
        if (g_pressed & B_OK) { sfx(S_OK); g_songs[g_view[g_sel]].len = song_len(song_file(&g_songs[g_view[g_sel]])); start_song(); return; }
        /* song preview after resting on a song */
        if (g_preview_for != g_sel) { g_preview_for = g_sel; g_preview_t = t + 0.45; music_stop(); }
        else if (g_preview_t && t > g_preview_t) {
            Song *s = &g_songs[g_view[g_sel]]; if (!s->len) s->len = song_len(song_file(s));
            music_play(song_file(s), s->len * 0.33f, 1); g_preview_t = 0;
        }
    } else if (g_state == ST_WARDROBE) {
        update_wardrobe();
    } else if (g_state == ST_OPTIONS) {
        if (g_pressed & B_LEFT) g_offset_ms -= 5; if (g_pressed & B_RIGHT) g_offset_ms += 5;
        if (g_pressed & B_L) g_offset_ms -= 50; if (g_pressed & B_R) g_offset_ms += 50;
        if (g_offset_ms < -300) g_offset_ms = -300; if (g_offset_ms > 300) g_offset_ms = 300;
        if (g_pressed & B_DOWN) g_av_mode = (g_av_mode + 1) % 3; if (g_pressed & B_UP) g_av_mode = (g_av_mode + 2) % 3;
        if (g_pressed & B_OK) g_show_fps = !g_show_fps;
        if (g_pressed & B_SEL) g_res = ((g_res < 0 ? 0 : g_res) + 1) % 6;
        if (tapped(g_rc_cel[0], g_rc_cel[1], g_rc_cel[2], g_rc_cel[3]) || (g_pressed & B_SQ)) { g_cel = !g_cel; sfx(S_TICK); save_settings(); }
        if (tapped(g_rc_out[0], g_rc_out[1], g_rc_out[2], g_rc_out[3]) || (g_pressed & B_HIT)) { g_outline = !g_outline; sfx(S_TICK); save_settings(); }
        if (g_pressed & (B_BACK | B_OPT)) {
            g_state = ST_SELECT; sfx(S_BACK);
            save_settings();
        }
    } else if (g_state == ST_PLAY) {
        if (g_pressed & B_START) {
            g_paused = !g_paused; SDL_PauseAudioDevice(g_dev, g_paused);
        }
        if (g_paused) { if (g_pressed & B_BACK) { SDL_PauseAudioDevice(g_dev, 0); music_stop(); g_state = ST_SELECT; g_preview_for = -1; } return; }
        double mt = music_time();
        if (g_mode == MODE_TOUCH) update_touch(mt); else if (g_mode == MODE_SHOOT) update_osu(mt); else update_play(mt);
        if (g_spin > 0) g_spin = fmaxf(0, g_spin - 0.25f);
        double tail = 60.0 / g_song->bpm * 8;
        int over = g_mode == MODE_TOUCH ? (g_ntn > 0 && g_tn_first >= g_ntn && mt > g_tn[g_ntn - 1].t + tail)
                 : g_mode == MODE_SHOOT ? (g_non > 0 && g_on_first >= g_non && mt > g_on[g_non - 1].t + tail)
                 : (g_cur >= g_nseq && mt > g_seq[g_nseq - 1].end + tail);
        if (!g_playing && g_early_end) {         /* the song stopped right away: report it instead of a fake result */
            g4_log("play: the song stopped after %.2f s (decoding failed)", mt);
            snprintf(g_toast, sizeof g_toast, "The song stopped right away - see a2g4_log.txt"); g_toast_t = now_s();
            music_stop(); g_state = ST_SELECT; g_preview_for = -1; return;
        }
        if (!g_playing || over) {
            g4_log("play: song over (%s) at %.1f s, music clock %.1f s", over ? "chart finished" : "music ended", now_s() - g_state_t, mt);
            music_stop(); g_state = ST_RESULT; g_state_t = t;
            play_victory();
            sfx(S_WIN);                                  /* real Audition 2 win sting over the results */
            int tot = 0; for (int j = 0; j < 5; j++) tot += g_count[j];
            float acc = tot ? (g_count[0] + g_count[1] * 0.8f + g_count[2] * 0.5f + g_count[3] * 0.2f) / tot : 0;
            const char *gr = acc >= 0.95f ? "S" : acc >= 0.85f ? "A" : acc >= 0.7f ? "B" : acc >= 0.5f ? "C" : "D";
            if (!g_autoplay && g_score > g_song->best[g_diff]) { g_song->best[g_diff] = (int)g_score; strcpy(g_song->grade[g_diff], gr); save_scores(); }
        }
    } else if (g_state == ST_RESULT) {
        if ((g_pressed & (B_OK | B_BACK)) || g_tap) { music_stop(); g_state = ST_SELECT; g_preview_for = -1; sfx(S_OK); }
    }
}

#ifndef __vita__
static void screenshot(const char *file)
{
#ifdef A2_GLES
    unsigned char *rgba = malloc(W * H * 4), *px = malloc(W * H * 3);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba);   /* ES2: RGBA is the guaranteed format */
    for (int i = 0; i < W * H; i++) { px[i * 3] = rgba[i * 4]; px[i * 3 + 1] = rgba[i * 4 + 1]; px[i * 3 + 2] = rgba[i * 4 + 2]; }
    free(rgba);
#else
    unsigned char *px = malloc(W * H * 3);
    glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_BYTE, px);
#endif
    FILE *f = fopen(file, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = H - 1; y >= 0; y--) fwrite(px + y * W * 3, 1, W * 3, f);
    fclose(f); free(px);
}
#endif
static void game_init_a(void)
{
    C_NEON = rgba(60, 255, 125, 255); C_NEON2 = rgba(40, 200, 255, 255); C_DIM = rgba(30, 60, 40, 255);
    C_TXT = rgba(235, 255, 242, 255); C_SUB = rgba(150, 190, 165, 255); C_BG0 = rgba(4, 10, 8, 255);
    C_BG1 = rgba(10, 30, 20, 255); C_REV = rgba(255, 70, 190, 255);
    if (G4) {     /* glossy scheme: black and graphite, candy red */
        C_NEON = rgba(235, 40, 50, 255); C_NEON2 = rgba(255, 110, 100, 255); C_DIM = rgba(60, 60, 66, 255);
        C_TXT = rgba(242, 242, 246, 255); C_SUB = rgba(150, 150, 160, 255); C_BG0 = rgba(4, 4, 6, 255);
        C_BG1 = rgba(30, 30, 34, 255); C_REV = rgba(255, 170, 60, 255);
        g_style = 0; g_crew = 0;   /* G4: Powerful style only (mode keeps its default/arg) */
    }
    g_white = tex_white();
    g_vpw = W; g_vph = H;
    text_init();
    /* synthesised fallbacks (used if the real ogg sounds are missing) */
    make_sfx(S_TICK, 1800, 1500, 0.03f, 0.35f, 0); make_sfx(S_OK, 900, 1400, 0.09f, 0.45f, 0);
    make_sfx(S_ARROW, 2200, 2000, 0.025f, 0.25f, 0); make_sfx(S_PERFECT, 1320, 1980, 0.16f, 0.5f, 0);
    make_sfx(S_GREAT, 1200, 1760, 0.15f, 0.5f, 0); make_sfx(S_COOL, 1050, 1500, 0.14f, 0.48f, 0);
    make_sfx(S_GOOD, 950, 1250, 0.13f, 0.45f, 0); make_sfx(S_BAD, 500, 320, 0.12f, 0.42f, 0);
    make_sfx(S_MISS, 220, 90, 0.22f, 0.45f, 1); make_sfx(S_BACK, 600, 380, 0.07f, 0.4f, 0);
    make_sfx(S_FINISH, 700, 1900, 0.3f, 0.55f, 0); make_sfx(S_READY, 800, 800, 0.12f, 0.4f, 0);
    make_sfx(S_GO, 1200, 1600, 0.18f, 0.5f, 0); make_sfx(S_WIN, 900, 1800, 0.45f, 0.55f, 0);
    make_sfx(S_LOSE, 500, 160, 0.5f, 0.5f, 0); make_sfx(S_CHEER, 700, 1500, 0.4f, 0.5f, 1);
    /* real Audition 2 sounds (if the sfx/ pack is present) override the synth ones */
    load_sfx_ogg(S_TICK, path("sfx/ui_on.ogg"), 0.5f);   load_sfx_ogg(S_OK, path("sfx/ui_click.ogg"), 0.7f);
    load_sfx_ogg(S_ARROW, path("sfx/key.ogg"), 0.6f);     load_sfx_ogg(S_BACK, path("sfx/bad.ogg"), 0.6f);
    load_sfx_ogg(S_PERFECT, path("sfx/perfect.ogg"), 0.9f); load_sfx_ogg(S_GREAT, path("sfx/great.ogg"), 0.9f);
    load_sfx_ogg(S_COOL, path("sfx/cool.ogg"), 0.9f);     load_sfx_ogg(S_GOOD, path("sfx/good.ogg"), 0.9f);
    load_sfx_ogg(S_BAD, path("sfx/bad.ogg"), 0.9f);       load_sfx_ogg(S_MISS, path("sfx/miss.ogg"), 0.9f);
    load_sfx_ogg(S_FINISH, path("sfx/finish.ogg"), 0.9f); load_sfx_ogg(S_READY, path("sfx/ready.ogg"), 0.8f);
    load_sfx_ogg(S_GO, path("sfx/go.ogg"), 0.85f);        load_sfx_ogg(S_WIN, path("sfx/win.ogg"), 0.85f);
    load_sfx_ogg(S_LOSE, path("sfx/lose.ogg"), 0.8f);     load_sfx_ogg(S_CHEER, path("sfx/win.ogg"), 0.7f);
}
static void game_init_b(void)
{
    { int st = g_stage, ac = g_accent; load_settings(); if (st) g_stage = st; if (ac) g_accent = ac; } apply_accent();
    if (g_style_cli >= 0) g_style = g_style_cli;
    load_songs(); build_view(); load_avatar();
    if (getenv("A4_DEMORES") && g_nview) {   /* headless: fabricate a result to preview ST_RESULT */
        g_sel = g_shot_sel < g_nview ? g_shot_sel : 0; g_song = &g_songs[g_view[g_sel]];
        g_count[0] = 142; g_count[1] = 38; g_count[2] = 11; g_count[3] = 4; g_count[4] = 3;
        g_score = 1284500; g_maxcombo = 156; g_state = ST_RESULT; g_state_t = -10;
    }
    if (!G4 && g_style && B_HEAD < 0) { g_style = 0; unload_avatar(); load_avatar(); }   /* broken Cool export */
    load_dances(); if (!G4) load_game_stages();
    if (G4) { g_style = 0; g_crew = 0; }   /* G4: Powerful style only */
    if (g_stage >= stage_count()) g_stage = 0;
    load_settings();   /* again: restores worn pieces now that the avatar exists */
    if (g_res < 0) g_res = 0;            /* default to AUTO everywhere: holds ~60 by scaling internal res */
#if defined(A2_UWP) || defined(A2_ANDROID)
    g_touchpad = 1;                      /* phone/tablet only: on-screen arrow pad. Vita uses its buttons. */
#endif
    g_proj = m_persp(38 * PI / 180, (float)W / H, 0.1f, 50);
    g_view3 = m_mul(m_trans(0.0f, -0.62f, -4.9f), m_rotx(0.10f));

}
static void loading_frame(void)
{
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); begin_2d();
    text("A2O", W / 2, 260, 90, C_TXT, 1); text("loading...", W / 2, 310, 18, C_SUB, 1); q_flush();
}

#ifdef A2_3DS
int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    osSetSpeedupEnable(true);                   /* New 3DS: use the faster clock + extra cores */
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    c3dc_init();
    g_out_lat = 0.06; a3ds_audio_open(audio_cb); SDL_PauseAudioDevice(0, 0);
    g_vpw = 400; g_vph = 240; g_res = 1;         /* fixed full res: the scaler's FBO path is off here */
    game_init_a();
    game_init_b();
    double t0 = now_s();
    while (aptMainLoop()) {
        poll_input();
        if (g_quit) break;
        double t = now_s() - t0;
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        c3dc_frame_begin();
        frame_draw(t);
        c3dc_frame_end();
        C3D_FrameEnd(0);
    }
    a3ds_audio_close();
    C3D_Fini();
    gfxExit();
    return 0;
}
#elif defined(A2_G4)
static double g4_t0;
static void g4_type(int ch)
{
    if (ch == 27) { g_kb_open = 0; g4_text_mode = 0; return; }
    if (ch == '\r' || ch == '\n') { kb_key('>'); g4_text_mode = g_kb_open; return; }
    if (ch == 8 || ch == 127) { kb_key('<'); return; }
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '&' || ch == '-' || ch == '\'') kb_key((char)ch);
}
static void g4_idle(void) { glutPostRedisplay(); }
static const char *g4_shot; static double g4_shot_at; static int g4_shot_state = -1, g4_shot_song;
static void g4_display(void)
{
    static int stage_ = 0;            /* first frames: show "loading", then load (the window must be up first) */
    if (stage_ < 2) {
        glViewport(0, 0, g4_winw, g4_winh); loading_frame(); glutSwapBuffers();
        if (++stage_ == 2) { game_init_b(); g4_t0 = now_s(); g4_log("loaded: %d songs, %d avatar parts, %d dance moves listed", g_nsongs, g_nparts, g_ndance_names); }
        return;
    }
    double t = now_s() - g4_t0;
    poll_input();
    g4_text_mode = g_state == ST_SELECT && g_kb_open;
    load_dances_step(1);
    update(t);
    { static double last; double nt = now_s(); if (last) g_fps = lerpf(g_fps, (float)(1.0 / fmax(1e-4, nt - last)), 0.05f); last = nt; }
    g_vpw = g4_winw; g_vph = g4_winh;
    glViewport(0, 0, g4_winw, g4_winh);
    frame_draw(t);
    if (g4_shot) {                     /* test runs: --shot file.ppm seconds state */
        if (g4_shot_state == ST_PLAY && g_state == ST_TITLE) { g_state = ST_SELECT; build_view(); }
        else if (g4_shot_state == ST_PLAY && g_state == ST_SELECT && !g4_shot_song) { g4_shot_song = 1; start_song(); }
        if (g4_shot_state == ST_SELECT && g_state == ST_TITLE) { g_state = ST_SELECT; build_view(); }
        double when = g_state == ST_PLAY ? music_time() : t;
        if (g_state == g4_shot_state && when >= g4_shot_at) { screenshot(g4_shot); printf("shot at %.2f, %.0f fps\n", when, g_fps); exit(0); }
        if (t > 120) exit(1);
    }
    glutSwapBuffers();
    if (g_quit) { music_stop(); exit(0); }
}
int main(int argc, char **argv)
{
    g4_find_data(argc > 0 ? argv[0] : NULL);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc) snprintf(g4_data, sizeof g4_data, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--auto")) g_autoplay = 1;
        else if (!strcmp(argv[i], "--stage") && i + 1 < argc) g_stage = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--res") && i + 1 < argc) g_res = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--mode") && i + 1 < argc) g_mode = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--search") && i + 1 < argc) { snprintf(g_search, sizeof g_search, "%s", argv[++i]); g_kb_open = 1; }
        else if (!strcmp(argv[i], "--shot") && i + 3 < argc) { g4_shot = argv[++i]; g4_shot_at = atof(argv[++i]); g4_shot_state = atoi(argv[++i]); }
    }
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_RGBA | GLUT_DOUBLE | GLUT_DEPTH);
    glutInitWindowSize(W, H);
    glutCreateWindow("A2O G4");
    glutIgnoreKeyRepeat(1);
    glutKeyboardFunc(g4_key); glutSpecialFunc(g4_special);
    glutMouseFunc(g4_mouse); glutMotionFunc(g4_motion); glutPassiveMotionFunc(g4_motion);
    glutReshapeFunc(g4_reshape); glutDisplayFunc(g4_display); glutIdleFunc(g4_idle);
    g_out_lat = g4_audio_open(audio_cb, 44100);
    game_init_a();
    g4_log("A2O G4 - data folder: %s", g4_data);
    g4_log("sound output: %s", g4_sound_ok ? "ok" : "FAILED to open");
    { const char *gl = (const char *)glGetString(GL_RENDERER); g4_log("graphics: %s", gl ? gl : "?"); }
    glutMainLoop();
    return 0;
}
#else
int main(int argc, char **argv)
{
#ifdef __vita__
    scePowerSetArmClockFrequency(444); scePowerSetGpuClockFrequency(222);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    vglInit(0x1000000);
    SDL_Init(SDL_INIT_AUDIO);
#else
    const char *shot_dir = NULL; double shot_at[16]; int nshot = 0, shot_state[16]; double quit_at = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc) g_data = argv[++i];
        else if (!strcmp(argv[i], "--auto")) g_autoplay = 1;
        else if (!strcmp(argv[i], "--search") && i + 1 < argc) { snprintf(g_search, sizeof g_search, "%s", argv[++i]); g_kb_open = 1; }
        else if (!strcmp(argv[i], "--style") && i + 1 < argc) g_style_cli = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--touch")) g_mode = 1;
        else if (!strcmp(argv[i], "--mode") && i + 1 < argc) g_mode = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--res") && i + 1 < argc) g_res = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--wardrobe")) g_state = ST_WARDROBE;
        else if (!strcmp(argv[i], "--options")) g_state = ST_OPTIONS;
        else if (!strcmp(argv[i], "--stage") && i + 1 < argc) g_stage = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--accent") && i + 1 < argc) g_accent = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--shots") && i + 1 < argc) shot_dir = argv[++i];
        else if (!strcmp(argv[i], "--at") && i + 2 < argc && nshot < 16) { shot_state[nshot] = atoi(argv[++i]); shot_at[nshot++] = atof(argv[++i]); }
        else if (!strcmp(argv[i], "--quit") && i + 1 < argc) quit_at = atof(argv[++i]);
        else if (!strcmp(argv[i], "--sel") && i + 1 < argc) g_shot_sel = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--mode") && i + 1 < argc) g_mode = atoi(argv[++i]);
    }
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER);
    for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);
#ifdef A2_GLES
    /* UWP: read songs/settings/assets from the device's writable per-app folder (like ux0:data/A2V on
       the Vita) instead of the read-only install image. Copy your A2V_data contents into this folder
       on the phone; hundreds of songs then live on the device, never in the app package. */
#ifdef A2_ANDROID
    { const char *ext = SDL_AndroidGetExternalStoragePath();            /* /sdcard/Android/data/<pkg>/files - copy A2V_data here over USB */
      if (ext) { static char ap[600]; snprintf(ap, sizeof ap, "%s/", ext); g_data = ap; } }
#else
    { char *pref = SDL_GetPrefPath("A2O", "A2O Overdrive"); if (pref) g_data = pref; }
#endif
#endif
#ifdef A2_GLES
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_Window *win = SDL_CreateWindow("A2O (test build)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_OPENGL);
    SDL_GLContext ctx = SDL_GL_CreateContext(win); (void)ctx;
    SDL_GL_SetSwapInterval(1);
#ifdef A2_GLES
    gc_compat_init();
#else
    p_glCompressedTexImage2D = (PFNCTI)SDL_GL_GetProcAddress("glCompressedTexImage2D");
#endif
#endif
    SDL_AudioSpec want = {0}, have;
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = audio_cb;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    g_out_lat = have.freq > 0 ? 2.0 * have.samples / have.freq : 0.05;   /* ~2 buffers queued in the device */
    SDL_PauseAudioDevice(g_dev, 0);

    game_init_a();
    loading_frame();
#ifdef __vita__
    vglSwapBuffers(GL_FALSE);
#else
    SDL_GL_SwapWindow(win);
#endif
    game_init_b();
    double t0 = now_s();
#ifndef __vita__
    int next_shot = 0;
    if (nshot && shot_state[0] == ST_PLAY) { g_state = ST_SELECT; build_view(); }
#endif
    while (!g_quit) {
        double t = now_s() - t0;
        poll_input();
#ifndef __vita__
        /* scripted test run: jump to a screen, start a song, take screenshots */
        if (nshot && next_shot < nshot) {
            if (shot_state[next_shot] == ST_PLAY && g_state == ST_SELECT && t > 0.5) { if (g_shot_sel < g_nview) g_sel = g_shot_sel; start_song(); }
            if (shot_state[next_shot] == ST_SELECT && g_state == ST_TITLE && t > 0.3) { g_state = ST_SELECT; build_view(); }
        }
#endif
        load_dances_step(2);
        update(t);
        { static double last; double nt = now_s(); if (last) g_fps = lerpf(g_fps, (float)(1.0 / fmax(1e-4, nt - last)), 0.05f); last = nt; }
        frame_draw(t);
#ifdef __vita__
        vglSwapBuffers(GL_FALSE);
#else
        if (shot_dir && next_shot < nshot) {
            double when = shot_state[next_shot] == ST_PLAY ? music_time() : t;
            if ((g_state == shot_state[next_shot] || shot_state[next_shot] == 99) && when >= shot_at[next_shot]) {
                char f[512]; snprintf(f, sizeof f, "%s/shot%d.ppm", shot_dir, next_shot); screenshot(f);
                printf("shot %d at %.2f (state %d)\n", next_shot, when, g_state); fflush(stdout); next_shot++;
            }
        }
        if (g_state == ST_RESULT && shot_dir && next_shot < nshot && shot_state[next_shot] == ST_RESULT && t - g_state_t > 1.0) {
            char f[512]; snprintf(f, sizeof f, "%s/shot%d.ppm", shot_dir, next_shot); screenshot(f);
            printf("shot %d result\n", next_shot); next_shot++;
        }
        if (quit_at && t > quit_at) g_quit = 1;
        if (shot_dir && next_shot >= nshot && nshot) g_quit = 1;
        SDL_GL_SwapWindow(win);
#endif
    }
    music_stop();
#ifdef __vita__
    sceKernelExitProcess(0);
#endif
    return 0;
}
#endif /* A2_G4 */
