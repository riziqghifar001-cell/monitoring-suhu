#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include <time.h>
#include <math.h>
#include <Preferences.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <ir_Daikin.h>
#include "secrets.h"

// ============================================================
// 1. CONFIGURATION
// ============================================================
#if !defined(CLIMATE_WIFI_SSID) || !defined(CLIMATE_WIFI_PASSWORD) || \
    !defined(CLIMATE_DEVICE_TOKEN)
#error "Copy secrets.h.example to secrets.h and configure device credentials."
#endif

const char* WIFI_SSID = CLIMATE_WIFI_SSID;
const char* WIFI_PASSWORD = CLIMATE_WIFI_PASSWORD;
const char* DEVICE_TOKEN = CLIMATE_DEVICE_TOKEN;
const char* API ="https://rcgcerurtrnfccrwcuns.supabase.co/functions/v1/quick-endpoint";
const char* DEVICE_ID = "esp32-kamar";

// ============================================================
// 2. HARDWARE
// ============================================================
#define DHTPIN 4
#define DHTTYPE DHT22
const uint16_t IR_PIN = 5;
const uint16_t IR_RECV_PIN = 6;
const uint16_t kCaptureBufferSize = 1024;
const uint8_t kTimeout = 50;

DHT dht(DHTPIN, DHTTYPE);
IRDaikin128 ac(IR_PIN);
IRrecv irrecv(IR_RECV_PIN, kCaptureBufferSize, kTimeout, true);
decode_results results;
Preferences prefs;

// ============================================================
// 3. ENERGY / MONTHLY BUDGET CONFIGURATION
// ============================================================
const float TARIF_PER_KWH = 1352.0f;
float anggaranBulanRp = 100000.0f;
float limitSiang = 29.0f;
float limitMalam = 28.0f;

// Asumsi Daya Perangkat (Software Estimate)
const float DAYA_COOL_KW = 0.670f;
const float DAYA_FAN_KW  = 0.042f;
const float DAYA_DRY_KW  = 0.380f;  // Placeholder; replace with watt-meter measurement.

// Target Adaptif Siang
const float SUHU_LUAR_PANAS     = 33.0f;

// Jadwal Malam (22:00 - 05:00)
const int JAM_MALAM_MULAI = 22;
const int JAM_MALAM_SELESAI = 5;

// Interval Waktu (Millis)
const unsigned long READ_INTERVAL        = 2500UL;
const unsigned long POST_INTERVAL        = 30000UL;
const unsigned long POLL_INTERVAL        = 1000UL;
const unsigned long LAPOR_INTERVAL       = 1500UL;
const unsigned long WEATHER_INTERVAL     = 300000UL;
const unsigned long WIFI_INTERVAL        = 10000UL;
const unsigned long IR_MIN_INTERVAL      = 3000UL;
const unsigned long AUTO_INTERVAL        = 10000UL;
const unsigned long ENERGY_SAVE_MS       = 300000UL; 
const unsigned long SENSOR_STALE_MS      = 15000UL;

// ============================================================
// PERBAIKAN UTAMA: PROTEKSI SHORT-CYCLE & HOLD MODE DIPERKETAT
// ============================================================
// Kompresor minimal nyala 5 menit & minimal mati 5 menit agar tidak gampang gonta-ganti
const unsigned long MIN_COOL_ON_MS   = 5UL * 60UL * 1000UL; 
const unsigned long MIN_COOL_OFF_MS  = 5UL * 60UL * 1000UL; 
// Minimal tahan di mode yang sama selama 4 menit agar tidak bolak-balik Cool <-> Fan dalam 1 menit
const unsigned long MIN_MODE_HOLD_MS = 4UL * 60UL * 1000UL; 
const unsigned long THERMAL_BURST_COOL_MS = 10UL * 60UL * 1000UL;
const unsigned long THERMAL_BURST_FAN_MS = 15UL * 60UL * 1000UL;

const int JUMLAH_SAMPEL = 5;

// ============================================================
// 4. SENSOR STATE
// ============================================================
float sampelSuhu[JUMLAH_SAMPEL] = {NAN, NAN, NAN, NAN, NAN};
float sampelRH[JUMLAH_SAMPEL] = {NAN, NAN, NAN, NAN, NAN};
int indeksSampel = 0;
int jumlahSampel = 0;
float suhuKamar = NAN;
float kelembapanKamar = NAN;
unsigned long waktuSensorValid = 0;

// ============================================================
// 5. AC / CONTROL STATE
// ============================================================
uint8_t suhuTarget = 26;
uint8_t modeAC = kDaikin128Cool;
uint8_t kecepatanKipas = kDaikin128FanAuto;

bool swing = false;
bool quiet = false;
bool turbo = false;
bool sleepMode = false;

bool statusDayaDiketahui = false; 
bool targetDayaON = false;
bool kompresorDiperkirakanAktif = false;
bool modeKontrolAuto = true;
bool sinkronAwal = false;

String keputusanTerakhir = "Menunggu data sensor";
String modeJadwal = "init";
long revTerakhir = -1;
bool perluLapor = false;

unsigned long waktuIRTerakhir = 0;
unsigned long waktuMulaiDayaON = 0;
unsigned long waktuMulaiDayaOFF = 0;
unsigned long waktuMulaiKompresor = 0;
unsigned long waktuKompresorBerhenti = 0;
unsigned long waktuMulaiMode = 0; // Timer pelacak durasi mode aktif
bool timerDayaDiinisialisasi = false;
bool thermalBurstCooling = false;
bool thermalFanCooldown = false;
unsigned long thermalBurstStartMs = 0;
unsigned long thermalFanStartMs = 0;

bool irTertunda = false;
bool irToggleDayaTertunda = false;
bool acCommandTertunda = false;
bool dayaTertunda = false;
uint8_t modeTertunda = kDaikin128Cool;
uint8_t suhuTertunda = 26;
uint8_t kipasTertunda = kDaikin128FanAuto;
bool swingTertunda = false;
bool quietTertunda = false;
bool turboTertunda = false;
bool sleepTertunda = false;

// ============================================================
// 6. MONTHLY ENERGY STATE
// ============================================================
float kWhCoolBulanIni = 0.0f;
float kWhDryBulanIni = 0.0f;
float kWhFanBulanIni = 0.0f;
float kWhLainBulanIni = 0.0f;
uint32_t kunciBulanTerakhir = 0;
unsigned long energyTickMs = 0;
unsigned long energySaveMs = 0;

float kwhTotalAwalHari = -1.0f;
int hariTerakhir = -1;

// ============================================================
// 7. WEATHER STATE
// ============================================================
float suhuLuar = NAN;
float rhLuar = NAN;
bool cuacaValid = false;
unsigned long waktuCuaca = 0;

// ============================================================
// 8. SYSTEM TIMERS
// ============================================================
unsigned long timerSensor = 0;
unsigned long timerPost = 0;
unsigned long timerPoll = 0;
unsigned long timerLapor = 0;
unsigned long timerCuaca = 0;
unsigned long timerAuto = 0;
unsigned long timerWiFi = 0;

void simpanDataNVS();
float targetAdaptifSiang();

float targetTotalKwhBulanan() {
  return anggaranBulanRp / TARIF_PER_KWH;
}

// ============================================================
// 9. UTILITIES & DIAGNOSTICS
// ============================================================
bool sensorSegar() {
  return !isnan(suhuKamar) && !isnan(kelembapanKamar) &&
         (millis() - waktuSensorValid < SENSOR_STALE_MS);
}

