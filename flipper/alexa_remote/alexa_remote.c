#include <furi.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <input/input.h>
#include <furi_hal.h>
#include <furi_hal_serial.h>
#include <stdio.h>
#include <string.h>
#include <storage/storage.h>
#include "esp32s2_flasher.h"

#define UART_BAUD 115200

typedef struct {
    uint8_t selected;
    bool exit;
    FuriHalSerialHandle* serial;
    char status[48];
    ViewPort* view_port;
    Storage* storage;
    FuriStreamBuffer* rx_stream;
    char rx_line[160];
    uint8_t rx_length;
    bool awaiting_reply;
    uint32_t reply_deadline;
    bool flash_confirm;
    bool editing_announcement;
    bool text_command_mode;
    char announcement[73];
    uint8_t announcement_length;
    uint8_t announcement_char;
    uint8_t keyboard_row;
    uint8_t keyboard_col;
    bool keyboard_shift;
} AlexaRemoteApp;

static const char* menu_items[] = {
    "Volume up",
    "Volume down",
    "Volume to 0",
    "Play",
    "Pause",
    "Next track",
    "Previous track",
    "Custom announcement",
    "Ask Alexa (text)",
    "Connection status",
    "Wi-Fi setup",
    "Install ESP32 firmware"
};
#define MENU_COUNT (sizeof(menu_items) / sizeof(menu_items[0]))

static FuriHalSerialHandle* app_serial_handle = NULL;
static const char* const qwerty_rows[] = {
    "qwertyuiop",
    "asdfghjkl ",
    "zxcvbnm<  ",
    "^   #   < "
};
#define QWERTY_ROWS 4
#define QWERTY_COLS 10

static void uart_rx_callback(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    AlexaRemoteApp* app = context;
    if(!(event & FuriHalSerialRxEventData)) return;
    while(furi_hal_serial_async_rx_available(handle)) {
        uint8_t byte = furi_hal_serial_async_rx(handle);
        furi_stream_buffer_send(app->rx_stream, &byte, 1, 0);
    }
}

static void process_uart_line(AlexaRemoteApp* app) {
    app->rx_line[app->rx_length] = '\0';
    app->awaiting_reply = false;
    if(strstr(app->rx_line, "\"event\":\"ready\"")) {
        snprintf(app->status, sizeof(app->status), "ESP32 ready");
    } else if(strstr(app->rx_line, "\"error\"")) {
        const char* error = strstr(app->rx_line, "\"error\":\"");
        if(error) {
            error += 9;
            snprintf(app->status, sizeof(app->status), "Error: %.34s", error);
        } else {
            snprintf(app->status, sizeof(app->status), "ESP32 reported an error");
        }
    } else if(strstr(app->rx_line, "\"authenticated\":true")) {
        snprintf(app->status, sizeof(app->status), "Amazon connected");
    } else if(strstr(app->rx_line, "\"wifi\":true")) {
        snprintf(app->status, sizeof(app->status), "Wi-Fi connected");
    } else if(strstr(app->rx_line, "\"state\":\"not_authenticated\"") ||
              strstr(app->rx_line, "\"authenticated\":false")) {
        snprintf(app->status, sizeof(app->status), "Amazon sign-in needed");
    } else if(strstr(app->rx_line, "\"ok\":true")) {
        snprintf(app->status, sizeof(app->status), "Bridge command accepted");
    } else {
        snprintf(app->status, sizeof(app->status), "ESP32 replied");
    }
    app->rx_length = 0;
    view_port_update(app->view_port);
}

static void uart_poll(AlexaRemoteApp* app) {
    uint8_t bytes[32];
    size_t count = furi_stream_buffer_receive(app->rx_stream, bytes, sizeof(bytes), 0);
    for(size_t i = 0; i < count; i++) {
        if(bytes[i] == '\n') {
            if(app->rx_length) process_uart_line(app);
        } else if(bytes[i] != '\r') {
            if(app->rx_length < sizeof(app->rx_line) - 1) app->rx_line[app->rx_length++] = (char)bytes[i];
            else app->rx_length = 0;
        }
    }
    if(app->awaiting_reply && furi_get_tick() > app->reply_deadline) {
        app->awaiting_reply = false;
        snprintf(app->status, sizeof(app->status), "No ESP32 response");
        view_port_update(app->view_port);
    }
}

