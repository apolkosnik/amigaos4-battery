/*
 * Battery - PowerBook battery state in the Workbench screen's title bar
 * (AmigaOS 4.1).
 *
 * At the right of the title bar, next to the depth gadget, it draws a
 * battery picture filled in green to the charge level (red when low)
 * and what the PMU's smart battery query says (see amigaos4-pmu, PMU
 * BATTERY):
 *
 *   [icon] 53% 0:09     on battery, time left
 *   [icon] 58% 0:22     charging (a lightning bolt on the icon), time to full
 *   [icon] 100%         adapter connected, not charging
 *   [plug]              no battery: the power comes from the mains
 *
 * It asks the PMU every 10 seconds and flashes the screen once when, on
 * battery, 10 % or 5 minutes are left; the fill then turns red.
 *
 * It draws into the bar itself and has no window, so the bar keeps its
 * look and the screen can close at any time (a new screen mode).
 *
 * It is a commodity: Exchange can hide it, show it again and remove it,
 * and a second start only brings the first one's display back.  Start
 * it from WBStartup (Prefs/WBStartup).  Battery 1 only.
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
#include <libraries/commodities.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/expansion.h>
#include <proto/commodities.h>
#include <proto/layers.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pmuio.h"

static const char __attribute__((used)) verstag[] = "$VER: Battery 1.6 (19.12.2026)";

#define POLL_SECS   10
#define WIDEST      "100% 00:00"
#define ICON_W(rp)  (3 * (rp)->TxHeight / 2 + 6)   /* battery picture and gap */
#define LEVEL_AC    (-2)    /* *level: no battery, so on mains power */

struct Library *IntuitionBase, *GfxBase, *CxBase, *LayersBase;
struct IntuitionIFace *IIntuition;
struct GraphicsIFace *IGraphics;
struct CommoditiesIFace *ICommodities;
struct LayersIFace *ILayers;

/* 1 if the PMU answered; text gets the line to show, *level the charge
   in percent (LEVEL_AC without a battery: a plug and no text), *low is set when the battery is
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
        /* running without a battery means mains power, whatever the
           adapter bit says: a Mac mini's PMU answers 00 00 */
        *level = LEVEL_AC;
        text[0] = 0;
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
            snprintf(text, size, "%ld%% %ld:%02ld",
                     (long)pct, (long)(min / 60), (long)(min % 60));
        else
            snprintf(text, size, "%ld%%", (long)pct);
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
/*
 * The display is drawn straight into the screen's title bar, not into a
 * window of its own, so the bar keeps its own look around and behind it
 * and the screen stays free to close.
 *
 * Intuition redraws the bar whenever it likes (a new screen title, a
 * menu).  So four times a second the pixels of our spot are read back
 * and compared with what was left there after the last drawing.  If
 * they differ, the bar was redrawn: what is there now is the fresh
 * background, and the display is drawn over it again.
 */
static uint32 *bg, *drawn;          /* the spot without and with the display */
static int spot_w, spot_h, spot_x;  /* the spot's size and place; 0 = nothing drawn */
static struct Screen *spot_scr;     /* the screen it is on (compared only) */

static void forget(void)
{
    free(bg);
    free(drawn);
    bg = drawn = NULL;
    spot_w = 0;
    spot_scr = NULL;
}

static void color(struct RastPort *rp, uint32 rgb)
{
    IGraphics->SetRPAttrs(rp, RPTAG_APenColor, 0xff000000 | rgb, TAG_DONE);
}

/* a mains plug standing upright, drawn in outline and centred in the
   battery picture's place: two pins on top, the body, the cord below;
   ph is its height */
static void plug(struct RastPort *rp, int x, int w, int y, int ph)
{
    int pw = (ph * 2 / 3) | 1, x0 = x + (w - pw) / 2, x1 = x0 + pw - 1,
        cx = x0 + pw / 2, top = y + ph * 3 / 10, bot = y + ph * 3 / 4;

    IGraphics->Move(rp, x0 + pw / 4, y);                   /* the pins */
    IGraphics->Draw(rp, x0 + pw / 4, top - 1);
    IGraphics->Move(rp, x1 - pw / 4, y);
    IGraphics->Draw(rp, x1 - pw / 4, top - 1);
    IGraphics->Move(rp, x0, top);                          /* the body */
    IGraphics->Draw(rp, x1, top);
    IGraphics->Draw(rp, x1, bot - 1);
    IGraphics->Move(rp, x1 - 1, bot);
    IGraphics->Draw(rp, x0 + 1, bot);
    IGraphics->Move(rp, x0, bot - 1);
    IGraphics->Draw(rp, x0, top);
    IGraphics->Move(rp, cx, bot + 1);                      /* the cord */
    IGraphics->Draw(rp, cx, y + ph - 1);
}

/* a battery outline with a terminal on the right, filled from the left
   up to the charge level, then the text; x1 is the right end */
