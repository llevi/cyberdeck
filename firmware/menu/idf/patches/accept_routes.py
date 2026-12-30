# Adds "accept routes" to MicroLink.   accept_routes.py <microlink folder>
import sys
def sub(f, pairs):
    p=sys.argv[1]+'/'+f; t=open(p).read()
    for a,b in pairs:
        assert t.count(a)==1,(f,a,t.count(a)); t=t.replace(a,b)
    open(p,'w').write(t)
W='components/wireguard_lwip/src/'
sub(W+'wireguard-platform.h',[('#define WIREGUARD_MAX_SRC_IPS 2','#define WIREGUARD_MAX_SRC_IPS 4 /* cyberdeck: was 2; its address + ML_ACCEPT_ROUTES */')])
sub(W+'wireguardif.h',[('err_t wireguardif_add_allowed_ip(','/* cyberdeck: replaces every allowed IP except the first one (the address of the peer) */\n'
  'err_t wireguardif_set_routes(struct netif *netif, u8_t peer_index, const ip_addr_t *ip, const ip_addr_t *mask, int n);\nerr_t wireguardif_add_allowed_ip(')])
sub(W+'wireguardif.c',[('static bool peer_add_ip(struct wireguard_peer *peer, ip_addr_t ip, ip_addr_t mask) {\n',
  'err_t wireguardif_set_routes(struct netif *netif, u8_t peer_index, const ip_addr_t *ip, const ip_addr_t *mask, int n) {\n'
  '\tstruct wireguard_device *device = netif ? (struct wireguard_device *)netif->state : NULL;\n'
  '\tif (!device || peer_index >= WIREGUARD_MAX_PEERS) return ERR_ARG;\n'
  '\tstruct wireguard_peer *peer = &device->peers[peer_index];\n'
  '\twg_state_lock();\n\tbool ok = peer->valid;\n'
  '\tfor (int x = 1; ok && x < WIREGUARD_MAX_SRC_IPS; x++) peer->allowed_source_ips[x].valid = false;\n'
  '\t__atomic_thread_fence(__ATOMIC_SEQ_CST);\n'
  '\tfor (int i = 0; ok && i < n; i++) ok = peer_add_ip(peer, ip[i], mask[i]);\n'
  '\twg_state_unlock();\n\treturn ok ? ERR_OK : ERR_MEM;\n}\n\n'
  'static bool peer_add_ip(struct wireguard_peer *peer, ip_addr_t ip, ip_addr_t mask) {\n')])
sub('include/microlink_internal.h',[
 ('typedef enum {\n    ML_CMD_CONNECT,','#include "ml_accept.h"\n\ntypedef enum {\n    ML_CMD_CONNECT,'),
 ('    bool online_valid;          /* false when a patch omitted Online */\n','    bool online_valid;          /* false when a patch omitted Online */\n    ml_accept_t accept[ML_ACCEPT_ROUTES];   /* subnet routes, len 0 = empty */\n'),
 ('    uint64_t last_hs_kick_ms;\n} ml_peer_t;','    uint64_t last_hs_kick_ms;\n\n    ml_accept_t accept[ML_ACCEPT_ROUTES];   /* subnet routes, len 0 = empty */\n} ml_peer_t;'),
 ('bool ml_wg_mgr_peer_is_up(','/* The tailnet address of the device that leads to ip (ip itself if it is a device). 0 = no way. */\nuint32_t ml_wg_mgr_via(microlink_t *ml, uint32_t ip);\nbool ml_wg_mgr_peer_is_up(')])
sub('include/microlink.h',[('esp_err_t microlink_get_peer_info(const microlink_t *ml,',
  'esp_err_t microlink_get_route(const microlink_t *ml, int index, uint32_t *net, uint8_t *len, uint32_t *via);   /* cyberdeck: accepted subnet routes */\n'
  'uint32_t microlink_route_via(microlink_t *ml, uint32_t ip);   /* cyberdeck: the device that leads to ip, 0 = none */\n'
  'esp_err_t microlink_get_peer_info(const microlink_t *ml,')])
sub('src/microlink.c',[('esp_err_t microlink_get_peer_info(const microlink_t *ml, int index, microlink_peer_info_t *info) {\n',
  'esp_err_t microlink_get_route(const microlink_t *ml, int index, uint32_t *net, uint8_t *len, uint32_t *via) {\n'
  '    for (int i = 0; ml && i < ml->peer_count; i++) for (int k = 0; k < ML_ACCEPT_ROUTES; k++) {\n'
  '        const ml_peer_t *p = &ml->peers[i];\n'
  '        if (!p->active || !p->accept[k].len || index-- > 0) continue;\n'
  '        *net = p->accept[k].net; *len = p->accept[k].len; *via = p->vpn_ip; return ESP_OK;\n    }\n    return ESP_ERR_NOT_FOUND;\n}\n'
  'uint32_t microlink_route_via(microlink_t *ml, uint32_t ip) { return ml ? ml_wg_mgr_via(ml, ip) : 0; }\n\n'
  'esp_err_t microlink_get_peer_info(const microlink_t *ml, int index, microlink_peer_info_t *info) {\n')])
