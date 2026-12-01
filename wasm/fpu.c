/* SPDX-License-Identifier: MIT */
#include "m68kcpu.h"
#include "softfloat.h"

/* Motorola M68000 Programmer's Reference Manual, sections 1.6, 3.6 and 5.
 * The Linux console enables this subset for static ACK executables. */
enum {
    FP_NEGATIVE = 1u << 27,
    FP_ZERO = 1u << 26,
    FP_INFINITY = 1u << 25,
    FP_NAN = 1u << 24,
    FP_CONDITION = 15u << 24
};

extern void bw68k_fpu_fault(uint32_t pc, uint16_t opcode, uint16_t extension);

static bool is_nan(extFloat80_t value)
{
    return (value.signExp & 0x7fff) == 0x7fff && (value.signif << 1) != 0;
}

static unsigned classify(extFloat80_t value)
{
    unsigned condition = value.signExp & 0x8000 ? FP_NEGATIVE : 0;
    if ((value.signExp & 0x7fff) == 0x7fff)
        return condition | (is_nan(value) ? FP_NAN : FP_INFINITY);
    return condition | (value.signif == 0 ? FP_ZERO : 0);
}

static void set_condition(unsigned condition)
{
    REG_FPSR = (REG_FPSR & ~FP_CONDITION) | condition;
}

static void set_exceptions(void)
{
    unsigned flags = softfloat_exceptionFlags;
    unsigned current = 0, accrued = 0;
    if (flags & softfloat_flag_invalid)   { current |= 0x2000; accrued |= 0x80; }
    if (flags & softfloat_flag_overflow)  { current |= 0x1000; accrued |= 0x40; }
    if (flags & softfloat_flag_underflow) { current |= 0x0800; accrued |= 0x20; }
    if (flags & softfloat_flag_infinite)  { current |= 0x0400; accrued |= 0x10; }
    if (flags & softfloat_flag_inexact)   { current |= 0x0200; accrued |= 0x08; }
    REG_FPSR = (REG_FPSR & ~0xff00u) | current | accrued;
}

static bool branch_condition(unsigned condition)
{
    const unsigned cc = REG_FPSR;
    const bool n = (cc & FP_NEGATIVE) != 0;
    const bool z = (cc & FP_ZERO) != 0;
    const bool u = (cc & FP_NAN) != 0;
    const bool g = !u && !z && !n;
    const bool l = !u && !z && n;
    const bool conditions[] = {
        false, z, g, g || z, l, l || z, !u && !z, !u,
        u, u || z, u || g, u || g || z, u || l, u || l || z, !z, true
    };
    return conditions[condition & 15];
}

static bool fp_branch(void)
{
    const unsigned condition = REG_IR & 63;
    if (condition >= 32) return false;
    const bool wide = (REG_IR & 0x40) != 0;
    const uint32_t base = REG_PC;
    const uint32_t offset = wide ? OPER_I_32() : MAKE_INT_16(OPER_I_16());
    if ((condition & 16) && (REG_FPSR & FP_NAN)) REG_FPSR |= 0x8080;
    if (branch_condition(condition)) {
        m68ki_trace_t0();
        m68ki_branch_32(base + offset - REG_PC);
    }
    USE_CYCLES(7);
    return true;
}

/* Data-register and immediate forms are handled by callers. */
static bool memory_address(unsigned width, bool writing, uint32_t *address)
{
    const unsigned mode = (REG_IR >> 3) & 7;
    const unsigned reg = REG_IR & 7;
    switch (mode) {
    case 2: *address = REG_A[reg]; return true;
    case 3: *address = REG_A[reg]; REG_A[reg] += width; return true;
    case 4: REG_A[reg] -= width; *address = REG_A[reg]; return true;
    case 5: *address = EA_AY_DI_32(); return true;
    case 6: *address = EA_AY_IX_32(); return true;
    case 7:
        switch (reg) {
        case 0: *address = EA_AW_32(); return true;
        case 1: *address = EA_AL_32(); return true;
        case 2: if (!writing) { *address = EA_PCDI_32(); return true; } break;
        case 3: if (!writing) { *address = EA_PCIX_32(); return true; } break;
        }
    }
    return false;
}

static uint32_t read_operand_word(uint32_t address)
{
    const unsigned mode = REG_IR & 63;
    return mode == 0x3a || mode == 0x3b ? m68ki_read_pcrel_32(address) : m68ki_read_32(address);
}

static bool read_value(unsigned format, extFloat80_t *value)
{
    bool immediate = (REG_IR & 63) == 0x3c;
    uint32_t address;
    if (format == 0) {
        uint32_t bits;
        if ((REG_IR & 0x38) == 0) bits = REG_D[REG_IR & 7];
        else if (immediate) bits = OPER_I_32();
        else {
            if (!memory_address(4, false, &address)) return false;
            bits = read_operand_word(address);
        }
        *value = i32_to_extF80(MAKE_INT_32(bits));
        return true;
    }
    if (format == 5) {
        uint32_t high, low;
        if (immediate) {
            high = OPER_I_32();
            low = OPER_I_32();
        } else {
            if (!memory_address(8, false, &address)) return false;
            high = read_operand_word(address);
            low = read_operand_word(address + 4);
        }
        *value = f64_to_extF80((float64_t){((uint64_t)high << 32) | low});
        return true;
    }
    return false;
}

