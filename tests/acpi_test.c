#include "acpi.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t r[36], x[52], a[76], f[148], d[48];

static void p32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void p64(uint8_t *p, uint64_t v) {
    p32(p, (uint32_t)v); p32(p + 4, (uint32_t)(v >> 32));
}
static void fix(uint8_t *p, size_t n) {
    uint8_t sum = 0;
    p[9] = 0;
    for (size_t i = 0; i < n; ++i) sum = (uint8_t)(sum + p[i]);
    p[9] = (uint8_t)(0u - sum);
}
static void hdr(uint8_t *p, const char *sig, size_t n) {
    memset(p, 0, n);
    memcpy(p, sig, 4);
    p32(p + 4, (uint32_t)n);
}
static const void *map(void *ctx, uint64_t pa, size_t n) {
    (void)ctx;
    if (pa == 0x1000u && n <= sizeof(x)) return x;
    if (pa == 0x2000u && n <= sizeof(a)) return a;
    if (pa == 0x3000u && n <= sizeof(f)) return f;
    if (pa == 0x4000u && n <= sizeof(d)) return d;
    return 0;
}
static void make_tables(void) {
    static const uint8_t aml[] = {
        0x08u, '_', 'S', '5', '_', 0x12u, 0x06u,
        0x02u, 0x0Au, 0x05u, 0x0Au, 0x05u
    };
    hdr(x, "XSDT", sizeof(x));
    p64(x + 36u, 0x2000u);
    p64(x + 44u, 0x3000u);
    fix(x, sizeof(x));

    hdr(a, "APIC", 74u);
    p32(a + 36u, 0xFEE00000u);
    p32(a + 40u, 1u);
    size_t o = 44u;
    a[o] = 0u; a[o + 1u] = 8u; a[o + 3u] = 7u;
    p32(a + o + 4u, 1u);
    o += 8u;
    a[o] = 1u; a[o + 1u] = 12u; a[o + 2u] = 2u;
    p32(a + o + 4u, 0xFEC00000u);
    o += 12u;
    a[o] = 2u; a[o + 1u] = 10u; a[o + 3u] = 0u;
    p32(a + o + 4u, 2u);
    fix(a, 74u);

    hdr(f, "FACP", sizeof(f));
    p32(f + 40u, 0x4000u);       /* Legacy DSDT pointer. */
    p32(f + 48u, 0x00B2u);       /* SMI command port. */
    f[52u] = 0xA1u;              /* ACPI_ENABLE command. */
    p32(f + 64u, 0x0404u);       /* PM1a control I/O port. */
    p32(f + 68u, 0x0408u);       /* PM1b control I/O port. */
    f[89u] = 2u;                 /* PM1 control register width in bytes. */
    p64(f + 140u, 0x4000u);      /* Extended DSDT pointer. */
    fix(f, sizeof(f));

    hdr(d, "DSDT", sizeof(d));
    memcpy(d + 36u, aml, sizeof(aml));
    fix(d, sizeof(d));

    memset(r, 0, sizeof(r));
    memcpy(r, "RSD PTR ", 8u);
    r[15u] = 2u;
    p32(r + 20u, 36u);
    p64(r + 24u, 0x1000u);
    uint8_t sum = 0u;
    for (size_t i = 0; i < 20u; ++i) sum = (uint8_t)(sum + r[i]);
    r[8u] = (uint8_t)(0u - sum);
    sum = 0u;
    for (size_t i = 0; i < sizeof(r); ++i) sum = (uint8_t)(sum + r[i]);
    r[32u] = (uint8_t)(r[32u] - sum);
}