static void uart_send(const char* json) {
    if(!app_serial_handle) return;
    furi_hal_serial_tx(app_serial_handle, (const uint8_t*)json, strlen(json));
    const uint8_t newline = '\n';
    furi_hal_serial_tx(app_serial_handle, &newline, 1);
}

static void draw_callback(Canvas* canvas, void* context) {
    AlexaRemoteApp* app = context;
    canvas_clear(canvas);
    if(app->editing_announcement) {
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str(canvas, 2, 9, app->text_command_mode ? "Ask Alexa - QWERTY" : "Announcement - QWERTY");
        canvas_set_font(canvas, FontSecondary);
        char preview[25];
        snprintf(preview, sizeof(preview), "%.23s", app->announcement);
        canvas_draw_str(canvas, 2, 19, preview);
        for(uint8_t row = 0; row < QWERTY_ROWS; row++) {
            for(uint8_t col = 0; col < QWERTY_COLS; col++) {
                char key = qwerty_rows[row][col];
                if(key == ' ') continue;
                uint8_t x = 2 + col * 12;
                uint8_t y = 23 + row * 9;
                if(row == app->keyboard_row && col == app->keyboard_col) {
                    canvas_draw_box(canvas, x, y - 7, 11, 9);
                    canvas_set_color(canvas, ColorWhite);
                } else {
                    canvas_set_color(canvas, ColorBlack);
                }
                char label[2] = {key, '\0'};
                if(key == '#') label[0] = '_';
                if(key == '<') label[0] = '<';
                if(key == '^') label[0] = app->keyboard_shift ? 'A' : 'a';
                if(key >= 'a' && key <= 'z' && app->keyboard_shift) label[0] = key - ('a' - 'A');
                canvas_draw_str(canvas, x + 3, y, label);
                canvas_set_color(canvas, ColorBlack);
            }
        }
        canvas_draw_str(canvas, 2, 63, "OK:type  Hold:send  Back:exit");
        return;
    }
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 3, 10, "Alexa Remote");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 3, 21, "ESP32-S2 Wi-Fi bridge");
    // Keep a dedicated footer row for UART status so it never collides
    // with the scrolling menu.
    uint8_t first = app->selected > 2 ? app->selected - 2 : 0;
    for(uint8_t row = 0; row < 3 && first + row < MENU_COUNT; row++) {
        uint8_t item = first + row;
        uint8_t y = 34 + row * 10;
        if(item == app->selected) {
            canvas_draw_box(canvas, 0, y - 8, 128, 9);
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_set_color(canvas, ColorBlack);
        }
        canvas_draw_str(canvas, 4, y, menu_items[item]);
        canvas_set_color(canvas, ColorBlack);
    }
    canvas_draw_str(canvas, 3, 63, app->status);
}

static void flash_progress(uint32_t written, uint32_t total, void* context) {
    AlexaRemoteApp* app = context;
    uint32_t percent = total ? (written * 100U) / total : 0;
    snprintf(app->status, sizeof(app->status), "Flashing ESP32 %lu%%", (unsigned long)percent);
    view_port_update(app->view_port);
}

