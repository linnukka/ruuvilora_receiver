#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <SSD1306Wire.h>
#include <map>
#include <string>
#include <vector>

#include <TaskScheduler.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WiFiUdp.h>
#include <ArduinoOTA.h>
#include <PubSubClient.h>

#include "ruuvilora_conf.h"
#include "ruuvilora_credentials.h"
#include "ruuvilora_mqttdefs.h"
#include "ruuvilora_timedefs.h"

WiFiClient wifiClient;
PubSubClient pubSubClient(wifiClient);
int lastUpdPercentage = 0;
int loopCount = 0;
SSD1306Wire display(0x3c, OLED_SDA, OLED_SCL);  // OLED display instance (128x64, I2C address 0x3c)
void displayMessage(const char* line1, const char* line2 = nullptr, const char* line3 = nullptr);
void handleRuuviPayload(const String& payload);
void handleChunkedPayload(uint16_t totalChunks, uint16_t chunkIndex, const String& chunkPayload);
void updateDisplayFromTags();
void displayUpdateCallback();
void publishTagsCallback();
void networkSetupCallback();

struct TagReading {
  String id;
  float temperature = NAN;
  float humidity = NAN;
  float pressure = NAN;
  float battery = NAN;
  int rssi = 0;
  int age = 0;
};

std::vector<TagReading> latestTags;
String lastAssembledPayload;

struct ChunkAssembly {
  bool active = false;
  uint16_t totalChunks = 0;
  uint16_t receivedChunks = 0;
  std::vector<String> chunks;
  uint32_t lastUpdate = 0;

  void reset() {
    active = false;
    totalChunks = 0;
    receivedChunks = 0;
    chunks.clear();
    lastUpdate = 0;
  }
};

ChunkAssembly chunkAssembly;
Scheduler ts;
void startPumpCallback();
void stopPumpCallback();
void updateLightCallback();
void checkWaterCallback();

void wifiReconnectCallback();
void pubsubLoopCallback();
void loraReceiveCallback();

// void mqttReconnectCallback();
void otaHandleCallback(){
  ArduinoOTA.handle();
}

// Task tStartPump(TASK_IMMEDIATE, 1, &startPumpCallback, &ts, false);
// Task tStopPump(pumpcycleinms * TASK_MILLISECOND, 1, &stopPumpCallback, &ts, false);
// Task tUpdateLight(lightUpdateIntervalms * TASK_MILLISECOND, TASK_FOREVER, &updateLightCallback, &ts, false);
// Task tCheckWater(waterCheckIntervalms * TASK_MILLISECOND, TASK_FOREVER, &checkWaterCallback, &ts, false);

// Task tMqttReconnect(mqttreconnectdelayms * TASK_MILLISECOND, TASK_FOREVER, &mqttReconnectCallback, &ts, false);
Task tWifiReconnect(wifiReconnectIntervalms * TASK_MILLISECOND, TASK_FOREVER, &wifiReconnectCallback, &ts, false);

Task tPubsub(pubsubloopintervalms * TASK_MILLISECOND, TASK_FOREVER, &pubsubLoopCallback, &ts, false);
Task tOtaPoll(otahandleintervalms * TASK_MILLISECOND, TASK_FOREVER, &otaHandleCallback, &ts, false);
Task tLoraReceive(lorareceiveintervalms * TASK_MILLISECOND, TASK_FOREVER, &loraReceiveCallback, &ts, false);
Task tDisplayUpdate(displayupdateintervalms * TASK_MILLISECOND, TASK_FOREVER, &displayUpdateCallback, &ts, false);
Task tPublishTags(publishintervalms * TASK_MILLISECOND, TASK_FOREVER, &publishTagsCallback, &ts, false);
Task tNetworkSetup(networksetupintervalms * TASK_MILLISECOND, TASK_FOREVER, &networkSetupCallback, &ts, false);


static void mqttCallback(char* topic, unsigned char* payload, unsigned int length){
  
    String msg = String((char*)payload).substring(0,length);
    #ifdef _DEBUG_
        Serial.println("Got message: " + msg + " to: " + String(topic));
    #endif
}

