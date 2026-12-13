/*
 * Battery - PowerBook battery state in the Workbench screen's title bar
 * (AmigaOS 4.1).
 *
 * A small borderless window that stays on top, at the right of the
 * title bar, shows a battery picture filled in green to the charge level
 * (red when low) and what the PMU's smart battery query says (see pmu.c,
 * PMU BATTERY):
 *
 *   [icon] 53% 0:09            on battery, time left
 *   [icon] 58% 0:22            charging (a lightning bolt on the icon), time to full
 *   [icon] 100%                adapter connected, not charging
 *   AC, no battery
 *
 * It asks the PMU every 10 seconds and beeps the screen once when, on
 * battery, 10 % or 5 minutes are left; the text then starts with "LOW".
 * Start it with  Run >NIL: Battery  (e.g. in S:User-Startup); Ctrl-C or
 * Break stops it.  Battery 1 only.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <exec/exec.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <expansion/pci.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/expansion.h>
#include <stdio.h>
#include <string.h>

#include "pmuio.h"

static const char __attribute__((used)) verstag[] = "$VER: Battery 1.0 (12.12.2026)";

#define POLL_SECS   10
#define WIDEST      "LOW 100% 00:00"
#define ICON_W(rp)  (3 * (rp)->TxHeight / 2 + 6)   /* battery picture and gap */

struct Library *IntuitionBase, *GfxBase;
struct IntuitionIFace *IIntuition;
struct GraphicsIFace *IGraphics;

/* 1 if the PMU answered; text gets the line to show, *level the charge
   in percent (-1 without a battery), *low is set when the battery is
   nearly empty */
static int battery_text(char *text, size_t size, int *low, int *level, int *charging)
{
    uint8 d[1] = { 1 }, r[16];
    int32 charge, full, cur, pct, min = -1;
    int n = pmu_var(PMU_SMART_BATTERY_STATE, d, 1, r, 16);

    *low = 0;
    *level = -1;
    *charging = 0;
    if (n < 2)
        return 0;
    if (!(r[1] & 0x04)) {
        snprintf(text, size, "%s", (r[1] & 0x01) ? "AC, no battery" : "No battery");
        return 1;
    }
    if (r[0] == 5 && n >= 10) {
        charge = (r[2] << 8) | r[3];
        full = (r[4] << 8) | r[5];
        cur = (int16)((r[6] << 8) | r[7]);
    } else if ((r[0] == 3 || r[0] == 4) && n >= 6) {
        charge = r[2];
        full = r[3];
        cur = (int8)r[4];
    } else
        return 0;
    pct = full > 0 ? charge * 100 / full : 0;
    if (pct > 100)
        pct = 100;
    *level = pct;
    if (!(r[1] & 0x01)) {
        /* the current still shows the charging value for about 10 s
           after the adapter is pulled: no estimate until it is negative */
        if (cur < 0)
            min = charge * 60 / -cur;
        *low = pct <= 10 || (min >= 0 && min <= 5);
        if (min >= 0)
            snprintf(text, size, "%s%ld%% %ld:%02ld", *low ? "LOW " : "",
                     (long)pct, (long)(min / 60), (long)(min % 60));
        else
            snprintf(text, size, "%s%ld%%", *low ? "LOW " : "", (long)pct);
    } else if ((r[1] & 0x02) && cur > 0 && full > charge) {
        min = (full - charge) * 60 / cur;
        *charging = 1;
        snprintf(text, size, "%ld%% %ld:%02ld", (long)pct,
                 (long)(min / 60), (long)(min % 60));
    } else
        snprintf(text, size, "%ld%%", (long)pct);
    return 1;
}

/* a battery outline with a terminal on the right, filled from the left
   up to the charge level, then the text */
static struct BitMap *bar_bm;       /* the title bar under the window */
static int32 pen_green = -1, pen_red = -1;

