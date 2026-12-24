// SPDX-License-Identifier: MIT
// The gamepad's layouts in a race. The game has four (0x1E to 0x21); here there are four more, with the throttle and the brake on the triggers as on
// today's gamepads. The game keeps them as one table: a line says which event a button is in which layouts. Its own lines for older pads
// (0x0A to 0x0D) stay; the four for a pad without pressures (0x14 to 0x17) give their numbers and their room to the new ones.
#include "layouts.h"

#include <initializer_list>
#include <iterator>

#include "ps2.h"

namespace {
enum Layout : u8 { TRIGGERS_1 = 0x14, TRIGGERS_2, TRIGGERS_3, GAME_1 = 0x1E, GAME_2, GAME_3, GAME_4, TRIGGERS_4 };
#define OLD_PADS 0x0A, 0x0B, 0x0C, 0x0D
#define GAMES_OWN GAME_1, GAME_2, GAME_3, GAME_4
#define TRIGGERS_123 TRIGGERS_1, TRIGGERS_2, TRIGGERS_3

// the car's events, as the game's handlers know them
enum Event {
    LOOK_BACK = 0x5E, CHANGE_VIEW = 0x5D, ZONE_FREEZE = 0x5F, ZONE_ZOOM = 0x60, STEER = 0x6F, STEER_STICK = 0x70, THROTTLE = 0x72, THROTTLE_STICK = 0x73,
    BRAKE = 0x75, BRAKE_STICK = 0x76, HANDBRAKE = 0x7A, SHIFT_UP = 0x7B, SHIFT_DOWN = 0x7C, HORN = 0x7E, BOOST = 0x7F, CALL_HELICOPTER = 0x80,
    CALL_ROAD_BLOCK = 0x81, HUD = 0x82
};

// what is read, as a place in the pad's 32 bytes: the number of a bit
enum Place : u8 {
    NONE = 0, R3 = 0x12, RIGHT = 0x15, LEFT = 0x17, L2, R2, L1, R1, TRIANGLE, CIRCLE, CROSS, SQUARE, RIGHT_STICK_Y = 0x28, LEFT_STICK_X = 0x30,
    CIRCLE_PRESSURE = 0x68, CROSS_PRESSURE = 0x70, SQUARE_PRESSURE = 0x78, R1_PRESSURE = 0x88, L2_PRESSURE = 0x90,
    R2_HALF = 0x99      // one bit on is half the pressure. The throttle takes four times what it gets: full at half way, not at a quarter
};

// how it is read: the game's functions
enum How : u32 { ON_PRESS = 0x1546B0, WHILE_DOWN = 0x1547E8, AMOUNT = 0x154E48, STICK_PUSHED = 0x154C90 };
enum With : u8 { ALONE, WITHOUT, TOGETHER };        // the second button: none; up; down

struct Line {
    Event event;
    How how;
    Place button;
    With with;
    Place second;
    std::initializer_list<u8> layouts;
};

const Line LINES[] = {
    {LOOK_BACK, WHILE_DOWN, L1, WITHOUT, TRIANGLE, {OLD_PADS}},
    {CHANGE_VIEW, ON_PRESS, TRIANGLE, ALONE, NONE, {OLD_PADS}},
    {ZONE_FREEZE, ON_PRESS, L2, TOGETHER, TRIANGLE, {OLD_PADS}},
    {ZONE_ZOOM, ON_PRESS, R2, TOGETHER, TRIANGLE, {OLD_PADS}},
    {BOOST, ON_PRESS, R1, TOGETHER, TRIANGLE, {OLD_PADS}},
    {CALL_ROAD_BLOCK, ON_PRESS, L2, TOGETHER, TRIANGLE, {OLD_PADS}},
    {CALL_HELICOPTER, ON_PRESS, R2, TOGETHER, TRIANGLE, {OLD_PADS}},

    {THROTTLE, AMOUNT, CROSS_PRESSURE, ALONE, NONE, {GAME_1, GAME_2}},
    {THROTTLE, AMOUNT, SQUARE_PRESSURE, ALONE, NONE, {0, 0, GAME_3, GAME_4}},
    {THROTTLE, AMOUNT, R2_HALF, ALONE, NONE, {TRIGGERS_123}},
    {THROTTLE, AMOUNT, R2_HALF, WITHOUT, CIRCLE, {TRIGGERS_4}},
    {THROTTLE_STICK, AMOUNT, RIGHT_STICK_Y, ALONE, NONE, {TRIGGERS_123, GAMES_OWN}},
    {BRAKE, AMOUNT, SQUARE_PRESSURE, ALONE, NONE, {GAME_1, GAME_2}},
    {BRAKE, AMOUNT, CROSS_PRESSURE, ALONE, NONE, {0, 0, GAME_3, GAME_4}},
    {BRAKE, AMOUNT, L2_PRESSURE, ALONE, NONE, {TRIGGERS_123}},
    {BRAKE, AMOUNT, L2_PRESSURE, WITHOUT, CIRCLE, {TRIGGERS_4}},
    {BRAKE_STICK, AMOUNT, RIGHT_STICK_Y, ALONE, NONE, {TRIGGERS_123, GAMES_OWN}},
    {HANDBRAKE, AMOUNT, R1_PRESSURE, WITHOUT, TRIANGLE, {GAME_1, 0, GAME_3}},
    {HANDBRAKE, AMOUNT, CIRCLE_PRESSURE, ALONE, NONE, {TRIGGERS_3, GAME_2, GAME_4}},
    {HANDBRAKE, AMOUNT, CROSS_PRESSURE, ALONE, NONE, {TRIGGERS_1, TRIGGERS_2, TRIGGERS_4}},
    {STEER, AMOUNT, LEFT_STICK_X, ALONE, NONE, {TRIGGERS_123}},
    {STEER_STICK, AMOUNT, LEFT_STICK_X, ALONE, NONE, {GAMES_OWN, TRIGGERS_4}},

    {SHIFT_UP, WHILE_DOWN, SQUARE, ALONE, NONE, {TRIGGERS_1, TRIGGERS_3}},
    {SHIFT_UP, WHILE_DOWN, R1, ALONE, NONE, {TRIGGERS_2}},
    {SHIFT_UP, WHILE_DOWN, R2, WITHOUT, TRIANGLE, {OLD_PADS, GAMES_OWN}},
    {SHIFT_UP, STICK_PUSHED, RIGHT_STICK_Y, ALONE, NONE, {0, 0, 0, 0, TRIGGERS_4}},
    {SHIFT_DOWN, WHILE_DOWN, TRIANGLE, ALONE, NONE, {TRIGGERS_1}},
    {SHIFT_DOWN, WHILE_DOWN, L1, ALONE, NONE, {TRIGGERS_2}},
    {SHIFT_DOWN, WHILE_DOWN, CROSS, ALONE, NONE, {TRIGGERS_3}},
    {SHIFT_DOWN, WHILE_DOWN, L2, WITHOUT, TRIANGLE, {OLD_PADS, GAMES_OWN}},
    {SHIFT_DOWN, STICK_PUSHED, RIGHT_STICK_Y, ALONE, NONE, {TRIGGERS_4}},

    {LOOK_BACK, WHILE_DOWN, L1, WITHOUT, TRIANGLE, {TRIGGERS_1, TRIGGERS_3, GAMES_OWN}},
    {LOOK_BACK, WHILE_DOWN, SQUARE, ALONE, NONE, {TRIGGERS_2}},
    {LOOK_BACK, WHILE_DOWN, TRIANGLE, ALONE, NONE, {TRIGGERS_4}},
    {CHANGE_VIEW, ON_PRESS, R1, ALONE, NONE, {TRIGGERS_1}},
    {CHANGE_VIEW, ON_PRESS, TRIANGLE, ALONE, NONE, {TRIGGERS_2, TRIGGERS_3, GAMES_OWN}},
    {CHANGE_VIEW, ON_PRESS, CIRCLE, ALONE, NONE, {TRIGGERS_4}},

    // with the triggers taken, the D-pad has the zone cameras and a cop's calls, or Circle does with the triggers
    {ZONE_FREEZE, ON_PRESS, LEFT, ALONE, NONE, {TRIGGERS_123}},
    {ZONE_FREEZE, ON_PRESS, L2, TOGETHER, TRIANGLE, {GAMES_OWN}},
    {ZONE_FREEZE, ON_PRESS, L2, TOGETHER, CIRCLE, {TRIGGERS_4}},
    {ZONE_ZOOM, ON_PRESS, RIGHT, ALONE, NONE, {TRIGGERS_123}},
    {ZONE_ZOOM, ON_PRESS, R2, TOGETHER, TRIANGLE, {GAMES_OWN}},
    {ZONE_ZOOM, ON_PRESS, R2, TOGETHER, CIRCLE, {TRIGGERS_4}},
    {BOOST, ON_PRESS, R3, ALONE, NONE, {TRIGGERS_123, GAMES_OWN, TRIGGERS_4}},
    {CALL_ROAD_BLOCK, ON_PRESS, LEFT, ALONE, NONE, {TRIGGERS_123}},
    {CALL_ROAD_BLOCK, ON_PRESS, L2, TOGETHER, TRIANGLE, {GAMES_OWN}},
    {CALL_ROAD_BLOCK, ON_PRESS, L2, TOGETHER, CIRCLE, {TRIGGERS_4}},
    {CALL_HELICOPTER, ON_PRESS, RIGHT, ALONE, NONE, {TRIGGERS_123}},
    {CALL_HELICOPTER, ON_PRESS, R2, TOGETHER, TRIANGLE, {GAMES_OWN}},
    {CALL_HELICOPTER, ON_PRESS, R2, TOGETHER, CIRCLE, {TRIGGERS_4}},
    {HUD, ON_PRESS, SQUARE, ALONE, NONE, {0, 0, 0, 0, TRIGGERS_4}},
    {HORN, WHILE_DOWN, CIRCLE, ALONE, NONE, {0x0A, 0x0C, TRIGGERS_1, TRIGGERS_2, GAME_1, GAME_3}},
    {HORN, WHILE_DOWN, R1, WITHOUT, TRIANGLE, {0x0B, 0x0D, TRIGGERS_3, GAME_2, GAME_4, TRIGGERS_4}},
};
constexpr u32 FIRST_LINE = 0x2DD49C, LINE_SIZE = 36, ROOM = 53;
static_assert(std::size(LINES) == ROOM);

// The button's picture in the game's font and its name, for the layouts' screen
struct Look { Place place; u8 picture; u32 name; };
const Look LOOKS[] = {{R3, 0x8F, 0x32FB10}, {CROSS, 0x86, 0x32FB20}, {SQUARE, 0x88, 0x32FB28}, {R1, 0x8B, 0x32FB30}, {CIRCLE, 0x89, 0x32FB38}, {R2, 0x8D, 0x32FB40},
                      {L2, 0x8C, 0x32FB48}, {L1, 0x8A, 0x32FB50}, {TRIANGLE, 0x87, 0x2AC6B8}, {LEFT, 0x84, 0x32FBB0}, {RIGHT, 0x85, 0x32FBB8},
                      {CIRCLE_PRESSURE, 0x89, 0x32FB38}, {CROSS_PRESSURE, 0x86, 0x32FB20}, {SQUARE_PRESSURE, 0x88, 0x32FB28}, {R1_PRESSURE, 0x8B, 0x32FB30},
                      {L2_PRESSURE, 0x8C, 0x32FB48}, {R2_HALF, 0x8D, 0x32FB40}, {LEFT_STICK_X, 0x94, 0x32FB60}, {RIGHT_STICK_Y, 0x96, 0x32FB58}};
Look look_of(Place place)
{
    for (const Look &l : LOOKS)
        if (l.place == place) return l;
    return {};
}

u32 name_of(const Line &l)
{
    if (l.with == TOGETHER && l.second == TRIANGLE) return l.button == L2 ? 0x2AC6C8 : l.button == R2 ? 0x2AC6D8 : 0x2AC6E8;
    if (l.with == TOGETHER && l.button == L2) return 0x2AC6F8;         // "CIRCLE + L2"; the game has no such name for R2
    return look_of(l.button).name;
}

// What an amount is made of (the low byte: 0 as it is, 1 a stick's upper half, 2 its lower half) and its kind; which way a stick is pushed
u32 value_of(const Line &l)
{
    switch (l.event) {
    case THROTTLE: return 0x300;
    case THROTTLE_STICK: return 0x301;
    case BRAKE: return 0x200;
    case BRAKE_STICK: return 0x202;
    case STEER:
    case STEER_STICK: return 0x100;
    default: return l.how != STICK_PUSHED ? 0 : l.event == SHIFT_UP ? 2 : 1;
    }
}

void put_layouts(u32 at, std::initializer_list<u8> layouts)
{
    for (u32 i = 0; i < 8; i++) SB(at + i, i < layouts.size() ? layouts.begin()[i] : 0);
}
}   // namespace

