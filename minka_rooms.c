#include "minka_rooms.h"

#include <furi.h>
#include <flipper_format/flipper_format.h>
#include <flipper_format/flipper_format_i.h>
#include <storage/storage.h>

#define TAG "MinkaRooms"

#define ROOMS_PATH        APP_DATA_PATH("rooms.conf")
#define ROOMS_BACKUP_PATH APP_DATA_PATH("rooms.bak")
#define ROOMS_FILETYPE    "Minka-Aire Rooms"
#define ROOMS_VERSION     2 // version 1 had no remotes, because they were all red

static bool minka_rooms_read_remote(FlipperFormat* file, FuriString* string, MinkaRemote* remote) {
    if(!flipper_format_read_string(file, "Remote", string)) return false;
    for(uint32_t i = 0; i < MinkaRemoteCount; i++) {
        if(furi_string_equal(string, minka_remotes[i].name)) {
            *remote = i;
            return true;
        }
    }
    return false;
}

// Read what follows a room's name
static bool minka_rooms_read_settings(
    MinkaRoom* room,
    FlipperFormat* file,
    FuriString* string,
    uint32_t version) {
    room->remote = MinkaRemoteRed;
    size_t start = flipper_format_tell(file);
    bool ok = (version == 1 || minka_rooms_read_remote(file, string, &room->remote)) &&
              flipper_format_read_hex(file, "Address", &room->address, 1);
    // Failing can read past the next room's name
    if(!ok) flipper_format_seek(file, start, FlipperFormatOffsetFromStart);
    return ok;
}

// Only means something after failing to read a line, which stops at the line it found instead
static bool minka_rooms_at_end(FlipperFormat* file) {
    return stream_eof(flipper_format_get_raw_stream(file));
}

// Skips rooms that can't be read. Returns false if there was anything that couldn't.
static bool minka_rooms_read(MinkaRooms* rooms, FlipperFormat* file, FuriString* string) {
    uint32_t version;
    if(!flipper_format_read_header(file, string, &version)) return false;
    if(!furi_string_equal(string, ROOMS_FILETYPE) || version > ROOMS_VERSION) return false;

    // Strict, so that a missing line isn't taken from the next room, and none are skipped unnoticed
    flipper_format_set_strict_mode(file, true);

    // The rooms can be read without this. Go back if it fails, because that can read past a name.
    uint32_t selected;
    size_t start = flipper_format_tell(file);
    bool complete = flipper_format_read_uint32(file, "Selected", &selected, 1);
    if(!complete) {
        selected = 0;
        flipper_format_seek(file, start, FlipperFormatOffsetFromStart);
    }

    uint32_t index = 0; // counts the rooms that can't be read too, like Selected does
    bool skipping = false; // the remaining lines of a room that can't be read
    while(rooms->count < MINKA_ROOMS_MAX) {
        MinkaRoom* room = &rooms->items[rooms->count];
        bool ok = false;
        if(flipper_format_read_string(file, "Name", string)) {
            strlcpy(room->name, furi_string_get_cstr(string), sizeof(room->name));
            ok = minka_rooms_read_settings(room, file, string, version);
        } else if(minka_rooms_at_end(file)) {
            break;
        } else if(skipping) {
            continue;
        }

        if(ok) {
            if(index == selected) rooms->selected = rooms->count;
            rooms->count++;
        } else {
            complete = false;
        }
        skipping = !ok;
        index++;
    }
    // Anything left is more rooms than fit
    return complete && !flipper_format_read_string(file, "Name", string) &&
           minka_rooms_at_end(file);
}

void minka_rooms_load(MinkaRooms* rooms) {
    memset(rooms, 0, sizeof(*rooms));

    Storage* storage = furi_record_open(RECORD_STORAGE);
    FlipperFormat* file = flipper_format_file_alloc(storage);
    FuriString* string = furi_string_alloc();
    bool complete = !flipper_format_file_open_existing(file, ROOMS_PATH) ||
                    minka_rooms_read(rooms, file, string);
    furi_string_free(string);
    flipper_format_free(file);

    if(!complete) {
        // The next save would lose what couldn't be read
        FURI_LOG_W(TAG, "Can't read all of the saved rooms, keeping a copy");
        storage_simply_remove(storage, ROOMS_BACKUP_PATH);
        storage_common_copy(storage, ROOMS_PATH, ROOMS_BACKUP_PATH);
    }
    furi_record_close(RECORD_STORAGE);

    if(!rooms->count) {
        FURI_LOG_I(TAG, "No saved rooms, using default");
        minka_rooms_add(rooms);
    }
}

bool minka_rooms_save(const MinkaRooms* rooms) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    FlipperFormat* file = flipper_format_file_alloc(storage);
    uint32_t selected = rooms->selected;

    bool ok = flipper_format_file_open_always(file, ROOMS_PATH) &&
              flipper_format_write_header_cstr(file, ROOMS_FILETYPE, ROOMS_VERSION) &&
              flipper_format_write_uint32(file, "Selected", &selected, 1);
    for(uint8_t i = 0; ok && i < rooms->count; i++) {
        const MinkaRoom* room = &rooms->items[i];
        ok = flipper_format_write_string_cstr(file, "Name", room->name) &&
             flipper_format_write_string_cstr(file, "Remote", minka_remotes[room->remote].name) &&
             flipper_format_write_hex(file, "Address", &room->address, 1);
    }

    flipper_format_free(file);
    furi_record_close(RECORD_STORAGE);
    if(!ok) FURI_LOG_E(TAG, "Failed to save rooms");
    return ok;
}

void minka_rooms_add(MinkaRooms* rooms) {
    furi_check(rooms->count < MINKA_ROOMS_MAX);
    MinkaRoom* room = &rooms->items[rooms->count++];
    snprintf(room->name, sizeof(room->name), "Room %u", rooms->count);
    room->remote = MinkaRemoteRed;
    room->address = MINKA_DEFAULT_ADDRESS;
}

void minka_rooms_remove(MinkaRooms* rooms, uint8_t index) {
    furi_check(rooms->count > 1 && index < rooms->count);
    rooms->count--;
    memmove(
        &rooms->items[index],
        &rooms->items[index + 1],
        (rooms->count - index) * sizeof(rooms->items[0]));
    if(rooms->selected > index || rooms->selected == rooms->count) rooms->selected--;
}
