#include "esp32s2_flasher.h"
#include <furi_hal_serial.h>
#include <string.h>

#define FLASH_BLOCK 1024U
#define SLIP_END 0xC0
#define SLIP_ESC 0xDB
#define SLIP_ESC_END 0xDC
#define SLIP_ESC_ESC 0xDD
#define ESP_SYNC 0x08
#define ESP_FLASH_BEGIN 0x02
#define ESP_FLASH_DATA 0x03
#define ESP_FLASH_END 0x04

typedef struct {
    FuriStreamBuffer* rx;
} FlashUart;

static void flash_uart_rx(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    FlashUart* uart = context;
    if(event & FuriHalSerialRxEventData) {
        while(furi_hal_serial_async_rx_available(handle)) {
            uint8_t byte = furi_hal_serial_async_rx(handle);
            furi_stream_buffer_send(uart->rx, &byte, 1, 0);
        }
    }
}

static bool uart_read_byte(FlashUart* uart, uint8_t* out, uint32_t timeout_ms) {
    return furi_stream_buffer_receive(uart->rx, out, 1, furi_ms_to_ticks(timeout_ms)) == 1;
}

static bool slip_read_packet(FlashUart* uart, uint8_t* out, size_t capacity, size_t* out_len, uint32_t timeout_ms) {
    bool started = false;
    bool escaped = false;
    size_t used = 0;
    uint8_t byte = 0;
    const uint32_t deadline = furi_get_tick() + furi_ms_to_ticks(timeout_ms);
    while((int32_t)(furi_get_tick() - deadline) < 0) {
        if(!uart_read_byte(uart, &byte, 100)) continue;
        if(byte == SLIP_END) {
            if(started && used) {
                *out_len = used;
                return true;
            }
            started = true;
            escaped = false;
            used = 0;
            continue;
        }
        if(!started) continue;
        if(escaped) {
            if(byte == SLIP_ESC_END) byte = SLIP_END;
            else if(byte == SLIP_ESC_ESC) byte = SLIP_ESC;
            else return false;
            escaped = false;
        } else if(byte == SLIP_ESC) {
            escaped = true;
            continue;
        }
        if(used >= capacity) return false;
        out[used++] = byte;
    }
    return false;
}

static bool slip_write_packet(FuriHalSerialHandle* serial, const uint8_t* data, size_t length) {
    uint8_t encoded[(FLASH_BLOCK + 32) * 2 + 2];
    size_t used = 0;
    encoded[used++] = SLIP_END;
    for(size_t i = 0; i < length; i++) {
        if(data[i] == SLIP_END) {
            encoded[used++] = SLIP_ESC;
            encoded[used++] = SLIP_ESC_END;
        } else if(data[i] == SLIP_ESC) {
            encoded[used++] = SLIP_ESC;
            encoded[used++] = SLIP_ESC_ESC;
        } else {
            encoded[used++] = data[i];
        }
    }
    encoded[used++] = SLIP_END;
    furi_hal_serial_tx(serial, encoded, used);
    furi_hal_serial_tx_wait_complete(serial);
    return true;
}

static bool esp_command(
    FuriHalSerialHandle* serial,
    FlashUart* uart,
    uint8_t opcode,
    const uint8_t* payload,
    uint16_t payload_size,
    uint32_t checksum,
    uint8_t* response,
    size_t response_capacity,
    size_t* response_size,
    uint32_t timeout_ms) {
    uint8_t packet[FLASH_BLOCK + 32];
    memset(packet, 0, 8);
    packet[0] = 0x00;
    packet[1] = opcode;
    packet[2] = (uint8_t)(payload_size & 0xFF);
    packet[3] = (uint8_t)(payload_size >> 8);
    packet[4] = (uint8_t)checksum;
    if(payload_size) memcpy(packet + 8, payload, payload_size);
    if(!slip_write_packet(serial, packet, 8 + payload_size)) return false;

    for(uint8_t attempt = 0; attempt < 8; attempt++) {
        size_t length = 0;
        if(!slip_read_packet(uart, response, response_capacity, &length, timeout_ms)) return false;
        if(length < 8) continue;
        if(response[0] != 0x01 || response[1] != opcode) continue;
        uint16_t data_len = (uint16_t)response[2] | ((uint16_t)response[3] << 8);
        if((size_t)data_len + 8 > length) continue;
        *response_size = data_len;
        return true;
    }
    return false;
}

