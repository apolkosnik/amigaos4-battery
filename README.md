# Battery: PowerBook battery state in the Workbench title bar (AmigaOS 4)

`Battery` shows the battery of a PowerBook G4 at the right end of the
Workbench screen's title bar, next to the depth gadget: a battery
picture filled in green to the charge level, the percentage and a time
estimate.

| Shown | Meaning |
|---|---|
| picture, `53% 0:09` | on battery, 9 minutes left |
| picture with a lightning bolt, `58% 0:22` | charging, 22 minutes to full |
| picture, `100%` | adapter connected, not charging |
| red fill, `8% 0:03` | on battery with 10 % or 5 minutes left; the screen flashes once |
| a plug | no battery in the machine, so on mains power (also a Mac mini, whose PMU reports neither battery nor adapter) |

It asks the PMU every 10 seconds (the smart battery query, command
0x6f) and reads battery 1 only.

**Status:** experimental. Run on one 17" PowerBook G4 (PowerBook5,7)
with AmigaOS 4.1: started from WBStartup at boot, a second start while
it runs, Remove in Exchange, and a change of screen mode. Not tested
yet: Hide and Show in Exchange, the low-battery warning, and PowerBooks
whose PMU answers in the 8-bit reply formats.

## Use

Copy `Battery` and its icon `Battery.info` to
`SYS:Utilities/Commodities`, add it in Prefs/WBStartup and save. It
then starts with Workbench at every boot. To start it right away,
double-click its icon.

It is a commodity, so Exchange lists it:

- "Hide" takes the display out of the bar; "Show" brings it back.
- "Remove" ends it, as do Ctrl-C and `Break`.
- Starting it a second time doesn't open a second one; the running
  copy shows its display again.

The display is drawn into the title bar itself; there is no window. So
the bar keeps its own look behind it, and the Workbench screen can
close at any time, for example for a new screen mode. Intuition redraws
the bar now and then (a new screen title, the menus); the program looks
at its spot four times a second and draws again when that has happened,
so the display can be missing for a moment after such a redraw.

## Requirements

- AmigaOS 4.1 running on a G4 Mac with a PMU99 behind the VIA at
  MacIO + 0x16000. AmigaOS doesn't run on these machines as shipped;
  this was written for a kernel patched to boot them, which is not
  public.
- That kernel maps MacIO where user programs can reach it. The program
  takes the address from the MacIO PCI device, or uses 0x80000000.
- Nothing else may talk to the PMU at the same time. Each request runs
  with interrupts off (a few hundred microseconds; at most about 50 ms
  per byte if the PMU doesn't answer).

## Building

```
make CC=/path/to/ppc-amigaos-gcc
```

The result is `Battery`.

`Battery.info` in this repository was made by `mkicon` (`make mkicon`),
which computes the picture and writes the icon with icon.library on the
Amiga: `mkicon SYS:Utilities/Commodities/Battery`.

## See also

[amigaos4-pmu](https://github.com/apolkosnik/amigaos4-pmu) is a Shell
command for the same PMU (restart, power off, battery state as text).
`pmuio.h` is the same file in both repositories.

## Licence

GPL-2.0-or-later, see [LICENSE](LICENSE). The PMU protocol code follows
Linux's `via-pmu.c`.
