#include "lora.h"
#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>

constexpr int NSS = 8, CLK = 9, DO = 10, DI = 11, RST = 12, READY = 13, DIO1 = 14;   // Heltec schematic V3.2
constexpr int POWER = 14;                                                            // dBm = 25 mW

static SPIClass bus(HSPI);
static SX1262 radio = new Module(NSS, DIO1, RST, READY, bus);
static bool running = false, sending = false, clockOn = false, probing = false;
static uint32_t probeAt = 0;
static uint32_t sentAt = 0;

void loraHold() {
  pinMode(NSS, OUTPUT); digitalWrite(NSS, HIGH);
  pinMode(RST, OUTPUT); digitalWrite(RST, LOW);
}
// The clock crystal needs 5 ms to start. For the spectrum it stays on: a step takes 3 ms, not 8.
static void keepClock(bool on) { if (on != clockOn) { clockOn = on; radio.setStandbyXOSC(on); } }

bool loraStart(const LoraConfig& c) {
  if (running) keepClock(false);
  bus.begin(CLK, DI, DO, NSS);
  pinMode(DIO1, INPUT);
  radio.tcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V8;
  ConfigLoRa_t r;
  r.frequency = c.hz; r.bandwidth = c.bandwidth; r.spreadingFactor = c.sf; r.codingRate = c.cr;
  r.syncWord = c.sync; r.preambleLength = c.preamble; r.power = POWER;
  int16_t e = radio.begin(r);
  if (e == RADIOLIB_ERR_NONE) e = radio.setDio2AsRfSwitch(true);
  if (e == RADIOLIB_ERR_NONE) e = radio.setRxBoostedGainMode(true);
  if (e == RADIOLIB_ERR_NONE) e = radio.startReceive();
  sending = probing = false;
  running = e == RADIOLIB_ERR_NONE;
  if (!running) { Serial.printf("LoRa radio error %d\n", e); loraStop(); }
  return running;
}
void loraStop() {
  if (running) { keepClock(false); radio.sleep(false); }
  running = sending = probing = false;
  bus.end();
  loraHold();
}
bool loraReceive(LoraPacket& p) {
  if (!running || sending || probing || digitalRead(DIO1) == LOW) return false;
  uint8_t data[256];
  size_t n = radio.getPacketLength();
  if (n > 255) n = 255;
  int16_t e = radio.readData(data, n);
  bool some = n > 0 && (e == RADIOLIB_ERR_NONE || e == RADIOLIB_ERR_CRC_MISMATCH);
  if (some) {
    p.data.assign((char*)data, n);
    p.rssi = lroundf(radio.getRSSI()); p.snr = radio.getSNR(); p.good = e == RADIOLIB_ERR_NONE;
  }
  radio.startReceive();
  return some;
}
int loraSend(const std::string& data) {
  if (!running || sending || probing) return -1;
  if (digitalRead(DIO1) == HIGH) return 0;               // a packet waits to be read first
  int16_t e = radio.scanChannel();                       // listen before talking
  if (e == RADIOLIB_LORA_DETECTED) { radio.startReceive(); return 0; }
  e = radio.startTransmit((const uint8_t*)data.data(), data.size());
  if (e != RADIOLIB_ERR_NONE) { radio.startReceive(); return -1; }
  sending = true; sentAt = millis();
  return 1;
}
bool loraSending() {
  if (sending && (digitalRead(DIO1) == HIGH || millis() - sentAt > 8000)) {
    radio.finishTransmit();
    radio.startReceive();
    sending = false;
  }
  return sending;
}
void loraProbe(const LoraConfig& c) {
  if (!running) return;
  probing = true; probeAt = millis();
  keepClock(true);
  radio.standby();
  int16_t e = radio.setFrequency(c.hz);
  if (e == RADIOLIB_ERR_NONE) e = radio.setBandwidth(c.bandwidth);
  if (e == RADIOLIB_ERR_NONE) e = radio.setSpreadingFactor(c.sf);
  if (e == RADIOLIB_ERR_NONE) e = radio.startChannelScan();
  if (e != RADIOLIB_ERR_NONE) Serial.printf("LoRa probe error %d\n", e);
}
int loraProbed() {
  if (!running || !probing) return 0;
  if (digitalRead(DIO1) == LOW) return millis() - probeAt > 1000 ? 0 : -1;
  return radio.getChannelScanResult() == RADIOLIB_LORA_DETECTED;
}
int loraLevel(uint32_t hz) {
  if (!running) return -127;
  keepClock(true);
  radio.standby();
  radio.setFrequency(hz);
  radio.startReceive();
  delayMicroseconds(1000);                               // the receiver needs a moment
  float best = -127;
  for (int i = 0; i < 3; i++) { float v = radio.getRSSI(false); if (v > best && v < 0) best = v; delayMicroseconds(150); }
  return lroundf(best);
}
