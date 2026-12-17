// Wiring test (FSD 4.2): every button press changes the colour of the
// NeoPixel and of the onboard RGB LED (shows whether the press is detected).
constexpr uint8_t PIN_BUTTON = 2;      // [D1] button to GND, internal pull-up
constexpr uint8_t PIN_NEO_POWER = 4;   // [D3] high = NeoPixel powered
constexpr uint8_t PIN_NEO_DATA = 13;   // [D10] NeoPixel data
constexpr uint8_t PIN_STATUS_LED = 48;  // RGB LED on the SuperMini

struct Color {
  const char *name;
  uint8_t r, g, b;
};
constexpr Color COLORS[] = {
    {"red", 40, 0, 0},     {"green", 0, 40, 0},    {"blue", 0, 0, 40},
    {"yellow", 30, 20, 0}, {"purple", 25, 0, 30},  {"white", 20, 20, 20},
};
constexpr uint8_t COLOR_COUNT = sizeof(COLORS) / sizeof(COLORS[0]);

uint8_t colorIndex = 0;

void showColor() {
  const Color &c = COLORS[colorIndex];
  rgbLedWrite(PIN_NEO_DATA, c.r, c.g, c.b);
  rgbLedWrite(PIN_STATUS_LED, c.r, c.g, c.b);
  Serial.println(c.name);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_NEO_POWER, OUTPUT);
  digitalWrite(PIN_NEO_POWER, HIGH);
  delay(1000);  // let the pixel supply and the USB serial port come up
  showColor();
}

void loop() {
  static bool wasDown = false;
  bool down = digitalRead(PIN_BUTTON) == LOW;
  if (down != wasDown) {
    wasDown = down;
    if (down) {
      colorIndex = (colorIndex + 1) % COLOR_COUNT;
      showColor();
    }
    delay(30);  // debounce
  }
}
