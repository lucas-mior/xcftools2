/* Public domain: see PUBLIC_DOMAIN_NOTICES.md (Henning Makholm). */

#if !defined(SCALETAB_C)
#define SCALETAB_C

#if !defined(TESTING_scaletab)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_scaletab 1
  #else
  #define TESTING_scaletab 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#include "pixels.h"

#if !defined(PRECOMPUTED_SCALETABLE)
uint8 scaletable[256][256];
bool ok_scaletable = false;

void
mk_scaletable(void) {
    if (ok_scaletable) {
        return;
    }

    for (int32 i = 0; i < 128; i += 1) {
        for (int32 j = 0; j <= i; j += 1) {
            int32 result = (i*j + 127) / 255;
            scaletable[i][j] = result;
            scaletable[j][i] = result;
            scaletable[255 - i][j] = j - result;
            scaletable[j][255 - i] = j - result;
            scaletable[i][255 - j] = i - result;
            scaletable[255 - j][i] = i - result;
            scaletable[255 - i][255 - j] = (255 - j) - (i - result);
            scaletable[255 - j][255 - i] = (255 - j) - (i - result);
        }
    }
    ok_scaletable = true;
    return;
}

#endif

#if TESTING_scaletab
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
#if !defined(PRECOMPUTED_SCALETABLE)
    ASSERT(!ok_scaletable);
    mk_scaletable();
    ASSERT(ok_scaletable);
    mk_scaletable();
    for (int32 i = 0; i < 256; i += 1) {
        for (int32 j = 0; j < 256; j += 1) {
            ASSERT_EQ(scaletable[i][j], (i*j + 127)/255);
            ASSERT_EQ(scaletable[i][j], scaletable[j][i]);
        }
    }
#endif
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_scaletab */

#endif /* SCALETAB_C */
