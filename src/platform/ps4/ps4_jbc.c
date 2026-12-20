#include "ps4-libjbc/jailbreak.h"

int caveorbis_escape_ps4_sandbox(void) {
    struct jbc_cred cred;
    if (jbc_get_cred(&cred) != 0) return 0;
    if (jbc_jailbreak_cred(&cred) != 0) return 0;
    return jbc_set_cred(&cred) == 0 ? 1 : 0;
}
