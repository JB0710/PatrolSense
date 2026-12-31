// PatrolSense Tester - Flipper Zero FAP (Unleashed firmware)
//
// TRANSMIT ONLY. Advertises one PatrolSense test beacon at a time on the Flipper's
// own BLE radio, so you can walk the beacon toward your ESP32-DIV / Windows app /
// Android app and confirm the detection fires:
//   * Axon body camera -> detector shows "Axon"
//   * Axon Signal      -> detector shows "AXON SIGNAL" (light-bar / trigger banner)
//   * Flock camera     -> detector shows "Flock camera"
//   * Drone Remote ID  -> detector shows "Drone"
//
// It is NOT a jammer and NOT a BLE spammer: a single, static advertisement at a
// normal advertising rate, built to match exactly what PatrolSense looks for and
// nothing else. It connects to nothing.
//
// The Flipper's main unit has no Wi-Fi radio, so the Wi-Fi beacons live on the
// ESP32-S2 Wi-Fi board (wifi_beacon_esp32s2). This app drives that board over the
// GPIO UART (pins 13/14): the "Wi-Fi:" menu entries send it a one-byte command so you
// can turn the Wi-Fi test on/off and pick a single Wi-Fi beacon, all from the Flipper.
//
// Uses the extra-beacon API present in Unleashed (and official >= 1.0) firmware.

#include <furi.h>
#include <furi_hal_bt.h>
#include <furi_hal_serial.h>
#include <furi_hal_serial_control.h>
#include <extra_beacon.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/view.h>
#include <gui/modules/submenu.h>

#define TAG "PatrolSenseTester"
#define EVENT_CYCLE_TICK 1u
#define CYCLE_PERIOD_MS 6000u

typedef enum {
    ViewSubmenu,
    ViewBroadcast,
    ViewWifi,
} ViewId;

typedef enum {
    BeaconAxonCam,
    BeaconAxonSignal,
    BeaconFlock,
    BeaconDrone,
    BeaconCount,
} BeaconId;

// ---- Advertising payloads (raw AD structures), matched to PatrolSense's detector ----

// Axon body camera: Flags + Manufacturer(0x034D Axon) + Complete 16-bit svc 0xFE6C
// -> detector sets company && service -> "Axon" (~80%).
static const uint8_t adv_axon_cam[] = {
    0x02, 0x01, 0x06, // Flags: LE General Discoverable
    0x05, 0xFF, 0x4D, 0x03, 0x01, 0x02, // Mfr data, company 0x034D + short payload
    0x03, 0x03, 0x6C, 0xFE, // Complete list of 16-bit UUIDs: 0xFE6C
};

// Axon Signal: Flags + Service Data 0xFE6C with a 24-byte message.
// -> detector: type==0x16 && dl==26 && UUID==0xFE6C -> "AXON SIGNAL".
static const uint8_t adv_axon_signal[] = {
    0x02, 0x01, 0x06, // Flags
    0x1B, 0x16, 0x6C, 0xFE, // Service Data, UUID 0xFE6C (len 0x1B = 27 -> dl 26)
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, // 24-byte Signal message
    0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, //
    0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, //
}; // total 31 bytes = legacy advertising max

// Flock camera: Flags + Complete name "Penguin-0123456789" + Manufacturer(0x09C8 Flock)
// -> detector: flock name (Penguin-) && flock company id -> "Flock camera".
static const uint8_t adv_flock[] = {
    0x02, 0x01, 0x06, // Flags
    0x13, 0x09, 'P', 'e', 'n', 'g', 'u', 'i', 'n', '-', '0', '1', '2', '3', '4', '5', '6',
    '7', '8', '9', // Complete local name
    0x04, 0xFF, 0xC8, 0x09, 0x01, // Mfr data, company 0x09C8 Flock
};

// Drone Remote ID (ASTM F3411): Flags + Service Data 0xFFFA carrying the ODID app code 0x0D.
// -> detector: type==0x16 && UUID==0xFFFA && app code 0x0D -> "Drone".
static const uint8_t adv_drone[] = {
    0x02, 0x01, 0x06, // Flags
    0x19, 0x16, 0xFA, 0xFF, // Service Data, UUID 0xFFFA (len 0x19 = 25 -> dl 24)
    0x0D, 0x00, // ODID application code, then Basic ID message header (type 0, version 0)
    0x02, '1', '5', '9', '6', 'F', '4', 'T', '1', '2', '3', '4', '5', '6', '7',
    0x00, 0x00, 0x00, 0x00, 0x00, // UA type + serial, zero-padded
};

