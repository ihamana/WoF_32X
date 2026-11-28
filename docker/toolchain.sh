#!/bin/bash
# Cross toolchains used by the build: binutils 2.42 + gcc 13.5.0 (C only, with libgcc) for sh-elf (SH-2) and
# m68k-elf (68000), configured like the toolchain the releases were built with.
set -e
J=$(nproc)
mkdir -p /tmp/tc && cd /tmp/tc
M=${GNU_MIRROR:-https://ftpmirror.gnu.org}
wget -q $M/binutils/binutils-2.42.tar.xz && wget -q $M/gcc/gcc-13.5.0/gcc-13.5.0.tar.xz
tar xf binutils-2.42.tar.xz && tar xf gcc-13.5.0.tar.xz
BCOM="--disable-nls --disable-werror --disable-gdb --disable-gdbserver --disable-sim --disable-gprofng --disable-readline --disable-libdecnumber --without-zstd MAKEINFO=true"
GCOM="--enable-languages=c --without-headers --with-newlib --disable-nls --disable-shared --disable-threads --disable-libssp --disable-libquadmath --disable-libgomp --disable-libatomic --disable-multilib --disable-lto --disable-bootstrap MAKEINFO=true"
export PATH=/opt/tc/bin:$PATH
for t in sh-elf:m2 m68k-elf:68000; do
    T=${t%%:*}; CPU=${t##*:}
    mkdir b-$T && cd b-$T && ../binutils-2.42/configure --target=$T --prefix=/opt/tc $BCOM > /dev/null
    make -j$J MAKEINFO=true > /dev/null && make install MAKEINFO=true > /dev/null && cd ..
    mkdir g-$T && cd g-$T && ../gcc-13.5.0/configure --target=$T --prefix=/opt/tc --with-cpu=$CPU $GCOM > /dev/null
    make -j$J all-gcc MAKEINFO=true > /dev/null && make install-gcc MAKEINFO=true > /dev/null
    make -j$J all-target-libgcc MAKEINFO=true > /dev/null && make install-target-libgcc MAKEINFO=true > /dev/null && cd ..
done
cd / && rm -rf /tmp/tc
sh-elf-gcc --version | head -1; m68k-elf-gcc --version | head -1
