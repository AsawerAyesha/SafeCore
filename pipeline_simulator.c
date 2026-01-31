#include <stdio.h>
#include <stdint.h>
#include <string.h>

/*
 * Phase 2: 5-Stage Pipelined Simulator for ASP ISA
 * Stages: IF -> ID -> EX -> MEM -> WB
 *
 * This is a FIRST SKELETON:
 *  - Correct ISA decode
 *  - 5 pipeline registers
 *  - Cycle-by-cycle stage table
 *  - No hazard handling yet (will be added later)
 */

// ============================================================================
// GLOBAL CONFIGURATION (same as single-cycle)
// ============================================================================

#define NUM_REGISTERS   16
#define MEMORY_SIZE     65536
#define LOG_MEMORY_START 100
#define MAX_CYCLES      200   // allow more cycles because of pipeline fill

// Opcodes (same as single-cycle)
#define OP_READTEMP    0x0
#define OP_READSMOKE   0x1
#define OP_READGAS     0x2
#define OP_READCROWD   0x3
#define OP_CALCRISK    0x4
#define OP_CMPTHR      0x5
#define OP_JUMPIFGT    0x6
#define OP_SETWARN     0x7
#define OP_TRIGALARM   0x8
#define OP_ACTSPRINK   0x9
#define OP_OPENEXIT    0xA
#define OP_LOGDATA     0xB
#define OP_RESET       0xF

// ============================================================================
// ARCHITECTURAL STATE (visible registers, memory, flags, FSM)
// ============================================================================

typedef enum {
    STATE_SAFE = 0,
    STATE_WARNING = 1,
    STATE_EVACUATE = 2,
    STATE_ALARM = 3
} SystemState;

// Register file and memory (shared by all stages)
uint16_t regs[NUM_REGISTERS];
uint16_t memory[MEMORY_SIZE];
uint16_t pc;

// Condition flags (from CMPTHR)
int flag_gt = 0;
int flag_eq = 0;
int flag_lt = 0;

// System FSM outputs
SystemState system_state = STATE_SAFE;
int sprinkler_active = 0;
int exits_opened = 0;

// Stats
int cycle_count = 0;
int retired_instructions = 0;   // instructions that actually reached WB
int pipeline_running = 1;


// ============================================================================
// SMALL HELPERS
// ============================================================================

int16_t sign_extend_4bit(uint8_t val) {
    if (val & 0x8) {
        return (int16_t)(val | 0xFFF0);
    }
    return (int16_t)val;
}

const char* opcode_name(uint8_t op) {
    switch (op) {
        case OP_READTEMP:  return "READTEMP";
        case OP_READSMOKE: return "READSMOKE";
        case OP_READGAS:   return "READGAS";
        case OP_READCROWD: return "READCROWD";
        case OP_CALCRISK:  return "CALCRISK";
        case OP_CMPTHR:    return "CMPTHR";
        case OP_JUMPIFGT:  return "JUMPIFGT";
        case OP_SETWARN:   return "SETWARN";
        case OP_TRIGALARM: return "TRIGALARM";
        case OP_ACTSPRINK: return "ACTSPRINK";
        case OP_OPENEXIT:  return "OPENEXIT";
        case OP_LOGDATA:   return "LOGDATA";
        case OP_RESET:     return "RESET";
        default:           return "NOP/UNK";
    }
}

// For printing pipeline slots
const char* stage_instr_str(uint16_t instr, int valid) {
    static char buf[32];
    if (!valid) {
        return "----";
    }
    uint8_t op = (instr >> 12) & 0xF;
    snprintf(buf, sizeof(buf), "%s", opcode_name(op));
    return buf;
}

// ============================================================================
// PIPELINE REGISTER DEFINITIONS
// ============================================================================

// IF/ID: output of IF, input to ID
typedef struct {
    int     valid;      // is there a real instruction in this slot?
    uint16_t pc;
    uint16_t instr;
} IF_ID_Reg;

// ID/EX: output of ID, input to EX
typedef struct {
    int     valid;
    uint16_t pc;
    uint16_t instr;
    uint8_t opcode;
    uint8_t rd;
    uint8_t rs;
    uint8_t rt_imm;
    uint16_t reg_rs_val;
    uint16_t reg_rt_val;  // for R-type
} ID_EX_Reg;

