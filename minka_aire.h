/** App state shared between the scenes. */
#pragma once

#include "minka_radio.h"
#include "minka_rooms.h"

#include <dialogs/dialogs.h>
#include <gui/gui.h>
#include <gui/modules/popup.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_input.h>
#include <gui/modules/variable_item_list.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>
#include <gui/view_stack.h>
#include <notification/notification_messages.h>

typedef enum {
    MinkaSceneControl,
    MinkaSceneRooms,
    MinkaSceneRoomEdit,
    MinkaSceneRoomName,
    MinkaSceneRoomLearn,
    MinkaSceneCount,
} MinkaScene;

typedef enum {
    MinkaViewControl,
    MinkaViewSubmenu,
    MinkaViewList,
    MinkaViewTextInput,
    MinkaViewPopup,
    MinkaViewCount,
} MinkaView;

typedef struct {
    MinkaRadio* radio;
    MinkaRooms rooms;
    bool rooms_changed;

    Gui* gui;
    DialogsApp* dialogs;
    NotificationApp* notifications;
    SceneManager* scene_manager;
    ViewDispatcher* view_dispatcher;

    // Control scene: a list, with an invisible view on top that intercepts the OK button
    ViewStack* control_stack;
    VariableItemList* control_list;
    View* control_overlay;
    bool ok_held;
    uint8_t light_index;
    uint8_t fan_index;

    // Room scenes
    Submenu* submenu;
    VariableItemList* list;
    TextInput* text_input;
    Popup* popup;
    uint8_t edit_index;
    char edit_name[MINKA_ROOM_NAME_SIZE];
} MinkaApp;

/** Write rooms to the SD card if they have changed. */
void minka_app_save_rooms(MinkaApp* app);

/** Input callback for control_overlay. */
bool minka_control_overlay_input(InputEvent* event, void* context);

void minka_scene_control_on_enter(void* context);
bool minka_scene_control_on_event(void* context, SceneManagerEvent event);
void minka_scene_control_on_exit(void* context);

void minka_scene_rooms_on_enter(void* context);
bool minka_scene_rooms_on_event(void* context, SceneManagerEvent event);
void minka_scene_rooms_on_exit(void* context);

void minka_scene_room_edit_on_enter(void* context);
bool minka_scene_room_edit_on_event(void* context, SceneManagerEvent event);
void minka_scene_room_edit_on_exit(void* context);

void minka_scene_room_name_on_enter(void* context);
bool minka_scene_room_name_on_event(void* context, SceneManagerEvent event);
void minka_scene_room_name_on_exit(void* context);

void minka_scene_room_learn_on_enter(void* context);
bool minka_scene_room_learn_on_event(void* context, SceneManagerEvent event);
void minka_scene_room_learn_on_exit(void* context);
