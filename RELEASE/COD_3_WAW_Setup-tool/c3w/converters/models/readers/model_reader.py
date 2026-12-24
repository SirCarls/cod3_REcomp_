"""Picks the right reader for a model file by looking at its first bytes."""
from __future__ import annotations

from ...errors import ConversionError
from ...safety_limits import SafetyLimits
from ..model import Model
from .cast_reader import CastReader
from .semodel_reader import SemodelReader
from .xmodel_export_reader import XmodelExportReader


class ModelReader:
    """Picks the right reader for a model file by looking at its first bytes."""
    # File endings worth opening.
    ENDINGS = (".semodel", ".cast", ".xmodel_export")
    # Endings that are models, but not ones this tool reads.
    NOT_READ = {ending: f"a {ending} model (export it as .semodel, .cast or .xmodel_export)"
                for ending in (".xmodel_bin", ".ma", ".mb", ".fbx", ".obj", ".smd", ".gltf", ".glb")}
    # What exporters write beside a model: OpenAssetTools' "xmodel/hands.json" says which files the model is in.
    BESIDE_A_MODEL = (".json",)

    def __init__(self) -> None:
        self._readers = (SemodelReader(), CastReader(), XmodelExportReader())

    def read(self, data: bytes, name: str) -> Model:
        """name: what to call the model when its file doesn't say."""
        if len(data) > SafetyLimits.LARGEST_SOURCE_BYTES:
            raise ConversionError(f"over {SafetyLimits.LARGEST_SOURCE_BYTES >> 20} MB")
        for reader in self._readers:
            if reader.can_read(data):
                return reader.read(data, name)
        raise ConversionError("not a model this tool reads (" + ", ".join(self.ENDINGS) + ")")
