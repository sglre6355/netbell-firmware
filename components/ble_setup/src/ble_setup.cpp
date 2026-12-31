#include "ble_setup.h"

#include <esp_log.h>
#include <host/ble_hs.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "api.h"
#include "files/file_store.h"
#include "improv.h"
#include "message.h"
#include "updater.h"
#include "wifi.h"
#include "worker.h"

namespace netbell {
namespace {

const char *const TAG = "ble_setup";

constexpr int kAdvertisement = 1;  // Matter has number 0

constexpr int kStackSize = 5 * 1024;
constexpr int kPriority = 4;
constexpr std::size_t kMaxWaitingJobs = 32;

constexpr int kMaxValueSize = 512;  // the limit of BLE
constexpr int kNotificationOverhead = 3;
constexpr int kRetryMs = 20;
constexpr int kMaxRetries = 250;  // 5 seconds
constexpr int kSpareBuffers = 8;  // the BLE stack needs some itself

// The values of the characteristics for the firmware and for the files
constexpr char kUploadStart = 0;
constexpr char kUploadData = 1;
constexpr int kUploadRefused = 0x80;  // the first error code that applications may use
constexpr char kFace = 1;
constexpr char kSound = 2;

// The BLE stack stores the bytes the other way round.
consteval ble_uuid128_t uuid(std::string_view text) {
    ble_uuid128_t result = {{BLE_UUID_TYPE_128}, {}};
    int digit = 32;
    for (const char c : text) {
        if (c == '-') continue;
        --digit;
        result.value[digit / 2] |= (c <= '9' ? c - '0' : c - 'a' + 10) << (digit % 2 * 4);
    }
    return result;
}

constexpr ble_uuid128_t kImprovService = uuid("00467768-6228-2272-4663-277478268000");
constexpr ble_uuid128_t kImprovState = uuid("00467768-6228-2272-4663-277478268001");
constexpr ble_uuid128_t kImprovError = uuid("00467768-6228-2272-4663-277478268002");
constexpr ble_uuid128_t kImprovCommand = uuid("00467768-6228-2272-4663-277478268003");
constexpr ble_uuid128_t kImprovResult = uuid("00467768-6228-2272-4663-277478268004");
constexpr ble_uuid128_t kImprovCapabilities = uuid("00467768-6228-2272-4663-277478268005");
constexpr ble_uuid16_t kImprovServiceData = {{BLE_UUID_TYPE_16}, 0x4677};

constexpr ble_uuid128_t kService = uuid("185150d3-2c53-49ed-ae23-064a5d3f1760");
constexpr ble_uuid128_t kRequest = uuid("185150d3-2c53-49ed-ae23-064a5d3f1761");
constexpr ble_uuid128_t kResponse = uuid("185150d3-2c53-49ed-ae23-064a5d3f1762");
constexpr ble_uuid128_t kFirmware = uuid("185150d3-2c53-49ed-ae23-064a5d3f1763");
constexpr ble_uuid128_t kFile = uuid("185150d3-2c53-49ed-ae23-064a5d3f1764");

ble_gatt_svc_def service(const ble_uuid128_t &uuid, const ble_gatt_chr_def *characteristics) {
    ble_gatt_svc_def service = {};
    service.type = BLE_GATT_SVC_TYPE_PRIMARY;
    service.uuid = &uuid.u;
    service.characteristics = characteristics;
    return service;
}

bool check(const char *step, int error) {
    if (error != 0) ESP_LOGE(TAG, "%s: error %d", step, error);
    return error == 0;
}

os_mbuf *encode(const ble_hs_adv_fields &fields) {
    os_mbuf *data = os_msys_get_pkthdr(BLE_HS_ADV_MAX_SZ, 0);
    if (data) check("advertisement", ble_hs_adv_set_fields_mbuf(&fields, data));
    return data;
}

}  // namespace

// Calls come from three sides: the core's task tells about setup mode, the task of the BLE stack about
// what clients do, and Wi-Fi about its result. Everything that takes time is a job for a task of its own.
class BleSetup::Impl {
public:
    Impl(CoreTask &core, Wifi &wifi, Updater &updater, FileStore &files)
        : core_(core),
          wifi_(wifi),
          updater_(updater),
          files_(files),
          improv_({.notify = [this](Improv::Value value) { ble_gatts_chr_updated(handle_of(value)); },
                   .device_info = [this] { return device_info(); },
                   .connect = [this](const auto &ssid, const auto &password, auto attempt) {
                       connect_wifi(ssid, password, attempt);
                   }}) {}

    const std::vector<ble_gatt_svc_def> &services() const { return services_; }

