#include "harness.h"
#include "unity.h"


static void assert_unique(const int *kinds, int n) {
    int i;
    int j;

    for (i = 0; i < n; i++) {
        for (j = i + 1; j < n; j++) {
            TEST_ASSERT_NOT_EQUAL_MESSAGE(kinds[i], kinds[j], "sync queue kinds must be unique");
        }
    }
}


/* Completions on the sync queue share one kind field. A reused value sends
   the object to the wrong handler. Body core used to be 4, the same as push. */
void test_sync_queue_kinds_are_unique(void) {
    const int kinds[] = {
        PAV_SYNC_KIND_SESSION,
        PAV_SYNC_KIND_TYPES,
        PAV_SYNC_KIND_EMAIL,
        PAV_SYNC_KIND_BODY_RESUME,
        PAV_SYNC_KIND_PUSH,
        PAV_BODY_KICK_KIND,
        PAV_OP_RESULT_KIND,
        PAV_BODY_CORE_KIND,
        PAV_SYNC_KIND_CONTACTS,
        PAV_SYNC_KIND_CONTACT_BLOB,
    };

    TEST_ASSERT_EQUAL_INT(4, PAV_SYNC_KIND_PUSH);
    TEST_ASSERT_EQUAL_INT(7, PAV_BODY_CORE_KIND);
    assert_unique(kinds, (int)(sizeof(kinds) / sizeof(kinds[0])));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_queue_kinds_are_unique);
    return UNITY_END();
}
