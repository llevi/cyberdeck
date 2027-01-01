#!/bin/bash
# Gets the libraries (fixed versions), applies our memory changes and puts the program together.   ./setup.sh <build folder>
set -e; HERE=$(cd "$(dirname "$0")"; pwd); B=${1:?build folder}; mkdir -p "$B"; cd "$B"
get() { [ -d "$1" ] || { git init -q "$1.tmp"; git -C "$1.tmp" fetch -q --depth 1 "$2" "$3"; git -C "$1.tmp" -c advice.detachedHead=false checkout -q FETCH_HEAD; mv "$1.tmp" "$1"; }; }
get src-microlink https://github.com/CamM2325/microlink ebfd26ac770422f84492756efc298a11363d0f30
get src-u8g2      https://github.com/olikraus/u8g2 d66b49af3e48cd0becf95f862353bf94a9c0c2be
get src-arduino   https://github.com/espressif/arduino-esp32 d5dda5840f16908e937f74377931f1f04e7cc346   # 3.3.13
get src-radiolib  https://github.com/jgromes/RadioLib 72be77dafe64ed10d8ade01b59744f684accf21c         # 8.0.0
if [ ! -f components.ok ]; then                       # these do not change with our program
  rm -rf app/components; mkdir -p app/components/{u8g2,RadioLib,arduino}; C=app/components
  cp -r src-u8g2/csrc $C/u8g2/; cp -r src-radiolib/{src,license.txt} $C/RadioLib/
  cp -r src-arduino/{cores,libraries,CMakeLists.txt,Kconfig.projbuild} $C/arduino/; mkdir $C/arduino/variants; cp -r src-arduino/variants/esp32s3 $C/arduino/variants/
  # only what we use of Arduino's many extra components
  printf 'version: "3.3.13"\ndependencies:\n  joltwallet/littlefs:\n    version: "==1.23.4"\n    require: public\n' > $C/arduino/idf_component.yml
  printf 'file(GLOB S csrc/*.c)\nidf_component_register(SRCS ${S} INCLUDE_DIRS csrc)\ntarget_compile_options(${COMPONENT_LIB} PRIVATE -w)\n# u8x8.h turns this on for Arduino code only: the library and the menu must agree, or u8g2_t has two layouts\ntarget_compile_definitions(${COMPONENT_LIB} PUBLIC U8X8_USE_PINS=)\n' > $C/u8g2/CMakeLists.txt
  printf 'file(GLOB_RECURSE S src/*.cpp)\nlist(FILTER S EXCLUDE REGEX "src/hal/ESP-IDF/")\nidf_component_register(SRCS ${S} INCLUDE_DIRS src REQUIRES arduino)\ntarget_compile_options(${COMPONENT_LIB} PRIVATE -w)\n' > $C/RadioLib/CMakeLists.txt
  sed -i 's/^set(requires spi_flash /set(requires esp_netif esp_wifi esp_event nvs_flash spi_flash /' $C/arduino/CMakeLists.txt; grep -q 'set(requires esp_netif' $C/arduino/CMakeLists.txt
  touch components.ok
fi
rm -rf app/components/microlink app/main; cp -r src-microlink/components/microlink app/components/
cp "$HERE"/{CMakeLists.txt,partitions.csv,sdkconfig.defaults} app/; cp -r "$HERE/main" app/; cp -r "$HERE/../src" app/main/
cp "$HERE/patches/ml_slim.h" "$HERE/patches/ml_fetch.inc" app/components/microlink/src/
python3 -I - app/components/microlink <<'E'
import sys
def sub(f, pairs):
    p=sys.argv[1]+'/'+f; t=open(p).read()
    for a,b in pairs:
        assert t.count(a)==1,(f,a,t.count(a)); t=t.replace(a,b)
    open(p,'w').write(t)
