# Recovery baseline CI trigger

This documentation-only commit intentionally triggers the repository's existing build workflow on the supported `feat/**` branch pattern. It does not change kernel, bootloader, storage, or desktop code. The run is a clean automated verification of the #2618 recovery baseline; it is not a real-hardware boot test.