float trimmedMean(float* data, int count) {
  if (count <= 0) return NAN;
  float temp[JUMLAH_SAMPEL];
  for (int i = 0; i < count; i++) temp[i] = data[i];

  for (int i = 0; i < count - 1; i++) {
    for (int j = 0; j < count - i - 1; j++) {
      if (temp[j] > temp[j + 1]) {
        float t = temp[j]; temp[j] = temp[j + 1]; temp[j + 1] = t;
      }
    }
  }

  if (count < JUMLAH_SAMPEL) {
    float sum = 0;
    for (int i = 0; i < count; i++) sum += temp[i];
    return sum / count;
  }

  float sum = 0;
  for (int i = 1; i < count - 1; i++) sum += temp[i];
  return sum / (count - 2);
}

void bacaSensor() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();

  if (isnan(t) || isnan(h) || t < -40 || t > 80 || h < 0 || h > 100) {
    Serial.println("[DHT22] Pembacaan sensor tidak valid.");
    return;
  }

  sampelSuhu[indeksSampel] = t;
  sampelRH[indeksSampel] = h;
  indeksSampel = (indeksSampel + 1) % JUMLAH_SAMPEL;
  if (jumlahSampel < JUMLAH_SAMPEL) jumlahSampel++;

  suhuKamar = trimmedMean(sampelSuhu, jumlahSampel);
  kelembapanKamar = trimmedMean(sampelRH, jumlahSampel);
  waktuSensorValid = millis();
}

bool waktuValid(struct tm* out) {
  return getLocalTime(out, 50) && out->tm_year >= (2024 - 1900);
}

uint32_t kunciBulan(const struct tm& t) {
  return (uint32_t)(t.tm_year + 1900) * 100UL + (uint32_t)(t.tm_mon + 1);
}

int getHariDalamBulan(const struct tm& t) {
  int tahun = t.tm_year + 1900;
  int bulan = t.tm_mon + 1;
  if (bulan == 2) {
    bool kabisat = ((tahun % 4 == 0) && (tahun % 100 != 0)) || (tahun % 400 == 0);
    return kabisat ? 29 : 28;
  }
  if (bulan == 4 || bulan == 6 || bulan == 9 || bulan == 11) return 30;
  return 31;
}

bool dalamJadwalMalam(const struct tm& t) {
  return (t.tm_hour >= JAM_MALAM_MULAI || t.tm_hour < JAM_MALAM_SELESAI);
}

String namaMode(uint8_t mode) {
  if (mode == kDaikin128Cool) return "cool";
  if (mode == kDaikin128Dry) return "dry";
  if (mode == kDaikin128Fan) return "fan";
  if (mode == kDaikin128Heat) return "heat";
  return "cool";
}

uint8_t konversiMode(String mode) {
  mode.trim(); mode.toLowerCase();
  if (mode == "dry") return kDaikin128Dry;
  if (mode == "fan") return kDaikin128Fan;
  if (mode == "heat") return kDaikin128Heat;
  return kDaikin128Cool;
}

uint8_t konversiKipas(String kipas) {
  kipas.trim(); kipas.toLowerCase();
  if (kipas == "low") return kDaikin128FanLow;
  if (kipas == "med" || kipas == "medium") return kDaikin128FanMed;
  if (kipas == "high") return kDaikin128FanHigh;
  return kDaikin128FanAuto;
}

String namaKipas(uint8_t kipas) {
  if (kipas == kDaikin128FanLow) return "low";
  if (kipas == kDaikin128FanMed) return "med";
  if (kipas == kDaikin128FanHigh) return "high";
  return "auto";
}

bool irSiap() {
  return waktuIRTerakhir == 0 || millis() - waktuIRTerakhir >= IR_MIN_INTERVAL;
}

// ============================================================
// 10. UNIFIED ACTUATION GATE & STRICT TIMER GUARD
// ============================================================
bool modePakaiKompresor(uint8_t mode) {
  return mode == kDaikin128Cool || mode == kDaikin128Dry;
}

bool validasiTimerGuard(bool dayaBaru, uint8_t modeBaru) {
  if (!timerDayaDiinisialisasi) return true;
  unsigned long now = millis();

  bool kompresorAkanAktif = dayaBaru && modePakaiKompresor(modeBaru);
  if (kompresorAkanAktif && thermalFanCooldown &&
      now - thermalFanStartMs < THERMAL_BURST_FAN_MS) {
    return false;
  }
  if (kompresorAkanAktif && thermalBurstCooling &&
      (modeBaru != kDaikin128Cool ||
       now - thermalBurstStartMs >= THERMAL_BURST_COOL_MS)) {
    return false;
  }

  // Proteksi 1: Kompresor baru boleh OFF jika sudah nyala minimal 5 menit (MIN_COOL_ON_MS)
  if (kompresorDiperkirakanAktif &&
      (!dayaBaru || !modePakaiKompresor(modeBaru))) {
    if (now - waktuMulaiKompresor < MIN_COOL_ON_MS) {
      return false; // Tolak! Belum waktunya kompresor mati
    }
  }

  // Proteksi 2: Kompresor baru boleh ON jika sebelumnya sudah mati minimal 5 menit (MIN_COOL_OFF_MS)
  if (kompresorAkanAktif && !kompresorDiperkirakanAktif) {
    if (now - waktuKompresorBerhenti < MIN_COOL_OFF_MS) {
      return false; // Tolak! Mencegah short-cycle kompresor
    }
  }

  // Proteksi 3: Hold Mode (Mencegah pergantian mode terlalu cepat)
  bool perubahanModeAktif = (modeBaru != modeAC);
  if (perubahanModeAktif && (now - waktuMulaiMode < MIN_MODE_HOLD_MS)) {
    return false; // Tolak! Mode harus bertahan minimal 4 menit
  }

  return true;
}

void kirimFrameIRActual(bool toggleDaya) {
  ac.setPowerToggle(toggleDaya);
  ac.setTemp(suhuTarget);
  ac.setMode(modeAC);
  ac.setFan(kecepatanKipas);
  ac.setSwingVertical(swing);
  ac.setQuiet(quiet);
  ac.setPowerful(turbo);
  ac.setSleep(sleepMode);

  irrecv.pause();
  ac.send();
  irrecv.resume();
  ac.setPowerToggle(false);
  waktuIRTerakhir = millis();
  Serial.printf("[IR TX] power=%s toggle=%s mode=%s temp=%u fan=%s\n",
                targetDayaON ? "ON" : "OFF",
                toggleDaya ? "yes" : "no",
                namaMode(modeAC).c_str(), suhuTarget,
                namaKipas(kecepatanKipas).c_str());
}

