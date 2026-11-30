#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_event.h>
// Without this the core frees the BLE controller's RAM at boot (it assumes
// BLE is unused unless a BLE library says otherwise) and pairing cannot start.
#include "esp32-hal-alloc-ble-mem.h"
#include <network_provisioning/manager.h>
#include <network_provisioning/scheme_ble.h>
#include "provision.h"
#include "secrets.h"     // may override PAIR_POP
#include "config.h"

// Same service UUID as the core's WiFiProv, which the app is known to accept.
static uint8_t SERVICE_UUID[16] = {
  0xb4, 0xdf, 0x5a, 0x1c, 0x3f, 0x6b, 0xf4, 0xbf,
  0xea, 0x4a, 0x82, 0x03, 0x04, 0x90, 0x1a, 0x02,
};

// Set from the provisioning manager's task, consumed in loop().
static volatile bool evConnected = false;
static volatile bool evBadCreds  = false;
static volatile bool evEnded     = false;

static bool     active = false;
static bool     cancelled = false;
static uint32_t startedAt, timeoutMs, connectedAt;

static void onProvEvent(void *, esp_event_base_t, int32_t id, void *data) {
  switch (id) {
    case NETWORK_PROV_WIFI_CRED_RECV:
      Serial.printf("pair: phone sent network \"%s\"\n",
                    (const char *)((wifi_sta_config_t *)data)->ssid);
      break;
    case NETWORK_PROV_WIFI_CRED_FAIL: {
      auto r = *(network_prov_wifi_sta_fail_reason_t *)data;
      Serial.printf("pair: could not join (%s), phone may retry\n",
                    r == NETWORK_PROV_WIFI_STA_AUTH_ERROR ? "wrong password"
                                                          : "network not found");
      // Lets the phone send corrected credentials without restarting pairing.
      network_prov_mgr_reset_wifi_sm_state_on_failure();
      evBadCreds = true;
      break;
    }
    case NETWORK_PROV_WIFI_CRED_SUCCESS: evConnected = true; break;
    case NETWORK_PROV_END:               evEnded = true;     break;
  }
}

bool pairStart(uint32_t timeout) {
  if (active) return true;

  static bool handlerRegistered = false;
  if (!handlerRegistered) {
    if (esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID,
                                   onProvEvent, nullptr) != ESP_OK) return false;
    handlerRegistered = true;
  }

  // The manager drives the WiFi driver itself; stop any reconnect attempts to
  // the old network so they do not fight it. Keeps the saved credentials.
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);

  network_prov_mgr_config_t cfg = {};
  cfg.scheme = network_prov_scheme_ble;
  // NONE, not FREE_BTDM: freeing BLE memory is permanent until reboot, and
  // pairing must be repeatable.
  network_prov_event_handler_t none = NETWORK_PROV_EVENT_HANDLER_NONE;
  cfg.scheme_event_handler = none;
  cfg.app_event_handler = none;
  if (network_prov_mgr_init(cfg) != ESP_OK) {
    Serial.println("pair: provisioning manager init failed");
    return false;
  }
  network_prov_scheme_ble_set_service_uuid(SERVICE_UUID);

  evConnected = evBadCreds = evEnded = false;
  cancelled = false;
  connectedAt = 0;
  if (network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_1, PAIR_POP,
                                          PAIR_NAME, nullptr) != ESP_OK) {
    Serial.println("pair: could not start BLE");
    network_prov_mgr_deinit();
    return false;
  }
  active = true;
  startedAt = millis();
  timeoutMs = timeout;
  Serial.printf("pair: advertising as %s for %u s (proof of possession: %s)\n",
                PAIR_NAME, (unsigned)(timeout / 1000), PAIR_POP);
  return true;
}

void pairStop() {
  if (active) cancelled = true;
}

bool pairActive() { return active; }

PairEvent pairPoll() {
  if (!active) return PAIR_NONE;

  if (evBadCreds) { evBadCreds = false; return PAIR_BAD_CREDS; }

  // On success the manager stops itself (emitting END) after a short grace
  // period in which the app reads the result. Tearing down before that makes
  // the app report a failure, so wait for END - but not forever.
  uint32_t now = millis();
  if (evConnected && !connectedAt) connectedAt = now ? now : 1;
  bool settled  = evEnded || (connectedAt && now - connectedAt > 5000);
  bool timedOut = !evConnected && now - startedAt > timeoutMs;
  if (!settled && !timedOut && !cancelled) return PAIR_NONE;

  bool ok = evConnected;
  network_prov_mgr_deinit();          // stops BLE if still advertising
  active = false;
  WiFi.setAutoReconnect(true);
  Serial.println(ok ? "pair: done, on WiFi" : "pair: stopped, no new network");
  return ok ? PAIR_CONNECTED : PAIR_STOPPED;
}