// EX/MEM: output of EX, input to MEM
typedef struct {
    int     valid;
    uint16_t pc;
    uint16_t instr;
    uint8_t opcode;

    uint8_t rd;
    uint8_t rs;
    uint8_t rt_imm;

    uint16_t alu_result;   // generic ALU / addr result
    uint16_t store_val;    // for LOGDATA: value to write
    int      branch_taken;
    uint16_t branch_target;
} EX_MEM_Reg;

// MEM/WB: output of MEM, input to WB
typedef struct {
    int     valid;
    uint16_t pc;
    uint16_t instr;
    uint8_t opcode;

    uint8_t rd;
    uint16_t wb_value;     // value to write to register file (if any)
} MEM_WB_Reg;

// Global pipeline registers (one instance of each)
IF_ID_Reg  IF_ID;
ID_EX_Reg  ID_EX;
EX_MEM_Reg EX_MEM;
MEM_WB_Reg MEM_WB;

// ============================================================================
// SIMPLE PROGRAM LOADER (for now, copy Program 2 from single-cycle)
// ============================================================================

void load_program_1() {
    int addr = 0;

    // Program 1 - Basic Arithmetic & Memory (same as single-cycle)
    memory[addr++] = 0x0100;  // READTEMP R1
    memory[addr++] = 0x1200;  // READSMOKE R2
    memory[addr++] = 0x2300;  // READGAS R3
    memory[addr++] = 0x4412;  // CALCRISK R4, R1, R2
    memory[addr++] = 0x4543;  // CALCRISK R5, R4, R3
    memory[addr++] = 0x5056;  // CMPTHR R5, #6
    memory[addr++] = 0x6004;  // JUMPIFGT +4
    memory[addr++] = 0xB500;  // LOGDATA R5, #0 (SAFE)
    memory[addr++] = 0xF000;  // RESET
    memory[addr++] = 0xB501;  // LOGDATA R5, #1 (HIGH RISK)
    memory[addr++] = 0x7000;  // SETWARN
    memory[addr++] = 0xF000;  // RESET
}

void load_program_2() {
    int addr = 0;

    // Read all sensors
    memory[addr++] = 0x0100;  // READTEMP R1
    memory[addr++] = 0x1200;  // READSMOKE R2
    memory[addr++] = 0x2300;  // READGAS R3
    memory[addr++] = 0x3400;  // READCROWD R4

    // Temp × 2
    memory[addr++] = 0x4511;  // CALCRISK R5, R1, R1

    // Smoke × 3
    memory[addr++] = 0x4622;  // CALCRISK R6, R2, R2
    memory[addr++] = 0x4556;  // CALCRISK R5, R5, R6
    memory[addr++] = 0x4552;  // CALCRISK R5, R5, R2

    // Gas × 4
    memory[addr++] = 0x4633;  // CALCRISK R6, R3, R3
    memory[addr++] = 0x4666;  // CALCRISK R6, R6, R6
    memory[addr++] = 0x4556;  // CALCRISK R5, R5, R6

    // Crowd × 10
    memory[addr++] = 0x4644;  // CALCRISK R6, R4, R4
    memory[addr++] = 0x4666;  // CALCRISK R6, R6, R6
    memory[addr++] = 0x4664;  // CALCRISK R6, R6, R4
    memory[addr++] = 0x4666;  // CALCRISK R6, R6, R6
    memory[addr++] = 0x4556;  // CALCRISK R5, R5, R6

    // Predictive: Add previous risk
    memory[addr++] = 0x475E;  // CALCRISK R7, R5, R14

    // Compare with threshold
    memory[addr++] = 0x507C;  // CMPTHR R7, #12
    memory[addr++] = 0x6005;  // JUMPIFGT +5

    // SAFE PATH
    memory[addr++] = 0xB700;  // LOGDATA R7, #0
    memory[addr++] = 0xF000;  // RESET

    // DANGER PATH - Full response
    memory[addr++] = 0xB701;  // LOGDATA R7, #1
    memory[addr++] = 0x7000;  // SETWARN
    memory[addr++] = 0x8000;  // TRIGALARM
    memory[addr++] = 0x9000;  // ACTSPRINK
    memory[addr++] = 0xA002;  // OPENEXIT #2
    memory[addr++] = 0xF000;  // RESET
}

