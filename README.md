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
| red fill, `LOW 8% 0:03` | on battery with 10 % or 5 minutes left; the screen flashes once |
| `AC, no battery` | no battery in the machine |

It asks the PMU every 10 seconds (the smart battery query, command
0x6f) and reads battery 1 only.

**Status:** experimental. Run on one 17" PowerBook G4 (PowerBook5,7)
with AmigaOS 4.1: started from WBStartup at boot, a second start while
it runs, and Remove in Exchange. Not tested yet: Hide and Show in
Exchange, the low-battery warning, and PowerBooks whose PMU answers in
the 8-bit reply formats.

## Use

Copy `Battery` and its icon `Battery.info` to
`SYS:Utilities/Commodities`, and add it in Prefs/WBStartup. From a Shell or a script:

```
Run >NIL: <NIL: SYS:Utilities/Commodities/Battery
```

Started before Workbench is loaded (from `S:User-Startup`), it waits
for Workbench before it opens.

It is a commodity, so Exchange lists it:

- "Hide" closes its window and lets go of the Workbench screen; "Show"
  brings it back. Hide it before changing the screen mode: while the
  window is open the screen can't close.
- "Remove" ends it, as do Ctrl-C and `Break`.
- Starting it a second time doesn't open a second one; the running
  copy shows its window again.

The display is a small borderless window that stays on top of the title
bar, with a copy of the bar as its background. While the right mouse
button is held, it covers the right end of the menu strip.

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
