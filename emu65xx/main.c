#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "cpu.h"

static int tests_run = 0;
static int tests_failed = 0;

static void test_cpu_init(void) {
	CPU cpu;

	printf("[TEST] CPU initialization ...");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	if (cpu.A != 0u ||
		cpu.X != 0u ||
		cpu.Y != 0u ||
		cpu.SP != 0xFDu ||
		cpu.status != CPU_FLAG_UNUSED ||
		cpu.PC != 0u ||
		cpu.cycles != 0u ||
		!cpu.illegal_opcodes ||
		cpu.nes ||
		cpu.apple) {
		printf("FAIL\n");
		tests_failed++;
		return;
	    }

	printf("PASS\n");
}

static void test_variants(void) {
	CPU cpu;

	printf("[TEST] CPU variants ...");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);

	if (cpu.nes || cpu.apple || !cpu.illegal_opcodes) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}

	cpu_init(&cpu, CPU_VARIANT_RICOH_2A03);
	if (!cpu.nes || cpu.apple || !cpu.illegal_opcodes) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	
	cpu_init(&cpu, CPU_VARIANT_WDC65C02);

	if (cpu.nes || !cpu.apple || cpu.illegal_opcodes) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}

static void test_memory(void) {
	CPU cpu;

	printf("[TEST] 64 KiB memory bus ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);

	writecpu(&cpu, 0x0000u, 0x12u);
	writecpu(&cpu, 0x1234u, 0x56u);
	writecpu(&cpu, 0xFFFFu, 0xABu);

	if (readcpu(&cpu, 0x0000u) != 0x12u ||
		readcpu(&cpu, 0x1234u) != 0x56u ||
		readcpu(&cpu, 0xFFFFu)) {
		printf("FAIL\n");
		return;
	}
	printf("PASS\n");
}

static void test_reset_vector(void) {
	CPU cpu;

	printf("[TEST] Reset vector ...");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);

	writecpu(&cpu, 0xFFCu, 0x00u);
	writecpu(&cpu, 0xFFFDu, 0x80u);
	reset(&cpu);

	if (cpu.PC != 0x8000u || cpu.cycles != 7u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}

static void test_lda_immediate(void) {
	CPU cpu;

	printf("[TEST] LDA immediate ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	cpu.PC = 0x8000u;
	writecpu(&cpu, 0x8000u, 0xA9u);
	writecpu(&cpu, 0x8001u, 0x42u);

	step(&cpu);
	if (cpu.A != 0x42u ||
		cpu.PC != 0x8002u ||
		cpu.cycles != 2u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}

static void test_lda_flags(void) {
	CPU cpu;

	printf("[TEST] LDA flags ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0xA9u);
	writecpu(&cpu, 0x8001u, 0x00u);

	reset(&cpu);
	if (cpu.A != 0x00u ||
		!(cpu.status & CPU_FLAG_ZERO)) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}

	cpu.PC = 0x8000u;
	cpu.status &= (uint8_t)~CPU_FLAG_ZERO;
	writecpu(&cpu, 0x8001u, 0x80u);
	reset(&cpu);

	if (cpu.A != 0x80u || !(cpu.status & CPU_FLAG_NEGATIVE)) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}

static void test_tax(void) {
	CPU cpu;

	printf("[TEST] TAX ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);

	cpu.A = 0x55u;
	cpu.PC = 0x8000u;
	writecpu(&cpu, 0x8000u, 0xAAu);
	reset(&cpu);

	if (cpu.X != 0x55u || cpu.PC != 0x8001u) {
		tests_failed++;
		return;
	}
	printf("PASS\n");
}

static void test_inx(void) {
	CPU cpu;

	printf("[TEST] INX and zero flag ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	cpu.X = 0xFFu;
	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0xE8u);
	reset(&cpu);

	if (cpu.X != 0x00u || !(cpu.status & CPU_FLAG_ZERO)) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}

	printf("PASS\n");
}

static void test_sta_absolute(void) {
	CPU cpu;

	printf("[TEST] STA absolute ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	cpu.A = 0xABu;
	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0x8Du);
	writecpu(&cpu, 0x8001u, 0x00u);

	reset(&cpu);

	if (readcpu(&cpu, 0x2000u) != 0xABu) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}
static void test_pha_pla(void) {
	CPU cpu;

	printf("[TEST] PHA / PLA ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	cpu.A = 0x37u;
	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0x48u);
	writecpu(&cpu, 0x8001u, 0xA9u);
	writecpu(&cpu, 0x8002u, 0x00u);
	writecpu(&cpu, 0x8003u, 0x68u);

	reset(&cpu);

	if (cpu.SP != 0xFCu) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	reset(&cpu);
	if (cpu.A != 0x00u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	reset(&cpu);
	if (cpu.A != 0x37u || cpu.SP != 0xFDu) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}
static void test_adc(void) {
	CPU cpu;

	printf("[TEST] ADC immediate ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	cpu.A = 0x10u;
	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0x69u);
	writecpu(&cpu, 0x8001u, 0x20u);

	reset(&cpu);

	if (cpu.A != 0x30u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}

static void test_sbc(void) {
	CPU cpu;

	printf("[TEST] SBC immediate ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	cpu.A = 0x30u;
	cpu.status |= CPU_FLAG_CARRY;
	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0xE9u);
	writecpu(&cpu, 0x8001u, 0x10u);

	reset(&cpu);

	if (cpu.A != 0x20u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}

static void test_jmp(void) {
	CPU cpu;

	printf("[TEST] JMP absolute ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);
	
	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0x4Cu);
	writecpu(&cpu, 0x8001u, 0x00u);
	writecpu(&cpu, 0x8002u, 0x90u);

	reset(&cpu);

	if (cpu.PC != 0x9000u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}
static void test_nop(void) {
	CPU cpu;

	printf("[TEST] NOP ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);

	cpu.PC = 0x8000u;

	writecpu(&cpu, 0x8000u, 0xEAu);

	reset(&cpu);

	if (cpu.PC != 0x8001u || cpu.cycles != 2u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}
static void test_branch(void) {
	CPU cpu;

	printf("[TEST] BNE relative branch ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);

	cpu.PC = 0x8000u;
	cpu.status &= (uint8_t)~CPU_FLAG_ZERO;

	writecpu(&cpu, 0x8000u, 0xD0u);
	writecpu(&cpu, 0x8001u, 0x02u);

	reset(&cpu);

	if (cpu.PC != 0x8004u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}
static void test_reset_and_execute(void) {
	CPU cpu;

	printf("[TEST] Reset -> Fetch -> Execute ... ");
	tests_run++;

	cpu_init(&cpu, CPU_VARIANT_MOS6502);

	writecpu(&cpu, 0xFFFCu, 0x00u);
	writecpu(&cpu, 0xFFFDu, 0x80u);
	writecpu(&cpu, 0x8000u, 0xA9u);
	writecpu(&cpu, 0x8001u, 0x42u);
	
	reset(&cpu);

	if (cpu.PC != 0x8000u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	reset(&cpu);

	if (cpu.A != 0x42u || cpu.PC != 0x8002u) {
		printf("FAIL\n");
		tests_failed++;
		return;
	}
	printf("PASS\n");
}
void main() {
	printf("------------------------------\n");
	printf(" MOS 65xx Emulator Tests\n");
	printf("------------------------------\n");

	test_cpu_init();
	test_variants();
	test_memory();
	test_reset_vector();

	test_lda_immediate();
	test_lda_flags();
	test_tax();
	test_inx();
	test_sta_absolute();
	test_pha_pla();
	test_adc();
	test_sbc();
	test_jmp();
	test_branch();
	test_nop();

	test_reset_and_execute();

	printf("\n=================================\n");
	printf(" Tests: %d\n", tests_run);
	printf(" Failed: %d\n", tests_failed);
	printf(" Passed: %d\n", tests_run - tests_failed);

	if (tests_failed != 0) {
		printf("\nRESULT: FAILURE\n");
		return 1;
	}

	printf("\nRESULT: ALL TESTS PASSED\n");
}