f=sys.argv[1]+'/src/ml_coord.c'; t=open(f).read()        # the first device list: read in small pieces, not into one 64 KB block
a=t.index('    uint8_t *h2_recv = ml_psram_malloc(ML_H2_BUFFER_SIZE);'); b=t.index('    ESP_LOGI(TAG, "MapResponse JSON: %d bytes"')
t=t[:a]+'#include "ml_fetch.inc"\n'+t[b:]; open(f,'w').write(t)
sub('src/ml_coord.c',[
 ('#include "microlink_internal.h"\n','#include "microlink_internal.h"\n#include "ml_slim.h"\n#include "esp_heap_caps.h"\n#include "esp_log.h"\n'
  'static void slim_mem(const char *what) { ESP_LOGW("mem", "%s: free %u biggest %u", what, (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)); }\n'
  'typedef struct { ml_slim_t *s; char *buf; size_t len; } slim_first_t;\n'
  'static void slim_first(void *arg, char *json, size_t len) { slim_first_t *a = arg; if (!a->buf) { a->buf = json; a->len = len; a->s->out = NULL; } }   /* takes the buffer over */\n'
  'static ml_slim_t lp_slim; static uint32_t lp_left; static uint8_t lp_flags; static bool lp_bad;   /* long-poll: the DATA frame being read */\n'),
 ('    free(ml->coord_st.lp.h2);\n','    slim_free(&lp_slim); lp_left = 0; lp_flags = 0; lp_bad = false;\n    free(ml->coord_st.lp.h2);\n'),
 ('static int lp_consume_h2(microlink_t *ml, ml_noise_state_t *noise, lp_h2_result_t *r) {\n    size_t pos = 0;\n    while (pos + 9 <=',
  'static void lp_slim_done(void *arg, char *json, size_t len) { lp_handle_message((microlink_t *)arg, json, len); }\n'
  '/* Uses up what is there of the current stream-5 DATA frame. True = the next frame header can be read. */\n'
  'static bool lp_take(microlink_t *ml, size_t *pos, lp_h2_result_t *r) {\n'
  '    if (!lp_left) return true;\n'
  '    size_t k = ml->coord_st.lp.h2_len - *pos; if (k > lp_left) k = lp_left;\n'
  '    if (!slim_feed(&lp_slim, ml->coord_st.lp.h2 + *pos, k, lp_slim_done, ml)) { lp_bad = true; return false; }\n'
  '    *pos += k; lp_left -= k; r->data_bytes += k; r->stream5_heard = true;\n'
  '    if (!lp_left && (lp_flags & 0x01)) r->stream5_closed = true;\n'
  '    return !lp_left;\n}\n'
  'static int lp_consume_h2(microlink_t *ml, ml_noise_state_t *noise, lp_h2_result_t *r) {\n    size_t pos = 0;\n    while (lp_take(ml, &pos, r) && pos + 9 <='),
 ('        if (pos + 9 + f_len > ml->coord_st.lp.h2_len) break;  /* partial frame: wait for more */\n',
  '        if (f_type == 0x00 && f_stream == 5 && f_len > 0) { lp_left = f_len; lp_flags = f_flags; pos += 9; continue; }   /* cyberdeck: used piece by piece in lp_take */\n'
  '        if (pos + 9 + f_len > ml->coord_st.lp.h2_len) break;  /* partial frame: wait for more */\n'),
 ('    if (pos > 0) {\n        memmove(ml->coord_st.lp.h2,',
  '    if (lp_bad) { slim_mem("long-poll message failed"); lp_reset(ml); return -1; }\n    if (pos > 0) {\n        memmove(ml->coord_st.lp.h2,'),
 ('                if (fr == -2) {\n','                if (0) {   /* cyberdeck: the streaming fetch is not adapted; Tailscale itself does not need it */\n')])
sub('include/microlink_internal.h',[('#define ML_MAX_DERP_REGIONS     32','#define ML_MAX_DERP_REGIONS     6 /* cyberdeck: was 32 */'),('#define ML_WG_RX_QUEUE_DEPTH    64','#define ML_WG_RX_QUEUE_DEPTH    24 /* cyberdeck: was 64 */'),('#define ML_PEER_UPDATE_QUEUE_DEPTH 400','#define ML_PEER_UPDATE_QUEUE_DEPTH 64 /* cyberdeck: was 400 */')])
E
cp "$HERE/patches/ml_accept.h" app/components/microlink/include/; python3 -I "$HERE/patches/accept_routes.py" app/components/microlink; python3 -I "$HERE/patches/key_guard.py" app/components/microlink
echo "ready: $B/app"
