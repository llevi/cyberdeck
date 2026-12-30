#include <assert.h>
#include <string.h>
#include "../idf/patches/ml_accept.h"
int main(void) {
    ml_accept_t r;
    assert(ml_accept_parse("10.20.0.0/16", &r) && r.net == 0x0A140000 && r.len == 16);
    assert(ml_accept_has(&r, 0x0A140001) && ml_accept_has(&r, 0x0A14FFFF) && !ml_accept_has(&r, 0x0A150000));
    assert(ml_accept_parse("192.168.7.9/24", &r) && r.net == 0xC0A80700);          /* host part is removed */
    assert(ml_accept_parse("10.1.2.3/32", &r) && ml_accept_has(&r, 0x0A010203) && !ml_accept_has(&r, 0x0A010204));
    assert(ml_accept_parse("10.0.0.0/8", &r) && ml_accept_parse("172.16.0.0/12", &r));
    const char *no[] = {"0.0.0.0/0", "::/0", "fd7a:115c::1/128", "100.64.1.2/32", "10.0.0.0/7", "172.32.0.0/16", "192.168.0.0/15", "8.8.8.0/24", "10.1.2.3", "10.1.2.300/24", "10.1.2.0/33", "10.1.2.0/24x", "", "/8", "10.0.0.0/-1"};
    for (unsigned i = 0; i < sizeof no / sizeof *no; i++) if (ml_accept_parse(no[i], &r)) { printf("wrong: %s\n", no[i]); return 1; }
    assert(!ml_accept_parse(NULL, &r)); memset(&r, 0, sizeof r); assert(!ml_accept_has(&r, 0) && !ml_accept_has(&r, 0x0A000001));
    puts("OK: routes"); return 0;
}
