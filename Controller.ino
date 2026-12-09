#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

// Rover MAC address
uint8_t roverAddress[] = {
    0xA4, 0xF0, 0x0F, 0x5D, 0x87, 0x74
};

// ADC configuration
const int LEFT_JOYSTICK_PIN = 34;
const int RIGHT_JOYSTICK_PIN = 35;

// Joystick switches
const int LEFT_SWITCH = 18;
const int RIGHT_SWITCH = 19;

const int ADC_MIN = 0;
const int ADC_MAX = 4095;
const int ADC_CENTER = 1800;
const int DEADZONE = 200;

const int PWM_MAX = 255;

// Communication packet
struct ControlPacket {
    int16_t leftMotor;
    int16_t rightMotor;
    int16_t audio;
};

ControlPacket sendData;

// ADC-to-PWM conversion
int adcToPWM(int adcValue) {

    int lower = ADC_CENTER - DEADZONE;
    int upper = ADC_CENTER + DEADZONE;

    // Neutral
    if (adcValue >= lower && adcValue <= upper) {
        return 0;
    }

    // Forward
    if (adcValue > upper) {
        return (adcValue - upper) * PWM_MAX
               / (ADC_MAX - upper);
    }

    // Backward
    return (adcValue - lower) * PWM_MAX
           / (lower - ADC_MIN);
}

void setup() {

    Serial.begin(115200);

    // ADC initialization
    analogReadResolution(12);

    pinMode(LEFT_JOYSTICK_PIN, INPUT);
    pinMode(RIGHT_JOYSTICK_PIN, INPUT);

    // Joystick switch initialization
    pinMode(LEFT_SWITCH, INPUT_PULLUP);
    pinMode(RIGHT_SWITCH, INPUT_PULLUP);

    // Wireless initialization
    WiFi.mode(WIFI_STA);

    ESP_ERROR_CHECK(
        esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE)
    );

    ESP_ERROR_CHECK(esp_now_init());

    // Register rover as a peer
    esp_now_peer_info_t peerInfo = {};

    memcpy(peerInfo.peer_addr, roverAddress, 6);

    peerInfo.channel = 1;
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;

    ESP_ERROR_CHECK(esp_now_add_peer(&peerInfo));

    Serial.println("Beat Rover Transmitter Online");
}

void loop() {

    // Step 1: Read both joystick ADC values
    int leftADC = analogRead(LEFT_JOYSTICK_PIN);
    int rightADC = analogRead(RIGHT_JOYSTICK_PIN);

    // Step 2: Convert ADC to signed motor commands
    int leftPWM = adcToPWM(leftADC);
    int rightPWM = adcToPWM(rightADC);

    // Step 3: Construct data packet
    sendData.leftMotor = leftPWM;
    sendData.rightMotor = rightPWM;

    // Left switch: Horn
    if (digitalRead(LEFT_SWITCH) == LOW) {

        sendData.audio = 1;
    }

    // Right switch: Music
    else if (digitalRead(RIGHT_SWITCH) == LOW) {

        sendData.audio = 2;
    }

    // Neither switch: Silence
    else {

        sendData.audio = 0;
    }

    // Step 4: Transmit packet
    esp_err_t result = esp_now_send(
        roverAddress,
        (uint8_t *) &sendData,
        sizeof(sendData)
    );

    // Step 5: Debugging
    Serial.print("Left ADC: ");
    Serial.print(leftADC);

    Serial.print(" | Left PWM: ");
    Serial.print(leftPWM);

    Serial.print(" || Right ADC: ");
    Serial.print(rightADC);

    Serial.print(" | Right PWM: ");
    Serial.print(rightPWM);

    Serial.print(" | Audio: ");
    Serial.print(sendData.audio);

    if (result == ESP_OK) {
        Serial.println(" | Send requested");
    } else {
        Serial.println(" | Send error");
    }

    delay(50);
}
