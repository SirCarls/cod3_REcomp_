"""Small made-up picture files for the converter tests. Nothing here comes from a game: every byte is built below."""
import struct
import zlib


class TestPixels:
    """Pixels with a pattern, so colour checks have something to see."""

    @staticmethod
    def rgba(width: int, height: int) -> bytes:
        pixels = bytearray()
        for y in range(height):
            for x in range(width):
                pixels += bytes(((x * 37 + 40) & 255, (y * 53 + 90) & 255, ((x + y) * 29 + 20) & 255, 255))
        return bytes(pixels)

    @staticmethod
    def reordered(rgba: bytes, order: str) -> bytes:
        """The same pixels in a file's channel order ("BGRA", "BGR", "RGB", "L" takes red, "LA" red and alpha)."""
        channel = {"R": 0, "G": 1, "B": 2, "A": 3, "L": 0, "X": 3}
        out = bytearray()
        for pixel in range(0, len(rgba), 4):
            out += bytes(rgba[pixel + channel[letter]] for letter in order)
        return bytes(out)

    @staticmethod
    def colour_blocks(width: int, height: int, bytes_per_block: int) -> bytes:
        """Block-compressed data whose two end colours are bright and different (BC1, or BC2/BC3 with alpha)."""
        colours = struct.pack("<HHI", 0xF81F, 0x07E0, 0x1B1B1B1B)      # pink to green, mixed indices
        block = (b"\xff" * 8 + colours) if bytes_per_block == 16 else colours
        return block * (max(1, (width + 3) // 4) * max(1, (height + 3) // 4))


class TestIwi:
    HEADER_BYTES = {5: 28, 6: 28, 8: 32, 13: 48, 27: 64}

    @classmethod
    def file(cls, version: int, format_number: int, width: int, height: int, levels_smallest_first) -> bytes:
        body = b"".join(levels_smallest_first)
        header = bytearray(cls.HEADER_BYTES[version])
        header[0:4] = b"IWi" + bytes((version,))
        format_at, size_at, table_at = {5: (4, 6, 12), 6: (4, 6, 12), 8: (8, 10, 16),
                                        13: (4, 6, 16), 27: (4, 6, 32)}[version]
        header[format_at] = format_number
        struct.pack_into("<HHH", header, size_at, width, height, 1)
        struct.pack_into("<I", header, table_at, len(header) + len(body))
        return bytes(header) + body


class TestDds:
    @staticmethod
    def _header(width, height, level_count, pixel_flags, four_cc=b"\0\0\0\0", bits=0, masks=(0, 0, 0, 0),
                caps2=0) -> bytes:
        header = bytearray(128)
        header[0:4] = b"DDS "
        struct.pack_into("<7I", header, 4, 124, 0x1007 | (0x20000 if level_count > 1 else 0), height, width, 0, 0,
                         level_count)
        struct.pack_into("<II4sI4I", header, 76, 32, pixel_flags, four_cc, bits, *masks)
        struct.pack_into("<II", header, 108, 0x1000, caps2)
        return bytes(header)

    @classmethod
    def four_cc(cls, code: bytes, width: int, height: int, levels, caps2=0) -> bytes:
        return cls._header(width, height, len(levels), 0x4, code, caps2=caps2) + b"".join(levels)

    @classmethod
    def extra_header(cls, dxgi_format: int, width: int, height: int, levels) -> bytes:
        extra = struct.pack("<5I", dxgi_format, 3, 0, 1, 0)
        return cls._header(width, height, len(levels), 0x4, b"DX10") + extra + b"".join(levels)

    @classmethod
    def plain(cls, bits: int, masks, width: int, height: int, levels, pixel_flags=0x41) -> bytes:
        return cls._header(width, height, len(levels), pixel_flags, bits=bits, masks=masks) + b"".join(levels)


class TestTga:
    @staticmethod
    def file(kind: int, bits: int, width: int, height: int, body: bytes, top_row_first: bool) -> bytes:
        descriptor = (0x20 if top_row_first else 0) | (8 if bits == 32 else 0)
        return struct.pack("<BBBHHBHHHHBB", 0, 0, kind, 0, 0, 0, 0, 0, width, height, bits, descriptor) + body

    @staticmethod
    def runs(pixels: bytes, pixel_bytes: int) -> bytes:
        """The pixels packed as runs: one run packet for the first two pixels if they match, raw packets after."""
        count = len(pixels) // pixel_bytes
        out = bytearray()
        position = 0
        while position < count:
            pixel = pixels[position * pixel_bytes:(position + 1) * pixel_bytes]
            run = 1
            while (position + run < count and run < 128 and
                   pixels[(position + run) * pixel_bytes:(position + run + 1) * pixel_bytes] == pixel):
                run += 1
            if run > 1:
                out += bytes((0x80 | (run - 1),)) + pixel
            else:
                out += bytes((0,)) + pixel
            position += run
        return bytes(out)


class TestPng:
    @staticmethod
    def _chunk(name: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data) & 0xFFFFFFFF)

    @classmethod
    def of_pixels(cls, width: int, height: int, rgba: bytes = b"") -> bytes:
        """A usual .png (red, green, blue, alpha, 8 bits each) of these pixels, or of a pattern."""
        rgba = rgba or TestPixels.rgba(width, height)
        return cls.file(width, height, 6, 8, [rgba[at:at + width * 4] for at in range(0, len(rgba), width * 4)])

    @classmethod
    def file(cls, width: int, height: int, kind: int, depth: int, rows, filter_types=None, palette=b"",
             transparency=b"", interlaced=0) -> bytes:
        """rows: each row's unfiltered sample bytes. filter_types: one PNG filter number a row (default 0)."""
        pixel_bytes = max(1, {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[kind] * depth // 8)
        filtered = bytearray()
        before = bytes(len(rows[0]))
        for number, row in enumerate(rows):
            filter_type = filter_types[number] if filter_types else 0
            filtered.append(filter_type)
            filtered += cls._filtered(filter_type, row, before, pixel_bytes)
            before = row
        data = b"\x89PNG\r\n\x1a\n" + cls._chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, depth, kind, 0, 0,
                                                                         interlaced))
        if palette:
            data += cls._chunk(b"PLTE", palette)
        if transparency:
            data += cls._chunk(b"tRNS", transparency)
        packed = zlib.compress(bytes(filtered))
        half = len(packed) // 2                     # two IDAT chunks, as real files often have
        data += cls._chunk(b"IDAT", packed[:half]) + cls._chunk(b"IDAT", packed[half:])
        return data + cls._chunk(b"IEND", b"")

    @staticmethod
    def _filtered(filter_type: int, row: bytes, before: bytes, pixel_bytes: int) -> bytes:
        out = bytearray()
        for i, value in enumerate(row):
            left = row[i - pixel_bytes] if i >= pixel_bytes else 0
            up = before[i]
            up_left = before[i - pixel_bytes] if i >= pixel_bytes else 0
            if filter_type == 0:
                guess = 0
            elif filter_type == 1:
                guess = left
            elif filter_type == 2:
                guess = up
            elif filter_type == 3:
                guess = (left + up) // 2
            else:
                p = left + up - up_left
                distances = (abs(p - left), abs(p - up), abs(p - up_left))
                guess = (left, up, up_left)[distances.index(min(distances))]
            out.append((value - guess) & 255)
        return bytes(out)


class TestXpak:
    """Builds a Black Ops III style .xpak with stored (not compressed) blocks."""
    SECTION_DATA_BYTES = 0x7FF0

    @classmethod
    def file(cls, pictures, block_flag: int = 0) -> bytes:
        """pictures: a list of (name, format name, semantic, width, height, level count, bytes)."""
        data = bytearray()
        hash_table = bytearray()
        index = bytearray()
        for key, (name, format_name, semantic, width, height, levels, pixels) in enumerate(pictures, 0x1000):
            entry = cls._sections(pixels, block_flag)
            hash_table += struct.pack("<3Q", key, len(data), len(entry))
            data += entry
            text = (f"name: {name}\ntype: image\nwidth: {width}\nheight: {height}\nlevels: {levels}\n"
                    f"format: {format_name}\nsemantic: {semantic}\noffset0: 0\nsize0: {len(pixels)}\n").encode()
            index += struct.pack("<QQ", key, len(text)) + text
        count = len(pictures)
        data_offset = 128
        hash_offset = data_offset + len(data)
        key_offset = hash_offset + len(hash_table)
        index_offset = key_offset
        size = index_offset + len(index)
        header = bytearray(128)
        header[0:4] = b"KAPI"
        struct.pack_into("<HH", header, 4, 0, 10)
        struct.pack_into("<14Q", header, 8, 1, size, count, data_offset, len(data), count, hash_offset,
                         len(hash_table), 0, key_offset, 0, count, index_offset, len(index))
        return bytes(header) + bytes(data) + bytes(hash_table) + bytes(index)

    @classmethod
    def _sections(cls, pixels: bytes, block_flag: int) -> bytes:
        out = bytearray()
        for start in range(0, len(pixels), cls.SECTION_DATA_BYTES):
            block = pixels[start:start + cls.SECTION_DATA_BYTES]
            header = bytearray(128)
            struct.pack_into("<III", header, 0, 1, start, len(block) | (block_flag << 24))
            out += header + block
        return bytes(out)


class TestGif:
    """An animated .gif built block by block, with a packer that uses every feature of the packing."""

    def __init__(self, width: int, height: int, colours) -> None:
        self.pixel_bits = max(2, (len(colours) - 1).bit_length())
        table = b"".join(bytes(colour) for colour in colours).ljust(3 << self.pixel_bits, b"\0")
        self._bytes = bytearray(b"GIF89a" + struct.pack("<HHBBB", width, height, 0x80 | (self.pixel_bits - 1), 0, 0))
        self._bytes += table
        self._bytes += b"\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00"        # "play it for ever", as most files have

    def add(self, pixels: bytes, width: int, height: int, left: int = 0, top: int = 0, delay: int = 10,
            afterwards: int = 1, see_through=None, interlaced: bool = False, own_colours=None) -> "TestGif":
        """pixels: a colour number each, from the top row down. delay: hundredths of a second."""
        flags = afterwards << 2 | (see_through is not None)
        self._bytes += b"\x21\xf9\x04" + struct.pack("<BHBB", flags, delay, see_through or 0, 0)
        table = b"" if own_colours is None else b"".join(bytes(colour) for colour in own_colours)
        image_flags = (0x40 if interlaced else 0) | (0 if own_colours is None else 0x80 | (self.pixel_bits - 1))
        self._bytes += b"\x2c" + struct.pack("<HHHHB", left, top, width, height, image_flags)
        self._bytes += table.ljust(3 << self.pixel_bits, b"\0") if table else b""
        rows = [pixels[at:at + width] for at in range(0, len(pixels), width)]
        if interlaced:
            rows = rows[0::8] + rows[4::8] + rows[2::4] + rows[1::2]
        packed = self.packed(b"".join(rows), self.pixel_bits)
        self._bytes += bytes((self.pixel_bits,))
        for at in range(0, len(packed), 255):
            piece = packed[at:at + 255]
            self._bytes += bytes((len(piece),)) + piece
        self._bytes += b"\0"
        return self

    def file(self) -> bytes:
        return bytes(self._bytes) + b"\x3b"

    @staticmethod
    def packed(pixels: bytes, pixel_bits: int) -> bytes:
        clear_code = 1 << pixel_bits
        value, bit_count = 0, 0
        code_bits, runs = pixel_bits + 1, {}

        def put(code: int) -> None:
            nonlocal value, bit_count
            value |= code << bit_count
            bit_count += code_bits

        def fresh_table() -> dict:
            return {bytes((colour,)): colour for colour in range(clear_code)}

        put(clear_code)
        runs, next_code, run = fresh_table(), clear_code + 2, b""
        for pixel in pixels:
            longer = run + bytes((pixel,))
            if longer in runs:
                run = longer
                continue
            put(runs[run])
            if next_code < 4096:
                runs[longer] = next_code
                if next_code == 1 << code_bits:
                    code_bits += 1
                next_code += 1
            else:
                put(clear_code)
                runs, next_code, code_bits = fresh_table(), clear_code + 2, pixel_bits + 1
            run = bytes((pixel,))
        if run:
            put(runs[run])
        put(clear_code + 1)
        return value.to_bytes((bit_count + 7) // 8, "little")


class TestBmp:
    @staticmethod
    def file(width: int, height: int, rgba: bytes, bits: int = 24, top_first: bool = False,
             masks=None) -> bytes:
        order = "BGR" if bits == 24 else "BGRA"
        row_bytes = width * bits // 8
        pixels = TestPixels.reordered(rgba, order)
        rows = [pixels[at:at + row_bytes].ljust((row_bytes + 3) & ~3, b"\0") for at in range(0, len(pixels), row_bytes)]
        if not top_first:
            rows.reverse()
        extra = struct.pack("<IIII", *masks) if masks else b""
        header = struct.pack("<IiiHHIIiiII", 40 + len(extra), width, -height if top_first else height, 1, bits,
                             3 if masks else 0, 0, 0, 0, 0, 0) + extra
        body = b"".join(rows)
        return b"BM" + struct.pack("<IHHI", 14 + len(header) + len(body), 0, 0, 14 + len(header)) + header + body