boolean connectMqtt(){
  boolean retval = false;
  if(pubSubClient.connected()) {
    retval = true;
  } else {
    #ifdef _DEBUG_
      Serial.print(millis());
      Serial.println(F(": Not connected to MQTT, trying to connect"));
    #endif      

    displayMessage("Connecting to MQTT: ", mqttserverip);

    if (pubSubClient.connect(mqttclientname, mqttusername, mqttpasswd)) {
      pubSubClient.subscribe(mqttcommandtopic);
      retval = true;
      #ifdef _DEBUG_
        Serial.print(millis());
        Serial.println(F(": Connected and subscribed!"));
      #endif      
      displayMessage("Connected to MQTT: ", mqttserverip);
    } else {
      // connection failed, retry happens from task scheduling if necessary
      #ifdef _DEBUG_
        Serial.print(millis());
        Serial.println(F(": MQTT reconnect failed"));
      #endif      
    }
  }
  return retval;
}

void wifiReconnectCallback() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Reconnecting to Wi-Fi...");
    // WiFi.begin(wifissidTo, wifipassTo);
    displayMessage("Reconnecting to Wi-Fi:", wifissid);
    WiFi.reconnect();
  } 
  connectMqtt();
}

boolean sendMqttMsg(String message, String topic){
    boolean retval = false;
    #ifdef _DEBUG_
        Serial.println("Publishing: " + message + " to: " + topic);
    #endif
    if(pubSubClient.connected()){
        // See https://pubsubclient.knolleary.net/api#beginPublish
        int len = message.length();
        pubSubClient.beginPublish(topic.c_str(), len, true);
        pubSubClient.write((byte*)message.c_str(), len);
        retval = pubSubClient.endPublish();

        #ifdef _DEBUG_
            Serial.println("Publish ok with begin-write-end: " + String(retval));
        #endif

        //String msg = "Published: " + message + " to: " + topic;
        //pubSubClient.publish(mqttdebugtopic, msg.c_str());    
        
        #ifdef _DEBUG_
            Serial.println("Publish ok with begin-write-end: " + String(retval));
        #endif
    }  else {
      #ifdef _DEBUG_
          Serial.println("MQTT not connected!");
      #endif
    }
    return retval;
}

void displayMessage(const char* line1, const char* line2, const char* line3) {
  display.clear();
  display.setTextAlignment(TEXT_ALIGN_LEFT);
  display.setFont(ArialMT_Plain_10);
  if (line1) display.drawString(0, 0, line1);
  if (line2) display.drawString(0, 16, line2);
  if (line3) display.drawString(0, 32, line3);
  display.display();
}

void updateDisplayFromTags() {
  static size_t displayIndex = 0;

  if (latestTags.empty()) {
    displayMessage("No tags", "Waiting...");
     displayIndex = 0;
    return;
  }

  if (displayIndex >= latestTags.size()) {
    displayIndex = 0;
  }

  const TagReading& tag = latestTags[displayIndex];
  String line1 = String("Tag ") + (displayIndex + 1) + ": " + tag.id;
  String line2 = "T:" + String(tag.temperature, 1) + "C  H:" + String(tag.humidity, 1) + "%";
  String line3 = "P:" + String(tag.pressure, 1) + "hPa  RSSI:" + String(tag.rssi);
  displayMessage(line1.c_str(), line2.c_str(), line3.c_str());

  displayIndex = (displayIndex + 1) % latestTags.size();
}

void displayUpdateCallback() {
  updateDisplayFromTags();
}

void publishTagsCallback() {
  if (lastAssembledPayload.length() == 0) {
    return;
  }

  // if (!pubSubClient.connected()) {
  //   connectMqtt();
  // }

  if (pubSubClient.connected()) {
    bool statusOk = sendMqttMsg(lastAssembledPayload, mqttstatustopic);
    if (!statusOk) {
      Serial.println("[MQTT] Failed to publish tag payload");
    } else {
      Serial.println("[MQTT] Tag payload published");
      // Publish individual tag readings under <status>/<tag id>
      for (const TagReading& tag : latestTags) {
        JsonDocument doc;
        doc["id"] = tag.id;
        doc["t"] = tag.temperature;
        doc["h"] = tag.humidity;
        doc["p"] = tag.pressure;
        doc["bat"] = tag.battery;
        doc["rssi"] = tag.rssi;
        doc["age"] = tag.age;

        String tagPayload;
        serializeJson(doc, tagPayload);
        String tagTopic = String(mqttstatustopic) + "/" + tag.id;
        if (!sendMqttMsg(tagPayload, tagTopic)) {
          Serial.printf("[MQTT] Failed to publish per-tag payload for %s\n", tag.id.c_str());
        }
      }

      lastAssembledPayload.clear();
    }
  } else {
    Serial.println("[MQTT] Not connected, will retry on next payload");
  }
}

