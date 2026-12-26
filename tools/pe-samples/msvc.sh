#!/bin/sh
set -e
cd "$(dirname "$0")"
OUT="${1:-bin}"
LEVEL="${2:--O1}"
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

library() {
    file=$1
    dll=$2
    shift 2
    { printf 'LIBRARY %s\nEXPORTS\n' "$dll"; for n in "$@"; do printf '  %s\n' "$n"; done; } > "$W/$file.def"
    llvm-dlltool -m i386:x86-64 -d "$W/$file.def" -l "$W/$file.lib"
}

compile() { clang-cl /c "$LEVEL" /EHs /GS- /GR /Zc:threadSafeInit- /Zl -Wno-everything -Xclang -fno-ident "$1.cpp" "/Fo$W/$1.obj"; }

link() {
    name=$1
    shift
    lld-link /nodefaultlib /timestamp:0 /brepro /subsystem:console /entry:entry /alternatename:_setjmpex=__intrinsic_setjmpex "/out:$OUT/$name.exe" "$W/$name.obj" "$@"
}

library kernel32 kernel32.dll GetStdHandle WriteFile ExitProcess RaiseException VirtualProtect AddVectoredExceptionHandler RemoveVectoredExceptionHandler \
    SetUnhandledExceptionFilter RtlCaptureStackBackTrace CreateThread WaitForSingleObject CloseHandle
library vcruntime vcruntime140.dll __CxxFrameHandler3 _CxxThrowException __C_specific_handler __current_exception __uncaught_exceptions _set_se_translator \
    __std_terminate memcpy memset longjmp __intrinsic_setjmpex
library ucrt ucrtbase.dll _initterm strlen strcmp signal _seh_filter_exe set_terminate

compile except
link except "$W/kernel32.lib" "$W/vcruntime.lib" "$W/ucrt.lib"

compile stdcxx
S='?$basic_streambuf@DU?$char_traits@D@std@@@std@@'
O='?$basic_ostream@DU?$char_traits@D@std@@@std@@'
I='?$basic_istream@DU?$char_traits@D@std@@@std@@'
P='?$fpos@U_Mbstatet@@@2@'
library msvcp msvcp140.dll "??0${S}IEAA@XZ" "??1${S}UEAA@XZ" "??5${I}QEAAAEAV01@AEAH@Z" "??5${I}QEAAAEAV01@AEAN@Z" "??6${O}QEAAAEAV01@H@Z" \
    "??6${O}QEAAAEAV01@_K@Z" "??6${O}QEAAAEAV01@N@Z" "??6${O}QEAAAEAV01@_N@Z" '?cin@std@@3V?$basic_istream@DU?$char_traits@D@std@@@1@A DATA' \
    '?clear@?$basic_ios@DU?$char_traits@D@std@@@std@@QEAAXH_N@Z' '?cout@std@@3V?$basic_ostream@DU?$char_traits@D@std@@@1@A DATA' \
    '?__ExceptionPtrCopy@@YAXPEAXPEBX@Z' '?__ExceptionPtrCreate@@YAXPEAX@Z' '?__ExceptionPtrCurrentException@@YAXPEAX@Z' '?__ExceptionPtrDestroy@@YAXPEAX@Z' \
    '?__ExceptionPtrRethrow@@YAXPEBX@Z' '?__ExceptionPtrToBool@@YA_NPEBX@Z' '?exceptions@ios_base@std@@QEAAXH@Z' "?flush@${O}QEAAAEAV12@XZ" \
    "?imbue@${S}MEAAXAEBVlocale@2@@Z" "?_Lock@${S}UEAAXXZ" "?_Unlock@${S}UEAAXXZ" _Mtx_init_in_situ _Mtx_lock _Mtx_unlock "?overflow@${S}MEAAHH@Z" \
    "?pbackfail@${S}MEAAHH@Z" '?rdbuf@?$basic_ios@DU?$char_traits@D@std@@@std@@QEAAPEAV?$basic_streambuf@DU?$char_traits@D@std@@@2@PEAV32@@Z' \
    "?seekoff@${S}MEAA?AV${P}_JHH@Z" "?seekpos@${S}MEAA?AV${P}V32@H@Z" "?setbuf@${S}MEAAPEAV12@PEAD_J@Z" "?showmanyc@${S}MEAA_JXZ" "?sync@${S}MEAAHXZ" \
    '?_Throw_Cpp_error@std@@YAXH@Z' "?uflow@${S}MEAAHXZ" "?underflow@${S}MEAAHXZ" '?_Xbad_alloc@std@@YAXXZ' '?_Xlength_error@std@@YAXPEBD@Z' \
    '?_Xout_of_range@std@@YAXPEBD@Z' "?xsgetn@${S}MEAA_JPEAD_J@Z" "?xsputn@${S}MEAA_JPEBD_J@Z"
link stdcxx "$W/kernel32.lib" "$W/msvcp.lib" "$W/vcruntime.lib" "$W/ucrt.lib"
