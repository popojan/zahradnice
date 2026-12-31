#!/bin/sh
# Static builds and the smallest root file systems the contest programs run in. Needs podman.
#   fair/make.sh [WORKDIR]    then:  RUN_lua=WORKDIR/run-lua python3 judge/test.py lua/snake snake
set -e
here=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$here/../../.." && pwd); w=${1:-/var/tmp/zahradnice-fair}
mkdir -p "$w/out" "$w/src"; w=$(cd "$w" && pwd)
cp -r "$here/stub" "$here/build.sh" "$w/"; cp "$repo"/src/*.cpp "$repo"/src/*.h "$w/src/"
cd "$w"
[ -f lua-5.4.8.tar.gz ] || curl -sSfO https://www.lua.org/ftp/lua-5.4.8.tar.gz
[ -f busybox-1.36.1.tar.bz2 ] || curl -sSfO https://busybox.net/downloads/busybox-1.36.1.tar.bz2
sha256sum -c --quiet <<S
4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae  lua-5.4.8.tar.gz
b8cc24c9574d809e7279c3be349795c5d5ceb6fdf19ca709f80cde50e47de314  busybox-1.36.1.tar.bz2
S
podman build -q -t zahradnice-fair -f "$here/Containerfile" "$here" >/dev/null
podman run --rm --network none --security-opt label=disable -v "$w:/b" zahradnice-fair sh /b/build.sh
root() {  # name, command, then file:place pairs
    n=$1 c=$2; shift 2; r="$w/root-$n"; rm -rf "$r"
    for x; do mkdir -p "$r/$(dirname "${x#*:}")"; ln -f "out/${x%%:*}" "$r/${x#*:}"; done
    tar -C "$r" --sort=name --owner=0 --group=0 --mtime=@0 -cf "$w/$n.tar" .
    podman import -q "$w/$n.tar" "fair-$n" >/dev/null
    printf '#!/bin/sh\nexec podman run --rm -it --network none --read-only --security-opt label=disable -e TERM=xterm-256color -v "$PWD:/g:ro" -w /g fair-%s %s "$@"\n' "$n" "$c" > "run-$n"
    chmod +x "run-$n"
    echo "$n: root file system, tar and gzip -9: $(gzip -9nc "$w/$n.tar" | wc -c)"
}
root zahradnice /bin/zahradnice zahradnice:bin/zahradnice terminfo:etc/terminfo/x/xterm-256color
root lua /bin/lua lua:bin/lua sh-stty:bin/sh sh-stty:bin/stty
