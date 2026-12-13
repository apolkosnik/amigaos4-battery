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
with AmigaOS 4.1. Not tested yet: starting it from `S:User-Startup` at
boot, the low-battery warning, and PowerBooks whose PMU answers in the
8-bit reply formats.

## Use

```
Run >NIL: <NIL: C:Battery
```

Put that line in `S:User-Startup` to start it at every boot; it waits
for Workbench to be loaded before it opens. Ctrl-C or `Break` stops it.

It is a small borderless window that stays on top of the title bar,
with a copy of the bar as its background. Two things follow:

- while the right mouse button is held, it covers the right end of the
  menu strip;
- the Workbench screen can't close while it runs. Stop it before
  changing the screen mode.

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

Copy `Battery` to `C:`.

## See also

[amigaos4-pmu](https://github.com/apolkosnik/amigaos4-pmu) is a Shell
command for the same PMU (restart, power off, battery state as text).
`pmuio.h` is the same file in both repositories.

## Licence

GPL-2.0-or-later, see [LICENSE](LICENSE). The PMU protocol code follows
Linux's `via-pmu.c`.
