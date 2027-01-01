# EDITEK native system seed v1

This milestone packages the three native application packages produced by the
normal CI build: EDITEK Hello, EDITEK Window Demo, and EDITEK Notepad.

The builder validates each EDP header, architecture, package bounds, application
ID, and package checksum. It records file sizes and SHA-256 digests in
`EDITEK-SYSTEM-SEED.json` and creates a deterministic tar.gz archive.

Run after the SDK application build targets:

```sh
python3 scripts/build-system-seed.py build \
  --hello build/HELLO.EDP \
  --window-demo build/WINDOW_DEMO.EDP \
  --notepad build/NOTEPAD.EDP \
  --output build/system-seed \
  --archive build/editek-system-seed-v1.tar.gz
python3 scripts/build-system-seed.py verify build/system-seed
```

## Scope boundary

This is an application seed payload, **not** a complete root filesystem or
installed OS. It does not yet extract packages on the target, import them into
EDITEKFS, create boot configuration on the destination ESP, or implement an
end-to-end installation transaction. The current EDITEKFS node table is fixed
capacity, so deployment must preflight available nodes and disk space before
writing. The installer must never silently erase or reformat a user's disk.
