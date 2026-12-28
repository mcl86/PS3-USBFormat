F="-w -O1 -g -fsanitize=address -Ulinux -U__linux__ -U__linux -DHAVE_CONFIG_H -Intfs -Iinclude"
rm -rf obj; mkdir obj
for f in ntfs/*.c source/fmt.c source/ff.c source/ffunicode.c source/info.c test.c; do X=""; [ $f = ntfs/mkntfs.c ] && X=""; gcc $F $X -c $f -o obj/$(basename $f .c).o || echo FAIL $f; done
gcc -g -fsanitize=address obj/*.o -o test
