# The private keys of MicroLink can be stored encrypted (see src/lock.cpp).   key_guard.py <microlink folder>
import sys
def sub(f, pairs):
    p=sys.argv[1]+'/'+f; t=open(p).read()
    for a,b in pairs:
        assert t.count(a)==1,(f,a,t.count(a)); t=t.replace(a,b)
    open(p,'w').write(t)
sub('include/microlink.h',[('uint32_t microlink_resolve(const microlink_t *ml, const char *hostname);','''uint32_t microlink_resolve(const microlink_t *ml, const char *hostname);
/* cyberdeck: set before microlink_init, then private keys are stored as 60 encrypted bytes. NULL = as they are. */
typedef struct { bool (*seal)(const char *name, const uint8_t *key32, uint8_t *box60); bool (*open)(const char *name, const uint8_t *box60, uint8_t *key32); } microlink_key_guard_t;
extern const microlink_key_guard_t *microlink_key_guard;''')])
p=[('static esp_err_t load_or_generate_keys(microlink_t *ml) {\n','''const microlink_key_guard_t *microlink_key_guard = NULL;
static esp_err_t key_get(nvs_handle_t nvs, const char *name, uint8_t *key, size_t *len) {
    uint8_t box[60]; size_t n = sizeof(box); (void)len;
    esp_err_t err = nvs_get_blob(nvs, name, box, &n);
    if (err == ESP_OK && n == 32) memcpy(key, box, 32);
    else if (err == ESP_OK && (n != 60 || !microlink_key_guard || !microlink_key_guard->open(name, box, key))) err = ESP_FAIL;
    memset(box, 0, sizeof(box)); return err;
}
static void key_set(nvs_handle_t nvs, const char *name, const uint8_t *key) {
    uint8_t box[60];
    if (!microlink_key_guard) nvs_set_blob(nvs, name, key, 32);
    else if (microlink_key_guard->seal(name, key, box)) nvs_set_blob(nvs, name, box, 60);
    else ESP_LOGE(TAG, "%s is not saved", name);
}

static esp_err_t load_or_generate_keys(microlink_t *ml) {
''')]
for k,v in (('MACHINE','machine'),('WG','wg'),('DISCO','disco')):
    p+=[(f'nvs_get_blob(nvs, NVS_KEY_{k}_PRI, ml->{v}_private_key, &key_len)',f'key_get(nvs, NVS_KEY_{k}_PRI, ml->{v}_private_key, &key_len)'),(f'nvs_set_blob(nvs, NVS_KEY_{k}_PRI, ml->{v}_private_key, 32)',f'key_set(nvs, NVS_KEY_{k}_PRI, ml->{v}_private_key)')]
sub('src/microlink.c',p)
