// ScdCommandNames.h - generated from script_command_funcs_table
// (CmdFunctions.cpp): each room-script command's name, for the Dreamcast
// crash screen ("WHILE: ROOM SCRIPT - MIRROR SET"). Port addition.
#pragma once
static const char* const s_scdCommandNames[] = {
    "BLOCK END",   // 0x00
    "IF",   // 0x01
    "ELSE",   // 0x02
    "END IF",   // 0x03
    "BIT TEST",   // 0x04
    "BIT OP",   // 0x05
    "STATE BYTE TEST",   // 0x06
    "STATE WORD TEST",   // 0x07
    "STATE BYTE SET",   // 0x08
    "CUT LOCK SET",   // 0x09
    "CURRENT CUT SET",   // 0x0A
    "MESSAGE SET",   // 0x0B
    "DOOR SET",   // 0x0C
    "ROOM ACTION SET",   // 0x0D
    "SKIP 2BYTES OPCODE",   // 0x0E
    "MIRROR SET",   // 0x0F
    "USED ITEM TEST",   // 0x10
    "PICKED ITEM TEST",   // 0x11
    "ROOM ACTION RESET",   // 0x12
    "ROOM ACTION ARM",   // 0x13
    "SCD EVENT CREATE",   // 0x14
    "BGM PLAY",   // 0x15
    "BGM STOP",   // 0x16
    "SFX 3D PLAY",   // 0x17
    "ITEM MODEL SET",   // 0x18
    "MODEL FLAG SET",   // 0x19
    "ITEM SEARCH",   // 0x1A
    "ENEMY SET",   // 0x1B
    "ROOM LIGHT FADE SET",   // 0x1C
    "EQUIPPED ITEM TEST",   // 0x1D
    "VOICE PLAY",   // 0x1E
    "OMODEL SET",   // 0x1F
    "PLAYER POS SET",   // 0x20
    "ENEMY POS SET",   // 0x21
    "ITEM COUNT TEST",   // 0x22
    "CUT LOCK WRITE",   // 0x23
    "ROOM ACTION",   // 0x24
    "ROOM SPRITE SET",   // 0x25
    "DEAD SLOT HANG 26",   // 0x26
    "SND FADE SET",   // 0x27
    "ENEMY PROP SET",   // 0x28
    "FMV SET",   // 0x29
    "EFFECT SPAWN",   // 0x2A
    "ATTACK ANIM SET",   // 0x2B
    "ITEM REMOVE",   // 0x2C
    "GOT ITEM",   // 0x2D
    "DEAD SLOT HANG 2E",   // 0x2E
    "SND PAN VOL SET",   // 0x2F
    "BOUNDARY SET",   // 0x30
    "STATE WORD SET",   // 0x31
    "SKIP 4BYTES",   // 0x32
    "PLAYER PROP SET",   // 0x33
    "MODEL TINT SET",   // 0x34
    "OBJ FLAG SET",   // 0x35
    "OBJ FIELD TEST",   // 0x36
    "ROOM BGM STATE SET",   // 0x37
    "DPAD TEST",   // 0x38
    "ENEMY FLAGS GET",   // 0x39
    "CUT ZONE SET",   // 0x3A
    "OBJ ROTATION SET",   // 0x3B
    "PLAYER DIST TEST",   // 0x3C
    "BULLET EFFECT SPAWN",   // 0x3D
    "BULLET EFFECT CLEAR",   // 0x3E
    "PLAYER DIR TEST",   // 0x3F
    "LIGHT PARAM SET",   // 0x40
    "ENTITY POSY SET",   // 0x41
    "EFFECT CLEAR TYPED",   // 0x42
    "BGM VOLUME RAMP",   // 0x43
    "SCD EVENT KILL",   // 0x44
    "PLAYER POSY ADD",   // 0x45
    "ROOM LIGHTS SET",   // 0x46
    "OBJ TRANSFORM SET",   // 0x47
    "EFFECT POOL CLEAR",   // 0x48
    "ROOM SPRITE HIDE",   // 0x49
    "BGM RESTORE",   // 0x4A
    "BGM STOP ALL",   // 0x4B
    "ITEM RECORD TRANSFER",   // 0x4C
    "PLAYER JOINT TINT",   // 0x4D
    "EFFECT FLAGS MODIFY",   // 0x4E
    "COSTUME VARIANT SET",   // 0x4F
    "COSTUME VARIANT TEST",   // 0x50
};
#define SCD_COMMAND_NAME_COUNT ((int)(sizeof(s_scdCommandNames) / sizeof(s_scdCommandNames[0])))
