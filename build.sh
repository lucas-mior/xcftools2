#!/bin/sh -e

# shellcheck disable=SC2086

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
cd "$project_dir" || exit 1
mkdir -p src man

# common.sh sources legacy C diagnostics on load. Source it from a separate
# directory until the legacy source files have been migrated to cbase style.
common_dir=$(mktemp -d "${TMPDIR:-/tmp}/xcftools2-common.XXXXXXXX")
trap 'rm -rf -- "$common_dir"' EXIT
ln -s "$project_dir/cbase" "$common_dir/cbase"
cd "$common_dir" || exit 1
# shellcheck source=./cbase/common.sh
. ./cbase/common.sh
cd "$project_dir" || exit 1
rm -rf -- "$common_dir"
trap - EXIT

common_build_parse_args "$@"

usage() {
    cat <<'EOF_USAGE'
Usage: ./build.sh [mode]

Modes:
  config         Generate config.h without Autoconf or Make
  generate       Generate C sources and option-parser fragments
  docs           Generate English manual pages
  translations   Generate English and Danish manual pages and Danish catalog
  build          Optimized build
  perf           Record and report Linux performance data
  debug          Debug build, default
  debug-fast     Optimized debug build
  fast_feedback  Fast compilation
  test           Build and run Python and legacy regression tests
  install        Build and install executables, manuals and translations
  uninstall      Remove installed files only when their hashes match
  clean          Remove generated files and build outputs

Configuration environment:
  CC, CPPFLAGS, CFLAGS, LDFLAGS  Compiler and flags
  PRECOMPUTED_SCALETABLE=0|1    Enable precomputed scale tables (default: 0)
  ENABLE_NLS=0|1                Enable gettext support (default: 0)
  GENERATE_TRANSLATIONS=0|1     Generate Danish translations (default: ENABLE_NLS)
  MSGFMT                         gettext catalog compiler (default: msgfmt)
  ICONV_LIBS, GETTEXT_LIBS      Optional libraries for feature probes
  CPP, PERL, PKG_CONFIG         Generation tools and dependency discovery
  LIBS                          Additional link libraries
  PREFIX, LOCALEDIR             Installation prefix and locale destination
  DESTDIR                       Optional installation staging root
  PYTHON                        Python 3 interpreter (default: python3)
  XCFTOOLS_LEGACY_TESTS         auto|require|skip (default: auto)
  XCFTOOLS_TEST_BUILD           0|1: rerun slower build-system tests (default: 0)
EOF_USAGE
}

case "$mode" in
-h|--help|help)
    usage
    exit 0
    ;;
config|generate|docs|translations|build|debug|debug-fast|fast_feedback|perf|test|install|uninstall|clean)
    ;;
*)
    usage >&2
    exit 2
    ;;
esac

if [ "$mode" != perf ] && { [ -n "${target:-}" ] || [ "$#" -gt 1 ]; }; then
    echo "Unexpected argument (mode '$mode' takes no target yet)" >&2
    exit 2
fi

common_build_print_invocation "$(basename "$0")"

if [ "$mode" = perf ]; then
    if [ "$(uname -s)" != Linux ]; then
        error "perf mode requires Linux.\n"
        exit 1
    fi
    if ! common_command_exists perf; then
        error "perf is required for perf mode.\n"
        exit 1
    fi
    case "$target" in
    xcfinfo|xcf2pnm|xcf2png)
        perf_exe="bin/$target"
        ;;
    *)
        error "perf mode requires xcfinfo, xcf2pnm, or xcf2png as target.\n"
        exit 1
        ;;
    esac
fi

PRECOMPUTED_SCALETABLE=${PRECOMPUTED_SCALETABLE:-0}
ENABLE_NLS=${ENABLE_NLS:-0}
GENERATE_TRANSLATIONS=${GENERATE_TRANSLATIONS:-$ENABLE_NLS}
if [ "$mode" = translations ]; then
    GENERATE_TRANSLATIONS=1
fi

case "$PRECOMPUTED_SCALETABLE" in
0|1) ;;
*) echo 'PRECOMPUTED_SCALETABLE must be 0 or 1' >&2; exit 2 ;;
esac
case "$ENABLE_NLS" in
0|1) ;;
*) echo 'ENABLE_NLS must be 0 or 1' >&2; exit 2 ;;
esac
case "$GENERATE_TRANSLATIONS" in
0|1) ;;
*) echo 'GENERATE_TRANSLATIONS must be 0 or 1' >&2; exit 2 ;;
esac

CC=$(common_get_compiler "$mode")
CPPFLAGS="${CPPFLAGS:-} -D_DEFAULT_SOURCE=1"
CFLAGS="${CFLAGS:-} -std=c11"
LDFLAGS=${LDFLAGS:-}
ICONV_LIBS=${ICONV_LIBS:-}
GETTEXT_LIBS=${GETTEXT_LIBS:-}
LIBS=${LIBS:-}
PKG_CONFIG=${PKG_CONFIG:-pkg-config}
CPP=${CPP:-"$CC -E -x c"}
PERL=${PERL:-perl}
MSGFMT=${MSGFMT:-msgfmt}
PYTHON=${PYTHON:-python3}
XCFTOOLS_LEGACY_TESTS=${XCFTOOLS_LEGACY_TESTS:-auto}
XCFTOOLS_TEST_BUILD=${XCFTOOLS_TEST_BUILD:-0}
case "$XCFTOOLS_TEST_BUILD" in
0|1) ;;
*) echo "XCFTOOLS_TEST_BUILD must be 0 or 1" >&2; exit 2 ;;
esac
case "$XCFTOOLS_LEGACY_TESTS" in
auto|require|skip) ;;
*) echo "XCFTOOLS_LEGACY_TESTS must be auto, require, or skip" >&2; exit 2 ;;
esac
PREFIX=${PREFIX:-/usr/local}
if [ "$PREFIX" != / ]; then
    PREFIX=${PREFIX%/}
