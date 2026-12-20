#pragma once

#include "stdint.hpp"

class video;

class hwsprites
{
public:
    hwsprites();
    ~hwsprites();
    void init(const uint8_t*);
    void reset();
    void set_x_clip(bool);
    void swap();
    uint8_t read(const uint16_t adr);
    void write(const uint16_t adr, const uint16_t data);
    void render(const uint8_t);
    // Draws one sprite entry (7 words, as OSprites builds them) alone at every priority, leaving sprite RAM as it was
    void render_single(const uint16_t entry[7]);

    // Word 4, bit 11 (unused by the arcade's sprite hardware and never set by the game): the zoom steps (h and v)
    // are 8 times what's stored, so a sprite can shrink past the hardware's quarter (the 2 player mode's other
    // player's Ferrari, which has only its largest size, shrinking towards the horizon)
    static const uint16_t EXTENDED_ZOOM = 0x0800;

    // What a game in progress holds here (sprite RAM and clipping), for the 2 player mode
    struct State
    {
        uint16_t x1, x2;
        uint16_t ram[128 * 8];
        uint16_t ramBuff[128 * 8];
    };
    void save(State& s) const;
    void load(const State& s);

private:
    friend struct GpuAccess; // the GPU renderer reads the sprites as drawn (gpu/gpu.cpp)
    uint32_t version;        // a count of init()s, for the GPU renderer's copy of the ROM

    // Clip values.
    uint16_t x1, x2;

    // 128 sprites, 16 bytes each (0x400)
    static const uint16_t SPRITE_RAM_SIZE = 128 * 8;
    static const uint32_t SPRITES_LENGTH = 0x100000 >> 2;
    static const uint16_t COLOR_BASE = 0x800;

    uint32_t sprites[SPRITES_LENGTH]; // Converted sprites
    
    // Two halves of RAM
    uint16_t ram[SPRITE_RAM_SIZE];
    uint16_t ramBuff[SPRITE_RAM_SIZE];
};

