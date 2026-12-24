"""Reads a .gif: a still one as one picture, an animated one as evenly timed frames."""
from __future__ import annotations

from ...errors import ConversionError
from ..flip_book_timing import FlipBookTiming
from ..frame_sequence import FrameSequence
from ...safety_limits import SafetyLimits
from .gif_canvas import GifCanvas
from .gif_file import GifFile


class GifReader:
    """Reads a .gif: a still one as one picture, an animated one as evenly timed frames."""

    @staticmethod
    def can_read(data: bytes) -> bool:
        return data[:6] in GifFile.MAGICS

    def read_frames(self, data: bytes) -> FrameSequence:
        gif = GifFile(data)
        frame_bytes = gif.width * gif.height * 4
        if len(gif.images) > 1 and 2 * frame_bytes > SafetyLimits.LARGEST_CAMO_FILE_BYTES:
            raise ConversionError(f"a moving .gif of {gif.width} x {gif.height}: two frames of it are too large for a "
                                  "camo; make it smaller")
        canvas = GifCanvas(gif.width, gif.height)
        if len(gif.images) == 1:
            return FrameSequence.still(canvas.frame_of(gif.images[0]))
        most_frames = max(2, min(SafetyLimits.MOST_FRAMES, SafetyLimits.LARGEST_FLIP_BOOK_BYTES // frame_bytes))
        timing = FlipBookTiming([image.control.hundredths for image in gif.images], most_frames)
        # Every image has to be drawn, because the next one is drawn over it. Only the frames in use are kept.
        wanted = set(timing.frame_numbers)
        shown = {}
        for number, image in enumerate(gif.images):
            picture = canvas.frame_of(image)
            if number in wanted:
                shown[number] = picture
        note = ""
        if timing.was_thinned:
            note = f"{len(timing.frame_numbers)} evenly spaced frames of its {len(gif.images)} are used"
        return FrameSequence([shown[number] for number in timing.frame_numbers], timing.frames_per_second, note)
