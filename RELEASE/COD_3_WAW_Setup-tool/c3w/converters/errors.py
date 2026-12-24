"""The errors of the converters."""


class ConversionError(ValueError):
    """A file that can't be used. The message says why in a few plain words, for the log the player reads."""


class ImportEnded(Exception):
    """Ends an import before all its files are done; what was made until then is kept. The message says why."""
