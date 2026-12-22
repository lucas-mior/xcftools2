/* OS-specific IO functions for xcftools
 *
 * This file was written by Henning Makholm <henning@makholm.net>
 * It is hereby in the public domain.
 *
 * In jurisdictions that do not recognise grants of copyright to the
 * public domain: I, the author and (presumably, in those jurisdictions)
 * copyright holder, hereby permit anyone to distribute and use this code,
 * in source code or binary form, with or without modifications. This
 * permission is world-wide and irrevocable.
 *
 * Of course, I will not be liable for any errors or shortcomings in the
 * code, since I give it away without asking any compenstations.
 *
 * If you use or distribute this code, I would appreciate receiving
 * credit for writing it, in whichever way you find proper and customary.
 */

#if !defined(IO_UNIX_C)
#define IO_UNIX_C

#if !defined(TESTING_io_unix)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_io_unix 1
  #else
  #define TESTING_io_unix 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"

static FILE *xcfstream = NULL;
static int64 xcf_alloc_capacity = 0;

void
free_or_close_xcf(void) {
    if (xcf_file) {
        if (xcfstream) {
            munmap(xcf_file, xcf_length);
            fclose(xcfstream);
            xcf_file = NULL;
            xcfstream = NULL;
        } else {
            free2(xcf_file, xcf_alloc_capacity);
            xcf_file = NULL;
            xcf_alloc_capacity = 0;
        }
    }
}

void
read_or_mmap_xcf(char *filename, char *unzipper) {
    struct stat statbuf;

    free_or_close_xcf();

    if (!strequal(filename, "-")) {
        if (access(filename, R_OK) != 0) {
            FatalGeneric(21, "!%s", filename);
        }
    }

    if (unzipper == NULL) {
        char *pc = filename + strlen32(filename);
        if (pc - filename > 2 && strequal(pc - 2, "gz")) {
            unzipper = "zcat";
        } else if (pc - filename > 3 && strequal(pc - 3, "bz2")) {
            unzipper = "bzcat";
        } else {
            unzipper = "";
        }
    } else if (strequal(unzipper, "cat")) {
        unzipper = "";
    }

    if (*unzipper) {
        int pid;
        int status;
        int outfd;
#if HAVE_MMAP
        xcfstream = tmpfile();
        if (xcfstream == NULL) {
            FatalUnexpected(_("!Cannot create temporary unzipped file"));
        }
        outfd = fileno(xcfstream);
#else
        int fh[2];
        if (pipe(fh) < 0) {
            FatalUnexpected("!Cannot create pipe for %s", unzipper);
        }
        xcfstream = fdopen(fh[1], "rb");
        if (xcfstream == NULL) {
            FatalUnexpected("!Cannot fdopen() unzipper pipe");
        }
        outfd = fh[0];
#endif
        if ((pid = fork()) == 0) {
            /* We're the child */
            if (dup2(outfd, 1) < 0) {
                perror("Cannot dup2 in unzip process");
                exit(127);
            }
            fclose(xcfstream);
            execlp(unzipper, unzipper, filename, NULL);
            fmt_fprintf(stderr, _("Cannot execute "));
            perror(unzipper);
            exit(126);
        }
#if HAVE_MMAP
        while (wait(&status) != pid) {
        }
        if (WIFEXITED(status)) {
            status = WEXITSTATUS(status);
            if (status > 0) {
                fclose(xcfstream);
                xcfstream = NULL;
                FatalGeneric(status, NULL);
            }
        } else {
            fclose(xcfstream);
            xcfstream = NULL;
            FatalGeneric(126, _("%s terminated abnormally"), unzipper);
        }
#else
        close(fh[0]);
#endif
    } else if (strequal(filename, "-")) {
        xcfstream = fdopen(dup(0), "rb");
        if (xcfstream == NULL) {
            FatalUnexpected("!Cannot dup stdin for input");
        }
    } else {
        xcfstream = fopen(filename, "rb");
        if (xcfstream == NULL) {
            FatalGeneric(21, _("!Cannot open %s"), filename);
        }
    }
    /* OK, now we have an open stream ... */
    if (fstat(fileno(xcfstream), &statbuf) == 0
        && (statbuf.st_mode & S_IFMT) == S_IFREG) {
        xcf_length = statbuf.st_size;
#if HAVE_MMAP
        xcf_file = mmap(NULL, xcf_length, PROT_READ, MAP_SHARED,
                        fileno(xcfstream), 0);
        if (xcf_file != (void *)-1) {
            return;
        }

        if (errno != ENODEV) {
            int32 saved = errno;
            fclose(xcfstream);
            xcf_file = NULL;
            errno = saved;
            FatalUnexpected("!Could not mmap input");
        }
#endif
        xcf_alloc_capacity = xcf_length;
        xcf_file = malloc2(xcf_alloc_capacity);
        if (fread(xcf_file, 1, xcf_length, xcfstream) != xcf_length) {
            if (feof(xcfstream)) {
                FatalUnexpected(_("XCF file shrunk while reading it"));
            } else {
                FatalUnexpected(_("!Could not read xcf data"));
            }
        }
        fclose(xcfstream);
        xcfstream = NULL;
    } else {
        int64 blocksize = 0x80000; // 512 KB
        xcf_length = 0;
        xcf_file = NULL;
        xcf_alloc_capacity = 0;
        while (1) {
            if (xcf_length == (size_t)xcf_alloc_capacity) {
                xcf_file = realloc2(xcf_file, xcf_alloc_capacity, blocksize,
                                    SIZEOF(*xcf_file));
                xcf_alloc_capacity = blocksize;
            }
            size_t actual = fread(xcf_file + xcf_length, 1,
                                  xcf_alloc_capacity - xcf_length, xcfstream);
            xcf_length += actual;
            if (feof(xcfstream)) {
                break;
            }
            if (xcf_length < (size_t)xcf_alloc_capacity) {
                FatalUnexpected(_("!Could not read xcf data"));
            }
            blocksize += (blocksize >> 1) & ~(int64)0x3FFF; // 16 KB granularity
        }
        fclose(xcfstream);
        xcfstream = NULL;
    }
}

#if TESTING_io_unix
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfPtr), 4);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_io_unix */

#endif /* IO_UNIX_C */