fi
LOCALEDIR=${LOCALEDIR:-"${PREFIX%/}/share/locale"}
DESTDIR=${DESTDIR:-}

# Cross builds are supported by compile/link checks; no probes are executed.
probe_dir=$(mktemp -d "${TMPDIR:-/tmp}/xcftools2-config.XXXXXXXX")
config_tmp=$(mktemp "./src/config.h.tmp.XXXXXXXX")
build_tmp=
generate_tmp=
manual_tmp=
test_tmp=
install_tmp=
install_stage_file=
cleanup() {
    rm -rf -- "$probe_dir"
    rm -f -- "$config_tmp"
    if [ -n "$build_tmp" ]; then
        rm -f -- "$build_tmp"
    fi
    if [ -n "$generate_tmp" ]; then
        rm -rf -- "$generate_tmp"
    fi
    if [ -n "$manual_tmp" ]; then
        rm -rf -- "$manual_tmp"
    fi
    if [ -n "$test_tmp" ]; then
        rm -rf -- "$test_tmp"
    fi
    if [ -n "$install_tmp" ]; then
        rm -rf -- "$install_tmp"
    fi
    if [ -n "$install_stage_file" ]; then
        rm -f -- "$install_stage_file"
    fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

probe() {
    printf '%s\n' "$1" > "$probe_dir/probe.c"
    # The unquoted flag variables intentionally expand into compiler arguments.
    $CC $CPPFLAGS $CFLAGS -Werror=implicit-function-declaration \
        -Werror=incompatible-pointer-types "$probe_dir/probe.c" \
        -o "$probe_dir/probe" $LDFLAGS ${2:-} \
        > "$probe_dir/log" 2>&1
}

set_feature() {
    if probe "$2" "${3:-}"; then
        printf '#define %s 1\n' "$1" >> "$config_tmp"
        return 0
    fi
    printf '/* %s unavailable */\n' "$1" >> "$config_tmp"
    return 1
}

set_header() {
    set_feature "$1" "#include <$2>
int main(void) { return 0; }" || :
}

generate_config() {
mkdir -p bin/.cdepends
common_cdepends_check src/config.h bin/.cdepends/config.h.cdepends \
    --dep "$0" --key "$CC" --key "$CPPFLAGS" --key "$CFLAGS" \
    --key "$LDFLAGS" --key "$ICONV_LIBS" --key "$GETTEXT_LIBS" \
    --key "$ENABLE_NLS" --key "$PRECOMPUTED_SCALETABLE"
if [ "$COMMON_CDEPENDS_VERDICT" = current ]; then
    echo 'src/config.h already up to date'
    return
fi
cat > "$config_tmp" <<'EOF_CONFIG'
#if !defined(XCFTOOLS_CONFIG_H)
#define XCFTOOLS_CONFIG_H

/* Generated by build.sh config. Do not edit. */
#define PACKAGE_NAME "Xcftools"
#define PACKAGE_TARNAME "xcftools"
#define PACKAGE_VERSION "1.0.7"
#define PACKAGE_STRING "Xcftools 1.0.7"
#define PACKAGE_BUGREPORT "henning@makholm.net"
#define STDC_HEADERS 1
EOF_CONFIG

set_header HAVE_ARPA_INET_H arpa/inet.h
set_header HAVE_GETOPT_H getopt.h
set_header HAVE_INTTYPES_H inttypes.h
set_header HAVE_MEMORY_H memory.h
set_header HAVE_NETINET_IN_H netinet/in.h
set_header HAVE_STDINT_H stdint.h
set_header HAVE_STDLIB_H stdlib.h
set_header HAVE_STRING_H string.h
set_header HAVE_STRINGS_H strings.h
set_header HAVE_SYS_STAT_H sys/stat.h
set_header HAVE_SYS_TYPES_H sys/types.h
set_header HAVE_UNISTD_H unistd.h

set_feature HAVE_GETOPT_LONG '#include <getopt.h>
int main(void) {
    return getopt_long(0, (char *const *)0, "", (struct option *)0, (int *)0);
}' || :

set_feature HAVE_STRCASECMP '#include <strings.h>
int main(void) { return strcasecmp("a", "a"); }' || :

set_feature HAVE_GETPAGESIZE '#include <unistd.h>
int main(void) { return getpagesize() < 1; }' || :

set_feature HAVE_MMAP '#include <sys/mman.h>
#include <sys/types.h>
int main(void) {
    void *p = mmap(0, 4096, PROT_READ, MAP_PRIVATE, -1, 0);
    return munmap(p, 4096);
}' || :

if probe '#include <iconv.h>
int main(void) {
    iconv_t cd = iconv_open("UTF-8", "UTF-8");
    char *in = 0;
    char *out = 0;
    size_t input = 0;
    size_t output = 0;
    (void)iconv(cd, &in, &input, &out, &output);
    return iconv_close(cd);
}' "$ICONV_LIBS"; then
    printf '#define HAVE_ICONV 1\n#define ICONV_CONST\n' >> "$config_tmp"
else
    # Other iconv implementations accept a const input pointer.
    if probe '#include <iconv.h>
int main(void) {
    iconv_t cd = iconv_open("UTF-8", "UTF-8");
    const char *in = 0;
    char *out = 0;
    size_t input = 0;
    size_t output = 0;
    (void)iconv(cd, &in, &input, &out, &output);
    return iconv_close(cd);
}' "$ICONV_LIBS"; then
        printf '#define HAVE_ICONV 1\n#define ICONV_CONST const\n' \
            >> "$config_tmp"
    fi
fi

if [ "$ENABLE_NLS" = 1 ]; then
    if ! set_feature HAVE_GETTEXT '#include <libintl.h>
int main(void) { return gettext("message") == 0; }' "$GETTEXT_LIBS"; then
        echo 'ENABLE_NLS=1 requires gettext support.' >&2
        exit 1
    fi
    if ! set_feature HAVE_DCGETTEXT '#include <libintl.h>
int main(void) { return dcgettext("xcftools", "message", 0) == 0; }' \
        "$GETTEXT_LIBS"; then
        echo 'ENABLE_NLS=1 requires dcgettext support.' >&2
        exit 1
    fi
    printf '#define ENABLE_NLS 1\n' >> "$config_tmp"
fi

if [ "$PRECOMPUTED_SCALETABLE" = 1 ]; then
    printf '#define PRECOMPUTED_SCALETABLE 1\n' >> "$config_tmp"
fi

# Prefer compiler target macros; unknown endian targets must fail explicitly.
if probe '#if !defined(__BYTE_ORDER__) || !defined(__ORDER_BIG_ENDIAN__)
#error unknown compiler byte order
#elif __BYTE_ORDER__ != __ORDER_BIG_ENDIAN__
#error not big endian
#endif
int main(void) { return 0; }'; then
    printf '#define WORDS_BIGENDIAN 1\n' >> "$config_tmp"
elif ! probe '#if !defined(__BYTE_ORDER__) || !defined(__ORDER_LITTLE_ENDIAN__)
#error unknown compiler byte order
#elif __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error not little endian
#endif
int main(void) { return 0; }'; then
    echo 'Cannot determine target byte order from compiler macros.' >&2
    exit 1
fi

if probe '#if !defined(__i386__) && !defined(__x86_64__)
#error target cannot assume unaligned accesses
#endif
int main(void) { return 0; }'; then
    printf '#define CAN_DO_UNALIGNED_WORDS 1\n' >> "$config_tmp"
fi

printf '\n#endif /* XCFTOOLS_CONFIG_H */\n' >> "$config_tmp"

if [ -f src/config.h ] && cmp -s src/config.h "$config_tmp"; then
    echo 'src/config.h already up to date'
else
    mv -f -- "$config_tmp" src/config.h
    echo 'Generated src/config.h'
fi
common_cdepends_record src/config.h bin/.cdepends/config.h.cdepends

}

generate_sources() {
    mkdir -p bin/.cdepends
    for expected_out in src/enums.h src/enums.c src/table.c src/nlsini.c \
        src/xcfinfo.oi man/xcfinfo.1i \
        src/xcf2pnm.oi man/xcf2pnm.1i \
        src/xcf2png.oi man/xcf2png.1i \
        src/xcfview.oi man/xcfview.1i; do
        if [ ! -f "$expected_out" ]; then
            rm -f bin/.cdepends/sources.stamp
            break
        fi
    done
    common_cdepends_check bin/.cdepends/sources.stamp "" \
        --dep gimp/base-enums.h --dep gimp/gimpbaseenums.h \
        --dep gimp/xcf-private.h --dep src/config.h --dep src/options.i \
        --dep tools/mkenumsh.pl --dep tools/mkenumsc.pl \
        --dep tools/mktablec.pl --dep tools/mkopti.pl --dep "$0" \
        --key "$PERL" --key "$CPP" --key "$CPPFLAGS" --key "$LOCALEDIR"
    if [ "$COMMON_CDEPENDS_VERDICT" = current ]; then
        return
    fi

    # Run all generators in a staging directory.  No generator should
    # overwrite an installed output when its input is malformed.
    generate_tmp=$(mktemp -d "./.xcftools2-generate.XXXXXXXX")
    (
        cd "$generate_tmp" || exit 1
        ln -s "$project_dir/gimp" gimp
        ln -s "$project_dir/src/config.h" config.h
        ln -s "$project_dir/src/options.i" options.i
        for generator in mkenumsh.pl mkenumsc.pl mktablec.pl mkopti.pl; do
            ln -s "$project_dir/tools/$generator" "$generator"
        done

        "$PERL" mkenumsh.pl gimp/base-enums.h gimp/gimpbaseenums.h \
            gimp/xcf-private.h > enums.h
        "$PERL" mkenumsc.pl enums.h > enums.c
        for enum in GimpImageBaseType GimpImageType GimpLayerModeEffects \
            PropType XcfCompressionType GimpPrecision; do
            if ! grep -Fq "char *show$enum(enum $enum);" enums.h \
                || ! grep -Fq "show$enum(enum $enum x)" enums.c; then
                echo "Missing generated enum $enum" >&2
                exit 1
            fi
        done
        # table.c always contains graytable, even without precomputed scale data.
        "$PERL" mktablec.pl > table.c
        if ! grep -Fq 'const Rgba graytable[256]' table.c; then
            echo 'Missing generated graytable' >&2
            exit 1
        fi

        for command in xcfinfo xcf2pnm xcf2png xcfview; do
            CPP="$CPP" CPPFLAGS="$CPPFLAGS" "$PERL" mkopti.pl "$command"
            if ! grep -Fq '#define OPTSTRING ' "$command.oi"; then
                echo "Missing generated options for $command" >&2
                exit 1
            fi
        done

        # The translation routine is compiled only when ENABLE_NLS is set.
        # Use a Perl escaped C string literal for arbitrary locale paths.
        locale_literal=$(printf '%s' "$LOCALEDIR" | "$PERL" -0777 -ne \
            's/([\\"])/\\$1/g; s/\n/\\n/g; s/\r/\\r/g; print')
        cat > nlsini.c <<EOF_NLS
#if !defined(NLSINI_C)
#define NLSINI_C

#if !defined(TESTING_nlsini)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_nlsini 1
  #else
  #define TESTING_nlsini 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#if !defined(nls_init)
void nls_init(void) {
    bindtextdomain(PACKAGE_TARNAME, "$locale_literal");
    textdomain(PACKAGE_TARNAME);
    return;
}
#endif

#if TESTING_nlsini
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfPtr), 4);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_nlsini */

#endif /* NLSINI_C */
EOF_NLS
    )

    for output in enums.h enums.c table.c nlsini.c \
        xcfinfo.oi xcfinfo.1i xcfinfo.1il \
        xcf2pnm.oi xcf2pnm.1i xcf2pnm.1il \
        xcf2png.oi xcf2png.1i xcf2png.1il \
        xcfview.oi xcfview.1i xcfview.1il; do
        # Some commands have no layer-specific manual-page fragment.
        if [ ! -f "$generate_tmp/$output" ]; then
            case "$output" in
            *.1il) continue ;;
            *) echo "Generator did not produce $output" >&2; exit 1 ;;
            esac
        fi
        case "$output" in
        *.c|*.h|*.oi) destination="src/$output" ;;
        *) destination="man/$output" ;;
        esac
        if [ -f "$destination" ] \
            && cmp -s "$destination" "$generate_tmp/$output"; then
            :
        else
            mv -f -- "$generate_tmp/$output" "$destination"
            echo "Generated $destination"
        fi
    done
    : > bin/.cdepends/sources.stamp
    common_cdepends_record bin/.cdepends/sources.stamp ""
}

