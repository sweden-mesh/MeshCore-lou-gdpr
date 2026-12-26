#include "BaseUITask.h"
#include <Arduino.h>
#include <helpers/TimeCame.h>

void BaseUITask::loop() {
  if (_display->isOn()) {
    if (timeCame(millis(), _next_refresh, SCREEN_AHEAD_MILLIS)) {
      _display->startFrame();
      long interval = renderCurrScreen();
      _display->endFrame();

      _next_refresh = millis() + interval;
    }
    if (timeCame(millis(), _auto_off, SCREEN_AHEAD_MILLIS)) {
      _display->turnOff();
    }
  }
}