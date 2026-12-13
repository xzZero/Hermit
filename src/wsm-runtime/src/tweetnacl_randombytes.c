/* TweetNaCl leaves randombytes() to the caller (key generation; Hermit generates keys only in tests). */
#include <windows.h>
#include <bcrypt.h>
#include <stdlib.h>

void randombytes(unsigned char* out, unsigned long long n) {
    while (n) {
        const ULONG chunk = n > 0x10000000ull ? 0x10000000u : (ULONG)n;
        if (BCryptGenRandom(NULL, out, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) abort();   /* never weak keys */
        out += chunk;
        n -= chunk;
    }
}