bool eksekusiPengaturanAC(bool dayaBaru, uint8_t modeBaru, uint8_t tempBaru, 
                         uint8_t fanBaru, bool swingBaru, bool quietBaru, 
                         bool turboBaru, bool sleepBaru, bool paksaKirim) {
  
  // Jika status daya belum diketahui, kita set default menjadi true (asumsi user ingin mengontrol)
  // atau biarkan jika dalam mode AUTO ketat.
  if (!statusDayaDiketahui) {
    statusDayaDiketahui = true; // Auto-assume agar tidak tertahan terus
    targetDayaON = dayaBaru;
  }

  if (!validasiTimerGuard(dayaBaru, modeBaru)) {
    keputusanTerakhir = "Aksi ditolak: Melanggar Proteksi Timer Guard / Min Hold Mode";
    if (!acCommandTertunda) {
      Serial.printf(
          "[IR GUARD] Perintah ditunda: power=%s mode=%s; tidak ada frame IR sampai timer aman.\n",
          dayaBaru ? "ON" : "OFF", namaMode(modeBaru).c_str());
    }
    acCommandTertunda = true;
    dayaTertunda = dayaBaru;
    modeTertunda = modeBaru;
    suhuTertunda = tempBaru;
    kipasTertunda = fanBaru;
    swingTertunda = swingBaru;
    quietTertunda = quietBaru;
    turboTertunda = turboBaru;
    sleepTertunda = sleepBaru;
    return false;
  }
  acCommandTertunda = false;

  bool perubahanDaya = (dayaBaru != targetDayaON);
  bool perubahanState = perubahanDaya || (modeBaru != modeAC) || (tempBaru != suhuTarget) ||
                        (fanBaru != kecepatanKipas) || (swingBaru != swing) ||
                        (quietBaru != quiet) || (turboBaru != turbo) || (sleepBaru != sleepMode);

  if (!perubahanState && !paksaKirim) return true;

  unsigned long now = millis();

  targetDayaON = dayaBaru;
  if (modeAC != modeBaru) {
    modeAC = modeBaru;
    waktuMulaiMode = now; 
  }
  suhuTarget = tempBaru;
  quiet = quietBaru;
  turbo = turboBaru;
  if (quiet && turbo) turbo = false;
  if (!quiet && !turbo) {
    kecepatanKipas = fanBaru;
  }
  swing = swingBaru;
  sleepMode = sleepBaru;

  bool kompresorAktifBaru = targetDayaON && modePakaiKompresor(modeAC);
  if (kompresorAktifBaru && !kompresorDiperkirakanAktif) {
    waktuMulaiKompresor = now;
  }
  if (!kompresorAktifBaru && kompresorDiperkirakanAktif) {
    waktuKompresorBerhenti = now;
  }
  kompresorDiperkirakanAktif = kompresorAktifBaru;

  if (perubahanDaya) {
    timerDayaDiinisialisasi = true;
    if (targetDayaON) waktuMulaiDayaON = now;
    else waktuMulaiDayaOFF = now;
  }

  // EKSEKUSI PENGIRIMAN IR
  if (irSiap()) {
    kirimFrameIRActual(perubahanDaya != irToggleDayaTertunda);
    irTertunda = false;
    irToggleDayaTertunda = false;
  } else {
    irTertunda = true;
    if (perubahanDaya) irToggleDayaTertunda = !irToggleDayaTertunda;
  }

  perluLapor = true;
  simpanDataNVS();
  return true;
}

void prosesIRReceiver() {
  bool decoded = irrecv.decode(&results);

  if (decoded && (waktuIRTerakhir == 0 ||
       millis() - waktuIRTerakhir >= 1500UL) &&
      results.decode_type == DAIKIN128 && results.bits == 128) {
    IRDaikin128 rx(0);
    rx.setRaw(results.state);

    unsigned long now = millis();
    bool kompresorSebelumnyaAktif = kompresorDiperkirakanAktif;

    // Daikin128 reports a power-toggle flag, not an absolute power state.
    if (rx.getPowerToggle()) {
      targetDayaON = !targetDayaON;
      statusDayaDiketahui = true;
      timerDayaDiinisialisasi = true;
      if (targetDayaON) waktuMulaiDayaON = now;
      else waktuMulaiDayaOFF = now;
    }

    uint8_t modeBaru = rx.getMode();
    if (modeBaru == kDaikin128Cool || modeBaru == kDaikin128Dry ||
        modeBaru == kDaikin128Fan || modeBaru == kDaikin128Heat) {
      if (modeBaru != modeAC) {
        modeAC = modeBaru;
        waktuMulaiMode = now;
      }
    }

    uint8_t tempBaru = rx.getTemp();
    if (tempBaru >= 16 && tempBaru <= 30) suhuTarget = tempBaru;

    uint8_t fanBaru = rx.getFan();
    if (fanBaru == kDaikin128FanAuto || fanBaru == kDaikin128FanLow ||
        fanBaru == kDaikin128FanMed || fanBaru == kDaikin128FanHigh) {
      kecepatanKipas = fanBaru;
    }
    swing = rx.getSwingVertical();
    quiet = rx.getQuiet();
    turbo = rx.getPowerful();
    if (quiet && turbo) turbo = false;
    sleepMode = rx.getSleep();

    kompresorDiperkirakanAktif =
        statusDayaDiketahui && targetDayaON && modePakaiKompresor(modeAC);
    if (kompresorDiperkirakanAktif && !kompresorSebelumnyaAktif) {
      waktuMulaiKompresor = now;
    } else if (!kompresorDiperkirakanAktif && kompresorSebelumnyaAktif) {
      waktuKompresorBerhenti = now;
    }

    if (thermalBurstCooling &&
        (!targetDayaON || modeAC != kDaikin128Cool)) {
      thermalBurstCooling = false;
      thermalFanCooldown = true;
      thermalFanStartMs = now;
    }
    simpanDataNVS();
    perluLapor = true;
  }

  if (decoded) irrecv.resume();
}

// ============================================================
// 11. NVS & ENERGY ACCOUNTING (YANG DISELARASKAN)
// ============================================================
void muatDataNVS() {
  prefs.begin("climate8", false);
  kWhCoolBulanIni = prefs.getFloat("kwhCoolM", 0.0f);
  kWhDryBulanIni = prefs.getFloat("kwhDryM", 0.0f);
  kWhFanBulanIni = prefs.getFloat("kwhFanM", 0.0f);
  kWhLainBulanIni = prefs.getFloat("kwhOthM", 0.0f);
  kunciBulanTerakhir = prefs.getUInt("monthKey", 0);
  statusDayaDiketahui = prefs.getBool("known", true);
  targetDayaON = prefs.getBool("power", false);
  modeKontrolAuto = prefs.getBool("auto", true);
  suhuTarget = prefs.getUChar("target", 26);
  modeAC = prefs.getUChar("acMode", kDaikin128Cool);
  kecepatanKipas = prefs.getUChar("fan", kDaikin128FanAuto);
  swing = prefs.getBool("swing", false);
  quiet = prefs.getBool("quiet", false);
  turbo = prefs.getBool("turbo", false);
  sleepMode = prefs.getBool("sleep", false);
  anggaranBulanRp = prefs.getFloat("budgetRp", 100000.0f);
  limitSiang = prefs.getFloat("limitDay", 29.0f);
  limitMalam = prefs.getFloat("limitNight", 28.0f);
  prefs.end();

  if (suhuTarget < 16 || suhuTarget > 30) suhuTarget = 26;
  if (!isfinite(anggaranBulanRp) || anggaranBulanRp < 10000.0f) anggaranBulanRp = 100000.0f;
  if (!isfinite(limitSiang) || limitSiang < 16.0f || limitSiang > 35.0f) limitSiang = 29.0f;
  if (!isfinite(limitMalam) || limitMalam < 16.0f || limitMalam > 35.0f) limitMalam = 28.0f;
  if (modeAC != kDaikin128Cool && modeAC != kDaikin128Dry &&
      modeAC != kDaikin128Fan && modeAC != kDaikin128Heat) modeAC = kDaikin128Cool;
  if (kecepatanKipas != kDaikin128FanAuto &&
      kecepatanKipas != kDaikin128FanLow &&
      kecepatanKipas != kDaikin128FanMed &&
      kecepatanKipas != kDaikin128FanHigh) {
    kecepatanKipas = kDaikin128FanAuto;
  }
  if (quiet && turbo) turbo = false;

  timerDayaDiinisialisasi = false;
  kompresorDiperkirakanAktif =
      targetDayaON && modePakaiKompresor(modeAC);
}

