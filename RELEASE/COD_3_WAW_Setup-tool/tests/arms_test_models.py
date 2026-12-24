"""Made-up first-person arms, named the ways different Call of Duty games name theirs."""
from typing import Dict, List, Tuple

from c3w.converters.gloves.arm_joint import ArmJoint
from c3w.converters.models.material import Material
from c3w.converters.models.mesh import Mesh, Vertex
from c3w.converters.models.model import Model
from c3w.converters.models.rotation import Rotation
from c3w.converters.models.skeleton import Bone, Skeleton


class TestArms:
    """A pair of arms with a triangle on every bone. Lengths are a real hand's, in inches."""

    FINGERS = ("thumb", "index", "mid", "ring", "pinky")
    # How a finger's bones are named: "knuckle" (0 is the knuckle, 3 the tip: World at War, Black Ops), "no tips" (the
    # same without the last one), "palm" (0 is inside the palm, 1 the knuckle) and "first games" (3ds Max's names).
    STYLES = ("knuckle", "no tips", "palm", "first games")

    def __init__(self, style: str = "knuckle", capitals: bool = False) -> None:
        self.style = style
        self.bones: List[Bone] = []
        self.joints: Dict[int, str] = {}          # number of a joint in our file -> the bone's own name
        self._number: Dict[str, int] = {}
        self.capitals = capitals
        self.add("tag_view", None, (0, 0, 0))
        self.add("tag_torso", "tag_view", (0, 0, -2))
        for side, across in (("le", 1.0), ("ri", -1.0)):
            self._add_arm(side, across)

    def add(self, name: str, parent, place: Tuple[float, float, float], joint: int = None) -> str:
        shown = "_".join(part.capitalize() for part in name.split("_")) if self.capitals else name
        self._number[name] = len(self.bones)
        self.bones.append(Bone(shown, Bone.NO_PARENT if parent is None else self._number[parent],
                               tuple(map(float, place)), Rotation(0.1, 0.2 * len(self.bones), 0.3, 1)))
        if joint is not None:
            self.joints[joint] = shown
        return name

    def number(self, name: str) -> int:
        return self._number[name]

    def _add_arm(self, side: str, across: float) -> None:
        first_games, letter = self.style == "first games", side[0]
        part_names = {"shoulder": "upperarm", "elbow": "forearm", "wrist": "hand"}
        above = "tag_torso"
        for part, forward in (("shoulder", 0), ("elbow", 12.09), ("wrist", 23.66)):
            name = f"bip01 {letter} {part_names[part]}" if first_games else f"j_{part}_{side}"
            above = self.add(name, above, (forward, 7 * across, -5), ArmJoint.number(side, part))
            if part == "elbow" and not first_games:
                self.add(f"j_sleave_reshape_top_{side}_1", above, (14, 7 * across, -4))
        wrist = above
        for number, finger in enumerate(self.FINGERS):
            sideways = (7 + 1.2 * (2 - number)) * across
            self._add_finger(finger, number, side, letter, wrist, sideways)

    def _add_finger(self, finger: str, number: int, side: str, letter: str, wrist: str, sideways: float) -> None:
        # distances from the wrist to: the first joint, the second, the third, the tip
        joints = (1.14, 3.3, 4.92, 6.0) if finger == "thumb" else (3.99, 5.75, 6.97, 8.1)
        names = {"knuckle": [f"j_{finger}_{side}_{n}" for n in range(4)],
                 "no tips": [f"j_{finger}_{side}_{n}" for n in range(3)],
                 "palm": [f"j_{finger}_{side}_{n}" for n in range(1, 4)],
                 "first games": [f"bip01 {letter} finger{number}{n}" for n in ("", "1", "2")]}[self.style]
        above = wrist
        if finger in ("ring", "pinky") and self.style in ("knuckle", "no tips"):
            above = self.add(f"j_{finger}palm_{side}", wrist, (24.2, sideways, -5))
        if self.style == "palm" and finger != "thumb":
            above = self.add(f"j_{finger}_{side}_0", wrist, (24.4, sideways, -5))
        for joint, (name, forward) in enumerate(zip(names, joints), 1):
            known = ArmJoint.number(side, finger, joint) if joint <= ArmJoint.OF_A_FINGER else None
            above = self.add(name, above, (23.66 + forward, sideways, -5), known)

    def model(self, name: str = "viewhands_test",
              materials=(Material("skin", {Material.COLOUR: "hands_c.png"}),)) -> Model:
        """The arms with one triangle on every bone; the materials take turns."""
        meshes = [Mesh([], [], number) for number in range(len(materials))]
        for number, bone in enumerate(self.bones):
            mesh = meshes[number % len(meshes)]
            first = len(mesh.vertices)
            for offset in ((0, 0, 0), (0.5, 0, 0), (0, 0.5, 0)):
                place = tuple(a + b for a, b in zip(bone.position, offset))
                mesh.vertices.append(Vertex(place, (0.0, 0.0, 1.0), (0.25, 0.75), [(number, 1.0)]))
            mesh.triangles.append((first, first + 1, first + 2))
        return Model(name, Skeleton(self.bones), meshes, list(materials))