static void input_callback(InputEvent* event, void* context) {
    AlexaRemoteApp* app = context;
    if(event->type != InputTypeShort && event->type != InputTypeLong) return;

    if(app->editing_announcement) {
        if(event->key == InputKeyBack) {
            app->editing_announcement = false;
        } else if(event->key == InputKeyUp) {
            if(app->keyboard_row) app->keyboard_row--;
            while(app->keyboard_col < QWERTY_COLS && qwerty_rows[app->keyboard_row][app->keyboard_col] == ' ') app->keyboard_col++;
            if(app->keyboard_col >= QWERTY_COLS) app->keyboard_col = 0;
        } else if(event->key == InputKeyDown) {
            if(app->keyboard_row + 1 < QWERTY_ROWS) app->keyboard_row++;
            while(app->keyboard_col < QWERTY_COLS && qwerty_rows[app->keyboard_row][app->keyboard_col] == ' ') app->keyboard_col++;
            if(app->keyboard_col >= QWERTY_COLS) app->keyboard_col = 0;
        } else if(event->key == InputKeyLeft || event->key == InputKeyRight) {
            int8_t step = event->key == InputKeyLeft ? -1 : 1;
            for(uint8_t tries = 0; tries < QWERTY_COLS; tries++) {
                app->keyboard_col = (app->keyboard_col + QWERTY_COLS + step) % QWERTY_COLS;
                if(qwerty_rows[app->keyboard_row][app->keyboard_col] != ' ') break;
            }
        } else if(event->key == InputKeyOk && event->type == InputTypeShort) {
            char key = qwerty_rows[app->keyboard_row][app->keyboard_col];
            if(key == '^') {
                app->keyboard_shift = !app->keyboard_shift;
            } else if(key == '<') {
                if(app->announcement_length) app->announcement[--app->announcement_length] = '\0';
            } else if(key == '#') {
                if(app->announcement_length < sizeof(app->announcement) - 1) {
                    app->announcement[app->announcement_length++] = ' ';
                    app->announcement[app->announcement_length] = '\0';
                }
            } else if(key >= 'a' && key <= 'z' && app->announcement_length < sizeof(app->announcement) - 1) {
                app->announcement[app->announcement_length++] = app->keyboard_shift ? key - ('a' - 'A') : key;
                app->announcement[app->announcement_length] = '\0';
            }
        } else if(event->key == InputKeyOk && event->type == InputTypeLong) {
            if(app->announcement_length) {
                char command[192];
                snprintf(command, sizeof(command),
                    "{\\"cmd\\":\\"COMMAND\\",\\"device\\":\\"default\\",\\"action\\":\\"%s\\",\\"text\\":\\"%s\\"}",
                    app->text_command_mode ? "text_command" : "announce",
                    app->announcement);
                uart_send(command);
                app->awaiting_reply = true;
                app->reply_deadline = furi_get_tick() + 5000;
                snprintf(app->status, sizeof(app->status), "Sending...");
            } else {
                snprintf(app->status, sizeof(app->status), "Enter some text first");
            }
            app->editing_announcement = false;
        }
        view_port_update(app->view_port);
        return;
    }

    if(event->key == InputKeyBack) {
            app->editing_announcement = false;
        } else if(event->key == InputKeyUp) {
            app->announcement_char = (app->announcement_char + char_count - 1) % char_count;
        } else if(event->key == InputKeyDown) {
            app->announcement_char = (app->announcement_char + 1) % char_count;
        } else if(event->key == InputKeyLeft) {
            if(app->announcement_length) app->announcement[--app->announcement_length] = '\0';
        } else if(event->key == InputKeyRight) {
            if(app->announcement_length < sizeof(app->announcement) - 1) {
                app->announcement[app->announcement_length++] = ' ';
                app->announcement[app->announcement_length] = '\0';
            }
        } else if(event->key == InputKeyOk && event->type == InputTypeShort) {
            if(app->announcement_length < sizeof(app->announcement) - 1) {
                app->announcement[app->announcement_length++] = announcement_chars[app->announcement_char];
                app->announcement[app->announcement_length] = '\0';
            }
        } else if(event->key == InputKeyOk && event->type == InputTypeLong) {
            if(app->announcement_length) {
                char command[192];
                snprintf(command, sizeof(command),
                    "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"%s\",\"text\":\"%s\"}",
                    app->text_command_mode ? "text_command" : "announce",
                    app->announcement);
                uart_send(command);
                app->awaiting_reply = true;
                app->reply_deadline = furi_get_tick() + 5000;
                snprintf(app->status, sizeof(app->status), "Sending announcement...");
            } else {
                snprintf(app->status, sizeof(app->status), "Enter announcement text");
            }
            app->editing_announcement = false;
        }
        view_port_update(app->view_port);
        return;
    }

    if(event->key == InputKeyBack) {
        app->exit = true;
    } else if(event->key == InputKeyUp) {
        app->flash_confirm = false;
        app->selected = (app->selected + MENU_COUNT - 1) % MENU_COUNT;
    } else if(event->key == InputKeyDown) {
        app->flash_confirm = false;
        app->selected = (app->selected + 1) % MENU_COUNT;
    } else if(event->key == InputKeyOk) {
        const char* command = NULL;
        switch(app->selected) {
        case 0: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"volume_up\"}"; break;
        case 1: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"volume_down\"}"; break;
        case 2: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"mute\"}"; break;
        case 3: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"play\"}"; break;
        case 4: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"pause\"}"; break;
        case 5: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"next\"}"; break;
        case 6: command = "{\"cmd\":\"COMMAND\",\"device\":\"default\",\"action\":\"previous\"}"; break;
        case 7:
            memset(app->announcement, 0, sizeof(app->announcement));
            app->announcement_length = 0;
            app->announcement_char = 1;
            app->keyboard_row = 0;
            app->keyboard_col = 0;
            app->keyboard_shift = false;
            app->text_command_mode = false;
            app->editing_announcement = true;
            break;
        case 8:
            memset(app->announcement, 0, sizeof(app->announcement));
            app->announcement_length = 0;
            app->announcement_char = 1;
            app->keyboard_row = 0;
            app->keyboard_col = 0;
            app->keyboard_shift = false;
            app->text_command_mode = true;
            app->editing_announcement = true;
            break;
        case 9:
            uart_send("{\"cmd\":\"PING\"}");
            uart_send("{\"cmd\":\"AUTH_STATUS\"}");
            app->awaiting_reply = true;
            app->reply_deadline = furi_get_tick() + 5000;
            snprintf(app->status, sizeof(app->status), "Checking Wi-Fi and Amazon...");
            break;
        case 10:
            uart_send("{\"cmd\":\"WIFI_SETUP\"}");
            app->awaiting_reply = true;
            app->reply_deadline = furi_get_tick() + 310000;
            snprintf(app->status, sizeof(app->status), "ESP32 Wi-Fi portal starting");
            break;
        case 11:
            if(!app->flash_confirm) {
                app->flash_confirm = true;
                snprintf(app->status, sizeof(app->status), "Hold BOOT, tap RESET, then OK");
            } else {
                snprintf(app->status, sizeof(app->status), "Connecting to ESP32...");
                view_port_update(app->view_port);
                furi_hal_serial_async_rx_stop(app_serial_handle);
                bool ok = alexa_esp32s2_flash(
                    app->storage,
                    APP_ASSETS_PATH("esp32-s2-factory.bin"),
                    flash_progress,
                    app,
                    app_serial_handle);
                furi_stream_buffer_reset(app->rx_stream);
                app->rx_length = 0;
                furi_hal_serial_async_rx_start(app_serial_handle, uart_rx_callback, app, false);
                app->flash_confirm = false;
                snprintf(app->status, sizeof(app->status), "%s", ok ? "Flash complete - rebooting" : "Flash failed - check wiring");
            }
            break;
        }
        if(command) {
            uart_send(command);
            app->awaiting_reply = true;
            app->reply_deadline = furi_get_tick() + 5000;
            snprintf(app->status, sizeof(app->status), "Waiting for ESP32 reply...");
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
    app->rx_stream = furi_stream_buffer_alloc(256, 1);
    furi_hal_serial_async_rx_start(app_serial_handle, uart_rx_callback, app, false);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, draw_callback, app);
    view_port_input_callback_set(app->view_port, input_callback, app);
    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, app->view_port, GuiLayerFullscreen);

    while(!app->exit) {
        uart_poll(app);
        view_port_update(app->view_port);
        furi_delay_ms(20);
    }

    gui_remove_view_port(gui, app->view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(app->view_port);
    furi_record_close(RECORD_STORAGE);
    furi_hal_serial_async_rx_stop(app_serial_handle);
    furi_stream_buffer_free(app->rx_stream);
    furi_hal_serial_deinit(app_serial_handle);
    furi_hal_serial_control_release(app_serial_handle);
    app_serial_handle = NULL;
    free(app);
    return 0;
}
