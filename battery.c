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
 * It asks the PMU every 10 seconds and flashes the screen once when, on
 * battery, 10 % or 5 minutes are left; the text then starts with "LOW".
 *
 * It is a commodity: Exchange can hide it (the window closes and lets
 * go of the screen, e.g. for a change of screen mode), show it again
 * and remove it, and a second start only brings the first one's window
 * back.  When the Workbench screen is about to close and reopen, as for
 * a new screen mode, it closes its window by itself and opens it again
 * on the new screen.  Start it from WBStartup (Prefs/WBStartup).  Battery 1 only.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <exec/exec.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/notify.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <expansion/pci.h>
#include <libraries/commodities.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/expansion.h>
#include <proto/commodities.h>
#include <stdio.h>
#include <string.h>

#include "pmuio.h"

static const char __attribute__((used)) verstag[] = "$VER: Battery 1.2 (12.12.2026)";

#define POLL_SECS   10
#define WIDEST      "LOW 100% 00:00"
#define ICON_W(rp)  (3 * (rp)->TxHeight / 2 + 6)   /* battery picture and gap */

struct Library *IntuitionBase, *GfxBase, *CxBase;
struct IntuitionIFace *IIntuition;
struct GraphicsIFace *IGraphics;
struct CommoditiesIFace *ICommodities;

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

static struct Screen *scr;
static struct DrawInfo *dri;
static struct Window *win;