typedef struct {
    const char* name;
    const char* detail;
    const uint8_t* data;
    size_t data_len;
    // Address is sent LSB-first over the air; bytes here are in that on-air order.
    uint8_t mac[EXTRA_BEACON_MAC_ADDR_SIZE];
} BeaconDef;

static const BeaconDef beacons[BeaconCount] = {
    [BeaconAxonCam] =
        {"Axon body camera",
         "Shows: Axon (~80%)",
         adv_axon_cam,
         sizeof(adv_axon_cam),
         {0x01, 0x02, 0x03, 0x00, 0x25, 0xDF}},
    [BeaconAxonSignal] =
        {"Axon Signal",
         "Shows: AXON SIGNAL",
         adv_axon_signal,
         sizeof(adv_axon_signal),
         {0x01, 0x47, 0x51, 0x00, 0x25, 0xDF}},
    [BeaconFlock] =
        {"Flock camera",
         "Shows: Flock camera",
         adv_flock,
         sizeof(adv_flock),
         {0x03, 0x02, 0x01, 0x52, 0x1E, 0xB4}},
    [BeaconDrone] =
        {"Drone (Remote ID)",
         "Shows: Drone",
         adv_drone,
         sizeof(adv_drone),
         {0x06, 0x05, 0x04, 0x03, 0x02, 0x01}},
};

// ---- Wi-Fi module control (one-byte commands sent over the GPIO UART to the ESP32-S2) ----
// The board runs wifi_beacon_esp32s2.ino, which listens for one of these characters and
// transmits only the selected Wi-Fi beacon (or none). '0' turns the Wi-Fi test off.
typedef struct {
    const char* name; // menu + status label
    char cmd; // byte sent to the Wi-Fi board
} WifiCmd;

static const WifiCmd wifi_cmds[] = {
    {"Wi-Fi: Off", '0'},
    {"Wi-Fi: Axon body cam", '1'},
    {"Wi-Fi: Axon hotspot", '2'},
    {"Wi-Fi: Flock camera", '3'},
    {"Wi-Fi: Vehicle router", '4'},
    {"Wi-Fi: Drone", '5'},
    {"Wi-Fi: All beacons", '6'},
};
#define WIFI_CMD_COUNT (sizeof(wifi_cmds) / sizeof(wifi_cmds[0]))
// Submenu indices for Wi-Fi items start just after the BLE "Cycle all" item (BeaconCount).
#define WIFI_MENU_BASE (BeaconCount + 1)

typedef struct {
    const char* label;
    bool linked;
} WifiModel;

typedef struct {
    uint8_t current; // BeaconId
    bool cycling;
} BroadcastModel;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    View* broadcast_view;
    View* wifi_view;
    FuriTimer* cycle_timer;
    FuriHalSerialHandle* serial;
    bool cycling;
    bool beacon_on;
    uint8_t current;
} App;

// ---- BLE extra-beacon control ----

static void beacon_apply(App* app, uint8_t id) {
    furi_assert(id < BeaconCount);
    const BeaconDef* b = &beacons[id];

    if(furi_hal_bt_extra_beacon_is_active()) {
        furi_hal_bt_extra_beacon_stop();
    }

    GapExtraBeaconConfig config = {
        .min_adv_interval_ms = 100,
        .max_adv_interval_ms = 150,
        .adv_channel_map = GapAdvChannelMapAll,
        .adv_power_level = GapAdvPowerLevel_6dBm,
        .address_type = GapAddressTypePublic,
    };
    memcpy(config.address, b->mac, sizeof(config.address));

    if(!furi_hal_bt_extra_beacon_set_config(&config)) {
        FURI_LOG_E(TAG, "set_config failed");
        return;
    }
    if(!furi_hal_bt_extra_beacon_set_data(b->data, b->data_len)) {
        FURI_LOG_E(TAG, "set_data failed");
        return;
    }
    if(!furi_hal_bt_extra_beacon_start()) {
        FURI_LOG_E(TAG, "start failed (is Bluetooth enabled?)");
        return;
    }
    app->current = id;
    app->beacon_on = true;
}