void networkSetupCallback() {
  static bool wifiStarted = false;
  static bool mqttConfigured = false;
  static bool runtimeTasksEnabled = false;

  if (!wifiStarted) {
    Serial.println("[WiFi] Starting connection");
    displayMessage("Connecting Wi-Fi", wifissid);
    WiFi.begin(wifissid, wifipass);
    wifiStarted = true;
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[WiFi] Waiting for connection...");
    return;
  }

  if (!mqttConfigured) {
    displayMessage("Wi-Fi connected", wifissid, WiFi.localIP().toString().c_str());
    pubSubClient.setServer(mqttserverip, 1883);
    pubSubClient.setCallback(mqttCallback);
    mqttConfigured = true;
  }

  bool newlyConnected = false;
  if (!pubSubClient.connected()) {
    Serial.println("[MQTT] Connecting...");
    if (!connectMqtt()) {
      return;
    }
    newlyConnected = true;
  }

  if (newlyConnected) {
    String msg = "Ruuvilora connected and subscribed. IP:" + WiFi.localIP().toString();
    pubSubClient.publish(mqttdebugtopic, msg.c_str());
    displayMessage("MQTT connected", wifissid, WiFi.localIP().toString().c_str());
  }

  if (!runtimeTasksEnabled) {
    tWifiReconnect.enable();
    tOtaPoll.enable();
    tPubsub.enable();
    tPublishTags.enable();
    runtimeTasksEnabled = true;
  }

  tNetworkSetup.disable();
}

static void beginChunkAssembly(uint16_t totalChunks) {
  chunkAssembly.reset();
  chunkAssembly.active = true;
  chunkAssembly.totalChunks = totalChunks;
  chunkAssembly.receivedChunks = 0;
  chunkAssembly.chunks.assign(totalChunks, String());
  chunkAssembly.lastUpdate = millis();
  Serial.printf("[LoRa] Expecting %u chunk(s)\n", static_cast<unsigned>(totalChunks));
}

void handleChunkedPayload(uint16_t totalChunks, uint16_t chunkIndex, const String& chunkPayload) {
  if (totalChunks == 0) {
    Serial.println("[LoRa] Ignoring chunk with total count 0");
    return;
  }

  if (!chunkAssembly.active || chunkAssembly.totalChunks != totalChunks || chunkIndex == 0) {
    beginChunkAssembly(totalChunks);
  }

  if (chunkIndex >= chunkAssembly.totalChunks) {
    Serial.printf("[LoRa] Chunk index %u out of range (%u)\n",
                  static_cast<unsigned>(chunkIndex),
                  static_cast<unsigned>(chunkAssembly.totalChunks));
    return;
  }

  chunkAssembly.lastUpdate = millis();

  if (chunkAssembly.chunks[chunkIndex].length() == 0) {
    chunkAssembly.chunks[chunkIndex] = chunkPayload;
    chunkAssembly.receivedChunks++;
    Serial.printf("[LoRa] Received chunk %u/%u (%u bytes)\n",
                  static_cast<unsigned>(chunkIndex + 1),
                  static_cast<unsigned>(chunkAssembly.totalChunks),
                  static_cast<unsigned>(chunkPayload.length()));
  } else {
    Serial.printf("[LoRa] Duplicate chunk %u ignored\n", static_cast<unsigned>(chunkIndex));
  }

  if (chunkAssembly.receivedChunks < chunkAssembly.totalChunks) {
    return;
  }

  String payload;
  for (const String& chunk : chunkAssembly.chunks) {
    if (chunk.length() == 0) {
      Serial.println("[LoRa] Missing chunk despite completion count, aborting");
      chunkAssembly.reset();
      return;
    }
    payload += chunk;
  }

  chunkAssembly.reset();
  handleRuuviPayload(payload);

  lastAssembledPayload = payload;
}

