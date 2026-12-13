# HFS formatter and checker source

`scripts/prepare_public_hfs_tools.py` fetches the recorded
`diskdev_cmds-540.1.linux3` source archive, verifies its SHA-256, applies the
single Linux header guard in `0001-linux-sysctl.patch`, and builds `newfs_hfs`
and `fsck_hfs` under ignored `work/`. It can also take a locally saved archive.
The archive URL and hash came from the project's recorded source provenance;
availability has not been checked in this source-port revision.

The upstream diskdev_cmds source retains its own license notices, including
Apple Public Source License 2.0 files. This integration patch is distributed
under the upstream file's license boundary, not the repository's MIT license.
No upstream source archive or built tool is committed here.
