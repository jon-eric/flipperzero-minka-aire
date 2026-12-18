// Host-side tests for minka_protocol.c. See README.md for how to run them.
//
// Any arguments are RAW .sub recordings of real remotes. Every frame found in them is
// checked against what the encoder makes for the same key.
#include "../minka_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, ...)                                \
    do {                                                \
        if(!(cond)) {                                   \
            failures++;                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while(0)

// Feed one encoded frame and a gap to a decoder, with every HIGH shortened and every LOW
// lengthened by skew. Returns true if the gap, and nothing before it, completes a frame.
static bool receive(MinkaDecoder* decoder, const uint16_t* pulses, int skew, uint16_t* key) {
    for(int i = 0; i < MINKA_FRAME_PULSES; i++) {
        bool level = i % 2 == 0;
        if(minka_decoder_feed(decoder, level, pulses[i] + (level ? -skew : skew), key)) {
            return false;
        }
    }
    return minka_decoder_feed(decoder, false, 11800, key);
}

static void test_keys(void) {
    static const struct {
        MinkaRemote remote;
        uint8_t address;
        MinkaButton button;
        uint16_t key;
    } keys[] = {
        {MinkaRemoteRed, 0x01, MinkaButtonLowerLight, 0x07E},
        {MinkaRemoteRed, 0x3F, MinkaButtonUpperLight, 0xFF6},
        {MinkaRemoteRed, 0x01, MinkaButtonFanOff, 0x07D},
        {MinkaRemoteRed, 0x01, MinkaButtonFanLow, 0x077},
        {MinkaRemoteRed, 0x01, MinkaButtonFanMedium, 0x06F},
        {MinkaRemoteRed, 0x01, MinkaButtonFanHigh, 0x05F},
        {MinkaRemoteRed, 0x00, MinkaButtonFanReverse, 0x03B}, // published, not recorded
        // Published by https://github.com/idatum/labrfcat
        {MinkaRemoteGreen, 0x03, MinkaButtonLowerLight, 0xFC6},
        {MinkaRemoteGreen, 0x03, MinkaButtonUpperLight, 0xFCA},
        {MinkaRemoteGreen, 0x03, MinkaButtonFanOff, 0xFC5},
        {MinkaRemoteGreen, 0x03, MinkaButtonFanLow, 0xFCD},
        {MinkaRemoteGreen, 0x03, MinkaButtonFanMedium, 0xFCB},
        {MinkaRemoteGreen, 0x03, MinkaButtonFanHigh, 0xFC7},
        {MinkaRemoteGreen, 0x03, MinkaButtonFanReverse, 0xFCE}, // from an RCS212
        // Published by https://github.com/netik/minka_control
        {MinkaRemoteGreen, 0x7F, MinkaButtonFanOff, 0x805},
        {MinkaRemoteGreen, 0x7F, MinkaButtonFanLow, 0x80D},
        {MinkaRemoteGreen, 0x7F, MinkaButtonFanMedium, 0x80B},
        {MinkaRemoteGreen, 0x7F, MinkaButtonFanHigh, 0x807},
    };
    for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        uint16_t key = minka_key(keys[i].remote, keys[i].address, keys[i].button);
        CHECK(key == keys[i].key, "key %zu is %03X, expected %03X", i, key, keys[i].key);
    }
    CHECK(minka_release_key(MinkaRemoteRed, 0x01) == 0x07F, "red release key");
}

static void test_identify(void) {
    for(MinkaRemote remote = 0; remote < MinkaRemoteCount; remote++) {
        for(int address = 0; address < (remote == MinkaRemoteRed ? 64 : 256); address++) {
            for(MinkaButton button = 0; button < MinkaButtonCount; button++) {
                MinkaRemote heard_remote = MinkaRemoteCount;
                uint8_t heard_address = 0;
                bool heard = minka_identify_fan_off(
                    minka_key(remote, address, button), &heard_remote, &heard_address);
                if(button == MinkaButtonFanOff) {
                    CHECK(
                        heard && heard_remote == remote && heard_address == address,
                        "fan off of remote %d address %02X",
                        remote,
                        address);
                } else if(remote == MinkaRemoteGreen && button == MinkaButtonFanLow) {
                    // With the last two switches off, this is the same as a red fan off
                    CHECK(heard == !(address & 3), "fan low of green address %02X", address);
                } else {
                    CHECK(!heard, "button %d of remote %d identified", button, remote);
                }
            }
        }
    }
    MinkaRemote remote;
    uint8_t address;
    CHECK(
        !minka_identify_fan_off(minka_release_key(MinkaRemoteRed, 1), &remote, &address),
        "red release key identified");
}

static void test_address_step(void) {
    static const int counts[] = {[MinkaRemoteRed] = 32, [MinkaRemoteGreen] = 256};
    for(MinkaRemote remote = 0; remote < MinkaRemoteCount; remote++) {
        uint8_t address = 0x01;
        int count = 0;
        do {
            uint8_t next = minka_address_step(remote, address, 1);
            CHECK(minka_address_step(remote, next, -1) == address, "step back to %02X", address);
            address = next;
            count++;
        } while(address != 0x01 && count < 1000);
        CHECK(count == counts[remote], "remote %d has %d addresses", remote, count);
    }
    CHECK(minka_address_step(MinkaRemoteRed, 0x00, -1) == 0x1F, "red wraps around");
    CHECK(minka_address_step(MinkaRemoteRed, 0x30, 1) == 0x11, "red recovers from odd address");
}

static void test_waveform(void) {
    enum {
        S = MINKA_SHORT_US,
        L = MINKA_LONG_US
    };
    // clang-format off
    static const uint16_t expected[MINKA_FRAME_PULSES] = {
        S,
        S, L,  S, L,  S, L,  S, L,  S, L,  L, S, // address 000001
        L, S,  L, S,  L, S,  L, S,  L, S,  S, L, // lower light 111110
    };
    // clang-format on
    uint16_t pulses[MINKA_FRAME_PULSES];
    minka_encode(0x07E, pulses);
    CHECK(!memcmp(pulses, expected, sizeof(pulses)), "waveform of 07E");
}

static void test_round_trip(void) {
    // Real receivers stretch one level and shrink the other, by about 25 us on a Flipper
    static const int skews[] = {0, 25, 80, -80};
    for(uint16_t key = 0; key < 1 << MINKA_BITS; key++) {
        uint16_t pulses[MINKA_FRAME_PULSES], decoded = 0xFFFF;
        minka_encode(key, pulses);

        for(size_t i = 0; i < sizeof(skews) / sizeof(skews[0]); i++) {
            MinkaDecoder decoder = {0};
            bool complete = receive(&decoder, pulses, skews[i], &decoded);
            CHECK(
                complete && decoded == key,
                "key %03X with skew %d decoded as %03X",
                key,
                skews[i],
                decoded);
        }
    }
}

static void test_recovers_from_noise(void) {
    uint16_t pulses[MINKA_FRAME_PULSES], key = 0;
    minka_encode(0x07E, pulses);

    MinkaDecoder decoder = {0};
    for(int i = 0; i < 9; i++) {
        minka_decoder_feed(&decoder, i % 2 == 0, pulses[i], &key); // cut off mid-frame
    }
    CHECK(!minka_decoder_feed(&decoder, false, 12000, &key), "truncated frame accepted");
    CHECK(receive(&decoder, pulses, 0, &key) && key == 0x07E, "frame after truncated one");

    decoder = (MinkaDecoder){0};
    static const uint16_t noise[] = {330, 65, 2650, 330, 99, 700, 350, 340};
    for(int i = 0; i < 8; i++) {
        minka_decoder_feed(&decoder, i % 2 == 0, noise[i], &key);
    }
    CHECK(!minka_decoder_feed(&decoder, false, 12000, &key), "noise accepted");
    CHECK(receive(&decoder, pulses, 0, &key) && key == 0x07E, "frame after noise");
}

static void check_recording(const char* path) {
    FILE* file = fopen(path, "r");
    CHECK(file, "cannot open %s", path);
    if(!file) return;

    static char line[1 << 16];
    MinkaDecoder decoder = {0};
    long history[MINKA_FRAME_PULSES + 1] = {0}; // a frame and the gap that completed it
    int last_key = -1, run = 0;

    printf("%s:", path);
    while(fgets(line, sizeof(line), file)) {
        if(strncmp(line, "RAW_Data:", 9)) continue;
        char *cursor = line + 9, *end;
        for(long value = strtol(cursor, &end, 10); end != cursor;
            cursor = end, value = strtol(cursor, &end, 10)) {
            memmove(history, history + 1, sizeof(history) - sizeof(history[0]));
            history[MINKA_FRAME_PULSES] = value;

            uint16_t key;
            if(!minka_decoder_feed(&decoder, value > 0, labs(value), &key)) continue;

            uint16_t ideal[MINKA_FRAME_PULSES];
            minka_encode(key, ideal);
            // Not the sync pulse, which can run into noise before it
            for(int i = 1; i < MINKA_FRAME_PULSES; i++) {
                CHECK(
                    labs(labs(history[i]) - ideal[i]) < 120,
                    "key %03X pulse %d is %ld us, encoder makes %u",
                    key,
                    i,
                    labs(history[i]),
                    ideal[i]);
            }

            if(key != last_key) {
                if(run) printf(" %03Xx%d", last_key, run);
                last_key = key;
                run = 0;
            }
            run++;
        }
    }
    if(run) printf(" %03Xx%d", last_key, run);
    printf(run ? "\n" : " no frames\n");
    fclose(file);
}

int main(int argc, char** argv) {
    test_keys();
    test_identify();
    test_address_step();
    test_waveform();
    test_round_trip();
    test_recovers_from_noise();
    for(int i = 1; i < argc; i++) {
        check_recording(argv[i]);
    }
    if(failures) {
        printf("%d FAILED\n", failures);
    } else {
        printf("all tests passed\n");
    }
    return failures != 0;
}