void load_program_3() {
    int addr = 0;

    // Program 3 - Full Emergency Response (same as single-cycle)
    memory[addr++] = 0x0100;  // READTEMP R1
    memory[addr++] = 0x1200;  // READSMOKE R2
    memory[addr++] = 0x2300;  // READGAS R3

    memory[addr++] = 0x4512;  // CALCRISK R5, R1, R2
    memory[addr++] = 0x4553;  // CALCRISK R5, R5, R3

    memory[addr++] = 0x5055;  // CMPTHR R5, #5
    memory[addr++] = 0x6003;  // JUMPIFGT +3

    memory[addr++] = 0xB500;  // LOGDATA R5, #0
    memory[addr++] = 0xF000;  // RESET

    memory[addr++] = 0x7000;  // SETWARN
    memory[addr++] = 0xB501;  // LOGDATA R5, #1

    memory[addr++] = 0x5059;  // CMPTHR R5, #9
    memory[addr++] = 0x6004;  // JUMPIFGT +4
    memory[addr++] = 0xF000;  // RESET

    memory[addr++] = 0x8000;  // TRIGALARM
    memory[addr++] = 0x9000;  // ACTSPRINK
    memory[addr++] = 0xA001;  // OPENEXIT #1
    memory[addr++] = 0xA002;  // OPENEXIT #2
    memory[addr++] = 0xB502;  // LOGDATA R5, #2
    memory[addr++] = 0xF000;  // RESET
}


// ============================================================================
// RESET ARCH STATE + PIPELINE
// ============================================================================

void reset_arch_state() {
    memset(regs, 0, sizeof(regs));
    memset(memory, 0, sizeof(memory));

    pc = 0;
    flag_gt = flag_eq = flag_lt = 0;
    system_state = STATE_SAFE;
    sprinkler_active = 0;
    exits_opened = 0;
    cycle_count = 0;
    retired_instructions = 0;
    pipeline_running = 1;
}

void reset_pipeline_regs() {
    memset(&IF_ID,  0, sizeof(IF_ID));
    memset(&ID_EX,  0, sizeof(ID_EX));
    memset(&EX_MEM, 0, sizeof(EX_MEM));
    memset(&MEM_WB, 0, sizeof(MEM_WB));

    IF_ID.valid = ID_EX.valid = EX_MEM.valid = MEM_WB.valid = 0;
}

// ============================================================================
// STAGE IMPLEMENTATIONS (SKELETON BEHAVIOUR)
// ============================================================================

// WB: write results from MEM_WB into architectural state
void stage_WB() {
    if (!MEM_WB.valid) return;

    uint8_t op = MEM_WB.opcode;
    switch (op) {
        case OP_READTEMP:
        case OP_READSMOKE:
        case OP_READGAS:
        case OP_READCROWD:
        case OP_CALCRISK:
            if (MEM_WB.rd != 0) {
                regs[MEM_WB.rd] = MEM_WB.wb_value;
            }
            retired_instructions++;
            break;

        case OP_CMPTHR:
        case OP_JUMPIFGT:
        case OP_SETWARN:
        case OP_TRIGALARM:
        case OP_ACTSPRINK:
        case OP_OPENEXIT:
        case OP_LOGDATA:
		retired_instructions++;
		break;

        case OP_RESET:
            // These instructions are considered retired here as well.
            retired_instructions++;
	    // Program logically ends when RESET is retired
            pipeline_running = 0;
	    break;

        default:
            break;
    }

    // Enforce R0 = 0
    regs[0] = 0;
}