static void paint(struct RastPort *rp, struct DrawInfo *dri, int x1, int h,
                  const char *text, int level, int charging, int low)
{
    int len = strlen(text), tw, x, y, bh, bw, fill;

    IGraphics->SetFont(rp, dri->dri_Font);
    IGraphics->SetDrMd(rp, JAM1);
    IGraphics->SetAPen(rp, dri->dri_Pens[BARDETAILPEN]);
    tw = IGraphics->TextLength(rp, text, len);
    x = x1 - tw - 4;
    IGraphics->Move(rp, x, (h - rp->TxHeight) / 2 + rp->TxBaseline);
    if (len)
        IGraphics->Text(rp, text, len);
    if (level < 0 && level != LEVEL_AC)
        return;

    bh = rp->TxHeight - 4;
    if (bh < 6)
        bh = 6;
    bw = ICON_W(rp) - 6;
    x -= ICON_W(rp);
    y = (h - bh) / 2;
    if (level == LEVEL_AC) {
        int ph = rp->TxHeight - 1;          /* taller than the battery: upright */
        plug(rp, x, bw + 2, (h - ph) / 2, ph);
        return;
    }
    IGraphics->Move(rp, x, y);
    IGraphics->Draw(rp, x + bw - 1, y);
    IGraphics->Draw(rp, x + bw - 1, y + bh - 1);
    IGraphics->Draw(rp, x, y + bh - 1);
    IGraphics->Draw(rp, x, y);
    IGraphics->RectFill(rp, x + bw, y + bh / 4, x + bw + 1, y + bh - 1 - bh / 4);
    fill = (bw - 4) * level / 100;
    if (fill > 0) {
        color(rp, low ? 0xe02020 : 0x20c030);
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

/* Look at the spot and draw if needed.  show = 0 takes the display out
   of the bar.  changed = the text or picture is new. */
static void refresh(int show, int changed, const char *text, int level, int charging, int low)
{
    struct Screen *scr = IIntuition->LockPubScreen("Workbench");
    struct DrawInfo *dri;
    struct RastPort *rp;
    struct Gadget *g;
    uint32 *now;
    int w, h, x, right, intact;

    if (!scr) {
        forget();
        return;
    }
    if (!scr->BarLayer || !(dri = IIntuition->GetScreenDrawInfo(scr))) {
        IIntuition->UnlockPubScreen(NULL, scr);
        return;
    }
    rp = scr->BarLayer->rp;
    h = scr->BarHeight;
    w = IGraphics->TextLength(&scr->RastPort, WIDEST, strlen(WIDEST)) + 8 +
        ICON_W(&scr->RastPort);
    /* right up against the screen's depth gadget */
    right = scr->Width - h;
    for (g = scr->FirstGadget; g; g = g->NextGadget)
        if ((g->GadgetType & GTYP_SYSTYPEMASK) == GTYP_SDEPTH)
            right = (g->Flags & GFLG_RELRIGHT) ? scr->Width - 1 + g->LeftEdge : g->LeftEdge;
    x = right - w;
    if (scr != spot_scr || w != spot_w || h != spot_h || x != spot_x)
        forget();                           /* another screen or bar */

    ILayers->LockLayer(0, scr->BarLayer);
    if (x >= 0 && h > 0 && (now = malloc(w * h * 4))) {
        IGraphics->ReadPixelArray(rp, x, 0, (uint8 *)now, 0, 0, w * 4, PIXF_A8R8G8B8, w, h);
        intact = drawn && memcmp(now, drawn, w * h * 4) == 0;
        if (!show) {
            if (intact)                     /* ours is still there: take it out */
                IGraphics->WritePixelArray((uint8 *)bg, 0, 0, w * 4, PIXF_A8R8G8B8,
                                           rp, x, 0, w, h);
            free(now);
            forget();
        } else if (intact && !changed)
            free(now);
        else {
            if (intact) {                   /* new text on the old background */
                free(now);
                IGraphics->WritePixelArray((uint8 *)bg, 0, 0, w * 4, PIXF_A8R8G8B8,
                                           rp, x, 0, w, h);
            } else {                        /* the bar was redrawn: a new background */
                free(bg);
                bg = now;
            }
            if (!drawn)
                drawn = malloc(w * h * 4);
            if (drawn) {
                uint32 pen = IGraphics->GetAPen(rp), mode = IGraphics->GetDrMd(rp);
                struct TextFont *font = rp->Font;
                paint(rp, dri, w + x, h, text, level, charging, low);
                IGraphics->SetAPen(rp, pen);
                IGraphics->SetDrMd(rp, mode);
                if (font)
                    IGraphics->SetFont(rp, font);
                IGraphics->ReadPixelArray(rp, x, 0, (uint8 *)drawn, 0, 0, w * 4,
                                          PIXF_A8R8G8B8, w, h);
                spot_scr = scr;
                spot_w = w;
                spot_h = h;
                spot_x = x;
            }
        }
    }
    ILayers->UnlockLayer(scr->BarLayer);
    IIntuition->FreeScreenDrawInfo(scr, dri);
    IIntuition->UnlockPubScreen(NULL, scr);
}

int main(void)
{
    struct MsgPort *cxport = NULL, *tport = NULL;
    struct TimeRequest *tr = NULL;
    struct NewBroker nb;
    CxObj *broker = NULL;
    char text[48], shown[48] = "";
    int rc = RETURN_FAIL, low = 0, was_low = 0, level = -1, charging = 0;
    int shown_level = -3, shown_charging = -1, shown_low = -1, changed;
    int tries, ticks = 0, running = 1, visible = 1, timer_open = 0;
    int32 cxerr = 0;
    uint32 sigs, cxsig, tsig;

    IntuitionBase = IExec->OpenLibrary("intuition.library", 50);
    GfxBase = IExec->OpenLibrary("graphics.library", 54);
    CxBase = IExec->OpenLibrary("commodities.library", 50);
    LayersBase = IExec->OpenLibrary("layers.library", 50);
    IIntuition = IntuitionBase ? (struct IntuitionIFace *)
        IExec->GetInterface(IntuitionBase, "main", 1, NULL) : NULL;
    IGraphics = GfxBase ? (struct GraphicsIFace *)
        IExec->GetInterface(GfxBase, "main", 1, NULL) : NULL;
    ICommodities = CxBase ? (struct CommoditiesIFace *)
        IExec->GetInterface(CxBase, "main", 1, NULL) : NULL;
    ILayers = LayersBase ? (struct LayersIFace *)
        IExec->GetInterface(LayersBase, "main", 1, NULL) : NULL;
    if (!IIntuition || !IGraphics || !ICommodities || !ILayers)
        goto out;

    /* one copy only: a second start tells the first (CXCMD_UNIQUE, which
       brings its display back) and ends here */
    cxport = IExec->AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    tport = IExec->AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    if (!cxport || !tport)
        goto out;
    memset(&nb, 0, sizeof(nb));
    nb.nb_Version = NB_VERSION;
    nb.nb_Name = "Battery";
    nb.nb_Title = "Battery 1.6";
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

    /* started before Workbench is loaded: wait for it, up to two minutes */
    for (tries = 0; tries < 120 && !IExec->FindPort("WORKBENCH"); tries++) {
        IDOS->Delay(50);
        if (IExec->SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            goto out;
    }
    ICommodities->ActivateCxObj(broker, TRUE);
    cxsig = 1UL << cxport->mp_SigBit;
    tsig = 1UL << tport->mp_SigBit;

    while (running) {
        /* the PMU every POLL_SECS seconds, the bar four times a second */
        if (ticks == 0 && battery_text(text, sizeof(text), &low, &level, &charging)) {
            if (low && !was_low)
                IIntuition->DisplayBeep(NULL);
            was_low = low;
        }
        if (++ticks >= POLL_SECS * 4)
            ticks = 0;
        if (visible) {
            changed = strcmp(text, shown) != 0 || level != shown_level ||
                      charging != shown_charging || low != shown_low;
            refresh(1, changed, text, level, charging, low);
            strcpy(shown, text);
            shown_level = level;
            shown_charging = charging;
            shown_low = low;
        }

        tr->Request.io_Command = TR_ADDREQUEST;
        tr->Time.Seconds = 0;
        tr->Time.Microseconds = 250000;
        IExec->SendIO((struct IORequest *)tr);
        sigs = IExec->Wait(cxsig | tsig | SIGBREAKF_CTRL_C);
        if (sigs & SIGBREAKF_CTRL_C)
            running = 0;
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
            if (!visible)
                refresh(0, 0, text, level, charging, low);
        }
        /* take the timer request back before it is used again */
        if (!IExec->CheckIO((struct IORequest *)tr))
            IExec->AbortIO((struct IORequest *)tr);
        IExec->WaitIO((struct IORequest *)tr);
        IExec->SetSignal(0, tsig);
    }
    rc = RETURN_OK;
out:
    if (IIntuition && IGraphics && ILayers)
        refresh(0, 0, "", -1, 0, 0);        /* take the display out of the bar */
    forget();
    if (timer_open)
        IExec->CloseDevice((struct IORequest *)tr);
    if (tr)
        IExec->FreeSysObject(ASOT_IOREQUEST, tr);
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
    if (ILayers)
        IExec->DropInterface((struct Interface *)ILayers);
    if (ICommodities)
        IExec->DropInterface((struct Interface *)ICommodities);
    if (IGraphics)
        IExec->DropInterface((struct Interface *)IGraphics);
    if (IIntuition)
        IExec->DropInterface((struct Interface *)IIntuition);
    if (LayersBase)
        IExec->CloseLibrary(LayersBase);
    if (CxBase)
        IExec->CloseLibrary(CxBase);
    if (GfxBase)
        IExec->CloseLibrary(GfxBase);
    if (IntuitionBase)
        IExec->CloseLibrary(IntuitionBase);
    return rc;
}
