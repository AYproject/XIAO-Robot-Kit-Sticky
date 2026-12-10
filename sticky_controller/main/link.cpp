#include "link.h"

#include <atomic>
#include <cstring>

#include "esp_log.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "robot_protocol.h"

namespace {
constexpr char Tag[] = "robot_link";
constexpr char Target[] = CONFIG_STICKY_ROBOT_NAME;
const ble_uuid128_t Service = BLE_UUID128_INIT(ROBOT_SERVICE_UUID);
const ble_uuid128_t Value = BLE_UUID128_INIT(ROBOT_VALUE_UUID);
const ble_uuid16_t Cccd = BLE_UUID16_INIT(0x2902);
std::atomic<uint32_t> ready_endpoint{0};
uint16_t connection = BLE_HS_CONN_HANDLE_NONE;
uint16_t value_handle, service_start, service_end, cccd_handle;
uint8_t address_type;
ble_addr_t named_address;
bool found_name, connecting, negotiating, incompatible;
ble_npl_callout timer;

int gap_event(ble_gap_event *event, void *);

void schedule_scan(int milliseconds)
{
    ble_npl_callout_reset(&timer, ble_npl_time_ms_to_ticks32(milliseconds));
}

void reject_peer()
{
    incompatible = true;
    negotiating = false;
    controller_link(LinkState::UpdateRobot);
    ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
}

void timer_event(ble_npl_event *)
{
    if (connection != BLE_HS_CONN_HANDLE_NONE) {
        if (negotiating) reject_peer();
        return;
    }
    if (connecting || ble_gap_disc_active()) return;
    found_name = false;
    ble_gap_disc_params scan{};
    scan.passive = 0;
    scan.filter_duplicates = 0;
    const int rc = ble_gap_disc(address_type, 5000, &scan, gap_event, nullptr);
    if (rc) schedule_scan(800);
}

int subscribed(uint16_t conn, const ble_gatt_error *error, ble_gatt_attr *, void *)
{
    if (conn != connection) return 0;
    if (error->status || ble_gattc_write_no_rsp_flat(conn, value_handle, ROBOT_HELLO, sizeof(ROBOT_HELLO) - 1)) {
        reject_peer();
    }
    return 0;
}

int descriptor(uint16_t conn, const ble_gatt_error *error, uint16_t, const ble_gatt_dsc *desc, void *)
{
    if (conn != connection) return 0;
    if (error->status == 0) {
        if (ble_uuid_cmp(&desc->uuid.u, &Cccd.u) == 0) cccd_handle = desc->handle;
        return 0;
    }
    const uint8_t notify[] = {1, 0};
    if (error->status != BLE_HS_EDONE || !cccd_handle ||
        ble_gattc_write_flat(conn, cccd_handle, notify, sizeof(notify), subscribed, nullptr)) {
        reject_peer();
    }
    return 0;
}

int characteristic(uint16_t conn, const ble_gatt_error *error, const ble_gatt_chr *chr, void *)
{
    if (conn != connection) return 0;
    if (error->status == 0) {
        constexpr uint8_t required = BLE_GATT_CHR_PROP_WRITE_NO_RSP | BLE_GATT_CHR_PROP_NOTIFY;
        if ((chr->properties & required) == required) value_handle = chr->val_handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE || !value_handle || value_handle >= service_end ||
        ble_gattc_disc_all_dscs(conn, value_handle, service_end, descriptor, nullptr)) {
        reject_peer();
    }
    return 0;
}

int service(uint16_t conn, const ble_gatt_error *error, const ble_gatt_svc *svc, void *)
{
    if (conn != connection) return 0;
    if (error->status == 0) {
        service_start = svc->start_handle;
        service_end = svc->end_handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE || !service_start ||
        ble_gattc_disc_chrs_by_uuid(conn, service_start, service_end, &Value.u, characteristic, nullptr)) {
        reject_peer();
    }
    return 0;
}

void scan_result(const ble_gap_disc_desc &result)
{
    if (connecting || connection != BLE_HS_CONN_HANDLE_NONE) return;
    ble_hs_adv_fields fields{};
    if (ble_hs_adv_parse_fields(&fields, result.data, result.length_data)) return;
    if (fields.name_is_complete && fields.name_len == sizeof(Target) - 1 &&
        !std::memcmp(fields.name, Target, sizeof(Target) - 1)) {
        found_name = true;
        named_address = result.addr;
    }
    if (!found_name || result.addr.type != named_address.type ||
        std::memcmp(result.addr.val, named_address.val, sizeof(result.addr.val))) return;
    for (int i = 0; i < fields.num_uuids128; ++i) {
        if (ble_uuid_cmp(&fields.uuids128[i].u, &Service.u) != 0) continue;
        connecting = true;
        if (ble_gap_disc_cancel()) {
            connecting = false;
            return;
        }
        ble_gap_conn_params params{};
        params.scan_itvl = 0x10;
        params.scan_window = 0x10;
        params.itvl_min = 16;
        params.itvl_max = 32;
        params.supervision_timeout = 100;
        params.max_ce_len = 0x300;
        if (ble_gap_connect(address_type, &named_address, 3000, &params, gap_event, nullptr)) {
            connecting = false;
            schedule_scan(800);
        } else {
            controller_link(LinkState::Connecting);
        }
        return;
    }
}

int gap_event(ble_gap_event *event, void *)
{
    switch (event->type) {
    case BLE_GAP_EVENT_DISC: scan_result(event->disc); break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (!connecting) schedule_scan(500);
        break;
    case BLE_GAP_EVENT_CONNECT:
        connecting = false;
        if (event->connect.status) {
            controller_link(LinkState::Searching);
            schedule_scan(800);
            break;
        }
        connection = event->connect.conn_handle;
        value_handle = service_start = service_end = cccd_handle = 0;
        incompatible = false;
        negotiating = true;
        schedule_scan(2500);
        if (ble_gattc_disc_svc_by_uuid(connection, &Service.u, service, nullptr)) reject_peer();
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        ready_endpoint.store(0);
        connection = BLE_HS_CONN_HANDLE_NONE;
        negotiating = false;
        if (!incompatible) controller_link(LinkState::Searching);
        schedule_scan(incompatible ? 5000 : 600);
        break;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        auto &rx = event->notify_rx;
        char frame[ROBOT_FRAME_SIZE]{};
        uint16_t actual = 0;
        if (rx.conn_handle != connection || rx.attr_handle != value_handle ||
            ble_hs_mbuf_to_flat(rx.om, frame, sizeof(frame) - 1, &actual) || !actual) break;
        if (negotiating && std::strcmp(frame, ROBOT_VERSION) == 0) {
            negotiating = false;
            ready_endpoint.store((uint32_t(connection) << 16) | value_handle);
            controller_link(LinkState::Connected);
            ESP_LOGI(Tag, "Connected to %s (robot protocol V1)", Target);
        } else if (negotiating && std::strncmp(frame, "ERR|UNKNOWN|", 12) == 0) {
            reject_peer();
        } else if (ready_endpoint.load()) {
            controller_reply(frame);
        }
        break;
    }
    default: break;
    }
    return 0;
}

