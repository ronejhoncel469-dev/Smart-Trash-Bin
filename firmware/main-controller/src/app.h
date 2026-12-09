// Shared plumbing between the main-controller FreeRTOS tasks.
//
//  control (core 1)  owns: Controller state machine, RC522, servos, solenoid
//  sensors (core 1)  owns: HC-SR04 x4, INA226 x2
//  ui      (core 1)  owns: LCD, PCF8574 LEDs, buzzer
//  link    (core 0)  owns: UART1 to the S3, ACK/retry, outbox, CFG/CARD/TIME
//
// Tasks talk only through the queues and mutex-guarded objects below.
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "bin_config.h"
#include "card_cache.h"
#include "controller.h"
#include "sb_messages.h"

namespace app {

// ---- control task inbox ----------------------------------------------------------
enum class CtlType : uint8_t { CARD, ITEM, DET, FILL, BATT, CAMERA, CONFIG, LINK_FAULT };

struct CtlEvent {
  CtlType type;
  char text[sb::proto::kUidLen];  // CARD uid / LINK_FAULT text
  sb::proto::DetMsg det;
  uint8_t index;
  uint8_t pct;
  float volts;
  bool flag;
};

// ---- link task outbox ------------------------------------------------------------
struct LinkOut {
  sb::proto::MsgType type;
  sb::proto::EvtMsg evt;
  sb::proto::LockMsg lock;
  sb::proto::TapMsg tap;
  sb::proto::AlertMsg alert;
  sb::proto::StatMsg stat;
};

// ---- UI model (written by control, rendered by ui) -----------------------------------
struct UiModel {
  char lines[4][21];
  bool backlight;
  bool dim;
  sb::Rgb rgb;
  bool full[4];
  uint32_t version;
};

extern QueueHandle_t ctlQueue;      // CtlEvent
extern QueueHandle_t linkQueue;     // LinkOut
extern QueueHandle_t sensorQueue;   // int8_t: compartment index, -1 = all
extern QueueHandle_t buzzQueue;     // uint8_t: sb::Beep
extern SemaphoreHandle_t i2cMutex;  // Wire is shared by ui + sensors
extern SemaphoreHandle_t cfgMutex;  // guards config
extern SemaphoreHandle_t cardsMutex;
extern SemaphoreHandle_t uiMutex;

extern sb::BinConfig config;
extern sb::CardCache cards;
extern UiModel ui;

// Network time from the S3 (TIME messages). 0 until known.
void setUnixTime(uint32_t unixTs);
uint32_t unixTime();

// Helpers to post to queues without blocking the caller for long.
void postCtl(const CtlEvent& e);
void postLink(const LinkOut& m);
void requestMeasure(int8_t index);
void beep(sb::Beep b);

// ---- persistence (storage.cpp) -------------------------------------------------------
void storageBegin();
void loadConfig(sb::BinConfig& c);
void saveConfig(const sb::BinConfig& c);
uint32_t nextSeq(sb::proto::MsgType type);  // EVT / LOCK / TAP streams, persisted in NVS
bool loadCards(sb::CardCache& c);
bool saveCards(const sb::CardCache& c);

// ---- tasks ------------------------------------------------------------------------------
void controlTask(void*);
void sensorsTask(void*);
void uiTask(void*);
void linkTask(void*);

void watchdogBegin();

}  // namespace app