install_generated_manual() {
    source_file=$1
    destination_file=$2
    if [ -f "$destination_file" ] \
        && cmp -s "$source_file" "$destination_file"; then
        return
    fi
    mv -f -- "$source_file" "$destination_file"
    echo "Generated $destination_file"
}

generate_manuals() {
    mkdir -p bin/.cdepends
    for command in xcfinfo xcf2pnm xcf2png xcfview; do
        if [ ! -f "man/$command.1" ]; then
            rm -f bin/.cdepends/manuals.stamp
            break
        fi
        if [ "$GENERATE_TRANSLATIONS" = 1 ] \
            && [ ! -f "manpo/$command.da.1" ]; then
            rm -f bin/.cdepends/manuals.stamp
            break
        fi
    done
    if [ "$GENERATE_TRANSLATIONS" = 1 ] && [ ! -f po/da.mo ]; then
        rm -f bin/.cdepends/manuals.stamp
    fi
    set -- --dep src/config.h --dep tools/mancombine.pl \
        --dep man/exit.1i --dep man/xcfinfo.10 --dep man/xcf2pnm.10 \
        --dep man/xcf2png.10 --dep man/xcfview.10 \
        --dep man/xcfinfo.1i --dep man/xcf2pnm.1i --dep man/xcf2pnm.1il \
        --dep man/xcf2png.1i --dep man/xcf2png.1il --dep man/xcfview.1i \
        --dep "$0" \
        --key "$PERL" --key "$MSGFMT" --key "$GENERATE_TRANSLATIONS"
    if [ "$GENERATE_TRANSLATIONS" = 1 ]; then
        set -- "$@" --dep po/da.po --dep manpo/da.po \
            --dep manpo/mantranslate.pl
    fi
    common_cdepends_check bin/.cdepends/manuals.stamp "" "$@"
    if [ "$COMMON_CDEPENDS_VERDICT" = current ]; then
        return
    fi

    # The original generator expands .so directives using relative paths.
    # Stage everything in one directory so failed generation does not replace
    # previously working manuals or translated catalogs.
    manual_tmp=$(mktemp -d './.xcftools2-docs.XXXXXXXX')
    mkdir -p "$manual_tmp/manpo" "$manual_tmp/po"
    ln -s "$project_dir/src/config.h" "$manual_tmp/config.h"
    for input in exit.1i \
        xcfinfo.10 xcf2pnm.10 xcf2png.10 xcfview.10 \
        xcfinfo.1i xcf2pnm.1i xcf2pnm.1il \
        xcf2png.1i xcf2png.1il xcfview.1i; do
        ln -s "$project_dir/man/$input" "$manual_tmp/$input"
    done

    (
        cd "$manual_tmp" || exit 1
        for command in xcfinfo xcf2pnm xcf2png xcfview; do
            "$PERL" "$project_dir/tools/mancombine.pl" "$command.10" \
                > "$command.1"
            if ! grep -q '^\.TH ' "$command.1" \
                || grep -q '^\.so ' "$command.1"; then
                echo "Invalid generated manual: $command.1" >&2
                exit 1
            fi
        done
    )

    if [ "$GENERATE_TRANSLATIONS" = 1 ]; then
        if ! command -v "$MSGFMT" > /dev/null 2>&1; then
            echo "Danish translations require msgfmt: $MSGFMT" >&2
            exit 1
        fi
        "$MSGFMT" -c -o "$manual_tmp/po/da.mo" "$project_dir/po/da.po"
        if [ ! -s "$manual_tmp/po/da.mo" ]; then
            echo 'msgfmt did not produce po/da.mo' >&2
            exit 1
        fi
        for command in xcfinfo xcf2pnm xcf2png xcfview; do
            "$PERL" "$project_dir/manpo/mantranslate.pl" \
                "$project_dir/manpo/da.po" "$manual_tmp/$command.1" \
                > "$manual_tmp/manpo/$command.da.1"
            if ! grep -q '^\.TH ' "$manual_tmp/manpo/$command.da.1"; then
                echo "Invalid Danish manual: $command.da.1" >&2
                exit 1
            fi
        done
    fi

    for command in xcfinfo xcf2pnm xcf2png xcfview; do
        install_generated_manual "$manual_tmp/$command.1" \
            "man/$command.1"
    done
    if [ "$GENERATE_TRANSLATIONS" = 1 ]; then
        install_generated_manual "$manual_tmp/po/da.mo" 'po/da.mo'
        for command in xcfinfo xcf2pnm xcf2png xcfview; do
            install_generated_manual "$manual_tmp/manpo/$command.da.1" \
                "manpo/$command.da.1"
        done
    fi
    : > bin/.cdepends/manuals.stamp
    common_cdepends_record bin/.cdepends/manuals.stamp ""
}

