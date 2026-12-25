# cdi4dc (img4dc by SiZiOUS), built for Windows

Turns the disc's ISO into the CDI that Dreamcast emulators, GDEMU and CD-R
burners take. GPL 3 (`license.txt`): this source ships beside the program.

Copied from the project's Linux build (`/home/user/img4dc`, the copy
`dreamcast/port/build_live.sh` runs), unchanged. `cdi4dc.exe` was built on
3 Dec 2026 with the clang/mingw toolchain on the owner's PC:

    gcc -O2 -w -static -o cdi4dc.exe -Icdi4dc/inc -Iedc/inc -Icommon/inc \
        cdi4dc/src/*.c common/src/*.c edc/src/*.c

Checked: from the same ISO it writes the same CDI as the Linux copy, except
the output path it records in the CDI's header.
