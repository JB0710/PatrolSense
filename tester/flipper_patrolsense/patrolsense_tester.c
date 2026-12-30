// PatrolSense Tester - Flipper Zero FAP (Unleashed firmware)
//
// TRANSMIT ONLY. Advertises one PatrolSense test beacon at a time on the Flipper's
// own BLE radio, so you can walk the beacon toward your ESP32-DIV / Windows app /
// Android app and confirm the detection fires:
//   * Axon body camera -> detector shows "Axon"
//   * Axon Signal      -> detector shows "AXON SIGNAL" (light-bar / trigger banner)
//   * Flock camera     -> detector shows "Flock camera"
//
// It is NOT a jammer and NOT a BLE spammer: a single, static advertisement at a
// normal advertising rate, built to match exactly what PatrolSense looks for and
// nothing else. It connects to nothing. The Flipper's main unit has no Wi-Fi radio,
// so the Wi-Fi SSID beacons stay on the ESP32-S2 Wi-Fi board (wifi_beacon_esp32s2).
//
// Uses the extra-beacon API present in Unleashed (and official >= 1.0) firmware.

#include <furi.h>
#include <furi_hal_bt.h>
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
} ViewId;

typedef enum {
    BeaconAxonCam,
    BeaconAxonSignal,
    BeaconFlock,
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
};

typedef struct {
    uint8_t current; // BeaconId
    bool cycling;
} BroadcastModel;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    View* broadcast_view;
    FuriTimer* cycle_timer;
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

// ---- Broadcast view ----

static void broadcast_draw(Canvas* canvas, void* model) {
    BroadcastModel* m = model;
    const BeaconDef* b = &beacons[m->current];
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 12, "PatrolSense Tester");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 2, 27, b->name);
    canvas_draw_str(canvas, 2, 39, b->detail);
    canvas_draw_str(canvas, 2, 51, m->cycling ? "Broadcasting - cycle all" : "Broadcasting");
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
    // Reached only from the submenu (the broadcast view consumes Back itself) -> exit.
    view_dispatcher_stop(app->view_dispatcher);
    return true;
}

static void submenu_cb(void* ctx, uint32_t index) {
    App* app = ctx;
    if(index == BeaconCount) { // "Cycle all"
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
    } else {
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
    submenu_add_item(app->submenu, "Axon body camera", BeaconAxonCam, submenu_cb, app);
    submenu_add_item(app->submenu, "Axon Signal", BeaconAxonSignal, submenu_cb, app);
    submenu_add_item(app->submenu, "Flock camera", BeaconFlock, submenu_cb, app);
    submenu_add_item(app->submenu, "Cycle all", BeaconCount, submenu_cb, app);

    app->broadcast_view = view_alloc();
    view_allocate_model(app->broadcast_view, ViewModelTypeLocking, sizeof(BroadcastModel));
    view_set_context(app->broadcast_view, app);
    view_set_draw_callback(app->broadcast_view, broadcast_draw);
    view_set_input_callback(app->broadcast_view, broadcast_input);

    view_dispatcher_attach_to_gui(
        app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, custom_event_cb);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, nav_event_cb);
    view_dispatcher_add_view(
        app->view_dispatcher, ViewSubmenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(app->view_dispatcher, ViewBroadcast, app->broadcast_view);

    app->cycling = false;
    app->beacon_on = false;
    app->current = BeaconAxonCam;
    return app;
}

static void app_free(App* app) {
    furi_timer_stop(app->cycle_timer);
    beacon_stop(app);

    view_dispatcher_remove_view(app->view_dispatcher, ViewSubmenu);
    view_dispatcher_remove_view(app->view_dispatcher, ViewBroadcast);
    submenu_free(app->submenu);
    view_free(app->broadcast_view);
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
