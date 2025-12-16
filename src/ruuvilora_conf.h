// SX1276 typical EU 868 example
#define LORA_FREQUENCY     868E6      // adjust for your region
#define LORA_SPREADING     7          // 7–12 (higher = longer range, slower)
#define LORA_BW            125E3
#define LORA_CODING_RATE   5          // 5–8 = 4/5 ... 4/8
#define LORA_SYNC_WORD     0x12

// Heltec WiFi LoRa 32 V2 pin definitions
constexpr uint8_t OLED_SDA = 4;
constexpr uint8_t OLED_SCL = 15;
constexpr uint8_t OLED_RST = 16;
constexpr uint8_t LORA_SCK = 5;
constexpr uint8_t LORA_MISO = 19;
constexpr uint8_t LORA_MOSI = 27;
constexpr uint8_t LORA_SS = 18;
constexpr uint8_t LORA_RST = 14;
constexpr uint8_t LORA_DIO0 = 26;
constexpr int8_t  LORA_TX_POWER = 14;  // dBm, stay within legal limits