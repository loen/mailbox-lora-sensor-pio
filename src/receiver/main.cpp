// Receiver firmware: the indoor board. This file deals with the display, the button and the
// LED; packets, ACKs and the mail state are handled by MailboxReceiver in lib/mailbox_core.
//
// The board starts in one of two modes, and changes between them by restarting:
//   setup   – no settings yet, or the button was held: the app sends them over BLE (setup_mode)
//   normal  – Wi-Fi, MQTT and the REST API (network)
// LoRa works in both, so no mail is missed during setup.
#include <Arduino.h>

#include <SSD1306Wire.h>
#include <WiFi.h>
#include <Wire.h>

#include "battery.h"
#include "button_gesture.h"
#include "config_store.h"
#include "heltec_v2_pins.h"
#include "link_status.h"
#include "mailbox_arduino.h"
#include "mailbox_receiver.h"
#include "network.h"
#include "setup_mode.h"
#include "time_format.h"
#include "update_trial.h"
#include "updater.h"

#ifdef MAILBOX_DEV_DEFAULTS
#include "arduino_secrets.h"   // see arduino_secrets.h.example
#endif

using namespace mailbox;

#define SCREEN_TIMEOUT_MS 60000   // OLED turns off after this much inactivity (prevents burn-in)

// The mail state is read by the network task on core 0 and written by loop() on core 1.
class PortMutex : public Mutex {
 public:
  void lock() override { taskENTER_CRITICAL(&mux_); }
  void unlock() override { taskEXIT_CRITICAL(&mux_); }

 private:
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
};

SerialLogger logger;
ArduinoClock clock_;
PortMutex stateMutex;
RadioLibRadio radio(logger);
MailboxReceiver receiver(radio, clock_, logger, stateMutex);

SSD1306Wire display(0x3c, OLED_SDA, OLED_SCL);

bool setupMode = false;                 // decided once, at start
bool haveConfig = false;
ButtonGesture button;
UpdateTrial trial;                      // of a new firmware version
RadioQuiet radioQuiet;

unsigned long mailTime = 0;
bool mailTimeKnown = false;             // false for mail from before a reset or a power cut

bool screenOn = true;                   // OLED state (core 1 only)
unsigned long screenOnSince = 0;        // last activity that kept the display on

// ================= LoRa, display, button =================
void configureLoRa() {
  int st = radio.begin();
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("!! Radio init failed: %d\n", st);
    display.clear();
    display.drawString(0, 0, "Radio init failed: " + String(st));
    display.display();
    if (updater::onTrial()) esp_restart();    // back to the previous version
    for (;;) delay(1000);
  }
}

// What letting go of the button would do now
void drawHoldHint() {
  display.setFont(ArialMT_Plain_16);
  switch (button.pending()) {
    case ButtonGesture::Action::Setup:
      display.drawString(0, 0, "Release: setup");
      break;
    case ButtonGesture::Action::FactoryReset:
      display.drawString(0, 0, "Release: erase");
      break;
    default:
      display.drawString(0, 0, "Keep holding");
      break;
  }
  display.setFont(ArialMT_Plain_10);
  display.drawString(0, 28, "5 s: setup mode");
  display.drawString(0, 42, "10 s: erase all settings");
}

void drawSetup() {
  display.setFont(ArialMT_Plain_10);
  display.drawString(0, 0, "Setup: open the app");
  display.drawString(0, 13, setup_mode::bleName().c_str());
  display.setFont(ArialMT_Plain_16);
  display.drawString(0, 28, ("Code " + setup_mode::code()).c_str());
  display.setFont(ArialMT_Plain_10);
  display.drawString(0, 50, setup_mode::statusLine().c_str());
}

void drawMail();

void drawScreen() {
  if (!screenOn) return;                      // display off – nothing to draw
  display.clear();
  display.setTextAlignment(TEXT_ALIGN_LEFT);
  if (button.isLongHold()) drawHoldHint();
  else if (setupMode) drawSetup();
  else drawMail();
  display.display();
}

String updateLine(const UpdateStatus &update) {
  const String line = ("Update " + update.target + ": ").c_str();
  switch (update.state) {
    case UpdateState::Downloading: return line + update.percent() + " %";
    case UpdateState::WaitingRestart: return line + "restarting";
    case UpdateState::Confirming: return line + "testing";
    default: return line + "checking";
  }
}

