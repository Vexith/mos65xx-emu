#ifndef CPU_H
#define CPU_H

#include <stdint.h>
#include <stdbool.h>

#define CPU_ADDRESS_SPACE 0x10000u
#define CPU_ADDRESS_MASK 0xFFFFu
#define CPU_BYTE_MASK 0xFFu

#define CPU_VECTOR_RESET_LO 0xFFFCu
#define CPU_VECTOR_RESET_HI 0xFFFDu

#define CPU_VECTOR_RESET_LO 0xFFFCu
#define CPU_VECTOR_RESET_HI 0xFFFDu

#define CPU_VECTOR_IRQ_LO 0xFFFEu
#define CPU_VECTOR_IRQ_HI 0xFFFFu

#define CPU_STACK_PAGE 0x0100u

typedef enum CPUStatusFlag {
	CPU_FLAG_CARRY  = 0x01u,
	CPU_FLAG_ZERO   = 0x02u,
	CPU_FLAG_INTERRUPT = 0x04u,
	CPU_FLAG_DECIMAL = 0x08u,
	CPU_FLAG_BREAK   = 0x10u,
	CPU_FLAG_UNUSED = 0x20u,
	CPU_FLAG_OVERFLOW = 0x40u,
	CPU_FLAG_NEGATIVE = 0x80u,
} CPUStatusFlag;

typedef enum CPUVariant {
	CPU_VARIANT_MOS6502 = 0,
	CPU_VARIANT_RICOH_2A03,
	CPU_VARIANT_WDC65C02,
} CPUVariant;

typedef enum CPUAddressMode {
	CPU_ADDR_IMPLIED = 0,
	CPU_ADDR_ACCUMULATOR,
	CPU_ADDR_ZERO_PAGE,
	CPU_ADDR_ZERO_PAGE_X,
	CPU_ADDR_ZERO_PAGE_Y,
	CPU_ADDR_RELATIVE,
	CPU_ADDR_ABSOLUTE,
	CPU_ADDR_ABSOLUTE_X,
	CPU_ADDR_ABSOLUTE_Y,
	CPU_ADDR_INDIRECT,
	CPU_ADDR_INDEXED_INDIRECT,
	CPU_ADDR_INDIRECT_INDEXED,
} CPUAddressMode;

typedef struct cpu {
	uint8_t A;
	uint8_t X;
	uint8_t Y;
	uint8_t SP;
	uint8_t status;

	uint16_t PC;

	uint64_t cycles;

	bool nes;
	bool apple;
	bool illegal_opcodes;

	uint8_t memory[CPU_ADDRESS_SPACE];
} CPU;

void cpu_init(CPU* cpu, CPUVariant variant);

uint8_t readcpu(const CPU* cpu, CPUVariant variant);
void writecpu(CPU* cpu, uint16_t address, uint8_t value);

void reset(CPU* cpu);
void step(CPU* cpu);
#endif 