build_program() {
    program=$1
    program_libs=$2
    shift 2
    build_tmp=$(mktemp "./bin/.$program.XXXXXXXX")

    trace_on
    $CC $CPPFLAGS $CFLAGS $PNG_CFLAGS $ZLIB_CFLAGS \
        -I "$project_dir/cbase" -I "$project_dir/src" -I "$project_dir" \
        -DCBASE_HOST_WARNINGS=1 -DTESTING_cbase=0 \
        -DTESTING_enums=0 -DTESTING_table=0 -DTESTING_nlsini=0 \
        -DTESTING_flatspec=0 -DTESTING_flatten=0 \
        -DTESTING_io_unix=0 -DTESTING_palette=0 \
        -DTESTING_pixels=0 -DTESTING_effects=0 -DTESTING_scaletab=0 \
        -DTESTING_utils=0 -DTESTING_xcf_general=0 \
        "$project_dir/cbase/cbase.c" "$@" \
        -o "$build_tmp" $LDFLAGS $program_libs $ICONV_LIBS \
        $GETTEXT_LIBS $LIBS -lm
    trace_off
    chmod 755 "$build_tmp"
    mv -f -- "$build_tmp" "bin/$program"
    build_tmp=
}

build_binaries() {
    case "$mode" in
    debug|test)
        CFLAGS="$CFLAGS -g3 -Og"
        CPPFLAGS="$CPPFLAGS -DDEBUGGING=1"
        ;;
    debug-fast)
        CFLAGS="$CFLAGS -g2 -O2"
        CPPFLAGS="$CPPFLAGS -DDEBUGGING=1"
        ;;
    build|install|perf)
        CFLAGS="$CFLAGS -O2"
        if [ "$mode" = perf ]; then
            CFLAGS="$CFLAGS -g -fno-omit-frame-pointer"
        fi
        ;;
    fast_feedback)
        CFLAGS="$CFLAGS -O0"
        ;;
    esac

    if ! command -v "${PKG_CONFIG%% *}" > /dev/null 2>&1; then
        echo "Required dependency tool not found: $PKG_CONFIG" >&2
        exit 1
    fi
    if ! $PKG_CONFIG --exists libpng zlib; then
        echo 'Missing libpng or zlib development files (pkg-config).' >&2
        exit 1
    fi
    PNG_CFLAGS=$($PKG_CONFIG --cflags libpng)
    PNG_LIBS=$($PKG_CONFIG --libs libpng)
    ZLIB_CFLAGS=$($PKG_CONFIG --cflags zlib)
    ZLIB_LIBS=$($PKG_CONFIG --libs zlib)

    mkdir -p bin
    common_sources='src/io-unix.c src/enums.c src/xcf-general.c
