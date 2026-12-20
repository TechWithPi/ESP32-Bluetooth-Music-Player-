/*
  ESP32 (classic, WROOM-32) MUSIC SYSTEM  -  v3 (Rotary version)

  Features
    - Horizontal icon menu: Music | Phone Music | Bluetooth | Headphones
    - Media-player screen: track no., title (scrolling), progress bar,
      elapsed / total time, prev - play/pause - next, volume bars
    - Auto-play on power-up through the speaker (resumes the last track)
    - SD card MP3 player -> wired I2S speaker OR Bluetooth earphone
    - Phone Music: ESP32 works as a Bluetooth speaker (no SD card needed)
    - Bluetooth earphone scan + direct connect (no restart between scan and play)

  Board:      ESP32 Dev Module (classic ESP32 / WROOM-32)
  Core:       Arduino-ESP32 2.0.17
  Partition:  Huge APP (3MB No OTA)
  Libraries:  ESP8266Audio 1.9.7, ESP32-A2DP (pschatzmann),
              Adafruit SSD1306, Adafruit GFX

  Wiring
    OLED    SDA=21 SCL=22 (3.3V, I2C address 0x3C)
    Rotary  CLK=32 DT=33 SW=25  (+ pin = 3.3V, GND = GND)
    Button  NEXT SONG=26        (other leg to GND)
    SD      SCK=18 MISO=19 MOSI=23 CS=5   (3.3V)
    DAC     BCLK=27 LRCLK=14 DIN=13

  Controls
    Rotary turn         = menu scroll (aage / peeche)
    Rotary short press  = select (OK)
    Rotary long press   = back
    NEXT button         = next song (sirf song change)

    Menu        turn = left/right, press = open, long press = back to player
    Music list  turn = move, press = play, long press = menu
    Player      turn = volume - / +, press = play / pause,
                long press = menu, NEXT button = next song
    Phone mode  same keys, long press = return to speaker mode
*/

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <vector>
#include <functional>
#include <math.h>
#include <string.h>
#include <strings.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/ringbuf.h>
#include <esp_gap_bt_api.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <driver/i2s.h>
#include <driver/gpio.h>

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#include "BluetoothA2DPSink.h"
#include "BluetoothA2DPSource.h"

#include "AudioFileSourceSD.h"
#include "AudioFileSourceBuffer.h"
#include "AudioGeneratorMP3.h"
#include "AudioOutput.h"
#include "AudioLogger.h"

// =====================================================
//  CONFIGURATION
// =====================================================
#define OLED_SDA   21
#define OLED_SCL   22
#define ROT_CLK    32
#define ROT_DT     33
#define ROT_SW     25      // rotary push button
#define BTN_NEXT   26      // only next song
#define ROT_STEPS  4       // pulses per click (4 normal; use 2 if one click jumps 2 items)
#define ROT_REVERSE 0      // set 1 if rotation direction is opposite
#define SD_SCK     18
#define SD_MISO    19
#define SD_MOSI    23
#define SD_CS      5
#define I2S_BCLK   27
#define I2S_LRCLK  14
#define I2S_DOUT   13

#define AUDIO_CORE_SPEAKER 0                                 // decoder core in speaker mode; set to 1 if the board crashes
static const uint32_t OLED_I2C_HZ        = 800000;   // use 400000 if the screen shows garbage
static const int      VOL_MAX             = 20;
static const int      VOL_DEFAULT         = 8;
static const uint32_t DEBOUNCE_MS         = 25;       // a level must stay stable this long
static const uint32_t LONG_PRESS_MS       = 600;
static const uint32_t REPEAT_MS           = 150;
static const uint32_t CONNECT_TIMEOUT_MS  = 45000;
static const int      MAX_TRACKS          = 120;
static const int      MAX_FOUND           = 12;
static const int      FILE_BUF_SPEAKER    = 16 * 1024;
static const int      FILE_BUF_BT         = 6 * 1024;     // Bluetooth stack uses a lot of RAM
#define AUDIO_DEBUG 0                                        // 1 = print decoder / button debug on Serial (slower)
static const int      BT_RING_BYTES       = 16 * 1024;
static const int      I2S_DMA_COUNT       = 6;        // 6 x 1024 frames = ~140 ms of audio
static const int      I2S_DMA_LEN         = 1024;
static const uint32_t SD_SPEED_HZ         = 4000000;  // slow & safe, 128 kbps MP3 needs only 16 KB/s

// Run modes (stored in flash, device restarts to change mode)
//   0 = SD player -> wired speaker
//   1 = Phone Music (ESP32 = Bluetooth speaker)
//   2 = SD player -> Bluetooth earphone, scan screen first
//   3 = SD player -> Bluetooth earphone, auto-connect to saved earphone
uint8_t mode = 0;
Preferences prefs;
String earName = "";
int level = VOL_DEFAULT;                       // 0..VOL_MAX
char targetName[40] = "";                      // earphone we want to connect to

static inline bool isBT() { return mode == 2 || mode == 3; }
static inline float gainFor(int l) { return l * 0.04f; }

// =====================================================
//  DISPLAY HELPERS
// =====================================================
Adafruit_SSD1306 oled(128, 64, &Wire, -1);

static void beginFrame() {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(WHITE);
  oled.setTextWrap(false);
}

static void printCentered(const char *s, int cx, int y) {
  oled.setCursor(cx - (int)strlen(s) * 3, y);
  oled.print(s);
}

static String fit(const String &s, unsigned maxChars) {
  return s.length() > maxChars ? s.substring(0, maxChars) : s;
}

static void showMsg(const char *a, const char *b = "") {
  beginFrame();
  oled.setCursor(0, 0);
  oled.print("Music Player");
  oled.drawFastHLine(0, 10, 128, WHITE);
  printCentered(a, 64, 24);
  printCentered(b, 64, 38);
  oled.display();
}

// Scrolling text (marquee). Starts after a short pause at x = 0.
uint32_t mqStart = 0;
static bool textNeedsScroll(const String &s) { return s.length() * 6 > 128; }

static void drawMarquee(const String &text, int y) {
  int w = text.length() * 6;
  if (w <= 128) {
    oled.setCursor((128 - w) / 2, y);
    oled.print(text);
    return;
  }
  const int gap = 36;
  int total = w + gap;
  uint32_t t = millis() - mqStart;
  int off = (t < 1500) ? 0 : (int)(((t - 1500) / 40) % total);
  oled.setCursor(-off, y);
  oled.print(text);
  oled.setCursor(total - off, y);
  oled.print(text);
}

