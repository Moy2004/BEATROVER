#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// Communication packet
struct ControlPacket {
    int16_t leftMotor;
    int16_t rightMotor;
    int16_t audio;
};

QueueHandle_t receiveQueue;

// Called whenever ESP-NOW receives data
void onDataReceive(const esp_now_recv_info_t *info,
                   const uint8_t *data, int len) {

    if (len != sizeof(ControlPacket)) {
        return;
    }

    ControlPacket packet;
    memcpy(&packet, data, sizeof(packet));

    xQueueOverwrite(receiveQueue, &packet);
}

void setup() {
    Serial.begin(115200);

    WiFi.mode(WIFI_STA);

    // Set Wi-Fi channel to 1
    ESP_ERROR_CHECK(
        esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE)
    );

    receiveQueue = xQueueCreate(1, sizeof(ControlPacket));

    if (receiveQueue == NULL) {
        Serial.println("Queue creation failed");
        return;
    }

    // Initialize ESP-NOW
    ESP_ERROR_CHECK(esp_now_init());

    // Register receiving callback
    ESP_ERROR_CHECK(
        esp_now_register_recv_cb(onDataReceive)
    );

    Serial.println("Beat Rover Receiver Online");
}

void loop() {
    ControlPacket receivedData;

    if (receiveQueue != NULL &&
        xQueueReceive(receiveQueue, &receivedData,
                      pdMS_TO_TICKS(100))) {

        Serial.print("Left Motor: ");
        Serial.print(receivedData.leftMotor);

        Serial.print(" | Right Motor: ");
        Serial.print(receivedData.rightMotor);

        Serial.print(" | Audio: ");
        Serial.println(receivedData.audio);
    }

    delay(1);
}