src/utils.c src/nlsini.c'
    pixel_sources='src/pixels.c src/effects.c src/flatten.c src/flatspec.c
src/scaletab.c src/table.c'

    # Split the fixed source lists into separate compiler arguments.
    # shellcheck disable=SC2086
    build_program xcfinfo '' src/xcfinfo.c $common_sources
    # shellcheck disable=SC2086
    build_program xcf2pnm "$ZLIB_LIBS" src/xcf2pnm.c $common_sources \
        $pixel_sources
    # shellcheck disable=SC2086
    build_program xcf2png "$PNG_LIBS $ZLIB_LIBS" src/xcf2png.c \
        $common_sources $pixel_sources src/palette.c

    build_tmp=$(mktemp './bin/.xcfview.XXXXXXXX')
    cp src/xcfview.in "$build_tmp"
    chmod 755 "$build_tmp"
    if [ -f bin/xcfview ] && cmp -s "$build_tmp" bin/xcfview; then
        :
    else
        mv -f -- "$build_tmp" bin/xcfview
        echo 'Generated bin/xcfview'
    fi
    build_tmp=
}

run_regression_tests() {
    if ! command -v "$PYTHON" > /dev/null 2>&1; then
        echo "Python 3 interpreter not found: $PYTHON" >&2
        exit 1
    fi
    if [ "$XCFTOOLS_TEST_BUILD" = 1 ]; then
        echo 'Running build-system regression tests'
        "$PYTHON" -m unittest discover -s test \
            -p 'test_build_*.py' -v
    fi

    echo 'Running PNM comparison regression tests'
    "$PYTHON" test/test_compare_pnm.py
    echo 'Running PNG comparison regression tests'
    "$PYTHON" test/test_compare_png.py

    echo 'Running compressed-pixel security regression tests'
    "$PYTHON" test/test_compressed_pixels.py
    echo 'Running pointer and layer-path security regression tests'
    "$PYTHON" test/test_pointer_layer_bounds.py
    echo 'Running layer-mode compatibility regression tests'
    "$PYTHON" test/test_layer_modes.py

    if [ "$XCFTOOLS_LEGACY_TESTS" = skip ]; then
        echo 'SKIP legacy regression tests: XCFTOOLS_LEGACY_TESTS=skip'
        return
    fi

    for required_tool in bash cc diff cmp zcat; do
        if ! command -v "$required_tool" > /dev/null 2>&1; then
            echo "Legacy regression test prerequisite missing: $required_tool" >&2
            exit 1
        fi
    done

    missing_netpbm=
    for required_tool in pngtopnm pnmdepth pgmtoppm; do
        if ! command -v "$required_tool" > /dev/null 2>&1; then
            missing_netpbm="$missing_netpbm $required_tool"
        fi
    done
    no_netpbm=0
    if [ -n "$missing_netpbm" ]; then
        if [ "$XCFTOOLS_LEGACY_TESTS" = require ]; then
            echo "Missing Netpbm test prerequisites:$missing_netpbm" >&2
            exit 1
        fi
        no_netpbm=1
        echo "SKIP legacy image-comparison tests: missing Netpbm tools:$missing_netpbm"
    fi

    # Run the legacy script in an isolated working directory: it creates
    # expected output, compiles a helper, and removes temporary files.
    test_tmp=$(mktemp -d "${TMPDIR:-/tmp}/xcftools2-test.XXXXXXXX")
    ln -s "$project_dir/test/source" "$test_tmp/source"
    ln -s "$project_dir/test/answer" "$test_tmp/answer"
    ln -s "$project_dir/test/pngtype.pl" "$test_tmp/pngtype.pl"
    echo 'Running legacy regression tests'
    (
        cd "$test_tmp" || exit 1
        XCFTOOLS_PREFIX="$project_dir/bin/" \
            XCFTOOLS_PNM_COMPARE="$project_dir/test/compare_pnm.py" \
            XCFTOOLS_PNG_COMPARE="$project_dir/test/compare_png.py" \
            XCFTOOLS_PYTHON="$PYTHON" \
            XCFTOOLS_LEGACY_NO_NETPBM="$no_netpbm" \
            "$project_dir/test/dotest" -k
    )
    echo 'All enabled test suites passed'
}


