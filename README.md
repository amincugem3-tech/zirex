# Windows library sources • Zirex 0.1.0 Alpha 1

These 36 archives correspond to the runtime library providers for the Windows x64 build. MSYS2 packages include the build recipes and patches. Each source retains its own terms. See the [build scripts](https://github.com/amincugem3-tech/zirex/tree/main/packaging/windows) for the application, libtiff and FFmpeg. The separate [CAD reference snapshots](https://github.com/amincugem3-tech/zirex/tree/upstream-snapshots) are optional.

Large archives use consecutive .part000, .part001 files to stay below GitHub file limits. Download this complete tag and run the following in its extracted folder with Bash and coreutils.

```sh
for first in *.part000; do
  target=${first%.part000}
  cat "$target".part??? > "$target"
done
sha256sum -c SHA256SUMS.txt
```

The digests here apply to the reconstructed archives. The same source files can be downloaded directly with prepare.py --sources-only in the application checkout.
