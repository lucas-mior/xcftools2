What is this?
=============

Xcftools is a set of fast command-line tools for extracting
information from the Gimp's native file format XCF. The tools
are designed for use in build pipelines that automatically
process graphics. They work independently of the Gimp engine:
Gimp does not need to be installed.

 xcf2pnm  converts XCF files to ppm, pgm or pbm format,
          flattening layers if necessary. If the image
          contains transparency, an alpha map can be written
          to a separate file, or a background color can be
          specified on the command line.

 xcf2png  converts XCF files to PNG format, flattening
          layers if necessary. Transparency information can
          be kept in the image, or a background color can
          be specified on the command line.

 xcfinfo  lists information about layers in an XCF file.

 xcfview  converts an XCF file and opens it with a viewer
          selected using the user's mailcap configuration.

The tools can either flatten an XCF file as given, or extract specific
layers named on the command line.

Portability
===========

The software was developed on Linux. The build script uses a POSIX
shell and probes target capabilities using the selected C compiler.
Other Unix targets may work but are not comprehensively tested.

Building
========

Requirements for the normal build:

 - A POSIX shell and common Unix utilities
 - A C11 compiler (GCC or Clang)
 - Perl (generators and the xcfview command)
 - pkg-config, with libpng and zlib development packages
 - cbase/common.sh (bundled with this source tree)

Python 3 is required for the security and build-system regression tests.
The optional Danish translation build requires GNU gettext's msgfmt.
The installer and uninstaller use sha256sum.

From a freshly extracted source tree, run:

   ./build.sh build

The command generates `src/config.h`, the required C source fragments under
`src/`, English manual pages, and these executables:

   bin/xcfinfo
   bin/xcf2pnm
   bin/xcf2png
   bin/xcfview

The old Make and Autoconf build system has been removed; neither
configure nor Make is needed for building, testing or installation.

Other modes:

   ./build.sh                  Debug build (default)
   ./build.sh debug            Debug build
   ./build.sh debug-fast       Optimized build with debug symbols
   ./build.sh fast_feedback    Fast compilation
   ./build.sh config           Generate src/config.h only
   ./build.sh generate         Generate C sources and option fragments
   ./build.sh docs             Generate English manual pages
   ./build.sh translations     Generate Danish manuals and gettext catalog
   ./build.sh test             Run security tests and available legacy tests
   ./build.sh install          Build and install programs and manuals
   ./build.sh uninstall        Remove script-managed installation files
   ./build.sh clean            Remove generated files and binaries

By default, debug builds are used if no mode is supplied. The build
always compiles the three programs directly rather than maintaining
an object-file cache. The commands operate from the source directory.

Use PRECOMPUTED_SCALETABLE=1 to precompute the pixel scaling lookup
matrices. This trades larger binaries for a possible small runtime
performance improvement:

   PRECOMPUTED_SCALETABLE=1 ./build.sh build

Compiler and tool overrides include CC, CPP, CPPFLAGS, CFLAGS,
LDFLAGS, LIBS, PERL and PKG_CONFIG. For optional localization, use:

   ENABLE_NLS=1 ./build.sh build

This enables gettext and generates the Danish catalog and translated
manual pages. See TRANSLATION for translation maintenance details.

Testing
=======

   ./build.sh test

The test command runs the security regressions and the legacy tests.
When the Netpbm tools (pngtopnm, pnmdepth, pgmtoppm) are unavailable,
legacy image-comparison tests are skipped and the remaining cases run.
To require all legacy prerequisites:

   XCFTOOLS_LEGACY_TESTS=require ./build.sh test

To run the slower build-system integration tests as well:

   XCFTOOLS_TEST_BUILD=1 ./build.sh test

Python tests are in test/test_*.py. The legacy test harness operates
in a temporary directory and does not overwrite the bundled fixtures.

Installing and removing
=======================

   ./build.sh install
   ./build.sh uninstall

Installation defaults to /usr/local and supports PREFIX and DESTDIR.
For example, to stage a /usr installation into a package directory:

   PREFIX=/usr DESTDIR=/tmp/xcftools-package ./build.sh install

Set GENERATE_TRANSLATIONS=1 to include Danish translations; set
LOCALEDIR to override the locale directory within PREFIX. For an
installation that should use gettext at runtime, also set
ENABLE_NLS=1. Use the same PREFIX and LOCALEDIR for uninstall.

Script-managed installations include a checksum manifest under
PREFIX/share/xcftools2. The uninstaller verifies hashes and refuses
to remove files that have been modified or are not owned by that
manifest. If the package was installed using RPM or another package
manager, use the package manager to uninstall it instead of build.sh.

   ./build.sh clean

This removes generated sources, manuals, translations and binaries,
without deleting source code or test fixtures.

License
=======

Xcftools is written by Henning Makholm <henning@makholm.net>.
It is hereby in the public domain.

In jurisdictions that do not recognise grants of copyright to the
public domain: I, the author and (presumably, in those jurisdictions)
copyright holder, hereby permit anyone to distribute and use this code,
in source code or binary form, with or without modifications. This
permission is world-wide and irrevocable.

Of course, I will not be liable for any errors or shortcomings in the
code, since I give it away without asking any compensation.

If you use or distribute this code, I would appreciate receiving
credit for writing it, in whichever way you find proper and customary.
