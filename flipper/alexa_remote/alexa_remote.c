#include <furi.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <input/input.h>
#include <furi_hal.h>
#include <furi_hal_serial.h>
#include <stdio.h>
#include <string.h>

#define UART_BAUD 115200

typedef struct {
    uint8_t selected;
    bool exit;
    FuriHalSerialHandle* serial;
    char status[48];
} AlexaRemoteApp;

static const char* menu_items[] = {
    "Volume up",
    "Volume down",
    "Mute",
    "Play / pause",
    "Next track",
    "Previous track",
    "Announce test",
    "Connection status"
};
#define MENU_COUNT (sizeof(menu_items) / sizeof(menu_items[0]))

static FuriHalSerialHandle* app_serial_handle = NULL;

static void uart_send(const char* json) {
    if(!app_serial_handle) return;
    furi_hal_serial_tx(app_serial_handle, (const uint8_t*)json, strlen(json));
    const uint8_t newline = '\n';
    furi_hal_serial_tx(app_serial_handle, &newline, 1);
}

static void draw_callback(Canvas* canvas, void* context) {
    AlexaRemoteApp* app = context;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 3, 10, "Alexa Remote");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 3, 21, "ESP32-S2 Wi-Fi bridge");
    for(uint8_t i = 0; i < MENU_COUNT; i++) {
        uint8_t y = 34 + i * 11;
        if(i == app->selected) {
            canvas_draw_box(canvas, 0, y - 9, 128, 11);
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_set_color(canvas, ColorBlack);
        }
        canvas_draw_str(canvas, 4, y, menu_items[i]);
        canvas_set_color(canvas, ColorBlack);
    }
    canvas_draw_str(canvas, 3, 63, app->status);
}

static void input_callback(InputEvent* event, void* context) {
    AlexaRemoteApp* app = context;
    if(event->type != InputTypeShort && event->type != InputTypeLong) return;
    if(event->key == InputKeyBack) {
        app->exit = true;
    } else if(event->key == InputKeyUp) {
        app->selected = (app->selected + MENU_COUNT - 1) % MENU_COUNT;
    } else if(event->key == InputKeyDown) {
        app->selected = (app->selected + 1) % MENU_COUNT;
    } else if(event->key == InputKeyOk) {
        const char* command = NULL;
        switch(app->selected) {
        case 0: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"set_volume\",\"value\":50}"; break;
        case 1: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"set_volume\",\"value\":20}"; break;
        case 2: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"mute\"}"; break;
        case 3: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"play\"}"; break;
        case 4: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"next\"}"; break;
        case 5: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"previous\"}"; break;
        case 6: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"announce\",\"text\":\"Alexa Remote is connected\"}"; break;
        case 7: command = "{\"cmd\":\"PING\"}"; break;
        }
        if(command) {
            uart_send(command);
            snprintf(app->status, sizeof(app->status), "Sent: %s", menu_items[app->selected]);
        }
    }
}

int32_t alexa_remote_app(void* p) {
    UNUSED(p);
    AlexaRemoteApp* app = malloc(sizeof(AlexaRemoteApp));
    if(!app) return 255;
    memset(app, 0, sizeof(AlexaRemoteApp));
    snprintf(app->status, sizeof(app->status), "Connect ESP32 UART");

    app_serial_handle = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    furi_check(app_serial_handle);
    furi_hal_serial_init(app_serial_handle, UART_BAUD);
    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, draw_callback, app);
    view_port_input_callback_set(view_port, input_callback, app);
    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);

    while(!app->exit) {
        view_port_update(view_port);
        furi_delay_ms(20);
    }

    gui_remove_view_port(gui, view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(view_port);
    furi_hal_serial_deinit(app_serial_handle);
    furi_hal_serial_control_release(app_serial_handle);
    app_serial_handle = NULL;
    free(app);
    return 0;
}