static void draw(struct Window *w, struct DrawInfo *dri, const char *text, int level,
                 int charging, int low)
{
    struct RastPort *rp = w->RPort;
    int len = strlen(text), tw, x, y, bh, bw, fill;

    if (bar_bm)
        IGraphics->BltBitMapRastPort(bar_bm, 0, 0, rp, 0, 0, w->Width, w->Height, 0xc0);
    else {
        IGraphics->SetAPen(rp, dri->dri_Pens[BARBLOCKPEN]);
        IGraphics->RectFill(rp, 0, 0, w->Width - 1, w->Height - 1);
    }
    IGraphics->SetAPen(rp, dri->dri_Pens[BARDETAILPEN]);
    IGraphics->SetBPen(rp, dri->dri_Pens[BARBLOCKPEN]);
    IGraphics->SetDrMd(rp, JAM1);
    tw = IGraphics->TextLength(rp, text, len);
    x = w->Width - tw - 4 > 0 ? w->Width - tw - 4 : 0;
    IGraphics->Move(rp, x, (w->Height - rp->TxHeight) / 2 + rp->TxBaseline);
    IGraphics->Text(rp, text, len);

    bh = rp->TxHeight - 4;
    if (bh < 6)
        bh = 6;
    bw = ICON_W(rp) - 6;
    x -= ICON_W(rp);
    y = (w->Height - bh) / 2;
    if (level < 0 || x < 0)
        return;
    IGraphics->Move(rp, x, y);
    IGraphics->Draw(rp, x + bw - 1, y);
    IGraphics->Draw(rp, x + bw - 1, y + bh - 1);
    IGraphics->Draw(rp, x, y + bh - 1);
    IGraphics->Draw(rp, x, y);
    IGraphics->RectFill(rp, x + bw, y + bh / 4, x + bw + 1, y + bh - 1 - bh / 4);
    fill = (bw - 4) * level / 100;
    if (fill > 0) {
        int32 pen = low ? pen_red : pen_green;
        if (pen >= 0)
            IGraphics->SetAPen(rp, pen);
        IGraphics->RectFill(rp, x + 2, y + 2, x + 1 + fill, y + bh - 3);
        IGraphics->SetAPen(rp, dri->dri_Pens[BARDETAILPEN]);
    }
    if (charging) {
        /* lightning bolt in the middle, two pixels wide */
        int cx = x + bw / 2, my = y + bh / 2, d = bh / 3, i;
        for (i = 0; i <= 1; i++) {
            IGraphics->Move(rp, cx + d + i, y + 1);
            IGraphics->Draw(rp, cx - d + i, my);
            IGraphics->Draw(rp, cx + d + i, my);
            IGraphics->Draw(rp, cx - d + i, y + bh - 2);
        }
    }
}