// =====================================================
//  ICONS (drawn with primitives, no bitmaps needed)
// =====================================================
static void drawArc(int cx, int cy, int r, float a0, float a1) {
  for (float a = a0; a <= a1; a += 0.1f) {
    oled.drawPixel((int)lroundf(cx + cosf(a) * r), (int)lroundf(cy + sinf(a) * r), WHITE);
    oled.drawPixel((int)lroundf(cx + cosf(a) * (r + 1)), (int)lroundf(cy + sinf(a) * (r + 1)), WHITE);
  }
}

static void icoNote(int cx, int cy) {
  oled.fillCircle(cx - 8, cy + 9, 5, WHITE);
  oled.fillCircle(cx + 9, cy + 6, 5, WHITE);
  oled.fillRect(cx - 4, cy - 12, 3, 21, WHITE);
  oled.fillRect(cx + 13, cy - 15, 3, 21, WHITE);
  oled.fillTriangle(cx - 4, cy - 12, cx + 15, cy - 15, cx + 15, cy - 9, WHITE);
  oled.fillTriangle(cx - 4, cy - 12, cx - 4, cy - 6, cx + 15, cy - 9, WHITE);
}

static void icoPhone(int cx, int cy) {
  oled.drawRoundRect(cx - 10, cy - 16, 20, 32, 3, WHITE);
  oled.drawRoundRect(cx - 9, cy - 15, 18, 30, 3, WHITE);
  oled.drawFastHLine(cx - 3, cy - 12, 6, WHITE);
  oled.drawFastHLine(cx - 4, cy + 12, 8, WHITE);
  oled.fillCircle(cx - 2, cy + 4, 2, WHITE);
  oled.drawFastVLine(cx, cy - 6, 10, WHITE);
  oled.drawLine(cx, cy - 6, cx + 4, cy - 4, WHITE);
}

static void icoBT(int cx, int cy) {
  oled.drawCircle(cx, cy, 17, WHITE);
  for (int d = 0; d < 2; d++) {
    oled.drawLine(cx + d, cy - 11, cx + d, cy + 11, WHITE);
    oled.drawLine(cx + d, cy - 11, cx + 6 + d, cy - 5, WHITE);
    oled.drawLine(cx + 6 + d, cy - 5, cx - 6 + d, cy + 5, WHITE);
    oled.drawLine(cx + d, cy + 11, cx + 6 + d, cy + 5, WHITE);
    oled.drawLine(cx + 6 + d, cy + 5, cx - 6 + d, cy - 5, WHITE);
  }
}

static void icoBTSmall(int x, int y) {          // 7 x 9
  oled.drawFastVLine(x + 3, y, 9, WHITE);
  oled.drawLine(x + 3, y, x + 6, y + 2, WHITE);
  oled.drawLine(x + 6, y + 2, x, y + 6, WHITE);
  oled.drawLine(x + 3, y + 8, x + 6, y + 6, WHITE);
  oled.drawLine(x + 6, y + 6, x, y + 2, WHITE);
}

static void icoHeadphones(int cx, int cy) {
  for (float a = PI; a <= 2 * PI + 0.01f; a += 0.06f) {
    oled.fillCircle((int)lroundf(cx + cosf(a) * 14), (int)lroundf(cy + 3 + sinf(a) * 14), 1, WHITE);
  }
  oled.fillRoundRect(cx - 18, cy + 2, 8, 14, 3, WHITE);
  oled.fillRoundRect(cx + 10, cy + 2, 8, 14, 3, WHITE);
}

static void icoHeadphonesSmall(int x, int y) {  // 12 x 10
  for (float a = PI; a <= 2 * PI + 0.01f; a += 0.3f) {
    oled.drawPixel((int)lroundf(x + 6 + cosf(a) * 5.5f), (int)lroundf(y + 5 + sinf(a) * 5.5f), WHITE);
  }
  oled.fillRect(x, y + 4, 3, 5, WHITE);
  oled.fillRect(x + 9, y + 4, 3, 5, WHITE);
}

static void icoSpeaker(int x, int y, int waves) {   // 14 x 10, waves 0..3
  oled.fillRect(x, y + 3, 3, 4, WHITE);
  oled.fillTriangle(x + 3, y + 3, x + 7, y, x + 7, y + 9, WHITE);
  oled.fillTriangle(x + 3, y + 3, x + 3, y + 6, x + 7, y + 9, WHITE);
  for (int w = 1; w <= waves; w++) drawArc(x + 7, y + 5, 2 + w * 2, -0.8f, 0.8f);
}

static void icoSpeakerBig(int cx, int cy, int waves) {
  oled.fillRect(cx - 16, cy - 5, 6, 10, WHITE);
  oled.fillTriangle(cx - 10, cy - 5, cx - 1, cy - 13, cx - 1, cy + 13, WHITE);
  oled.fillTriangle(cx - 10, cy - 5, cx - 10, cy + 5, cx - 1, cy + 13, WHITE);
  for (int w = 1; w <= waves; w++) drawArc(cx + 2, cy, 3 + w * 6, -0.7f, 0.7f);
}

static void icoPrev(int cx, int cy) {
  oled.fillRect(cx - 6, cy - 4, 2, 9, WHITE);
  oled.fillTriangle(cx + 5, cy - 4, cx + 5, cy + 4, cx - 3, cy, WHITE);
}

static void icoNext(int cx, int cy) {
  oled.fillRect(cx + 5, cy - 4, 2, 9, WHITE);
  oled.fillTriangle(cx - 5, cy - 4, cx - 5, cy + 4, cx + 3, cy, WHITE);
}

static void icoPlayPause(int cx, int cy, bool playing) {
  oled.drawCircle(cx, cy, 6, WHITE);
  if (playing) {                                  // show the "pause" glyph while playing
    oled.fillRect(cx - 2, cy - 3, 2, 7, WHITE);
    oled.fillRect(cx + 1, cy - 3, 2, 7, WHITE);
  } else {
    oled.fillTriangle(cx - 1, cy - 3, cx - 1, cy + 3, cx + 3, cy, WHITE);
  }
}

static void drawControls(int cy, bool playing) {
  icoPrev(28, cy);
  icoPlayPause(64, cy, playing);
  icoNext(100, cy);
}

static void drawVolBars(int x, int y, int lvl, int maxLvl) {
  int bars = (lvl * 5 + maxLvl - 1) / maxLvl;
  for (int i = 0; i < 5; i++) {
    int h = 1 + i * 2;
    int bx = x + i * 5;
    if (i < bars) oled.fillRect(bx, y + 9 - h, 3, h, WHITE);
    else oled.drawFastHLine(bx, y + 8, 3, WHITE);
  }
}

static void splash() {
  for (int f = 0; f < 12; f++) {
    beginFrame();
    icoSpeakerBig(34, 26, (f / 3) % 4);
    icoNote(94, 24);
    printCentered("MUSIC PLAYER", 64, 47);
    oled.fillRect(0, 60, (f + 1) * 128 / 12, 3, WHITE);
    oled.display();
    delay(60);
  }
}