void host_sync()
{
    if (ble_hs_util_ensure_addr(0) || ble_hs_id_infer_auto(0, &address_type)) return;
    ESP_LOGI(Tag, "Looking for %s", Target);
    schedule_scan(100);
}

void reset(int)
{
    ready_endpoint.store(0);
    connection = BLE_HS_CONN_HANDLE_NONE;
    connecting = negotiating = incompatible = false;
    ble_npl_callout_stop(&timer);
    controller_link(LinkState::Searching);
}

void host_task(void *)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}
} // namespace

esp_err_t link_init()
{
    const esp_err_t error = nimble_port_init();
    if (error != ESP_OK) return error;
    ble_npl_callout_init(&timer, nimble_port_get_dflt_eventq(), timer_event, nullptr);
    ble_hs_cfg.sync_cb = host_sync;
    ble_hs_cfg.reset_cb = reset;
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

bool link_send(const char *frame)
{
    const uint32_t endpoint = ready_endpoint.load();
    return endpoint && !ble_gattc_write_no_rsp_flat(endpoint >> 16, endpoint & 0xffff,
                                                    frame, std::strlen(frame));
}

void link_drop()
{
    const uint32_t endpoint = ready_endpoint.exchange(0);
    if (endpoint) {
        controller_link(LinkState::Searching);
        ble_gap_terminate(endpoint >> 16, BLE_ERR_REM_USER_CONN_TERM);
    }
}
