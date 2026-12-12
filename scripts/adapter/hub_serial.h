#pragma once
#include <Arduino.h>
#include "project_mode.h"
#include <mutex>

// UART0 stays available for provisioning. Imported code sees this Stream.
class HubSerialStream final : public Stream {
    QueueHandle_t rx = nullptr;
    char line[77]{};
    size_t used = 0;
    std::mutex tx;
    void emit() {
        if (!used) return;
        line[used] = 0;
        project_log(line);
        used = 0;
    }
public:
    bool start() {
        if (!rx) rx = xQueueCreate(512, 1);
        if (rx) xQueueReset(rx);
        return rx != nullptr;
    }
    bool enqueue(const char* text) {
        if (!rx || uxQueueSpacesAvailable(rx) < strlen(text)+1) return false;
        while (*text) {
            xQueueSend(rx, text, 0);
            ++text;
        }
        const char newline = '\n';
        return xQueueSend(rx, &newline, 0) == pdTRUE;
    }
    void begin(unsigned long = 115200, ...) {}
    operator bool() const { return true; }
    void end() { flush(); }
    int available() override { return rx ? uxQueueMessagesWaiting(rx) : 0; }
    int peek() override {
        unsigned char b;
        return rx && xQueuePeek(rx, &b, 0) ? b : -1;
    }
    int read() override {
        unsigned char b;
        return rx && xQueueReceive(rx, &b, 0) ? b : -1;
    }
    void flush() override {
        std::lock_guard<std::mutex> lock(tx);
        emit();
    }
    using Print::write;
    size_t write(uint8_t b) override {
        std::lock_guard<std::mutex> lock(tx);
        if (b == '\n') emit();
        else if (b != '\r') {
            line[used++] = b >= 32 && b < 127 ? char(b) : '?';
            if (used == sizeof(line)-1) emit();
        }
        return 1;
    }
};
extern HubSerialStream hub_serial;
