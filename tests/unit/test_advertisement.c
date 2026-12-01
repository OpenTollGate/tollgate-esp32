#include "test_framework.h"
#include "tollgate_core_advertisement.h"

#include <stdio.h>
#include <string.h>

static const char *EPS = "hash_0219004a47ba57c5ab411ac50c223c287ff673385c09141108549da9d413213bbd_1883276439067173";

int main(void)
{
    printf("=== test_advertisement ===\n");
    char buf[1024];

    printf("\n--- price tag: exact bytes ---\n");
    {
        int n = tollgate_core_advertisement_price_tag(
            buf, sizeof(buf), 21, "sat", "https://mint.example", 1);
        ASSERT(n > 0, "tag built without error");
        ASSERT(strcmp(buf,
            "[\"price_per_step\",\"cashu\",\"21\",\"sat\",\"https://mint.example\",\"1\"]") == 0,
            "tag matches the documented layout byte for byte");
        ASSERT_EQ_INT((int)strlen(buf), n, "returned length matches written bytes");
    }

    printf("\n--- price tag: every field is a JSON string ---\n");
    {
        /* The Go gateway emits ["price_per_step","cashu","21",...] and the
         * firmware this replaced used cJSON_CreateString for the price. A JSON
         * number here still parses and still looks right, and breaks any client
         * that compares tag fields as strings. */
        tollgate_core_advertisement_price_tag(
            buf, sizeof(buf), 21, "sat", "https://mint.example", 1);
        ASSERT(strstr(buf, "\"cashu\",\"21\"") != NULL,
               "price is a JSON string, not a number");
        ASSERT(strstr(buf, "example\",\"1\"]") != NULL,
               "min_steps is a JSON string, not a number");
        ASSERT(strstr(buf, "cashu\",21,") == NULL,
               "price is not emitted unquoted");
    }

    printf("\n--- price tag: the unit is field index 3 ---\n");
    {
        /* Both the ESP32 parser and the Go gateway read the unit at index 3.
         * Counting commas is the cheapest way to pin the position against a
         * future reordering that keeps the JSON valid. */
        tollgate_core_advertisement_price_tag(
            buf, sizeof(buf), 21, "mb", "https://mint.example", 1);
        int commas = 0;
        int unit_start = -1;
        for (int i = 0; buf[i] != '\0'; i++) {
            if (buf[i] == ',') commas++;
            if (buf[i] == '"' && strncmp(buf + i, "\"mb\"", 4) == 0) {
                unit_start = commas;
                break;
            }
        }
        ASSERT_EQ_INT(3, unit_start, "unit sits after exactly three commas (index 3)");
    }

    printf("\n--- price tag: an epoch unit survives verbatim ---\n");
    {
        int n = tollgate_core_advertisement_price_tag(
            buf, sizeof(buf), 21, EPS, "https://mint.hashpool.dev", 1);
        ASSERT(n > 0, "epoch-unit tag built");
        ASSERT(strstr(buf, EPS) != NULL, "epoch unit appears unmodified");
        ASSERT(strstr(buf, "_1883276439067173") != NULL, "epoch half is not truncated");
        ASSERT(strstr(buf, "\"sat\"") == NULL, "epoch unit was not collapsed to sat");
    }

    printf("\n--- price tag: refuses what it cannot represent ---\n");
    {
        ASSERT(tollgate_core_advertisement_price_tag(
                   buf, sizeof(buf), 21, NULL, "https://mint.example", 1) < 0,
               "a NULL unit is refused rather than emitted as an empty string");

        char tiny[16];
        ASSERT(tollgate_core_advertisement_price_tag(
                   tiny, sizeof(tiny), 21, "sat", "https://mint.example", 1) < 0,
               "a buffer too small is an error, not a truncated tag");
        ASSERT(strlen(tiny) < sizeof(tiny), "no overflow past the buffer");
    }

    printf("\n--- price tag: escaping ---\n");
    {
        int n = tollgate_core_advertisement_price_tag(
            buf, sizeof(buf), 21, "sat", "https://mint.example/a\"b\\c", 1);
        ASSERT(n > 0, "tag with a quoting mint URL built");
        ASSERT(strstr(buf, "\\\"") != NULL, "embedded quote is escaped");
        ASSERT(strstr(buf, "\\\\") != NULL, "embedded backslash is escaped");
    }

    printf("\n--- discovery: shape with one reachable mint ---\n");
    {
        const char *mints[] = {"https://mint.example"};
        int n = tollgate_core_advertisement_discovery(
            buf, sizeof(buf), "abcdef", "milliseconds", 60000, 21, "sat",
            mints, 1, "https://fallback.example");
        ASSERT(n > 0, "discovery body built");

        ASSERT(strstr(buf, "\"kind\":10021") != NULL, "kind is 10021");
        ASSERT(strstr(buf, "\"pubkey\":\"abcdef\"") != NULL, "pubkey emitted");
        ASSERT(strstr(buf, "[\"metric\",\"milliseconds\"]") != NULL, "metric tag emitted");
        ASSERT(strstr(buf, "[\"step_size\",\"60000\"]") != NULL, "step_size tag emitted");
        ASSERT(strstr(buf, "[\"tips\",\"1\",\"2\",\"5\"]") != NULL, "tips tag emitted");
        ASSERT(strstr(buf, "\"https://mint.example\"") != NULL, "reachable mint present");
        ASSERT(strstr(buf, "fallback.example") == NULL,
               "fallback mint is not used when a mint is reachable");
    }

    printf("\n--- discovery: no reachable mint still advertises a price ---\n");
    {
        /* A router that cannot reach its mint must still answer discovery, or a
         * client cannot even learn what the gate costs. This mirrors the
         * firmware's any_reachable fallback branch. */
        int n = tollgate_core_advertisement_discovery(
            buf, sizeof(buf), "abcdef", "milliseconds", 60000, 21, "sat",
            NULL, 0, "https://fallback.example");
        ASSERT(n > 0, "discovery body built with no reachable mint");
        ASSERT(strstr(buf, "\"https://fallback.example\"") != NULL,
               "the configured mint is advertised as a fallback");
        ASSERT(strstr(buf, "\"price_per_step\"") != NULL, "a price tag is still present");
    }

    printf("\n--- discovery: several mints, one price tag each ---\n");
    {
        const char *mints[] = {"https://mint-a.example", "https://mint-b.example"};
        int n = tollgate_core_advertisement_discovery(
            buf, sizeof(buf), "abcdef", "bytes", 22020096, 21, "mb",
            mints, 2, "https://fallback.example");
        ASSERT(n > 0, "discovery body built for two mints");

        int tags = 0;
        for (const char *p = buf; (p = strstr(p, "\"price_per_step\"")) != NULL; p++) {
            tags++;
        }
        ASSERT_EQ_INT(2, tags, "exactly one price tag per reachable mint");
        ASSERT(strstr(buf, "mint-a.example") != NULL, "first mint present");
        ASSERT(strstr(buf, "mint-b.example") != NULL, "second mint present");
    }

    return g_tests_failed == 0 ? 0 : 1;
}
