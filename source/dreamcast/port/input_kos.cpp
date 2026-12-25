// Dreamcast controller -> the PC game's existing joystick-word contract.
// This deliberately leaves JoyToPSX, key bindings and event code untouched.
#include "../../src/Globals.h"
#include "../../src/marni/MarniInput.h"
#include "../../src/marni/MarniXInput.h"
#include "../../src/platform/platform.h"
#include <kos.h>
#include <dc/maple/keyboard.h>
#include <string.h>

static maple_device_t *s_controller = NULL;
static bool s_previousKeyDown[256] = {};

static int maple_key_for_virtual_key(int vk) {
    if(vk >= 'A' && vk <= 'Z') return KBD_KEY_A + vk - 'A';
    if(vk >= '1' && vk <= '9') return KBD_KEY_1 + vk - '1';
    if(vk == '0') return KBD_KEY_0;
    if(vk >= VK_F1 && vk <= VK_F1 + 11) return KBD_KEY_F1 + vk - VK_F1;
    switch(vk) {
        case VK_UP: return KBD_KEY_UP;
        case VK_DOWN: return KBD_KEY_DOWN;
        case VK_LEFT: return KBD_KEY_LEFT;
        case VK_RIGHT: return KBD_KEY_RIGHT;
        case VK_RETURN: return KBD_KEY_ENTER;
        case VK_ESCAPE: return KBD_KEY_ESCAPE;
        case VK_SPACE: return KBD_KEY_SPACE;
        default: return -1;
    }
}

int plat_key_state(int vk) {
    if(vk < 0 || vk >= 256) return 0;
    const int key = maple_key_for_virtual_key(vk);
    maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_KEYBOARD);
    kbd_state_t *state = device ? kbd_get_state(device) : NULL;
    const bool down = key >= 0 && state && state->key_states[key].is_down;
    const bool edge = down && !s_previousKeyDown[vk];
    s_previousKeyDown[vk] = down;
    return (down ? 0x8000 : 0) | (edge ? 1 : 0);
}

void plat_key_flush(void) {
    for(int vk = 0; vk < 256; ++vk) (void)plat_key_state(vk);
}

static const cont_state_t *read_controller(void) {
    // Maple may re-enumerate after a pad is unplugged, so do not cache its
    // device pointer across game updates.
    s_controller = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    return s_controller ? (const cont_state_t *)maple_dev_status(s_controller)
                        : NULL;
}

