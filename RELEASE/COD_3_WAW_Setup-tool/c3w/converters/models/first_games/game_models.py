"""Finds the models of the first games in the player's folders and puts their files together."""
from __future__ import annotations

import posixpath
from typing import Callable, Dict, List, Optional

from ...byte_stream import ByteStream
from ...errors import ConversionError
from ...sources.source_file import SourceFile
from ...sources.source_index import SourceIndex
from ..found_model import FoundModel
from ..material import Material
from ..mesh import Mesh, Vertex
from ..model import Model
from ..skeleton import Skeleton
from .animation_file import AnimationFile
from .bones_file import BonesFile
from .file_version import FileVersion
from .first_person_joints import FirstPersonJoints
from .material_file import MaterialFile
from .model_file import ModelFile
from .surfaces_file import Corner, SurfacesFile
from .usual_places import UsualPlaces


class GameModels:
    """Finds the models of the first games in the player's folders and puts their files together."""
    MODELS, BONES, SURFACES, MATERIALS, ANIMATIONS = "xmodel", "xmodelparts", "xmodelsurfs", "materials", "xanim"
    # Where a material's pictures are: the first game's materials are the pictures' own names.
    FIRST_GAME_PICTURES, SECOND_GAME_PICTURES = "skins", "images"

    def __init__(self, index: SourceIndex) -> None:
        self._index = index
        self._usual_places: Dict[tuple, UsualPlaces] = {}     # one for each game folder
        self._games: Dict[tuple, str] = {}                    # which game each game folder is of

    @classmethod
    def wants(cls, path: str) -> bool:
        """The files a model can be in, by their path in small letters."""
        folder, name = posixpath.split(path)
        folder = posixpath.basename(folder)
        if folder == cls.ANIMATIONS:
            # While a gun is held still, its animation has the arms at rest; the others only make this slower.
            return name.startswith("viewmodel") and "idle" in name
        return folder in (cls.MODELS, cls.BONES, cls.SURFACES, cls.MATERIALS)

    def find(self, is_other_file: Callable[[SourceFile], bool]) -> List[FoundModel]:
        """Every model, each once: from the archive the game would take it from.

        is_other_file: True for a file that only happens to be in a folder of this name (an exported model)."""
        found: Dict[tuple, SourceFile] = {}
        for file in self._index.files:
            if posixpath.basename(file.folder).lower() == self.MODELS and not is_other_file(file):
                found[file.picked, file.game_folder.lower(), file.name.lower()] = file
        return [FoundModel(file.name, file, lambda file=file: self._read(file), self._game_of(file))
                for file in found.values()]

    def _read(self, file: SourceFile) -> Model:
        described = ModelFile(file.read())
        bones = BonesFile(self._part(file, self.BONES, described.part_name).read())
        surfaces = SurfacesFile(self._part(file, self.SURFACES, described.part_name).read())
        surfaces.check(len(bones.skeleton))
        if bones.has_places:
            skeleton = bones.skeleton.taken_as_local()
        else:
            skeleton = FirstPersonJoints(self._usual_places_near(file)).put_in_place(bones.skeleton, surfaces.surfaces)
        materials = [self._material(file, name, described.version) for name in described.materials]
        if len(materials) < len(surfaces.surfaces):
            raise ConversionError(f"{len(surfaces.surfaces)} surfaces but only {len(materials)} materials")
        meshes = [Mesh([self._vertex(corner, skeleton) for corner in surface.corners], surface.triangles, number)
                  for number, surface in enumerate(surfaces.surfaces)]
        return Model(file.name, skeleton, meshes, materials)

    def _game_of(self, model: SourceFile) -> str:
        """Every model in a game's folder has that game's version number: one says it for all."""
        key = model.picked, model.game_folder
        if key not in self._games:
            try:
                version = FileVersion.read(ByteStream(model.read(), "a model file"), "a model file")
            except ConversionError:
                return ""                             # a broken file; the next one says it
            self._games[key] = FileVersion.GAMES[version]
        return self._games[key]

    def _part(self, model: SourceFile, folder: str, name: str) -> SourceFile:
        parts = self._index.of_game(model, folder, name)
        if not parts:
            raise ConversionError(f"its file {folder}/{name} isn't in the folder; pick the whole game folder")
        return parts[0]

    def _usual_places_near(self, model: SourceFile) -> UsualPlaces:
        key = model.picked, model.game_folder
        if key not in self._usual_places:
            animations = (self._animation(file) for file in self._index.folder_of_game(model, self.ANIMATIONS))
            self._usual_places[key] = UsualPlaces(animation for animation in animations if animation is not None)
        return self._usual_places[key]

    @staticmethod
    def _animation(file: SourceFile) -> Optional[AnimationFile]:
        try:
            return AnimationFile(file.read())
        except ConversionError:
            return None                               # one of many: the others say the same

    def _material(self, model: SourceFile, name: str, version: int) -> Material:
        if version == FileVersion.FIRST_GAME:
            return Material(name, {Material.COLOUR: f"{self.FIRST_GAME_PICTURES}/{name}"})
        files = self._index.of_game(model, self.MATERIALS, name)
        pictures = MaterialFile(files[0].read()).pictures if files else {}
        return Material(name, {use: f"{self.SECOND_GAME_PICTURES}/{picture}" for use, picture in pictures.items()})

    @staticmethod
    def _vertex(corner: Corner, skeleton: Skeleton) -> Vertex:
        """The corner in the model: where its joints see it, each counted by its share."""
        whole = sum(tie.share for tie in corner.ties) or 1.0
        x = y = z = 0.0
        for joint, place, share in corner.ties:
            bone = skeleton.bones[joint]
            turned = bone.rotation.turn(place)
            part = share / whole
            x += part * (bone.position[0] + turned[0])
            y += part * (bone.position[1] + turned[1])
            z += part * (bone.position[2] + turned[2])
        normal = skeleton.bones[corner.ties[0].joint].rotation.turn(corner.normal)
        return Vertex((x, y, z), normal, corner.uv, Vertex.shares((tie.joint, tie.share) for tie in corner.ties))
