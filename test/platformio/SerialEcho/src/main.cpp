#include <Arduino.h>

void setup() {
    Serial.begin(115200);
    Serial.println("Serial Echo ready");
}

void loop() {
    static uint32_t previous;
    if (Serial.available()) {
        Serial.print("Received: ");
        Serial.println(Serial.readStringUntil('\n'));
    }
    if (millis() - previous >= 3000) {
        previous = millis();
        Serial.printf("Heartbeat %lu\n", previous);
    }
    delay(5);
}
