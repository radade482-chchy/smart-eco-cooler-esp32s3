/**
 * =========================================================================================
 * PROJEK: SMART ECO-COOLER BOX NELAYAN MANDIRI ENERGI
 * MIKROKONTROLER: Seeed Studio XIAO ESP32-S3
 * ARSITEKTUR: Retrofit Chest Freezer DC 12V (R290) + Hybrid Surya & Turbin Archimedes
 * FITUR:
 * 1. Pembangkit Hybrid (Solar Monokristalin Fleksibel 200Wp + Turbin Archimedes).
 * 2. Monitoring Pengisian LiFePO4 12.8V 50Ah via INA219 (I2C).
 * 3. Kendali Tertutup Histeresis Kompresor Inverter DC 12V (D3).
 * 4. Penyaluran Surplus Energi Otomatis ke Lampu Atraktor Ikan / Cumi LED Hijau (PWM D7).
 * 5. Visualisasi Real-Time pada Layar SPI TFT untuk Nelayan di Kapal.
 * 6. Offline-First Datalogger (SPIFFS Flash) + Sinkronisasi Otomatis saat di Dermaga/TPI.
 * =========================================================================================
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>
#include <Adafruit_INA219.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <FS.h>
#include <SPIFFS.h>

// ================= PEMETAAN PIN SEEED STUDIO XIAO ESP32-S3 =================
#define PIN_TFT_RST       D0   // Reset Layar TFT (GPIO1)
#define PIN_TFT_CS        D1   // Chip Select Layar TFT (GPIO2)
#define PIN_TFT_DC        D2   // Data/Command Layar TFT (GPIO3)
#define PIN_COMPRESSOR    D3   // Relay/Driver Kompresor Inverter DC 12V (GPIO4)
#define PIN_I2C_SDA       D4   // I2C SDA ke Sensor INA219 (GPIO5)
#define PIN_I2C_SCL       D5   // I2C SCL ke Sensor INA219 (GPIO6)
#define PIN_DS18B20       D6   // 1-Wire Sensor DS18B20 Dinding Ikan (GPIO43, Pull-up 4.7k ke 3.3V)
#define PIN_MOSFET_LIGHT  D7   // Gate Driver MOSFET Lampu Pancing LED Hijau (GPIO44, PWM)
#define PIN_TFT_SCK       D8   // Hardware SPI SCK Layar TFT (GPIO7)
#define PIN_TFT_MOSI      D10  // Hardware SPI MOSI Layar TFT (GPIO9)

// ================= PARAMETER AMBANG BATAS & KONTROL =================
const float SUHU_MAX_TARGET  = 3.0;   // Di atas 3.0°C -> Kompresor Wajib ON
const float SUHU_MIN_TARGET  = 1.5;   // Di bawah 1.5°C -> Kompresor OFF (Mencegah beku keras)
const float VOLT_BATERAI_CUT = 11.5;  // Cut-off kompresor jika tegangan aki drop < 11.5V
const float VOLT_SURPLUS     = 13.2;  // Baterai penuh -> surplus daya disalurkan ke lampu pancing

// ================= KONFIGURASI WIFI & DERMAGA / TPI SYNC =================
const char* WIFI_SSID     = "WIFI_TPI_DERMAGA";
const char* WIFI_PASS     = "nelayanmaju2026";
const char* SERVER_URL    = "http://server-tpi.id/api/coldchain/sync";

// Inisialisasi Driver Perangkat Keras
OneWire oneWire(PIN_DS18B20);
DallasTemperature sensorSuhu(&oneWire);
Adafruit_INA219 sensorDaya;
TFT_eSPI tft = TFT_eSPI();

// Status Variabel
float suhuIkan = 0.0;
float voltBaterai = 0.0;
float arusHybrid_mA = 0.0;
float dayaHybrid_W = 0.0;
bool statusKompresor = false;
int  pwmKecerahanLampu = 0;
unsigned long lastLogTime = 0;
unsigned long lastDisplayUpdate = 0;

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n[BOOT] MEMULAI SISTEM SMART ECO-COOLER BOX XIAO ESP32-S3...");

  // Konfigurasi Pin Aktuator
  pinMode(PIN_COMPRESSOR, OUTPUT);
  digitalWrite(PIN_COMPRESSOR, LOW);

  pinMode(PIN_MOSFET_LIGHT, OUTPUT);
  analogWrite(PIN_MOSFET_LIGHT, 0);

  // Inisialisasi Komunikasi I2C & Sensor INA219
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  if (!sensorDaya.begin()) {
    Serial.println("[ERR] Modul Sensor INA219 tidak merespons!");
  } else {
    Serial.println("[OK] Sensor INA219 terinisialisasi.");
  }

  // Inisialisasi Sensor Suhu DS18B20
  sensorSuhu.begin();
  sensorSuhu.setResolution(11); // Akurasi 0.125°C
  Serial.println("[OK] Sensor DS18B20 terinisialisasi.");

  // Inisialisasi SPIFFS (Internal Flash Datalogger)
  if (!SPIFFS.begin(true)) {
    Serial.println("[ERR] Gagal me-mount SPIFFS! Format flash...");
  } else {
    Serial.println("[OK] Storage SPIFFS Flash Siap.");
  }

  // Inisialisasi Layar TFT
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("SMART ECO COOLER BOX", 10, 8, 2);
  tft.drawString("Inisialisasi sistem...", 10, 28, 2);

  // Mencoba koneksi WiFi latar belakang (non-blocking)
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  delay(1000);
  tft.fillScreen(TFT_BLACK);
}

void loop() {
  // 1. Pembacaan Sensor
  sensorSuhu.requestTemperatures();
  suhuIkan = sensorSuhu.getTempCByIndex(0);
  voltBaterai = sensorDaya.getBusVoltage_V();
  arusHybrid_mA = sensorDaya.getCurrent_mA();
  dayaHybrid_W = (voltBaterai * arusHybrid_mA) / 1000.0;

  // 2. Logika Proteksi & Histeresis Kompresor R290 DC 12V
  if (voltBaterai < VOLT_BATERAI_CUT) {
    // Cut-off untuk melindungi aki LiFePO4
    digitalWrite(PIN_COMPRESSOR, LOW);
    statusKompresor = false;
  } else if (suhuIkan > SUHU_MAX_TARGET) {
    // Suhu naik di atas 3.0°C -> Dinginkan
    digitalWrite(PIN_COMPRESSOR, HIGH);
    statusKompresor = true;
  } else if (suhuIkan <= SUHU_MIN_TARGET) {
    // Suhu mencapai target 1.5°C -> Matikan kompresor
    digitalWrite(PIN_COMPRESSOR, LOW);
    statusKompresor = false;
  }

  // 3. Penyaluran Surplus Energi ke Lampu Atraktor Ikan LED Hijau
  if (voltBaterai >= VOLT_SURPLUS && !statusKompresor) {
    pwmKecerahanLampu = 255; // 100% Daya Lampu Fototaksis
  } else if (voltBaterai >= 12.5) {
    pwmKecerahanLampu = 120; // 47% Daya Lampu
  } else {
    pwmKecerahanLampu = 0;   // Matikan lampu jika energi terbatas
  }
  analogWrite(PIN_MOSFET_LIGHT, pwmKecerahanLampu);

  // 4. Update Tampilan Layar TFT Setiap 1 Detik
  if (millis() - lastDisplayUpdate >= 1000) {
    lastDisplayUpdate = millis();
    updateTFTDisplay();
  }

  // 5. Offline-First Datalogger (Simpan ke Flash Setiap 30 Detik)
  if (millis() - lastLogTime >= 30000) {
    lastLogTime = millis();
    simpanLogOffline(suhuIkan, voltBaterai, arusHybrid_mA, statusKompresor, pwmKecerahanLampu);

    // Jika mendeteksi WiFi TPI Dermaga, lakukan sinkronisasi otomatis
    if (WiFi.status() == WL_CONNECTED) {
      sinkronkanKeCloudServer();
    }
  }
}

// Visualisasi Antarmuka Layar TFT
void updateTFTDisplay() {
  tft.fillRect(10, 5, 220, 20, TFT_NAVY);
  tft.setTextColor(TFT_CYAN, TFT_NAVY);
  tft.drawString("SMART ECO-COOLER 100L", 15, 8, 2);

  // Suhu Ikan
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Suhu Ikan:", 15, 35, 2);
  if (suhuIkan < 5.0) {
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
  } else {
    tft.setTextColor(TFT_RED, TFT_BLACK);
  }
  char bufSuhu[16];
  snprintf(bufSuhu, sizeof(bufSuhu), "%.1f C", suhuIkan);
  tft.drawString(bufSuhu, 130, 35, 4);

  // Status Kompresor
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Kompresor R290:", 15, 68, 2);
  if (statusKompresor) {
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
    tft.drawString("ON (RUN)", 130, 68, 2);
  } else {
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.drawString("OFF (IDLE)", 130, 68, 2);
  }

  // Daya Hybrid & Tegangan Aki
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Tegangan Aki:", 15, 92, 2);
  char bufVolt[16];
  snprintf(bufVolt, sizeof(bufVolt), "%.2f V", voltBaterai);
  tft.drawString(bufVolt, 130, 92, 2);

  tft.drawString("Daya Hybrid:", 15, 114, 2);
  char bufWatt[16];
  snprintf(bufWatt, sizeof(bufWatt), "%.1f W", dayaHybrid_W);
  tft.drawString(bufWatt, 130, 114, 2);

  // Status Lampu Pancing
  tft.drawString("Lampu Pancing:", 15, 136, 2);
  char bufLampu[16];
  snprintf(bufLampu, sizeof(bufLampu), "%d %%", (pwmKecerahanLampu * 100) / 255);
  tft.drawString(bufLampu, 130, 136, 2);
}

// Penyimpanan Offline di Internal Flash SPIFFS
void simpanLogOffline(float temp, float volt, float current, bool comp, int light) {
  File file = SPIFFS.open("/datalog.csv", FILE_APPEND);
  if (file) {
    file.printf("%lu,%.2f,%.2f,%.1f,%d,%d\n", millis() / 1000, temp, volt, current, comp, light);
    file.close();
    Serial.println("[LOG] 1 Titik Data Tersimpan di SPIFFS Flash.");
  } else {
    Serial.println("[ERR] Gagal menulis log ke SPIFFS!");
  }
}

// Sinkronisasi Otomatis ke Cloud Dermaga saat Terhubung WiFi
void sinkronkanKeCloudServer() {
  if (!SPIFFS.exists("/datalog.csv")) return;

  File file = SPIFFS.open("/datalog.csv", FILE_READ);
  if (!file) return;

  Serial.println("[SYNC] Mengunggah log lokal ke Server TPI...");
  HTTPClient http;
  http.begin(SERVER_URL);
  http.addHeader("Content-Type", "text/csv");

  String payload = file.readString();
  file.close();

  int httpCode = http.POST(payload);
  if (httpCode == 200 || httpCode == 201) {
    Serial.println("[SYNC] Sukses disinkronkan. Mengosongkan log lokal.");
    SPIFFS.remove("/datalog.csv"); // Bersihkan log setelah upload sukses
  } else {
    Serial.printf("[SYNC] Gagal upload. HTTP Code: %d. Data tetap aman di Flash.\n", httpCode);
  }
  http.end();
}