static void beacon_stop(App* app) {
    if(furi_hal_bt_extra_beacon_is_active()) {
        furi_hal_bt_extra_beacon_stop();
    }
    app->beacon_on = false;
}

// ---- Wi-Fi module control ----

// Send a single command byte to the ESP32-S2 Wi-Fi board over the GPIO UART.
static void wifi_send(App* app, char cmd) {
    if(!app->serial) return;
    uint8_t b = (uint8_t)cmd;
    furi_hal_serial_tx(app->serial, &b, 1);
}

// ---- Broadcast view (BLE) ----

static void broadcast_draw(Canvas* canvas, void* model) {
    BroadcastModel* m = model;
    const BeaconDef* b = &beacons[m->current];
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 12, "PatrolSense Tester");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 2, 27, b->name);
    canvas_draw_str(canvas, 2, 39, b->detail);
    canvas_draw_str(canvas, 2, 51, m->cycling ? "BLE broadcast - cycle all" : "BLE broadcasting");
    canvas_draw_str(canvas, 2, 62, "Back: stop");
}

static bool broadcast_input(InputEvent* event, void* ctx) {
    App* app = ctx;
    if(event->type == InputTypeShort && event->key == InputKeyBack) {
        if(app->cycling) {
            furi_timer_stop(app->cycle_timer);
            app->cycling = false;
        }
        beacon_stop(app);
        view_dispatcher_switch_to_view(app->view_dispatcher, ViewSubmenu);
        return true;
    }
    return false;
}

// ---- Wi-Fi module view ----

static void wifi_draw(Canvas* canvas, void* model) {
    WifiModel* m = model;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 12, "Wi-Fi Module");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 2, 27, m->label ? m->label : "");
    if(m->linked) {
        canvas_draw_str(canvas, 2, 39, "Command sent to board.");
        canvas_draw_str(canvas, 2, 51, "Stays until you change it.");
    } else {
        canvas_draw_str(canvas, 2, 39, "No UART link to board!");
        canvas_draw_str(canvas, 2, 51, "Check it's on the header.");
    }
    canvas_draw_str(canvas, 2, 62, "Back: menu");
}

static bool wifi_input(InputEvent* event, void* ctx) {
    App* app = ctx;
    if(event->type == InputTypeShort && event->key == InputKeyBack) {
        view_dispatcher_switch_to_view(app->view_dispatcher, ViewSubmenu);
        return true;
    }
    return false;
}

// ---- Events ----

static void cycle_timer_cb(void* ctx) {
    App* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, EVENT_CYCLE_TICK);
}

static bool custom_event_cb(void* ctx, uint32_t event) {
    App* app = ctx;
    if(event == EVENT_CYCLE_TICK && app->cycling) {
        uint8_t next = (app->current + 1) % BeaconCount;
        beacon_apply(app, next);
        with_view_model(
            app->broadcast_view,
            BroadcastModel * model,
            {
                model->current = next;
                model->cycling = true;
            },
            true);
    }
    return true;
}

static bool nav_event_cb(void* ctx) {
    App* app = ctx;
    // Reached only from the submenu (the broadcast/wifi views consume Back themselves) -> exit.
    view_dispatcher_stop(app->view_dispatcher);
    return true;
}

static void submenu_cb(void* ctx, uint32_t index) {
    App* app = ctx;

    if(index >= WIFI_MENU_BASE) { // Wi-Fi module command (fire-and-forget over UART)
        uint32_t w = index - WIFI_MENU_BASE;
        wifi_send(app, wifi_cmds[w].cmd);
        with_view_model(
            app->wifi_view,
            WifiModel * model,
            {
                model->label = wifi_cmds[w].name;
                model->linked = (app->serial != NULL);
            },
            true);
        view_dispatcher_switch_to_view(app->view_dispatcher, ViewWifi);
        return;
    }

    if(index == BeaconCount) { // BLE "Cycle all"
        app->cycling = true;
        beacon_apply(app, BeaconAxonCam);
        with_view_model(
            app->broadcast_view,
            BroadcastModel * model,
            {
                model->current = BeaconAxonCam;
                model->cycling = true;
            },
            true);
        furi_timer_start(app->cycle_timer, furi_ms_to_ticks(CYCLE_PERIOD_MS));
    } else { // BLE single beacon
        app->cycling = false;
        beacon_apply(app, index);
        with_view_model(
            app->broadcast_view,
            BroadcastModel * model,
            {
                model->current = index;
                model->cycling = false;
            },
            true);
    }
    view_dispatcher_switch_to_view(app->view_dispatcher, ViewBroadcast);
}