void drawMail() {
  MailState s = receiver.state();

  display.setFont(ArialMT_Plain_16);
  display.drawString(0, 0, s.mail ? "MAIL!" : "No mail");

  display.setFont(ArialMT_Plain_10);
  if (s.mail) {
    display.drawString(0, 20, mailTimeKnown
        ? "Opened " + String(formatAgo(millis() - mailTime).c_str()) + " ago"
        : String("Opened before restart"));
  }
  // MQTT shows the PubSubClient state code while disconnected, e.g. -2 = broker unreachable,
  // 4/5 = rejected credentials
  LinkStatus link;
  link.wifiOk = network::wifiOk();
  link.mqttOk = network::mqttOk();
  link.mqttTried = network::mqttTried();
  link.mqttCode = network::mqttState();
  link.sinceStartMs = millis();
  const String net = formatLinkStatus(link).c_str();
  display.drawString(0, 36, "Opens: " + String(s.count) + "  " + net);
  const UpdateStatus update = updater::status();
  if (update.inProgress()) {
    display.drawString(0, 50, updateLine(update));
  } else if (s.hasPacket) {
    display.drawString(0, 50, "RSSI " + String(s.rssi) + "  SNR " + String(s.snr, 1));
  }
  // Top right corner: the sender's battery and this board's firmware version
  const String installed = updater::installedVersion();
  const String version = installed.isEmpty() ? String("dev") : "v" + installed;
  display.setTextAlignment(TEXT_ALIGN_RIGHT);
  display.drawString(128, 3, version);
  if (s.batteryMv > 0) {
    display.drawString(128 - display.getStringWidth(version) - 6, 3,
                       String(batteryPercent(s.batteryMv)) + "%");
  }
}

// Turns the display on (if needed) and restarts the inactivity timeout
void wakeScreen() {
  screenOnSince = millis();
  if (!screenOn) {
    screenOn = true;
    display.displayOn();
  }
  drawScreen();
}

void sleepScreen() {
  screenOn = false;
  display.displayOff();               // the LED still signals new mail
}

void clearMail() {
  receiver.clearMail();
  config_store::saveMail(receiver.state());
  digitalWrite(LED_PIN, LOW);
  network::requestPublish();
  drawScreen();
}

void handleRadio() {
  switch (receiver.poll()) {
    case MailboxReceiver::Event::NewMail:
      radioQuiet.onMailboxOpen(millis());
      mailTime = millis();
      mailTimeKnown = true;
      config_store::saveMail(receiver.state());
      digitalWrite(LED_PIN, HIGH);
      network::requestPublish();              // core 0 will publish this to MQTT
      wakeScreen();                           // new mail – show it
      break;

    case MailboxReceiver::Event::Duplicate:
      radioQuiet.onMailboxOpen(millis());
      [[fallthrough]];
    case MailboxReceiver::Event::BatteryReport:
      network::requestPublish();              // signal / battery readings changed
      drawScreen();
      break;

    case MailboxReceiver::Event::Ignored:
    case MailboxReceiver::Event::None:
      break;
  }
}

// ================= Changing modes =================
void restart(bool intoSetup) {
  RestartState state;
  state.mail = receiver.state();
  state.mailAgeMs = millis() - mailTime;
  state.mailTimeKnown = mailTimeKnown;
  state.setupRequested = intoSetup;
  restartWith(state);
}

void endTrial() {
  trial.stop();
  disableLoopWDT();
  updater::confirm();
}

void handleUpdate() {
  if (updater::restartPending() && radioQuiet.mayRestart(millis()) && updater::startNewVersion()) {
    restart(false);
  }
  switch (trial.poll(haveConfig, network::wifiOk(), millis())) {
    case UpdateTrial::Step::Confirm:
      endTrial();
      break;
    case UpdateTrial::Step::GoBack:           // any restart does that, see update_trial.h
      if (radioQuiet.mayRestart(millis())) {
        Serial.println("Update: this version does not work, going back");
        restart(false);
      }
      break;
    case UpdateTrial::Step::None:
      break;
  }
}

