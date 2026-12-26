#pragma once
#include <furi.h>
#include <storage/storage.h>
#include <gui/canvas.h>
#include <furi_hal_serial.h>

typedef void (*AlexaFlashProgress)(uint32_t written, uint32_t total, void* context);

/* The ESP32-S2 must already be held in UART download mode. */
bool alexa_esp32s2_flash(Storage* storage, const char* image_path, AlexaFlashProgress progress, void* context, FuriHalSerialHandle* serial);