sub('src/ml_coord.c',[('        /* Online is the control plane\'s own liveness view. A full peer record\n',
  '        /* cyberdeck: subnet routes. Without --accept-routes Tailscale ignores them; we use the private ones. */\n'
  '        int accepted = 0; cJSON *net;\n'
  '        cJSON_ArrayForEach(net, cJSON_GetObjectItem(peer, "AllowedIPs")) {\n'
  '            ml_accept_t r;\n'
  '            if (!cJSON_IsString(net) || !ml_accept_parse(net->valuestring, &r)) continue;\n'
  '            if (accepted < ML_ACCEPT_ROUTES) update->accept[accepted++] = r;\n'
  '            else ESP_LOGW(TAG, "Too many subnet routes, one is not used");\n        }\n\n'
  '        /* Online is the control plane\'s own liveness view. A full peer record\n')])
S='''/* cyberdeck: gives the accepted subnet routes of a device to WireGuard. */
static void wg_peer_sync_routes(microlink_t *ml, ml_peer_t *p) {
    if (p->wg_peer_index < 0 || !ml->wg_netif) return;
    ip_addr_t ip[ML_ACCEPT_ROUTES], mask[ML_ACCEPT_ROUTES]; int n = 0;
    memset(ip, 0, sizeof(ip)); memset(mask, 0, sizeof(mask));
    for (int i = 0; i < ML_ACCEPT_ROUTES; i++) if (p->accept[i].len) {
        IP_SET_TYPE_VAL(ip[n], IPADDR_TYPE_V4); IP_SET_TYPE_VAL(mask[n], IPADDR_TYPE_V4);
        ip4_addr_set_u32(ip_2_ip4(&ip[n]), htonl(p->accept[i].net)); ip4_addr_set_u32(ip_2_ip4(&mask[n]), htonl(ml_accept_mask(p->accept[i].len))); n++;
    }
    if (wireguardif_set_routes((struct netif *)ml->wg_netif, (u8_t)p->wg_peer_index, ip, mask, n) != ERR_OK) ESP_LOGW(TAG, "Could not set the routes of %s", p->hostname);
    else if (n) ESP_LOGI(TAG, "%d subnet route(s) through %s", n, p->hostname);
}
uint32_t ml_wg_mgr_via(microlink_t *ml, uint32_t ip) {
    uint32_t via = 0; int best = 0;
    for (int i = 0; i < ml->peer_count && i < ML_MAX_PEERS; i++) {
        const ml_peer_t *p = &ml->peers[i];
        if (!p->active) continue;
        if (p->vpn_ip == ip) return ip;
        for (int k = 0; k < ML_ACCEPT_ROUTES; k++) if (p->accept[k].len > best && ml_accept_has(&p->accept[k], ip)) { best = p->accept[k].len; via = p->vpn_ip; }
    }
    return via;
}

/* Tailnet packet filter hooks (run on the RX task / tcpip_thread). */
'''
sub('src/ml_wg_mgr.c',[
 ('/* Tailnet packet filter hooks (run on the RX task / tcpip_thread). */\n',S),
 ('            wg_peer_sync_ip6(ml, e);\n','            wg_peer_sync_ip6(ml, e);\n            if (memcmp(e->accept, update->accept, sizeof(e->accept)) != 0) { memcpy(e->accept, update->accept, sizeof(e->accept)); wg_peer_sync_routes(ml, e); }\n'),
 ('    p->ip6_installed = false;\n    memcpy(p->public_key,','    p->ip6_installed = false;\n    memcpy(p->accept, update->accept, sizeof(p->accept));\n    memcpy(p->public_key,'),
 ('            wg_peer_sync_ip6(ml, p);\n','            wg_peer_sync_ip6(ml, p);\n            wg_peer_sync_routes(ml, p);\n'),
 ('        re->online_valid = true;\n','        re->online_valid = true;\n        memcpy(re->accept, p->accept, sizeof(re->accept));\n')])
sub('src/ml_tcp.c',[
 ('    tcp_request_handshake(ml, dest_ip);\n\n    /* Wait for WG tunnel','    uint32_t via = ml_wg_mgr_via(ml, dest_ip); if (!via) via = dest_ip;   /* cyberdeck: a subnet router leads to dest_ip */\n    tcp_request_handshake(ml, via);\n\n    /* Wait for WG tunnel'),
 ('    bool tunnel_up = ml_wg_mgr_peer_is_up(ml, dest_ip);','    bool tunnel_up = ml_wg_mgr_peer_is_up(ml, via);'),
 ('        tunnel_up = ml_wg_mgr_peer_is_up(ml, dest_ip);\n\n','        tunnel_up = ml_wg_mgr_peer_is_up(ml, via);\n\n'),
 ('                     (unsigned long)wait_ms);\n            tcp_request_handshake(ml, dest_ip);','                     (unsigned long)wait_ms);\n            tcp_request_handshake(ml, via);'),
 ('after re-triggering WG handshake...");\n            tcp_request_handshake(ml, dest_ip);','after re-triggering WG handshake...");\n            tcp_request_handshake(ml, via);')])
