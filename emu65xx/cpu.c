#include "cpu.h"

#define APPLE (cpu->apple)        
#define NES (cpu->nes)                       // defines some variables to be quick and easy
#define ILLEGAL (cpu->illegal_opcodes)

#define A (cpu)->A
#define X (cpu)->X
#define Y (cpu)->Y
#define SP (cpu)->SP
#define STATUS (cpu)->status
#define PC (cpu)->PC
#define CYCLES (cpu)->cycles
#define MEMORY (cpu)->memory

static void what_variant(CPU *cpu, CPUVariant variant)
{
	/* select what variant of cpu is being used
	* NES => Ricoh 2A03 (CPU used by the NES), with decimal arithmetic disabled
	* APPLE => WDC 65C02 (CPU used by primally the Apple II), with disabled illegal opcodes and different behavior
	* MOS6502 => standard MOS 6502 behavior
	*/
	APPLE = false;
	NES = false;
	ILLEGAL = false;

	switch (variant) {
	case CPU_VARIANT_MOS6502:
		ILLEGAL = true;
		break;
	
	case CPU_VARIANT_RICOH_2A03:
		NES = true;
		ILLEGAL = true;
		break;

	case CPU_VARIANT_WDC65C02:
		APPLE = true;
		ILLEGAL = false;
	}
}
// set or clear a single register flag
static void set_flag(CPU* cpu, CPUStatusFlag flag, bool value) {
	if (value) {
	STATUS |= (uint8_t)flag;
	}
	else {
		STATUS &= (uint8_t)~flag;
	}
}
// read the state of a single register flag
static bool get_flag(const CPU* cpu, CPUStatusFlag flag) {
	return (STATUS & (uint8_t)flag) != 0u;
}
// update the zero/negative flags after an 8-bit operation
static void update_zero_negative(CPU* cpu, uint8_t value) {
	set_flag(cpu, CPU_FLAG_ZERO, value == 0u);
	set_flag(cpu, CPU_FLAG_NEGATIVE, (value & 0x80u) != 0u);
}
/* fetch one byte from the current program counter
* (the PC is incremented after the read)
*/
static uint8_t fetch_byte(CPU* cpu) {
	uint8_t value = readcpu(cpu, PC);

	PC = (uint16_t)(PC + 1u);

	return value;
}
// fetch a 16-bit little-endian word, stored as low and high byte on 6502
static uint16_t fetch_word(CPU *cpu){
	uint8_t low = fetch_byte(cpu);
	uint8_t high = fetch_byte(cpu);

	return (uint16_t)(((uint16_t)high << 8u | (uint16_t)low));
}
// read a 16-bit address from zero page
static uint16_t read_zero_page_word(const CPU *cpu, uint8_t address) {
	uint8_t low = readcpu(cpu,(uint16_t)address);
	uint8_t high = readcpu(cpu, (uint16_t)(uint8_t)(address + 1u));

	return (uint16_t)(((uint16_t)high << 8u) | (uint16_t)low);
}
// resolve an effective memory address according to the selected addressing mode
// page_crossed is set when indexed addressing crosses a 256-byte memory page
static uint16_t resolve_address(CPU* cpu, CPUAddressMode mode, bool* page_crossed) {
	uint16_t base;
	uint16_t address;

	*page_crossed = false;

	switch (mode) {
		case CPU_ADDR_ZERO_PAGE: //operand contains a 8-bit address
			return (uint16_t)fetch_byte(cpu);

		case CPU_ADDR_ZERO_PAGE_X: 
			return (uint16_t)((uint8_t)(fetch_byte(cpu) + X)); //effective address = operand + x wraps inside zero page
    
		case CPU_ADDR_ZERO_PAGE_Y:
			return (uint16_t)((uint8_t)(fetch_byte(cpu) + Y)); //effective address = operand + y wraps inside zero page

		case CPU_ADDR_ABSOLUTE: // operand contains the complete 16bit address
			return fetch_word(cpu);
	
		case CPU_ADDR_ABSOLUTE_X: // effective address = absolute addr + x; crossing a page boundary can add one cycle for instructions where the hardware specifies it
			base = fetch_word(cpu);
			address = (uint16_t)(base + X);

			*page_crossed = ((base & 0xFF00u) != (address & 0xFF00u));

			return address;

		case CPU_ADDR_ABSOLUTE_Y: // effective addr = absolute addr + y
			base = fetch_word(cpu);
			address = (uint16_t)(base + Y);

			*page_crossed = ((base & 0xFF00u) != (address & 0xFF00u));
			return address;

		case CPU_ADDR_INDEXED_INDIRECT: // the operand is first indexed by x inside zero page, the resulting zeropage pointer contains the final 16bit address
			return read_zero_page_word(cpu, (uint8_t)(fetch_byte(cpu) + X));

		case CPU_ADDR_INDIRECT_INDEXED: // zeropage pointer read first then y is added
			base = read_zero_page_word(cpu, fetch_byte(cpu));

			address = (uint16_t)(base + Y);

			*page_crossed = ((base & 0xFF00u) != (address & 0xFF00u));
			return address;
		/* the original MOS 6502 contains a hardware bug when the indirect pointer ends at $xFF:
		* the high byte is read from $xx00 instead of $(xx+1)00
		* the 65c02 fixed this behavior
		*/
		case CPU_ADDR_INDIRECT:
			base = fetch_word(cpu);
			if (APPLE) { // normal 16bit pointer increment
				return (uint16_t)(((uint16_t)readcpu(cpu, (uint16_t)(base + 1u)) << 8u) | readcpu(cpu,base));
			}
			return (uint16_t)( // reproduce the original page wrap bug
				((uint16_t)readcpu(
					cpu, (uint16_t)((base & 0xFF00u) |
						((base + 1u) & 0x00FFu))
				) << 8u) | readcpu(cpu, base));

		default:
			return 0u;
	}
}
// push one byte onto processor stack
// 6502 stack occupies page $01
// sp points to the next available stack position
static void push(CPU* cpu, uint8_t value) {
	writecpu(cpu, (uint16_t)(CPU_STACK_PAGE | SP), value); 

	SP = (uint8_t)(SP - 1u);
}