// MEM: memory access or control actions that logically happen in MEM
void stage_MEM() {
    if (!EX_MEM.valid) {
        MEM_WB.valid = 0;
        return;
    }

    MEM_WB.valid  = 1;
    MEM_WB.pc     = EX_MEM.pc;
    MEM_WB.instr  = EX_MEM.instr;
    MEM_WB.opcode = EX_MEM.opcode;
    MEM_WB.rd     = EX_MEM.rd;
    MEM_WB.wb_value = EX_MEM.alu_result;  // default

    uint8_t op = EX_MEM.opcode;
    switch (op) {
        case OP_LOGDATA: {
            uint16_t addr = LOG_MEMORY_START + EX_MEM.rt_imm;
            memory[addr] = EX_MEM.store_val;
            break;
        }
        case OP_SETWARN:
            system_state = STATE_WARNING;
            break;
        case OP_TRIGALARM:
            system_state = STATE_ALARM;
            break;
        case OP_ACTSPRINK:
            sprinkler_active = 1;
            break;
        case OP_OPENEXIT:
            exits_opened |= (1 << EX_MEM.rt_imm);
            break;
        case OP_RESET:
            regs[14] = regs[7];
            break;

        case OP_READTEMP: {
            printf("MEM: READTEMP R%d - Enter Temperature (°C, normal: 15-30, danger: >45): ", EX_MEM.rd);
            uint16_t val;
            scanf("%hu", &val);
            MEM_WB.wb_value = val;  // overwrite default alu_result
            break;
        }

        case OP_READSMOKE: {
            printf("MEM: READSMOKE R%d - Enter Smoke Level (PPM, normal: 0-50, danger: >100): ", EX_MEM.rd);
            uint16_t val;
            scanf("%hu", &val);
            MEM_WB.wb_value = val;
            break;
        }

        case OP_READGAS: {
            printf("MEM: READGAS R%d - Enter Gas/CO Level (PPM, normal: 0-25, danger: >50): ", EX_MEM.rd);
            uint16_t val;
            scanf("%hu", &val);
            MEM_WB.wb_value = val;
            break;
        }

        case OP_READCROWD: {
            printf("MEM: READCROWD R%d - Enter Crowd Density (people/m², normal: 0-2, danger: >3): ", EX_MEM.rd);
            uint16_t val;
            scanf("%hu", &val);
            MEM_WB.wb_value = val;
            break;
        }

        default:
            // other ops already handled above
            break;
    }

}

// Forwarding helper: get the latest value for a source register
uint16_t get_forwarded_value(uint8_t src_reg, uint16_t reg_val) {
    uint16_t value = reg_val;

    // Forward from EX/MEM stage if:
    //  - EX_MEM will write to a register (READ*, CALCRISK)
    //  - destination register matches this source
    if (EX_MEM.valid) {
        uint8_t op = EX_MEM.opcode;
        if ((op == OP_READTEMP || op == OP_READSMOKE ||
             op == OP_READGAS  || op == OP_READCROWD ||
             op == OP_CALCRISK) &&
            EX_MEM.rd != 0 && EX_MEM.rd == src_reg) {
            value = EX_MEM.alu_result;
        }
    }

    // Forward from MEM/WB stage if:
    //  - MEM_WB will write to a register
    //  - destination register matches AND EX/MEM did not already override
    if (MEM_WB.valid) {
        uint8_t op = MEM_WB.opcode;
        if ((op == OP_READTEMP || op == OP_READSMOKE ||
             op == OP_READGAS  || op == OP_READCROWD ||
             op == OP_CALCRISK) &&
            MEM_WB.rd != 0 && MEM_WB.rd == src_reg) {
            value = MEM_WB.wb_value;
        }
    }

    return value;
}

// EX: ALU, compare, branch decision
void stage_EX() {
    if (!ID_EX.valid) {
        EX_MEM.valid = 0;
        return;
    }

    EX_MEM.valid  = 1;
    EX_MEM.pc     = ID_EX.pc;
    EX_MEM.instr  = ID_EX.instr;
    EX_MEM.opcode = ID_EX.opcode;
    EX_MEM.rd     = ID_EX.rd;
    EX_MEM.rs     = ID_EX.rs;
    EX_MEM.rt_imm = ID_EX.rt_imm;
    EX_MEM.alu_result = 0;
    EX_MEM.store_val  = 0;
    EX_MEM.branch_taken = 0;
    EX_MEM.branch_target = 0;

    uint8_t op = ID_EX.opcode;

    // Apply data forwarding for source operands (for ALU ops)
    uint16_t srcA = ID_EX.reg_rs_val;
    uint16_t srcB = ID_EX.reg_rt_val;

    // Only meaningful for operations that actually use registers
    // CALCRISK uses Rs and Rt
    // CMPTHR uses Rs
    // LOGDATA uses Rs (as store_val)
    srcA = get_forwarded_value(ID_EX.rs, srcA);
    srcB = get_forwarded_value(ID_EX.rt_imm, srcB);

    switch (op) {
        case OP_CALCRISK: {
            uint16_t a = ID_EX.reg_rs_val;
            uint16_t b = ID_EX.reg_rt_val;
            EX_MEM.alu_result = a + b;
            break;
        }

        case OP_CMPTHR: {
            uint16_t a = ID_EX.reg_rs_val;
            uint16_t imm = ID_EX.rt_imm;
            flag_gt = (a >  imm);
            flag_eq = (a == imm);
            flag_lt = (a <  imm);
            break;
        }

        case OP_JUMPIFGT: {
            if (flag_gt) {
                int16_t offset = sign_extend_4bit(ID_EX.rt_imm);
                EX_MEM.branch_taken  = 1;
                EX_MEM.branch_target = ID_EX.pc + offset;
            }
            break;
        }

        case OP_LOGDATA: {
            // store register value to memory in MEM
            EX_MEM.store_val = ID_EX.reg_rs_val; // treat Rs as source
            break;
        }

        case OP_SETWARN:
        case OP_TRIGALARM:
        case OP_ACTSPRINK:
        case OP_OPENEXIT:
        case OP_RESET:
            // Control-only, no ALU value needed
            break;

        default:
            break;
    }

}

