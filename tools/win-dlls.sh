#!/bin/sh
# win-dlls.sh <exe>...: fail if a Windows build imports a DLL stock Windows lacks.
# 12-10: release hako.exe and hake.exe imported MinGW's libwinpthread-1.dll and
# never started on a clean Windows (0xC0000135), while CI passed: the runner's
# PATH has Git for Windows' copy of that DLL. Run it on each release .exe.
# Needs objdump (binutils, or llvm's on macOS).
set -e
ok='^(kernel32|msvcrt|ucrtbase|ws2_32|advapi32|user32|shell32|ole32|bcrypt|crypt32|secur32|ntdll|api-ms-win-[a-z0-9-]+)\.dll$'
st=0
for exe in "$@"; do
	dlls=$(objdump -p "$exe" | sed -n 's/.*DLL Name: *//p' | tr 'A-Z' 'a-z')
	[ -n "$dlls" ] || { echo "win-dlls: $exe: no import table read (objdump?)"; st=1; continue; }
	bad=$(printf '%s\n' "$dlls" | grep -Ev "$ok" || true)
	if [ -n "$bad" ]; then
		echo "win-dlls: $exe imports what stock Windows lacks: $(echo $bad)"; st=1
	else
		echo "win-dlls: $exe ok ($(echo $dlls))"
	fi
done
exit $st