static void test_s5_parser(void) {
    uint8_t sa = 0xFFu, sb = 0xFFu;
    uint8_t aml[] = {
        0x08u, '_', 'S', '5', '_', 0x12u, 0x06u,
        0x02u, 0x0Au, 0x05u, 0x0Au, 0x05u
    };
    assert(edi_acpi_parse_s5(aml, sizeof(aml), &sa, &sb));
    assert(sa == 5u && sb == 5u);

    uint8_t rooted[] = {
        0x08u, 0x5Cu, '_', 'S', '5', '_', 0x12u, 0x05u,
        0x02u, 0x0Au, 0x03u, 0x01u
    };
    assert(edi_acpi_parse_s5(rooted, sizeof(rooted), &sa, &sb));
    assert(sa == 3u && sb == 1u);

    uint8_t word_types[] = {
        0x08u, '_', 'S', '5', '_', 0x12u, 0x06u,
        0x02u, 0x0Bu, 0x04u, 0x00u, 0x00u
    };
    assert(edi_acpi_parse_s5(word_types, sizeof(word_types), &sa, &sb));
    assert(sa == 4u && sb == 0u);

    uint8_t bad_length[] = {
        0x08u, '_', 'S', '5', '_', 0x12u, 0x7Fu,
        0x02u, 0x0Au, 0x05u, 0x0Au, 0x05u
    };
    assert(!edi_acpi_parse_s5(bad_length, sizeof(bad_length), &sa, &sb));

    uint8_t bad_integer[] = {
        0x08u, '_', 'S', '5', '_', 0x12u, 0x06u,
        0x02u, 0xFFu, 0x05u, 0x0Au, 0x05u
    };
    assert(!edi_acpi_parse_s5(bad_integer, sizeof(bad_integer), &sa, &sb));

    uint8_t invalid_type[] = {
        0x08u, '_', 'S', '5', '_', 0x12u, 0x06u,
        0x02u, 0x0Au, 0x08u, 0x0Au, 0x05u
    };
    assert(!edi_acpi_parse_s5(invalid_type, sizeof(invalid_type), &sa, &sb));
    assert(!edi_acpi_parse_s5(aml, sizeof(aml), 0, &sb));
    assert(!edi_acpi_parse_s5(0, sizeof(aml), &sa, &sb));
}

int main(void) {
    make_tables();
    edi_acpi_info_t z;
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(z.used_xsdt && z.has_fadt);
    assert(z.local_apic_address == 0xFEE00000u);
    assert(z.cpu_count == 1u && z.cpu_apic_ids[0] == 7u);
    assert(z.ioapic_count == 1u && z.ioapics[0].address == 0xFEC00000u);
    assert(z.override_count == 1u && z.overrides[0].bus == 0u &&
           z.overrides[0].source == 0u && z.overrides[0].gsi == 2u);
    assert(z.power.has_s5);
    assert(z.power.sleep_type_a == 5u && z.power.sleep_type_b == 5u);
    assert(z.power.pm1a_control_port == 0x0404u);
    assert(z.power.pm1b_control_port == 0x0408u);
    assert(z.power.pm1_control_length == 2u);
    assert(z.power.smi_command_port == 0x00B2u);
    assert(z.power.acpi_enable_command == 0xA1u);

    test_s5_parser();

    /* A short FADT may describe _S5_, but cannot authorize PM1 I/O. */
    p32(f + 4u, 88u);
    fix(f, 88u);
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(z.power.has_s5);
    assert(z.power.pm1a_control_port == 0u);
    make_tables();

    /* Reject an out-of-range legacy PM1a I/O port. */
    p32(f + 64u, 0x10000u);
    fix(f, sizeof(f));
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(z.power.has_s5);
    assert(z.power.pm1a_control_port == 0u);
    make_tables();

    /* Prefer X_DSDT, then safely fall back to the legacy DSDT address. */
    p64(f + 140u, 0u);
    fix(f, sizeof(f));
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(z.power.has_s5);
    make_tables();

    /* Missing DSDT means no S5 capability is exposed. */
    p64(f + 140u, 0u);
    p32(f + 40u, 0u);
    fix(f, sizeof(f));
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(!z.power.has_s5);

    r[8u]++;
    assert(!edi_acpi_discover(r, map, 0, &z));
    puts("ACPI discovery and FADT/_S5_ tests passed");
    return 0;
}
