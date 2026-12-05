# Job: disassemble code taken from the Mozart's ROM (3 Dec 2026), the drivers that know its pins.
# kbuild\rom\list has a line a piece: <file> <load address in hex> <arm|thumb>. Read only; nothing runs.
work || die "the work disk is not ready: run the setup job first"
wget -q -O /w/root/tmp/rom-list "http://$H/rom/list" || die "no list"
while read -r f at mode; do
  [ -n "$f" ] || continue
  wget -q -O "/w/root/tmp/$f" "http://$H/rom/$f" || die "no $f"
  opt=""; [ "$mode" = thumb ] && opt="-M force-thumb"
  chroot /w/root arm-none-eabi-objdump -D -b binary -m arm $opt --adjust-vma="0x$at" "/tmp/$f" > "/w/root/tmp/$f.dis" 2>&1 || die "objdump $f"
  put "/w/root/tmp/$f.dis" "$f.dis"
  say "$f: $(wc -l < "/w/root/tmp/$f.dis") lines"
done < /w/root/tmp/rom-list
