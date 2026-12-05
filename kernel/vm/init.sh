#!/bin/sh
# The build machine's first program (kbuild.mjs packs it as /init beside Alpine's mini system): mounts what Linux
# needs, loads the disk and network drivers, sets QEMU's fixed addresses, fetches the job from kbuild.mjs and
# runs it, then switches the machine off whatever happened.
export PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev
mkdir -p /dev/pts /dev/shm /tmp /w; mount -t devpts devpts /dev/pts; mount -t tmpfs tmpfs /dev/shm
for m in $(cat /mods/list); do insmod /mods/$m || echo "## no driver $m"; done
ip link set lo up; ip link set eth0 up
ip addr add 10.0.2.15/24 dev eth0; ip route add default via 10.0.2.2
echo nameserver 10.0.2.3 > /etc/resolv.conf
for a in $(cat /proc/cmdline); do case $a in kbuild=*) H=${a#kbuild=};; job=*) J=${a#job=};; esac; done
echo "## machine up: $(nproc) cores, $(free -m | awk '/Mem:/{print $2}') MB, job $J"
if wget -q -O /tmp/job.sh "http://$H/job/$J"; then sh /tmp/job.sh; R=$?; else echo "## could not fetch the job"; R=99; fi
echo "## JOB EXIT $R"
sync; umount -a -r 2>/dev/null; poweroff -f
