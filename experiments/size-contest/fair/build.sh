#!/bin/sh
# In the container. One set of flags for everything; static, stripped.
F="-Os -ffunction-sections -fdata-sections -fmerge-all-constants -flto -static -Wl,--gc-sections -Wl,--build-id=none -s"
mkdir -p /w && cd /w
zah() {
  Z="-std=c++20 -fno-exceptions -fno-rtti"
  cp -r /b/src /w/z; cd /w/z
  G="grammar.cpp picture.cpp display_headless.cpp status.cpp headless_runner.cpp"
  g++ $Z $F -I/b/stub zahradnice.cpp sample.cpp display_curses.cpp $G -o /b/out/zahradnice -lz -lncursesw 2>&1 | grep -v 'serial\|note:' 
  g++ $Z $F headless_main.cpp $G -o /b/out/zahradnice-headless -lz 2>&1 | grep -v 'serial\|note:'
}
lua() {
  tar xzf /b/lua-5.4.8.tar.gz -C /w; cd /w/lua-5.4.8/src
  gcc -std=gnu99 -DLUA_USE_POSIX $F $(ls *.c | grep -v '^luac.c$') -o /b/out/lua -lm 2>&1 | grep -v 'serial\|note:'
}
bb() {
  tar xjf /b/busybox-1.36.1.tar.bz2 -C /w; cd /w/busybox-1.36.1
  make allnoconfig >/dev/null 2>&1
  for o in STATIC ASH SH_IS_ASH STTY LFS; do sed -i "s/^# CONFIG_$o is not set/CONFIG_$o=y/" .config; done
  sed -i 's/^CONFIG_SH_IS_NONE=y/# CONFIG_SH_IS_NONE is not set/' .config
  yes '' | make oldconfig >/dev/null 2>&1; make -j4 >/w/bb.log 2>&1 || tail -5 /w/bb.log
  strip busybox; cp busybox /b/out/sh-stty; ./busybox | tail -2
}
[ $# = 0 ] && set -- zah lua bb; for x; do $x & done; wait
cp /etc/terminfo/x/xterm-256color /b/out/terminfo 2>/dev/null || find / -name 'xterm-256color' 2>/dev/null
for f in /b/out/*; do echo "$(basename $f) $(wc -c <$f) gz $(gzip -9nc $f | wc -c)"; done