// pull one byte from the processor stack
static uint8_t pull(CPU* cpu) {
	SP = (uint8_t)(SP + 1u);

	return readcpu(cpu, (uint16_t)(CPU_STACK_PAGE | SP));
}
/* ADC => add with carry
* A = A + operand + C
* 
* decimal-mode handling is intentionally not implemented yet. 
* it will be added when variant-specific arithmetic is expanded
*/
static void adc(CPU* cpu, uint8_t value) {
	uint16_t carry;
	uint16_t result;
	uint8_t result8;

	carry = get_flag(cpu, CPU_FLAG_CARRY) ? 1u : 0u;
	result = (uint16_t)A + (uint16_t)value + carry;

	result8 = (uint8_t)result;

	set_flag(cpu, CPU_FLAG_CARRY, result > 0xFFu);
	set_flag(cpu, CPU_FLAG_OVERFLOW, ((~(A ^ value) & (A ^ result8) & 0x80u) != 0u));

	A = result8;
	update_zero_negative(cpu, A);
}
/* SBC => subtract with carry
* 
* A = A - operand - borrow
* on the 6502, carry means "no borrow"
*/
static void sbc(CPU* cpu, uint8_t value) {
	uint16_t borrow;
	uint16_t result;
	uint8_t result8;

	borrow = get_flag(cpu, CPU_FLAG_CARRY) ? 0u : 1u;
	result = (uint16_t)A - (uint16_t)value - borrow;
	result8 = (uint8_t)result;

	set_flag(cpu, CPU_FLAG_CARRY, A >= (uint16_t)value+borrow);
	set_flag(cpu, CPU_FLAG_OVERFLOW, (((A ^ result8) & (A ^ value) & 0x80u) != 0u));

	A = result8;
	update_zero_negative(cpu, A);
}
/* executes a conditional branch
* branch inst. contain a signed 8bit displacement relative to the PC
* immediately after the operand.
* 
* Cycles:
* 
*	2 = branch not taken
*   3 = branch taken
*   4 = branch taken across a page
*/
static void cpu_branch(CPU *cpu, bool condition){
	int8_t offset;
	uint16_t old_pc;

	offset = (int8_t)fetch_byte(cpu);

	if (!condition) {
		CYCLES += 2u;
		return;
	}

	old_pc = PC;
	PC = (uint16_t)((int32_t)PC + (int32_t)offset);
	CYCLES += 3u;

	if ((old_pc & 0xFF00u) != (PC & 0xFF00u)) {
		CYCLES += 1u; }
	}
