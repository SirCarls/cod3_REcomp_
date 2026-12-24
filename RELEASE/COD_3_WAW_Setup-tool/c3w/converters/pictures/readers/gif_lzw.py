"""Unpacks the pixels of a .gif image (the LZW packing described in the GIF89a specification)."""
from __future__ import annotations

from ...errors import ConversionError


class GifLzwDecoder:
    """Unpacks the pixels of one image of a .gif."""
    LONGEST_CODE_BITS = 12

    def decode(self, packed: bytes, pixel_bits: int, pixel_count: int) -> bytes:
        """pixel_count colour numbers, one byte each. Pixels that are missing at the end are colour 0; pixels past
        pixel_count are never unpacked, so a small file can't ask for a lot of memory."""
        if not 1 <= pixel_bits <= 8:
            raise ConversionError(f"a .gif image with {pixel_bits}-bit pixels")
        clear_code = 1 << pixel_bits
        end_code = clear_code + 1
        # Every code stands for a run of pixels. The table starts with one run for each colour, and grows by one run
        # (the run before, plus the first pixel of this one) with every code read.
        runs = [bytes((colour,)) for colour in range(clear_code)] + [b"", b""]
        code_bits = pixel_bits + 1
        run_before = b""
        pieces, unpacked = [], 0
        waiting_bits, waiting_count = 0, 0
        for byte in packed:
            waiting_bits |= byte << waiting_count
            waiting_count += 8
            while waiting_count >= code_bits:
                code = waiting_bits & ((1 << code_bits) - 1)
                waiting_bits >>= code_bits
                waiting_count -= code_bits
                if code == clear_code:
                    del runs[end_code + 1:]
                    code_bits, run_before = pixel_bits + 1, b""
                    continue
                if code == end_code or unpacked >= pixel_count:
                    return self._exactly(pieces, pixel_count)
                if code < len(runs):
                    run = runs[code]
                elif code == len(runs) and run_before:
                    run = run_before + run_before[:1]
                else:
                    raise ConversionError("a .gif image whose pixels can't be unpacked")
                pieces.append(run)
                unpacked += len(run)
                if run_before and len(runs) < 1 << self.LONGEST_CODE_BITS:
                    runs.append(run_before + run[:1])
                    if len(runs) == 1 << code_bits and code_bits < self.LONGEST_CODE_BITS:
                        code_bits += 1
                run_before = run
        return self._exactly(pieces, pixel_count)

    @staticmethod
    def _exactly(pieces: list, pixel_count: int) -> bytes:
        return b"".join(pieces)[:pixel_count].ljust(pixel_count, b"\0")