void simpanDataNVS() {
  prefs.begin("climate8", false);
  prefs.putFloat("kwhCoolM", kWhCoolBulanIni);
  prefs.putFloat("kwhDryM", kWhDryBulanIni);
  prefs.putFloat("kwhFanM", kWhFanBulanIni);
  prefs.putFloat("kwhOthM", kWhLainBulanIni);
  prefs.putUInt("monthKey", kunciBulanTerakhir);
  prefs.putBool("known", statusDayaDiketahui);
  prefs.putBool("power", targetDayaON);
  prefs.putBool("auto", modeKontrolAuto);
  prefs.putUChar("target", suhuTarget);
  prefs.putUChar("acMode", modeAC);
  prefs.putUChar("fan", kecepatanKipas);
  prefs.putBool("swing", swing);
  prefs.putBool("quiet", quiet);
  prefs.putBool("turbo", turbo);
  prefs.putBool("sleep", sleepMode);
  prefs.putFloat("budgetRp", anggaranBulanRp);
  prefs.putFloat("limitDay", limitSiang);
  prefs.putFloat("limitNight", limitMalam);
  prefs.end();
}

void resetEnergiBulanan(uint32_t key) {
  kWhCoolBulanIni = 0.0f;
  kWhDryBulanIni = 0.0f;
  kWhFanBulanIni = 0.0f;
  kWhLainBulanIni = 0.0f;
  kunciBulanTerakhir = key;
  kwhTotalAwalHari = 0.0f;
  prefs.begin("climate8", false);
  prefs.putFloat("kwhDayStart", 0.0f);
  prefs.end();
  simpanDataNVS();
}

float hitungKwhTerpakaiHariIni(float totalKwh, const struct tm* local) {
  if (kwhTotalAwalHari < 0.0f) {
    prefs.begin("climate8", false);
    kwhTotalAwalHari = prefs.getFloat("kwhDayStart", -1.0f);
    hariTerakhir = prefs.getInt("lastDay", -1);
    prefs.end();
  }

  if (local && (hariTerakhir != local->tm_mday ||
                kwhTotalAwalHari < 0.0f)) {
    hariTerakhir = local->tm_mday;
    kwhTotalAwalHari = totalKwh;
    prefs.begin("climate8", false);
    prefs.putFloat("kwhDayStart", kwhTotalAwalHari);
    prefs.putInt("lastDay", hariTerakhir);
    prefs.end();
  } else if (!local && kwhTotalAwalHari < 0.0f) {
    kwhTotalAwalHari = totalKwh;
  }

  float usedToday = totalKwh - kwhTotalAwalHari;
  if (usedToday < 0.0f) {
    usedToday = 0.0f;
    kwhTotalAwalHari = totalKwh;
    if (local) {
      prefs.begin("climate8", false);
      prefs.putFloat("kwhDayStart", kwhTotalAwalHari);
      prefs.putInt("lastDay", hariTerakhir);
      prefs.end();
    }
  }
  return usedToday;
}

void perbaruiEnergi() {
  unsigned long nowMs = millis();
  if (energyTickMs == 0) {
    energyTickMs = nowMs;
    return;
  }

  unsigned long elapsed = nowMs - energyTickMs;
  energyTickMs = nowMs;

  if (elapsed > 120000UL) elapsed = 120000UL;

  struct tm local;
  if (waktuValid(&local)) {
    uint32_t currentMonthKey = kunciBulan(local);
    if (kunciBulanTerakhir == 0) kunciBulanTerakhir = currentMonthKey;
    else if (currentMonthKey != kunciBulanTerakhir) resetEnergiBulanan(currentMonthKey);
  }

  // Akuntansi daya berjalan jika status AC menyala
  if (statusDayaDiketahui && targetDayaON) {
    float hours = elapsed / 3600000.0f;
    
    if (modeAC == kDaikin128Cool) {
      kWhCoolBulanIni += hours * DAYA_COOL_KW;
    } else if (modeAC == kDaikin128Dry) {
      kWhDryBulanIni += hours * DAYA_DRY_KW;
    } else {
      kWhFanBulanIni += hours * DAYA_FAN_KW;
    }
  }

  if (nowMs - energySaveMs >= ENERGY_SAVE_MS) {
    energySaveMs = nowMs;
    simpanDataNVS();
  }
}

void layaniTertunda() {
  if (acCommandTertunda) {
    bool daya = dayaTertunda;
    uint8_t mode = modeTertunda;
    uint8_t suhu = suhuTertunda;
    uint8_t kipas = kipasTertunda;
    bool swingBaru = swingTertunda;
    bool quietBaru = quietTertunda;
    bool turboBaru = turboTertunda;
    bool sleepBaru = sleepTertunda;
    acCommandTertunda = false;
    eksekusiPengaturanAC(daya, mode, suhu, kipas, swingBaru,
                         quietBaru, turboBaru, sleepBaru, false);
  }

  if (irTertunda && irSiap()) {
    kirimFrameIRActual(irToggleDayaTertunda);
    irTertunda = false;
    irToggleDayaTertunda = false;
  }
}

// ============================================================
// 12. HTTPS
// ============================================================
bool kirimPOST(JsonDocument& request, String& response) {
  if (WiFi.status() != WL_CONNECTED) return false;

  bool telemetryRequest = request["action"].as<String>() == "sensor";
  WiFiClientSecure client;
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setConnectTimeout(telemetryRequest ? 1500 : 2500);
  http.setTimeout(telemetryRequest ? 2000 : 3500);
  if (!http.begin(client, API)) return false;

  http.addHeader("Content-Type", "application/json");
  http.addHeader("x-device-token", DEVICE_TOKEN);

  String payload;
  serializeJson(request, payload);
  int code = http.POST(payload);
  response = http.getString();
  http.end();

  if (code >= 200 && code < 300) {
    return true;
  }
  return false;
}

void kirimDataSensor() {
  if (!sensorSegar()) return;

  float totalKwhBulan =
      kWhCoolBulanIni + kWhDryBulanIni + kWhFanBulanIni + kWhLainBulanIni;

  JsonDocument data;
  data["action"] = "sensor";
  data["device_id"] = DEVICE_ID;
  data["suhu"] = suhuKamar;
  data["kelembapan"] = kelembapanKamar;
  data["control_mode"] = modeKontrolAuto ? "auto" : "manual";
  data["desired_power"] = statusDayaDiketahui ? targetDayaON : false;
  data["ac_temp_command"] = suhuTarget;
  data["ac_mode_command"] = namaMode(modeAC);
  data["last_action"] = keputusanTerakhir;
  data["schedule"] = modeJadwal;
  data["est_kwh_bulan_ini"] = totalKwhBulan;
  data["budget_rp_bulan"] = anggaranBulanRp;
  data["est_biaya_bulan_ini"] = totalKwhBulan * TARIF_PER_KWH;

  String response;
  kirimPOST(data, response);
}

