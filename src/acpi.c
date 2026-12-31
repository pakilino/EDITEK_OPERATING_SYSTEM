#include "acpi.h"
static void bytes_zero(void *p,size_t n){uint8_t*b=p;for(size_t i=0;i<n;i++)b[i]=0;}
static int bytes_equal(const void*a,const void*b,size_t n){const uint8_t*x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return 0;return 1;}
#define MAX_TABLE (1024u*1024u)
typedef struct __attribute__((packed)){char sig[4];uint32_t len;uint8_t rev,check;uint8_t rest[26];}sdt_t;
static uint32_t u32(const uint8_t*p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t u64(const uint8_t*p){return (uint64_t)u32(p)|(uint64_t)u32(p+4)<<32;}
static int sum(const uint8_t*p,size_t n){uint8_t s=0;for(size_t i=0;i<n;i++)s=(uint8_t)(s+p[i]);return s==0;}
static const sdt_t*get(edi_acpi_map_fn m,void*x,uint64_t pa,const char*sig){const sdt_t*t=m(x,pa,sizeof(sdt_t));if(!t||t->len<sizeof(*t)||t->len>MAX_TABLE)return 0;t=m(x,pa,t->len);return t&&bytes_equal(t->sig,sig,4)&&sum((const uint8_t*)t,t->len)?t:0;}
int edi_acpi_discover(const void*vp,edi_acpi_map_fn map,void*ctx,edi_acpi_info_t*out){
 if(!vp||!map||!out)return 0;bytes_zero(out,sizeof(*out));const uint8_t*r=vp;
 if(!bytes_equal(r,"RSD PTR ",8)||!sum(r,20))return 0;uint64_t root=u32(r+16);int wide=0;
 if(r[15]>=2){uint32_t n=u32(r+20);if(n<36||n>4096||!sum(r,n))return 0;if(u64(r+24)){root=u64(r+24);wide=1;}}
 const sdt_t*rt=get(map,ctx,root,wide?"XSDT":"RSDT");if(!rt)return 0;out->used_xsdt=wide;
 size_t w=wide?8:4,bytes=rt->len-sizeof(*rt);if(bytes%w)return 0;const uint8_t*e=(const uint8_t*)rt+sizeof(*rt);
 const sdt_t *fadt=0;
 for(size_t i=0;i<bytes/w;i++){uint64_t pa=wide?u64(e+i*w):u32(e+i*w);const sdt_t*t=get(map,ctx,pa,"FACP");if(t){out->has_fadt=1;if(!fadt)fadt=t;continue;}t=get(map,ctx,pa,"APIC");if(!t)continue;if(t->len<sizeof(*t)+8)return 0;const uint8_t*p=(const uint8_t*)t+sizeof(*t);out->local_apic_address=u32(p);out->lapic_flags=u32(p+4);size_t o=sizeof(*t)+8;
 while(o<t->len){if(t->len-o<2)return 0;const uint8_t*q=(const uint8_t*)t+o;uint8_t n=q[1];if(n<2||n>t->len-o)return 0;
 if(q[0]==0&&n>=8&&(u32(q+4)&1)&&out->cpu_count<EDI_ACPI_MAX_CPUS)out->cpu_apic_ids[out->cpu_count++]=q[3];
 else if(q[0]==1&&n>=12&&out->ioapic_count<EDI_ACPI_MAX_IOAPICS){size_t z=out->ioapic_count++;out->ioapics[z].id=q[2];out->ioapics[z].address=u32(q+4);out->ioapics[z].gsi_base=u32(q+8);}
 else if(q[0]==2&&n>=10&&out->override_count<EDI_ACPI_MAX_OVERRIDES){size_t z=out->override_count++;out->overrides[z].bus=q[2];out->overrides[z].source=q[3];out->overrides[z].gsi=u32(q+4);out->overrides[z].flags=(uint16_t)q[8]|(uint16_t)q[9]<<8;}
 else if(q[0]==5&&n>=12)out->local_apic_address=u64(q+4);o+=n;}out->has_madt=1;}
 if(fadt) {
  const uint8_t *p=(const uint8_t *)fadt;
  size_t n=fadt->len;
  uint64_t dsdt_pa=0;
  if(n>=148u) dsdt_pa=u64(p+140u);
  if(!dsdt_pa&&n>=44u) dsdt_pa=u32(p+40u);

  if(n>=90u) {
   uint32_t pm1a=u32(p+64u), pm1b=u32(p+68u);
   uint8_t control_length=p[89u];
   /* Extended PM1 GAS registers take precedence over the legacy blocks.
      This driver only implements legacy System-I/O ports, so do not fall
      back to possibly stale legacy addresses when an extended block exists. */
   int extended_pm1_present =
       (n>=184u && u64(p+176u)!=0u) ||
       (n>=196u && u64(p+188u)!=0u);
   if(!extended_pm1_present) {
    if(control_length>=2u&&pm1a>0u&&pm1a<=0xFFFFu)
     out->power.pm1a_control_port=(uint16_t)pm1a;
    if(control_length>=2u&&pm1b>0u&&pm1b<=0xFFFFu)
     out->power.pm1b_control_port=(uint16_t)pm1b;
    out->power.pm1_control_length=control_length;
   }
  }
  if(n>=53u) {
   uint32_t smi=u32(p+48u);
   if(smi>0u&&smi<=0xFFFFu)
    out->power.smi_command_port=(uint16_t)smi;
   out->power.acpi_enable_command=p[52u];
  }
  if(dsdt_pa) {
   const sdt_t *dsdt=get(map,ctx,dsdt_pa,"DSDT");
   if(dsdt&&dsdt->len>sizeof(*dsdt)) {
    uint8_t type_a=0,type_b=0;
    const uint8_t *aml=(const uint8_t *)dsdt+sizeof(*dsdt);
    size_t aml_length=dsdt->len-sizeof(*dsdt);
    if(edi_acpi_parse_s5(aml,aml_length,&type_a,&type_b)) {
     out->power.sleep_type_a=type_a;
     out->power.sleep_type_b=type_b;
     out->power.has_s5=1;
    }
   }
  }
 }
 return out->has_madt || out->has_fadt;
}

/*
 * Decode a bounded AML PkgLength. The encoded length includes the bytes used
 * by PkgLength itself, as required by the AML package encoding.
 */
static int aml_package_length(const uint8_t *aml, size_t length,
                              size_t offset, size_t *value,
                              size_t *encoded) {
    if (!aml || !value || !encoded || offset >= length) return 0;
    uint8_t lead = aml[offset];
    size_t follow = (size_t)(lead >> 6);
    if (follow > 3u || follow > length - offset - 1u) return 0;

    size_t result = follow ? (size_t)(lead & 0x0Fu)
                           : (size_t)(lead & 0x3Fu);
    for (size_t i = 0; i < follow; ++i)
        result |= (size_t)aml[offset + 1u + i] << (4u + 8u * i);

    *value = result;
    *encoded = follow + 1u;
    return result >= *encoded + 1u;
}

static int aml_integer(const uint8_t *aml, size_t end, size_t *offset,
                       uint64_t *value) {
    if (!aml || !offset || !value || *offset >= end) return 0;
    uint8_t opcode = aml[(*offset)++];
    if (opcode == 0x00u) { *value = 0u; return 1; } /* ZeroOp */
    if (opcode == 0x01u) { *value = 1u; return 1; } /* OneOp */

    size_t bytes = 0u;
    if (opcode == 0x0Au) bytes = 1u;       /* BytePrefix */
    else if (opcode == 0x0Bu) bytes = 2u;  /* WordPrefix */
    else if (opcode == 0x0Cu) bytes = 4u;  /* DWordPrefix */
    else if (opcode == 0x0Eu) bytes = 8u;  /* QWordPrefix */
    else return 0;
    if (bytes > end - *offset) return 0;

    uint64_t result = 0u;
    for (size_t i = 0; i < bytes; ++i)
        result |= (uint64_t)aml[*offset + i] << (8u * i);
    *offset += bytes;
    *value = result;
    return 1;
}

/*
 * Extract the two static sleep-type integers from a DSDT AML NameOp
 * declaration for _S5_. This deliberately does not execute AML methods.
 */
int edi_acpi_parse_s5(const void *aml_data, size_t length,
                      uint8_t *sleep_type_a, uint8_t *sleep_type_b) {
    const uint8_t *aml = (const uint8_t *)aml_data;
    if (!aml || !length || !sleep_type_a || !sleep_type_b) return 0;

    for (size_t i = 0; i < length; ++i) {
        if (aml[i] != 0x08u) continue; /* NameOp */
        size_t name = i + 1u;
        if (name < length && aml[name] == 0x5Cu) ++name; /* RootChar */
        if (name > length || length - name < 4u ||
            !bytes_equal(aml + name, "_S5_", 4u))
            continue;

        size_t package = name + 4u;
        if (package >= length || aml[package] != 0x12u) return 0;
        ++package; /* PackageOp */
        size_t package_size = 0u, package_length_bytes = 0u;
        if (!aml_package_length(aml, length, package, &package_size,
                                &package_length_bytes))
            return 0;
        if (package_size > length - package) return 0;
        size_t package_end = package + package_size;
        size_t element = package + package_length_bytes;
        if (element >= package_end) return 0;
        uint8_t count = aml[element++];
        if (count < 2u) return 0;

        uint64_t type_a = 0u, type_b = 0u;
        if (!aml_integer(aml, package_end, &element, &type_a) ||
            !aml_integer(aml, package_end, &element, &type_b) ||
            type_a > 7u || type_b > 7u)
            return 0;
        *sleep_type_a = (uint8_t)type_a;
        *sleep_type_b = (uint8_t)type_b;
        return 1;
    }
    return 0;
}


/*
 * Request ACPI S5 through an injected port-I/O interface. Keeping the I/O
 * operations outside this parser lets host tests verify register values
 * without executing privileged instructions.
 */
int edi_acpi_request_soft_off(const edi_acpi_power_info_t *power,
                              const edi_acpi_io_t *io,
                              uint32_t poll_limit) {
    if (!power || !io || !io->read16 || !io->write16 ||
        !power->has_s5 || !power->pm1a_control_port ||
        power->pm1_control_length < 2u ||
        power->sleep_type_a > 7u || power->sleep_type_b > 7u)
        return 0;

    uint16_t pm1a = 0u, pm1b = 0u;
    if (!io->read16(io->context, power->pm1a_control_port, &pm1a))
        return 0;
    if (power->pm1b_control_port &&
        power->pm1b_control_port != power->pm1a_control_port &&
        !io->read16(io->context, power->pm1b_control_port, &pm1b))
        return 0;

    /* SCI_EN is bit zero of PM1a_CNT. Enable ACPI only with a bounded poll. */
    if (!(pm1a & 1u)) {
        if (!poll_limit || !power->smi_command_port ||
            !power->acpi_enable_command || !io->write8)
            return 0;
        if (!io->write8(io->context, power->smi_command_port,
                        power->acpi_enable_command))
            return 0;

        int enabled = 0;
        for (uint32_t attempt = 0; attempt < poll_limit; ++attempt) {
            if (!io->read16(io->context, power->pm1a_control_port, &pm1a))
                return 0;
            if (pm1a & 1u) {
                enabled = 1;
                break;
            }
            if (io->relax) io->relax(io->context);
        }
        if (!enabled) return 0;

        /* Refresh both control registers after firmware changes SCI_EN. */
        if (!io->read16(io->context, power->pm1a_control_port, &pm1a))
            return 0;
        if (power->pm1b_control_port &&
            power->pm1b_control_port != power->pm1a_control_port &&
            !io->read16(io->context, power->pm1b_control_port, &pm1b))
            return 0;
    }

    const uint16_t sleep_type_mask = (uint16_t)(7u << 10);
    const uint16_t sleep_enable = (uint16_t)(1u << 13);
    uint16_t command_a = (uint16_t)((pm1a & (uint16_t)~sleep_type_mask) |
        ((uint16_t)power->sleep_type_a << 10) | sleep_enable);
    uint16_t command_b = (uint16_t)((pm1b & (uint16_t)~sleep_type_mask) |
        ((uint16_t)power->sleep_type_b << 10) | sleep_enable);

    /* Program PM1b first when present, then commit the PM1a sleep request. */
    if (power->pm1b_control_port &&
        power->pm1b_control_port != power->pm1a_control_port &&
        !io->write16(io->context, power->pm1b_control_port, command_b))
        return 0;
    if (!io->write16(io->context, power->pm1a_control_port, command_a))
        return 0;
    return 1;
}
