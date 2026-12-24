"""Words for the player that depend on how many there are."""


class Wording:
    @staticmethod
    def count(number: int, one: str, many: str) -> str:
        """ "1 camo", "2 camos", "0 camos" """
        return f"{number} {one if number == 1 else many}"