void isiState(JsonObject o) {
  o["power"] = statusDayaDiketahui ? targetDayaON : false;
  o["temp"] = suhuTarget;
  o["ac_mode"] = namaMode(modeAC);
  o["fan"] = namaKipas(kecepatanKipas);
  o["swing"] = swing;
  o["quiet"] = quiet;
  o["turbo"] = turbo;
  o["sleep"] = sleepMode;
  o["mode"] = modeKontrolAuto ? "auto" : "manual";
  o["sync_power"] = false;
  o["reset_kwh"] = false;
  o["schedule"] = modeJadwal;
  
  float totalKwhBulan =
      kWhCoolBulanIni + kWhDryBulanIni + kWhFanBulanIni + kWhLainBulanIni;
  float sisaKwhBulanan =
      fmaxf(0.0f, targetTotalKwhBulanan() - totalKwhBulan);
  struct tm local;
  bool NTP_OK = waktuValid(&local);
  int hariTotal = 30;
  int sisaHari = 30;
  if (NTP_OK) {
    hariTotal = getHariDalamBulan(local);
    sisaHari = max(1, hariTotal - (int)local.tm_mday + 1);
  }
  float jatahHariIniKwh = sisaKwhBulanan / (float)sisaHari;
  float kwhTerpakaiHariIni =
      hitungKwhTerpakaiHariIni(totalKwhBulan, NTP_OK ? &local : nullptr);
  float sisaKwhHarian =
      fmaxf(0.0f, jatahHariIniKwh - kwhTerpakaiHariIni);

  o["est_kwh_bulan_ini"] = totalKwhBulan;
  o["est_biaya_bulan_ini"] = totalKwhBulan * TARIF_PER_KWH;
  o["budget_rp_bulan"] = anggaranBulanRp;
  o["limit_siang"] = limitSiang;
  o["limit_malam"] = limitMalam;
  o["sisa_kwh_bulanan"] = sisaKwhBulanan;
  o["sisa_biaya_bulanan"] = sisaKwhBulanan * TARIF_PER_KWH;
  o["sisa_kwh_harian"] = sisaKwhHarian;
  o["sisa_biaya_harian"] = sisaKwhHarian * TARIF_PER_KWH;
}
void terapkanStateCloud(JsonObject s, bool kirimIR) {
  long incomingRev = s["rev"] | revTerakhir;
  if (incomingRev < revTerakhir) return;
  revTerakhir = incomingRev;

  // --- TAMBAHKAN BLOK INI AGAR TIDAK MENGIRIM IR SAAT RESET ---
  if (s["reset_kwh"].is<bool>() && s["reset_kwh"].as<bool>()) {
    resetEnergiBulanan(kunciBulanTerakhir);
    perluLapor = true;
    Serial.println("[RESET] Data kWh bulanan berhasil di-reset via Cloud Web!");
    return; // Langsung keluar, TIDAK mengeksekusi IR!
  }
  // -----------------------------------------------------------

  bool dayaTujuan = targetDayaON;
  uint8_t modeTujuan = modeAC;
  uint8_t tempTujuan = suhuTarget;
  uint8_t fanTujuan = kecepatanKipas;
  bool swingTujuan = swing;
  bool quietTujuan = quiet;
  bool turboTujuan = turbo;
  bool sleepTujuan = sleepMode;

  bool settingsChanged = false;
  if (s["mode"].is<const char*>()) {
    String m = s["mode"].as<String>();
    m.trim(); m.toLowerCase();
    if (m == "auto" || m == "manual") {
      modeKontrolAuto = (m == "auto");
    }
  }

  if (!s["budget_rp_bulan"].isNull()) {
    float value = s["budget_rp_bulan"].as<float>();
    if (isfinite(value) && value >= 10000.0f && value != anggaranBulanRp) {
      anggaranBulanRp = value;
      settingsChanged = true;
    }
  }
  if (!s["limit_siang"].isNull()) {
    float value = s["limit_siang"].as<float>();
    if (isfinite(value) && value >= 16.0f && value <= 35.0f && value != limitSiang) {
      limitSiang = value;
      settingsChanged = true;
    }
  }
  if (!s["limit_malam"].isNull()) {
    float value = s["limit_malam"].as<float>();
    if (isfinite(value) && value >= 16.0f && value <= 35.0f && value != limitMalam) {
      limitMalam = value;
      settingsChanged = true;
    }
  }
  if (settingsChanged) simpanDataNVS();

  if (s["temp"].is<int>()) {
    int t = s["temp"].as<int>();
    if (t >= 16 && t <= 30) tempTujuan = t;
  }
  if (s["ac_mode"].is<const char*>()) {
    modeTujuan = konversiMode(s["ac_mode"].as<String>());
  }
  if (s["fan"].is<const char*>()) {
    fanTujuan = konversiKipas(s["fan"].as<String>());
  }
  if (s["swing"].is<bool>()) swingTujuan = s["swing"];
  if (s["quiet"].is<bool>()) quietTujuan = s["quiet"];
  if (s["turbo"].is<bool>()) turboTujuan = s["turbo"];
  if (s["sleep"].is<bool>()) sleepTujuan = s["sleep"];

  if (!modeKontrolAuto && s["power"].is<bool>()) {
    dayaTujuan = s["power"].as<bool>();
  }

  eksekusiPengaturanAC(dayaTujuan, modeTujuan, tempTujuan, fanTujuan, 
                       swingTujuan, quietTujuan, turboTujuan, sleepTujuan, kirimIR);
}

bool laporStatus() {
  JsonDocument req;
  req["action"] = "report_state";
  req["device_id"] = DEVICE_ID;
  req["base_rev"] = revTerakhir;
  JsonObject state = req["state"].to<JsonObject>();
  isiState(state);

  String response;
  if (!kirimPOST(req, response)) return false;

  JsonDocument d;
  if (deserializeJson(d, response)) return false;

  if (d["conflict"] | false) {
    if (d["state"].is<JsonObject>()) {
      JsonObject cloudState = d["state"].as<JsonObject>();
      bool resetPending = cloudState["reset_kwh"] | false;
      terapkanStateCloud(cloudState, false);
      perluLapor = resetPending;
    } else {
      perluLapor = false;
    }
    return true;
  }

  if (d["rev"].is<long>()) revTerakhir = d["rev"].as<long>();
  perluLapor = false;
  return true;
}

void pollingPerintah() {
  if (perluLapor) return;

  JsonDocument request;
  request["action"] = "get_state";
  request["device_id"] = DEVICE_ID;
  request["since_rev"] = revTerakhir;

  String response;
  if (!kirimPOST(request, response)) return;

  JsonDocument data;
  if (deserializeJson(data, response)) return;
  if (!data["state"].is<JsonObject>()) return;

  JsonObject s = data["state"].as<JsonObject>();
  long rev = s["rev"] | 0L;
  if (rev <= revTerakhir) return;

  terapkanStateCloud(s, sinkronAwal);
  sinkronAwal = true;
}

// ============================================================
// 13. WEATHER
// ============================================================
bool perbaruiCuaca() {
  if (WiFi.status() != WL_CONNECTED) return false;

  String url = "https://api.open-meteo.com/v1/forecast?latitude=-7.551&longitude=110.742&current=temperature_2m,relative_humidity_2m&timezone=Asia%2FJakarta";
  WiFiClientSecure client;
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setConnectTimeout(1500);
  http.setTimeout(2000);
  if (!http.begin(client, url)) return false;

  int code = http.GET();
  String response = http.getString();
  http.end();
  if (code != 200) return false;

  JsonDocument data;
  if (deserializeJson(data, response)) return false;
  if (data["current"]["temperature_2m"].isNull()) return false;

  suhuLuar = data["current"]["temperature_2m"].as<float>();
  rhLuar = data["current"]["relative_humidity_2m"] | NAN;
  cuacaValid = !isnan(suhuLuar);
  waktuCuaca = millis();
  return cuacaValid;
}

