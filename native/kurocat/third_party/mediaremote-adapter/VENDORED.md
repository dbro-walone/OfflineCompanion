# Vendored: ungive/mediaremote-adapter

- Upstream: https://github.com/ungive/mediaremote-adapter
- Commit: `9e9dcbe` (2026-11-27)
- License: BSD 3-Clause (`LICENSE`)
- Copied as-is: `LICENSE`, `README.md`, `CMakeLists.txt`, `bin/`, `include/`, `src/`. No local modifications.

Used by the macOS app to read the system Now Playing state (KuroCat's headphones
detection, see `docs/music-detection-design.md`). `build.sh` builds it with cmake and bundles:

- `Contents/Frameworks/MediaRemoteAdapter.framework`
- `Contents/MacOS/MediaRemoteAdapterTestClient`
- `Contents/Resources/mediaremote-adapter.pl`
- `Contents/Resources/mediaremote-adapter-LICENSE.txt` (this `LICENSE`; BSD-3 requires the notice to ship with the binaries)

To update: replace these files with a newer upstream checkout, update the commit above,
and re-test with `perl bin/mediaremote-adapter.pl <framework> <test-client> test`.
