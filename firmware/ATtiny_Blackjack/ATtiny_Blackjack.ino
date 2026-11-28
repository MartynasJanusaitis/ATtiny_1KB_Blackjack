#include <Arduino.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <avr/sfr_defs.h>
#include <util/delay.h>
#include <avr/interrupt.h>

// ------------------------------------------------------------
// Connections: ATtiny13 DIP-8
// ------------------------------------------------------------
// OLED SDA -> PB0, physical pin 5
// OLED SCL -> PB1, physical pin 6
// OLED GND -> GND, physical pin 4
//
#define I2C_SDA PB0
#define I2C_SCL PB1
#define BUTTONS (_BV(PB3) | _BV(PB4))  // bit mask equivalent to 0b00011000 = 0x18

#define OLED_ADDR 0x78
#define OLED_CMD_MODE 0x00
#define OLED_DAT_MODE 0x40

// Drive LOW or release the line to its pull-up resistor.
#define I2C_SDA_HIGH() (DDRB &= ~_BV(I2C_SDA))
#define I2C_SDA_LOW() (DDRB |= _BV(I2C_SDA))
#define I2C_SCL_HIGH() (DDRB &= ~_BV(I2C_SCL))
#define I2C_SCL_LOW() (DDRB |= _BV(I2C_SCL))

// ------------------------------------------------------------
// Software I2C
// ------------------------------------------------------------

// Minimal transmitter: ignores ACK and clock stretching.
void I2C_write(uint8_t data) {
  for (uint8_t i = 8; i; i--) {
    I2C_SDA_LOW();

    if (data & 0x80) {
      I2C_SDA_HIGH();
    }

    I2C_SCL_HIGH();
    data <<= 1;
    asm volatile("nop");
    I2C_SCL_LOW();
  }

  I2C_SDA_HIGH();
  I2C_SCL_HIGH();
  asm volatile("nop");
  I2C_SCL_LOW();
}

void I2C_start(uint8_t address) {
  I2C_SDA_LOW();
  I2C_SCL_LOW();
  I2C_write(address);
}

void I2C_stop(void) {
  I2C_SDA_LOW();
  I2C_SCL_HIGH();
  asm volatile("nop");
  I2C_SDA_HIGH();
}

// ------------------------------------------------------------
// SSD1306-compatible 128x64 initialization
// ------------------------------------------------------------

const uint8_t OLED_INIT_CMD[] PROGMEM = {
  OLED_CMD_MODE,  // Control byte: commands follow
  0x8D, 0x14,     // Internal charge pump on
  0x20, 0x01,     // Vertical addressing mode
  0xA1,           // Segment remap
  0xC8,           // Reverse COM scan
  0xD9, 0xF1,     // Precharge (recommended with internal charge pump)
  0xAF            // Display on
};

// ------------------------------------------------------------
// Font
// ------------------------------------------------------------

const uint8_t OLED_FONT[] PROGMEM = {
  0x7C, 0x12, 0x11, 0x12, 0x7C,  // A
  0x42, 0x61, 0x51, 0x49, 0x46,  // 2
  0x21, 0x41, 0x45, 0x4B, 0x31,  // 3
  0x18, 0x14, 0x12, 0x7F, 0x10,  // 4
  0x27, 0x45, 0x45, 0x45, 0x39,  // 5
  0x3C, 0x4A, 0x49, 0x49, 0x30,  // 6
  0x01, 0x71, 0x09, 0x05, 0x03,  // 7
  0x36, 0x49, 0x49, 0x49, 0x36,  // 8
  0x06, 0x49, 0x49, 0x29, 0x1E,  // 9
  0x7F, 0x00, 0x7F, 0x41, 0x7F,  // 10 (single glyph)
  0x20, 0x40, 0x41, 0x3F, 0x01,  // J
  0x3E, 0x41, 0x51, 0x21, 0x5E,  // Q
  0x7F, 0x08, 0x14, 0x22, 0x41,  // K
  0x0E, 0x1F, 0x3E, 0x1F, 0x0E,  // Hearts
  0x18, 0x5A, 0x77, 0x5A, 0x18,  // Clubs
  0x08, 0x1C, 0x3E, 0x1C, 0x08,  // Diamonds
  0x0C, 0x5E, 0x7F, 0x5E, 0x0C,  // Spades
  0x06, 0x01, 0xB1, 0x11, 0x0E,  // ?
  0x20, 0x4E, 0x40, 0x4E, 0x20,  // :)
  0x40, 0x2E, 0x20, 0x2E, 0x40,  // :(
};

