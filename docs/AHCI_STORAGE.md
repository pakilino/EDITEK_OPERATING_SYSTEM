# EDITEK OS AHCI storage support

## Engineering status

The kernel now has an initial AHCI SATA storage path integrated with the common block-device interface. This is implementation and CI evidence, not owner hardware validation.

The path currently performs:

1. PCI discovery of the first AHCI 1.0 controller (mass-storage class 01, subclass 06, programming interface 01).
2. BAR5 validation and collision-checked mapping of the AHCI register window using uncached/write-through MMIO page attributes.
3. PCI Memory Space enablement without enabling Bus Master at that stage.
4. Bounded BIOS/OS ownership handoff when CAP2 advertises BOH, then AHCI enablement with interrupts disabled. The kernel intentionally does not reset the HBA in this stage.
5. Read-only scan of implemented ports; only active SATA signatures are registered for the AHCI path.
6. Physically contiguous DMA allocation for command list, received FIS, command tables, and a 4 KiB data buffer. When CAP.S64A is absent, allocations are constrained below 4 GiB; otherwise they remain within the physical allocator's 64 GiB range.
7. Quiescing every implemented port (including unsupported device types), then clearing and verifying PCI Bus Master Enable before allocating OS DMA buffers. The kernel programs CLB/FB addresses while bus mastering is disabled and only re-enables it after all supported SATA-port DMA structures are ready. If enable/read-back is uncertain, it attempts a verified disable and retains DMA memory whenever ownership cannot be proven safe.
8. Starting FIS reception with bounded polling, issuing IDENTIFY DEVICE, and validating capacity and logical-sector information.
9. Registering identified devices with the common block-device API so the existing partition, FAT32, VFS, and power-off flush paths can use the AHCI backend.

The block driver serializes commands through slot zero and uses polling rather than interrupts or NCQ. READ DMA EXT and WRITE DMA EXT transfer at most eight 512-byte sectors per command through a 4 KiB bounce buffer. FLUSH CACHE or FLUSH CACHE EXT is used when the drive advertises a supported command. Writable registration is conservative: IDENTIFY word 83 must validate the word 82 cache-support bit, and word 87 must validate the word 85 enabled-state bit. If a possibly supported write cache cannot be proven disabled and no valid flush command is advertised, the disk is exposed read-only.

## Current support limits

- Only the first discovered AHCI 1.0 PCI controller is initialized.
- Only active SATA-signature devices are supported; ATAPI, SEMB, port multipliers, unknown signatures, and NVMe are not handled by this driver.
- Only 512-byte logical sectors and LBA48 devices are registered through AHCI.
- Transfers are serialized through command slot zero; NCQ and AHCI interrupts are not implemented.
- Maximum transfer size per DMA command is eight 512-byte sectors.
- DMA memory is limited to below 4 GiB when the controller lacks 64-bit DMA support; the current physical allocator is capped at 64 GiB.
- The driver does not implement controller reset, advanced error recovery, hot-plug handling, power management, or multiple AHCI controllers.
- ATA PIO remains available as a fallback where firmware exposes a legacy IDE/ISA-compatible path.
- NVMe is still diagnostic-only.

## Validation status

Automated host tests cover PCI bus-master control, MMIO mapping, BIOS/OS handoff, port discovery/quiescing, DMA allocation and rollback, command descriptor construction, IDENTIFY, LBA48 reads/writes, flush behavior, and block-device adapter behavior. The kernel MMIO accessor permits the PxCI command-issue doorbell. DMA completion checks PxIS.TFES and independently rejects both PxTFD.ERR and PxTFD.DF after IDENTIFY, read/write, and cache-flush commands. Any such device error fails the block device closed, and failed reads do not publish the DMA buffer. A command timeout retains DMA resources whenever controller ownership is uncertain. CI also compiles the kernel and packages BIOS/UEFI ISO artifacts.

CI does not boot generated ISOs and does not test real AHCI hardware. Before advertising AHCI support for a PC, the owner must validate the exact controller, drive, firmware, DMA address capability, read/write persistence, cache flush, reboot, and shutdown behavior on a disposable test disk. Keep AHCI hardware support marked unvalidated until that work is recorded.