// =====================================================
//  INPUT: ROTARY ENCODER + NEXT BUTTON
// =====================================================
enum Ev { E_NONE, E_UP, E_DOWN, E_OK, E_BACK, E_UPL, E_DOWNL, E_OKL, E_BACKL, E_NEXT };
struct Btn { uint8_t pin; bool down; uint32_t t; bool longDone; bool raw; uint32_t rawT; };
Btn btns[2] = {{ROT_SW, false, 0, false, false, 0}, {BTN_NEXT, false, 0, false, false, 0}};

// Rotary is decoded in an interrupt, so no step is lost while the OLED is being drawn.
static volatile int8_t rotAcc = 0;
static volatile uint8_t rotPrev = 0;
static portMUX_TYPE rotMux = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR rotISR() {
  static const int8_t T[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t s = (gpio_get_level((gpio_num_t)ROT_CLK) << 1) | gpio_get_level((gpio_num_t)ROT_DT);
  portENTER_CRITICAL_ISR(&rotMux);
  rotPrev = ((rotPrev << 2) | s) & 15;
  rotAcc += T[rotPrev];
  portEXIT_CRITICAL_ISR(&rotMux);
}

// Turn: E_UP (peeche) / E_DOWN (aage).
// Rotary short press = E_OK, long press = E_BACK.  NEXT button short press = E_NEXT.
static uint8_t readEvent() {
  uint32_t now = millis();

  int a;
  portENTER_CRITICAL(&rotMux);
  a = rotAcc;
  if (a >= ROT_STEPS) rotAcc -= ROT_STEPS;
  else if (a <= -ROT_STEPS) rotAcc += ROT_STEPS;
  portEXIT_CRITICAL(&rotMux);
  if (a >= ROT_STEPS)  return ROT_REVERSE ? E_UP : E_DOWN;
  if (a <= -ROT_STEPS) return ROT_REVERSE ? E_DOWN : E_UP;

  for (int i = 0; i < 2; i++) {
    Btn &b = btns[i];
    bool raw = digitalRead(b.pin) == LOW;
    if (raw != b.raw) { b.raw = raw; b.rawT = now; }         // level changed: restart stability timer
    bool pressed = b.down;                                   // debounced state
    if (now - b.rawT >= DEBOUNCE_MS) pressed = b.raw;        // accept only a stable level
    if (pressed) {
      if (!b.down) {
        b.down = true; b.t = now; b.longDone = false;
      } else if (!b.longDone && now - b.t > LONG_PRESS_MS) {
        b.longDone = true;
        if (i == 0) return E_BACK;                           // rotary long press = back
      }
    } else if (b.down) {
      b.down = false;
      if (!b.longDone) return (i == 0) ? E_OK : E_NEXT;
    }
  }
  return E_NONE;
}

static void setMode(uint8_t m) {
  prefs.putUChar("mode", m);
  prefs.putUChar("lvl", level);
  showMsg("Restarting...");
  delay(300);
  ESP.restart();
}

// =====================================================
//  BLUETOOTH SOURCE OUTPUT  (MP3 decoder -> ring buffer -> A2DP)
// =====================================================
RingbufHandle_t gRb = nullptr;

class AudioOutputBT : public AudioOutput {
 public:
  AudioOutputBT() { gRb = xRingbufferCreate(BT_RING_BYTES, RINGBUF_TYPE_BYTEBUF); }
  bool begin() { return true; }
  bool stop() { return true; }
  bool SetGain(float f) { g = f; return true; }
  bool SetChannels(int ch) { chans = ch; return true; }
  bool ConsumeSample(int16_t s[2]) {
    if (bn >= 128) { if (!flushBatch()) return false; }
    int16_t r = (chans == 1) ? s[0] : s[1];          // mono file: same sound on both ears
    batch[bn * 2]     = (int16_t)(s[0] * g);
    batch[bn * 2 + 1] = (int16_t)(r * g);
    bn++;
    return true;
  }
  bool flushBatch() {
    if (bn == 0) return true;
    if (xRingbufferSend(gRb, batch, bn * 4, 0) == pdTRUE) { bn = 0; return true; }
    return false;                                  // ring full, retry later (non-blocking)
  }
 private:
  float g = 0.25f;
  int chans = 2;
  int16_t batch[256];
  int bn = 0;
};

// A2DP source data callback (44.1 kHz, stereo, 16 bit)
int32_t btData(Frame *frame, int32_t count) {
  size_t got = 0;
  size_t want = (size_t)count * 4;
  void *p = gRb ? xRingbufferReceiveUpTo(gRb, &got, 0, want) : nullptr;
  if (!p) { memset(frame, 0, want); return count; }
  memcpy(frame, p, got);
  vRingbufferReturnItem(gRb, p);
  if (got < want) memset((uint8_t *)frame + got, 0, want - got);
  return count;
}

// Wired speaker output written directly on the ESP32 I2S driver (same driver and
// pins that already work in Phone Music mode). The driver is installed once and
// writes never block, so the decoder task can not stall the UI.
class AudioOutputNative : public AudioOutput {
 public:
  bool begin() {
    if (started) return true;
    i2s_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    cfg.sample_rate = rate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count = I2S_DMA_COUNT;
    cfg.dma_buf_len = I2S_DMA_LEN;
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = true;                   // output silence when no data
    if (i2s_driver_install(I2S_NUM_0, &cfg, 0, NULL) != ESP_OK) {
      Serial.println("I2S driver install failed");
      return false;
    }
    i2s_pin_config_t pins;
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = I2S_BCLK;
    pins.ws_io_num = I2S_LRCLK;
    pins.data_out_num = I2S_DOUT;
    pins.data_in_num = I2S_PIN_NO_CHANGE;
    i2s_set_pin(I2S_NUM_0, &pins);
    i2s_zero_dma_buffer(I2S_NUM_0);
    started = true;
    return true;
  }
  bool stop() {                                      // keep the driver, just silence it
    bn = 0; sent = 0;
    if (started) i2s_zero_dma_buffer(I2S_NUM_0);
    return true;
  }
  bool SetGain(float f) { g = f; return true; }
  bool SetChannels(int ch) { chans = ch; return true; }
  bool SetRate(int hz) {
    if (hz > 0 && hz != rate) {
      rate = hz;
      if (started) i2s_set_sample_rates(I2S_NUM_0, hz);
    }
    return true;
  }
  bool ConsumeSample(int16_t s[2]) {
    if (!started && !begin()) return false;
    if (bn >= BATCH) { if (!flushBatch()) return false; }
    int16_t r = (chans == 1) ? s[0] : s[1];          // mono file: same sound on both channels
    batch[bn * 2]     = (int16_t)(s[0] * g);
    batch[bn * 2 + 1] = (int16_t)(r * g);
    bn++;
    return true;
  }
  bool flushBatch() {
    size_t total = (size_t)bn * 4;
    while (sent < total) {
      size_t w = 0;
      i2s_write(I2S_NUM_0, (const uint8_t *)batch + sent, total - sent, &w, 0);
      sent += w;
      if (w == 0) return false;                      // DMA full, try again on the next call
    }
    bn = 0; sent = 0;
    return true;
  }
 private:
  static const int BATCH = 128;
  bool started = false;
  int rate = 44100;
  int chans = 2;
  float g = 0.3f;
  int16_t batch[BATCH * 2];
  int bn = 0;
  size_t sent = 0;
};

// =====================================================
//  MP3 INFO  (duration / bitrate from the file header, no extra library)
// =====================================================
struct TrackInfo {
  uint32_t durSec = 0;
  uint32_t kbps = 0;
  uint32_t sampleRate = 0;
  uint32_t dataStart = 0;
  uint32_t fileSize = 0;
};
TrackInfo ti;                                        // info about the current track

static uint32_t be32(const uint8_t *p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

// NOTE: no custom type in the signature (Arduino IDE auto-prototypes would break)
static bool probeMp3(const char *path) {
  TrackInfo &t = ti;
  static const uint16_t BR_V1[16]  = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
  static const uint16_t BR_V2[16]  = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
  static const uint16_t SR_V1[4]   = {44100, 48000, 32000, 0};
  static const uint16_t SR_V2[4]   = {22050, 24000, 16000, 0};
  static const uint16_t SR_V25[4]  = {11025, 12000, 8000, 0};
  static uint8_t buf[2048];

  t = TrackInfo();
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  t.fileSize = f.size();

  uint8_t id3[10];
  uint32_t pos = 0;
  if (f.read(id3, 10) == 10 && id3[0] == 'I' && id3[1] == 'D' && id3[2] == '3') {
    pos = 10 + ((((uint32_t)id3[6] & 0x7F) << 21) | (((uint32_t)id3[7] & 0x7F) << 14) |
                (((uint32_t)id3[8] & 0x7F) << 7) | ((uint32_t)id3[9] & 0x7F));
    if (id3[5] & 0x10) pos += 10;
  }
  t.dataStart = pos;

  bool ok = false;
  if (f.seek(pos)) {
    int n = f.read(buf, sizeof(buf));
    for (int i = 0; i + 4 <= n && !ok; i++) {
      if (buf[i] != 0xFF || (buf[i + 1] & 0xE0) != 0xE0) continue;
      uint8_t b1 = buf[i + 1], b2 = buf[i + 2], b3 = buf[i + 3];
      int ver = (b1 >> 3) & 3, layer = (b1 >> 1) & 3;
      int br = (b2 >> 4) & 15, sr = (b2 >> 2) & 3;
      if (ver == 1 || layer != 1 || br == 0 || br == 15 || sr == 3) continue;   // not a Layer III frame
      bool v1 = (ver == 3);
      t.kbps = v1 ? BR_V1[br] : BR_V2[br];
      t.sampleRate = v1 ? SR_V1[sr] : (ver == 2 ? SR_V2[sr] : SR_V25[sr]);
      uint32_t spf = v1 ? 1152 : 576;
      bool mono = ((b3 >> 6) & 3) == 3;
      bool crc = !(b1 & 1);
      int side = v1 ? (mono ? 17 : 32) : (mono ? 9 : 17);
      int x = i + 4 + (crc ? 2 : 0) + side;
      uint32_t frames = 0;
      if (x + 12 <= n && (!memcmp(buf + x, "Xing", 4) || !memcmp(buf + x, "Info", 4)) && (be32(buf + x + 4) & 1)) {
        frames = be32(buf + x + 8);
      } else if (i + 36 + 18 <= n && !memcmp(buf + i + 36, "VBRI", 4)) {
        frames = be32(buf + i + 36 + 14);
      }
      if (frames && t.sampleRate) t.durSec = (uint32_t)((uint64_t)frames * spf / t.sampleRate);
      else if (t.kbps && t.fileSize > pos) t.durSec = (uint32_t)((uint64_t)(t.fileSize - pos) * 8 / ((uint64_t)t.kbps * 1000));
      t.dataStart = pos + i;
      ok = true;
    }
  }
  f.close();
  return ok;
}

// =====================================================
//  PLAYER ENGINE  (modes 0, 2, 3)
// =====================================================
BluetoothA2DPSource *btSrc = nullptr;
AudioOutputBT *btOut = nullptr;
AudioOutputNative *i2sOut = nullptr;
AudioFileSourceSD *srcFile = nullptr;
AudioFileSourceBuffer *srcBuf = nullptr;
AudioGeneratorMP3 *mp3 = nullptr;

SemaphoreHandle_t audioMx = nullptr;     // protects mp3 / srcBuf / srcFile
volatile bool paused = false;
volatile bool trackEnded = false;
uint32_t playStartMs = 0;                // 0 = last start failed
int quickEnds = 0;                       // tracks that ended within 3 s in a row

std::vector<String> tracks;
int cur = 0;
int failCount = 0;
bool sdOK = false;
uint32_t lastElapsed = 0;
String nowTitle;                         // cached label of the current track
bool nowScroll = false;                  // title longer than the screen?

// Found earphones (written by the Bluetooth task, read by the UI task)
char foundNames[MAX_FOUND][40];
volatile int foundCount = 0;

// UI state
enum Scr { S_HOME, S_LIST, S_NOW, S_SCAN, S_CONNECT };
Scr scr = S_HOME;
int page = 0, selList = 0, selScan = 0;
bool needRedraw = true;
uint32_t lastDraw = 0;
uint32_t volShowUntil = 0;
uint32_t connectStart = 0;

static void applyGain() {
  float g = gainFor(level);
  if (i2sOut) i2sOut->SetGain(g);
  if (btOut) btOut->SetGain(g);
}

static String trackLabel(int i) {
  String n = tracks[i];
  if (n.startsWith("/")) n = n.substring(1);
  if (n.endsWith(".mp3") || n.endsWith(".MP3")) n = n.substring(0, n.length() - 4);
  return n;
}

static void scanTracks() {
  tracks.clear();
  File root = SD.open("/");
  while (true) {
    File f = root.openNextFile();
    if (!f) break;
    String name = f.name();
    String low = name;
    low.toLowerCase();
    bool hidden = name.startsWith(".") || name.startsWith("/.") || name.startsWith("._");
    if (!f.isDirectory() && low.endsWith(".mp3") && !hidden) {
      if ((int)tracks.size() < MAX_TRACKS) tracks.push_back(name.startsWith("/") ? name : "/" + name);
    }
    f.close();
  }
  root.close();
}

static void stopTrackLocked() {
  if (mp3)     { mp3->stop(); delete mp3; mp3 = nullptr; }
  if (srcBuf)  { srcBuf->close(); delete srcBuf; srcBuf = nullptr; }
  if (srcFile) { srcFile->close(); delete srcFile; srcFile = nullptr; }
}

static void playTrack(int i) {
  int n = (int)tracks.size();
  if (n == 0) return;
  int idx = ((i % n) + n) % n;
  bool ok = false;

  xSemaphoreTake(audioMx, portMAX_DELAY);
  stopTrackLocked();
  cur = idx;
  probeMp3(tracks[cur].c_str());
  srcFile = new AudioFileSourceSD(tracks[cur].c_str());
  // Jump over the ID3 tag (title, album art ...). Searching through a big picture
  // for the first MP3 frame kept the decoder busy for seconds and tripped the watchdog.
  if (ti.dataStart > 0 && ti.dataStart < ti.fileSize) srcFile->seek((int32_t)ti.dataStart, SEEK_SET);
  srcBuf = new AudioFileSourceBuffer(srcFile, isBT() ? FILE_BUF_BT : FILE_BUF_SPEAKER);
  mp3 = new AudioGeneratorMP3();
  AudioOutput *o = isBT() ? (AudioOutput *)btOut : (AudioOutput *)i2sOut;
  ok = mp3->begin(srcBuf, o);
  if (!ok) stopTrackLocked();
  paused = false;
  trackEnded = false;
  lastElapsed = 0;
  mqStart = millis();
  playStartMs = ok ? millis() : 0;
  xSemaphoreGive(audioMx);
  nowTitle = trackLabel(cur);
  nowScroll = textNeedsScroll(nowTitle);

  if (ok) {
    failCount = 0;
    prefs.putUShort("trk", (uint16_t)cur);
  } else {
    uint32_t freeHeap = ESP.getFreeHeap();
    uint32_t bigBlock = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    Serial.printf("Cannot play %s | heap free=%u largest=%u\n", tracks[cur].c_str(), (unsigned)freeHeap, (unsigned)bigBlock);
    if (++failCount <= n) trackEnded = true;      // try the next file
    else {
      failCount = 0;
      char m[28];
      snprintf(m, sizeof(m), "Heap %uK  blk %uK", (unsigned)(freeHeap / 1024), (unsigned)(bigBlock / 1024));
      showMsg("Cannot play files", m);
      delay(2000);
    }
  }
  needRedraw = true;
}

static void stopPlayback() {
  xSemaphoreTake(audioMx, portMAX_DELAY);
  stopTrackLocked();
  xSemaphoreGive(audioMx);
}

// Is the output ready to receive audio?
static bool audioReady() {
  if (!isBT()) return true;
  if (!btSrc || !btSrc->is_connected() || !gRb) return false;
  return xRingbufferGetCurFreeSize(gRb) > 6144;
}

// Decoder task: keeps audio running while the UI draws / animates.
static void audioTask(void *param) {
  for (;;) {
    if (xSemaphoreTake(audioMx, pdMS_TO_TICKS(2)) == pdTRUE) {
      if (mp3 && mp3->isRunning() && !paused && audioReady()) {
        if (!mp3->loop()) {
          mp3->stop();
          trackEnded = true;
        }
      }
      xSemaphoreGive(audioMx);
    }
    vTaskDelay(1);
  }
}

// Elapsed seconds, calculated from the real file position (accurate for pause/seek).
static uint32_t elapsedSec() {
  if (xSemaphoreTake(audioMx, 0) == pdTRUE) {          // never block the UI
    if (srcFile && ti.fileSize > ti.dataStart) {
      uint32_t p = srcFile->getPos();
      uint32_t fill = srcBuf ? srcBuf->getFillLevel() : 0;
      uint32_t a = p > fill ? p - fill : 0;
      if (a > ti.dataStart) {
        uint32_t done = a - ti.dataStart;
        if (ti.durSec) lastElapsed = (uint32_t)((uint64_t)done * ti.durSec / (ti.fileSize - ti.dataStart));
        else if (ti.kbps) lastElapsed = (uint32_t)((uint64_t)done * 8 / ((uint64_t)ti.kbps * 1000));
      } else {
        lastElapsed = 0;
      }
    }
    xSemaphoreGive(audioMx);
  }
  if (ti.durSec && lastElapsed > ti.durSec) return ti.durSec;
  return lastElapsed;
}

static void fmtTime(char *out, size_t n, uint32_t s) {
  snprintf(out, n, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

// =====================================================
//  SCREENS
// =====================================================
static void drawMenu(const char *title, int count, int sel, std::function<String(int)> label, bool btIcon = false) {
  beginFrame();
  oled.setCursor(0, 1);
  oled.print(title);
  if (btIcon) icoBTSmall(119, 1);
  oled.drawFastHLine(0, 10, 128, WHITE);
  const int visible = 5;
  int top = sel - visible / 2;
  if (top > count - visible) top = count - visible;
  if (top < 0) top = 0;
  for (int i = 0; i < visible && top + i < count; i++) {
    int y = 14 + i * 10;
    if (top + i == sel) {
      oled.fillRect(0, y - 1, 128, 10, WHITE);
      oled.setTextColor(BLACK);
    } else {
      oled.setTextColor(WHITE);
    }
    oled.setCursor(2, y);
    oled.print(fit(label(top + i), 20));
  }
  oled.setTextColor(WHITE);
  oled.display();
}

// ---- Home carousel ----
static const int HOME_PAGES = 5;
static const char *HOME_LABEL[HOME_PAGES] = {"Music", "Phone Music", "Bluetooth", "Headphones", "Speaker"};

static String homeSub(int p) {
  switch (p) {
    case 0:  return sdOK ? String(tracks.size()) + " songs" : String("No SD card");
    case 1:  return "Phone -> Speaker";
    case 2:  return isBT() ? String("Scan earphones") : String("Open scanner");
    case 3:
      if (isBT()) {
        bool c = btSrc && btSrc->is_connected();
        return c ? fit("Active: " + (earName.length() ? earName : String("connected")), 21) : String("Connecting...");
      }
      return earName.length() ? fit("Use: " + earName, 21) : String("Not paired");
    default:
      return isBT() ? String("Switch to speaker") : String("Active");
  }
}

static void drawHomeContent(int p, int dx) {
  int cx = 64 + dx, cy = 24;
  switch (p) {
    case 0: icoNote(cx, cy); break;
    case 1: icoPhone(cx, cy); break;
    case 2: icoBT(cx, cy); break;
    case 3: icoHeadphones(cx, cy); break;
    default: icoSpeakerBig(cx - 3, cy, 3); break;
  }
  printCentered(HOME_LABEL[p], cx, 45);
  printCentered(homeSub(p).c_str(), cx, 55);
}

static void drawHomeChrome(int p) {
  for (int i = 0; i < HOME_PAGES; i++) {
    int x = 64 - (HOME_PAGES - 1) * 3 + i * 6;
    if (i == p) oled.fillCircle(x, 2, 2, WHITE);
    else oled.drawPixel(x, 2, WHITE);
  }
  oled.fillTriangle(5, 19, 5, 29, 1, 24, WHITE);
  oled.fillTriangle(122, 19, 122, 29, 126, 24, WHITE);
}

static void drawHome() {
  beginFrame();
  drawHomeContent(page, 0);
  drawHomeChrome(page);
  oled.display();
}

// dir = +1: next page (content slides left), -1: previous page
static void slideHome(int from, int to, int dir) {
  for (int s = 1; s <= 4; s++) {
    float t = s / 4.0f;
    t = 1.0f - (1.0f - t) * (1.0f - t);
    int off = (int)(128 * t);
    beginFrame();
    drawHomeContent(from, -dir * off);
    drawHomeContent(to, dir * (128 - off));
    drawHomeChrome(to);
    oled.display();
  }
}

// ---- Media player screen ----
static void drawNow() {
  bool playing = mp3 && mp3->isRunning() && !paused;
  bool btConn = btSrc && btSrc->is_connected();
  beginFrame();

  // header: output icon | track number | volume
  if (isBT()) icoHeadphonesSmall(0, 0);
  else icoSpeaker(0, 0, playing ? (int)((millis() / 250) % 3) + 1 : 0);
  char nb[16];
  snprintf(nb, sizeof(nb), "%02d/%02d", cur + 1, (int)tracks.size());
  oled.setCursor(40, 1);
  oled.print(nb);
  drawVolBars(100, 0, level, VOL_MAX);
  oled.drawFastHLine(0, 10, 128, WHITE);

  // title
  drawMarquee(nowTitle, 13);

  // info line (or volume overlay)
  if (millis() < volShowUntil) {
    oled.drawRect(0, 23, 100, 8, WHITE);
    oled.fillRect(2, 25, (96 * level) / VOL_MAX, 4, WHITE);
    oled.setCursor(104, 23);
    oled.print(level);
  } else {
    char info[40];
    if (isBT() && !btConn) {
      snprintf(info, sizeof(info), "%s", ((millis() / 500) & 1) ? "Connecting..." : "Connecting");
    } else if (ti.kbps) {
      snprintf(info, sizeof(info), "%ukbps %u.%ukHz", (unsigned)ti.kbps,
               (unsigned)(ti.sampleRate / 1000), (unsigned)((ti.sampleRate % 1000) / 100));
    } else {
      snprintf(info, sizeof(info), "MP3");
    }
    printCentered(info, 64, 23);
  }

  // progress bar
  uint32_t el = elapsedSec();
  int w = 0;
  if (ti.durSec) w = (int)((uint64_t)el * 124 / ti.durSec);
  if (w > 124) w = 124;
  oled.drawFastHLine(0, 37, 128, WHITE);
  oled.fillRect(0, 36, w + 2, 3, WHITE);
  oled.fillCircle(w + 2, 37, 2, WHITE);

  // times
  char a[12], b[12];
  fmtTime(a, sizeof(a), el);
  if (ti.durSec) fmtTime(b, sizeof(b), ti.durSec);
  else snprintf(b, sizeof(b), "--:--");
  oled.setCursor(0, 42);
  oled.print(a);
  oled.setCursor(128 - (int)strlen(b) * 6, 42);
  oled.print(b);

  // transport controls
  drawControls(57, playing);
  oled.display();
}

// ---- Bluetooth screens ----
static void drawScanEmpty() {
  beginFrame();
  icoBT(28, 30);
  drawArc(28, 30, 21 + (int)((millis() / 250) % 3) * 3, -0.9f, 0.9f);
  oled.setCursor(56, 12);  oled.print("Searching...");
  oled.setCursor(56, 26);  oled.print("Earphone ON +");
  oled.setCursor(56, 36);  oled.print("pairing mode");
  oled.setCursor(56, 54);  oled.print("Hold = menu");
  oled.display();
}

static void drawScan() {
  int n = foundCount;
  if (n == 0) { drawScanEmpty(); return; }
  drawMenu("Select Earphone", n, selScan, [](int i) { return String(foundNames[i]); }, true);
}

static void drawConnect() {
  beginFrame();
  icoHeadphones(24, 24);
  oled.setCursor(52, 8);
  oled.print("Headphones");
  oled.setCursor(52, 20);
  oled.print(fit(targetName[0] ? String(targetName) : earName, 12));
  int dots = (millis() / 400) % 4;
  String s = "Connecting";
  for (int i = 0; i < dots; i++) s += ".";
  oled.setCursor(26, 46);
  oled.print(s);
  printCentered("Hold = menu", 64, 56);
  oled.display();
}

static void drawList() {
  if (!sdOK) { showMsg("No SD card", "Use Phone Music"); return; }
  if (tracks.empty()) { showMsg("No MP3 files", "Put .mp3 in SD root"); return; }
  char t[24];
  snprintf(t, sizeof(t), "Music List (%d)", (int)tracks.size());
  bool playing = mp3 && mp3->isRunning();
  drawMenu(t, tracks.size(), selList, [playing](int i) {
    char p[8];
    snprintf(p, sizeof(p), "%02d ", i + 1);
    String s = (playing && i == cur) ? String("\x10") : String(" ");
    return s + p + trackLabel(i);
  });
}

static void drawScreen() {
  switch (scr) {
    case S_HOME:    drawHome(); break;
    case S_LIST:    drawList(); break;
    case S_NOW:     drawNow(); break;
    case S_SCAN:    drawScan(); break;
    case S_CONNECT: drawConnect(); break;
  }
}

// =====================================================
//  BLUETOOTH EARPHONE LOGIC
// =====================================================
// Called by the Bluetooth task for every device found during discovery.
// Return true = connect to this device.
bool onFound(const char *ssid, esp_bd_addr_t address, int rssi) {
  if (!ssid || !ssid[0]) return false;
  int n = foundCount;
  bool known = false;
  for (int i = 0; i < n; i++) if (strcmp(foundNames[i], ssid) == 0) known = true;
  if (!known && n < MAX_FOUND) {
    strncpy(foundNames[n], ssid, sizeof(foundNames[n]) - 1);
    foundNames[n][sizeof(foundNames[n]) - 1] = 0;
    foundCount = n + 1;
  }
  return targetName[0] && strcasecmp(ssid, targetName) == 0;
}

static void setTarget(const char *name) {
  strncpy(targetName, name, sizeof(targetName) - 1);
  targetName[sizeof(targetName) - 1] = 0;
  connectStart = millis();
}

static void onBtConnected() {
  if (targetName[0]) {
    earName = targetName;
    prefs.putString("ear", earName);
  }
  prefs.putUChar("mode", 3);                       // next power-up auto-connects
  Serial.printf("Earphone connected: %s\n", earName.c_str());
  bool waiting = (scr == S_CONNECT || scr == S_SCAN);
  if (waiting) { showMsg("Connected", earName.c_str()); delay(700); }
  if (!mp3 && sdOK && !tracks.empty()) playTrack(cur);
  if (waiting) scr = mp3 ? S_NOW : S_HOME;
  needRedraw = true;
}

static void handleBtState() {
  static bool prev = false;
  bool c = btSrc && btSrc->is_connected();
  if (c && !prev) onBtConnected();
  else if (!c && prev) { Serial.println("Earphone disconnected"); needRedraw = true; }
  prev = c;
  if (scr == S_CONNECT && !c && millis() - connectStart > CONNECT_TIMEOUT_MS) {
    targetName[0] = 0;                              // give up, let the user pick again
    scr = S_SCAN;
    needRedraw = true;
  }
}

// =====================================================
//  EVENT HANDLING (player modes)
// =====================================================
static void homeAction() {
  switch (page) {
    case 0:
      if (!sdOK) { showMsg("No SD card", "Use Phone Music"); delay(1200); }
      else if (tracks.empty()) { showMsg("No MP3 files", "Put .mp3 in SD root"); delay(1200); }
      else { selList = cur; scr = S_LIST; }
      break;
    case 1:
      setMode(1);
      break;
    case 2:
      if (isBT()) scr = S_SCAN; else setMode(2);
      break;
    case 3:                                                  // Bluetooth headphones
      if (isBT()) {
        if (btSrc && btSrc->is_connected()) scr = mp3 ? S_NOW : S_LIST;   // already active
        else if (earName.length()) { setTarget(earName.c_str()); scr = S_CONNECT; }
        else scr = S_SCAN;
      } else {
        setMode(earName.length() ? 3 : 2);
      }
      break;
    default:                                                 // wired speaker
      if (isBT()) setMode(0);
      else { showMsg("Speaker is active"); delay(800); if (mp3) scr = S_NOW; }
      break;
  }
}

static void handleEvent(uint8_t e) {
  // NEXT button: change song from any screen
  if (e == E_NEXT) {
    if (mp3) playTrack(cur + 1);
    return;
  }

  switch (scr) {
    case S_HOME: {
      if (e == E_UP || e == E_DOWN) {
        int dir = (e == E_DOWN) ? 1 : -1;
        int next = (page + HOME_PAGES + dir) % HOME_PAGES;
        slideHome(page, next, dir);
        page = next;
      } else if (e == E_OK) {
        homeAction();
      } else if (e == E_BACK && mp3) {
        scr = S_NOW;
      }
      break;
    }
    case S_LIST: {
      int n = (int)tracks.size();
      if (e == E_UP && n) selList = (selList + n - 1) % n;
      else if (e == E_DOWN && n) selList = (selList + 1) % n;
      else if (e == E_OK && n) { playTrack(selList); scr = S_NOW; }
      else if (e == E_BACK) scr = S_HOME;
      break;
    }
    case S_NOW: {
      if (e == E_DOWN)      { level = min(level + 1, VOL_MAX); applyGain(); volShowUntil = millis() + 1500; }
      else if (e == E_UP)   { level = max(level - 1, 0);       applyGain(); volShowUntil = millis() + 1500; }
      else if (e == E_OK)   paused = !paused;
      else if (e == E_BACK) scr = S_HOME;
      break;
    }
    case S_SCAN: {
      int n = foundCount;
      if (e == E_UP && n) selScan = (selScan + n - 1) % n;
      else if (e == E_DOWN && n) selScan = (selScan + 1) % n;
      else if (e == E_OK && n) { setTarget(foundNames[selScan]); scr = S_CONNECT; }
      else if (e == E_BACK) scr = S_HOME;
      break;
    }
    case S_CONNECT:
      if (e == E_BACK) scr = S_HOME;
      break;
  }
}

static void renderIfNeeded() {
  uint32_t now = millis();
  uint32_t interval = 0;                             // 0 = redraw only on change
  switch (scr) {
    case S_NOW:     interval = nowScroll ? 70 : 500; break;
    case S_CONNECT: interval = 300; break;
    case S_SCAN:    interval = (foundCount == 0) ? 250 : 0; break;
    default: break;
  }
  static int lastFoundCount = -1;
  if ((int)foundCount != lastFoundCount) { lastFoundCount = foundCount; needRedraw = true; }
  if (needRedraw || (interval && now - lastDraw >= interval)) {
    needRedraw = false;
    lastDraw = now;
    drawScreen();
  }
}

// =====================================================
//  SETUP / LOOP : PLAYER MODES (0, 2, 3)
// =====================================================
static void setupPlayer() {
  audioMx = xSemaphoreCreateMutex();

  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  sdOK = SD.begin(SD_CS, SPI, SD_SPEED_HZ);
  if (sdOK) scanTracks();
  cur = prefs.getUShort("trk", 0);
  if (cur >= (int)tracks.size()) cur = 0;

  if (isBT()) {
    if (mode == 3 && earName.length()) setTarget(earName.c_str());
    btOut = new AudioOutputBT();
    btSrc = new BluetoothA2DPSource();
    btSrc->set_ssid_callback(onFound);
    if (mode == 3) btSrc->set_auto_reconnect(true);
    btSrc->start(btData);
    // some earphones use legacy pairing with PIN 0000
    esp_bt_pin_code_t pin;
    pin[0] = '0'; pin[1] = '0'; pin[2] = '0'; pin[3] = '0';
    esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_FIXED, 4, pin);
  } else {
    i2sOut = new AudioOutputNative();
    i2sOut->begin();
  }
  applyGain();

  if (!isBT() && AUDIO_CORE_SPEAKER == 0) disableCore0WDT();   // core 0 is only used by the decoder here
  // Speaker mode: decoder runs on core 0 (free), UI on core 1 -> UI never stutters.
  // Bluetooth modes: core 0 is busy with the Bluetooth stack, so decode on core 1.
  // Bigger stack in speaker mode (plenty of RAM there, Bluetooth is off).
  xTaskCreatePinnedToCore(audioTask, "audio", isBT() ? 8192 : 12288, nullptr, 3, nullptr, isBT() ? 1 : AUDIO_CORE_SPEAKER);

  if (mode == 2) {
    scr = S_SCAN;
  } else if (mode == 3) {
    scr = S_CONNECT;
  } else if (sdOK && !tracks.empty()) {
    playTrack(cur);                                  // auto-play through the speaker
    scr = S_NOW;
  } else {
    page = 1;                                        // no SD card: point to Phone Music
    scr = S_HOME;
  }
  needRedraw = true;
}

static void loopPlayer() {
  if (isBT()) handleBtState();

  if (trackEnded) {
    trackEnded = false;
#if AUDIO_DEBUG
    Serial.printf("Track ended at %us of %us\n", (unsigned)elapsedSec(), (unsigned)ti.durSec);
#endif
    if (playStartMs && millis() - playStartMs < 3000) quickEnds++;
    else if (playStartMs) quickEnds = 0;
    if (quickEnds >= 3) {                            // every track dies instantly: read error
      quickEnds = 0;
      stopPlayback();
      Serial.println("Playback stopped: tracks end instantly (SD read error?)");
      showMsg("Playback error", "Check SD card wiring");
      delay(2500);
      scr = S_HOME;
      needRedraw = true;
    } else {
      playTrack(cur + 1);
    }
  }

  uint8_t e = readEvent();
  if (e != E_NONE) {
#if AUDIO_DEBUG
    Serial.printf("Button event %u\n", (unsigned)e);
#endif
    handleEvent(e);
    needRedraw = true;
  }
  renderIfNeeded();
  vTaskDelay(1);
}

// =====================================================
//  MODE 1 : PHONE MUSIC (ESP32 = Bluetooth speaker)
// =====================================================
BluetoothA2DPSink *sink = nullptr;
char metaTitle[48] = "";
char metaArtist[48] = "";
int sinkVol = 64;                                    // 0..127
volatile bool metaChanged = false;

void avrcMeta(uint8_t id, const uint8_t *text) {
  if (id == ESP_AVRC_MD_ATTR_TITLE)  { strncpy(metaTitle, (const char *)text, 47);  metaTitle[47] = 0; mqStart = millis(); }
  if (id == ESP_AVRC_MD_ATTR_ARTIST) { strncpy(metaArtist, (const char *)text, 47); metaArtist[47] = 0; }
  metaChanged = true;
}

static void drawSink() {
  bool connected = sink && sink->is_connected();
  bool playing = connected && sink->get_audio_state() == ESP_A2D_AUDIO_STATE_STARTED;
  beginFrame();
  icoBTSmall(0, 1);
  oled.setCursor(12, 1);
  oled.print("Phone Music");
  drawVolBars(100, 0, sinkVol, 127);
  oled.drawFastHLine(0, 10, 128, WHITE);

  if (!connected) {
    printCentered(((millis() / 600) & 1) ? "Pair with phone:" : "Waiting...", 64, 16);
    printCentered("\"ESP32 Music\"", 64, 30);
  } else {
    printCentered("Phone connected", 64, 14);
    String title = metaTitle[0] ? String(metaTitle) : String("Play music on phone");
    drawMarquee(title, 27);
    printCentered(fit(String(metaArtist), 21).c_str(), 64, 38);
  }
  drawControls(57, playing);
  oled.display();
}

static void setupSink() {
  sink = new BluetoothA2DPSink();
  i2s_pin_config_t pc;
  pc.mck_io_num = I2S_PIN_NO_CHANGE;
  pc.bck_io_num = I2S_BCLK;
  pc.ws_io_num = I2S_LRCLK;
  pc.data_out_num = I2S_DOUT;
  pc.data_in_num = I2S_PIN_NO_CHANGE;
  sink->set_pin_config(pc);
  sink->set_avrc_metadata_attribute_mask(ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST);
  sink->set_avrc_metadata_callback(avrcMeta);
  sink->start("ESP32 Music");
  sink->set_volume(sinkVol);
  mqStart = millis();
  drawSink();
}

static void loopSink() {
  static uint32_t last = 0;
  uint8_t e = readEvent();
  if (e == E_NEXT)       sink->next();
  else if (e == E_DOWN)  { sinkVol = min(sinkVol + 4, 127); sink->set_volume(sinkVol); metaChanged = true; }
  else if (e == E_UP)    { sinkVol = max(sinkVol - 4, 0);   sink->set_volume(sinkVol); metaChanged = true; }
  else if (e == E_OK)    { if (sink->get_audio_state() == ESP_A2D_AUDIO_STATE_STARTED) sink->pause(); else sink->play(); }
  else if (e == E_BACK)  setMode(0);

  uint32_t interval = textNeedsScroll(String(metaTitle)) ? 90 : 300;
  if (metaChanged || e != E_NONE || millis() - last >= interval) {
    metaChanged = false;
    last = millis();
    drawSink();
  }
}

// =====================================================
void setup() {
  Serial.begin(115200);
  esp_reset_reason_t rr = esp_reset_reason();
  Serial.printf("\nBoot: reset reason %d, free heap %u\n", (int)rr, (unsigned)ESP.getFreeHeap());
#if AUDIO_DEBUG
  audioLogger = &Serial;
#endif
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(OLED_I2C_HZ);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) Serial.println("OLED not found");

  pinMode(ROT_CLK, INPUT_PULLUP);
  pinMode(ROT_DT, INPUT_PULLUP);
  pinMode(ROT_SW, INPUT_PULLUP);
  pinMode(BTN_NEXT, INPUT_PULLUP);
  rotPrev = (digitalRead(ROT_CLK) << 1) | digitalRead(ROT_DT);
  attachInterrupt(digitalPinToInterrupt(ROT_CLK), rotISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ROT_DT), rotISR, CHANGE);

  prefs.begin("music", false);
  mode = prefs.getUChar("mode", 0);
  earName = prefs.getString("ear", "");
  level = constrain((int)prefs.getUChar("lvl", VOL_DEFAULT), 0, VOL_MAX);
  if (mode == 3 && earName.length() == 0) mode = 2;
  if (mode > 3) mode = 0;
  if (mode == 1 || mode == 2) prefs.putUChar("mode", 0);   // after power-off, start in speaker mode

  // Tell the user why the board restarted (crash / watchdog / low power)
  const char *why = nullptr;
  switch (rr) {
    case ESP_RST_PANIC:    why = "Crash (panic)"; break;
    case ESP_RST_INT_WDT:  why = "Watchdog (interrupt)"; break;
    case ESP_RST_TASK_WDT: why = "Watchdog (task)"; break;
    case ESP_RST_WDT:      why = "Watchdog"; break;
    case ESP_RST_BROWNOUT: why = "Low power (brownout)"; break;
    default: break;
  }
  if (why) { showMsg("Last reset:", why); delay(2500); }

  splash();
  if (mode == 1) setupSink();
  else setupPlayer();
}

void loop() {
  if (mode == 1) loopSink();
  else loopPlayer();
}