int main(void)
{
    struct Screen *scr = NULL;
    struct DrawInfo *dri = NULL;
    struct Window *w = NULL;
    char text[48], shown[48] = "";
    int rc = RETURN_FAIL, low, was_low = 0, ticks = 0, width, barh;
    int level, shown_level = -2, right, left, charging, shown_charging = -1, shown_low = -1;
    struct Gadget *g;
    int tries;

    IntuitionBase = IExec->OpenLibrary("intuition.library", 50);
    GfxBase = IExec->OpenLibrary("graphics.library", 50);
    IIntuition = IntuitionBase ? (struct IntuitionIFace *)
        IExec->GetInterface(IntuitionBase, "main", 1, NULL) : NULL;
    IGraphics = GfxBase ? (struct GraphicsIFace *)
        IExec->GetInterface(GfxBase, "main", 1, NULL) : NULL;
    if (!IIntuition || !IGraphics)
        goto out;

    find_via();
    if (!battery_text(text, sizeof(text), &low, &level, &charging)) {
        printf("Battery: no battery answer from the PMU\n");
        goto out;
    }
    /* started from S:User-Startup, Workbench isn't loaded yet: wait
       for it (up to two minutes) so the bar has its final look */
    for (tries = 0; tries < 120 && !IExec->FindPort("WORKBENCH"); tries++) {
        IDOS->Delay(50);
        if (IExec->SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            goto out;
    }
    if (tries)
        IDOS->Delay(150);
    if (!(scr = IIntuition->LockPubScreen(NULL)) ||
        !(dri = IIntuition->GetScreenDrawInfo(scr)))
        goto out;
    barh = scr->BarHeight + 1;
    width = IGraphics->TextLength(&scr->RastPort, WIDEST, strlen(WIDEST)) + 8 + ICON_W(&scr->RastPort);
    /* right up against the screen's depth gadget: its left edge from
       the screen's gadget list, or a bar height from the right if it
       isn't found there */
    right = scr->Width - barh;
    for (g = scr->FirstGadget; g; g = g->NextGadget)
        if ((g->GadgetType & GTYP_SYSTYPEMASK) == GTYP_SDEPTH)
            right = (g->Flags & GFLG_RELRIGHT) ? scr->Width - 1 + g->LeftEdge : g->LeftEdge;
    left = right - width;
    /* keep what the title bar looks like there (it may be a gradient or
       a picture) as the window's background */
    if (scr->BarLayer && (bar_bm = IGraphics->AllocBitMap(width, barh,
            IGraphics->GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH), 0,
            scr->RastPort.BitMap))) {
        struct RastPort trp;
        IGraphics->InitRastPort(&trp);
        trp.BitMap = bar_bm;
        IGraphics->ClipBlit(scr->BarLayer->rp, left, 0, &trp, 0, 0, width, barh - 1, 0xc0);
    }
    pen_green = IGraphics->ObtainBestPen(scr->ViewPort.ColorMap,
        0x20000000, 0xc0000000, 0x30000000, OBP_Precision, PRECISION_GUI, TAG_DONE);
    pen_red = IGraphics->ObtainBestPen(scr->ViewPort.ColorMap,
        0xe0000000, 0x20000000, 0x20000000, OBP_Precision, PRECISION_GUI, TAG_DONE);
    w = IIntuition->OpenWindowTags(NULL,
        WA_PubScreen, scr,
        WA_Left, left,
        WA_Top, 0,
        WA_Width, width,
        WA_Height, barh - 1,
        WA_Borderless, TRUE,
        WA_Activate, FALSE,
        WA_ToolBox, TRUE,
        WA_StayTop, TRUE,
        WA_RMBTrap, TRUE,
        WA_SmartRefresh, TRUE,
        TAG_DONE);
    if (!w) {
        printf("Battery: can't open the window\n");
        goto out;
    }
    IGraphics->SetFont(w->RPort, dri->dri_Font);

    for (;;) {
        if (ticks == 0 && battery_text(text, sizeof(text), &low, &level, &charging)) {
            if (strcmp(text, shown) != 0 || level != shown_level ||
                charging != shown_charging || low != shown_low) {
                draw(w, dri, text, level, charging, low);
                shown_low = low;
                strcpy(shown, text);
                shown_level = level;
                shown_charging = charging;
            }
            if (low && !was_low)
                IIntuition->DisplayBeep(scr);
            was_low = low;
        }
        if (++ticks >= POLL_SECS)
            ticks = 0;
        IDOS->Delay(50);
        if (IExec->SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            break;
    }
    rc = RETURN_OK;
out:
    if (w)
        IIntuition->CloseWindow(w);
    if (scr && pen_green >= 0)
        IGraphics->ReleasePen(scr->ViewPort.ColorMap, pen_green);
    if (scr && pen_red >= 0)
        IGraphics->ReleasePen(scr->ViewPort.ColorMap, pen_red);
    if (bar_bm)
        IGraphics->FreeBitMap(bar_bm);
    if (dri)
        IIntuition->FreeScreenDrawInfo(scr, dri);
    if (scr)
        IIntuition->UnlockPubScreen(NULL, scr);
    if (IGraphics)
        IExec->DropInterface((struct Interface *)IGraphics);
    if (IIntuition)
        IExec->DropInterface((struct Interface *)IIntuition);
    if (GfxBase)
        IExec->CloseLibrary(GfxBase);
    if (IntuitionBase)
        IExec->CloseLibrary(IntuitionBase);
    return rc;
}
