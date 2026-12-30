// Mega test stimulus. Commands over USB serial, 115200.
#include <SPI.h>
#include <Wire.h>

const uint8_t CS = 53, LAT = 22;
long baud = 9600;

// bit-bang "HELLO\n" at 9600 with a 2 us glitch in byte 0, data bit 3
void glitch() {
  Serial1.end();
  pinMode(18, OUTPUT);              // TX1 = PD3
  PORTD |= _BV(3);
  delay(2);
  const char *s = "HELLO\n";
  noInterrupts();
  for (uint8_t i = 0; s[i]; i++) {
    uint16_t f = ((uint16_t)s[i] << 1) | 0x200;   // start, 8 data, stop
    for (uint8_t k = 0; k < 10; k++) {
      if (f & (1 << k)) PORTD |= _BV(3);
      else PORTD &= ~_BV(3);
      if (i == 0 && k == 4) {
        delayMicroseconds(30);
        PIND = _BV(3);              // toggle
        delayMicroseconds(2);
        PIND = _BV(3);
        delayMicroseconds(72);
      } else {
        delayMicroseconds(104);
      }
    }
  }
  interrupts();
  Serial1.begin(baud);
}

void spiSend(bool flip) {
  uint8_t d[] = {0xA5, 0x3C, 0x00, 0xFF};
  if (flip) d[0] ^= 1;
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(CS, LOW);
  for (uint8_t i = 0; i < 4; i++) SPI.transfer(d[i]);
  digitalWrite(CS, HIGH);
  SPI.endTransaction();
}

void setup() {
  Serial.begin(115200);
  Serial1.begin(baud);
  pinMode(CS, OUTPUT);
  digitalWrite(CS, HIGH);
  pinMode(LAT, OUTPUT);
  digitalWrite(LAT, HIGH);
  SPI.begin();
  Wire.begin();
  digitalWrite(SDA, LOW);           // internal 5V pull-ups OFF
  digitalWrite(SCL, LOW);           // external pull-ups go to 3.3V
}

void loop() {
  if (!Serial.available()) return;
  String c = Serial.readStringUntil('\n');
  if (c.startsWith("BAUD ")) {
    baud = c.substring(5).toInt();
    Serial1.flush();
    Serial1.begin(baud);
  } else if (c == "HELLO") {
    Serial1.print("HELLO\n");
  } else if (c == "GLITCH") {
    glitch();
  } else if (c == "I2C") {
    Wire.beginTransmission(0x42);
    Wire.write(0xA5);
    Wire.write(0x3C);
    Wire.endTransmission();
  } else if (c == "SPI 0") {
    spiSend(false);
  } else if (c == "SPI 1") {
    spiSend(true);
  } else if (c == "LAT") {
    digitalWrite(LAT, LOW);
    delayMicroseconds(50);
    digitalWrite(LAT, HIGH);
  } else {
    Serial.println("ERR");
    return;
  }
  Serial.println("OK");
}