void handleButton() {
  const ButtonGesture::Action action = button.update(digitalRead(BUTTON_PIN) == LOW, millis());

  static ButtonGesture::Action lastHint = ButtonGesture::Action::None;
  static bool lastHold = false;
  if (button.isLongHold() != lastHold || (lastHold && button.pending() != lastHint)) {
    lastHold = button.isLongHold();
    lastHint = button.pending();
    wakeScreen();                             // show, update or remove the hint
  }

  switch (action) {
    case ButtonGesture::Action::ShortPress:
      if (!screenOn) {
        wakeScreen();                         // first press only wakes the display
      } else if (setupMode) {
        screenOnSince = millis();
        if (haveConfig) restart(false);       // leave setup without changes
      } else {
        screenOnSince = millis();             // keep the display on
        if (receiver.state().mail) clearMail();     // PRG = "mail collected"
      }
      break;

    // The user changes the settings, so do not take the version away from them
    case ButtonGesture::Action::Setup:
      if (trial.active()) endTrial();
      restart(true);
      break;

    case ButtonGesture::Action::FactoryReset:
      Serial.println("Factory reset");
      if (trial.active()) endTrial();
      config_store::factoryReset();
      restart(true);
      break;

    case ButtonGesture::Action::None:
      break;
  }
}

// ================= Setup / loop =================
void startNetwork(bool setupRequested) {
  WiFi.persistent(false);                     // the settings are kept by config_store
  WiFi.mode(WIFI_STA);                        // also needed by the random generator

  DeviceConfig config;
  haveConfig = config_store::load(config);
#ifdef MAILBOX_DEV_DEFAULTS
  if (!haveConfig) {
    config.wifi = {SECRET_WIFI_SSID, SECRET_WIFI_PASS};
    config.mqtt = {SECRET_MQTT_HOST, 1883, SECRET_MQTT_USER, SECRET_MQTT_PASS};
    config.apiToken = config_store::newApiToken();
    haveConfig = config_store::save(config);
  }
  Serial.printf("REST API token: %s\n", config.apiToken.c_str());
#endif
  if (config.apiToken.empty()) config.apiToken = config_store::newApiToken();

  setupMode = setupRequested || !haveConfig;
  if (setupMode) {
    setup_mode::begin(config);
  } else {
    btMemRelease(BT_MODE_BTDM);               // Bluetooth is only used in setup mode
    updater::begin();                         // before the REST API, which uses it
    network::begin(receiver, config);
  }
}

void setup() {
  Serial.begin(115200);
  updater::init();
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  pinMode(OLED_RST, OUTPUT);                  // hardware reset of the OLED
  digitalWrite(OLED_RST, LOW);
  delay(20);
  digitalWrite(OLED_RST, HIGH);
  display.init();
  display.flipScreenVertically();
  display.setFont(ArialMT_Plain_10);

  configureLoRa();

  RestartState saved;
  const bool restarted = takeRestartState(saved);
  if (restarted) {
    receiver.restore(saved.mail);
    mailTime = millis() - saved.mailAgeMs;
    mailTimeKnown = saved.mailTimeKnown;
    config_store::saveMail(saved.mail);       // a factory reset has erased it
  } else if (config_store::loadMail(saved.mail)) {
    receiver.restore(saved.mail);             // reset button, power cut or crash
  }
  digitalWrite(LED_PIN, receiver.state().mail ? HIGH : LOW);

  startNetwork(restarted && saved.setupRequested);
  wakeScreen();                               // display on, timeout starts now

  Serial.println("Receiver ready, waiting for the mailbox to open...");
  receiver.begin();

  if (updater::onTrial()) {
    trial.start(millis());
    enableLoopWDT();                          // a hanging loop() restarts the board after 5 s
  }
}

void loop() {
  handleRadio();

  if (network::takeResetRequest()) clearMail();   // RESET from Home Assistant
  handleButton();
  handleUpdate();
  if (setupMode && setup_mode::finished()) restart(false);

  if (screenOn && millis() - screenOnSince >= SCREEN_TIMEOUT_MS) {
    sleepScreen();
  }

  static unsigned long lastDraw = 0;
  if (millis() - lastDraw >= 1000) {          // refreshes "x min ago" and network status
    lastDraw = millis();
    drawScreen();
  }
  delay(5);
}
