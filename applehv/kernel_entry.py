"""Exact-build metadata for read-only native kernel-entry experiments.

These contracts describe inspected loader fields and trace checkpoints. They
do not establish compatible kernel ABIs, supply patches, or enable a full boot.
"""
from dataclasses import dataclass


@dataclass(frozen=True)
class KernelEntryContract:
    build: str
    os_version: str
    kernel_sha256: str
    entry_virtual: int
    arm_init_virtual: int
    arm_vm_init_virtual: int
    ppmr_read_virtual: int
    bootargs_version: int
    table_bytes: int
    max_staged_bytes: int


CONTRACTS = {
    '4A102': KernelEntryContract(
        '4A102', '1.1.4',
        '82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f',
        0xc00607ec, 0xc01a27bc, 0xc005afc4, 0xc01a2a04,
        4, 0x5000, 0x664000),
    '7E18': KernelEntryContract(
        '7E18', '3.1.3',
        'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9',
        0xc0069040, 0xc02096ec, 0xc0062d60, 0xc0209938,
        6, 0x9000, 0x800000),
}


def select_contract(kernel_sha256, build=None):
    """Require a reviewed content hash, and match an optional explicit build."""
    if build is not None and build not in CONTRACTS:
        raise ValueError('Unknown kernel entry build')
    matches = [c for c in CONTRACTS.values()
               if c.kernel_sha256 == kernel_sha256 and
               (build is None or c.build == build)]
    if len(matches) != 1:
        raise ValueError('Kernel hash does not match a reviewed entry contract')
    return matches[0]
