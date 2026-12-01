#include <stdio.h>
#include <string.h>

#include "subs_pow.h"

static char challenge[65];

static int failures;

static void expect(const char *label, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got=%d want=%d\n", label, got, want);
        failures++;
    } else {
        printf("ok   %s\n", label);
    }
}

int main(void)
{
    memset(challenge, '0', 64);
    challenge[64] = '\0';

    expect("known pass", (int)subs_pow_check(challenge, "esp32-a", 118, 8), 1);
    expect("known fail", (int)subs_pow_check(challenge, "esp32-a", 119, 8), 0);

    /* Refusals: each is a value that must never be credited. */
    expect("null challenge", (int)subs_pow_check(NULL, "esp32-a", 118, 8), 0);
    expect("null client", (int)subs_pow_check(challenge, NULL, 118, 8), 0);
    expect("empty client", (int)subs_pow_check(challenge, "", 118, 8), 0);
    expect("bits 0", (int)subs_pow_check(challenge, "esp32-a", 118, 0), 0);
    expect("bits 256", (int)subs_pow_check(challenge, "esp32-a", 118, 256), 0);

    /* A 63-char challenge must not be silently zero-padded. */
    challenge[63] = '\0';
    expect("short challenge", (int)subs_pow_check(challenge, "esp32-a", 118, 8), 0);
    challenge[63] = '0';

    /* Non-hex must be refused, not decoded as 0. */
    challenge[0] = 'z';
    expect("non-hex challenge", (int)subs_pow_check(challenge, "esp32-a", 118, 8), 0);
    challenge[0] = '0';

    /* 65-char challenge: extra byte must not be ignored. */
    char longer[66];
    memset(longer, '0', 65);
    longer[65] = '\0';
    expect("long challenge", (int)subs_pow_check(longer, "esp32-a", 118, 8), 0);

    /* Client id longer than the buffer must be refused, not truncated. */
    char big[100];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    expect("overlong client", (int)subs_pow_check(challenge, big, 118, 8), 0);

    printf(failures ? "--- FAIL %d ---\n" : "--- all checks passed ---\n",
           failures);
    return failures != 0;
}
