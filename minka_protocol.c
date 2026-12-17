#include "minka_protocol.h"

// Receive tolerances
#define PULSE_MIN_US   150
#define PULSE_SPLIT_US 500
#define PULSE_MAX_US   950
#define GAP_MIN_US     5000

bool minka_key_is_known(uint16_t key) {
    switch(key & 0x3F) {
    case MinkaCommandUpperLight:
    case MinkaCommandLowerLight:
    case MinkaCommandFanOff:
    case MinkaCommandFanLow:
    case MinkaCommandFanMedium:
    case MinkaCommandFanHigh:
    case MinkaCommandReleased:
        return true;
    default:
        return false;
    }
}

void minka_encode(uint16_t key, uint16_t pulses[MINKA_FRAME_PULSES]) {
    *pulses++ = MINKA_SHORT_US;
    for(int bit = MINKA_BITS - 1; bit >= 0; bit--) {
        bool one = (key >> bit) & 1;
        *pulses++ = one ? MINKA_LONG_US : MINKA_SHORT_US;
        *pulses++ = one ? MINKA_SHORT_US : MINKA_LONG_US;
    }
}

bool minka_decoder_feed(MinkaDecoder* decoder, bool level, uint32_t duration, uint16_t* key) {
    if(!level && duration >= GAP_MIN_US) {
        bool complete = decoder->synced && decoder->bits == MINKA_BITS;
        if(complete) *key = decoder->key;
        decoder->synced = false;
        return complete;
    }

    bool valid = duration >= PULSE_MIN_US && duration <= PULSE_MAX_US;
    bool is_long = duration > PULSE_SPLIT_US;

    if(!decoder->synced) {
        // Any short HIGH could be a sync pulse; what follows will prove it or not
        if(level && valid && !is_long) {
            *decoder = (MinkaDecoder){.synced = true};
        }
    } else if(!valid || decoder->bits == MINKA_BITS) {
        decoder->synced = false;
    } else if(!level) {
        decoder->low = duration;
    } else {
        bool low_is_long = decoder->low > PULSE_SPLIT_US;
        if(low_is_long == is_long) {
            decoder->synced = false;
        } else {
            decoder->key = (decoder->key << 1) | low_is_long;
            decoder->bits++;
        }
    }
    return false;
}
