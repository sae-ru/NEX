# Immutable transfers

Use a compiler whose `nex describe --field source_syntax --json` advertises
these forms. Run the following in this directory.

```sh
nex check --strict --json
nex test --json
nex test --target web --json
nex run
nex contract --kind boundaries --symbol transfers::fee --directory generated --json
cd generated
nex test --symbol transfers::nex_boundaries_fee --json
```

The program prints `1485`. The generated test calls the original function at
valid input boundaries. Its source contracts check the fee on each call.
Generation requires a new or empty destination and leaves the input files intact.
