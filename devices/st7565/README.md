# External ST7565R validation

These scripts are validation artifacts for the Neo LCD device PR. They are
outside the MAME repository. They test MAME hardware behavior, not Betawise features.
No ROM images are included.

From the MAME repository directory, after building `neodiag`, run:

```sh
python3 /path/to/mame-alphasmart-tests/devices/st7565/st7565test.py --mame ./neodiag --rompath /path/to/roms
```

The ROM directory must contain user-supplied `asneo` ROMs. Validation used the
July 2013 Neo system ROM. The runner creates temporary configuration and NVRAM
directories, runs the debugger-backed parallel-bus suite (67 checks), and then
runs the firmware pixel/raster suite. It fails on a missing success marker,
reported test failure, nonzero MAME exit status, or timeout.

The parallel-bus suite covers real MAME device bus handlers, debugger reads,
state saving, hardware/software reset, RAM bounds, command parameters, and
rendering modes, all 65 physical rows, and the fixed COMS row staying stationary
under 64-row start-line scrolling. The firmware suite covers all 264 x 64 pixels, both controller
boundaries, repeated screen save/restore, drawing/capture, and all seven raster
operations.

An optional [original Control Panel LCD RAM regression](control-panel.md) executes
the user's private vendor diagnostic, checks full controller RAM and bus counts,
and verifies failure detection independently on both controllers. Add
`--control-panel /path/to/ControlPanel.OS3KApp` to the runner above. The linked
notes describe all factory diagnostics and which need human judgment or external
hardware peers.
