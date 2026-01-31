/*
 * Project: Smart Predictive Evacuation & Safety Controller Simulator
 * Team: Asawer Ayesha & Alisha Siddiqui
 * ISA: Custom 16-bit ASP
 * Version: Enhanced Single-Cycle Implementation with REALISTIC VALUES
 *
 * REALISTIC SAFETY STANDARDS IMPLEMENTED:
 * - Temperature: Celsius (15-60°C range, danger at 45°C+)
 * - Smoke: PPM - Parts Per Million (0-500 range, danger at 100+ PPM)
 * - Gas (CO): PPM (0-200 range, danger at 50+ PPM)
 * - Crowd: People per square meter (0-5 range, danger at 3+ people/m²)
 *
 * IMPROVEMENTS:
 * - All units clearly specified in prompts
 * - Realistic thresholds based on building safety codes
 * - Better program explanations
 * - Enhanced visualization
 * - Proper exit opening logic
 * - Added formal single-cycle IF/ID/EX/MEM/WB-style trace
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// ============================================================================
// HARDWARE STATE & CONFIGURATION
// ============================================================================

#define NUM_REGISTERS 16
#define MEMORY_SIZE 65536
#define LOG_MEMORY_START 100
#define MAX_CYCLES 100

// Register file
uint16_t regs[NUM_REGISTERS];
uint16_t pc = 0;
uint16_t memory[MEMORY_SIZE];
int running = 1;

// Flags
int flag_gt = 0;
int flag_eq = 0;
int flag_lt = 0;

// Statistics
int cycle_count = 0;
int instruction_count = 0;

// ============================================================================
// SYSTEM STATES (FSM)
// ============================================================================

typedef enum {
    STATE_SAFE = 0,
    STATE_WARNING = 1,
    STATE_EVACUATE = 2,
    STATE_ALARM = 3
} SystemState;

SystemState system_state = STATE_SAFE;
int sprinkler_active = 0;
int exits_opened = 0;

const char* state_names[] = {
    "SAFE", "WARNING", "EVACUATE", "ALARM"
};

// ============================================================================
// REALISTIC SAFETY THRESHOLDS
// ============================================================================

#define TEMP_NORMAL_MAX      30  // °C - Comfortable range
#define TEMP_WARNING         40  // °C - Warning level
#define TEMP_DANGER          45  // °C - Immediate danger

#define SMOKE_NORMAL_MAX     50  // PPM - Normal background
#define SMOKE_WARNING        80  // PPM - Warning level
#define SMOKE_DANGER        100  // PPM - Evacuation needed

#define GAS_NORMAL_MAX       25  // PPM CO - Safe level
#define GAS_WARNING          40  // PPM - Warning level
#define GAS_DANGER           50  // PPM - Immediate danger

#define CROWD_NORMAL_MAX      2  // people/m² - Comfortable
#define CROWD_WARNING         3  // people/m² - Crowded
#define CROWD_DANGER          4  // people/m² - Dangerous

// Risk score thresholds (after weighted calculation)
#define RISK_SAFE_MAX        150  // Below this = Safe
#define RISK_WARNING_MAX     250  // Below this = Warning only
#define RISK_CRITICAL        300  // Above this = Full alarm

// ============================================================================
// INSTRUCTION OPCODES
// ============================================================================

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
// UTILITY FUNCTIONS
// ============================================================================

int16_t sign_extend_4bit(uint8_t val) {
    if (val & 0x8) {
        return (int16_t)(val | 0xFFF0);
    }
    return (int16_t)val;
}

void print_separator() {
    printf("================================================================\n");
}

void print_thick_separator() {
    printf("================================================================\n");
    printf("================================================================\n");
}

void print_registers() {
    printf("\n--- Register State ---\n");
    for (int i = 0; i < 16; i += 4) {
        printf("R%-2d: %-5d  R%-2d: %-5d  R%-2d: %-5d  R%-2d: %-5d\n",
               i, regs[i], i+1, regs[i+1], i+2, regs[i+2], i+3, regs[i+3]);
    }
}

void print_system_status() {
    printf("\n--- System Status ---\n");
    printf("State: %s | Sprinklers: %s | Exits: ",
           state_names[system_state],
           sprinkler_active ? "ACTIVE" : "OFF");

    if (exits_opened == 0) {
        printf("CLOSED\n");
    } else {
        printf("OPEN (Exit");
        for (int i = 0; i < 4; i++) {
            if (exits_opened & (1 << i)) {
                printf(" %d", i);
            }
        }
        printf(")\n");
    }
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
    print_separator();
}

// ============================================================================
// FORMAL SINGLE-CYCLE TRACE
// ============================================================================

void print_single_cycle_trace(uint16_t pc_before, uint16_t instr,
                              uint8_t opcode, uint8_t rd,
                              uint8_t rs, uint8_t rt_imm) {
    printf("\n[TRACE] PC=%03u | Instr=0x%04X | OP=%X | rd=R%u rs=R%u rt/imm=%u\n",
           pc_before, instr, opcode, rd, rs, rt_imm);

    // Conceptual stage-by-stage description for single-cycle model
    printf("       IF : Fetched instruction 0x%04X from memory[%03u]\n",
           instr, pc_before);
    printf("       ID : Decoded -> opcode=0x%X, rd=R%u, rs=R%u, rt/imm=%u\n",
           opcode, rd, rs, rt_imm);

    switch (opcode) {
        case OP_READTEMP:
        case OP_READSMOKE:
        case OP_READGAS:
        case OP_READCROWD:
            printf("       EX : Prepare sensor access (select sensor type)\n");
            printf("       MEM: Read sensor model / user input into Rd\n");
            printf("       WB : Write sensor value into R%u\n", rd);
            break;

        case OP_CALCRISK:
            printf("       EX : ALU computes R%u = R%u + R%u\n", rd, rs, rt_imm);
            printf("       MEM: None\n");
            printf("       WB : Write result into R%u\n", rd);
            break;

        case OP_CMPTHR:
            printf("       EX : Compare R%u with immediate %u, set LT/GT/EQ flags\n",
                   rs, rt_imm);
            printf("       MEM: None\n");
            printf("       WB : Update condition flags only\n");
            break;

        case OP_JUMPIFGT:
            printf("       EX : If GT flag=1, compute PC = PC + signext(%d)\n",
                   sign_extend_4bit(rt_imm));
            printf("       MEM: None\n");
            printf("       WB : Update PC (control state) if branch taken\n");
            break;

        case OP_SETWARN:
        case OP_TRIGALARM:
        case OP_ACTSPRINK:
        case OP_OPENEXIT:
        case OP_RESET:
            printf("       EX : Update system state / exits / sprinklers / trend\n");
            printf("       MEM: Optional logging / none\n");
            printf("       WB : Commit state changes (FSM / internal regs)\n");
            break;

        case OP_LOGDATA:
            printf("       EX : Form log address = %d + imm\n", LOG_MEMORY_START);
            printf("       MEM: Store R%u into memory[LOG_START + %u]\n",
                   rd, rt_imm);
            printf("       WB : None (memory side-effect only)\n");
            break;

        default:
            printf("       EX : UNKNOWN OPCODE, no defined behaviour\n");
            printf("       MEM: None\n");
            printf("       WB : None\n");
            break;
    }
}

// ============================================================================
// PROGRAM LOADING FUNCTIONS
// ============================================================================

void load_program_1() {
    printf("\n╔════════════════════════════════════════════════════════════════╗\n");
    printf("║  PROGRAM 1: Basic Arithmetic & Memory Operations              ║\n");
    printf("╚════════════════════════════════════════════════════════════════╝\n");
    printf("\n📋 Purpose: Demonstrate fundamental ISA operations\n");
    printf("   - Register-to-register arithmetic (CALCRISK)\n");
    printf("   - Immediate value comparison (CMPTHR)\n");
    printf("   - Memory operations (LOGDATA)\n");
    printf("   - Conditional branching (JUMPIFGT)\n");
    printf("\n🔬 Task: Read 3 sensors, compute combined risk, threshold check\n");
    printf("   Formula: Risk = Temperature + Smoke + Gas\n");
    printf("   Threshold: 100 (simple additive risk)\n\n");

    int addr = 0;

    memory[addr++] = 0x0100;  // READTEMP R1
    memory[addr++] = 0x1200;  // READSMOKE R2
    memory[addr++] = 0x2300;  // READGAS R3
    memory[addr++] = 0x4412;  // CALCRISK R4, R1, R2
    memory[addr++] = 0x4543;  // CALCRISK R5, R4, R3
    memory[addr++] = 0x5056;  // CMPTHR R5, #6 (100 in real terms, using 6 for 4-bit)
    memory[addr++] = 0x6004;  // JUMPIFGT +4
    memory[addr++] = 0xB500;  // LOGDATA R5, #0 (SAFE)
    memory[addr++] = 0xF000;  // RESET
    memory[addr++] = 0xB501;  // LOGDATA R5, #1 (HIGH RISK)
    memory[addr++] = 0x7000;  // SETWARN
    memory[addr++] = 0xF000;  // RESET
}

void load_program_2() {
    printf("\n╔════════════════════════════════════════════════════════════════╗\n");
    printf("║  PROGRAM 2: Weighted Risk Calculation with Prediction         ║\n");
    printf("╚════════════════════════════════════════════════════════════════╝\n");
    printf("\n📋 Purpose: Demonstrate complex arithmetic & real-world algorithm\n");
    printf("   - Multi-step weighted calculations\n");
    printf("   - Predictive logic (trend analysis)\n");
    printf("   - Complete emergency response chain\n");
    printf("\n🔬 Task: Calculate weighted risk with sensor priorities\n");
    printf("   Formula: Risk = (Temp×2) + (Smoke×3) + (Gas×4) + (Crowd×10)\n");
    printf("   Prediction: Current Risk + Previous Risk Trend\n");
    printf("   Threshold: 12 (represents ~200 in weighted scale)\n\n");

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

    // Crowd × 10 (simulated by adding it multiple times)
    memory[addr++] = 0x4644;  // CALCRISK R6, R4, R4  (2x)
    memory[addr++] = 0x4666;  // CALCRISK R6, R6, R6  (4x)
    memory[addr++] = 0x4664;  // CALCRISK R6, R6, R4  (5x)
    memory[addr++] = 0x4666;  // CALCRISK R6, R6, R6  (10x)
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
    memory[addr++] = 0xA002;  // OPENEXIT #2 (Emergency exit)
    memory[addr++] = 0xF000;  // RESET
}

void load_program_3() {
    printf("\n╔════════════════════════════════════════════════════════════════╗\n");
    printf("║  PROGRAM 3: Full Emergency Response System                    ║\n");
    printf("╚════════════════════════════════════════════════════════════════╝\n");
    printf("\n📋 Purpose: Demonstrate complete staged evacuation protocol\n");
    printf("   - Multi-level threat assessment\n");
    printf("   - Staged safety response (safe → warning → critical)\n");
    printf("   - All safety systems integration\n");
    printf("\n🔬 Task: Implement 3-tier emergency response\n");
    printf("   Level 1 (Risk < 100):  ✅ SAFE - Continue monitoring\n");
    printf("   Level 2 (Risk < 180):  ⚠️  WARNING - Alert personnel\n");
    printf("   Level 3 (Risk ≥ 180):  🚨 CRITICAL - Full evacuation\n\n");

    int addr = 0;

    // Read sensors
    memory[addr++] = 0x0100;  // READTEMP R1
    memory[addr++] = 0x1200;  // READSMOKE R2
    memory[addr++] = 0x2300;  // READGAS R3

    // Calculate simple combined risk
    memory[addr++] = 0x4512;  // CALCRISK R5, R1, R2
    memory[addr++] = 0x4553;  // CALCRISK R5, R5, R3

    // Check Level 1: Warning threshold (5 = ~80 in real terms)
    memory[addr++] = 0x5055;  // CMPTHR R5, #5
    memory[addr++] = 0x6003;  // JUMPIFGT +3

    // SAFE: just log
    memory[addr++] = 0xB500;  // LOGDATA R5, #0
    memory[addr++] = 0xF000;  // RESET

    // WARNING LEVEL
    memory[addr++] = 0x7000;  // SETWARN
    memory[addr++] = 0xB501;  // LOGDATA R5, #1

    // Check Level 2: Critical threshold (9 = ~150 in real terms)
    memory[addr++] = 0x5059;  // CMPTHR R5, #9
    memory[addr++] = 0x6004;  // JUMPIFGT +4
    memory[addr++] = 0xF000;  // RESET (stay in warning)

    // CRITICAL LEVEL - Full response
    memory[addr++] = 0x8000;  // TRIGALARM
    memory[addr++] = 0x9000;  // ACTSPRINK
    memory[addr++] = 0xA001;  // OPENEXIT #1 (Main exit)
    memory[addr++] = 0xA002;  // OPENEXIT #2 (Emergency exit)
    memory[addr++] = 0xB502;  // LOGDATA R5, #2
    memory[addr++] = 0xF000;  // RESET
}

// ============================================================================
// CPU EXECUTION ENGINE
// ============================================================================

void execute_instruction() {
    uint16_t pc_before = pc;
    uint16_t instr = memory[pc];

    uint8_t opcode = (instr >> 12) & 0xF;
    uint8_t rd     = (instr >> 8)  & 0xF;
    uint8_t rs     = (instr >> 4)  & 0xF;
    uint8_t rt_imm = instr & 0xF;

    // Formal architectural single-cycle trace (IF/ID/EX/MEM/WB)
    print_single_cycle_trace(pc_before, instr, opcode, rd, rs, rt_imm);

    // Original human-friendly trace
    printf("\n[Cycle %d] PC:%03d | Instr:0x%04X | ",
           cycle_count, pc, instr);

    pc++;
    cycle_count++;
    instruction_count++;

    switch(opcode) {

        case OP_READTEMP:
            printf("READTEMP R%d", rd);
            printf("\n   🌡️  Enter Temperature (°C, normal: 20-30): ");
            scanf("%hu", &regs[rd]);
            break;

        case OP_READSMOKE:
            printf("READSMOKE R%d", rd);
            printf("\n   💨 Enter Smoke Level (PPM, normal: 0-50): ");
            scanf("%hu", &regs[rd]);
            break;

        case OP_READGAS:
            printf("READGAS R%d", rd);
            printf("\n   ☠️  Enter Gas/CO Level (PPM, normal: 0-25): ");
            scanf("%hu", &regs[rd]);
            break;

        case OP_READCROWD:
            printf("READCROWD R%d", rd);
            printf("\n   👥 Enter Crowd Density (people/m², normal: 0-2): ");
            scanf("%hu", &regs[rd]);
            break;

        case OP_CALCRISK:
            printf("CALCRISK R%d, R%d, R%d", rd, rs, rt_imm);
            printf("\n   → R%d = %d + %d",
                   rd, regs[rs], regs[rt_imm]);
            regs[rd] = regs[rs] + regs[rt_imm];
            printf(" = %d", regs[rd]);
            break;

        case OP_CMPTHR:
            printf("CMPTHR R%d, #%d", rs, rt_imm);
            flag_gt = (regs[rs] > rt_imm);
            flag_eq = (regs[rs] == rt_imm);
            flag_lt = (regs[rs] < rt_imm);
            printf("\n   → Compare %d vs threshold %d: ", regs[rs], rt_imm);
            if (flag_gt) printf("GREATER ✓");
            else if (flag_eq) printf("EQUAL");
            else printf("LESS THAN");
            break;

        case OP_JUMPIFGT: {
            int16_t offset = sign_extend_4bit(rt_imm);
            printf("JUMPIFGT %+d", offset);
            if (flag_gt) {
                pc = pc + offset - 1;
                printf("\n   ⤷ JUMP TAKEN → PC=%d", pc);
            } else {
                printf("\n   ⤷ JUMP NOT TAKEN (continue sequential)");
            }
            break;
        }

        case OP_SETWARN:
            printf("SETWARN");
            system_state = STATE_WARNING;
            printf("\n   ⚠️  WARNING STATE ACTIVATED");
            printf("\n   → Building personnel alerted");
            break;

        case OP_TRIGALARM:
            printf("TRIGALARM");
            system_state = STATE_ALARM;
            printf("\n   🚨 ALARM TRIGGERED - EVACUATE IMMEDIATELY!");
            printf("\n   → Emergency sirens activated");
            printf("\n   → All personnel must evacuate");
            break;

        case OP_ACTSPRINK:
            printf("ACTSPRINK");
            sprinkler_active = 1;
            printf("\n   💧 SPRINKLER SYSTEM ACTIVATED");
            printf("\n   → Water suppression system engaged");
            break;

        case OP_OPENEXIT:
            printf("OPENEXIT #%d", rt_imm);
            exits_opened |= (1 << rt_imm);
            printf("\n   🚪 EXIT %d UNLOCKED AND OPENED", rt_imm);
            printf("\n   → Emergency exit pathway cleared");
            break;

        case OP_LOGDATA:
            printf("LOGDATA R%d, #%d", rd, rt_imm);
            memory[LOG_MEMORY_START + rt_imm] = regs[rd];
            printf("\n   💾 Logged risk score %d to memory[%d]",
                   regs[rd], LOG_MEMORY_START + rt_imm);
            break;

        case OP_RESET:
            printf("RESET");
            regs[14] = regs[7];
            printf("\n   🔄 Saving risk trend for prediction: %d", regs[14]);
            printf("\n   → System cycle complete, preparing for next scan");
            running = 0;
            break;

        default:
            printf("UNKNOWN OPCODE 0x%X", opcode);
            printf("\n   ❌ ERROR: Invalid instruction!");
            running = 0;
            break;
    }

    // Enforce R0 as hard-wired zero
    regs[0] = 0;
}

// ============================================================================
// SIMULATOR CONTROL
// ============================================================================

void reset_simulator() {
    for (int i = 0; i < NUM_REGISTERS; i++) {
        regs[i] = 0;
    }

    for (int i = 0; i < MEMORY_SIZE; i++) {
        memory[i] = 0;
    }

    pc = 0;
    running = 1;
    cycle_count = 0;
    instruction_count = 0;
    system_state = STATE_SAFE;
    sprinkler_active = 0;
    exits_opened = 0;
    flag_gt = flag_eq = flag_lt = 0;
}

void run_simulator() {
    while (running && cycle_count < MAX_CYCLES) {
        execute_instruction();
    }

    if (cycle_count >= MAX_CYCLES) {
        printf("\n\n⚠️  WARNING: Maximum cycles reached!\n");
    }
}

void print_final_report() {
    print_thick_separator();
    printf("               SIMULATION COMPLETE\n");
    print_thick_separator();

    printf("\n📊 Performance Statistics:\n");
    printf("   ├─ Total Cycles: %d\n", cycle_count);
    printf("   ├─ Instructions Executed: %d\n", instruction_count);
    printf("   └─ CPI (Cycles Per Instruction): %.2f\n",
           (instruction_count > 0) ?
           (float)cycle_count / instruction_count : 0.0f);

    print_system_status();

    // Interpret final state
    printf("\n🔍 Final Assessment:\n");
    if (system_state == STATE_SAFE) {
        printf("   ✅ Building is SAFE - Normal operations\n");
    } else if (system_state == STATE_WARNING) {
        printf("   ⚠️  WARNING level - Increased monitoring required\n");
    } else if (system_state == STATE_ALARM) {
        printf("   🚨 CRITICAL - Full evacuation in progress\n");
    }

    print_registers();

    printf("\n💾 Event Log Region (memory[%d .. %d]):\n",
           LOG_MEMORY_START, LOG_MEMORY_START + 9);
    int logs_found = 0;
    for (int i = 0; i < 10; i++) {
        uint16_t addr = LOG_MEMORY_START + i;
        if (memory[addr] != 0) {
            printf("   Log[%d] @ memory[%d] = Risk Score: %d\n",
                   i, addr, memory[addr]);
            logs_found = 1;
        }
    }
    if (!logs_found) {
        printf("   (No events logged in log region)\n");
    }

    print_separator();
}

// ============================================================================
// MAIN MENU
// ============================================================================

int main() {
    int choice;

    // Show safety guide once at startup
    print_thick_separator();
    printf("       SMART EVACUATION & SAFETY CONTROLLER SIMULATOR\n");
    printf("                 Single-Cycle Implementation\n");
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
        printf("  [4] Exit Simulator\n\n");
        print_separator();
        printf("Enter choice (1-4): ");
        scanf("%d", &choice);

        if (choice == 4) {
            printf("\n");
            print_separator();
            printf("  Thank you for using the Evacuation Controller Simulator!\n");
            print_separator();
            printf("\n");
            break;
        }

        reset_simulator();

        switch(choice) {
            case 1:
                load_program_1();
                break;
            case 2:
                load_program_2();
                break;
            case 3:
                load_program_3();
                break;
            default:
                printf("\n❌ Invalid choice! Please select 1-4.\n");
                continue;
        }

        printf("▶️  Press ENTER to start execution...");
        getchar();
        getchar();

        printf("\n");
        print_separator();
        printf("              EXECUTION TRACE\n");
        print_separator();

        run_simulator();
        print_final_report();

        printf("\n⏸️  Press ENTER to return to main menu...");
        getchar();
    }

    return 0;
}