    void update(const View &view) {
        if (view.setup_mode == open_) return;
        open_ = view.setup_mode;
        if (view.setup_mode) {
            worker_.post([this, name = "netbell-" + view.settings.identifier] { open(name); });
        } else {
            worker_.post([this] { close(); });
        }
    }

private:
    // --- What clients do, in the task of the BLE stack ---

    template <auto kRead>
    static int read(std::uint16_t connection, std::uint16_t, ble_gatt_access_ctxt *context, void *self) {
        Impl &impl = *static_cast<Impl *>(self);
        // Without a connection, the stack itself reads the value for a notification.
        if (connection != BLE_HS_CONN_HANDLE_NONE && !impl.allow_access()) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
        const std::string value = (impl.*kRead)();
        return os_mbuf_append(context->om, value.data(), value.size()) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    template <auto kWrite>
    static int write(std::uint16_t connection, std::uint16_t, ble_gatt_access_ctxt *context, void *self) {
        Impl &impl = *static_cast<Impl *>(self);
        if (!impl.allow_access()) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
        std::string value(OS_MBUF_PKTLEN(context->om), '\0');
        ble_hs_mbuf_to_flat(context->om, value.data(), value.size(), nullptr);
        return (impl.*kWrite)(connection, value);
    }

    bool allow_access() {
        if (!open_) return false;
        core_.post([](Core &core) { core.report_activity(); });
        return true;
    }

    std::string improv_state() { return improv_.read(Improv::Value::State); }
    std::string improv_error() { return improv_.read(Improv::Value::Error); }
    std::string improv_result() { return improv_.read(Improv::Value::Result); }
    std::string improv_capabilities() { return {static_cast<char>(Improv::kCapabilities)}; }
    std::string no_value() { return {}; }  // responses only go out as notifications

    int improv_command(std::uint16_t connection, const std::string &piece) {
        return hand_over([this, connection, piece] {
            if (improv_client_ != connection) improv_.reset();
            improv_client_ = connection;
            improv_.write(piece);
        });
    }

    int request(std::uint16_t connection, const std::string &piece) {
        return hand_over([this, connection, piece] {
            const auto message = clients_[connection].add(piece);
            if (message) respond(connection, core_.ask([&](Core &core) { return answer(core, *message); }));
        });
    }

    // Not a job, so that the client learns whether it worked and sends no faster than the flash can write.
    int firmware(std::uint16_t connection, const std::string &value) {
        const std::string_view content = std::string_view(value).substr(std::min<std::size_t>(1, value.size()));
        bool accepted = false;
        // start_image replaces an unfinished image. Only its sender may do that.
        if (firmware_client_ != BLE_HS_CONN_HANDLE_NONE && connection != firmware_client_) return kUploadRefused;
        if (value.starts_with(kUploadData)) {
            accepted = connection == firmware_client_ && updater_.add_to_image(content);
        } else if (value.starts_with(kUploadStart) && content.size() == sizeof(std::uint32_t)) {
            accepted = updater_.start_image(to_size(content));
            if (accepted) {
                firmware_client_ = connection;
                request_short_intervals(connection);
            }
        }
        if (!accepted && connection == firmware_client_) drop_firmware();
        return accepted ? 0 : kUploadRefused;
    }

    void drop_firmware() {
        updater_.drop_image();
        firmware_client_ = BLE_HS_CONN_HANDLE_NONE;
    }

    // The same for a face or a sound
    int file(std::uint16_t connection, const std::string &value) {
        const std::string_view content = std::string_view(value).substr(std::min<std::size_t>(1, value.size()));
        bool accepted = false;
        if (value.starts_with(kUploadData)) {
            if (upload_ && connection == upload_client_ && !content.empty()) {
                const auto complete = upload_->add(content);
                accepted = complete.has_value();
                if (!complete || *complete) upload_.reset();
            }
        } else if (value.starts_with(kUploadStart) && content.size() == 1 + sizeof(std::uint32_t) &&
                   (content[0] == kFace || content[0] == kSound)) {
            if (connection == upload_client_) upload_.reset();
            auto upload = files_.start_upload(content[0] == kFace ? FileKind::Face : FileKind::Sound,
                                              to_size(content.substr(1)));
            accepted = upload.has_value();
            if (accepted) {
                upload_ = *std::move(upload);
                upload_client_ = connection;
                request_short_intervals(connection);
            }
        }
        if (!accepted && connection == upload_client_) upload_.reset();
        return accepted ? 0 : kUploadRefused;
    }

    static std::uint32_t to_size(std::string_view bytes) {
        std::uint32_t size;
        std::memcpy(&size, bytes.data(), sizeof size);
        return size;
    }

    int hand_over(Worker::Job job) {
        if (worker_.waiting_jobs() >= kMaxWaitingJobs) return BLE_ATT_ERR_INSUFFICIENT_RES;
        worker_.post(std::move(job));
        return 0;
    }

    static void request_short_intervals(std::uint16_t connection) {
        ble_gap_upd_params params = {};
        params.itvl_min = params.itvl_max = BLE_GAP_CONN_ITVL_MS(15);
        params.supervision_timeout = BLE_GAP_SUPERVISION_TIMEOUT_MS(5000);
        ble_gap_update_params(connection, &params);  // if the client does not want it, it only takes longer
    }

    int on_event(const ble_gap_event &event) {
        switch (event.type) {
            case BLE_GAP_EVENT_CONNECT:
                worker_.post([this, connection = event.connect.conn_handle, success = event.connect.status == 0] {
                    if (success) add_client(connection);
                    if (!success) advertise_again();
                });
                break;
            case BLE_GAP_EVENT_DISCONNECT:
                if (event.disconnect.conn.conn_handle == firmware_client_) drop_firmware();
                if (event.disconnect.conn.conn_handle == upload_client_) upload_.reset();
                worker_.post([this, connection = event.disconnect.conn.conn_handle] {
                    remove_client(connection);
                    advertise_again();
                });
                break;
            default: break;
        }
        return 0;
    }

    // --- Jobs ---

    void open(const std::string &name) {
        while (!ble_hs_synced()) vTaskDelay(pdMS_TO_TICKS(100));  // Matter is still starting the BLE stack
        ble_gap_event_listener_register(
            &listener_, [](ble_gap_event *event, void *self) { return static_cast<Impl *>(self)->on_event(*event); },
            this);
        if (configure_advertisement(name) && advertise()) updater_.setup_service_started();
    }

    void close() {
        ble_gap_ext_adv_stop(kAdvertisement);
        for (const auto &[connection, request] : clients_) disconnect(connection);
    }

    bool configure_advertisement(const std::string &name) {
        ble_gap_ext_adv_params params = {};
        params.legacy_pdu = true;  // phones may not see any other kind
        params.connectable = true;
        params.scannable = true;
        params.own_addr_type = BLE_OWN_ADDR_RANDOM;
        params.itvl_min = BLE_GAP_ADV_FAST_INTERVAL2_MIN;
        params.itvl_max = BLE_GAP_ADV_FAST_INTERVAL2_MAX;
        params.primary_phy = params.secondary_phy = BLE_HCI_LE_PHY_1M;
        params.tx_power = 127;  // no wish
        if (!check("configure", ble_gap_ext_adv_configure(kAdvertisement, &params, nullptr, nullptr, nullptr))) {
            return false;
        }

        // A new address every time, because phones remember the services of an address.
        ble_addr_t address;
        if (!check("address", ble_hs_id_gen_rnd(false, &address)) ||
            !check("address", ble_gap_ext_adv_set_addr(kAdvertisement, &address))) {
            return false;
        }

        // Improv wants the UUID and the data in one packet, and they fill it. So the name goes into the other.
        const std::string state = improv_state();
        const std::uint8_t service_data[] = {
            kImprovServiceData.value & 0xFF, kImprovServiceData.value >> 8, static_cast<std::uint8_t>(state[0]),
            Improv::kCapabilities, 0, 0, 0, 0};
        ble_hs_adv_fields fields = {};
        fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
        fields.uuids128 = &kImprovService;
        fields.num_uuids128 = 1;
        fields.uuids128_is_complete = false;  // there is also ours
        fields.svc_data_uuid16 = service_data;
        fields.svc_data_uuid16_len = sizeof service_data;

        ble_hs_adv_fields scan_response = {};
        scan_response.name = reinterpret_cast<const std::uint8_t *>(name.data());
        scan_response.name_len = name.size();
        scan_response.name_is_complete = true;

        return check("advertisement", ble_gap_ext_adv_set_data(kAdvertisement, encode(fields))) &&
               check("scan response", ble_gap_ext_adv_rsp_set_data(kAdvertisement, encode(scan_response)));
    }

    bool advertise() { return check("advertise", ble_gap_ext_adv_start(kAdvertisement, 0, 0)); }

    // Every client that connects ends the advertisement, even if the connection fails.
    void advertise_again() {
        if (open_) advertise();
    }

    void add_client(std::uint16_t connection) {
        clients_[connection];
        if (!open_) disconnect(connection);  // it came too late
    }

    void remove_client(std::uint16_t connection) {
        clients_.erase(connection);
        if (connection == improv_client_) improv_.reset();
    }

    static void disconnect(std::uint16_t connection) { ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM); }