// intialize the complete cpu state (duhh)
void cpu_init(CPU *cpu, CPUVariant variant) {
	if (cpu == NULL) return;


	A = 0x00u;                                 
	X = 0x00u;  // zerando os valores para seu valor inicial
	Y = 0x00u;
	SP = 0xFDu;
	STATUS = CPU_FLAG_UNUSED;

	PC = 0x00000u;
	CYCLES = 0u;

	for (uint32_t i = 0u; i < CPU_ADDRESS_SPACE; i++) {
		MEMORY[i] = 0x00u;
	}

	what_variant(cpu, variant);
}
// read one byte from 64 kb address space
uint8_t readcpu(const CPU* cpu, uint16_t address) {
	if (cpu == NULL) return 0xFFu; // evita acessar uma estrutura inválida
	
	return MEMORY[address];
}

// write one byte from 64 kb address space
void writecpu(CPU* cpu, uint16_t address, uint8_t value) {
	if (cpu == NULL) return; // evita acessar uma estrutura inválida

	MEMORY[address] = value;
}
/* hardware reset sequence
* 
* the reset vector is stored little-endian at
*	$FFFC = low byte
*	$FFFD = high byte
* after reset, execution begins at the address stored there
*/
void reset(CPU* cpu) {
	if (cpu == NULL) return;
	
	uint8_t reset_low;
	uint8_t reset_high;

	A = 0x00u;
	X = 0x00u; // zerando os valores para seu valor inicial
	Y = 0x00u;

	SP = 0xFDu;
	
	STATUS = CPU_FLAG_INTERRUPT | CPU_FLAG_UNUSED;

	reset_low = readcpu(cpu, CPU_VECTOR_RESET_LO);
	reset_high = readcpu(cpu, CPU_VECTOR_RESET_HI);

	PC = (uint16_t)(((uint16_t)reset_high << 8u) | (uint16_t)reset_low);

	CYCLES = 7u; // real 6502 reset consumes seven cycles
}
// execute exactly one cpu instruction

