#include "minka_aire.h"

typedef enum {
    RowRoom,
    RowLight,
    RowFan,
} Row;

typedef enum {
    ControlEventManageRooms,
    ControlEventPress,
    ControlEventRelease,
} ControlEvent;

typedef struct {
    const char* name;
    MinkaCommand command;
} Option;

static const Option lights[] = {
    {"Upper", MinkaCommandUpperLight},
    {"Lower", MinkaCommandLowerLight},
};

static const Option fans[] = {
    {"Off", MinkaCommandFanOff},
    {"Low", MinkaCommandFanLow},
    {"Med.", MinkaCommandFanMedium},
    {"High", MinkaCommandFanHigh},
};

// VariableItemList only reports completed clicks, but holding OK has to transmit for as
// long as it is held. This view sits on top of the list, and turns OK on the light and fan
// rows into press and release events. Everything else falls through to the list.
bool minka_control_overlay_input(InputEvent* event, void* context) {
    MinkaApp* app = context;
    if(event->key != InputKeyOk) return false;

    // The row can change while OK is held, so the press decides who gets the rest of it
    if(event->type == InputTypePress) {
        app->ok_held = variable_item_list_get_selected_item_index(app->control_list) != RowRoom;
    }
    if(!app->ok_held) return false;

    if(event->type == InputTypePress) {
        view_dispatcher_send_custom_event(app->view_dispatcher, ControlEventPress);
    } else if(event->type == InputTypeRelease) {
        app->ok_held = false;
        view_dispatcher_send_custom_event(app->view_dispatcher, ControlEventRelease);
    }
    return true;
}

static void control_list_enter(void* context, uint32_t index) {
    MinkaApp* app = context;
    if(index == RowRoom) {
        view_dispatcher_send_custom_event(app->view_dispatcher, ControlEventManageRooms);
    }
}

static void control_room_changed(VariableItem* item) {
    MinkaApp* app = variable_item_get_context(item);
    uint8_t index = variable_item_get_current_value_index(item);
    if(index != app->rooms.selected) {
        app->rooms.selected = index;
        app->rooms_changed = true;
    }
    variable_item_set_current_value_text(item, app->rooms.items[index].name);
}

static void control_light_changed(VariableItem* item) {
    MinkaApp* app = variable_item_get_context(item);
    app->light_index = variable_item_get_current_value_index(item);
    variable_item_set_current_value_text(item, lights[app->light_index].name);
}

static void control_fan_changed(VariableItem* item) {
    MinkaApp* app = variable_item_get_context(item);
    app->fan_index = variable_item_get_current_value_index(item);
    variable_item_set_current_value_text(item, fans[app->fan_index].name);
}

static void control_add_row(
    MinkaApp* app,
    const char* label,
    uint8_t count,
    uint8_t selected,
    VariableItemChangeCallback changed) {
    VariableItem* item = variable_item_list_add(app->control_list, label, count, changed, app);
    variable_item_set_current_value_index(item, selected);
    changed(item); // sets the text
}

void minka_scene_control_on_enter(void* context) {
    MinkaApp* app = context;
    minka_app_save_rooms(app); // may be coming back from editing them

    // Order must match Row
    control_add_row(app, "Room", app->rooms.count, app->rooms.selected, control_room_changed);
    control_add_row(app, "Light", COUNT_OF(lights), app->light_index, control_light_changed);
    control_add_row(app, "Fan", COUNT_OF(fans), app->fan_index, control_fan_changed);
    variable_item_list_set_enter_callback(app->control_list, control_list_enter, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, MinkaViewControl);
}

static void control_press(MinkaApp* app) {
    MinkaCommand command;
    switch(variable_item_list_get_selected_item_index(app->control_list)) {
    case RowLight:
        command = lights[app->light_index].command;
        break;
    case RowFan:
        command = fans[app->fan_index].command;
        break;
    default:
        return;
    }

    if(minka_radio_press(app->radio, app->rooms.items[app->rooms.selected].address, command)) {
        notification_message(app->notifications, &sequence_blink_start_magenta);
        return;
    }

    DialogMessage* message = dialog_message_alloc();
    dialog_message_set_header(message, "Can't transmit", 64, 4, AlignCenter, AlignTop);
    dialog_message_set_text(
        message,
        "This firmware doesn't allow\n303.875 MHz in your region",
        64,
        32,
        AlignCenter,
        AlignCenter);
    dialog_message_set_buttons(message, NULL, "OK", NULL);
    dialog_message_show(app->dialogs, message);
    dialog_message_free(message);
}

static void control_release(MinkaApp* app) {
    minka_radio_release(app->radio);
    notification_message(app->notifications, &sequence_blink_stop);
}

bool minka_scene_control_on_event(void* context, SceneManagerEvent event) {
    MinkaApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    switch(event.event) {
    case ControlEventManageRooms:
        scene_manager_next_scene(app->scene_manager, MinkaSceneRooms);
        return true;
    case ControlEventPress:
        control_press(app);
        return true;
    case ControlEventRelease:
        control_release(app);
        return true;
    default:
        return false;
    }
}

void minka_scene_control_on_exit(void* context) {
    MinkaApp* app = context;
    app->ok_held = false;
    control_release(app);
    variable_item_list_reset(app->control_list);
}
