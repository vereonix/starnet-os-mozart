# Put in front of every job by kbuild.mjs. H is kbuild.mjs as the machine sees it.
H=10.0.2.2:8931
for a in $(cat /proc/cmdline); do case $a in kbuild=*) H=${a#kbuild=};; esac; done
say() { echo "## $*"; }
die() { say "FAILED: $*"; exit 1; }
get() { wget -q -O "$2" "http://$H/f/$1" || die "could not fetch $1"; }          # a named download
getk() { wget -q -O "$2" "http://$H/k/$1" || die "could not fetch $1"; }         # a file of handset/kernel
# busybox wget posts a file as text, cut at its first zero byte: so everything goes as base64
put() { base64 "$1" > /tmp/put.b64 && wget -q -O /dev/null --post-file=/tmp/put.b64 "http://$H/up/$2" || die "could not send $2"; rm -f /tmp/put.b64; }
# The work disk: its own Alpine in /w/root, the package cache beside it, sources and builds in /w/root/src.
work() {
  mount /dev/vda /w 2>/dev/null || return 1
  [ -x /w/root/bin/busybox ] || return 1
  mkdir -p /w/apkcache /w/root/var/cache/apk /w/root/src
  for d in proc sys dev dev/pts; do mount --bind /$d /w/root/$d; done
  mount --bind /w/apkcache /w/root/var/cache/apk
  cp /etc/resolv.conf /w/root/etc/resolv.conf
  echo "H=$H" > /w/root/etc/kbuild-host
}
# Runs one of kernel/vm/*-in.sh inside the work disk's Alpine, with lib.sh in front of it.
inside() {
  wget -q -O /w/root/tmp/lib.sh "http://$H/k/vm/lib.sh" || die "no lib.sh"
  wget -q -O /w/root/tmp/job-in.sh "http://$H/k/vm/$1" || die "no $1"
  cat /w/root/tmp/lib.sh /w/root/tmp/job-in.sh > /w/root/tmp/run.sh
  chroot /w/root /bin/sh /tmp/run.sh
}
