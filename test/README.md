# Host tests

Run on a PC, with no console toolchain. `sh test/setup.sh` installs what they need (Debian / Ubuntu).

```
make -C test/model check      # logic: controls model, games, input, scrolling, navigation
make -C test/preview          # screens to test/preview/out (16:9 in out/wide), then behaviour checks
make -C test/preview SAN=1    # the same with sanitizers, into out-san
```

## Checking a UI change

```
make -C test/preview && cp -r test/preview/out /tmp/before    # before editing
# ...edit...
make -C test/preview && python3 test/preview/compare.py /tmp/before test/preview/out test/preview/diff
```

`compare.py` needs Pillow. It lists the screens that changed and writes before | after | changed pixels for each.

The preview draws the views with a software renderer and sample data (`test/shared`). It does not run
`menu.cpp`, so moving between screens is not covered, nor are GX / GX2 rendering differences.
A new screen needs a scene in `preview/preview.cpp`.