/* Open the window on the default public screen. */
static int open_ui(void)
{
    struct Gadget *g;
    int width, barh, right, left;

    if (win)
        return 1;
    if (!(scr = IIntuition->LockPubScreen(NULL)))
        return 0;
    if (!(dri = IIntuition->GetScreenDrawInfo(scr))) {
        IIntuition->UnlockPubScreen(NULL, scr);
        scr = NULL;
        return 0;
    }
    barh = scr->BarHeight + 1;
    width = IGraphics->TextLength(&scr->RastPort, WIDEST, strlen(WIDEST)) + 8 +
            ICON_W(&scr->RastPort);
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
    win = IIntuition->OpenWindowTags(NULL,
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
    if (win)
        IGraphics->SetFont(win->RPort, dri->dri_Font);
    return win != NULL;
}

/* Close the window and let go of the screen, so that it can close. */
static void close_ui(void)
{
    if (win)
        IIntuition->CloseWindow(win);
    win = NULL;
    if (scr && pen_green >= 0)
        IGraphics->ReleasePen(scr->ViewPort.ColorMap, pen_green);
    if (scr && pen_red >= 0)
        IGraphics->ReleasePen(scr->ViewPort.ColorMap, pen_red);
    pen_green = pen_red = -1;
    if (bar_bm)
        IGraphics->FreeBitMap(bar_bm);
    bar_bm = NULL;
    if (dri)
        IIntuition->FreeScreenDrawInfo(scr, dri);
    dri = NULL;
    if (scr)
        IIntuition->UnlockPubScreen(NULL, scr);
    scr = NULL;
}

int main(void)
{
    struct MsgPort *cxport = NULL, *tport = NULL, *snport = NULL;
    APTR snreq = NULL;
    int reopen_in = 0;
    struct TimeRequest *tr = NULL;
    struct NewBroker nb;
    CxObj *broker = NULL;
    char text[48], shown[48] = "";
    int rc = RETURN_FAIL, low, was_low = 0, level, charging;
    int shown_level = -2, shown_charging = -1, shown_low = -1;
    int tries, secs = 0, running = 1, visible = 1, timer_open = 0, sent = 0;
    int32 cxerr = 0;
    uint32 sigs, cxsig, tsig, snsig;

    IntuitionBase = IExec->OpenLibrary("intuition.library", 50);
    GfxBase = IExec->OpenLibrary("graphics.library", 50);
    CxBase = IExec->OpenLibrary("commodities.library", 50);
    IIntuition = IntuitionBase ? (struct IntuitionIFace *)
        IExec->GetInterface(IntuitionBase, "main", 1, NULL) : NULL;
    IGraphics = GfxBase ? (struct GraphicsIFace *)
        IExec->GetInterface(GfxBase, "main", 1, NULL) : NULL;
    ICommodities = CxBase ? (struct CommoditiesIFace *)
        IExec->GetInterface(CxBase, "main", 1, NULL) : NULL;
    if (!IIntuition || !IGraphics || !ICommodities)
        goto out;

    /* one copy only: a second start tells the first (CXCMD_UNIQUE, which
       brings its window back) and ends here */
    cxport = IExec->AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    tport = IExec->AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    snport = IExec->AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    if (!cxport || !tport || !snport)
        goto out;
    memset(&nb, 0, sizeof(nb));
    nb.nb_Version = NB_VERSION;
    nb.nb_Name = "Battery";
    nb.nb_Title = "Battery 1.2";
    nb.nb_Descr = "PowerBook battery in the title bar";
    nb.nb_Unique = NBU_UNIQUE | NBU_NOTIFY;
    nb.nb_Flags = COF_SHOW_HIDE;
    nb.nb_Port = cxport;
    if (!(broker = ICommodities->CxBroker(&nb, &cxerr))) {
        rc = cxerr == CBERR_DUP ? RETURN_OK : RETURN_FAIL;
        goto out;
    }

    find_via();
    if (!battery_text(text, sizeof(text), &low, &level, &charging)) {
        printf("Battery: no battery answer from the PMU\n");
        goto out;
    }
    tr = IExec->AllocSysObjectTags(ASOT_IOREQUEST,
        ASOIOR_Size, sizeof(struct TimeRequest), ASOIOR_ReplyPort, tport, TAG_DONE);
    if (!tr || IExec->OpenDevice("timer.device", UNIT_VBLANK, (struct IORequest *)tr, 0))
        goto out;
    timer_open = 1;

    /* started before Workbench is loaded (S:User-Startup): wait for it,
       up to two minutes, so the bar has its final look */
    for (tries = 0; tries < 120 && !IExec->FindPort("WORKBENCH"); tries++) {
        IDOS->Delay(50);
        if (IExec->SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            goto out;
    }
    if (tries)
        IDOS->Delay(150);
    if (!open_ui()) {
        printf("Battery: can't open the window\n");
        goto out;
    }
    ICommodities->ActivateCxObj(broker, TRUE);
    /* Intuition tells us before the Workbench screen closes (a change
       of screen mode) and waits for the reply: the window closes first */
    snreq = IIntuition->StartScreenNotifyTags(
        SNA_PubName, "Workbench",
        SNA_MsgPort, snport,
        SNA_Notify, SNOTIFY_BEFORE_CLOSEWB | SNOTIFY_AFTER_OPENWB | SNOTIFY_WAIT_REPLY,
        TAG_DONE);
    snsig = 1UL << snport->mp_SigBit;
    cxsig = 1UL << cxport->mp_SigBit;
    tsig = 1UL << tport->mp_SigBit;

    while (running) {
        if (secs == 0 && battery_text(text, sizeof(text), &low, &level, &charging)) {
            if (win && (strcmp(text, shown) != 0 || level != shown_level ||
                        charging != shown_charging || low != shown_low)) {
                draw(win, dri, text, level, charging, low);
                strcpy(shown, text);
                shown_level = level;
                shown_charging = charging;
                shown_low = low;
            }
            if (low && !was_low)
                IIntuition->DisplayBeep(NULL);
            was_low = low;
        }
        if (++secs >= POLL_SECS)
            secs = 0;

        tr->Request.io_Command = TR_ADDREQUEST;
        tr->Time.Seconds = 1;
        tr->Time.Microseconds = 0;
        IExec->SendIO((struct IORequest *)tr);
        sent = 1;
        sigs = IExec->Wait(cxsig | tsig | snsig | SIGBREAKF_CTRL_C);
        if (sigs & SIGBREAKF_CTRL_C)
            running = 0;
        if (sigs & snsig) {
            struct ScreenNotifyMessage *sm;
            while ((sm = (struct ScreenNotifyMessage *)IExec->GetMsg(snport))) {
                if (sm->snm_Class == SNOTIFY_BEFORE_CLOSEWB) {
                    close_ui();
                    reopen_in = 5;      /* in case the screen stays after all */
                } else if (sm->snm_Class == SNOTIFY_AFTER_OPENWB)
                    reopen_in = 2;      /* let the new bar be drawn first */
                IExec->ReplyMsg((struct Message *)sm);
            }
        }
        if (reopen_in > 0 && (sigs & tsig) && --reopen_in == 0 && visible && !win &&
            running && open_ui()) {
            shown[0] = 0;
            secs = 0;
        }
        if (sigs & cxsig) {
            CxMsg *m;
            while ((m = (CxMsg *)IExec->GetMsg(cxport))) {
                uint32 type = ICommodities->CxMsgType(m), id = ICommodities->CxMsgID(m);
                IExec->ReplyMsg((struct Message *)m);
                if (type != CXM_COMMAND)
                    continue;
                switch (id) {
                case CXCMD_KILL:
                    running = 0;
                    break;
                case CXCMD_DISABLE:
                case CXCMD_DISAPPEAR:
                    visible = 0;
                    if (id == CXCMD_DISABLE)
                        ICommodities->ActivateCxObj(broker, FALSE);
                    break;
                case CXCMD_ENABLE:
                    ICommodities->ActivateCxObj(broker, TRUE);
                    /* fall through */
                case CXCMD_APPEAR:
                case CXCMD_UNIQUE:
                    visible = 1;
                    break;
                }
            }
            if (!visible && win)
                close_ui();
            else if (visible && !win && running && reopen_in == 0 && open_ui()) {
                shown[0] = 0;       /* draw at once */
                secs = 0;
            }
        }
        /* take the timer request back before it is used again */
        if (!IExec->CheckIO((struct IORequest *)tr))
            IExec->AbortIO((struct IORequest *)tr);
        IExec->WaitIO((struct IORequest *)tr);
        IExec->SetSignal(0, tsig);
        sent = 0;
    }
    rc = RETURN_OK;
out:
    (void)sent;
    close_ui();
    if (timer_open)
        IExec->CloseDevice((struct IORequest *)tr);
    if (tr)
        IExec->FreeSysObject(ASOT_IOREQUEST, tr);
    if (snreq) {
        /* a request that is being served can't be ended: answer and retry */
        while (!IIntuition->EndScreenNotify(snreq)) {
            struct Message *m;
            while ((m = IExec->GetMsg(snport)))
                IExec->ReplyMsg(m);
            IDOS->Delay(5);
        }
    }
    if (snport) {
        struct Message *m;
        while ((m = IExec->GetMsg(snport)))
            IExec->ReplyMsg(m);
        IExec->FreeSysObject(ASOT_PORT, snport);
    }
    if (broker)
        ICommodities->DeleteCxObjAll(broker);
    if (cxport) {
        struct Message *m;
        while ((m = IExec->GetMsg(cxport)))
            IExec->ReplyMsg(m);
        IExec->FreeSysObject(ASOT_PORT, cxport);
    }
    if (tport)
        IExec->FreeSysObject(ASOT_PORT, tport);
    if (ICommodities)
        IExec->DropInterface((struct Interface *)ICommodities);
    if (IGraphics)
        IExec->DropInterface((struct Interface *)IGraphics);
    if (IIntuition)
        IExec->DropInterface((struct Interface *)IIntuition);
    if (CxBase)
        IExec->CloseLibrary(CxBase);
    if (GfxBase)
        IExec->CloseLibrary(GfxBase);
    if (IntuitionBase)
        IExec->CloseLibrary(IntuitionBase);
    return rc;
}
