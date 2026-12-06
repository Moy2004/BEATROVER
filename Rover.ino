
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// Left motor - teammate's pin configuration
#define ENA 25
#define IN1 26
#define IN2 27

// Right motor
#define ENB 14
#define IN3 32
#define IN4 33

// PWM configuration
#define PWM_FREQ 1000
#define PWM_RESOLUTION 8
#define MAX_SPEED 128

// Communication failsafe
const unsigned long TIMEOUT = 250;

unsigned long lastPacketTime = 0;
unsigned long lastPrintTime = 0;

bool linkActive = false;
bool armed = false;

// Previous motor directions
int leftDirection = 0;
int rightDirection = 0;

// Communication packet
struct ControlPacket {
    int16_t leftMotor;
    int16_t rightMotor;
    int16_t audio;
};

// Locally timestamped received packet
struct ReceivedPacket {
    ControlPacket command;
    unsigned long receivedAt;
};

QueueHandle_t receiveQueue;

// ==============================
// MOTOR CONTROL
// ==============================

void stopMotors() {

    ledcWrite(ENA, 0);
    ledcWrite(ENB, 0);

    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);

    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);

    leftDirection = 0;
    rightDirection = 0;
}

// Independent motor control
void controlMotor(int command,
                  int enablePin,
                  int input1,
                  int input2,
                  int &previousDirection) {

    command = constrain(command, -255, 255);

    // Scale full joystick range to MAX_SPEED
    int speed = abs(command) * MAX_SPEED / 255;

    int direction = 0;

    if (speed > 0) {
        direction = command > 0 ? 1 : -1;
    }

    // Disable output before switching direction
    if (direction != previousDirection) {

        ledcWrite(enablePin, 0);

        digitalWrite(input1, LOW);
        digitalWrite(input2, LOW);

        if (direction != 0 &&
            previousDirection != 0) {
            delay(5);
        }
    }

    // Forward
    if (direction > 0) {
        digitalWrite(input1, HIGH);
        digitalWrite(input2, LOW);
    }

    // Reverse
    else if (direction < 0) {
        digitalWrite(input1, LOW);
        digitalWrite(input2, HIGH);
    }

    // Stop
    else {
        digitalWrite(input1, LOW);
        digitalWrite(input2, LOW);
    }

    ledcWrite(enablePin, speed);

    previousDirection = direction;
}

void updateMotors(int leftCommand,
                  int rightCommand) {

    controlMotor(
        leftCommand,
        ENA, IN1, IN2,
        leftDirection
    );

    controlMotor(
        rightCommand,
        ENB, IN3, IN4,
        rightDirection
    );
}

// ==============================
// ESP-NOW COMMUNICATION
// ==============================

void onDataReceive(const esp_now_recv_info_t *info,
                   const uint8_t *data,
                   int len) {

    // Verify packet size
    if (len != sizeof(ControlPacket)) {
        return;
    }

    ReceivedPacket packet;

    memcpy(
        &packet.command,
        data,
        sizeof(ControlPacket)
    );

    // Reject invalid motor commands
    if (packet.command.leftMotor < -255 ||
        packet.command.leftMotor > 255 ||
        packet.command.rightMotor < -255 ||
        packet.command.rightMotor > 255) {
        return;
    }

    // Record actual reception time
    packet.receivedAt = millis();

    // Keep the newest received packet
    xQueueOverwrite(receiveQueue, &packet);
}

// ==============================
// INITIALIZATION
// ==============================

void setup() {

    Serial.begin(115200);

    // Direction GPIO initialization
    pinMode(IN1, OUTPUT);
    pinMode(IN2, OUTPUT);

    pinMode(IN3, OUTPUT);
    pinMode(IN4, OUTPUT);

    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);

    // Keep enable pins low during initialization
    pinMode(ENA, OUTPUT);
    pinMode(ENB, OUTPUT);

    digitalWrite(ENA, LOW);
    digitalWrite(ENB, LOW);

    // Initialize hardware PWM
    bool leftOK = ledcAttach(
        ENA, PWM_FREQ, PWM_RESOLUTION
    );

    bool rightOK = ledcAttach(
        ENB, PWM_FREQ, PWM_RESOLUTION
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

    // Initialize Wi-Fi
    WiFi.mode(WIFI_STA);

    ESP_ERROR_CHECK(
        esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE)
    );

    // Initialize FreeRTOS queue
    receiveQueue = xQueueCreate(
        1, sizeof(ReceivedPacket)
    );

    if (receiveQueue == NULL) {

        Serial.println("Queue creation failed");

        while (true) {
            delay(1000);
        }
    }

    // Initialize ESP-NOW
    ESP_ERROR_CHECK(esp_now_init());

    ESP_ERROR_CHECK(
        esp_now_register_recv_cb(onDataReceive)
    );

    Serial.println("Beat Rover Receiver Online");
    Serial.println("Waiting for controller...");
}

// ==============================
// MAIN LOOP
// ==============================

void loop() {

    // Communication-loss failsafe
    if (linkActive &&
        millis() - lastPacketTime >= TIMEOUT) {

        stopMotors();

        linkActive = false;
        armed = false;

        Serial.println("FAILSAFE: Connection lost");
        Serial.println("Both motors stopped");
    }

    ReceivedPacket received;

    // Check for a new command
    if (xQueueReceive(receiveQueue, &received, 0)) {

        // Ignore expired packets
        if (millis() - received.receivedAt >= TIMEOUT) {
            stopMotors();
            armed = false;
            linkActive = false;
            return;
        }

        // Detect long gaps between received packets
        if (linkActive &&
            received.receivedAt - lastPacketTime >= TIMEOUT) {

            stopMotors();
            armed = false;
            linkActive = false;
        }

        lastPacketTime = received.receivedAt;

        ControlPacket command = received.command;

        // Detect connection
        if (!linkActive) {
            linkActive = true;
            Serial.println("Controller connected");
        }

        // Require both joysticks at neutral
        // before enabling movement
        if (!armed &&
            command.leftMotor == 0 &&
            command.rightMotor == 0) {

            armed = true;

            Serial.println("Motors armed");
        }

        // Execute motor commands
        if (armed) {

            updateMotors(
                command.leftMotor,
                command.rightMotor
            );

            // Limit debugging output to 5 Hz
            if (millis() - lastPrintTime >= 200) {

                lastPrintTime = millis();

                Serial.print("Left: ");
                Serial.print(command.leftMotor);

                Serial.print(" | Duty: ");
                Serial.print(
                    abs(command.leftMotor) * MAX_SPEED / 255
                );

                Serial.print(" || Right: ");
                Serial.print(command.rightMotor);

                Serial.print(" | Duty: ");
                Serial.println(
                    abs(command.rightMotor) * MAX_SPEED / 255
                );
            }
        }

        else {
            stopMotors();
        }
    }

    delay(1);
}