static bool store_value(unsigned format, extFloat80_t value)
{
    uint32_t address;
    if (format == 0) {
        const bool direct = (REG_IR & 0x38) == 0;
        if (!direct && !memory_address(4, true, &address)) return false;
        int_fast32_t converted = extF80_to_i32(value, softfloat_roundingMode, true);
        /* Motorola returns a signed saturated magnitude on overflow. */
        if (softfloat_exceptionFlags & softfloat_flag_invalid)
            converted = value.signExp & 0x8000 ? INT32_MIN : INT32_MAX;
        if (direct) REG_D[REG_IR & 7] = (uint32_t)converted;
        else m68ki_write_32(address, (uint32_t)converted);
        return true;
    }
    if (format == 5 && memory_address(8, true, &address)) {
        uint64_t bits = extF80_to_f64(value).v;
        m68ki_write_32(address, (uint32_t)(bits >> 32));
        m68ki_write_32(address + 4, (uint32_t)bits);
        return true;
    }
    return false;
}

static bool move_control(uint16_t extension)
{
    if ((REG_IR & 0x38) != 0 || (extension & 0x3ff) != 0) return false;
    uint32_t *control;
    switch ((extension >> 10) & 7) {
    case 1: control = &REG_FPIAR; break;
    case 2: control = &REG_FPSR; break;
    case 4: control = &REG_FPCR; break;
    default: return false;
    }
    uint32_t *data = &REG_D[REG_IR & 7];
    if (extension & 0x2000) *data = *control;
    else {
        /* Enabled FP exceptions require exception-frame emulation. */
        if (control == &REG_FPCR && ((*data & ~0xf0u) != 0 || (*data & 0xc0) == 0xc0)) return false;
        *control = *data;
    }
    return true;
}

static extFloat80_t exponent_or_mantissa(extFloat80_t source, bool exponent)
{
    unsigned exp = source.signExp & 0x7fff;
    if (exp == 0x7fff) {
        if (!is_nan(source)) {
            source.signif = UINT64_C(0xc000000000000000);
            softfloat_raiseFlags(softfloat_flag_invalid);
        } else if (extF80_isSignalingNaN(source)) {
            source.signif |= UINT64_C(0x4000000000000000);
            softfloat_raiseFlags(softfloat_flag_invalid);
        }
        return source;
    }
    if (source.signif == 0) return source;
    int power = (int)exp - 0x3fff;
    if (exp == 0) {
        ++power;
        while ((source.signif >> 63) == 0) {
            source.signif <<= 1;
            --power;
        }
    }
    if (exponent) return i32_to_extF80(power);
    source.signExp = (source.signExp & 0x8000) | 0x3fff;
    return source;
}

static bool fp_operation(uint16_t extension)
{
    const unsigned operation = extension & 0x7f;
    const unsigned src = (extension >> 10) & 7, dst = (extension >> 7) & 7;
    const bool from_memory = (extension & 0x4000) != 0;
    extFloat80_t source = REG_FP[src], result;
    if (from_memory) {
        if (!read_value(src, &source)) return false;
    } else if (REG_IR & 63) return false;

    switch (operation) {
    case 0x00: result = source; break; /* FMOVE */
    case 0x03: result = extF80_roundToInt(source, softfloat_round_minMag, true); break;
    case 0x1a: result = source; result.signExp ^= 0x8000; break; /* FNEG */
    case 0x1e: result = exponent_or_mantissa(source, true); break;
    case 0x1f: result = exponent_or_mantissa(source, false); break;
    case 0x20: result = extF80_div(REG_FP[dst], source); break;
    case 0x22: result = extF80_add(REG_FP[dst], source); break;
    case 0x23: result = extF80_mul(REG_FP[dst], source); break;
    case 0x28: result = extF80_sub(REG_FP[dst], source); break;
    case 0x38: { /* FCMP */
        extFloat80_t destination = REG_FP[dst];
        unsigned comparison = 0;
        if (is_nan(destination) || is_nan(source)) {
            comparison = FP_NAN;
            if (extF80_isSignalingNaN(destination) || extF80_isSignalingNaN(source))
                softfloat_raiseFlags(softfloat_flag_invalid);
        } else if (extF80_eq(destination, source)) comparison = FP_ZERO;
        else if (extF80_lt(destination, source)) comparison = FP_NEGATIVE;
        set_condition(comparison);
        return true;
    }
    default: return false;
    }
    REG_FP[dst] = result;
    set_condition(classify(result));
    return true;
}

void bw68k_fpu_op(void)
{
    if (REG_IR & 0x80) {
        if (!fp_branch()) bw68k_fpu_fault(REG_PPC, REG_IR, 0);
        return;
    }
    if (REG_IR & 0x40) {
        bw68k_fpu_fault(REG_PPC, REG_IR, 0);
        return;
    }

    const uint16_t extension = OPER_I_16();
    const unsigned group = extension >> 13;
    if (group == 4 || group == 5) {
        if (!move_control(extension)) bw68k_fpu_fault(REG_PPC, REG_IR, extension);
        USE_CYCLES(10);
        return;
    }

    static const unsigned precision[] = {80, 32, 64, 80};
    softfloat_roundingMode = (REG_FPCR >> 4) & 3;
    extF80_roundingPrecision = precision[(REG_FPCR >> 6) & 3];
    softfloat_exceptionFlags = 0;
    const bool supported = group == 3 ? store_value((extension >> 10) & 7, REG_FP[(extension >> 7) & 7]) :
                           (group == 0 || group == 2) && fp_operation(extension);
    if (!supported) {
        bw68k_fpu_fault(REG_PPC, REG_IR, extension);
        return;
    }
    REG_FPIAR = REG_PPC;
    set_exceptions();
    USE_CYCLES(8);
}
