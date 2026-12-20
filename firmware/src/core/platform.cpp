#include "app/app.h"
#include "config.h"

TFT_eSPI tft = TFT_eSPI();
DHTesp dht;
#if BMP_USE_SPI
Adafruit_BMP280 bmp(BMP_CS_PIN);
#else
Adafruit_BMP280 bmp;
#endif
uint16_t touchCal[5] = TOUCH_CALIBRATION;
void service() {
    if (otaStarted) ArduinoOTA.handle();
    yield();
}

void pause(unsigned long ms) {
    unsigned long t0 = millis();
    while (millis() - t0 < ms) service();
}

bool timeValid() {
    return time(nullptr) > 1600000000;
}


bool otaStarted = false;
bool otaActive = false;