static DWORD controller_mask(const cont_state_t *pad) {
    if(!pad) return 0;
    // A Master of Knifing stage reads the pad itself (g_knifePadButtons
    // below): the game behind it gets only Start, for the pause screen,
    // and the whole pad while that is up.
    extern int g_gamePaused;
    if(Knife_TakesPad() && g_gamePaused == 0) return (pad->buttons & CONT_START) ? PAD_HW_PAUSE : 0;
    // So does a REBIRTH MODE puzzle (RebirthPuzzle.cpp).
    if(Rebirth_PuzzleTakesPad() && g_gamePaused == 0) return (pad->buttons & CONT_START) ? PAD_HW_PAUSE : 0;
    const uint32_t buttons = pad->buttons;
    DWORD mask = 0;

    if((buttons & CONT_DPAD_UP) || pad->joyy < -39) mask |= 1;
    if((buttons & CONT_DPAD_DOWN) || pad->joyy > 39) mask |= 2;
    if((buttons & CONT_DPAD_LEFT) || pad->joyx < -39) mask |= 4;
    if((buttons & CONT_DPAD_RIGHT) || pad->joyx > 39) mask |= 8;
    if(mask & 1) mask &= ~2u;
    if(mask & 4) mask &= ~8u;

    // The control types of the Game Config screen (GameConfig.cpp lists them
    // as the player sees them). In the game's terms A is action - which is
    // also fire while aiming - B is run and cancel, RT is aim, and the reload
    // button is the port's own (PAD_HW_RELOAD):
    //
    //   type   A        B            X            L       R
    //   A      action   run/cancel   reload       -       aim
    //   B      action   reload       run/cancel   -       aim
    //   C      action   run/cancel   reload       aim     fire
    //   D      action   reload       run/cancel   aim     fire
    //
    // "Fire" is the action button made to count only while aim is held, so
    // that R does not also search and open doors. L under types A and B
    // opens the map: the trigger is always reported as PAD_HW_LTRIG and
    // game_loop acts on it.
    //
    // The types apply while the player is being played. The title screens
    // (g_bGameActive at 0) and the in-game menus always read type A, so that
    // B backs out of every menu whatever the type.
    static_assert(PAD_HW_RTRIG == MARNI_XI_BTN_RTRIGGER, "PAD_HW_RTRIG must be the right trigger's bit");
    // Start in a game is pause (PauseMenu.cpp); its screen reads type A.
    const bool inGame = g_bGameActive != 0 && (g_main_state_flags & MSF_MENU_ACTIVE) == 0;
    const bool playing = inGame && g_gamePaused == 0;
    const int type = playing ? (g_optControlType & 3) : 0;
    const bool swapped = (type == 1 || type == 3);
    const bool left = pad->ltrig > 30;
    const bool right = pad->rtrig > 30;

    if(buttons & CONT_A) mask |= MARNI_XI_BTN_A;
    if(buttons & CONT_B) mask |= swapped ? PAD_HW_RELOAD : MARNI_XI_BTN_B;
    if(buttons & CONT_X) mask |= swapped ? MARNI_XI_BTN_B : PAD_HW_RELOAD;
    if(buttons & CONT_Y) mask |= MARNI_XI_BTN_Y;
    if(buttons & CONT_START) mask |= inGame ? PAD_HW_PAUSE : MARNI_XI_BTN_START;

    if(left) mask |= PAD_HW_LTRIG;
    if(type >= 2) {
        if(left) mask |= MARNI_XI_BTN_RTRIGGER;
        if(left && right) mask |= MARNI_XI_BTN_A;
    } else {
        if(right) mask |= MARNI_XI_BTN_RTRIGGER;
    }
    return mask;
}

void CMarniDirectInput::UpdateKeyboardInputState(MasterInputState *state) {
    state->keyboardCurr = 0;
    for(int i = 0; i < 32; ++i) {
        if(plat_key_state(state->keyMap[i]) & 0x8000)
            state->keyboardCurr |= (1u << i);
    }
}

void CMarniDirectInput::UpdateAllInputStates(MasterInputState *state) {
    UpdateKeyboardInputState(state);
    const DWORD old_keyboard = state->keyboardPrev;
    state->keyboardRepeat = old_keyboard;
    state->keyboardPrev = state->keyboardCurr;
    state->keyboardNewPress = ~old_keyboard & state->keyboardCurr;
    state->frameFlag = 1;

    const cont_state_t *pad = read_controller();
    JoystickEntry *joy = &state->joysticks[0];
    // Master of Knifing reads the stick itself, and the raw buttons
    // (KnifeMode.cpp: a flick is a cut).
    extern int g_knifeStickX, g_knifeStickY;
    extern unsigned int g_knifePadButtons;
    g_knifeStickX = pad ? pad->joyx : 0;
    g_knifeStickY = pad ? pad->joyy : 0;
    g_knifePadButtons = pad ? pad->buttons : 0;
    if(pad) {
        joy->enabled = 1;
        joy->prevPress = joy->currPress;
        joy->currPress = controller_mask(pad);
        joy->newPress = ~joy->prevPress & joy->currPress;
        state->joystickCount = 1;
    } else {
        joy->enabled = 0;
        joy->prevPress = joy->currPress = joy->newPress = 0;
        state->joystickCount = 0;
    }
}

void CMarniDirectInput::InitJoysticks(MasterInputState *state) {
    memset(state->joysticks, 0, sizeof(state->joysticks));
    state->keyboardPrev = state->keyboardNewPress = state->keyboardRepeat = 0;
    state->frameFlag = 0;
    state->joystickCount = read_controller() ? 1u : 0u;
}

bool MarniPadIsConnected(void) { return read_controller() != NULL; }

namespace MarniXInput {
bool IsConnected() { return read_controller() != NULL; }
}