// ============================================================
// 14. AUTO CONTROL V8
// ============================================================
float targetAdaptifSiang() {
  bool panasKamar = sensorSegar() && suhuKamar >= limitSiang;
  bool panasLuar = cuacaValid && (millis() - waktuCuaca < 3600000UL) &&
                   suhuLuar >= SUHU_LUAR_PANAS;
  bool panas = panasKamar || panasLuar;

  if (anggaranBulanRp <= 75000.0f) return panas ? 27.5f : 28.0f;
  if (anggaranBulanRp <= 150000.0f) return panas ? 26.0f : 27.0f;
  return panas ? 25.0f : 26.0f;
}

void catatKeputusanOtomatis(const String& pesan) {
  if (!acCommandTertunda) keputusanTerakhir = pesan;
}

void kontrolOtomatis() {
  if (!modeKontrolAuto) return;

  if (!statusDayaDiketahui) {
    keputusanTerakhir = "AUTO ditahan: Status daya fisik AC UNKNOWN (Lakukan SYNC ON/OFF)";
    return;
  }
  if (!sensorSegar()) {
    keputusanTerakhir = "AUTO ditahan: Sensor DHT22 tidak segar atau terputus";
    return;
  }

  struct tm local;
  bool clockOk = waktuValid(&local);
  
  if (!clockOk) {
    modeJadwal = "fallback_safe";
    eksekusiPengaturanAC(targetDayaON, kDaikin128Cool, 26, kecepatanKipas, swing, quiet, turbo, sleepMode, false);
    keputusanTerakhir = "Fallback Mode: Menunggu Sinkronisasi Jam NTP";
    return;
  }

  bool malam = dalamJadwalMalam(local);
  modeJadwal = malam ? "night_eco" : "day_comfort";

  float totalKwhBulanIni =
      kWhCoolBulanIni + kWhDryBulanIni + kWhFanBulanIni + kWhLainBulanIni;
  float totalBiayaBulanIni = totalKwhBulanIni * TARIF_PER_KWH;
  float sisaKwhBulanan =
      fmaxf(0.0f, targetTotalKwhBulanan() - totalKwhBulanIni);
  int hariTotal = getHariDalamBulan(local);
  int sisaHari = max(1, hariTotal - (int)local.tm_mday + 1);
  float jatahHariIniKwh = sisaKwhBulanan / (float)sisaHari;
  float kwhTerpakaiHariIni =
      hitungKwhTerpakaiHariIni(totalKwhBulanIni, &local);
  float sisaKwhHariIni =
      fmaxf(0.0f, jatahHariIniKwh - kwhTerpakaiHariIni);
  float rasioSisaHarian = jatahHariIniKwh > 0.0f
      ? sisaKwhHariIni / jatahHariIniKwh
      : 0.0f;

  uint8_t tier = rasioSisaHarian > 0.60f ? 1 :
      (rasioSisaHarian > 0.30f ? 2 :
       (rasioSisaHarian > 0.10f ? 3 : 4));
  float target = targetAdaptifSiang();
  float targetCoolTier2 = target + 0.5f;
  uint8_t suhuKirim = (uint8_t)roundf(target);
  uint8_t suhuCoolTier2 = (uint8_t)roundf(targetCoolTier2);

  if (totalBiayaBulanIni >= anggaranBulanRp) {
    bool offDiterima =
        eksekusiPengaturanAC(false, modeAC, suhuTarget, kecepatanKipas,
                             swing, quiet, turbo, sleepMode, false);
    keputusanTerakhir = String("DARURAT: Anggaran Rp") +
        String(anggaranBulanRp, 0) + (offDiterima
            ? " tercapai; perintah OFF diterapkan."
            : " tercapai; OFF menunggu Timer Guard.");
    return;
  }

  if (thermalBurstCooling &&
      (tier != 3 || malam || !targetDayaON || modeAC != kDaikin128Cool ||
       suhuKamar < 29.0f ||
       millis() - thermalBurstStartMs >= THERMAL_BURST_COOL_MS)) {
    eksekusiPengaturanAC(true, kDaikin128Fan, suhuKirim, kecepatanKipas,
                         swing, quiet, turbo, sleepMode, false);
    if (targetDayaON && modeAC == kDaikin128Fan) {
      thermalBurstCooling = false;
      thermalFanCooldown = true;
      thermalFanStartMs = millis();
    } else {
      keputusanTerakhir =
          "Thermal burst: menunggu Timer Guard sebelum kembali ke FAN";
      return;
    }
  }

  if (thermalFanCooldown) {
    if (millis() - thermalFanStartMs < THERMAL_BURST_FAN_MS) {
      eksekusiPengaturanAC(true, kDaikin128Fan, suhuKirim, kecepatanKipas,
                           swing, quiet, turbo, sleepMode, false);
      catatKeputusanOtomatis("Tier 3: FAN wajib setelah thermal burst");
      return;
    }
    thermalFanCooldown = false;
  }

  if (tier == 1) {
    if (malam) {
      if (suhuKamar >= limitMalam) {
        eksekusiPengaturanAC(true, kDaikin128Cool, 27, kecepatanKipas,
                             swing, quiet, turbo, sleepMode, false);
        catatKeputusanOtomatis(
            "Tier 1 malam: suhu melewati limit; meminta COOL");
      } else {
        eksekusiPengaturanAC(true, kDaikin128Fan, 27, kecepatanKipas,
                             swing, quiet, turbo, sleepMode, false);
        catatKeputusanOtomatis("Tier 1 malam: FAN sebagai mode default");
      }
      return;
    }

    if (suhuKamar >= target + 1.0f) {
      eksekusiPengaturanAC(true, kDaikin128Cool, suhuKirim,
                           kecepatanKipas, swing, quiet, turbo, sleepMode,
                           false);
      catatKeputusanOtomatis(
          "Tier 1 siang: suhu di atas target; meminta COOL");
    } else if (targetDayaON && suhuKamar <= target) {
      eksekusiPengaturanAC(true, kDaikin128Fan, suhuKirim,
                           kecepatanKipas, swing, quiet, turbo, sleepMode,
                           false);
      catatKeputusanOtomatis(
          "Tier 1 siang: target tercapai; kembali ke FAN");
    } else {
      catatKeputusanOtomatis(
          "Tier 1 siang: mempertahankan kondisi AC saat ini");
    }
    return;
  }

  if (tier == 2) {
    if (malam) {
      eksekusiPengaturanAC(true, kDaikin128Fan, 27, kecepatanKipas,
                           swing, quiet, turbo, sleepMode, false);
      catatKeputusanOtomatis("Tier 2 malam: FAN sebagai mode default");
      return;
    }

    if (kelembapanKamar >= 75.0f && suhuKamar >= target &&
        suhuKamar <= target + 2.0f) {
      eksekusiPengaturanAC(true, kDaikin128Dry, suhuCoolTier2,
                           kecepatanKipas, swing, quiet, turbo, sleepMode,
                           false);
      catatKeputusanOtomatis(
          "Tier 2 siang: kelembapan tinggi; meminta DRY");
    } else if (suhuKamar >= targetCoolTier2 + 1.0f) {
      eksekusiPengaturanAC(true, kDaikin128Cool, suhuCoolTier2,
                           kecepatanKipas, swing, quiet, turbo, sleepMode,
                           false);
      catatKeputusanOtomatis(
          "Tier 2 siang: target COOL dinaikkan untuk hemat");
    } else if (targetDayaON && suhuKamar <= targetCoolTier2) {
      eksekusiPengaturanAC(true, kDaikin128Fan, suhuCoolTier2,
                           kecepatanKipas, swing, quiet, turbo, sleepMode,
                           false);
      catatKeputusanOtomatis(
          "Tier 2 siang: suhu cukup; menggunakan FAN");
    } else {
      catatKeputusanOtomatis(
          "Tier 2 siang: mempertahankan kondisi AC saat ini");
    }
    return;
  }

  if (tier == 3) {
    if (malam) {
      eksekusiPengaturanAC(true, kDaikin128Fan, suhuKirim, kecepatanKipas,
                           swing, quiet, turbo, sleepMode, false);
      catatKeputusanOtomatis("Tier 3 malam: FAN dikunci");
      return;
    }

    if (targetDayaON && modeAC == kDaikin128Cool &&
        !thermalBurstCooling) {
      thermalBurstCooling = true;
      thermalBurstStartMs = waktuMulaiMode;
    }
    if (!thermalBurstCooling && suhuKamar >= 29.0f) {
      bool accepted = eksekusiPengaturanAC(
          true, kDaikin128Cool, suhuKirim, kecepatanKipas, swing, quiet,
          turbo, sleepMode, false);
      if (accepted && targetDayaON && modeAC == kDaikin128Cool) {
        thermalBurstCooling = true;
        thermalBurstStartMs = waktuMulaiMode;
      }
      catatKeputusanOtomatis(
          "Tier 3 siang: thermal burst COOL dibatasi 10 menit");
    } else if (!thermalBurstCooling) {
      eksekusiPengaturanAC(true, kDaikin128Fan, suhuKirim, kecepatanKipas,
                           swing, quiet, turbo, sleepMode, false);
      catatKeputusanOtomatis(
          "Tier 3 siang: FAN; COOL hanya saat suhu mencapai 29°C");
    } else {
      catatKeputusanOtomatis(
          "Tier 3 siang: thermal burst COOL sedang berlangsung");
    }
    return;
  }

  eksekusiPengaturanAC(true, kDaikin128Fan, suhuKirim, kecepatanKipas,
                       swing, quiet, turbo, sleepMode, false);
  catatKeputusanOtomatis("Tier 4: FAN dikunci hingga anggaran bulanan habis");
}