# Do not allow install/uninstall to traverse a symlinked directory.
# In particular, a crafted DESTDIR tree must not redirect an installation.
reject_symlink_components() {
    remaining=${1#/}
    current=
    while [ -n "$remaining" ]; do
        component=${remaining%%/*}
        if [ -n "$component" ]; then
            current="$current/$component"
            if [ -L "$current" ]; then
                echo "Refusing symlink in installation path: $current" >&2
                return 1
            fi
        fi
        case "$remaining" in
        */*) remaining=${remaining#*/} ;;
        *) break ;;
        esac
    done
}

# Keep the installation layout fixed, except for the locale subdirectory.
# The manifest records a digest of every installed file. This prevents
# uninstall from removing a file that was later replaced by another package.
install_paths() {
    case "$PREFIX" in
    /*) ;;
    *) echo 'PREFIX must be an absolute path' >&2; exit 2 ;;
    esac
    case "$DESTDIR" in
    ''|/*) ;;
    *) echo 'DESTDIR must be an absolute path' >&2; exit 2 ;;
    esac
    case "$PREFIX/$DESTDIR/$LOCALEDIR" in
    *'/../'*|*'/./'*)
        echo 'Installation paths cannot contain dot components' >&2
        exit 2
        ;;
    esac
    # A manifest is scoped to a prefix. Locale files must live within it.
    if [ "$PREFIX" = / ]; then
        case "$LOCALEDIR" in
        /*) locale_relative=${LOCALEDIR#/} ;;
        *) echo 'LOCALEDIR must be absolute' >&2; exit 2 ;;
        esac
    else
        case "$LOCALEDIR" in
        "$PREFIX"/*) locale_relative=${LOCALEDIR#"$PREFIX"/} ;;
        *) echo 'LOCALEDIR must be inside PREFIX' >&2; exit 2 ;;
        esac
    fi
    case "$locale_relative" in
    ''|/*|*'|'*|*'
'*|*'	'*)
        echo 'Unsupported locale directory component' >&2
        exit 2
        ;;
    esac
    install_root=${DESTDIR%/}${PREFIX%/}
    if [ -z "$install_root" ]; then
        install_root=/
    fi
    manifest="$install_root/share/xcftools2/installed-files.sha256"
    reject_symlink_components "$manifest"
}

# Only these paths may occur in a manifest; never trust arbitrary saved paths.
valid_installed_path() {
    case "$1" in
    bin/xcfinfo|bin/xcf2pnm|bin/xcf2png|bin/xcfview|\
    share/man/man1/xcfinfo.1|share/man/man1/xcf2pnm.1|\
    share/man/man1/xcf2png.1|share/man/man1/xcfview.1|\
    share/man/da/man1/xcfinfo.1|share/man/da/man1/xcf2pnm.1|\
    share/man/da/man1/xcf2png.1|share/man/da/man1/xcfview.1)
        return 0
        ;;
    esac
    [ "$1" = "$locale_relative/da/LC_MESSAGES/xcftools.mo" ]
}

file_hash() {
    hash_record=$(sha256sum < "$1") || return 1
    printf '%s\n' "${hash_record%% *}"
}

# The caller supplies a path relative to PREFIX (never relative to DESTDIR).
manifest_has_path() {
    wanted_path=$1
    [ -f "$manifest" ] || return 1
    while IFS= read -r record; do
        recorded_path=${record#* }
        if [ "$recorded_path" = "$wanted_path" ]; then
            return 0
        fi
    done < "$manifest"
    return 1
}

verify_install_manifest() {
    [ -e "$manifest" ] || [ -L "$manifest" ] || return 0
    if [ ! -f "$manifest" ] || [ -L "$manifest" ]; then
        echo "Invalid installation manifest: $manifest" >&2
        return 1
    fi
    while IFS= read -r record || [ -n "$record" ]; do
        expected_hash=${record%% *}
        relative_path=${record#* }
        if [ "${#expected_hash}" -ne 64 ] \
            || ! valid_installed_path "$relative_path"; then
            echo 'Invalid entry in installation manifest' >&2
            return 1
        fi
        installed_file="$install_root/$relative_path"
        reject_symlink_components "$installed_file"
        if [ -L "$installed_file" ]; then
            echo "Refusing symlink: $installed_file" >&2
            return 1
        fi
        if [ -e "$installed_file" ]; then
            if [ ! -f "$installed_file" ] \
                || [ "$(file_hash "$installed_file")" != "$expected_hash" ]; then
                echo "Installed file has changed: $installed_file" >&2
                return 1
            fi
        fi
    done < "$manifest"
}

prepare_install_plan() {
    install_tmp=$(mktemp -d "${TMPDIR:-/tmp}/xcftools2-install.XXXXXXXX")
    plan="$install_tmp/plan"
    : > "$plan"
    for command in xcfinfo xcf2pnm xcf2png xcfview; do
        printf '%s|%s\n' "bin/$command" "bin/$command" >> "$plan"
        printf '%s|%s\n' "man/$command.1" \
            "share/man/man1/$command.1" >> "$plan"
    done
    if [ "$GENERATE_TRANSLATIONS" = 1 ]; then
        printf '%s|%s\n' po/da.mo \
            "$locale_relative/da/LC_MESSAGES/xcftools.mo" >> "$plan"
        for command in xcfinfo xcf2pnm xcf2png xcfview; do
            printf '%s|%s\n' "manpo/$command.da.1" \
                "share/man/da/man1/$command.1" >> "$plan"
        done
    fi
}

install_files() {
    install_paths
    if ! command -v sha256sum > /dev/null 2>&1; then
        echo 'Installation requires sha256sum' >&2
        exit 1
    fi
    prepare_install_plan
    verify_install_manifest

    # Preflight all destinations before writing anything. Existing files
    # without matching ownership records must not be overwritten.
    while IFS='|' read -r source relative_path; do
        destination="$install_root/$relative_path"
        reject_symlink_components "$destination"
        if [ ! -f "$source" ] || ! valid_installed_path "$relative_path"; then
            echo "Missing or invalid installation file: $source" >&2
            exit 1
        fi
        if [ -L "$destination" ] || { [ -e "$destination" ] \
            && ! manifest_has_path "$relative_path"; }; then
            echo "Refusing to overwrite unowned file: $destination" >&2
            exit 1
        fi
    done < "$plan"

    mkdir -p -- "$(dirname "$manifest")"
    # Carry old entries across reinstalls, including optional translations
    # that were enabled in a previous installation.
    receipt="$install_tmp/receipt"
    if [ -f "$manifest" ]; then
        cp -- "$manifest" "$receipt"
    else
        : > "$receipt"
    fi
    while IFS='|' read -r source relative_path; do
        destination="$install_root/$relative_path"
        mkdir -p -- "$(dirname "$destination")"
        install_stage_file=$(mktemp \
            "$(dirname "$destination")/.xcfinstall.XXXXXXXX")
        case "$relative_path" in
        bin/*) install -m 755 "$source" "$install_stage_file" ;;
        *) install -m 644 "$source" "$install_stage_file" ;;
        esac
        mv -f -- "$install_stage_file" "$destination"
        install_stage_file=
        digest=$(file_hash "$destination")
        # Rewrite any previous checksum for this pathname.
        awk -v target="$relative_path" \
            'index($0, " ") && substr($0, index($0, " ") + 1) != target' \
            "$receipt" > "$install_tmp/receipt-next"
        mv -f "$install_tmp/receipt-next" "$receipt"
        printf '%s %s\n' "$digest" "$relative_path" >> "$receipt"
        echo "Installed $destination"
    done < "$plan"
    install -m 644 "$receipt" "$manifest"
    echo "Installed manifest $manifest"
}

remove_install_directories() {
    for dir in \
        "$install_root/share/man/da/man1" \
        "$install_root/share/man/da" \
        "$install_root/share/man/man1" \
        "$install_root/share/man" \
        "$install_root/$locale_relative/da/LC_MESSAGES" \
        "$install_root/$locale_relative/da" \
        "$install_root/$locale_relative" \
        "$install_root/share/xcftools2" \
        "$install_root/share" \
        "$install_root/bin"; do
        rmdir -- "$dir" 2>/dev/null || :
    done
}

uninstall_files() {
    install_paths
    if [ ! -f "$manifest" ] && [ ! -L "$manifest" ]; then
        echo "No xcftools2 installation manifest at $manifest"
        return 0
    fi
    if ! command -v sha256sum > /dev/null 2>&1; then
        echo 'Uninstallation requires sha256sum' >&2
        exit 1
    fi
    # Verify the entire installation before removing any installed files.
    verify_install_manifest
    while IFS= read -r record || [ -n "$record" ]; do
        relative_path=${record#* }
        destination="$install_root/$relative_path"
        if [ -f "$destination" ]; then
            rm -f -- "$destination"
            echo "Removed $destination"
        fi
    done < "$manifest"
    rm -f -- "$manifest"
    remove_install_directories
}

clean_generated() {
    if [ -L bin ]; then
        echo 'Refusing to clean through symlinked bin directory' >&2
        exit 1
    fi
    rm -f -- src/config.h src/enums.h src/enums.c src/table.c src/nlsini.c
    rm -f -- src/xcfinfo.oi src/xcf2pnm.oi src/xcf2png.oi src/xcfview.oi
    rm -f -- man/xcfinfo.1i man/xcfinfo.1il man/xcfinfo.1 \
        man/xcf2pnm.1i man/xcf2pnm.1il man/xcf2pnm.1 \
        man/xcf2png.1i man/xcf2png.1il man/xcf2png.1 \
        man/xcfview.1i man/xcfview.1il man/xcfview.1
    rm -f -- po/da.mo manpo/xcfinfo.da.1 manpo/xcf2pnm.da.1 \
        manpo/xcf2png.da.1 manpo/xcfview.da.1
    rm -f -- bin/xcfinfo bin/xcf2pnm bin/xcf2png bin/xcfview
    rm -f -- bin/.xcfinfo.* bin/.xcf2pnm.* bin/.xcf2png.* bin/.xcfview.*
    rmdir -- bin 2>/dev/null || :
    echo 'Removed generated sources, manuals, translations and binaries'
}

case "$mode" in
clean)
    clean_generated
    ;;
uninstall)
    uninstall_files
    ;;
install)
    generate_config
    generate_sources
    generate_manuals
    build_binaries
    install_files
    ;;
*)
    generate_config
    ;;
esac
case "$mode" in
generate)
    generate_sources
    ;;
docs|translations)
    generate_sources
    generate_manuals
    ;;
build|debug|debug-fast|fast_feedback|perf|test)
    generate_sources
    generate_manuals
    build_binaries
    if [ "$mode" = test ]; then
        run_regression_tests
    fi
    ;;
esac

if [ "$mode" = perf ]; then
    perf_base=${perf_exe##*/}
    shift 2
    perf_out=${PERF_OUT:-${perf_base}.perf}
    perf_flags=${PERF_FLAGS:--F 999 -e cycles:u --call-graph fp}
    perf_stat_flags=${PERF_STAT_FLAGS:--r 2 -d -d}
    mkdir -p "$(dirname "$perf_out")"
    rm -f "$perf_out.data" "$perf_out.flat.txt" \
        "$perf_out.inclusive.txt" "$perf_out.callgraph.txt"

    trace_on
    perf record $perf_flags -o "$perf_out.data" \
        -- "$perf_exe" $PERF_ARGS "$@"
    perf report --stdio -i "$perf_out.data" --no-children \
        --sort=dso,symbol --percent-limit=0.1 -g none \
        > "$perf_out.flat.txt"
    perf report --stdio -i "$perf_out.data" --children \
        --sort=dso,symbol --percent-limit=0.5 -g none \
        > "$perf_out.inclusive.txt"
    perf report --stdio -i "$perf_out.data" --children \
        --percent-limit=1 -g graph,0.5,caller \
        > "$perf_out.callgraph.txt"
    trace_off
    printf '%s\n' "$perf_out.data" "$perf_out.flat.txt" \
        "$perf_out.inclusive.txt" "$perf_out.callgraph.txt"
    symbols=$(awk -v dso="$perf_base" '
        $1 ~ /^[0-9]+(\.[0-9]+)?%$/ && $2 == dso && \
                $3 == "[.]" && \
                $4 ~ /^[[:alpha:]_][[:alnum:]_.]*$/ {
            print $4
            if (++count == 10) exit
        }
    ' "$perf_out.flat.txt")
    for symbol in $symbols; do
        annotation="$perf_out.$symbol.annotate.txt"
        perf annotate --stdio --source -i "$perf_out.data" \
            "$symbol" > "$annotation"
        printf '%s\n' "$annotation"
    done

    if [ "${PERF_STAT:-1}" != 0 ]; then
        rm -f "$perf_out.stat.txt"
        trace_on
        perf stat $perf_stat_flags -o "$perf_out.stat.txt" \
            -- "$perf_exe" $PERF_ARGS "$@"
        trace_off
        echo "$perf_out.stat.txt"
    fi
fi
