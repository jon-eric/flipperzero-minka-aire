/**
 * Minka-Aire WC210 (red LED remote) RF protocol. Pure C, no Flipper dependencies,
 * so it can be unit tested on a PC.
 *
 * The frame has the same layout as a Holtek HT12E encoder's: a short HIGH sync pulse,
 * then 12 bits, MSB first, each sent as LOW followed by HIGH:
 *
 *     0 = short LOW, long HIGH
 *     1 = long LOW, short HIGH
 *
 * Frames are separated by about 12 ms of LOW. The top 6 bits are the address and the
 * bottom 6 are active-low button lines, so "no button" is all ones.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MINKA_BITS          12
#define MINKA_ADDRESS_COUNT 64
#define MINKA_FRAME_PULSES  (1 + 2 * MINKA_BITS)

// Pulse durations, measured from recordings of real remotes
#define MINKA_SHORT_US 336
#define MINKA_LONG_US  672

typedef enum {
    MinkaCommandUpperLight = 0x36,
    MinkaCommandLowerLight = 0x3E,
    MinkaCommandFanOff = 0x3D,
    MinkaCommandFanLow = 0x37,
    MinkaCommandFanMedium = 0x2F,
    MinkaCommandFanHigh = 0x1F,
    MinkaCommandReleased = 0x3F,
} MinkaCommand;

static inline uint16_t minka_key(uint8_t address, MinkaCommand command) {
    return (uint16_t)(address << 6) | command;
}

static inline uint8_t minka_key_address(uint16_t key) {
    return key >> 6;
}

/** True if the low 6 bits of key are one of the MinkaCommand values. */
bool minka_key_is_known(uint16_t key);

/** Fill pulses with durations in microseconds. Levels alternate, starting HIGH. */
void minka_encode(uint16_t key, uint16_t pulses[MINKA_FRAME_PULSES]);

/** Zero-initialize before use. */
typedef struct {
    uint16_t key;
    uint16_t low;
    uint8_t bits;
    bool synced;
} MinkaDecoder;

/**
 * Feed one received pulse. Cheap enough to call from an interrupt.
 * Returns true when the pulse completes a frame, and stores its key.
 */
bool minka_decoder_feed(MinkaDecoder* decoder, bool level, uint32_t duration, uint16_t* key);
