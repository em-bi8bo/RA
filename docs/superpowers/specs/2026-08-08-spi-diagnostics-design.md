# SPI Diagnostics Design

Add bounded diagnostics to the RA8P1 and ESP32-S3 file-transfer endpoints.

The RA8P1 endpoint must fail a chunk when ESP DATA_READY does not return low after a completed transfer. On an end-to-end CRC mismatch it must print the first 32 received payload bytes. The ESP32-S3 endpoint must print the first 32 bytes of each prepared transmit chunk immediately before it queues that chunk. The wire protocol, chunk size, CRC algorithm, and configured SPI rate remain unchanged.