    void respond(std::uint16_t connection, std::string_view message) {
        const int piece_size = std::min(ble_att_mtu(connection) - kNotificationOverhead, kMaxValueSize);
        if (piece_size <= 1) return;  // the client has left
        // Waiting for free mbufs alone can still exhaust NimBLE's separate HCI event pool.
        send_message(message, piece_size, [&](const auto &piece) { return notify(connection, piece); },
                     [] { vTaskDelay(pdMS_TO_TICKS(20)); });
    }

    // The buffers of the BLE stack may be in use, so it can take some tries.
    bool notify(std::uint16_t connection, const std::string &piece) {
        for (int i = 0; i < kMaxRetries && open_; ++i) {
            if (os_msys_num_free() > kSpareBuffers) {
                os_mbuf *data = ble_hs_mbuf_from_flat(piece.data(), piece.size());
                const int error =
                    data ? ble_gatts_notify_custom(connection, response_handle_, data) : int{BLE_HS_ENOMEM};
                if (error != BLE_HS_ENOMEM) return error == 0;
            }
            vTaskDelay(pdMS_TO_TICKS(kRetryMs));
        }
        return false;
    }

    std::vector<std::string> device_info() {
        return core_.ask([](Core &core) {
            return std::vector<std::string>{"netbell", core.device().version, "ESP32-S3",
                                            "netbell-" + core.settings().identifier};
        });
    }