// ID: decode and read registers
void stage_ID() {
    if (!IF_ID.valid) {
        ID_EX.valid = 0;
        return;
    }

    ID_EX.valid = 1;
    ID_EX.pc    = IF_ID.pc;
    ID_EX.instr = IF_ID.instr;

    uint16_t instr = IF_ID.instr;
    uint8_t opcode = (instr >> 12) & 0xF;
    uint8_t rd     = (instr >> 8)  & 0xF;
    uint8_t rs     = (instr >> 4)  & 0xF;
    uint8_t rtimm  = instr & 0xF;

    ID_EX.opcode   = opcode;
    ID_EX.rd       = rd;
    ID_EX.rs       = rs;
    ID_EX.rt_imm   = rtimm;

    // For our ISA, READ* put sensor into Rd and don't use Rs/Rt
    // CALCRISK uses Rs, Rt
    // CMPTHR uses Rs and imm
    // LOGDATA will treat Rs as source register (slight convention)
    ID_EX.reg_rs_val = regs[rs];
    ID_EX.reg_rt_val = regs[rtimm];  // only meaningful for CALCRISK
}

// IF: fetch instruction from memory, update PC (handles branch from EX_MEM)
void stage_IF() {
    if (!pipeline_running) {
        IF_ID.valid = 0;
        return;
    }

    // Simple control hazard handling:
    // If EX_MEM says branch_taken, update PC and flush IF/ID and ID/EX
    if (EX_MEM.valid && EX_MEM.branch_taken) {
        pc = EX_MEM.branch_target;

        // Flush instructions that were fetched/decoded on wrong path
        IF_ID.valid = 0;
        ID_EX.valid = 0;
    }

    uint16_t instr = memory[pc];
    IF_ID.valid = 1;
    IF_ID.pc    = pc;
    IF_ID.instr = instr;

    pc++; // default sequential after fetch
}


// ============================================================================
// PIPELINE DRIVER + TRACE
// ============================================================================

void print_pipeline_header() {
    printf("Cycle |   IF    |   ID    |   EX    |   MEM   |   WB    \n");
    printf("--------------------------------------------------------\n");
}

void print_pipeline_row() {
    printf("%5d | %-7s| %-7s| %-7s| %-7s| %-7s\n",
           cycle_count,
           stage_instr_str(IF_ID.instr,  IF_ID.valid),
           stage_instr_str(ID_EX.instr,  ID_EX.valid),
           stage_instr_str(EX_MEM.instr, EX_MEM.valid),
           stage_instr_str(MEM_WB.instr, MEM_WB.valid),
           "----"); // WB name is same as MEM_WB, but we just show as ---- for now
}

// Main pipeline run
void run_pipeline() {
    print_pipeline_header();

    while (cycle_count < MAX_CYCLES) {
        // Stop when nothing is in pipeline and pipeline_running=0
        if (!pipeline_running &&
            !IF_ID.valid && !ID_EX.valid && !EX_MEM.valid && !MEM_WB.valid) {
            break;
        }

        // Print row for current cycle BEFORE updating
        print_pipeline_row();

        // 1) WB (uses previous MEM_WB)
        stage_WB();

        // 2) MEM (produces new MEM_WB from EX_MEM)
        stage_MEM();

        // 3) EX (produces new EX_MEM from ID_EX)
        stage_EX();

        // 4) ID (produces new ID_EX from IF_ID)
        stage_ID();

        // 5) IF (produces new IF_ID from pc)
        stage_IF();

        cycle_count++;
    }
}

void print_separator() {
    printf("================================================================\n");
}

void print_thick_separator() {
    printf("================================================================\n");
    printf("================================================================\n");
}

