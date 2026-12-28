# zstd decompressor

`zstddeclib.c`, `zstd.h` and `zstd_errors.h` are the decompressor of [zstd](https://github.com/facebook/zstd) 1.6.0, which can be used under the BSD license in `LICENSE`. Help > About Libraries Used shows it. The first one is all of it in one file, made in the source of zstd with

```
cd build/single_file_libs
./create_single_file_decoder.sh
```

The builds of Qt for Windows and Android have no zstd, so it is included here for all platforms. `zstd_decoder.c` compiles it without exporting its functions, so that they do not replace those of the zstd that Qt uses on Linux. VESC Tool uses it through `ZstdIf`.
