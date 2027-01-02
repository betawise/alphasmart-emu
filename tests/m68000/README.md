# MC68000 instruction audits

The [manual decoder](manual.py) enumerates original 68000 forms from
Motorola's [Programmer's Reference Manual](https://www.nxp.com/docs/en/reference-manual/MC68000PM.pdf).
To check Moira's first-word execution, set `library` to the BetaWise Moira
build containing `Moira/` and `libmoira.a` and run from the workspace root:

```sh
bash alphasmart-emu/tests/m68000/run-cores.sh "$library"
python3 -B -m unittest discover -s alphasmart-emu/tests/m68000
```

The [execution audit](singlestep/README.md) runs the pinned SingleStepTests
v1 cases on Moira. The [independent semantic reference](semantic/README.md)
predicts register and memory effects directly from the manual. These tools
separate documented state, undefined flags and compatibility observations.

## Historical comparisons

For the original first-word audit and retired test scripts, use the
[archived checkout](../../HISTORICAL-BACKENDS.md). See [four-core results](cores.md)
for the original comparison measurements.
