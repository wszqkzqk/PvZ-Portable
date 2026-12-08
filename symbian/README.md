# Building for Symbian

The Symbian target uses the game's SDL3 code paths on the SDL3 backend from symbian-platform, which provides Window Server, EGL/GLES 2.0, DevSound, touch, the on-screen keyboard and the file system paths. It requires Nokia Belle FP2 on ARMv6 and has been tested on a Nokia 808 PureView and in EKA2L1 with its firmware. The low-memory mode is enabled by default for this target. The game is compiled as ARM code with VFPv2 instructions, which ARM11 phones support; configure with `-DSYMBIAN_TARGET_FPU=none` for software floating point.

Install a [symbian-platform SDK](https://github.com/yeatse/symbian-platform/releases) 0.3.2 or later with the ARMv6 runtime, graphics and audio imports, portable PNG/JPEG/zlib, and the `symbian-native` and `rcomp` host tools. If the converter shipped with your SDK is older than your symbian-platform checkout, build it from the same sources and pass `-DSYMBIAN_NATIVE_CONVERTER=/path/to/symbian-native` when configuring.

The build also needs a symbian-platform source checkout for the SDL3 backend. Pass it as `PVZP_SYMBIAN_PLATFORM_SOURCE_DIR`. The build downloads pinned SDL3, SDL3_mixer and libopenmpt sources and builds them statically.

Put CMake, Ninja, and Python 3 on your PATH.

From the repository root, set `SYMBIAN_SDK_PREFIX` to your installed SDK and build.

```sh
export SYMBIAN_SDK_PREFIX=/path/to/symbian-sdk

cmake -S . -B build-symbian -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/symbian/sdk.cmake" \
  -DPVZP_SYMBIAN_PLATFORM_SOURCE_DIR=/path/to/symbian-platform
cmake --build build-symbian
```

Build the SIS from the compiled executable.

```sh
python3 symbian/package_sis.py
```

The SIS contains the executable, the icon, and the application registration resources. It is unsigned and is written to `build-symbian/pvz-portable-symbian-belle.sis`. Installation on a physical device depends on its signing policy.

If your SDK and build directories are elsewhere, pass `--sdk-dir` and `--build-dir` to the packager. The packager scales the shared `icon.png` and wraps it with `symbian-native svg-mif` to make the icon. Pass `--native-tool` if the tool is installed outside the SDK and differs from the CMake converter.

## Install game assets

Use `main.pak` and `properties/` from your own legally obtained copy of *Plants vs. Zombies: Game of the Year Edition*, unchanged. Install the SIS and copy them into a `pvz` folder at the root of the **same drive you selected during installation**. For example, if you selected mass memory (`E:`), the files should be laid out as follows.

```text
E:/pvz/
  main.pak
  properties/
```

Use `C:/pvz/` for phone memory or the corresponding drive letter for a memory card. Saves and generated caches live in the application's private directory on the installation drive and are retained when you replace the files in `pvz/` or upgrade the SIS on the same drive.

### Convert the music (recommended)

The game can play the original `sounds/mainmusic.mo3` from `main.pak`, but it decodes the module's Vorbis samples at startup, which takes a noticeable time on the phone. Convert the music to XM on your computer once, with Python 3 and FFmpeg on your PATH:

```sh
python3 symbian/extract_assets.py --game-dir "/path/to/Plants vs. Zombies"
```

The installed PC game folder must contain `main.pak` and `properties/`. For the standalone PopCap GOTY disc layout, you can supply `--iso /path/to/your-game.iso` in place of `--game-dir`, which requires 7-Zip (`7z`). The script writes a new `build-symbian/pvz/` folder (use `--out` to choose another) with `main.pak` and `properties/` unchanged and `sounds/mainmusic.xm` added. Copy its contents to `pvz/` on the installation drive. The game loads the XM in place of the MO3. The XM keeps the 16-bit samples and plays the same as the MO3, about 0.7 dB quieter.
