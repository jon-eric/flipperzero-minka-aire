#include "minka_radio.h"

#include <furi.h>
#include <furi_hal.h>
#include <lib/subghz/devices/cc1101_configs.h>

// Halfway between the two kinds of remote. The receiver is 650 kHz wide, so it hears both.
#define LISTEN_FREQUENCY_HZ 304062500

// How far from a remote's own frequency the app will transmit, when the firmware doesn't allow
// that one. A red LED fan has been seen responding to a green LED remote, which is this far off.
#define MAX_FREQUENCY_OFFSET_HZ 375000

// Real remotes leave 11.8 ms between frames. Restarting the transmitter takes up the rest.
#define FRAME_GAP_MS 8

// Identical frames in a row needed before trusting a received address
#define LISTEN_FRAMES 3

#define HEARD_NOTHING (-1)

struct MinkaRadio {
    FuriThread* thread;
    uint32_t frequencies[MinkaRemoteCount]; // what each remote is sent on, 0 if nothing is allowed

    // Transmit
    MinkaRemote remote;
    uint8_t address;
    MinkaButton button;
    uint16_t pulses[MINKA_FRAME_PULSES];
    size_t pulse_index;
    volatile bool released;

    // Listen
    bool listening;
    MinkaDecoder decoder;
    uint16_t last_key;
    uint8_t last_key_count;
    volatile int32_t heard_key;
};

static void minka_radio_wake(uint32_t frequency) {
    furi_hal_power_suppress_charge_enter();
    furi_hal_subghz_reset();
    furi_hal_subghz_idle();
    furi_hal_subghz_load_custom_preset(subghz_device_cc1101_preset_ook_650khz_async_regs);
    furi_hal_subghz_set_frequency_and_path(frequency);
}

static void minka_radio_sleep(void) {
    furi_hal_subghz_sleep();
    furi_hal_power_suppress_charge_exit();
}

// Called from an interrupt
static LevelDuration minka_radio_next_pulse(void* context) {
    MinkaRadio* radio = context;
    if(radio->pulse_index == MINKA_FRAME_PULSES) return level_duration_reset();
    size_t index = radio->pulse_index++;
    return level_duration_make(index % 2 == 0, radio->pulses[index]);
}

// Each frame is its own async transmission. Streaming them all through one would be
// simpler, but the HAL buffers about 10 frames ahead, so lights would keep dimming for
// up to a quarter second after the button is released.
static void minka_radio_send_frame(MinkaRadio* radio, uint16_t key) {
    minka_encode(key, radio->pulses);
    radio->pulse_index = 0;
    furi_check(furi_hal_subghz_start_async_tx(minka_radio_next_pulse, radio));
    while(!furi_hal_subghz_is_async_tx_complete()) {
        furi_delay_ms(1);
    }
    furi_hal_subghz_stop_async_tx();
    furi_delay_ms(FRAME_GAP_MS);
}

static int32_t minka_radio_transmit_thread(void* context) {
    MinkaRadio* radio = context;
    const MinkaRemoteInfo* info = &minka_remotes[radio->remote];

    uint16_t key = minka_key(radio->remote, radio->address, radio->button);
    for(uint32_t frames = 0; !radio->released || frames < info->press_frames; frames++) {
        minka_radio_send_frame(radio, key);
    }

    key = minka_release_key(radio->remote, radio->address);
    for(uint32_t frames = 0; frames < info->release_frames; frames++) {
        minka_radio_send_frame(radio, key);
    }

    minka_radio_sleep();
    return 0;
}

// The firmware refuses to turn the transmitter on for a frequency it doesn't allow
static bool minka_radio_can_transmit(uint32_t frequency) {
    minka_radio_wake(frequency);
    bool allowed = furi_hal_subghz_tx();
    furi_hal_subghz_idle();
    minka_radio_sleep();
    return allowed;
}