// the function performs opcode fetch, PC increment, inst. decode,
// operand fetch/address resolution, inst. execution and cycle accounting
void step(CPU* cpu) {
	if (cpu == NULL) return;

	uint8_t opcode;
	uint8_t value;
	uint16_t address;
	bool page_crossed;

	opcode = fetch_byte(cpu);

	switch (opcode) {
	/*    -------------------------------------------------------
		* 0x00 => BRK
		* 
		* force break / software interrupt
		* 
		* BRK advances PC by one additional byte, pushes the
		* return address and processor status onto the stack,
		* sets the Interrupt Disable flag, and loads the IRQ/BRK
		* vector from $FFFE/$FFFF
		* 
		* implied addressing mode
		* consumes 7 cycles
		* -------------------------------------------------------
		*/
	case 0x00u:
		PC = (uint16_t)(PC + 1u);
		
		push(cpu, (uint8_t)(PC >> 8u));
		push(cpu, (uint8_t)(PC & 0xFFu));
		push(cpu, (uint8_t)(STATUS | CPU_FLAG_BREAK | CPU_FLAG_UNUSED));

		set_flag(cpu, CPU_FLAG_INTERRUPT, true);
		PC = (uint16_t)(
			((uint16_t)readcpu(cpu, CPU_VECTOR_IRQ_HI)) << 8u |
			readcpu(cpu, CPU_VECTOR_IRQ_LO));
		CYCLES += 7u;
		break;
	/*
	* --------------------------------------------------
	* 0x08 - PHP (not the programming language lol)
	* 
	* push processor status
	* the break and unused bits are forced when the status
	* register is copied onto the stack.
	* 
	* implied addressing mode
	* consumes 3 cycles
	* --------------------------------------------------
	*/
	case 0x08u:
		push(cpu, (uint8_t)(STATUS | CPU_FLAG_BREAK | CPU_FLAG_UNUSED));

		CYCLES += 3u;
		break;
	/* 
	* --------------------------------------------------
	* 0x09 => ORA #imm
	* 
	* logical OR between A and the immediate operand
	* 
	* A = A | operand
	* 
	* imediate addressing mode
	* consumes 2 cycles
    * --------------------------------------------------
	*/
	case 0x09u:
		value = fetch_byte(cpu);
		A |= value;

		update_zero_negative(cpu, A);
		CYCLES += 2u;
		break;
	/*
	* ---------------------------------------------------
	* 0x0A - ASL A
	* 
	* arithmetic shift left on the accumulator
	* bit 7 is copied into Carry
	* A is shifted left by one bit
	* bit 0 becomes zero
	* 
	* accumulator addressing mode
	* consumes 2 cycles
	* ---------------------------------------------------
	*/
	case 0x0Au:
		set_flag(cpu, CPU_FLAG_CARRY, (A & 0x80u) != 0u);
		A = (uint8_t)(A << 1u);

		update_zero_negative(cpu, A);
		CYCLES += 2u;
		break;
	/* --------------------------------------------------
	* 0x10 => BPL
	* 
	* branch if positive
	* branches when negative flag is clear
	* 
	* relative addressing mode
	* consumes 2/3/4 cycles
	* ---------------------------------------------------
	*/
	case 0x10u:
		cpu_branch(cpu, !get_flag(cpu, CPU_FLAG_NEGATIVE));
		break;
    /*
	* ----------------------------------------------------
	* 0x18 => CLC
	* 
	* CLear Carry flag; C = 0;
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ----------------------------------------------------
	*/
	case 0x18u:
		set_flag(cpu, CPU_FLAG_CARRY, false);

		CYCLES += 2u;
		break;
    /*
	* -----------------------------------------------------
	* 0x20 => JSR
	* 
	* Jump to SubRoutine
	* pushes the return address onto the stack and then
	* loads the target address into PC
	* 
	* absolute addressing mode (absolute cinema)
	* consumes 6 cycles
	* -----------------------------------------------------
	*/
	case 0x20u:
		address = fetch_word(cpu);

		push(cpu, (uint8_t)(PC >> 8u));
		push(cpu, (uint8_t)(PC & 0xFFu));

		PC = address;
		CYCLES += 6u;
		break;
	/* -----------------------------------------
	* 0x28 => PLP
	* 
	* PulL Processor status;
	* restores the status register from the stack;
	* the unused bit is maintained internally
	* 
	* impled addressing mode
	* consumes 4 cycles
	* -------------------------------------------
	*/
	case 0x28u:
		STATUS = pull(cpu);
		STATUS |= CPU_FLAG_UNUSED;
		CYCLES += 4u;
		break;
	/* ------------------------------------------
	* 0x29 => AND #imm
	* 
	* Logical AND between A and the immediate operand
	* A = A & operand
	* 
	* imediate addressing mode
	* consumes 2 cycles
	* -------------------------------------------
	*/
	case 0x29u:
		value = fetch_byte(cpu);
		A &= value;

		update_zero_negative(cpu, A);
		CYCLES += 2u;
		break;
	/* ------------------------------------------
	* 0x30 => BMI (similar to opcode 0x10)
	* 
	* Branch if MInus
	* branches when negative flag is set
	* 
	* relative addressing mode
	* 2/3/4 cycles
	* -------------------------------------------
	*/
	case 0x30u:
		cpu_branch(cpu, get_flag(cpu, CPU_FLAG_NEGATIVE));
		break;
    /* ------------------------------------------
	* 0x38 => SEC
	* SEt Carry flag; C = 1
	* 
	* implied addressing mode
	* consumes 2 cycles
	* -------------------------------------------
	*/
	case 0x38u:
		set_flag(cpu, CPU_FLAG_CARRY, true);
		CYCLES += 2u;
		break;
	/* -------------------------------------------
	* 0x40 => RTI
	* ReTurn from Interrupt
	* 
	* restores processor status and PC from the stack
	* 
	* implied addressing mode
	* consumes 6 cycles
	* --------------------------------------------s
	*/
	case 0x40u:
		STATUS = pull(cpu);
		STATUS |= CPU_FLAG_UNUSED;

		PC = (uint16_t)pull(cpu);

		PC |= (uint16_t)((uint16_t)pull(cpu) << 8u);
		CYCLES += 6u;
		break;
	/* ----------------------------------------
	* 0x48 => PHA
	* 
	* PusH Acummulator
	* stores A on the processor stack
	* 
	* implied addressing mode
	* consumes 3 cycles
	* -----------------------------------------
	*/

	case 0x48u:
		push(cpu, A);
		CYCLES += 3u;
		break;
	/* ----------------------------------------
	* 0x49 => EOR #imm
	* 
	* Exclusive OR between A and the immediate operand
	* A = A ^ operand
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* -----------------------------------------
	*/
	case 0x49u:
		value = fetch_byte(cpu);
		A ^= value;

		update_zero_negative(cpu, A);
		CYCLES += 2u;
		break;
    /* ----------------------------------------
	* 0x4C => JMP absolute
	* 
	* loads an absolute address directly into PC; PC = operand;
	* 
	* absolute addressing mode
	* consumes 3 cycles
	* ----------------------------------------
	*/
	case 0x4Cu:
		PC = fetch_word(cpu);
		CYCLES += 3u;
		break;
	/* ---------------------------------------
	* 0x60 => RTS
	* 
	* ReTurn from Subroutine
	* pulls the return addr. from the stack and increments
	* it before continuing execution
	* 
	* implied addressing mode
	* consumes 6 cycles
	* ----------------------------------------
	*/

	case 0x60u:
		PC = (uint16_t)pull(cpu);

		PC |= (uint16_t)((uint16_t)pull(cpu) << 8u);
		CYCLES += 6u;
		break;
	/* ---------------------------------------
	* 0x68 => PLA
	* PulL Acummulator
	* restores A from the stack
	* 
	* implied addressing mode
	* consumes 4 cycles
	* ------------------------------------------
	*/ 
	case 0x68u:
		A = pull(cpu);

		update_zero_negative(cpu, A);
		CYCLES += 4u;
		break;
	/* -----------------------------------------
	* 0x69 => ADC #imm
	* 
	* ADd immediate operand to A with Carry
	* A = A + operand + C
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0x69u:
		value = fetch_byte(cpu);
		adc(cpu, value);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0x78 => SEI
	* SEt Interrupt disable; I = 1
	* 
	* implied addressing mode
	* consumes 2 cycles
	*/
	case 0x78u:
		set_flag(cpu, CPU_FLAG_INTERRUPT, true);
		CYCLES += 2u;
		break;
    /* -----------------------------------------
	* 0x84 => STY $nn
	* 
	* STore Y into zeropage memory; memory[address] = Y
	* 
	* zero page addressing mode
	* consumes 3 cycles
	* --------------------------------------------
	*/
	case 0x84u:
		address = resolve_address(cpu, CPU_ADDR_ZERO_PAGE, &page_crossed);

		writecpu(cpu, address, Y);
		CYCLES += 3u;
		break;
	/* ------------------------------------------
	* 0x85 => STA $nn
	* 
	* STore A into zeropage memory
	* 
	* zero page addressing mode
	* consumes 3 cycles
	* -------------------------------------------
	*/
	case 0x85u:
		address = resolve_address(cpu, CPU_ADDR_ZERO_PAGE, &page_crossed);

		writecpu(cpu, address, A);
		CYCLES += 3u;
		break;
	/* ------------------------------------------
	* 0x86 => STX $nn
	* 
	* STore X into zeropage memory
	* 
	* zero page addressing mode
	* consumes 3 cycles
	* -------------------------------------------
	*/
	case 0x86u:
		address = resolve_address(cpu, CPU_ADDR_ZERO_PAGE, &page_crossed);

		writecpu(cpu, address, X);
		CYCLES += 3u;
		break;
	/* ------------------------------------------
	* 0x88 => DEY
	* 
	* DEcrement Y; Y = Y - 1;
	* 
	* implied addressing mode
	* consumes 2 cycles
	* -------------------------------------------
	*/
	case 0x88u:
		Y = (uint8_t)(Y - 1u);

		update_zero_negative(cpu, Y);
		CYCLES += 2u;
		break;
	/* ------------------------------------------
	* 0x8A => TXA
	* 
	* Transfer X to A; A = X;
	* 
	* implied addressing mode
	* consumes 2 cycles
	* -------------------------------------------
	*/
	case 0x8Au:
		A = X;

		update_zero_negative(cpu, A);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0x8C =: STY $nnnn
	* 
	* STore Y to an absolute 16bit address
	* 
	* absolute addressing mode
	* consumes 4 cycles
	* ------------------------------------------
	*/
	case 0x8Cu:
		address = resolve_address(cpu, CPU_ADDR_ABSOLUTE, &page_crossed);
        
		writecpu(cpu, address, Y);
		CYCLES += 4u;
		break;
	/* -----------------------------------------
	* 0x8D => STA $nnnn
	* 
	* STore A to an absolute 16bit address
	* 
	* absolute addressing mode
	* consumes 4 cycles
	* ------------------------------------------
	*/
	case 0x8Du:
		address = resolve_address(cpu, CPU_ADDR_ABSOLUTE, &page_crossed);
		writecpu(cpu, address, A);
		CYCLES += 4u;
		break;
	/* -----------------------------------------
	* 0x8E => STX $nnnn
	* 
	* STore X to an absolute 16bit address
	* 
	* absolute addressing mode
	* consumes 4 cycles
	* ------------------------------------------
	*/
	case 0x8Eu:
		address = resolve_address(cpu, CPU_ADDR_ABSOLUTE, &page_crossed);

		writecpu(cpu, address, X);
		CYCLES += 4u;
		break;
	/* -----------------------------------------
	* 0x90 => BCC
	* 
	* Branch if Carry Clear; branches when C = 0
	* 
	* relative addressing mode
	* consumes 2/3/4 cycles
	*/
	case 0x90u:
		cpu_branch(cpu, !get_flag(cpu, CPU_FLAG_CARRY));
		break;
    /* -----------------------------------------
	* 0x98 => TYA
	* 
	* Transfer Y to A; A = Y
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0x98u:
		A = Y;
		update_zero_negative(cpu, A);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0x9A => TXS
	* Transfer X to Stack Pointer; SP = X
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0x9Au:
		SP = X;
		CYCLES += 2u;
		break;
    /* -----------------------------------------
	* 0xA0 => LDY #imm
	* LoaD immediate value into Y; Y = operand
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xA0u:
		value = fetch_byte(cpu);
		Y = value;
		update_zero_negative(cpu, Y);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xA2 => LDX #imm
	* LoaD immediate value into X; X = operand
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xA2u:
		value = fetch_byte(cpu);
		X = value;
		update_zero_negative(cpu, X);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xA5 => LDA $nn
	* LoaD A from zero page memory; A = memory[address]
	* 
	* zeropage addressing mode
	* consumes 3 cycles
	* ------------------------------------------
	*/
	case 0xA5u:
		address = resolve_address(cpu, CPU_ADDR_ZERO_PAGE, &page_crossed);
		A = readcpu(cpu, address);
		update_zero_negative(cpu, A);
		CYCLES += 3u;
		break;
	/* -----------------------------------------
	* 0xA8 => TAY
	* Transfer A to Y; Y = A
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xA8u:
		Y = A;
		update_zero_negative(cpu, Y);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xA9 => LDA #imm
	* LoaD immediate value into A; A = operand
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xA9u:
		A = fetch_byte(cpu);
		update_zero_negative(cpu, A);
		CYCLES += 2u;
		break;
    /* -----------------------------------------
	* 0xAA => TAX
	* Transfer A to X; X = A
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xAAu:
		X = A;
		update_zero_negative(cpu, X);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xAD => LDA $nnnn
	* LoaD A from an absolute memory address
	* 
	* absolute addressing mode
	* consumes 4 cycles
	* ------------------------------------------
	*/
	case 0xADu:
		address = resolve_address(cpu, CPU_ADDR_ABSOLUTE, &page_crossed);
		A = readcpu(cpu, address);
		update_zero_negative(cpu, A);
		CYCLES += 4u;
		break;
	/* -----------------------------------------
	* 0xB0 => BCS
	* Branch if Carry Set; branches when C = 1
	* 
	* relative addressing mode
	* consumes 2/3/4 cycles
	* ------------------------------------------
	*/
	case 0xB0u:
		cpu_branch(cpu, get_flag(cpu, CPU_FLAG_CARRY));
		break;
	/* -----------------------------------------
	* 0xB8 => CLV
	* clear overflow flag; v = 0
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xB8u:
		set_flag(cpu, CPU_FLAG_OVERFLOW, false);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xB9 => LDA $nnnn,Y
	* LoaD A from absolute address indexed by Y
	* 
	* absolute, y addressing mode
	* consumes 4 cycles + page crossing
	*/
	case 0xB9u:
		address = resolve_address(cpu, CPU_ADDR_ABSOLUTE_Y, &page_crossed);

		A = readcpu(cpu, address);
		update_zero_negative(cpu, A);
		CYCLES += 4u;

		if (page_crossed) {
			CYCLES += 1u;
		}
		break;
	/* ------------------------------------------
	* 0xBA => TSX
	* Transfer Stack pointer to X; X = SP
	* 
	* implied addressing mode
	* consumes 2 cycles
	* -------------------------------------------
	*/
	case 0xBAu:
		X = SP;
		update_zero_negative(cpu, X);
		CYCLES += 2u;
		break;
	/* ------------------------------------------
	* 0xC8 => INY
	* INcrement Y; Y = Y + 1
	* 
	* implied addressing mode
	* consumes 2 cycles
	* -------------------------------------------
	*/
	case 0xC8u:
		Y = (uint8_t)(Y + 1u);
		update_zero_negative(cpu, Y);
		CYCLES += 2u;
		break;
	/* ------------------------------------------
	* 0xC9 => CMP #imm
	* CoMPare A with immediate operand
	* performs A - operand without storing the result
	* 
	* C = A >= operand
	* Z = A == operand
	* N = bit 7 of subtraction result
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* --------------------------------------------
	*/
	case 0xC9u:
		value = fetch_byte(cpu);
		{
			uint8_t result = (uint8_t)(A - value);
			
			set_flag(cpu, CPU_FLAG_CARRY, A >= value);
			update_zero_negative(cpu, result);
		}
		CYCLES += 2u;
		break;
	/* -------------------------------------------
	* 0xCA => DEX
	* DEcrement X; X = X - 1
	* 
	* implied addressing mode
	* consumes 2 cycles
	* --------------------------------------------
	*/
	case 0xCAu:
		X = (uint8_t)(X - 1u);
		update_zero_negative(cpu, X);
		CYCLES += 2u;
		break;
	/* ----------------------------------------
	* 0xD0 => BNE
	* Branch if Not Equal; Branches when Z = 0
	* 
	* relative addressing mode
	* consumes 2/3/4 cycles
	* ------------------------------------------
	*/
	case 0xD0u:
		cpu_branch(cpu, !get_flag(cpu, CPU_FLAG_ZERO));
		break;
    /* -----------------------------------------
	* 0xD8 => CLD
	* CLear Decimal mode; D = 0
	* 
	* note: the ricoh 2A03 (nes) doesnt implement
	* functional decimal arithmetic, even though the
	* D flag exists in its processor status representation
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xD8u:
		set_flag(cpu, CPU_FLAG_DECIMAL, false);
		CYCLES += 2u;
		break;
    /* -----------------------------------------
	* 0xE0 => CPX #imm
	* ComPare X with immediate operand
	* 
	* performs X - operand without storing the result
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xE0u:
		value = fetch_byte(cpu);

		{
			uint8_t result = (uint8_t)(X - value);
			set_flag(cpu, CPU_FLAG_CARRY, X >= value);
			update_zero_negative(cpu, result);
		}
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xE8 => INX
	* INcrement X; X = X + 1;
	* 
	* implied addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xE8u:
		X = (uint8_t)(X + 1u);

		update_zero_negative(cpu, X);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xE9 => SBC #imm
	* SuBtract immediate operand from A with Carry; A = A - operand - borrow
	* 
	* immediate addressing mode
	* consumes 2 cycles
	* ------------------------------------------
	*/
	case 0xE9u:
		value = fetch_byte(cpu);
		sbc(cpu, value);
		CYCLES += 2u;
		break;
	/* -----------------------------------------
	* 0xF0 => BEQ
	* Branch if EQual; branches when Z = 1
	* 
	* relative addressing mode
	* consumes 2/3/4 cycles
	* -------------------------------------------
	*/
	case 0xF0u:
		cpu_branch(cpu, get_flag(cpu, CPU_FLAG_ZERO));
		break;
	/* ------------------------------------------
	* 0xF8 => SED (SEt Decimal mode)
	* 
	* D = 1
	* 
	* on the Ricoh 2A03 (NES), decimal arithmetic is disabled in
	* hardware; variant-specific handling will be implemented in
	* the arithmetic layer;
	* 
	* implied addressing mode
	* consumes 2 cycles
	* -------------------------------------------
	*/
	case 0xF8u:
		set_flag(cpu, CPU_FLAG_DECIMAL, true);
		CYCLES += 2u;
		break;
	/* ----------------------------------------
	* 0xEA => NOP (No Operation)
	* 
	* implied addressing mode
	* consumes 2 cycles
	* -----------------------------------------
	*/
	case 0xEAu:
		CYCLES += 2u;
		break;
	default:
		/* --------------------------------------------------------------|
		* ILLEGAL / UNIMPLEMENTED OPCODES
		* 
		* the MOS 6502 and Ricoh 2A03 contain opcode patterns
		* that are not part of the official documented instruction set.
		* 
		* these will eventually be implemented individually,
		* including their exact undocumented behavior, addressing
		* modes, flags and cycle timing.
		* 
		* the KIL/JAM family is currently recognized separately
		* its complete halted-CPU behavior will be implemented later
		* ---------------------------------------------------------------|
		*/
		if (ILLEGAL) {
			switch (opcode) {
				/*
				* KIL / JAM family
				* 
				* Known opcodes:
				* 
				*	$02 $12 $22 $32
				*	$42 $52 $62 $72
				*	$92 $B2 $D2 $F2
				*
				* on MOS 6502-family hardware these can place
				* the processor into a locked state.
				* 
				* this version does not yet model the permanent
				* halt state, so the opcode currently consumes
				* the placeholder timing
				*/
				case 0x02u:
				case 0x12u:
				case 0x22u:
				case 0x32u:
				case 0x42u:
				case 0x52u:
				case 0x62u:
				case 0x72u:
				case 0x92u:
				case 0xB2u:
				case 0xD2u:
				case 0xF2u:
					CYCLES += 2u;
					break;
			
				default:
					/*
					* the selected CPU variant doesnt expose the
					* opcode thrugh the current illegal opcode layer
					* 
					* a complete fault/undefined-opcode policy will
					* be introduced with the inst matrix
					*/
					CYCLES += 2u;
					break;
		}
		}
		else {
			CYCLES += 2u; // opcode ilegal (faz NOP)
		}
		break;
	}

}