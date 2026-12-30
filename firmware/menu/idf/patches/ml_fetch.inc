    /* cyberdeck: part of do_fetch_peers(). Every piece is filtered as it arrives (ml_slim.h). */
    slim_mem("reading the device list");
    uint8_t *resp_buf = NULL; size_t json_total = 0, h2_total = 0;
    {
        ml_slim_t slim = {0}; ml_slim_h2_t h2 = {0}; slim_first_t first = {.s = &slim};
        size_t total = 0, window = 0; bool ok = true;
        uint8_t *piece = ml_psram_malloc(4096);              /* Noise frames of Tailscale are at most 4 KB */
        if (!piece) { slim_mem("no memory for one piece"); return -1; }
        coord_set_rcv_timeout(ml, 60000);
        while (!first.buf && !h2.ended) {
            int n = noise_recv(ml, noise, piece, 4096);
            if (n <= 0) { ESP_LOGE(TAG, "Device list: receiving stopped after %u bytes (errno %d)", (unsigned)total, errno); ok = false; break; }
            total += n; window += n;
            if (!slim_h2_feed(&h2, 3, piece, n, &slim, slim_first, &first)) {
                ESP_LOGE(TAG, "Device list: cannot read it (after %u bytes, kept %u of a message of %u)", (unsigned)total, (unsigned)slim.len, (unsigned)slim.raw);
                slim_mem("device list failed"); ok = false; break;
            }
            if (window >= 16384 && !h2.ended) {              /* tell the server that it can send more */
                uint8_t wu[26]; int k = ml_h2_build_window_update(wu, 13, 0, window); k += ml_h2_build_window_update(wu + k, 13, 3, window);
                noise_send(ml, noise, wu, k); window = 0;
            }
        }
        coord_set_rcv_timeout(ml, 5000);
        free(piece); slim_free(&slim);
        if (window) { uint8_t wu[13]; int k = ml_h2_build_window_update(wu, 13, 0, window); noise_send(ml, noise, wu, k); }
        if (!ok || !first.buf) { if (ok) ESP_LOGE(TAG, "Device list: the answer was empty (%u bytes)", (unsigned)total); free(first.buf); return -1; }
        resp_buf = (uint8_t *)first.buf; json_total = first.len; h2_total = total;
        ESP_LOGI(TAG, "Device list: %u bytes received, %u kept", (unsigned)total, (unsigned)json_total);
        slim_mem("device list read");
    }