#define CARD_HIDDEN 255
#define CARD_WIN 254
#define CARD_LOSE 253

#define GLYPH_HIDDEN 17
#define GLYPH_WIN 18
#define GLYPH_LOSE 19

// Expand four bits into eight, repeating each bit twice.
const uint8_t SCALE2[] PROGMEM = {
  0x00, 0x03, 0x0C, 0x0F,
  0x30, 0x33, 0x3C, 0x3F,
  0xC0, 0xC3, 0xCC, 0xCF,
  0xF0, 0xF3, 0xFC, 0xFF
};

// ------------------------------------------------------------
// OLED functions
// ------------------------------------------------------------

#define DEALER_PAGE 0
#define STATUS_PAGE 3
#define PLAYER_PAGE 6

void OLED_init(void) {
  _delay_ms(100);

  I2C_start(OLED_ADDR);

  for (const uint8_t* p = OLED_INIT_CMD;
       p < OLED_INIT_CMD + sizeof(OLED_INIT_CMD); p++) {
    I2C_write(pgm_read_byte(p));
  }

  I2C_stop();
}

void OLED_drawChar(uint8_t glyph) {
  uint8_t offset = glyph * 5;

  for (uint8_t col = 0; col < 6; col++) {
    uint8_t pixels = 0;

    pixels = (col < 5) ? pgm_read_byte(&OLED_FONT[offset + col]) : 0;

    uint8_t lo = pgm_read_byte(&SCALE2[pixels & 0x0F]);
    uint8_t hi = pgm_read_byte(&SCALE2[pixels >> 4]);

    I2C_write(lo);
    I2C_write(hi);

    I2C_write(lo);
    I2C_write(hi);
  }
}

void OLED_beginWrite(uint8_t col, uint8_t page_from, uint8_t page_to) {
  I2C_start(OLED_ADDR);
  I2C_write(OLED_CMD_MODE);

  I2C_write(0x21);
  I2C_write(col);
  I2C_write(127);

  I2C_write(0x22);
  I2C_write(page_from);
  I2C_write(page_to);

  I2C_stop();

  I2C_start(OLED_ADDR);
  I2C_write(OLED_DAT_MODE);
}

void OLED_clear(void) {
  OLED_beginWrite(0, 0, 7);

  for (uint16_t i = 0; i < 1024; i++) {
    I2C_write(0);
  }

  I2C_stop();
}

void OLED_displayCard(uint8_t card, uint8_t col, uint8_t page) {
  OLED_beginWrite(col, page, page + 1);

  if (card == CARD_HIDDEN) {
    OLED_drawChar(GLYPH_HIDDEN);
    OLED_drawChar(GLYPH_HIDDEN);
  } else if (card == CARD_WIN) {
    OLED_drawChar(GLYPH_WIN);
  } else if (card == CARD_LOSE) {
    OLED_drawChar(GLYPH_LOSE);
  } else {
    OLED_drawChar(card & 0x0F);
    OLED_drawChar((card >> 4) + 13);
  }

  I2C_stop();
}

// ------------------------------------------------------------
// Random Numbers
// ------------------------------------------------------------

static uint8_t rng;

void seedRandom(void) {
  ADMUX = 1;  // ADC1

  ADCSRA = _BV(ADEN) | _BV(ADPS1) | _BV(ADPS0);

  uint8_t seed = 0;

  for (uint8_t i = 0; i < 8; i++) {
    ADCSRA |= _BV(ADSC);
    while (ADCSRA & _BV(ADSC)) {}

    uint16_t sample = ADC;
    seed = (seed << 1) | (sample & 1);
  }

  ADCSRA = 0;
  rng = seed ? seed : 1;
}