// ============================================================
// 15. SERIAL COMMANDS
// ============================================================
void cetakStatus() {
  float totalKwh =
      kWhCoolBulanIni + kWhDryBulanIni + kWhFanBulanIni + kWhLainBulanIni;
  // AMBIL WAKTU LOKAL TERKINI
  struct tm local;
  bool clockOk = waktuValid(&local);
  Serial.println("\n--- SMART CLIMATE CONTROL V8 (FINAL STATUS) ---"); 
  // TAMPILKAN JAM DAN TANGGAL
  if (clockOk) {
    Serial.printf("Waktu Sistem     : %02d-%02d-%d %02d:%02d:%02d WIB (NTP Sinkron)\n",
                  local.tm_mday, local.tm_mon + 1, local.tm_year + 1900,
                  local.tm_hour, local.tm_min, local.tm_sec);
  } else {
    Serial.println("Waktu Sistem     : BELUM SINKRON (Menunggu NTP / 1970)");
  }
  Serial.printf("Suhu kamar       : %.2f C\n", suhuKamar);
  Serial.printf("RH kamar         : %.1f %%\n", kelembapanKamar);
  Serial.printf("Suhu luar        : %.1f C\n", suhuLuar);
  Serial.printf("Mode kontrol     : %s\n", modeKontrolAuto ? "AUTO" : "MANUAL");
  Serial.printf("Jadwal           : %s\n", modeJadwal.c_str());
  Serial.printf("Daya diketahui   : %s\n", statusDayaDiketahui ? "YA" : "TIDAK");
  Serial.printf("Perintah daya    : %s\n", targetDayaON ? "ON" : "OFF");
  Serial.printf("Mode AC          : %s\n", namaMode(modeAC).c_str());
  Serial.printf("Target suhu      : %u C\n", suhuTarget);
  Serial.printf("Total kWh Bulan  : %.3f kWh (Software Estimation)\n", totalKwh);
  Serial.printf("Biaya Aktual     : Rp %.0f / Rp %.0f\n", totalKwh * TARIF_PER_KWH, anggaranBulanRp);
  Serial.printf("Keputusan        : %s\n", keputusanTerakhir.c_str());
  Serial.println("----------------------------------------------\n");
}

