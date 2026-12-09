#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// ==============================
// PIN CONFIGURATION
// ==============================

// Left motor
#define ENA 25
#define IN1 26
#define IN2 27

// Right motor
#define ENB 21
#define IN3 32
#define IN4 33

// Buzzer
#define BUZZER_PIN 23

// Separate PWM channels
#define LEFT_CHANNEL 0
#define RIGHT_CHANNEL 2

#define PWM_FREQ 1000
#define PWM_RESOLUTION 8
#define MAX_SPEED 128

#define TIMEOUT 250

// ==============================
// COMMUNICATION
// ==============================

struct ControlPacket {
    int16_t leftMotor;
    int16_t rightMotor;
    int16_t audio;
};

struct ReceivedPacket {
    ControlPacket command;
    unsigned long receivedAt;
};

QueueHandle_t receiveQueue;

unsigned long lastPacketTime = 0;
unsigned long lastPrintTime = 0;

bool connected = false;
bool armed = false;

int leftDirection = 0;
int rightDirection = 0;

// ==============================
// LEFT MOTOR
// ==============================

void controlLeftMotor(int command) {

    command = constrain(command, -255, 255);

    int duty = abs(command) * MAX_SPEED / 255;

    int direction = (duty == 0) ? 0 :
                    (command > 0 ? 1 : -1);

    // Disable PWM before changing direction
    if (direction != leftDirection) {

        ledcWrite(ENA, 0);

        digitalWrite(IN1, LOW);
        digitalWrite(IN2, LOW);

        if (direction != 0 && leftDirection != 0) {
            delay(5);
        }
    }

    // STOP
    if (direction == 0) {

        ledcWrite(ENA, 0);

        digitalWrite(IN1, LOW);
        digitalWrite(IN2, LOW);
    }

    // FORWARD
    else if (direction > 0) {

        digitalWrite(IN1, HIGH);
        digitalWrite(IN2, LOW);

        ledcWrite(ENA, duty);
    }

    // REVERSE
    else {

        digitalWrite(IN1, LOW);
        digitalWrite(IN2, HIGH);

        ledcWrite(ENA, duty);
    }

    leftDirection = direction;
}

// ==============================
// RIGHT MOTOR
// ==============================

void controlRightMotor(int command) {

    command = constrain(command, -255, 255);

    int duty = abs(command) * MAX_SPEED / 255;

    int direction = (duty == 0) ? 0 :
                    (command > 0 ? 1 : -1);

    // Disable PWM before changing direction
    if (direction != rightDirection) {

        ledcWrite(ENB, 0);

        digitalWrite(IN3, LOW);
        digitalWrite(IN4, LOW);

        if (direction != 0 && rightDirection != 0) {
            delay(5);
        }
    }

    // STOP
    if (direction == 0) {

        ledcWrite(ENB, 0);

        digitalWrite(IN3, LOW);
        digitalWrite(IN4, LOW);
    }

    // FORWARD
    else if (direction > 0) {

        digitalWrite(IN3, HIGH);
        digitalWrite(IN4, LOW);

        ledcWrite(ENB, duty);
    }

    // REVERSE
    else {

        digitalWrite(IN3, LOW);
        digitalWrite(IN4, HIGH);

        ledcWrite(ENB, duty);
    }

    rightDirection = direction;
}

// ==============================
// STOP MOTORS
// ==============================

void stopMotors() {

    controlLeftMotor(0);
    controlRightMotor(0);
}

// ==============================
// BUZZER CONTROL
// ==============================

int audioCommand = 0;
int previousAudio = 0;
int noteIndex = 0;

unsigned long noteStart = 0;

// Happy Birthday rhythm
const int rhythm[] = {

    150, 150, 300, 300, 300, 600,

    150, 150, 300, 300, 300, 600,

    150, 150, 300, 300, 300, 300, 600,

    150, 150, 300, 300, 300, 700,

    900
};

const int rhythmLength =
    sizeof(rhythm) / sizeof(rhythm[0]);

void updateBuzzer() {

    unsigned long now = millis();

    if (audioCommand != previousAudio) {

        noteIndex = 0;
        noteStart = now;

        digitalWrite(BUZZER_PIN, LOW);

        previousAudio = audioCommand;
    }

    // No button pressed
    if (audioCommand == 0) {

        digitalWrite(BUZZER_PIN, LOW);
        return;
    }

    // Left button: Horn
    if (audioCommand == 1) {

        digitalWrite(BUZZER_PIN, HIGH);
        return;
    }

    // Right button: Music
    if (audioCommand == 2) {

        unsigned long elapsed = now - noteStart;

        if (elapsed >= rhythm[noteIndex]) {

            noteIndex++;

            if (noteIndex >= rhythmLength) {
                noteIndex = 0;
            }

            noteStart = now;
            elapsed = 0;
        }

        if (noteIndex == rhythmLength - 1) {

            digitalWrite(BUZZER_PIN, LOW);
        }

        else if (elapsed <
                 rhythm[noteIndex] * 3 / 4) {

            digitalWrite(BUZZER_PIN, HIGH);
        }

        else {

            digitalWrite(BUZZER_PIN, LOW);
        }
    }
}

