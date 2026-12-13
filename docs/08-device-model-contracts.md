# 08. Portable core and synthetic device contracts

## Implemented scope

`include/applehv/core.h` and `core/` implement a small, allocation-free C17 contract laboratory. The lab has no ARM CPU, no Apple register models and no firmware interpreter. Its addresses are invented for testing and must not be copied into an N45AP hardware specification.

The implementation uses fixed limits: 32 mapped regions, 64 scheduled events, 32 synthetic interrupt lines and a 256-byte UART output buffer. Exhausting a limit is an explicit error. These values are laboratory capacities, not claims about the guest hardware.

## Bus contract

An access has a 64-bit physical address, a width of 1, 2, 4 or 8 bytes, a direction and a value. Regions are nonoverlapping half-open intervals. Zero-length and overflowing regions are rejected. An access cannot cross a region boundary. Natural alignment is required by this lab contract; a future ARM engine must apply its architectural alignment policy separately rather than treating the lab's rule as universal ARM behavior.

RAM transfers are little-endian. Device callbacks receive region-relative offsets and the requested width. Read-only regions reject writes before invoking a callback. Unknown addresses are errors. Callers must not treat a failed read as an initialized value.

The status vocabulary is: `ok`, `unmapped`, `bounds`, `alignment`, `width`, `read-only`, `overlap`, `capacity`, `invalid`, and `time` as defined by the implementation. Each attempted bus operation emits a trace with its result when a trace callback is installed. Mapping a region is configuration, not a bus transaction.

## Clock and event ordering

The guest clock is an unsigned 64-bit nanosecond counter. Scheduling in the past fails. Events are ordered first by deadline and then by insertion order, so simultaneous events are deterministic. `ahv_clock_next` returns one due event at a time and advances to that event's deadline; the caller loops to process additional due events. With no due event, the clock advances to the requested limit.

The current one-shot timer is advanced directly in its tests. It is not automatically wired into the general event queue. A future model should make that integration explicit rather than relying on a hidden global clock. The queue provides no cancellation API in this release.

## Synthetic address map

| Base | Span | Device | Origin |
| --- | --- | --- | --- |
| 0x10000000 | 0x1000 | Lab UART | Original synthetic design |
| 0x10001000 | 0x1000 | Lab timer | Original synthetic design |

These regions are established by `apps/lab.c`. Tests also map small RAM regions to verify the bus independently.

### UART register contract

| Offset | Width | Access | Behavior |
| --- | --- | --- | --- |
| 0x00 | 32 bits | Write | Append the low byte to the bounded output buffer |
| 0x04 | 32 bits | Read | Return 1 while space remains, otherwise 0 |
| 0x08 | 32 bits | Read | Return bytes currently used |

Wrong widths and unsupported offsets fail. A full buffer returns `capacity`. This is a test sink, not a physical serial-port model: no baud rate, receive path, FIFO IRQ or host terminal is implied.

### Timer register contract

| Offset | Width | Access | Behavior |
| --- | --- | --- | --- |
| 0x00 | 64 bits | Read | Current lab time |
| 0x08 | 64 bits | Read/write | Absolute deadline |
| 0x10 | 32 bits | Read/write | Arm state; accepted write values are 0 or 1 |
| 0x18 | 32 bits | Read/write | Latched pending state; write 1 to clear |

When advanced to or beyond its deadline while armed, the timer disarms and latches pending. Its configured interrupt line remains asserted until acknowledged. Interrupt delivery additionally depends on the synthetic interrupt mask. Moving time backward fails. Writing a deadline does not itself advance the timer.

## Trace contract

The demonstration emits JSON Lines records for accesses and a final explicit synthetic result. Addresses and values may use hexadecimal strings to avoid losing integer precision in downstream tools. The comparator parses records and compares their selected JSON content rather than whitespace or key order; it does not reconstruct CPU state.

For future firmware work, add schema version, guest time, PC where available, device name, width, direction, value, result, IRQ transitions and event cause. Do not silently omit errors to make traces align. A trace's coverage and any sampling policy must be part of its evidence record.

## Requirements for a real device model

Each real device implementation must supply: a cited register map, reset function, legal-width policy, side-effect specification, interrupt behavior, time dependence, serialization plan, isolated tests and at least one observed guest interaction. Stubs remain explicitly marked and cannot earn a passed device-completeness status.

For DMA, validate source, destination, length, overflow and permissions through the guest address-space API. Avoid host-pointer casts from guest values. Devices that share memory or interrupts require integration tests for ordering, not only register-level unit tests.
