// Speaker of the LCDwiki ES3C40P: I2S -> ES8311 codec (I2C 0x18 on the touch bus) -> FM8002E amplifier.
// MCLK 4, BCLK 5, LRCK 7, amplifier enable 1 (low = on). Sound leaves on GPIO 8: the maker's table names
// 6 and 8 from the codec's side ("DO 6" is the microphone coming out of the codec), and with 6 it is silent.
#pragma once
#include "svc_sound.h"
#include <driver/i2s.h>

namespace svc {
static const int AUDIO_AMP = 1;
static const int AUDIO_GAIN[6] = {0, 24, 54, 108, 176, 256}; // volume 0..5
static QueueHandle_t audioQ = nullptr;
static volatile uint8_t audioVol = 3;
static volatile bool audioTalk = true;

static void audioTask(void *) {
  static Mixer m; static int16_t mono[240], both[480];
  bool amp = false;
  for (;;) {
    uint8_t id;
    while (xQueueReceive(audioQ, &id, m.busy() ? 0 : pdMS_TO_TICKS(200)) == pdTRUE) {
      m.talk = audioTalk; // as set when the sound was asked for
      if (audioVol) m.play(id);
      if (m.busy()) break;
    }
    const uint8_t v = audioVol;
    if (!v) m.stop();
    if (amp != (v > 0)) { amp = v > 0; digitalWrite(AUDIO_AMP, amp ? LOW : HIGH); if (amp) vTaskDelay(pdMS_TO_TICKS(60)); }
    if (!m.busy()) continue; // the I2S hardware sends silence by itself
    m.gain = AUDIO_GAIN[v];
    m.render(mono, 240);
    for (int i = 0; i < 240; i++) both[2 * i] = both[2 * i + 1] = mono[i];
    size_t sent; i2s_write(I2S_NUM_0, both, sizeof both, &sent, portMAX_DELAY);
  }
}

// call once from the task that owns the touch bus, after the panel is up. false = no codec answered
static bool audioStart() {
  digitalWrite(AUDIO_AMP, HIGH); pinMode(AUDIO_AMP, OUTPUT); digitalWrite(AUDIO_AMP, HIGH);
  i2s_config_t c = {};
  c.mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_TX);
  c.sample_rate = Mixer::RATE;
  c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  c.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  c.dma_buf_count = 3; c.dma_buf_len = 240;
  c.tx_desc_auto_clear = true;
  c.mclk_multiple = I2S_MCLK_MULTIPLE_256; // 6.144 MHz
  if (i2s_driver_install(I2S_NUM_0, &c, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t p = {};
  p.mck_io_num = 4; p.bck_io_num = 5; p.ws_io_num = 7; p.data_out_num = 8; p.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(I2S_NUM_0, &p) != ESP_OK) { i2s_driver_uninstall(I2S_NUM_0); return false; }
  // Register values as in Espressif's es8311 driver for 24 kHz, 16 bit, clock from the MCLK pin
  auto w = [](uint8_t reg, uint8_t v) { return lgfx::i2c::writeRegister8(1, 0x18, reg, v, 0, 100000).has_value(); };
  bool ok = w(0x00, 0x1F);
  delay(20);
  static const uint8_t R[][2] = {{0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3F}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10}, {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xFF},
                                 {0x09, 0x0C}, {0x0A, 0x0C}, {0x0D, 0x01}, {0x0E, 0x02}, {0x12, 0x00}, {0x13, 0x10}, {0x1C, 0x6A}, {0x37, 0x08}, {0x31, 0x00}, {0x32, 0xBF}};
  for (auto &r : R) ok = ok && w(r[0], r[1]);
  if (ok) audioQ = xQueueCreate(8, 1);
  if (!ok || !audioQ || xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, 3, nullptr, 0) != pdPASS) { i2s_driver_uninstall(I2S_NUM_0); return false; }
  return true;
}
static void audioPlay(uint8_t id) { if (audioQ) xQueueSend(audioQ, &id, 0); }
} // namespace svc
