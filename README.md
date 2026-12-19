# BB10 BAR Installer

On-device `.bar` package installer for BlackBerry 10, built for the BlackBerry Z30 (BB10 10.3.3.3216 / QNX 8.0, armle-v7).

It consists of two pieces:

- **BarInstaller** — a Cascades/QML application that lists `.bar` files and installs the one you tap.
- **bard** — a small root HTTP daemon (`127.0.0.1:8765`) that does the actual installation through the BB10 installer PPS.

No signing key is needed on a device configured to allow unsigned BARs (AutoRoot v4 does this via `/var/etc/system/config/sud.cfg`, `[installer] module = unsigned`).

## How it works

```
BarInstaller QML UI
        |  GET http://127.0.0.1:8765/list
        |  GET http://127.0.0.1:8765/install?path=<bar path>
        v
bard (root, 127.0.0.1:8765)
        |  1. copies the .bar to /var/rootdata/bard_<pid>_<seq>.bar (mode 666)
        |  2. writes /pps/system/installer/upd/current/job.bard_<pid>_<seq>.bar
        |     action::install
        |     package_location::<tmp bar>
        |     extras::
        |     chown 0:88, chmod 660
        |  3. polls the job file for result::
        v
BB10 installer service
```

`bard` scans for `.bar` files in:

- `/accounts/1000/shared/downloads`
- `/accounts/1000/shared/misc`
- `/accounts/1000/shared/documents`
- `/accounts/1000/removable/sdcard`
- `/var/rootdata`

The copy to `/var/rootdata` exists because the installer service cannot read `/accounts/1000/shared/downloads` directly but can read world-readable files under `/var/rootdata`.

`bard` endpoints:

| Endpoint | Result |
|---|---|
| `GET /ping` | `OK` |
| `GET /list` | lines of `path<TAB>name<TAB>size` |
| `GET /install?path=<urlencoded path>` | `OK installed <name>` or `FAIL <reason>` |

## Build

Tested with the BerryCore GCC 9.3.0 QNX 8.0 toolchain and `blackberry-nativepackager` (Java 17).

```sh
BB10_TOOLCHAIN=/path/to/gcc-9.3.0-berrycore ./build.sh
```

Outputs:

- `build/BarInstaller.bar`
- `build/bard`

The script applies `/proc/boot/pathtrust`-compatible ELF flags (`e_flags |= EF_ARM_HASENTRY`) to both binaries, because GCC 9 QNX outputs otherwise fail to exec with `EPERM` on BB10.

### Runtime quirks handled by this project

- The app links against the system Dinkum `libcpp.so.4` (`-nostdinc++ -I$QNX_TARGET/include/cpp -I$QNX_TARGET/include/cpp/c`). Only `libgcc_s.so.1` is bundled in `native/lib`; bundling GCC's `libstdc++.so.6` alongside system Qt causes a crash in `std::locale`.
- The descriptor sets `LD_LIBRARY_PATH=app/native/lib:/usr/lib/qt4/lib` and `LD_BIND_NOW=1`; system `libQtDeclarative.so.4` lives in `/usr/lib/qt4/lib`.
- QML uses `ArrayDataModel` (not `ListModel`) and checks `xhr.readyState === 4` for `XMLHttpRequest`.
- `bard` logs requests to `/var/rootdata/bard.log`; the UI logs diagnostics to `/var/rootdata/app_debug.log`.

## Deploy on device

Requires root (e.g. AutoRoot v4) and unsigned installer enabled.

```sh
# On the phone, as root:
cp bard /var/rootdata/bard
chmod 755 /var/rootdata/bard
/proc/boot/pathtrust "!/var/rootdata/bard"
/var/rootdata/bard 8765 > /var/rootdata/bard.out 2>&1 < /dev/null &
```

Install the BAR using the installer PPS job (or an already-installed installer app):

```sh
cp BarInstaller.bar /var/rootdata/BarInstaller.bar
chmod 666 /var/rootdata/BarInstaller.bar
JOB=/pps/system/installer/upd/current/job.BarInstaller.bar
print "" > $JOB
print "action::install\npackage_location::/var/rootdata/BarInstaller.bar\nextras::" >> $JOB
chown 0:88 $JOB
chmod 660 $JOB
```

The package name is `com.example.BarInstaller`; the installed directory is `/apps/com.example.BarInstaller.testRel_arInstaller19d9126_/` with the descriptor's `Package-Id` suffix. Launch it through the navigator PPS (`msg::launchApp`) or the home screen icon.

## Repository layout

```
app/          Cascades/QML app sources, descriptor, icons, libgcc_s.so.1
bard/         bard.c root backend
prebuilt/     BarInstaller.bar and bard built for BB10 armle-v7
build.sh      cross-compile + package script
```

## License

MIT
