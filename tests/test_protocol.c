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
    CHECK(minka_key(0x01, MinkaCommandLowerLight) == 0x07E, "lower light key");
    CHECK(minka_key(0x3F, MinkaCommandUpperLight) == 0xFF6, "upper light key");
    CHECK(minka_key_address(0xFF6) == 0x3F, "address of FF6");
    CHECK(minka_key_is_known(0x07F) && !minka_key_is_known(0x040), "known commands");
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
            for(int i = 0; i < MINKA_FRAME_PULSES; i++) {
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