void print_safety_guide() {
    printf("\n╔════════════════════════════════════════════════════════════════╗\n");
    printf("║          BUILDING SAFETY MONITORING STANDARDS                 ║\n");
    printf("╚════════════════════════════════════════════════════════════════╝\n");
    printf("\n📊 Sensor Ranges & Danger Thresholds:\n\n");

    printf("  🌡️  TEMPERATURE (°Celsius)\n");
    printf("      Normal: 15-30°C | Warning: 30-45°C | DANGER: >45°C\n\n");

    printf("  💨 SMOKE LEVEL (PPM - Parts Per Million)\n");
    printf("      Normal: 0-50 PPM | Warning: 50-100 PPM | DANGER: >100 PPM\n\n");

    printf("  ☠️  GAS/CO LEVEL (PPM - Carbon Monoxide)\n");
    printf("      Normal: 0-25 PPM | Warning: 25-50 PPM | DANGER: >50 PPM\n\n");

    printf("  👥 CROWD DENSITY (people per square meter)\n");
    printf("      Normal: 0-2 p/m² | Warning: 2-3 p/m² | DANGER: >3 p/m²\n\n");

    printf("  ⚖️  WEIGHTED RISK CALCULATION:\n");
    printf("      Risk = (Temp × 2) + (Smoke × 3) + (Gas × 4) + (Crowd × 10)\n");
    printf("      Gas has highest weight (most dangerous)\n");
    printf("      Crowd scaled 10× due to different unit scale\n\n");

    printf("  🚨 SYSTEM RESPONSE LEVELS:\n");
    printf("      Risk < 150:  ✅ SAFE - Normal monitoring\n");
    printf("      Risk < 250:  ⚠️  WARNING - Increased vigilance\n");
    printf("      Risk ≥ 250:  🚨 CRITICAL - Full evacuation protocol\n\n");
}


// ============================================================================
// MAIN: quick menu just to test Program 2 for now
// ============================================================================

int main() {
    int choice;

    print_thick_separator();
    printf("       SMART EVACUATION & SAFETY CONTROLLER SIMULATOR\n");
    printf("                5-Stage Pipeline Implementation\n");
    print_thick_separator();
    print_safety_guide();

    while (1) {
        print_separator();
        printf("                    MAIN MENU\n");
        print_separator();
        printf("\n📁 Select Program to Run:\n\n");
        printf("  [1] Program 1 - Basic Arithmetic & Memory\n");
        printf("      └─ ISA Fundamentals Demo (11 instructions)\n\n");
        printf("  [2] Program 2 - Weighted Risk Calculation\n");
        printf("      └─ Real-World Algorithm with Prediction (26 instructions)\n\n");
        printf("  [3] Program 3 - Full Emergency Response ⭐ RECOMMENDED\n");
        printf("      └─ Complete System Demo with Staged Response (19 instructions)\n\n");
        printf("  [4] Exit Pipeline Simulator\n\n");
        print_separator();
        printf("Enter choice (1-4): ");

        if (scanf("%d", &choice) != 1) {
            return 0;
        }
        if (choice == 4) {
            printf("\n");
            print_separator();
            printf("  Thank you for using the Pipelined Evacuation Controller Simulator!\n");
            print_separator();
            printf("\n");
            return 0;
        }

        reset_arch_state();
        reset_pipeline_regs();

        switch (choice) {
            case 1:
                load_program_1();
                printf("\nRunning Program 1 in pipelined mode...\n");
                break;
            case 2:
                load_program_2();
                printf("\nRunning Program 2 in pipelined mode...\n");
                break;
            case 3:
                load_program_3();
                printf("\nRunning Program 3 in pipelined mode...\n");
                break;
            default:
                printf("\n❌ Invalid choice! Please select 1-4.\n");
                continue;
        }

        print_separator();
        printf("              PIPELINE EXECUTION TRACE\n");
        print_separator();

        run_pipeline();

        printf("\nSimulation finished.\n");
        printf("Total cycles: %d\n", cycle_count);
        printf("Retired instructions (approx): %d\n", retired_instructions);
        printf("Final R5 (risk) = %d, R7 (predicted risk) = %d, R14 (trend) = %d\n",
               regs[5], regs[7], regs[14]);
        printf("System state: %d (0=SAFE,1=WARNING,2=EVAC,3=ALARM)\n", system_state);
        printf("Sprinklers: %d, Exits opened mask: 0x%X\n",
               sprinkler_active, exits_opened);

        printf("\n⏸️  Press ENTER to return to main menu...");
        getchar(); // consume leftover '\n'
        getchar(); // wait for ENTER
    }

    return 0;
}
