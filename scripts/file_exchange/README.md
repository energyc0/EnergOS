# UART file exchange

Connect a 3.3 V USB-to-UART adapter to USART1. Wire PA9 (TX) to adapter
RX, PA10 (RX) to adapter TX and connect ground. Use 115200 baud. The
ST-Link console on USART2 is a separate channel. Run the normal firmware
with [File_RX_TX_Init](../../kernel/file_rx_tx.c) active.

## Host commands

From the repository root, activate a Python environment with pyserial.

```sh
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install pyserial
```

Upload a nonempty file. The default destination is the source basename.
**Receiving a file truncates an existing destination** before the transfer
finishes. Use a new name to preserve an existing file.

```sh
python3 scripts/send_file_uart.py --port /dev/ttyUSB0 ./local-file.bin
python3 scripts/send_file_uart.py --port /dev/ttyUSB0 \
  --remote-name config.bin --baudrate 115200 --timeout 3 ./local-file.bin
```

Request a file from the device and compare it with the original.

```sh
python3 scripts/receive_file_uart.py --port /dev/ttyUSB0 \
  --request config.bin --output ./received.bin
cmp ./local-file.bin ./received.bin
```

For a firmware-initiated transfer, start the receiver first, then call
`File_Send("config.bin")` on the MCU. Serialize transfers on the channel.

```sh
python3 scripts/receive_file_uart.py --port /dev/ttyUSB0 --output ./received.bin
```

## Wire format

[protocol.py](protocol.py) defines constants and exact-length I/O helpers.
Keep [sender.py](sender.py), [receiver.py](receiver.py) and the
[kernel protocol](../../kernel/file_rx_tx.h) in sync. Multibyte fields
use little-endian byte order.

1. A sender starts with `0xAB`. A host requesting a file starts with
   `0xA0`. The peer acknowledges with `0xAC`.
2. The initiator sends the one-byte filename length, waits for ACK, sends
   the filename and waits for ACK again. Use a single UTF-8 filename
   of 1–255 bytes without path separators or a trailing NUL.
3. The file sender transmits the 32-bit file size and waits for ACK.
   The receiver proposes a 16-bit chunk size. The board supports 1–1024
   bytes. The sender acknowledges the agreed size.
4. Each packet contains the remaining data up to the chunk limit and a
   32-bit CRC-32/ISO-HDLC over those bytes. ACK advances the transfer.
   NACK (`0xAD`) requests the same chunk again. A rejection during
   negotiation ends the transfer. The final chunk has no padding.

Run the [host tests](../../tests/README.md) after changing the protocol.