static void put_u32(uint8_t* p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static bool command_ok(const uint8_t* response, size_t size) {
    if(size < 2) return false;
    return response[8 + size - 2] == 0 && response[8 + size - 1] == 0;
}

bool alexa_esp32s2_flash(
    Storage* storage,
    const char* image_path,
    AlexaFlashProgress progress,
    void* context,
    FuriHalSerialHandle* serial) {
    bool success = false;
    File* file = storage_file_alloc(storage);
    FlashUart uart = {.rx = furi_stream_buffer_alloc(8192, 1)};
    uint8_t response[128];
    uint8_t payload[FLASH_BLOCK + 16];
    size_t response_size = 0;
    uint64_t image_size64 = 0;
    uint32_t image_size = 0;

    if(!storage_file_open(file, image_path, FSAM_READ, FSOM_OPEN_EXISTING)) goto cleanup;
    image_size64 = storage_file_size(file);
    if(image_size64 < 0x8002 || image_size64 > 0x400000 || (image_size64 & 3)) goto cleanup;
    uint8_t image_magic = 0;
    uint8_t partition_magic[2] = {0};
    if(!storage_file_seek(file, 0x1000, true) ||
       storage_file_read(file, &image_magic, 1) != 1 ||
       image_magic != 0xE9) goto cleanup;
    if(!storage_file_seek(file, 0x8000, true) ||
       storage_file_read(file, partition_magic, 2) != 2 ||
       partition_magic[0] != 0xAA || partition_magic[1] != 0x50) goto cleanup;
    if(!storage_file_seek(file, 0, true)) goto cleanup;
    image_size = (uint32_t)image_size64;

    furi_stream_buffer_reset(uart.rx);
    furi_hal_serial_async_rx_start(serial, flash_uart_rx, &uart, true);
    furi_delay_ms(100);

    /* ROM SYNC request. The ESP32-S2 must be in download mode before starting. */
    uint8_t sync_data[36] = {0x07, 0x07, 0x12, 0x20};
    memset(sync_data + 4, 0x55, 32);
    bool synced = false;
    for(uint8_t i = 0; i < 8 && !synced; i++) {
        if(esp_command(serial, &uart, ESP_SYNC, sync_data, sizeof(sync_data), 0, response, sizeof(response), &response_size, 1500)) {
            synced = command_ok(response, response_size);
        }
        if(!synced) furi_delay_ms(100);
    }
    if(!synced) goto stop_uart;

    /* ESP32-S2 ROM emits seven additional SYNC replies after the first ACK. */
    for(uint8_t i = 0; i < 7; i++) {
        size_t sync_length = 0;
        if(!slip_read_packet(&uart, response, sizeof(response), &sync_length, 1500)) goto stop_uart;
        if(sync_length < 10 || response[0] != 0x01 || response[1] != ESP_SYNC) goto stop_uart;
        uint16_t sync_data_length = (uint16_t)response[2] | ((uint16_t)response[3] << 8);
        if((size_t)sync_data_length + 8 > sync_length || !command_ok(response, sync_data_length)) goto stop_uart;
    }

    uint32_t blocks = (image_size + FLASH_BLOCK - 1U) / FLASH_BLOCK;
    /* ROM FLASH_BEGIN reserves one complete block for every DATA packet. */
    uint32_t erase_size = (image_size + 0xFFFU) & ~0xFFFU;
    put_u32(payload, erase_size);
    put_u32(payload + 4, blocks);
    put_u32(payload + 8, FLASH_BLOCK);
    put_u32(payload + 12, 0);
    if(!esp_command(serial, &uart, ESP_FLASH_BEGIN, payload, 16, 0, response, sizeof(response), &response_size, 60000) ||
       !command_ok(response, response_size)) goto stop_uart;

    uint32_t written = 0;
    for(uint32_t sequence = 0; sequence < blocks; sequence++) {
        memset(payload, 0xFF, sizeof(payload));
        uint32_t remaining = image_size - written;
        uint32_t amount = remaining > FLASH_BLOCK ? FLASH_BLOCK : remaining;
        if(storage_file_read(file, payload + 16, amount) != amount) goto stop_uart;
        put_u32(payload, FLASH_BLOCK);
        put_u32(payload + 4, sequence);
        put_u32(payload + 8, 0);
        put_u32(payload + 12, 0);
        uint32_t checksum = 0xEF;
        for(uint32_t i = 0; i < FLASH_BLOCK; i++) checksum ^= payload[16 + i];
        if(!esp_command(serial, &uart, ESP_FLASH_DATA, payload, sizeof(payload), checksum, response, sizeof(response), &response_size, 5000) ||
           !command_ok(response, response_size)) goto stop_uart;
        written += amount;
        if(progress) progress(written, image_size, context);
    }

    put_u32(payload, 0);
    if(!esp_command(serial, &uart, ESP_FLASH_END, payload, 4, 0, response, sizeof(response), &response_size, 5000) ||
       !command_ok(response, response_size)) goto stop_uart;
    success = true;

stop_uart:
    furi_hal_serial_async_rx_stop(serial);
cleanup:
    storage_file_close(file);
    storage_file_free(file);
    furi_stream_buffer_free(uart.rx);
    return success;
}
