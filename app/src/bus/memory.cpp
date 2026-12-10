#include "memory.h"
#include "cartridge.h"
#include "apu.h"
// From my understanding, there macros should help the branch predictor.
// But from my profiling it doesn't seem to be make any difference. From what i read this is dependant on the platform you run the code on.
#define LIKELY(x) (__builtin_expect(!!(x), 1))
#define UNLIKELY(x) (__builtin_expect(!!(x), 0))

// This file has the implementation for ALL the memory related functions.

byte cpu_read(uint16_t addr)
{
    if (LIKELY(addr >= 0x8000))
    {
        return PRGrom[addr & 0x7FFF];
    }
    else if (LIKELY(addr <= 0x1FFF))
    {
        return CPUram[addr & 0x07FF];
    }
    else if (UNLIKELY(addr >= 0x6000 && addr <= 0x7FFF))
    {
        // Cartridge PRG-RAM (battery-backed on some MMC1 boards).
        return PRGram[addr & 0x1FFF];
    }
    else if (UNLIKELY(addr >= 0x2000 && addr <= 0x3FFF))
    {
        byte data = ppu_read_from_cpu(addr & 0x0007);
        return data;
    }
    else if (UNLIKELY(addr == 0x4015))
    {
        // APU status. $4000-$4014 are write-only, so they fall through to the
        // final "return 0" below.
        return apu_status_read();
    }
    else if (UNLIKELY(addr == 0x4016 || addr == 0x4017))
    {
        // This is, in reality, a shift register. Every time the cpu reads this, it only gets one byte
        // The cpu might read 8 times in a row, and you get the buttons in this order:
        // A, B, Select, Start, Up, Down, Left, Right
        // Fun Fact: they made it that way so the controller could only have 5 pins - VCC, GND, Latch, Clock and Data
        byte data = (controller_state[addr & 1] & 0x80) > 0 ? 1 : 0;
        controller_state[addr & 1] <<= 1;
        return data;
    }
    else
        return 0;
}

void cpu_write(uint16_t addr, byte data)
{
    if (addr >= 0x8000 && addr <= 0xFFFF)
    {
        if (cart_mapper == MAPPER_MMC1)
        {
            mmc1_write(addr, data);
        }
        else if (cart_mapper == MAPPER_MMC3)
        {
            mmc3_write(addr, data);
        }
        // Mapper 0: $8000+ is ROM, writes are ignored.
    }
    else if (addr >= 0x6000 && addr <= 0x7FFF)
    {
        PRGram[addr & 0x1FFF] = data;
    }
    else if (addr >= 0x0000 && addr <= 0x1FFF)
    {
        CPUram[addr & 0x07FF] = data;
    }
    else if (addr >= 0x2000 && addr <= 0x3FFF)
    {
        ppu_write_from_cpu(addr & 0x0007, data);
    }
    else if (addr >= 0x4000 && addr <= 0x4007)
    {
        pulse_write(pulse[(addr & 0b0100) >> 2], (addr & 0b11), data);
    }
    else if (addr >= 0x4008 && addr <= 0x4013)
    {
        // Triangle, noise and DMC: not implemented yet.
    }
    else if (addr == 0x4015)
    {
        apu_status_write(data);
    }
    else if (addr == 0x4017)
    {
        apu_frame_counter_write(data);
    }
    else if (addr == 0x4014) // OAMDMA
    {
        // Writing in this register triggers a DMA between ram and the PPU object attribute memory
        // A DMA here is really just a Blocking Burst Transfer, as
        // This is no longer cycle accurate but we make that tradeoff for better performance
        // Worst case, we drift one cycle away.

        uint16_t dma_start_addr = (uint16_t)data << 8;
        memcpy(pOAM, &CPUram[dma_start_addr], 256);
        extern uint32_t remaining_cycles;
        remaining_cycles += 513;
    }
    else if (addr == 0x4016) // $4017 writes are the APU frame counter, not a strobe
    {
        static byte prev_write = 0;
        if ((prev_write & 1) == 1 && (data & 1) == 0)
        {
            controller_state[0] = controller[0];
            controller_state[1] = 0x00;
        }
        prev_write = data;
    }
}

void memory_init()
{
    // extern byte PRGrom[0x8000];
    // extern byte CHRrom[0x4000];
    // extern byte CPUram[0x0800];
    memset(PRGrom, 0, 0x8000);
    memset(CHRrom, 0, 0x4000);
    memset(CPUram, 0, 0x0800);
    memset(PRGram, 0, 0x2000);
    
}