    void connect_wifi(const std::string &ssid, const std::string &password, std::uint32_t attempt) {
        wifi_.connect(ssid, password, [this, attempt](const std::string &address) {
            worker_.post([this, attempt, address] {
                if (improv_.connected(attempt, address)) {
                    core_.post([success = !address.empty()](Core &core) { core.report_step(success); });
                }
            });
        });
    }

    // --- The services ---

    std::uint16_t handle_of(Improv::Value value) const { return improv_handles_[static_cast<int>(value)]; }

    ble_gatt_chr_def characteristic(const ble_uuid128_t &uuid, ble_gatt_access_fn *access, ble_gatt_chr_flags flags,
                                    std::uint16_t *handle = nullptr) {
        ble_gatt_chr_def characteristic = {};
        characteristic.uuid = &uuid.u;
        characteristic.access_cb = access;
        characteristic.arg = this;
        characteristic.flags = flags;
        characteristic.val_handle = handle;
        return characteristic;
    }

    CoreTask &core_;
    Wifi &wifi_;
    Updater &updater_;
    FileStore &files_;
    std::atomic<bool> open_ = false;

    // Only for the task of the BLE stack
    std::uint16_t firmware_client_ = BLE_HS_CONN_HANDLE_NONE;
    std::uint16_t upload_client_ = BLE_HS_CONN_HANDLE_NONE;
    std::unique_ptr<FileStore::Upload> upload_;

    // Only for jobs, apart from reading the values of Improv
    Improv improv_;
    std::uint16_t improv_client_ = BLE_HS_CONN_HANDLE_NONE;
    std::map<std::uint16_t, MessageReader> clients_;  // each connection with its request
    ble_gap_event_listener listener_ = {};

    std::uint16_t improv_handles_[3] = {};
    std::uint16_t response_handle_ = 0;
    const ble_gatt_chr_def improv_characteristics_[6] = {
        characteristic(kImprovState, read<&Impl::improv_state>, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                       &improv_handles_[static_cast<int>(Improv::Value::State)]),
        characteristic(kImprovError, read<&Impl::improv_error>, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                       &improv_handles_[static_cast<int>(Improv::Value::Error)]),
        characteristic(kImprovCommand, write<&Impl::improv_command>,
                       BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP),
        characteristic(kImprovResult, read<&Impl::improv_result>, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                       &improv_handles_[static_cast<int>(Improv::Value::Result)]),
        characteristic(kImprovCapabilities, read<&Impl::improv_capabilities>, BLE_GATT_CHR_F_READ),
        {},
    };
    const ble_gatt_chr_def characteristics_[5] = {
        characteristic(kRequest, write<&Impl::request>, BLE_GATT_CHR_F_WRITE),
        characteristic(kResponse, read<&Impl::no_value>, BLE_GATT_CHR_F_NOTIFY, &response_handle_),
        characteristic(kFirmware, write<&Impl::firmware>, BLE_GATT_CHR_F_WRITE),
        characteristic(kFile, write<&Impl::file>, BLE_GATT_CHR_F_WRITE),
        {},
    };
    const std::vector<ble_gatt_svc_def> services_ = {service(kImprovService, improv_characteristics_),
                                                     service(kService, characteristics_)};

    Worker worker_{"ble_setup", kStackSize, kPriority};
};

BleSetup::BleSetup(CoreTask &core, Wifi &wifi, Updater &updater, FileStore &files)
    : impl_(std::make_unique<Impl>(core, wifi, updater, files)) {}

BleSetup::~BleSetup() = default;

const std::vector<ble_gatt_svc_def> &BleSetup::services() const { return impl_->services(); }

void BleSetup::update(const View &view) { impl_->update(view); }

}  // namespace netbell