// ==============================
// ESP-NOW CALLBACK
// ==============================

void onDataReceive(const esp_now_recv_info_t *info,
                   const uint8_t *data,
                   int len) {

    if (len != sizeof(ControlPacket)) {
        return;
    }

    ReceivedPacket packet;

    memcpy(&packet.command, data,
           sizeof(ControlPacket));

    if (packet.command.leftMotor < -255 ||
        packet.command.leftMotor > 255 ||
        packet.command.rightMotor < -255 ||
        packet.command.rightMotor > 255) {

        return;
    }

    packet.receivedAt = millis();

    xQueueOverwrite(receiveQueue, &packet);
}

// ==============================
// SETUP
// ==============================

void setup() {

    Serial.begin(115200);

    // Left motor initialization
    pinMode(ENA, OUTPUT);
    pinMode(IN1, OUTPUT);
    pinMode(IN2, OUTPUT);

    digitalWrite(ENA, LOW);
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);

    // Right motor initialization
    pinMode(ENB, OUTPUT);
    pinMode(IN3, OUTPUT);
    pinMode(IN4, OUTPUT);

    digitalWrite(ENB, LOW);
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);

    // Buzzer initialization
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, LOW);

    // Explicit left PWM channel
    bool leftOK = ledcAttachChannel(
        ENA,
        PWM_FREQ,
        PWM_RESOLUTION,
        LEFT_CHANNEL
    );

    // Explicit right PWM channel
    bool rightOK = ledcAttachChannel(
        ENB,
        PWM_FREQ,
        PWM_RESOLUTION,
        RIGHT_CHANNEL
    );

    if (leftOK) {
        ledcWrite(ENA, 0);
    }

    if (rightOK) {
        ledcWrite(ENB, 0);
    }

    if (!leftOK || !rightOK) {

        Serial.println("PWM initialization failed");

        while (true) {
            delay(1000);
        }
    }

    stopMotors();

    // Create receive queue
    receiveQueue = xQueueCreate(
        1, sizeof(ReceivedPacket)
    );

    if (receiveQueue == NULL) {

        Serial.println("Queue creation failed");

        while (true) {
            delay(1000);
        }
    }

    // Wi-Fi initialization
    WiFi.mode(WIFI_STA);

    ESP_ERROR_CHECK(
        esp_wifi_set_channel(
            1, WIFI_SECOND_CHAN_NONE
        )
    );

    ESP_ERROR_CHECK(esp_now_init());

    ESP_ERROR_CHECK(
        esp_now_register_recv_cb(onDataReceive)
    );

    Serial.println("Beat Rover Online");
    Serial.println("Left PWM: GPIO 25, Channel 0");
    Serial.println("Right PWM: GPIO 14, Channel 2");
    Serial.println("Waiting for controller...");
}

// ==============================
// MAIN LOOP
// ==============================

void loop() {

    ReceivedPacket received;

    // Stop on communication loss
    if (connected &&
        millis() - lastPacketTime >= TIMEOUT) {

        stopMotors();

        audioCommand = 0;
        updateBuzzer();

        connected = false;
        armed = false;

        Serial.println("Connection lost");
    }

    // Receive wireless packet
    if (xQueueReceive(receiveQueue, &received, 0)) {

        // Reject expired commands
        if (millis() - received.receivedAt >= TIMEOUT) {

            stopMotors();

            audioCommand = 0;
            updateBuzzer();

            connected = false;
            armed = false;

            return;
        }

        // Detect communication gaps
        if (connected &&
            received.receivedAt - lastPacketTime >= TIMEOUT) {

            stopMotors();

            audioCommand = 0;
            updateBuzzer();

            connected = false;
            armed = false;
        }

        lastPacketTime = received.receivedAt;

        if (!connected) {

            connected = true;

            Serial.println("Controller connected");
        }

        // Extract independent commands
        int left = received.command.leftMotor;
        int right = received.command.rightMotor;
        int audio = received.command.audio;

        // Validate audio
        if (audio >= 0 && audio <= 2) {
            audioCommand = audio;
        }

        else {
            audioCommand = 0;
        }

        // Require neutral before movement
        if (!armed && left == 0 && right == 0) {

            armed = true;

            Serial.println("Motors armed");
        }

        // Independent motor execution
        if (armed) {

            controlLeftMotor(left);
            controlRightMotor(right);
        }

        else {

            stopMotors();
        }

        // Serial debugging
        if (millis() - lastPrintTime >= 200) {

            lastPrintTime = millis();

            Serial.print("Left CMD: ");
            Serial.print(left);

            Serial.print(" | PWM: ");
            Serial.print(ledcRead(ENA));

            Serial.print(" | DIR: ");
            Serial.print(leftDirection);

            Serial.print(" || Right CMD: ");
            Serial.print(right);

            Serial.print(" | PWM: ");
            Serial.print(ledcRead(ENB));

            Serial.print(" | DIR: ");
            Serial.print(rightDirection);

            Serial.print(" || Audio: ");
            Serial.print(audioCommand);

            Serial.print(" | Armed: ");
            Serial.println(armed);
        }
    }

    updateBuzzer();

    delay(1);
}
