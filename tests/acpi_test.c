#include "acpi.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t r[36], x[52], a[76], f[196], d[48];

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


typedef struct {
    uint16_t port_a, port_b;
    uint16_t pm1a, pm1b;
    uint16_t written_a, written_b;
    uint16_t fail_read_port, fail_write_port;
    uint16_t smi_port;
    uint8_t smi_command;
    unsigned reads, relax_calls;
    unsigned enable_after_reads;
    int smi_writes;
} acpi_mock_t;

static int mock_read16(void *context, uint16_t port, uint16_t *value) {
    acpi_mock_t *m = (acpi_mock_t *)context;
    if (!m || !value || port == m->fail_read_port) return 0;
    ++m->reads;
    if (port == m->port_a) {
        if (m->smi_writes && m->enable_after_reads &&
            m->reads >= m->enable_after_reads)
            m->pm1a |= 1u;
        *value = m->pm1a;
        return 1;
    }
    if (port == m->port_b) {
        *value = m->pm1b;
        return 1;
    }
    return 0;
}
static int mock_write16(void *context, uint16_t port, uint16_t value) {
    acpi_mock_t *m = (acpi_mock_t *)context;
    if (!m || port == m->fail_write_port) return 0;
    if (port == m->port_a) {
        m->written_a = value;
        m->pm1a = value;
        return 1;
    }
    if (port == m->port_b) {
        m->written_b = value;
        m->pm1b = value;
        return 1;
    }
    return 0;
}
static int mock_write8(void *context, uint16_t port, uint8_t value) {
    acpi_mock_t *m = (acpi_mock_t *)context;
    if (!m || port != m->smi_port || value != m->smi_command) return 0;
    ++m->smi_writes;
    return 1;
}
static void mock_relax(void *context) {
    acpi_mock_t *m = (acpi_mock_t *)context;
    if (m) ++m->relax_calls;
}

static void test_soft_off_request(void) {
    edi_acpi_power_info_t power = {
        .pm1a_control_port = 0x0404u,
        .pm1b_control_port = 0x0408u,
        .smi_command_port = 0x00B2u,
        .acpi_enable_command = 0xA1u,
        .pm1_control_length = 2u,
        .sleep_type_a = 5u,
        .sleep_type_b = 3u,
        .has_s5 = 1
    };
    acpi_mock_t mock = {
        .port_a = 0x0404u, .port_b = 0x0408u,
        .pm1a = 0x8001u, .pm1b = 0x4001u,
        .smi_port = 0x00B2u, .smi_command = 0xA1u
    };
    edi_acpi_io_t io = {
        .context = &mock, .read16 = mock_read16,
        .write16 = mock_write16, .write8 = mock_write8,
        .relax = mock_relax
    };

    assert(edi_acpi_request_soft_off(&power, &io, 8u));
    assert(mock.written_a == (uint16_t)((0x8001u & ~0x1C00u) |
                                        (5u << 10) | (1u << 13)));
    assert(mock.written_b == (uint16_t)((0x4001u & ~0x1C00u) |
                                        (3u << 10) | (1u << 13)));
    assert(mock.smi_writes == 0);

    /* If SCI_EN is clear, issue ACPI_ENABLE and poll only the bounded count. */
    memset(&mock, 0, sizeof(mock));
    mock.port_a = 0x0404u; mock.port_b = 0x0408u;
    mock.pm1a = 0x8000u; mock.pm1b = 0x2000u;
    mock.smi_port = 0x00B2u; mock.smi_command = 0xA1u;
    mock.enable_after_reads = 2u;
    assert(edi_acpi_request_soft_off(&power, &io, 8u));
    assert(mock.smi_writes == 1);
    assert(mock.written_a & (1u << 13));
    assert(mock.written_b & (1u << 13));

    /* A firmware that never sets SCI_EN must time out without PM1 writes. */
    memset(&mock, 0, sizeof(mock));
    mock.port_a = 0x0404u; mock.port_b = 0x0408u;
    mock.smi_port = 0x00B2u; mock.smi_command = 0xA1u;
    assert(!edi_acpi_request_soft_off(&power, &io, 3u));
    assert(mock.smi_writes == 1);
    assert(mock.relax_calls == 3u);
    assert(mock.written_a == 0u && mock.written_b == 0u);

    /* Missing ACPI_ENABLE metadata cannot be bypassed when SCI_EN is clear. */
    memset(&mock, 0, sizeof(mock));
    mock.port_a = 0x0404u; mock.port_b = 0x0408u;
    power.smi_command_port = 0u;
    assert(!edi_acpi_request_soft_off(&power, &io, 3u));
    power.smi_command_port = 0x00B2u;

    /* Invalid metadata and failed I/O callbacks never report success. */
    edi_acpi_power_info_t invalid = power;
    invalid.has_s5 = 0;
    assert(!edi_acpi_request_soft_off(&invalid, &io, 3u));
    invalid = power; invalid.pm1a_control_port = 0u;
    assert(!edi_acpi_request_soft_off(&invalid, &io, 3u));
    invalid = power; invalid.pm1_control_length = 1u;
    assert(!edi_acpi_request_soft_off(&invalid, &io, 3u));

    memset(&mock, 0, sizeof(mock));
    mock.port_a = 0x0404u; mock.port_b = 0x0408u;
    mock.pm1a = 1u; mock.pm1b = 1u;
    mock.fail_write_port = 0x0408u;
    assert(!edi_acpi_request_soft_off(&power, &io, 3u));
    assert(mock.written_a == 0u);

    memset(&mock, 0, sizeof(mock));
    mock.port_a = 0x0404u; mock.port_b = 0x0408u;
    mock.pm1a = 1u; mock.pm1b = 1u;
    mock.fail_read_port = 0x0404u;
    assert(!edi_acpi_request_soft_off(&power, &io, 3u));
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

    /* An extended PM1a GAS block supersedes legacy addresses. Since this
       implementation does not support GAS access, it must not use legacy
       ports as a fallback when firmware advertises an extended register. */
    p64(f + 176u, 0xFED00000u);
    fix(f, sizeof(f));
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(z.power.has_s5);
    assert(z.power.pm1a_control_port == 0u);
    assert(z.power.pm1b_control_port == 0u);
    assert(z.power.pm1_control_length == 0u);

    /* An extended PM1b GAS block also supersedes both legacy control ports. */
    make_tables();
    p64(f + 188u, 0xFED01000u);
    fix(f, sizeof(f));
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(z.power.has_s5);
    assert(z.power.pm1a_control_port == 0u);
    assert(z.power.pm1b_control_port == 0u);
    assert(z.power.pm1_control_length == 0u);
    make_tables();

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

    /* A valid FADT still exposes S5 even when the optional MADT is absent. */
    make_tables();
    hdr(x, "XSDT", 44u);
    p64(x + 36u, 0x3000u);
    fix(x, 44u);
    assert(edi_acpi_discover(r, map, 0, &z));
    assert(z.has_fadt && !z.has_madt && z.power.has_s5);
    make_tables();

    r[8u]++;
    assert(!edi_acpi_discover(r, map, 0, &z));
    test_soft_off_request();
    puts("ACPI discovery, _S5_, and soft-off request tests passed");
    return 0;
}