// ---- Lifecycle ----

static App* app_alloc(void) {
    App* app = malloc(sizeof(App));

    app->gui = furi_record_open(RECORD_GUI);
    app->view_dispatcher = view_dispatcher_alloc();
    app->cycle_timer = furi_timer_alloc(cycle_timer_cb, FuriTimerTypePeriodic, app);

    app->submenu = submenu_alloc();
    submenu_add_item(app->submenu, "BLE: Axon body camera", BeaconAxonCam, submenu_cb, app);
    submenu_add_item(app->submenu, "BLE: Axon Signal", BeaconAxonSignal, submenu_cb, app);
    submenu_add_item(app->submenu, "BLE: Flock camera", BeaconFlock, submenu_cb, app);
    submenu_add_item(app->submenu, "BLE: Drone (Remote ID)", BeaconDrone, submenu_cb, app);
    submenu_add_item(app->submenu, "BLE: Cycle all", BeaconCount, submenu_cb, app);
    for(uint32_t i = 0; i < WIFI_CMD_COUNT; i++) {
        submenu_add_item(app->submenu, wifi_cmds[i].name, WIFI_MENU_BASE + i, submenu_cb, app);
    }

    app->broadcast_view = view_alloc();
    view_allocate_model(app->broadcast_view, ViewModelTypeLocking, sizeof(BroadcastModel));
    view_set_context(app->broadcast_view, app);
    view_set_draw_callback(app->broadcast_view, broadcast_draw);
    view_set_input_callback(app->broadcast_view, broadcast_input);

    app->wifi_view = view_alloc();
    view_allocate_model(app->wifi_view, ViewModelTypeLocking, sizeof(WifiModel));
    view_set_context(app->wifi_view, app);
    view_set_draw_callback(app->wifi_view, wifi_draw);
    view_set_input_callback(app->wifi_view, wifi_input);

    // Take over the GPIO USART (pins 13/14) to talk to the Wi-Fi board at 115200.
    app->serial = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    if(app->serial) {
        furi_hal_serial_init(app->serial, 115200);
    } else {
        FURI_LOG_E(TAG, "could not acquire USART (Wi-Fi link unavailable)");
    }

    view_dispatcher_attach_to_gui(
        app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, custom_event_cb);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, nav_event_cb);
    view_dispatcher_add_view(
        app->view_dispatcher, ViewSubmenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(app->view_dispatcher, ViewBroadcast, app->broadcast_view);
    view_dispatcher_add_view(app->view_dispatcher, ViewWifi, app->wifi_view);

    app->cycling = false;
    app->beacon_on = false;
    app->current = BeaconAxonCam;
    return app;
}

static void app_free(App* app) {
    furi_timer_stop(app->cycle_timer);
    beacon_stop(app);

    if(app->serial) {
        furi_hal_serial_deinit(app->serial);
        furi_hal_serial_control_release(app->serial);
    }

    view_dispatcher_remove_view(app->view_dispatcher, ViewSubmenu);
    view_dispatcher_remove_view(app->view_dispatcher, ViewBroadcast);
    view_dispatcher_remove_view(app->view_dispatcher, ViewWifi);
    submenu_free(app->submenu);
    view_free(app->broadcast_view);
    view_free(app->wifi_view);
    view_dispatcher_free(app->view_dispatcher);
    furi_timer_free(app->cycle_timer);
    furi_record_close(RECORD_GUI);
    free(app);
}

int32_t patrolsense_tester_app(void* p) {
    UNUSED(p);
    App* app = app_alloc();
    view_dispatcher_switch_to_view(app->view_dispatcher, ViewSubmenu);
    view_dispatcher_run(app->view_dispatcher);
    app_free(app);
    return 0;
}