void layouts_install()
{
    u32 at = FIRST_LINE;
    for (const Line &l : LINES) {
        const Look look = look_of(l.button);
        const bool stick_down = l.button == RIGHT_STICK_Y && (l.event == BRAKE_STICK || l.event == SHIFT_UP);
        put_layouts(at, l.layouts);
        SW(at + 8, l.event);
        SW(at + 12, l.how);
        SB(at + 16, l.event != CHANGE_VIEW && l.how != STICK_PUSHED);       // turned over: a bit of a button is 0 when it is down. The view changes as it goes up
        SB(at + 17, l.with == TOGETHER);
        SB(at + 18, l.button);
        SB(at + 19, l.second);
        SW(at + 20, value_of(l));
        SW(at + 24, look.picture + stick_down);
        SW(at + 28, l.with == TOGETHER ? look_of(l.second).picture : 0);
        SW(at + 32, name_of(l));
        at += LINE_SIZE;
    }

    // the D-pad steers in the layouts that leave it free
    constexpr u32 DPAD_STEERS = 0x2DE240;
    put_layouts(DPAD_STEERS, {GAMES_OWN, TRIGGERS_4});
    // the pause menu's and the replays' buttons, which the game has for each layout by name
    for (const u32 line : {0x2DC9A4, 0x2DC9C8, 0x2DC9EC, 0x2DCEB4, 0x2DCED8, 0x2DCEFC, 0x2DCF20}) put_layouts(line, {TRIGGERS_123, GAMES_OWN, TRIGGERS_4});

    // the layouts to choose from, by the kind of pad: with sticks alone, and a DualShock 2
    constexpr u32 STICKS = 0x2DE570, DUALSHOCK = 0x2DE584, DUALSHOCK_2 = 0x2DE598;
    put_layouts(STICKS, {}), put_layouts(DUALSHOCK, {}), put_layouts(DUALSHOCK_2, {GAMES_OWN, TRIGGERS_4, TRIGGERS_1, TRIGGERS_2, TRIGGERS_3});
}