// The frequency nearest to the given one that the region's bands include, or 0 if none is
// within MAX_FREQUENCY_OFFSET_HZ
static uint32_t minka_radio_nearest_in_region(uint32_t frequency) {
    const FuriHalRegion* region = furi_hal_region_get();
    if(!region) return 0; // not provisioned

    uint32_t nearest = 0;
    uint32_t nearest_offset = MAX_FREQUENCY_OFFSET_HZ + 1;
    for(uint16_t i = 0; i < region->bands_count; i++) {
        const FuriHalRegionBand* band = &region->bands[i];
        uint32_t candidate = CLAMP(frequency, band->end, band->start);
        uint32_t offset = candidate > frequency ? candidate - frequency : frequency - candidate;
        if(offset < nearest_offset) {
            nearest = candidate;
            nearest_offset = offset;
        }
    }
    return nearest;
}

static uint32_t minka_radio_choose_frequency(uint32_t frequency) {
    if(minka_radio_can_transmit(frequency)) return frequency;
    // The firmware only allows the bands of the Flipper's region
    uint32_t nearest = minka_radio_nearest_in_region(frequency);
    if(nearest && minka_radio_can_transmit(nearest)) return nearest;
    return 0;
}

MinkaRadio* minka_radio_alloc(void) {
    MinkaRadio* radio = malloc(sizeof(MinkaRadio));
    for(MinkaRemote remote = 0; remote < MinkaRemoteCount; remote++) {
        radio->frequencies[remote] = minka_radio_choose_frequency(minka_remotes[remote].frequency);
    }
    radio->thread = furi_thread_alloc_ex("MinkaRadioTx", 2048, minka_radio_transmit_thread, radio);
    return radio;
}

void minka_radio_free(MinkaRadio* radio) {
    minka_radio_listen_stop(radio);
    minka_radio_release(radio);
    furi_thread_join(radio->thread);
    furi_thread_free(radio->thread);
    free(radio);
}

bool minka_radio_press(MinkaRadio* radio, MinkaRemote remote, uint8_t address, MinkaButton button) {
    furi_check(!radio->listening);
    // Let the previous press finish its frames
    minka_radio_release(radio);
    furi_thread_join(radio->thread);

    uint32_t frequency = radio->frequencies[remote];
    if(!frequency) return false;
    minka_radio_wake(frequency);

    radio->remote = remote;
    radio->address = address;
    radio->button = button;
    radio->released = false;
    furi_thread_start(radio->thread);
    return true;
}

void minka_radio_release(MinkaRadio* radio) {
    radio->released = true;
}

// Called from an interrupt
static void minka_radio_receive_pulse(bool level, uint32_t duration, void* context) {
    MinkaRadio* radio = context;
    uint16_t key;
    if(!minka_decoder_feed(&radio->decoder, level, duration, &key)) return;

    if(key != radio->last_key) radio->last_key_count = 0;
    radio->last_key = key;
    if(radio->last_key_count < LISTEN_FRAMES) radio->last_key_count++;
    if(radio->last_key_count == LISTEN_FRAMES) radio->heard_key = key;
}

void minka_radio_listen_start(MinkaRadio* radio) {
    furi_check(!radio->listening);
    minka_radio_release(radio);
    furi_thread_join(radio->thread);

    radio->listening = true;
    radio->decoder = (MinkaDecoder){0};
    radio->last_key_count = 0;
    radio->heard_key = HEARD_NOTHING;
    minka_radio_wake(LISTEN_FREQUENCY_HZ);
    furi_hal_subghz_start_async_rx(minka_radio_receive_pulse, radio);
}

bool minka_radio_listen_result(MinkaRadio* radio, MinkaRemote* remote, uint8_t* address) {
    int32_t key = radio->heard_key;
    return radio->listening && key != HEARD_NOTHING &&
           minka_identify_fan_off(key, remote, address);
}

void minka_radio_listen_stop(MinkaRadio* radio) {
    if(!radio->listening) return;
    furi_hal_subghz_stop_async_rx();
    minka_radio_sleep();
    radio->listening = false;
}
