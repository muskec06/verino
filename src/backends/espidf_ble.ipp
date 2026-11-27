// vr::ble on ESP-IDF's NimBLE (decision D-055), included by verino_ble.h only. Apache-2.0.
// The same code on hardware (the chip's BLE controller) and in the simulator, where sdkconfig turns the
// controller off and NimBLE's UART transport carries HCI to Simora's controller model on UART1.
#pragma once
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "nvs_flash.h"

namespace verino::ble {
namespace detail_esp {

// Nordic UART Service, UUIDs in NimBLE's byte order (little-endian)
inline const ble_uuid128_t kSvc = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3,
                                                   0xb5, 0x01, 0x00, 0x40, 0x6e);
inline const ble_uuid128_t kRx = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3,
                                                  0xb5, 0x02, 0x00, 0x40, 0x6e);
inline const ble_uuid128_t kTx = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3,
                                                  0xb5, 0x03, 0x00, 0x40, 0x6e);

inline bool g_started = false;
inline volatile bool g_connected = false, g_subscribed = false;
inline uint16_t g_conn = BLE_HS_CONN_HANDLE_NONE, g_tx_handle = 0, g_mtu = 23;
inline uint8_t g_addr_type = 0;
inline char g_name[32] = "";
inline detail::Ring g_rx;
inline ChangeCallback g_cb = nullptr;

inline int access(uint16_t, uint16_t, ble_gatt_access_ctxt* ctxt, void*) {
  if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
    uint8_t buf[256];
    uint16_t n = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &n) == 0) g_rx.put(buf, n);
    return 0;
  }
  return BLE_ATT_ERR_UNLIKELY;
}

// The GATT table, filled at begin(): NimBLE's structs have more fields than the table needs.
inline ble_gatt_chr_def g_chrs[3];
inline ble_gatt_svc_def g_svcs[2];
inline void build_table() {
  memset(g_chrs, 0, sizeof(g_chrs));
  memset(g_svcs, 0, sizeof(g_svcs));
  g_chrs[0].uuid = &kRx.u;
  g_chrs[0].access_cb = access;
  g_chrs[0].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP;
  g_chrs[1].uuid = &kTx.u;
  g_chrs[1].access_cb = access;
  g_chrs[1].flags = BLE_GATT_CHR_F_NOTIFY;
  g_chrs[1].val_handle = &g_tx_handle;
  g_svcs[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
  g_svcs[0].uuid = &kSvc.u;
  g_svcs[0].characteristics = g_chrs;
}

inline void advertise();

inline int on_gap(ble_gap_event* e, void*) {
  switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
      if (e->connect.status == 0) {
        g_conn = e->connect.conn_handle;
        g_mtu = 23;
        g_connected = true;
        log::info("ble: connected");
        if (g_cb) g_cb(true);
      } else {
        advertise();
      }
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      g_conn = BLE_HS_CONN_HANDLE_NONE;
      g_connected = false;
      g_subscribed = false;
      log::info("ble: disconnected (reason 0x%x)", unsigned(e->disconnect.reason));
      if (g_cb) g_cb(false);
      advertise();
      break;
    case BLE_GAP_EVENT_SUBSCRIBE:
      if (e->subscribe.attr_handle == g_tx_handle) g_subscribed = e->subscribe.cur_notify;
      break;
    case BLE_GAP_EVENT_MTU:
      g_mtu = e->mtu.value;
      break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
      advertise();
      break;
    default:
      break;
  }
  return 0;
}

inline void advertise() {
  ble_hs_adv_fields f = {};
  f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  f.name = reinterpret_cast<const uint8_t*>(g_name);
  f.name_len = uint8_t(strlen(g_name));
  f.name_is_complete = 1;
  ble_gap_adv_set_fields(&f);
  ble_hs_adv_fields rsp = {};   // the service UUID in the scan response: phone apps filter on it
  rsp.uuids128 = &kSvc;
  rsp.num_uuids128 = 1;
  rsp.uuids128_is_complete = 1;
  ble_gap_adv_rsp_set_fields(&rsp);
  ble_gap_adv_params p = {};
  p.conn_mode = BLE_GAP_CONN_MODE_UND;
  p.disc_mode = BLE_GAP_DISC_MODE_GEN;
  ble_gap_adv_start(g_addr_type, nullptr, BLE_HS_FOREVER, &p, on_gap, nullptr);
}

inline void on_sync() {
  ble_hs_util_ensure_addr(0);
  ble_hs_id_infer_auto(0, &g_addr_type);
  uint8_t a[6] = {};
  ble_hs_id_copy_addr(g_addr_type, a, nullptr);
  log::info("ble: advertising \"%s\" as %02x:%02x:%02x:%02x:%02x:%02x", g_name, a[5], a[4], a[3], a[2], a[1], a[0]);
  advertise();
}

inline void host_task(void*) {
  nimble_port_run();   // returns only after nimble_port_stop()
  nimble_port_freertos_deinit();
}

}  // namespace detail_esp

inline Err begin(const char* name) {
  using namespace detail_esp;
  if (g_started) return Err::Busy;
  if (!name || !*name) return Err::Invalid;
  strncpy(g_name, name, sizeof(g_name) - 1);
  esp_err_t e = nvs_flash_init();   // NimBLE keeps bonding data in NVS
  if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  if (nimble_port_init() != ESP_OK) {
    log::error("ble: NimBLE did not start (controller)");
    return Err::Invalid;
  }
  ble_hs_cfg.sync_cb = on_sync;
  ble_svc_gap_init();
  ble_svc_gatt_init();
  build_table();
  if (ble_gatts_count_cfg(g_svcs) != 0 || ble_gatts_add_svcs(g_svcs) != 0) return Err::Invalid;
  ble_svc_gap_device_name_set(g_name);
  nimble_port_freertos_init(host_task);
  g_started = true;
  return Err::Ok;
}

inline bool connected() { return detail_esp::g_connected; }

inline size_t write(const void* data, size_t n) {
  using namespace detail_esp;
  if (!g_connected || !g_subscribed) return 0;
  const size_t piece = g_mtu > 3 ? size_t(g_mtu - 3) : 20;
  size_t done = 0;
  const uint8_t* p = static_cast<const uint8_t*>(data);
  while (done < n) {
    const size_t k = n - done < piece ? n - done : piece;
    os_mbuf* om = ble_hs_mbuf_from_flat(p + done, uint16_t(k));
    if (!om) break;
    int rc = ble_gatts_notify_custom(g_conn, g_tx_handle, om);
    for (int tries = 0; rc == BLE_HS_ENOMEM && tries < 50; ++tries) {   // the controller's buffers are full
      vTaskDelay(pdMS_TO_TICKS(5));
      om = ble_hs_mbuf_from_flat(p + done, uint16_t(k));
      rc = om ? ble_gatts_notify_custom(g_conn, g_tx_handle, om) : BLE_HS_ENOMEM;
    }
    if (rc != 0) break;
    done += k;
  }
  return done;
}

inline size_t read(void* buf, size_t n) { return detail_esp::g_rx.get(static_cast<uint8_t*>(buf), n); }
inline size_t available() { return detail_esp::g_rx.size(); }
inline void on_change(ChangeCallback cb) { detail_esp::g_cb = cb; }

}  // namespace verino::ble
