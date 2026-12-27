/* Play with a language whose pack isn't on the SD card: downloaded first, as the PC launcher does at Play (main.js
 * ensureLanguage), on a thread behind a progress box (B cancels). Included by launcher.c before play(). */
#include <curl/curl.h>
#include <pthread.h>
#include "lang_catalog.h"

typedef struct { const LangPack* pack; char dir[600]; LangJob job; int done, ok; } LdRun;

static void* ld_worker(void* arg)
{
    LdRun* r = arg;
    r->ok = lp_install(r->dir, r->pack, NULL, &r->job);
    __atomic_store_n(&r->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void ld_draw(const LdRun* r)
{
    color(ld->pal->backdrop, 255);
    SDL_RenderClear(ren);
    if (skin) nui_background();
    modal(290, 220, 700, 260);
    char line[200], part[80];
    snprintf(line, sizeof line, TRF("Downloading the %s language pack"), r->pack->name);
    text(F_LABEL, 640, 250, C->text, 255, CENTER, line);
    const float done = fminf(1, (float)r->job.have / r->pack->size);
    if (skin) ui_meter_draw(&(UiMeter){330, 320, 620, done, skin->accent, 255});
    else {
        fill_round(330, 318, 620, 14, 7, C->group_line, 255);
        if (done > 0.02f) fill_round(330, 318, 620 * done, 14, 7, ld->pal->play, 255);
    }
    if (r->job.cancel) snprintf(part, sizeof part, "%s", TR("Cancelling..."));
    else if (r->job.installing) snprintf(part, sizeof part, "%s", TR("Installing..."));
    else snprintf(part, sizeof part, "%.1f / %.1f MB", r->job.have / 1048576.0, r->pack->size / 1048576.0);
    text(F_BODY, 640, 346, C->muted, 255, CENTER, part);
    if (skin) nui_hints("B  Cancel");   /* (the buttons only in the foot line) */
    else {
        fill_round(500, 398, 280, 52, 11, C->group_line, 255);
        text(F_LABEL, 640, 410, C->text, 255, CENTER, "B  Cancel");
    }
    SDL_RenderPresent(ren);
}

/* 1: the pack is installed; 0: said why not */
static int ld_download(const LangPack* pack, const char* languages)
{
    if (R_FAILED(nifmInitialize(NifmServiceType_User))) { say("No network connection. Connect to the internet or choose English."); return 0; }
    NifmInternetConnectionStatus st = 0;
    const int online = R_SUCCEEDED(nifmGetInternetConnectionStatus(NULL, NULL, &st)) && st == NifmInternetConnectionStatus_Connected;
    nifmExit();
    if (!online) { say("No network connection. Connect to the internet or choose English."); return 0; }

    const Result rc = socketInitializeDefault();
    const int own_sockets = R_SUCCEEDED(rc);
    if (!own_sockets && rc != MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
        colo_log("launcher: language pack: socketInitialize %#x\n", rc);
        say("The network couldn't be started.");
        return 0;
    }
    static LdRun r;
    memset(&r, 0, sizeof r);
    r.pack = pack;
    snprintf(r.dir, sizeof r.dir, "%s", languages);

    pthread_t th;
    int started = 0;
    if (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) {
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 512 * 1024);
        started = pthread_create(&th, &a, ld_worker, &r) == 0;
        pthread_attr_destroy(&a);
        if (!started) curl_global_cleanup();
    }
    if (started) {
        PadState p;
        padInitializeDefault(&p);
        padUpdate(&p);
        u64 held = 0;
        while (!__atomic_load_n(&r.done, __ATOMIC_ACQUIRE)) {
            if (!appletMainLoop()) r.job.cancel = 1;
            padUpdate(&p);
            held = padGetButtons(&p);
            HidTouchScreenState ts = {0};
            if (padGetButtonsDown(&p) & HidNpadButton_B) r.job.cancel = 1;
            if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0 && ts.touches[0].x >= 500 && ts.touches[0].x < 780 && ts.touches[0].y >= 398
                && ts.touches[0].y < 450) r.job.cancel = 1;
            title_music_frame();
            ld_draw(&r);
            svcSleepThread(10000000);
        }
        pthread_join(th, NULL);
        curl_global_cleanup();
        while ((held & HidNpadButton_B) && appletMainLoop()) {   /* (B let go here: the page below doesn't take it) */
            padUpdate(&p);
            held = padGetButtons(&p);
            svcSleepThread(10000000);
        }
    }
    if (own_sockets) socketExit();
    if (started && r.ok) { colo_log("launcher: language pack %s installed in %s\n", pack->code, languages); return 1; }
    colo_log("launcher: language pack %s: %s\n", pack->code, started ? r.job.error : "not started");
    if (started && r.job.cancel) say("Download cancelled.");
    else say("Couldn't download the %s language pack (%s). Check your connection, or choose English.", pack->name,
             started ? TR(r.job.error) : TR("network"));
    return 0;
}

/* The chosen language's pack is there, or has just been downloaded: 1. Else 0, said why. */
static int language_ensure(void)
{
    const char* code = row_value("language");
    char f[600];
    if (!*code || !strcmp(code, "en")) return 1;
    const LangPack* pack = !strcmp(gm->id, "xd") ? LANG_PACKS_XD : LANG_PACKS_COLOSSEUM;
    while (pack->code && strcmp(pack->code, code)) pack++;
    if (!pack->code) {   /* (not one of the catalog's: only what is on the card) */
        if (language_folder(f, sizeof f) >= 0) return 1;
        say("That language pack isn't on the SD card: put its folder in %s.", f);
        return 0;
    }
    snprintf(f, sizeof f, "%s/languages", DIR_);
    return lp_ready(f, pack) || ld_download(pack, f);
}