void prosesSerial() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  String upper = cmd;
  upper.toUpperCase();

  if (upper == "STATUS") {
    cetakStatus();
    return;
  }

  if (upper == "RESET KWH") {
    resetEnergiBulanan(kunciBulanTerakhir);
    perluLapor = true;
    Serial.println("[RESET] Data kWh bulanan berhasil di-reset ke 0.");
    return;
  }

  if (upper == "SYNC ON" || upper == "SYNC OFF") {
    statusDayaDiketahui = true;
    targetDayaON = (upper == "SYNC ON");
    timerDayaDiinisialisasi = true;
    if (targetDayaON) {
      waktuMulaiDayaON = millis();
      kompresorDiperkirakanAktif = modePakaiKompresor(modeAC);
      if (kompresorDiperkirakanAktif) waktuMulaiKompresor = millis();
    } else {
      waktuMulaiDayaOFF = millis();
      if (kompresorDiperkirakanAktif) waktuKompresorBerhenti = millis();
      kompresorDiperkirakanAktif = false;
    }
    irTertunda = false;
    perluLapor = true;
    simpanDataNVS();
    Serial.printf("[SYNC] Status daya diasumsikan %s; tidak mengirim IR.\n", targetDayaON ? "ON" : "OFF");
    return;
  }

  if (upper == "POWER ON" || upper == "POWER OFF") {
    modeKontrolAuto = false;
    eksekusiPengaturanAC(upper == "POWER ON", modeAC, suhuTarget, kecepatanKipas, swing, quiet, turbo, sleepMode, true);
    return;
  }

  if (upper == "AUTO") {
    modeKontrolAuto = true;
    simpanDataNVS();
    perluLapor = true;
    Serial.println("[MODE] AUTO aktif.");
    return;
  }

  if (upper == "MANUAL") {
    modeKontrolAuto = false;
    simpanDataNVS();
    perluLapor = true;
    Serial.println("[MODE] MANUAL aktif.");
    return;
  }

  if (upper.startsWith("TEMP ")) {
    int t = cmd.substring(5).toInt();
    if (t >= 16 && t <= 30) {
      eksekusiPengaturanAC(targetDayaON, modeAC, (uint8_t)t, kecepatanKipas, swing, quiet, turbo, sleepMode, true);
    } else {
      Serial.println("Target suhu harus 16–30 C.");
    }
    return;
  }

  if (upper == "FAN") {
    eksekusiPengaturanAC(targetDayaON, kDaikin128Fan, suhuTarget, kecepatanKipas, swing, quiet, turbo, sleepMode, true);
    return;
  }

  if (upper == "COOL") {
    eksekusiPengaturanAC(targetDayaON, kDaikin128Cool, suhuTarget, kecepatanKipas, swing, quiet, turbo, sleepMode, true);
    return;
  }

  if (upper == "DRY") {
    eksekusiPengaturanAC(targetDayaON, kDaikin128Dry, suhuTarget, kecepatanKipas, swing, quiet, turbo, sleepMode, true);
    return;
  }

  // ============================================================
  // PERINTAH BARU UNTUK KIPAS, SWING, QUIET, TURBO, SLEEP
  // ============================================================

  // 1. Pengaturan Kecepatan Kipas
  if (upper == "FAN AUTO" || upper == "FAN LOW" || upper == "FAN MED" || upper == "FAN HIGH") {
    uint8_t fanBaru = kecepatanKipas;
    if (upper == "FAN AUTO") fanBaru = kDaikin128FanAuto;
    else if (upper == "FAN LOW") fanBaru = kDaikin128FanLow;
    else if (upper == "FAN MED") fanBaru = kDaikin128FanMed;
    else if (upper == "FAN HIGH") fanBaru = kDaikin128FanHigh;

    eksekusiPengaturanAC(targetDayaON, modeAC, suhuTarget, fanBaru, swing, quiet, turbo, sleepMode, true);
    Serial.printf("[FAN] Kipas diubah ke: %s\n", namaKipas(fanBaru).c_str());
    return;
  }

  // 2. Pengaturan Swing Vertical
  if (upper == "SWING ON" || upper == "SWING OFF") {
    bool swingBaru = (upper == "SWING ON");
    eksekusiPengaturanAC(targetDayaON, modeAC, suhuTarget, kecepatanKipas, swingBaru, quiet, turbo, sleepMode, true);
    Serial.printf("[SWING] Swing vertical: %s\n", swingBaru ? "ON" : "OFF");
    return;
  }

  // 3. Pengaturan Quiet Mode (Mode Hening)
  if (upper == "QUIET ON" || upper == "QUIET OFF") {
    bool quietBaru = (upper == "QUIET ON");
    eksekusiPengaturanAC(targetDayaON, modeAC, suhuTarget, kecepatanKipas, swing, quietBaru, turbo, sleepMode, true);
    Serial.printf("[QUIET] Mode Quiet: %s\n", quietBaru ? "ON" : "OFF");
    return;
  }

  // 4. Pengaturan Turbo / Powerful Mode
  if (upper == "TURBO ON" || upper == "TURBO OFF") {
    bool turboBaru = (upper == "TURBO ON");
    eksekusiPengaturanAC(targetDayaON, modeAC, suhuTarget, kecepatanKipas, swing, quiet, turboBaru, sleepMode, true);
    Serial.printf("[TURBO] Mode Powerful/Turbo: %s\n", turboBaru ? "ON" : "OFF");
    return;
  }

  // 5. Pengaturan Sleep Mode
  if (upper == "SLEEP ON" || upper == "SLEEP OFF") {
    bool sleepBaru = (upper == "SLEEP ON");
    eksekusiPengaturanAC(targetDayaON, modeAC, suhuTarget, kecepatanKipas, swing, quiet, turbo, sleepBaru, true);
    Serial.printf("[SLEEP] Mode Sleep: %s\n", sleepBaru ? "ON" : "OFF");
    return;
  }

  Serial.println("Perintah tidak dikenal!");
  Serial.println("Daftar perintah:");
  Serial.println(" - POWER ON / POWER OFF");
  Serial.println(" - AUTO / MANUAL");
  Serial.println(" - TEMP 16-30");
  Serial.println(" - COOL / DRY / FAN");
  Serial.println(" - FAN AUTO / FAN LOW / FAN MED / FAN HIGH");
  Serial.println(" - SWING ON / SWING OFF");
  Serial.println(" - QUIET ON / QUIET OFF");
  Serial.println(" - TURBO ON / TURBO OFF");
  Serial.println(" - SLEEP ON / SLEEP OFF");
  Serial.println(" - SYNC ON / SYNC OFF");
  Serial.println(" - RESET KWH");
  Serial.println(" - STATUS");
}

// ============================================================
// 16. SETUP & LOOP
// ============================================================
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.setTimeout(50);

  dht.begin();
  ac.begin();
  irrecv.enableIRIn();
  muatDataNVS();

  // PERBAIKAN: Jika status daya belum pernah disync atau tersimpan di NVS, 
  // set default ke true agar perintah kontrol langsung bisa dieksekusi.
  if (!statusDayaDiketahui) {
    statusDayaDiketahui = true;
    targetDayaON = false; // Asumsi awal AC dalam keadaan mati (OFF) saat ESP menyala
    timerDayaDiinisialisasi = true;
    waktuMulaiDayaOFF = millis();
  }
  timerDayaDiinisialisasi = true;
  waktuMulaiMode = millis();
  waktuKompresorBerhenti = millis();
  if (kompresorDiperkirakanAktif) waktuMulaiKompresor = millis();

  configTzTime("WIB-7", "pool.ntp.org", "time.google.com");

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (String(WIFI_SSID) != "YOUR_WIFI_SSID") {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  } else {
    Serial.println("[CONFIG] Isi WIFI_SSID dan WIFI_PASSWORD terlebih dahulu.");
  }

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000UL) {
    delay(250);
  }

  if (WiFi.status() == WL_CONNECTED) {
    struct tm local;
    for (int attempt = 0; attempt < 20 && !waktuValid(&local); attempt++) {
      delay(500);
    }
  }

  timerSensor = millis() - READ_INTERVAL;
  timerPost = millis();
  timerPoll = millis() - POLL_INTERVAL;
  timerLapor = millis();
  timerCuaca = millis() - WEATHER_INTERVAL;
  timerAuto = millis();
  timerWiFi = millis();
  energyTickMs = millis();
  energySaveMs = millis();

  Serial.println("\n[SYSTEM] Smart Climate Control V8 Final Ready.");
  Serial.printf("Target anggaran bulanan: Rp%.0f; target total kWh: %.2f kWh.\n",
                anggaranBulanRp, targetTotalKwhBulanan());
  Serial.println("Sistem siap. Ketik STATUS, AUTO, MANUAL, atau TEMP [16-30] di Serial Monitor."); // <-- DIUBAH
}

void loop() {
  prosesSerial();
  layaniTertunda();
  prosesIRReceiver();

  unsigned long now = millis();

  // Pemicu agar ESP32 rutin melapor ke Supabase tiap 15 detik
  static unsigned long timerDorongLaporan = 0;
  if (now - timerDorongLaporan >= 15000UL) {
    timerDorongLaporan = now;
    perluLapor = true; 
  }

  if (WiFi.status() != WL_CONNECTED && now - timerWiFi >= WIFI_INTERVAL) {
    timerWiFi = now;
    WiFi.reconnect();
  }

  if (now - timerSensor >= READ_INTERVAL) {
    timerSensor = now;
    bacaSensor();
  }

  perbaruiEnergi();

  if (now - timerAuto >= AUTO_INTERVAL) {
    timerAuto = now;
    kontrolOtomatis();
  }

  if (WiFi.status() == WL_CONNECTED && now - timerPoll >= POLL_INTERVAL) {
    timerPoll = now;
    pollingPerintah();
  }

  if (perluLapor && !acCommandTertunda && WiFi.status() == WL_CONNECTED &&
      now - timerLapor >= LAPOR_INTERVAL) {
    timerLapor = now;
    laporStatus();
  }

  if (WiFi.status() == WL_CONNECTED && now - timerPost >= POST_INTERVAL) {
    timerPost = now;
    kirimDataSensor();
  }

  if (WiFi.status() == WL_CONNECTED && now - timerCuaca >= WEATHER_INTERVAL) {
    timerCuaca = now;
    perbaruiCuaca();
  }

  delay(2);
}
