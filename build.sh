#!/bin/sh
# Build BarInstaller.bar and the root bard backend for BlackBerry 10 (QNX 8.0).
set -eu
TOOLCHAIN=${BB10_TOOLCHAIN:-$HOME/bb10fw/gcc-9.3.0-berrycore}
JAVA_HOME=${JAVA_HOME:-/usr/lib/jvm/java-17-openjdk}
CC=${CC:-arm-blackberry-qnx8eabi-gcc}
SYS=$TOOLCHAIN/arm-blackberry-qnx8eabi
GCCLIB=$TOOLCHAIN/x86_64-linux/arm-blackberry-qnx8eabi/lib64/gcc/arm-blackberry-qnx8eabi/9.3.0
INC=$TOOLCHAIN/include

PATH=$TOOLCHAIN/bin:$JAVA_HOME/bin:$PATH
export PATH
export JAVA_HOME
export JAVA_TOOL_OPTIONS=${JAVA_TOOL_OPTIONS:-"--add-exports=java.xml/com.sun.org.apache.xerces.internal.parsers=ALL-UNNAMED --add-opens=java.xml/com.sun.org.apache.xerces.internal.parsers=ALL-UNNAMED --add-opens=java.xml/com.sun.org.apache.xerces.internal.util=ALL-UNNAMED --add-opens=java.xml/com.sun.org.apache.xerces.internal.jaxp=ALL-UNNAMED --add-opens=java.base/java.lang=ALL-UNNAMED --add-opens=java.base/java.io=ALL-UNNAMED --add-opens=java.base/java.util=ALL-UNNAMED"}

rm -rf build
mkdir -p build
cp -R app build/app

# Cascades/QML app linked against the system Dinkum libcpp (do not bundle libstdc++).
"$CC" -x c++ -O2 -std=c++11 -nostdinc++ \
    -I"$TOOLCHAIN/include/cpp" -I"$TOOLCHAIN/include/cpp/c" \
    -I"$INC" -I"$INC/qt4" -I"$INC/qt4/QtCore" -I"$INC/qt4/QtGui" -I"$INC/qt4/QtDeclarative" \
    -I"$INC/bb" -I"$INC/bb/cascades" \
    build/app/main.cpp -x none -o build/app/barinstaller \
    -L"$SYS/usr/lib" -L"$SYS/usr/lib/qt4/lib" -L"$SYS/lib" -L"$GCCLIB" \
    -Wl,-rpath-link,"$SYS/usr/lib" -Wl,-rpath-link,"$SYS/usr/lib/qt4/lib" \
    -Wl,-rpath-link,"$SYS/lib" -Wl,-rpath-link,"$GCCLIB" \
    -lbbcascades -lbb -lQtDeclarative -lQtGui -lQtCore -lQtNetwork -lQtScript \
    -lEGL -lGLESv2 -lscreen -lwebview "$SYS/lib/libcpp.so.4" -lm -lsocket -lc -lgcc_s

# Root HTTP backend for listing and installing BARs via PPS.
"$CC" -O2 -Wall -Wextra -I"$INC" bard/bard.c -o build/bard \
    -L"$SYS/usr/lib" -L"$SYS/lib" \
    -Wl,-rpath-link,"$SYS/usr/lib" -Wl,-rpath-link,"$SYS/lib" \
    -lsocket -lc

# QNX loader rejects PIEs without EF_ARM_HASENTRY (0x2) when GCC 9 emits them.
python3 - build/app/barinstaller build/bard <<'PY'
import struct, sys
for p in sys.argv[1:]:
    d = bytearray(open(p, 'rb').read())
    fl = struct.unpack_from('<I', d, 36)[0]
    struct.pack_into('<I', d, 36, fl | 2)
    open(p, 'wb').write(d)
PY

( cd build/app && blackberry-nativepackager -package ../BarInstaller.bar bar-descriptor.xml )
echo "built build/BarInstaller.bar and build/bard"
