/* Cross-implementation check: every verdict recorded by the Python issuer
   (gen_vectors.py) must be reproduced by the C verifier. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "subs_pow.h"

#define MAX_LINE 256

int main(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : "vectors.txt";
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return 2;
    }

    char line[MAX_LINE];
    unsigned checked = 0;
    unsigned failed = 0;

    while (fgets(line, sizeof line, f) != NULL) {
        char challenge_hex[128];
        char client_id[80];
        unsigned long long nonce;
        unsigned bits;
        int expected;

        if (sscanf(line, "%127s %79s %llu %u %d",
                   challenge_hex, client_id, &nonce, &bits, &expected) != 5) {
            continue;
        }
        bool got = subs_pow_check(challenge_hex, client_id, nonce, bits);
        checked++;
        if ((int)got != expected) {
            failed++;
            printf("MISMATCH %s %s nonce=%llu bits=%u expected=%d got=%d\n",
                   client_id, challenge_hex + 60, nonce, bits, expected, (int)got);
        }
    }
    fclose(f);

    printf("vectors checked=%u mismatches=%u\n", checked, failed);
    return (failed == 0 && checked > 0) ? 0 : 1;
}