void setupLoRa() {
  // Configure SPI pins for LoRa
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_SS);
  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);
  
  if (!LoRa.begin(LORA_FREQUENCY)) {
    Serial.println("[LoRa] Failed to initialize!");
    displayMessage("LoRa FAILED!", "Check wiring");
    while (1) {
      delay(1000);
    }
  }
  
  LoRa.setSpreadingFactor(LORA_SPREADING);
  LoRa.setSignalBandwidth(LORA_BW);
  LoRa.setCodingRate4(LORA_CODING_RATE);
  LoRa.setSyncWord(LORA_SYNC_WORD);
  LoRa.enableCrc();
  LoRa.setTxPower(LORA_TX_POWER);
  
  Serial.println("[LoRa] Radio configured");
  Serial.printf("[LoRa] Frequency: %.1f MHz\n", LORA_FREQUENCY / 1E6);
  Serial.printf("[LoRa] Spreading Factor: %d\n", LORA_SPREADING);
  Serial.printf("[LoRa] Bandwidth: %.0f kHz\n", LORA_BW / 1E3);
  displayMessage("LoRa Ready", String("Freq: " + String(LORA_FREQUENCY / 1E6, 1) + " MHz").c_str());
  delay(1000);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("Ruuvi LoRa receiver starting up");

  pinMode(OLED_RST, OUTPUT);
  digitalWrite(OLED_RST, LOW);
  delay(50);
  digitalWrite(OLED_RST, HIGH);

  display.init();
  display.flipScreenVertically();
  display.setFont(ArialMT_Plain_10);

  displayMessage("Ruuvi LoRa", "Bridge v1.0", "Initializing...");
  delay(1000);
  setupLoRa();

  tLoraReceive.enable();
  tDisplayUpdate.enable();

  displayMessage("System Ready", "Waiting for", "Network...");
  tNetworkSetup.enable();
}

void handleRuuviPayload(const String& payload) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    Serial.print("[JSON] Parse failed: ");
    Serial.println(err.f_str());
    Serial.print("Raw: ");
    Serial.println(payload);
    return;
  }

  const uint32_t timestamp = doc["ts"] | 0;
  JsonArray tags = doc["tags"].as<JsonArray>();
  if (tags.isNull() || tags.size() == 0) {
    Serial.println("[Ruuvi] JSON has no tags");
    return;
  }

  const size_t tagCount = tags.size();
  Serial.printf("[Ruuvi] Timestamp %lu, %u tag(s)\n",
                static_cast<unsigned long>(timestamp),
                static_cast<unsigned>(tagCount));

  latestTags.clear();
  latestTags.reserve(tagCount);

  for (JsonObject tag : tags) {
    const char* id = tag["id"] | "unknown";
    const float temperature = tag["t"] | NAN;
    const float humidity = tag["h"] | NAN;
    const float pressure = tag["p"] | NAN;
    const float battery = tag["bat"] | NAN;
    const int rssi = tag["rssi"] | 0;
    const int age = tag["age"] | 0;

    Serial.printf("  %s -> T=%.2f°C H=%.2f%% P=%.2fhPa Bat=%.3fV RSSI=%d Age=%ds\n",
                  id,
                  temperature,
                  humidity,
                  pressure,
                  battery,
                  rssi,
                  age);

    TagReading reading;
    reading.id = id;
    reading.temperature = temperature;
    reading.humidity = humidity;
    reading.pressure = pressure;
    reading.battery = battery;
    reading.rssi = rssi;
    reading.age = age;
    latestTags.push_back(reading);
  }

  Serial.println();
}

void loraReceiveCallback(){
  int packetSize = LoRa.parsePacket();
  if (!packetSize) {
    return;
  }

  if (packetSize <= 4) {
    Serial.println("[LoRa] Packet too small for chunk header");
    while (LoRa.available()) {
      LoRa.read();
    }
    return;
  }

  uint8_t header[4];
  for (uint8_t i = 0; i < 4; ++i) {
    int byteValue = LoRa.read();
    if (byteValue < 0) {
      Serial.println("[LoRa] Failed to read chunk header");
      return;
    }
    header[i] = static_cast<uint8_t>(byteValue);
  }

  const uint16_t totalChunks = (static_cast<uint16_t>(header[0]) << 8) | header[1];
  const uint16_t chunkIndex = (static_cast<uint16_t>(header[2]) << 8) | header[3];

  String chunkPayload;
  chunkPayload.reserve(static_cast<size_t>(packetSize - 4));
  while (LoRa.available()) {
    chunkPayload += static_cast<char>(LoRa.read());
  }

  handleChunkedPayload(totalChunks, chunkIndex, chunkPayload);
}
void pubsubLoopCallback(){
  // reconnect();

    #ifdef _VERBOSE_
      Serial.print(F("."));
      Serial.print(loopCount++);
    #endif      
  pubSubClient.loop();
}
// void loop() {
//   int packetSize = LoRa.parsePacket();
//   if (packetSize) {
//     String payload;
//     while (LoRa.available()) {
//       payload += static_cast<char>(LoRa.read());
//     }
//     handleRuuviPayload(payload);
//   }
// }
void loop(){
   ts.execute();
}