// Returns a pseudorandom value from 1 to 255.
uint8_t random8(void) {
  uint8_t lowBit = rng & 1;
  rng >>= 1;

  if (lowBit) {
    rng ^= 0xB8;
  }

  return rng;
}

// ------------------------------------------------------------
// Buttons
// ------------------------------------------------------------

uint8_t previous_buttons;

// ------------------------------------------------------------
// Game
// ------------------------------------------------------------

#define CARD_WIDTH 24

uint8_t dealerSum;
uint8_t dealerHoleCard;
uint8_t dealerCol;
bool dealerHasAce;

uint8_t playerSum;
uint8_t playerCol;
bool playerHasAce;

bool roundOver;

uint8_t game_drawCard() {
  uint8_t rank;
  do {
    rank = random8() >> 4;
  } while (rank >= 13);

  return rank | ((random8() & 3) << 4);
}

uint8_t game_cardValue(uint8_t card) {
  uint8_t rank = card & 0x0F;
  return rank >= 9 ? 10 : rank + 1;
}

void game_dealDealer(bool hidden) {
  uint8_t card = game_drawCard();
  if (hidden) dealerHoleCard = card;
  dealerSum += game_cardValue(card);
  if ((card & 0x0F) == 0) dealerHasAce = true;
  OLED_displayCard(hidden ? CARD_HIDDEN : card, dealerCol, DEALER_PAGE);
  dealerCol += CARD_WIDTH;
}

void game_dealPlayer() {
  uint8_t card = game_drawCard();
  playerSum += game_cardValue(card);
  if ((card & 0x0F) == 0) playerHasAce = true;
  OLED_displayCard(card, playerCol, PLAYER_PAGE);
  playerCol += CARD_WIDTH;
}

void game_new() {
  roundOver = false;
  OLED_clear();

  dealerSum = 0;
  dealerCol = 0;
  dealerHasAce = false;

  playerSum = 0;
  playerCol = 0;
  playerHasAce = false;

  game_dealDealer(true);  // hole card, face down
  game_dealDealer(false); // face uo

  game_dealPlayer();
  game_dealPlayer();
}

uint8_t game_best(uint8_t sum, bool hasAce) {
  return (hasAce && sum <= 11) ? sum + 10 : sum;
}

void game_hit() {
  if (playerCol < 5 * CARD_WIDTH) {
    game_dealPlayer();
  }
  if (playerSum > 21) {
    OLED_displayCard(dealerHoleCard, 0, DEALER_PAGE);
    OLED_displayCard(CARD_LOSE, 58, STATUS_PAGE);
    roundOver = true;
  }
}

void game_stand() {
  OLED_displayCard(dealerHoleCard, 0, DEALER_PAGE);

  while (game_best(dealerSum, dealerHasAce) < 17 && dealerCol < 5 * CARD_WIDTH) {
    game_dealDealer(false);
  }

  uint8_t p = game_best(playerSum, playerHasAce);
  uint8_t d = game_best(dealerSum, dealerHasAce);

  if (d <= 21 && d > p) {
    OLED_displayCard(CARD_LOSE, 58, STATUS_PAGE);
  } else {
    OLED_displayCard(CARD_WIN, 58, STATUS_PAGE);
  }
  roundOver = true;
}

// ------------------------------------------------------------
// Application
// ------------------------------------------------------------

void setup() {
  seedRandom();
  OLED_init();

  game_new();

  DDRB &= ~BUTTONS;  // Clearing bits 3 and 4
  PORTB |= BUTTONS;  // Enable internal pull-ups
  previous_buttons = PINB;
}

void loop() {
  uint8_t now = PINB;
  uint8_t falling = previous_buttons & ~now & BUTTONS;
  previous_buttons = now;

  if (!roundOver && (falling & _BV(PB3))) {
    game_hit();
  } else if (!roundOver && (falling & _BV(PB4))) {
    game_stand();
  } else if (roundOver && falling) {
    game_new();
  }

  random8();

  _delay_ms(40);
}