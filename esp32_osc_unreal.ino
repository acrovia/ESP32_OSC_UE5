#include <WiFi.h>
#include <WiFiUdp.h>
#include <OSCMessage.h>
#include <OSCBundle.h>
#include <OSCData.h>

// ============================================================================
// 1. NETWORK CONFIGURATION (Update with your Wi-Fi & PC IP Address)
// ============================================================================
const char* WIFI_SSID     = "YourWi-Fi SSID";
const char* WIFI_PASSWORD = "YourPassword";

// IPv4 address of the computer running Unreal Engine 5, in my case it was 192.168.1.121
const IPAddress UE5_IP(192, 168, 1, 121);
const unsigned int UE5_RX_PORT   = 8000; // Port Unreal Engine listens on (ESP32 -> UE5)
const unsigned int ESP32_RX_PORT = 9000; // Port ESP32 listens on (UE5 -> ESP32)

// ============================================================================
// 2. HARDWARE PINS & DEBOUNCE STATE
// ============================================================================
constexpr int BUTTON_PIN = 4; // Pushbutton wired between GPIO 4 and GND (INPUT_PULLUP)
constexpr int LED_PIN    = 2; // External LED (+ 220 Ohm resistor) wired to GPIO 2 & GND

WiFiUDP Udp;

bool lastRawReading        = HIGH;
bool stableButtonState     = HIGH; // HIGH = Released, LOW = Pressed
unsigned long lastDebounce = 0;
constexpr unsigned long DEBOUNCE_MS = 25;

// ============================================================================
// 3. OSC CALLBACK: UNREAL ENGINE -> ESP32 (/ue/led)
// ============================================================================
void onUnrealLedCommand(OSCMessage &msg) {
  int ledState = 0;

  if (msg.isInt(0)) {
    ledState = msg.getInt(0);
  } else if (msg.isFloat(0)) {
    ledState = (msg.getFloat(0) > 0.5f) ? 1 : 0;
  }

  digitalWrite(LED_PIN, ledState ? HIGH : LOW);
  Serial.printf("[OSC RX <- UE5] /ue/led = %d -> LED %s\n",
                ledState, ledState ? "ON" : "OFF");
}

// ============================================================================
// 4. SEND OSC MESSAGE: ESP32 -> UNREAL ENGINE (/esp32/button)
// ============================================================================
void sendButtonStateToUE5(int pressedValue) {
  OSCMessage msg("/esp32/button");
  msg.add((int32_t)pressedValue); // 1 = Pressed, 0 = Released

  Udp.beginPacket(UE5_IP, UE5_RX_PORT);
  msg.send(Udp);
  Udp.endPacket();
  msg.empty();

  Serial.printf("[OSC TX -> UE5] %s:%u /esp32/button = %d\n",
                UE5_IP.toString().c_str(), UE5_RX_PORT, pressedValue);
}

// ============================================================================
// 5. SETUP & MAIN LOOP
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  Serial.println("\n=== UAI Tutorial: ESP32 <-> Unreal Engine 5 OSC Bridge ===");
  Serial.printf("Connecting to Wi-Fi SSID: %s ", WIFI_SSID);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false); // Disable Wi-Fi modem sleep for consistent <3ms UDP latency
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }

  Serial.println("\n[Wi-Fi Connected]");
  Serial.print(" -> ESP32 IP Address (Put this in UE5 OSC Client): ");
  Serial.println(WiFi.localIP());
  Serial.printf(" -> Listening for UE5 OSC on UDP Port: %u (/ue/led)\n", ESP32_RX_PORT);
  Serial.printf(" -> Sending Button OSC to UE5 at: %s:%u (/esp32/button)\n",
                UE5_IP.toString().c_str(), UE5_RX_PORT);

  Udp.begin(ESP32_RX_PORT);
}

void loop() {
  // --- PART A: Check Physical Button & Send OSC to Unreal Engine ---
  bool currentReading = digitalRead(BUTTON_PIN);

  if (currentReading != lastRawReading) {
    lastDebounce = millis();
  }

  if ((millis() - lastDebounce) > DEBOUNCE_MS) {
    if (currentReading != stableButtonState) {
      stableButtonState = currentReading;
      // Because of INPUT_PULLUP: LOW means pressed (1), HIGH means released (0)
      int pressedValue = (stableButtonState == LOW) ? 1 : 0;
      Serial.println("Pressed Button");
      sendButtonStateToUE5(pressedValue);
    }
  }
  lastRawReading = currentReading;

  // --- PART B: Listen for Incoming OSC from Unreal Engine (/ue/led) ---
  int packetSize = Udp.parsePacket();
  if (packetSize > 0) {
    OSCMessage msgIn;
    while (packetSize--) {
      msgIn.fill(Udp.read());
    }
    if (!msgIn.hasError()) {
      msgIn.dispatch("/ue/led", onUnrealLedCommand);
    }
  }
}
