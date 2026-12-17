#include "minka_aire.h"

// ---- Rooms: pick one to edit, or add one ----

static void rooms_selected(void* context, uint32_t index) {
    MinkaApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

void minka_scene_rooms_on_enter(void* context) {
    MinkaApp* app = context;
    MinkaRooms* rooms = &app->rooms;
    submenu_set_header(app->submenu, "Rooms");
    for(uint8_t i = 0; i < rooms->count; i++) {
        submenu_add_item(app->submenu, rooms->items[i].name, i, rooms_selected, app);
    }
    if(rooms->count < MINKA_ROOMS_MAX) {
        submenu_add_item(app->submenu, "+ Add room", rooms->count, rooms_selected, app);
    }
    submenu_set_selected_item(
        app->submenu, scene_manager_get_scene_state(app->scene_manager, MinkaSceneRooms));
    view_dispatcher_switch_to_view(app->view_dispatcher, MinkaViewSubmenu);
}

bool minka_scene_rooms_on_event(void* context, SceneManagerEvent event) {
    MinkaApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event == app->rooms.count) {
        minka_rooms_add(&app->rooms);
        app->rooms_changed = true;
    }
    app->edit_index = event.event;
    scene_manager_set_scene_state(app->scene_manager, MinkaSceneRooms, event.event);
    scene_manager_set_scene_state(app->scene_manager, MinkaSceneRoomEdit, 0);
    scene_manager_next_scene(app->scene_manager, MinkaSceneRoomEdit);
    return true;
}

void minka_scene_rooms_on_exit(void* context) {
    MinkaApp* app = context;
    submenu_reset(app->submenu);
}

// ---- Edit one room ----

typedef enum {
    EditRowName,
    EditRowAddress,
    EditRowLearn,
    EditRowDelete,
} EditRow;

static MinkaRoom* edited_room(MinkaApp* app) {
    return &app->rooms.items[app->edit_index];
}

static void edit_address_changed(VariableItem* item) {
    MinkaApp* app = variable_item_get_context(item);
    uint8_t address = variable_item_get_current_value_index(item);
    if(address != edited_room(app)->address) {
        edited_room(app)->address = address;
        app->rooms_changed = true;
    }
    char text[4];
    snprintf(text, sizeof(text), "%02X", address);
    variable_item_set_current_value_text(item, text);
}

static void edit_entered(void* context, uint32_t index) {
    MinkaApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

void minka_scene_room_edit_on_enter(void* context) {
    MinkaApp* app = context;
    MinkaRoom* room = edited_room(app);

    // Order must match EditRow
    VariableItem* item = variable_item_list_add(app->list, "Name", 1, NULL, NULL);
    variable_item_set_current_value_text(item, room->name);
    item = variable_item_list_add(
        app->list, "Address", MINKA_ADDRESS_COUNT, edit_address_changed, app);
    variable_item_set_current_value_index(item, room->address);
    edit_address_changed(item); // sets the text
    variable_item_list_add(app->list, "Learn from remote", 1, NULL, NULL);
    if(app->rooms.count > 1) {
        variable_item_list_add(app->list, "Delete room", 1, NULL, NULL);
    }

    variable_item_list_set_enter_callback(app->list, edit_entered, app);
    variable_item_list_set_selected_item(
        app->list, scene_manager_get_scene_state(app->scene_manager, MinkaSceneRoomEdit));
    view_dispatcher_switch_to_view(app->view_dispatcher, MinkaViewList);
}

static bool edit_confirm_delete(MinkaApp* app) {
    DialogMessage* message = dialog_message_alloc();
    dialog_message_set_header(message, "Delete room?", 64, 4, AlignCenter, AlignTop);
    dialog_message_set_text(message, edited_room(app)->name, 64, 32, AlignCenter, AlignCenter);
    dialog_message_set_buttons(message, "Cancel", NULL, "Delete");
    bool confirmed = dialog_message_show(app->dialogs, message) == DialogMessageButtonRight;
    dialog_message_free(message);
    return confirmed;
}

bool minka_scene_room_edit_on_event(void* context, SceneManagerEvent event) {
    MinkaApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    scene_manager_set_scene_state(app->scene_manager, MinkaSceneRoomEdit, event.event);
    switch(event.event) {
    case EditRowName:
        scene_manager_next_scene(app->scene_manager, MinkaSceneRoomName);
        return true;
    case EditRowLearn:
        scene_manager_next_scene(app->scene_manager, MinkaSceneRoomLearn);
        return true;
    case EditRowDelete:
        if(edit_confirm_delete(app)) {
            minka_rooms_remove(&app->rooms, app->edit_index);
            app->rooms_changed = true;
            scene_manager_set_scene_state(app->scene_manager, MinkaSceneRooms, 0);
            scene_manager_previous_scene(app->scene_manager);
        }
        return true;
    default:
        return false;
    }
}

void minka_scene_room_edit_on_exit(void* context) {
    MinkaApp* app = context;
    variable_item_list_reset(app->list);
}

// ---- Room name ----

static void name_entered(void* context) {
    MinkaApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, 0);
}

void minka_scene_room_name_on_enter(void* context) {
    MinkaApp* app = context;
    strlcpy(app->edit_name, edited_room(app)->name, sizeof(app->edit_name));
    text_input_set_header_text(app->text_input, "Room name");
    text_input_set_result_callback(
        app->text_input, name_entered, app, app->edit_name, sizeof(app->edit_name), true);
    view_dispatcher_switch_to_view(app->view_dispatcher, MinkaViewTextInput);
}

bool minka_scene_room_name_on_event(void* context, SceneManagerEvent event) {
    MinkaApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    strlcpy(edited_room(app)->name, app->edit_name, sizeof(app->edit_name));
    app->rooms_changed = true;
    scene_manager_previous_scene(app->scene_manager);
    return true;
}

void minka_scene_room_name_on_exit(void* context) {
    MinkaApp* app = context;
    text_input_reset(app->text_input);
}

// ---- Learn the address from a remote ----

void minka_scene_room_learn_on_enter(void* context) {
    MinkaApp* app = context;
    popup_set_header(app->popup, "Learn address", 64, 4, AlignCenter, AlignTop);
    popup_set_text(
        app->popup, "Hold any button on\nthe original remote", 64, 34, AlignCenter, AlignCenter);
    view_dispatcher_switch_to_view(app->view_dispatcher, MinkaViewPopup);
    minka_radio_listen_start(app->radio);
    notification_message(app->notifications, &sequence_blink_start_cyan);
}

bool minka_scene_room_learn_on_event(void* context, SceneManagerEvent event) {
    MinkaApp* app = context;
    if(event.type != SceneManagerEventTypeTick) return false;
    uint8_t address;
    if(minka_radio_listen_result(app->radio, &address)) {
        edited_room(app)->address = address;
        app->rooms_changed = true;
        scene_manager_previous_scene(app->scene_manager);
        notification_message(app->notifications, &sequence_success);
    }
    return true;
}

void minka_scene_room_learn_on_exit(void* context) {
    MinkaApp* app = context;
    minka_radio_listen_stop(app->radio);
    notification_message(app->notifications, &sequence_blink_stop);
    popup_reset(app->popup);
}
