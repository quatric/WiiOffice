/* WiiOffice launcher: pick Word, Excel or PowerPoint-style app. */
#include <stdio.h>
#include <string.h>
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <input_wii.h>
#include <wiiosk.h>
#include "spell.h"
#include "ui.h"

int word_main(int, char **);
int excel_main(int, char **);
int ppt_main(int, char **);

static const struct {
    const char *name, *sub;
    u32 col;
    int letter;
} apps[3] = {
    {"WiiWord", "Documents (.docx)", RGB(43, 87, 154), 'W'},
    {"WiiExcel", "Spreadsheets (.xlsx)", RGB(33, 115, 70), 'X'},
    {"WiiPoint", "Presentations (.pptx)", RGB(210, 71, 38), 'P'},
};

static int run(int argc, char **argv)
{
    char fontdir[300] = "/apps/WiiOffice/fonts";
    if (argc > 0 && argv && argv[0]) {
        const char *sl = strrchr(argv[0], '/');
        if (sl && sl > argv[0]) snprintf(fontdir, sizeof fontdir, "%.*s/fonts", (int)(sl - argv[0]), argv[0]);
    }
    fatInitDefault();
    {
        char list[320];
        snprintf(list, sizeof list, "%.*s/words.txt", (int)strlen(fontdir) - 6, fontdir); /* beside the fonts folder */
        spell_set_file(list);
    }
    if (gfx_init(fontdir) != 0) {
        printf("Fonts not found in %s\n", fontdir);
        for (;;)
            VIDEO_WaitVSync();
    }
    int focus = 0;
    for (;;) {
        INPUT_Init();
        INPUT_SetScreenSize(gfx_w(), gfx_h());
        INPUT_KeyboardMapClear();
        ui_init();
        int pick = -1;
        while (pick < 0) {
            ui_begin();
            if (ui.down & WPAD_BUTTON_HOME) { /* HOME on the launcher leaves WiiOffice */
                INPUT_Shutdown();
                return 0;
            }
            float W = gfx_w(), H = gfx_h();
            gfx_rect(0, 0, W, H, RGB(243, 243, 243));
            gfx_rect(0, 0, W, 54, RGB(40, 40, 48));
            gfx_text(FACE(0, 1, 0), 26, "WiiOffice", 24, 38, C_WHITE);
            gfx_text(0, 13, "Choose an app", W - 24 - gfx_text_w(0, 13, "Choose an app"), 34, RGB(200, 200, 210));
            float tw = (W - 24 * 4) / 3, ty = 110, th = 250;
            if (ui.down & (WPAD_BUTTON_LEFT | WPAD_BUTTON_UP)) focus = (focus + 2) % 3;
            if (ui.down & (WPAD_BUTTON_RIGHT | WPAD_BUTTON_DOWN)) focus = (focus + 1) % 3;
            input_key_event ev;
            while (ui_key(&ev)) {
                if (ev.code == 0x4F)
                    focus = (focus + 1) % 3;
                else if (ev.code == 0x50)
                    focus = (focus + 2) % 3;
                else if (ev.code == 0x28 || ev.code == 0x58)
                    pick = focus;
                else if (ev.ch >= '1' && ev.ch <= '3')
                    pick = ev.ch - '1';
            }
            if (ui.down & WPAD_BUTTON_A) pick = focus;
            for (int i = 0; i < 3; i++) {
                float x = 24 + i * (tw + 24);
                int hv = ui_hover(x, ty, tw, th);
                if (hv) focus = i;
                if (hv && ui.click) {
                    ui_consume();
                    pick = i;
                }
                if (i == focus) gfx_rect(x - 4, ty - 4, tw + 8, th + 8, apps[i].col);
                gfx_rect(x, ty, tw, th, C_WHITE);
                gfx_frame(x, ty, tw, th, RGB(200, 200, 200));
                gfx_rect(x, ty, tw, 150, apps[i].col);
                char l[2] = {apps[i].letter, 0};
                gfx_text(FACE(0, 1, 0), 96, l, x + (tw - gfx_text_w(FACE(0, 1, 0), 96, l)) / 2, ty + 112, C_WHITE);
                gfx_text(FACE(0, 1, 0), 22, apps[i].name, x + (tw - gfx_text_w(FACE(0, 1, 0), 22, apps[i].name)) / 2,
                         ty + 190, RGB(40, 40, 40));
                gfx_text(0, 13, apps[i].sub, x + (tw - gfx_text_w(0, 13, apps[i].sub)) / 2, ty + 216,
                         RGB(110, 110, 110));
            }
            gfx_text(0, 12, "Point and click, or D-pad + A.  Keyboard: 1 / 2 / 3.", 24, H - 24, RGB(120, 120, 120));
            ui_end();
        }
        if (pick == 0)
            word_main(argc, argv);
        else if (pick == 1)
            excel_main(argc, argv);
        else
            ppt_main(argc, argv);
        argc = argc > 1 ? 1 : argc; /* a file passed on the command line opens only once */
    }
}

/* Formulas are worked out by recursion, which needs far more stack than the console's first thread has, so
   everything runs on a thread with room to spare. */
static struct {
    int argc;
    char **argv;
    int result;
} started;
static u8 stack[512 * 1024] __attribute__((aligned(32)));

static void *run_thread(void *unused)
{
    (void)unused;
    started.result = run(started.argc, started.argv);
    return NULL;
}

int main(int argc, char **argv)
{
    lwp_t thread;
    started.argc = argc, started.argv = argv;
    if (LWP_CreateThread(&thread, run_thread, NULL, stack, sizeof stack, 64) != 0) return run(argc, argv);
    LWP_JoinThread(thread, NULL);
    return started.result;
}
