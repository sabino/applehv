"""Validate named 32-bit physical-memory reservations against backed RAM.

Ranges are half-open ``[start, start + size)``. Callers supply all consumers of
RAM as reservations, including any general-purpose allocator arena, so a
module or framebuffer cannot silently share its pages.
"""

from dataclasses import dataclass


ADDRESS_SPACE_SIZE = 1 << 32
DEFAULT_PAGE_SIZE = 4096


@dataclass(frozen=True)
class MemoryRange:
    name: str
    start: int
    size: int

    @property
    def end(self) -> int:
        """Exclusive end address; 2**32 is valid for a range ending at 4 GiB."""
        return self.start + self.size


def validate_memory_layout(backed_ram, reservations, *, page_size=DEFAULT_PAGE_SIZE):
    """Return validated reservations, or raise ValueError for an unsafe layout.

    ``backed_ram`` and ``reservations`` contain MemoryRange instances. Backed
    spans may touch but must not overlap. A reservation may cross touching
    backed spans; every one of its bytes must still be backed. Names are
    unique across both inputs. The allocator-managed arena belongs in
    ``reservations`` alongside fixed allocations.
    """
    if (isinstance(page_size, bool) or not isinstance(page_size, int) or
            page_size < DEFAULT_PAGE_SIZE or page_size > ADDRESS_SPACE_SIZE or
            page_size & (page_size - 1)):
        raise ValueError('page_size must be a power of two of at least 4096 bytes')

    def read_ranges(values, kind):
        try:
            result = tuple(values)
        except TypeError as error:
            raise ValueError(f'{kind} must be an iterable of MemoryRange') from error
        for item in result:
            if not isinstance(item, MemoryRange):
                raise ValueError(f'{kind} must contain MemoryRange values')
            if (not isinstance(item.name, str) or not item.name or
                    item.name != item.name.strip()):
                raise ValueError(f'{kind} range has an invalid name')
            if (isinstance(item.start, bool) or not isinstance(item.start, int) or
                    isinstance(item.size, bool) or not isinstance(item.size, int) or
                    item.start < 0 or item.start >= ADDRESS_SPACE_SIZE or
                    item.size <= 0 or item.size >= ADDRESS_SPACE_SIZE or
                    item.end > ADDRESS_SPACE_SIZE):
                raise ValueError(f'{item.name} is outside the 32-bit address space')
            if item.start % page_size or item.size % page_size:
                raise ValueError(f'{item.name} is not page aligned')
        return result

    backing = read_ranges(backed_ram, 'backed_ram')
    reserved = read_ranges(reservations, 'reservations')
    if not backing:
        raise ValueError('At least one backed RAM range is required')

    names = set()
    for item in backing + reserved:
        if item.name in names:
            raise ValueError(f'Duplicate memory range name: {item.name}')
        names.add(item.name)

    def check_disjoint(ranges, kind):
        ordered = sorted(ranges, key=lambda item: item.start)
        for previous, current in zip(ordered, ordered[1:]):
            if previous.end > current.start:
                raise ValueError(f'{kind} ranges overlap: {previous.name}, {current.name}')
        return ordered

    backing_ordered = check_disjoint(backing, 'Backed RAM')
    check_disjoint(reserved, 'Reserved')

    for item in reserved:
        cursor = item.start
        for span in backing_ordered:
            if span.end <= cursor:
                continue
            if span.start > cursor:
                break
            cursor = min(item.end, span.end)
            if cursor == item.end:
                break
        if cursor != item.end:
            raise ValueError(f'{item.name} is not wholly inside backed RAM')

    return reserved
