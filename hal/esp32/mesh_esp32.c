// mesh_esp32.c — ESP-NOW classroom sync ("Follow the Sheikh").
//
// A leader broadcasts its reading position; every follower in radio range
// converges on it. ESP-NOW is connectionless (no AP, no router, no pairing): we
// send to the broadcast address on a FIXED channel so any device that entered
// circle mode hears it. The leader asserts an idempotent QnSyncMsg on change and
// as a ~1s heartbeat; followers keep the highest seq and drop the rest, so a
// late joiner or a dropped packet self-heals on the next beacon.
//
// Coexistence note: ESP-NOW shares the one radio with Wi-Fi STA. Circle mode is a
// distinct mode — we bring Wi-Fi up in STA (not connected) and pin the channel to
// CIRCLE_CHANNEL, so it doesn't run alongside the OTA/provisioning Wi-Fi windows.
#include "hal.h"

#include "esp_now.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "MESH";

// All participants must agree; 2.4GHz ch.6 is a common, well-separated default.
#define CIRCLE_CHANNEL 6

static const uint8_t BCAST[ESP_NOW_ETH_ALEN] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
};

static bool     s_up = false;
static volatile bool s_have = false;   // an unconsumed message is waiting
static QnSyncMsg s_latest;             // newest accepted message
static uint32_t s_seen_seq = 0;        // highest seq accepted so far

// ESP-NOW recv callback (IDF 5.x signature). Runs on the Wi-Fi task, so keep it
// to a validate-and-copy; the scene drains it via hal_mesh_poll() on its thread.
static void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    (void)info;
    if (len != (int)sizeof(QnSyncMsg)) return;
    QnSyncMsg m;
    memcpy(&m, data, sizeof m);
    if (m.magic != QN_SYNC_MAGIC || m.version != QN_SYNC_VERSION) return;
    if (m.seq <= s_seen_seq) return;   // stale / duplicate / out-of-order
    s_seen_seq = m.seq;
    s_latest = m;
    s_have = true;
}

void hal_mesh_start(void)
{
    if (s_up) return;

    // Wi-Fi must be initialised and started for ESP-NOW to transmit. These are
    // idempotent-ish; ESP_ERR_*_STATE just means a prior module already did it.
    nvs_flash_init();
    esp_netif_init();
    esp_event_loop_create_default();

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&wc);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_start();
    // Pin the channel so every circle device shares it (STA isn't associated,
    // so we're free to choose). Must be after esp_wifi_start().
    esp_wifi_set_channel(CIRCLE_CHANNEL, WIFI_SECOND_CHAN_NONE);

    if (esp_now_init() != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_init failed");
        return;
    }
    esp_now_register_recv_cb(on_recv);

    esp_now_peer_info_t peer = {0};
    memcpy(peer.peer_addr, BCAST, ESP_NOW_ETH_ALEN);
    peer.channel = CIRCLE_CHANNEL;
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;              // broadcast is unencrypted by design
    esp_now_add_peer(&peer);

    s_up = true;
    s_have = false;
    s_seen_seq = 0;
    ESP_LOGI(TAG, "classroom sync up on ch%d", CIRCLE_CHANNEL);
}

void hal_mesh_stop(void)
{
    if (!s_up) return;
    esp_now_unregister_recv_cb();
    esp_now_del_peer(BCAST);
    esp_now_deinit();
    // Leave Wi-Fi initialised but stopped; the OTA path re-drives it as needed.
    esp_wifi_stop();
    s_up = false;
    s_have = false;
}

void hal_mesh_broadcast(const QnSyncMsg *m)
{
    if (!s_up || !m) return;
    esp_now_send(BCAST, (const uint8_t *)m, sizeof *m);
}

bool hal_mesh_poll(QnSyncMsg *out)
{
    if (!s_up || !s_have) return false;
    s_have = false;
    if (out) *out = s_latest;
    return true;
}
