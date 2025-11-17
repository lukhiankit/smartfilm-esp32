#include <WiFi.h>
#include <WebServer.h>
#include <EEPROM.h>
#include <IRremote.h>
#include <ArduinoJson.h>

// Pin Definitions
#define RELAY_PIN 26  // Single relay connected to GPIO 26
#define IR_RECEIVE_PIN 15

// EEPROM Addresses
#define EEPROM_SIZE 512
#define SSID_ADDR 0
#define PASS_ADDR 64
#define CONFIG_FLAG_ADDR 200

// Access Point Credentials
const char* ap_ssid = "Shreesha smart film";
const char* ap_password = "12345678";

// Web Server
WebServer server(80);

// Relay States
bool relayStates[4] = {false, false, false, false};

// IR Remote codes (placeholder - replace with your remote codes)
const unsigned long IR_CODE_RELAY_ON = 0xFF30CF;
const unsigned long IR_CODE_RELAY_OFF = 0xFF18E7;
const unsigned long IR_CODE_RELAY_TOGGLE = 0xFF7A85;

String savedSSID = "";
String savedPassword = "";
bool wifiConfigured = false;
bool relayState = false;  // Single relay state

void setup() {
  Serial.begin(115200);
  
  // Initialize EEPROM
  EEPROM.begin(EEPROM_SIZE);
  
  // Initialize Relay Pin
  pinMode(RELAY_PIN, OUTPUT);
  
  // Set relay to OFF initially
  setRelay(false);
  
  // Initialize IR Receiver
  IrReceiver.begin(IR_RECEIVE_PIN, ENABLE_LED_FEEDBACK);
  
  // Load WiFi Configuration
  loadWiFiConfig();
  
  // Try to connect to saved WiFi
  if (wifiConfigured) {
    Serial.println("Attempting to connect to saved WiFi...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(savedSSID.c_str(), savedPassword.c_str());
    
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
      delay(500);
      Serial.print(".");
      attempts++;
    }
    
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("\nConnected to WiFi!");
      Serial.print("IP Address: ");
      Serial.println(WiFi.localIP());
    } else {
      Serial.println("\nFailed to connect. Starting AP mode...");
      startAPMode();
    }
  } else {
    Serial.println("No WiFi configured. Starting AP mode...");
    startAPMode();
  }
  
  // Setup Web Server Routes
  setupServerRoutes();
  server.begin();
  Serial.println("HTTP server started");
}

void loop() {
  server.handleClient();
  handleIRRemote();
  delay(10);
}

void startAPMode() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap_ssid, ap_password);
  Serial.println("AP Mode Started");
  Serial.print("AP IP Address: ");
  Serial.println(WiFi.softAPIP());
}

void setupServerRoutes() {
  // Handle WiFi Setup
  server.on("/setup", HTTP_POST, handleWiFiSetup);
  
  // Handle Relay Control
  server.on("/relay", HTTP_POST, handleRelayControl);
  
  // Get Status
  server.on("/status", HTTP_GET, handleStatus);
  
  // Handle CORS preflight
  server.on("/setup", HTTP_OPTIONS, handleOptions);
  server.on("/relay", HTTP_OPTIONS, handleOptions);
  server.on("/status", HTTP_OPTIONS, handleOptions);
  
  // 404 handler
  server.onNotFound(handleNotFound);
}

void handleOptions() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "POST, GET, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(200);
}

void handleWiFiSetup() {
  addCORSHeaders();
  
  if (server.hasArg("plain")) {
    String body = server.arg("plain");
    StaticJsonDocument<256> doc;
    DeserializationError error = deserializeJson(doc, body);
    
    if (error) {
      server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
      return;
    }
    
    String ssid = doc["ssid"];
    String password = doc["password"];
    
    if (ssid.length() > 0) {
      saveWiFiConfig(ssid, password);
      
      server.send(200, "application/json", "{\"success\":true,\"message\":\"WiFi configured. Device will restart.\"}");
      
      delay(1000);
      ESP.restart();
    } else {
      server.send(400, "application/json", "{\"error\":\"Invalid credentials\"}");
    }
  } else {
    server.send(400, "application/json", "{\"error\":\"No data received\"}");
  }
}

void handleRelayControl() {
  addCORSHeaders();
  
  if (server.hasArg("plain")) {
    String body = server.arg("plain");
    StaticJsonDocument<128> doc;
    DeserializationError error = deserializeJson(doc, body);
    
    if (error) {
      server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
      return;
    }
    
    int state = doc["state"];
    
    setRelay(state == 1);
    
    StaticJsonDocument<128> response;
    response["success"] = true;
    response["state"] = state;
    
    String responseStr;
    serializeJson(response, responseStr);
    server.send(200, "application/json", responseStr);
  } else {
    server.send(400, "application/json", "{\"error\":\"No data received\"}");
  }
}

void handleStatus() {
  addCORSHeaders();
  
  StaticJsonDocument<256> doc;
  doc["connected"] = WiFi.status() == WL_CONNECTED;
  doc["ip"] = WiFi.localIP().toString();
  doc["relay"] = relayState;
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleNotFound() {
  addCORSHeaders();
  server.send(404, "application/json", "{\"error\":\"Not found\"}");
}

void addCORSHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "POST, GET, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void setRelay(bool state) {
  digitalWrite(RELAY_PIN, state ? HIGH : LOW);
  relayState = state;
  
  Serial.print("Relay set to ");
  Serial.println(state ? "ON" : "OFF");
}

void handleIRRemote() {
  if (IrReceiver.decode()) {
    unsigned long code = IrReceiver.decodedIRData.decodedRawData;
    
    // Relay Control
    if (code == IR_CODE_RELAY_ON) {
      setRelay(true);
    } else if (code == IR_CODE_RELAY_OFF) {
      setRelay(false);
    } else if (code == IR_CODE_RELAY_TOGGLE) {
      setRelay(!relayState);  // Toggle current state
    }
    
    Serial.print("IR Code received: 0x");
    Serial.println(code, HEX);
    
    IrReceiver.resume();
  }
}

void saveWiFiConfig(String ssid, String password) {
  // Clear EEPROM
  for (int i = 0; i < EEPROM_SIZE; i++) {
    EEPROM.write(i, 0);
  }
  
  // Write SSID
  for (int i = 0; i < ssid.length(); i++) {
    EEPROM.write(SSID_ADDR + i, ssid[i]);
  }
  
  // Write Password
  for (int i = 0; i < password.length(); i++) {
    EEPROM.write(PASS_ADDR + i, password[i]);
  }
  
  // Set configuration flag
  EEPROM.write(CONFIG_FLAG_ADDR, 1);
  
  EEPROM.commit();
  Serial.println("WiFi configuration saved!");
}

void loadWiFiConfig() {
  // Check if configured
  if (EEPROM.read(CONFIG_FLAG_ADDR) != 1) {
    wifiConfigured = false;
    return;
  }
  
  // Read SSID
  savedSSID = "";
  for (int i = SSID_ADDR; i < SSID_ADDR + 32; i++) {
    char c = EEPROM.read(i);
    if (c == 0) break;
    savedSSID += c;
  }
  
  // Read Password
  savedPassword = "";
  for (int i = PASS_ADDR; i < PASS_ADDR + 64; i++) {
    char c = EEPROM.read(i);
    if (c == 0) break;
    savedPassword += c;
  }
  
  if (savedSSID.length() > 0) {
    wifiConfigured = true;
    Serial.println("WiFi configuration loaded from EEPROM");
  }
}